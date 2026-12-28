/*
 * Simulator_Gui.cpp
 * This file implements the Simulator_Gui class, which is the graphical user interface of the simulator.
 */

#include "Simulator_Gui.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <imgui.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "Model_Loader.h"
#include "Model_Geometry.h"
#include "Model_Window.h"
#include "Scene_Builder.h"
#include "Scene_Sync.h"
#include "core/Core.h"
#include "core/Node.h"
#include "core/camera/Camera.h"
#include "core/managers/Input_Manager.h"
#include "core/managers/Node_Manager.h"
#include "core/managers/Scene_Manager.h"
#include "core/managers/Selection_Manager.h"
#include "scene/Camera_Pose.h"
#include "scene/Scene_Material_Table.h"

namespace
{
	// What the Scene window shows in place of a material for an object whose parts have different ones
	constexpr const char* SEVERAL_MATERIALS{ "Several" };

	// The parts that the list of a model shows without scrolling, when each one takes a line
	constexpr float VISIBLE_PARTS{ 8.0f };

	// Draws a combo with the materials that an object can have, and returns the one that the user chooses in this frame, if any. The
	// current one is nothing if there are several. A material that was assumed says so, until the user chooses one, which can be the same
	std::optional<std::size_t> draw_material_combo(const char* label, std::optional<std::size_t> current, bool is_assumed)
	{
		const std::vector<Scene_Material>& materials = Scene_Material_Table::get_materials();
		const std::string                  preview =
			(current ? materials[*current].name : SEVERAL_MATERIALS) + std::string{ is_assumed ? " (assumed)" : "" };
		std::optional<std::size_t> chosen;
		if (ImGui::BeginCombo(label, preview.c_str()))
		{
			for (std::size_t i = 0; i < materials.size(); ++i)
			{
				if (ImGui::Selectable(materials[i].name.c_str(), current == i))
					chosen = i;
				if (current == i)
					ImGui::SetItemDefaultFocus();
			}
			ImGui::EndCombo();
		}
		return chosen;
	}

	// Returns the Engine's camera, or null if the Engine or its scene are not ready
	std::shared_ptr<Camera> get_engine_camera()
	{
		Core* engine = Core::get_instance();
		return engine && engine->get_scene_manager() ? engine->get_scene_manager()->get_camera() : nullptr;
	}

	// Returns the pose of the Engine's camera: its position (in centimetres) and its angles
	Camera_Pose get_engine_pose(const Camera& camera)
	{
		Camera_Pose     pose;
		const glm::vec3 position = camera.get_position();
		pose.position            = { position.x, position.y, position.z };
		pose.yaw                 = camera.get_yaw();
		pose.pitch               = camera.get_pitch();
		return pose;
	}

	// Gives the Engine's camera a pose: a position (in centimetres) and angles
	void set_engine_pose(Camera& camera, const Camera_Pose& pose)
	{
		camera.set_yaw(pose.yaw);
		camera.set_pitch(pose.pitch);
		camera.set_position(glm::vec3{ pose.position[0], pose.position[1], pose.position[2] });
	}
} // namespace

#ifdef XRSIM_HAS_XRAY
	#include <chrono>
	#include <cmath>
	#include <exception>
	#include <filesystem>
	#include <fstream>
	#include <iomanip>
	#include <iostream>
	#include <numbers>
	#include <tuple>
	#include <utility>

	#include <glad/glad.h>
	#include <imgui_internal.h>
	#include <ImGuiFileDialog.h>

	#include "Tube_Display.h"
	#include "Xray_View.h"
	#include "core/model/Model.h"
	#include "core/model/mesh/Mesh.h"
	#include "scene/Shape_Factory.h"
	#include "xray/Gvxr_Adapter.h"

namespace
{
	// Transmission of the beam through 10 cm of water at 80 keV: exp(-0.1837 cm2/g * 1 g/cm3 * 10 cm)
	const double EXPECTED_TRANSMISSION{ 0.1593 };

	// Linear attenuation coefficients at 80 keV, in 1/cm: the mass attenuation coefficients of NIST times the densities of the table
	const double WATER_ATTENUATION{ 0.1837 * 1.0 };
	const double ALUMINIUM_ATTENUATION{ 0.2018 * 2.699 };
	const double CALCIUM_ATTENUATION{ 0.3656 * 1.55 };

	// A node with the meshes that it is given, as a loaded model has them (the Engine only makes such a node from a file)
	class Generated_Model : public Model
	{
	public:
		Generated_Model(const std::string& name, std::vector<std::shared_ptr<Mesh>> parts) : Model{ name, Node_Type::SHAPE_MODEL }
		{
			meshes = std::move(parts);
		}
	};

	// Makes the mesh of a sphere in the Engine, with its centre and its radius in the unit of a file. Its triangles are small, because the
	// X-ray library is less exact with big ones
	std::shared_ptr<Mesh> make_sphere_mesh(const glm::vec3& centre, float radius)
	{
		const Shape_Data    sphere = Shape_Factory::make_sphere(1.0f, 128, 64);
		std::vector<Vertex> vertices;
		vertices.reserve(sphere.get_vertex_count());
		for (std::size_t i = 0; i < sphere.get_vertex_count(); ++i)
		{
			const float*    values = &sphere.vertices[i * Shape_Data::FLOATS_PER_VERTEX];
			const glm::vec3 normal{ values[3], values[4], values[5] };
			vertices.push_back({ centre + radius * glm::vec3{ values[0], values[1], values[2] }, normal, { values[6], values[7] } });
		}
		return std::make_shared<Mesh>(vertices, sphere.indices);
	}

	// Writes a closed sphere to an OBJ file, as a part with a material: its poles and its seam have one vertex each, so that the triangles
	// share their edges. The file counts its vertices from 1, and the ones of before are given and updated
	void write_sphere(std::ostream& file, const std::string& material, const glm::dvec3& centre, double radius, int& vertex_count)
	{
		constexpr int RINGS{ 64 }, SEGMENTS{ 128 };
		const auto    write_vertex = [&](double polar, double azimuth) {
			const glm::dvec3 direction{ std::sin(polar) * std::cos(azimuth), std::cos(polar), std::sin(polar) * std::sin(azimuth) };
			const glm::dvec3 vertex = centre + radius * direction;
			file << "v " << vertex.x << ' ' << vertex.y << ' ' << vertex.z << '\n';
		};
		write_vertex(0.0, 0.0);
		for (int ring = 1; ring < RINGS; ++ring)
			for (int segment = 0; segment < SEGMENTS; ++segment)
				write_vertex(std::numbers::pi * ring / RINGS, 2.0 * std::numbers::pi * segment / SEGMENTS);
		write_vertex(std::numbers::pi, 0.0);

		const int  top        = vertex_count + 1;
		const int  bottom     = top + (RINGS - 1) * SEGMENTS + 1;
		const auto get_vertex = [top](int ring, int segment) { // the rings between the poles start at 1
			return top + 1 + (ring - 1) * SEGMENTS + segment % SEGMENTS;
		};
		file << "usemtl " << material << '\n';
		for (int segment = 0; segment < SEGMENTS; ++segment)
		{ // the triangles face outwards
			file << "f " << top << ' ' << get_vertex(1, segment + 1) << ' ' << get_vertex(1, segment) << '\n';
			for (int ring = 1; ring < RINGS - 1; ++ring)
			{
				file << "f " << get_vertex(ring, segment) << ' ' << get_vertex(ring, segment + 1) << ' ' << get_vertex(ring + 1, segment)
					 << '\n';
				file << "f " << get_vertex(ring, segment + 1) << ' ' << get_vertex(ring + 1, segment + 1) << ' '
					 << get_vertex(ring + 1, segment) << '\n';
			}
			file << "f " << bottom << ' ' << get_vertex(RINGS - 1, segment) << ' ' << get_vertex(RINGS - 1, segment + 1) << '\n';
		}
		vertex_count = bottom;
	}

	// The model files of the tests, in a temporary folder that is removed with the object: two closed spheres of 2 cm of radius and of two
	// materials, 8 cm apart, in millimetres and more than 3 m away from the origin; the same two, the first one with the name of a material
	// of the simulator; one of them alone, in centimetres; a box of 3 by 4 by 5 cm without its lid, in centimetres; and a tetrahedron of 6
	// by 4 by 2 cm in a Collada file, which says that it is in millimetres. The name of the folder has letters that are not in ASCII, as
	// the one of a user can have
	class Model_Test_Files
	{
	public:
		Model_Test_Files() :
			folder{ std::filesystem::temp_directory_path() /
					("xrsim_model_test_" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count())) /
					u8"mod\u00e8les \u03b1" }
		{
			try
			{
				std::filesystem::create_directories(folder);
				for (const std::string name : { "two_spheres.obj", "named_sphere.obj", "one_sphere.obj" })
				{
					std::ofstream file{ folder / name };
					file << std::setprecision(9) << "mtllib spheres.mtl\n";
					int vertex_count{ 0 };
					if (name == "one_sphere.obj")
						write_sphere(file, "Left", { 296.0, -200.0, 100.0 }, 2.0, vertex_count);
					else
					{
						const std::string left = name == "two_spheres.obj" ? "Left" : "Bone (calcium)";
						write_sphere(file, left, { 2960.0, -2000.0, 1000.0 }, 20.0, vertex_count);
						write_sphere(file, "Right", { 3040.0, -2000.0, 1000.0 }, 20.0, vertex_count);
					}
					are_written = are_written && file.flush();
				}
				std::ofstream materials{ folder / "spheres.mtl" };
				materials << "newmtl Bone (calcium)\nKd 0 0 1\nnewmtl Left\nKd 1 0 0\nnewmtl Right\nKd 0 1 0\n"; // the order of the parts
				std::ofstream box{ folder / "open_box.obj" };
				box << "v 0 0 0\nv 3 0 0\nv 3 4 0\nv 0 4 0\nv 0 0 5\nv 3 0 5\nv 3 4 5\nv 0 4 5\n"
					   "f 1 4 3 2\nf 5 6 7 8\nf 1 2 6 5\nf 2 3 7 6\nf 1 5 8 4\n";
				std::ofstream collada{ folder / "tetrahedron.dae" };
				collada << R"(<?xml version="1.0"?>
<COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.1">
<asset><unit name="millimeter" meter="0.001"/><up_axis>Y_UP</up_axis></asset>
<library_geometries><geometry id="shape"><mesh>
<source id="points"><float_array id="values" count="12">0 0 0 60 0 0 0 40 0 0 0 20</float_array>
<technique_common><accessor source="#values" count="4" stride="3">
<param name="X" type="float"/><param name="Y" type="float"/><param name="Z" type="float"/></accessor></technique_common></source>
<vertices id="corners"><input semantic="POSITION" source="#points"/></vertices>
<triangles count="4"><input semantic="VERTEX" source="#corners" offset="0"/><p>0 2 1 0 1 3 0 3 2 1 2 3</p></triangles>
</mesh></geometry></library_geometries>
<library_visual_scenes><visual_scene id="scene"><node><instance_geometry url="#shape"/></node></visual_scene></library_visual_scenes>
<scene><instance_visual_scene url="#scene"/></scene>
</COLLADA>
)";
				are_written = are_written && materials.flush() && box.flush() && collada.flush();
			}
			catch (const std::exception&)
			{
				are_written = false;
			}
		}
		Model_Test_Files(const Model_Test_Files&)            = delete; // copy constructor (the object owns its folder)
		Model_Test_Files& operator=(const Model_Test_Files&) = delete; // copy assignment operator
		~Model_Test_Files()
		{
			std::error_code error;
			std::filesystem::remove_all(folder.parent_path(), error);
		}

		// Returns a file of the folder (the folder without a name), and its path in UTF-8
		std::filesystem::path get_file(const char* name = "") const { return *name == 0 ? folder : folder / name; }
		std::string           get_path(const char* name) const
		{
			const std::u8string path = get_file(name).u8string();
			return { path.begin(), path.end() };
		}

		// Returns whether every file could be written
		bool get_are_written() const { return are_written; }

	private:
		std::filesystem::path folder;
		bool                  are_written{ true };
	};

	// Returns whether the image is the one of the two spheres of the files: behind the centre of each one, 4 cm of its material, and
	// nothing between them. The centre of the model is given
	bool is_image_of_spheres(const Xray_View& view, const glm::vec3& centre, double left_attenuation, double right_attenuation)
	{
		const double left   = view.get_transmission_at({ centre.x - 4.0f, centre.y, centre.z });
		const double middle = view.get_transmission_at({ centre.x, centre.y, centre.z });
		const double right  = view.get_transmission_at({ centre.x + 4.0f, centre.y, centre.z });
		const double left_expected{ std::exp(-left_attenuation * 4.0) }, right_expected{ std::exp(-right_attenuation * 4.0) };
		std::cout << "[INFO::SIMULATOR_GUI::is_image_of_spheres] transmission " << left << " (expected " << left_expected << "), " << middle
				  << " (expected 1), and " << right << " (expected " << right_expected << ")" << std::endl;
		return view.get_is_image_valid() && view.get_error().empty() && middle > 0.999 &&
			std::abs(left - left_expected) <= 0.02 * left_expected && std::abs(right - right_expected) <= 0.02 * right_expected;
	}

	// Captures the values of the OpenGL state that the X-ray library may change, with their names
	std::vector<std::pair<std::string, GLint>> capture_gl_state()
	{
		std::vector<std::pair<std::string, GLint>> state;
		const auto                                 capture = [&state](const std::string& name, GLenum parameter, int count = 1) {
			GLint values[4]{};
			glGetIntegerv(parameter, values);
			for (int i = 0; i < count; ++i) state.emplace_back(name + (count > 1 ? "[" + std::to_string(i) + "]" : ""), values[i]);
		};

		capture("draw framebuffer", GL_DRAW_FRAMEBUFFER_BINDING);
		capture("read framebuffer", GL_READ_FRAMEBUFFER_BINDING);
		capture("viewport", GL_VIEWPORT, 4);
		capture("scissor box", GL_SCISSOR_BOX, 4);
		capture("program", GL_CURRENT_PROGRAM);
		capture("vertex array", GL_VERTEX_ARRAY_BINDING);
		capture("array buffer", GL_ARRAY_BUFFER_BINDING);
		capture("active texture", GL_ACTIVE_TEXTURE);
		capture("depth function", GL_DEPTH_FUNC);
		capture("cull face mode", GL_CULL_FACE_MODE);
		capture("front face", GL_FRONT_FACE);
		capture("blend source (RGB)", GL_BLEND_SRC_RGB);
		capture("blend destination (RGB)", GL_BLEND_DST_RGB);
		capture("polygon mode", GL_POLYGON_MODE, 2);
		for (const GLenum capability : { GL_DEPTH_TEST, GL_BLEND, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST })
			state.emplace_back("capability " + std::to_string(capability), glIsEnabled(capability));
		GLboolean depth_mask{ GL_TRUE };
		glGetBooleanv(GL_DEPTH_WRITEMASK, &depth_mask);
		state.emplace_back("depth mask", depth_mask);

		// the 2D texture bound to each of the first texture units
		GLint active_texture{ 0 };
		glGetIntegerv(GL_ACTIVE_TEXTURE, &active_texture);
		for (GLuint unit = 0; unit < 8; ++unit)
		{
			GLint texture{ 0 };
			glActiveTexture(GL_TEXTURE0 + unit);
			glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
			state.emplace_back("texture 2D of unit " + std::to_string(unit), texture);
		}
		glActiveTexture(static_cast<GLenum>(active_texture));

		return state;
	}

	// Cube of the given side centred at the origin, with the triangles in counter-clockwise order seen from outside
	Xray_Mesh make_cube(const std::string& name, float side, const Xray_Material& material)
	{
		const float h{ side / 2.0f };

		Xray_Mesh mesh;
		mesh.name      = name;
		mesh.material  = material;
		mesh.positions = { -h, -h, -h, h, -h, -h, h, h, -h, -h, h, -h, -h, -h, h, h, -h, h, h, h, h, -h, h, h };
		mesh.indices   = { 0, 2, 1, 0, 3, 2,   // back (-z)
						   4, 5, 6, 4, 6, 7,   // front (+z)
						   0, 4, 7, 0, 7, 3,   // left (-x)
						   1, 2, 6, 1, 6, 5,   // right (+x)
						   0, 1, 5, 0, 5, 4,   // bottom (-y)
						   3, 7, 6, 3, 6, 2 }; // top (+y)
		return mesh;
	}

	// Mean of the pixels of the square of the given side whose lower left corner is (x, y)
	double mean_of_block(const Xray_Image& image, unsigned int x, unsigned int y, unsigned int side)
	{
		double sum{ 0.0 };
		for (unsigned int row = y; row < y + side; ++row)
			for (unsigned int column = x; column < x + side; ++column)
				sum += image.pixels[static_cast<std::size_t>(row) * image.width + column];
		return sum / (static_cast<double>(side) * side);
	}

	// Checks that what the adapter changes in place gives the image of a new adapter: the material and the transform of a mesh, the
	// beam and the detector, then another number of pixels (wider than high, from a square detector), and the removal of meshes. Returns an
	// empty string if it does, or the reason of the failure. No other adapter may be alive: the library keeps one graphics context
	std::string check_in_place_updates(const Xray_Beam& beam, const Xray_Detector& detector)
	{
		const Xray_Material aluminium{ "Al", 2.699 };

		// a translation of 30 mm along x, in the column-major order of OpenGL
		const std::array<float, 16> translation{ 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,  1.0f, 0.0f, 0.0f,
												 0.0f, 0.0f, 1.0f, 0.0f, 30.0f, 0.0f, 0.0f, 1.0f };

		Xray_Beam changed_beam         = beam;
		changed_beam.energy            = 60.0;
		changed_beam.photons_per_pixel = 500.0;
		changed_beam.source_position   = { 0.0, 0.0, -1200.0 };

		Xray_Detector changed_detector = detector;
		changed_detector.position      = { 0.0, 0.0, 600.0 };
		changed_detector.pixel_size    = 2.5;

		// the new number of pixels: wider and lower than the square detector of the self-test
		Xray_Detector resized_detector    = changed_detector;
		resized_detector.width_in_pixels  = detector.width_in_pixels + 64;
		resized_detector.height_in_pixels = detector.height_in_pixels / 2;

		Xray_Image first;
		Xray_Image moved;
		Xray_Image updated;
		Xray_Image resized;
		Xray_Image fresh;
		Xray_Image three_cubes;
		Xray_Image after_removal;
		Xray_Image after_empty;
		Xray_Image fresh_resized;
		{
			Gvxr_Adapter  adapter;
			std::uint32_t cube_id{ 0 };
			std::string   error = adapter.initialise(beam, detector);
			if (error.empty())
				error = adapter.add_mesh(make_cube("Cube", 100.0f, Xray_Material{ "H2O", 1.0 }), cube_id);
			if (error.empty())
				error = adapter.compute_image(first);
			if (error.empty())
				error = adapter.set_mesh_material(cube_id, aluminium);
			if (error.empty())
				error = adapter.set_mesh_transform(cube_id, translation);
			if (error.empty())
				error = adapter.compute_image(moved);
			if (error.empty())
				error = adapter.update_beam(changed_beam);
			if (error.empty())
				error = adapter.update_detector(changed_detector);
			if (error.empty())
				error = adapter.compute_image(updated);
			if (error.empty())
				error = adapter.update_detector(resized_detector);
			if (error.empty())
				error = adapter.compute_image(resized);
			if (!error.empty())
				return "In place: " + error;

			Xray_Detector empty_detector   = detector;
			empty_detector.width_in_pixels = 0;
			if (adapter.update_detector(empty_detector).empty())
				return "A detector without pixels was accepted in place";
			if (adapter.set_mesh_transform(cube_id + 1, translation).empty() || adapter.set_mesh_material(cube_id + 1, aluminium).empty() ||
				adapter.remove_mesh(cube_id + 1).empty())
				return "A mesh that does not exist was accepted";
		}

		{ // the meshes that are removed: with an iron cube before the water cube and an aluminium one after it, both removed, the image is
		  // the first one again. The identifiers of the removed meshes are not used again, and an empty adapter takes a new mesh
			Gvxr_Adapter    adapter;
			std::uint32_t   iron_id{ 0 }, water_id{ 0 }, aluminium_id{ 0 }, last_id{ 0 };
			const Xray_Mesh water = make_cube("Water cube", 100.0f, Xray_Material{ "H2O", 1.0 });
			std::string     error = adapter.initialise(beam, detector);
			if (error.empty())
				error = adapter.add_mesh(make_cube("Iron cube", 40.0f, Xray_Material{ "Fe", 7.874 }), iron_id);
			if (error.empty())
				error = adapter.add_mesh(water, water_id);
			if (error.empty())
				error = adapter.add_mesh(make_cube("Aluminium cube", 60.0f, aluminium), aluminium_id);
			if (error.empty())
				error = adapter.compute_image(three_cubes);
			if (error.empty())
				error = adapter.remove_mesh(iron_id);
			if (error.empty())
				error = adapter.remove_mesh(aluminium_id);
			if (error.empty())
				error = adapter.compute_image(after_removal);
			if (!error.empty())
				return "Removal: " + error;
			if (adapter.get_timings().mesh_count != 1)
				return "The adapter should count one mesh after the removal of two";
			if (adapter.remove_mesh(iron_id).empty() || adapter.set_mesh_transform(aluminium_id, translation).empty() ||
				adapter.set_mesh_material(iron_id, aluminium).empty())
				return "A mesh that was removed was accepted";

			Xray_Image no_image;
			error = adapter.remove_mesh(water_id);
			if (error.empty() && adapter.compute_image(no_image).empty())
				return "An image without a mesh was accepted";
			if (error.empty())
				error = adapter.add_mesh(water, last_id);
			if (error.empty())
				error = adapter.compute_image(after_empty);
			if (!error.empty())
				return "Removal of the last mesh: " + error;
			if (iron_id == 0 || last_id == iron_id || last_id == water_id || last_id == aluminium_id)
				return "The identifier of a removed mesh was used again";
		}

		{ // the same state, built from scratch: an aluminium cube moved 30 mm along x in its positions, and the changed beam and detector
			Xray_Mesh cube = make_cube("Cube", 100.0f, aluminium);
			for (std::size_t i = 0; i < cube.positions.size(); i += 3) cube.positions[i] += 30.0f;

			Gvxr_Adapter  adapter;
			std::uint32_t cube_id{ 0 };
			std::string   error = adapter.initialise(changed_beam, changed_detector);
			if (error.empty())
				error = adapter.add_mesh(cube, cube_id);
			if (error.empty())
				error = adapter.compute_image(fresh);
			if (!error.empty())
				return "New adapter: " + error;
		}

		{ // the same, with the new number of pixels from the start
			Xray_Mesh cube = make_cube("Cube", 100.0f, aluminium);
			for (std::size_t i = 0; i < cube.positions.size(); i += 3) cube.positions[i] += 30.0f;

			Gvxr_Adapter  adapter;
			std::uint32_t cube_id{ 0 };
			std::string   error = adapter.initialise(changed_beam, resized_detector);
			if (error.empty())
				error = adapter.add_mesh(cube, cube_id);
			if (error.empty())
				error = adapter.compute_image(fresh_resized);
			if (!error.empty())
				return "New adapter with the new number of pixels: " + error;
		}

		const auto largest_difference = [](const Xray_Image& a, const Xray_Image& b) {
			float difference{ 0.0f };
			for (std::size_t i = 0; i < a.pixels.size() && i < b.pixels.size(); ++i)
				difference = std::max(difference, std::abs(a.pixels[i] - b.pixels[i]));
			return difference;
		};
		if (first.pixels.size() != moved.pixels.size() || updated.pixels.size() != fresh.pixels.size() || fresh.pixels.empty())
			return "The images have different sizes";
		if (resized.width != resized_detector.width_in_pixels || resized.height != resized_detector.height_in_pixels ||
			fresh_resized.width != resized.width || fresh_resized.height != resized.height)
			return "The image of the new number of pixels has the wrong size";

		// the value of the beam is the one of the pixels beside the cube, for each energy and number of photons
		const float beam_value       = fresh.beam_value;
		const float first_beam_value = first.beam_value;
		for (const Xray_Image* image : { &first, &updated, &resized, &fresh })
		{
			const float brightest = *std::max_element(image->pixels.begin(), image->pixels.end());
			if (!(image->beam_value > 0.0f) || !(std::abs(brightest - image->beam_value) <= 1.0e-3f * image->beam_value))
				return "The value of the beam is " + std::to_string(image->beam_value) + ", and the one of the pixels beside the cube is " +
					std::to_string(brightest);
		}
		std::cout << "[INFO::SIMULATOR_GUI::run_xray_self_test] the changes in place differ from a new adapter by "
				  << largest_difference(updated, fresh) << " (the unattenuated beam is " << beam_value
				  << "), and the change of the material and of the transform changes the first image by "
				  << largest_difference(first, moved) << " (the unattenuated beam was " << first_beam_value
				  << "), and the image resized in place to " << resized.width << " by " << resized.height
				  << " pixels differs from a new adapter by " << largest_difference(resized, fresh_resized) << std::endl;
		if (!(largest_difference(first, moved) > 0.05f * first_beam_value))
			return "The change of the material and of the transform did not change the image";
		if (!(largest_difference(updated, fresh) <= 1.0e-3f * beam_value))
			return "The image updated in place is not the one of a new adapter";
		if (!(largest_difference(resized, fresh_resized) <= 1.0e-3f * beam_value))
			return "The image resized in place is not the one of a new adapter";

		if (three_cubes.pixels.size() != first.pixels.size() || after_removal.pixels.size() != first.pixels.size() ||
			after_empty.pixels.size() != first.pixels.size())
			return "The images of the removal have different sizes";
		std::cout << "[INFO::SIMULATOR_GUI::run_xray_self_test] two cubes more change the first image by "
				  << largest_difference(first, three_cubes) << ", and it differs by " << largest_difference(first, after_removal)
				  << " after they are removed, and by " << largest_difference(first, after_empty)
				  << " after the last mesh is removed and added again" << std::endl;
		if (!(largest_difference(first, three_cubes) > 0.05f * first_beam_value))
			return "The meshes that were added did not change the image";
		if (!(largest_difference(first, after_removal) <= 1.0e-3f * first_beam_value) ||
			!(largest_difference(first, after_empty) <= 1.0e-3f * first_beam_value))
			return "The image after a removal is not the one without the removed meshes";

		return "";
	}
} // namespace
#endif

#ifdef XRSIM_HAS_XRAY
// The state of run_model_window_test between its frames
struct Model_Window_Test
{
	Model_Test_Files          files;
	std::vector<Scene_Object> original;           // the objects of the scene before the test
	std::uint64_t             revision{ 0 };      // of the scene before the test
	int                       step{ 0 };          // the last one that was done
	int                       shown_frames{ 0 };  // the frames that said what the window was doing
	int                       waited_frames{ 0 }; // the frames of the work that is going on
};
#endif

// Constructors
// ------------
Simulator_Gui::Simulator_Gui(std::shared_ptr<Scene> scene, bool run_xray_self_test, bool run_xray_view_test, bool run_model_test) :
	scene{ std::move(scene) },
	scene_sync{ this->scene ? std::make_unique<Scene_Sync>(this->scene) : nullptr },
	model_window{ this->scene ? std::make_unique<Model_Window>(*this->scene, *scene_sync) : nullptr },
	is_xray_self_test_requested{ run_xray_self_test },
	is_scene_change_test_requested{ run_xray_view_test && this->scene },
	is_model_file_test_requested{ run_model_test && this->scene }
{
#ifdef XRSIM_HAS_XRAY
	xray_view    = std::make_unique<Xray_View>(this->scene, scene_sync.get(), run_xray_view_test);
	tube_display = std::make_unique<Tube_Display>();
#else
	static_cast<void>(run_xray_view_test);
#endif
}

// Destructor
// ----------
Simulator_Gui::~Simulator_Gui() = default;

// Public Methods
// --------------
void Simulator_Gui::draw()
{
#ifdef XRSIM_HAS_XRAY
	if (is_xray_self_test_requested)
	{ // the self-test runs once, in the first frame, when the context of the window is current
		is_xray_self_test_requested = false;
		run_xray_self_test();
	}
#endif

	// set the position and size explicitly, so that the window is visible from the first frame
	ImGui::SetNextWindowPos(ImVec2{ 20.0f, 20.0f });
	ImGui::SetNextWindowSize(ImVec2{ 360.0f, 80.0f });
	ImGui::Begin("XRSim");
	ImGui::TextWrapped("Projectional radiography simulator"); // wraps at the edge of the window, whatever its size
	ImGui::End();

	// a model that is added in this frame is in the scene, and in the X-ray image, before they are drawn
	if (model_window)
		model_window->draw();

	draw_scene_window();

#ifdef XRSIM_HAS_XRAY
	// the X-ray image of the scene: a window next to the 3D view, or the background of the whole window
	if (xray_view)
		xray_view->draw();
#endif

	// the Engine's mouse camera works only where the 3D view is seen: after the X-ray window, whose checkbox can hide the 3D view in
	// this frame, so that no event of the next frame moves a hidden camera
	update_camera();

#ifdef XRSIM_HAS_XRAY
	if (xray_view)
	{
		// the tube, the detector, and the edges of the beam follow the setup that the user chooses, before the Engine draws the scene
		tube_display->update(xray_view->get_setup(), xray_view->get_is_tube_shown(), xray_view->get_tube_style());

		// after the checks of the first image, the changes of the scene are checked once
		if (is_scene_change_test_requested && xray_view->get_is_check_passed())
		{
			is_scene_change_test_requested = false;
			run_scene_change_test();
			run_object_list_test();
			run_model_test();
			selection_test_stage = 1;
		}
		if (is_model_file_test_requested)
		{ // once, after the first image, when the X-ray scene has the objects of the default scene
			is_model_file_test_requested = false;
			run_model_file_test();
			model_window_test           = std::make_unique<Model_Window_Test>();
			model_window_test->original = scene->get_objects();
			model_window_test->revision = scene->get_revision();
		}
		else if (model_window_test)
		{
			run_model_window_test();
		}
		if (selection_test_stage > 0)
			run_selection_test();
		if (is_camera_test_requested)
			run_camera_test();
		if (is_tube_display_test_requested)
			run_tube_display_test();
		if (beam_click_test_stage > 0)
			run_beam_click_test();
		if (single_view_test_stage > 0)
			run_single_view_test();
	}
#endif
}

void Simulator_Gui::set_node_ids(std::vector<std::uint32_t> node_ids)
{
	if (scene_sync)
		scene_sync->set_node_ids(std::move(node_ids));
}

std::string Simulator_Gui::load_model(const std::string& path, float millimetres_per_unit)
{
	return scene_sync ? Model_Loader::load(*scene_sync, path, millimetres_per_unit).error : "There is no scene";
}

// Private Methods
// ---------------
void Simulator_Gui::draw_scene_window()
{
	if (!scene)
		return;

	// the nodes follow the scene (and the scene follows the nodes that the user deleted in the Engine)
	if (scene_sync)
		scene_sync->update();
	const std::optional<std::size_t> selected = scene_sync ? scene_sync->get_selected_object() : std::nullopt;

	// high enough for the panel of a model with a long list of parts and a warning, beside the objects of the default scene
	ImGui::SetNextWindowPos(ImVec2{ 20.0f, 110.0f }, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2{ 520.0f, 600.0f }, ImGuiCond_FirstUseEver);
	ImGui::Begin("Scene");

	if (ImGui::Button("Open model..."))
		model_window->open_file_dialog();
	ImGui::SetItemTooltip("Opens a model file (OBJ, STL, PLY, glTF, FBX, and others)");

	// the objects of the scene: the name, the shape, the material (or that its parts have several), and the position in centimetres; the
	// row of the selected object has a colour
	const std::vector<Scene_Material>& materials = Scene_Material_Table::get_materials();
	if (ImGui::BeginTable("Objects", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders))
	{
		ImGui::TableSetupColumn("Name");
		ImGui::TableSetupColumn("Shape");
		ImGui::TableSetupColumn("Material");
		ImGui::TableSetupColumn("Position (cm)");
		ImGui::TableHeadersRow();

		const std::vector<Scene_Object>& objects = scene->get_objects();
		for (std::size_t i = 0; i < objects.size(); ++i)
		{
			const Scene_Object& object = objects[i];
			ImGui::TableNextRow();
			if (selected && *selected == i)
				ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, IM_COL32(0, 130, 150, 120));
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(object.name.c_str());
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(Scene::get_shape_type_name(object.type));
			ImGui::TableNextColumn();
			const std::optional<std::size_t> material_index = Scene::get_common_material(object);
			ImGui::TextUnformatted(material_index ? materials[*material_index].name.c_str() : SEVERAL_MATERIALS);
			ImGui::TableNextColumn();
			ImGui::Text("%.1f, %.1f, %.1f", object.position[0], object.position[1], object.position[2]);
		}
		ImGui::EndTable();
	}

	// the selected object: its data, its materials, and its transform (a click on an object of the 3D view selects it)
	ImGui::Separator();
	if (!selected)
	{
		ImGui::TextWrapped("No object is selected. Click an object in the 3D view to select it.");
	}
	else
	{
		const Scene_Object& object = scene->get_objects()[*selected];
		ImGui::TextWrapped("Selected: %s (%s)", object.name.c_str(), Scene::get_shape_type_name(object.type));

		if (object.type == Shape_Type::MODEL)
		{
			const std::array<float, 3>  size = Scene::get_size(object);
			const std::shared_ptr<Node> node = scene_sync->get_node(*selected);
			ImGui::TextWrapped("File: %s", object.file_path.c_str());
			ImGui::TextWrapped(
				"%zu triangles, %.4g by %.4g by %.4g cm",
				node ? Model_Geometry::count_triangles(*node) : 0,
				size[0],
				size[1],
				size[2]);
		}

		draw_materials(*selected);
		if (scene_sync)
			scene_sync->update(); // the colours of the new materials, in this frame

		// the transform of the object: drag fields with a fine step per pixel (1 mm, 0.2 degrees, and 0.005 of scale; Shift drags 10 times
		// faster, Alt 100 times slower, and a double click or Ctrl+click types a value) that keep every value within the limits of the
		// scene; the nodes and the X-ray image follow the scene (see Scene_Sync and Xray_View)
		const int            clamp_flag = ImGuiSliderFlags_AlwaysClamp;
		std::array<float, 3> position   = object.position;
		std::array<float, 3> rotation   = object.rotation;
		std::array<float, 3> scale      = object.scale;
		if (ImGui::DragFloat3("Position (cm)", position.data(), 0.1f, Scene::MIN_POSITION, Scene::MAX_POSITION, "%.1f", clamp_flag))
			scene->set_object_position(*selected, position);
		if (ImGui::DragFloat3("Rotation (degrees)", rotation.data(), 0.2f, Scene::MIN_ROTATION, Scene::MAX_ROTATION, "%.1f", clamp_flag))
			scene->set_object_rotation(*selected, rotation);
		if (ImGui::DragFloat3("Scale", scale.data(), 0.005f, Scene::MIN_SCALE, Scene::MAX_SCALE, "%.3f", clamp_flag))
			scene->set_object_scale(*selected, scale);
	}

	ImGui::End();
}

void Simulator_Gui::draw_materials(std::size_t object_index)
{
	const Scene_Object& object     = scene->get_objects()[object_index]; // it stays where it is: only its materials change here
	const std::size_t   part_count = object.parts.size();
	const bool          has_a_list = part_count > 1;
	constexpr ImVec4    WARNING_COLOUR{ 1.0f, 0.75f, 0.3f, 1.0f };

	// one material for the whole object; the nodes and the X-ray image follow the scene (see Scene_Sync and Xray_View)
	const bool is_assumed = !has_a_list && object.parts.front().is_material_assumed;
	if (const auto chosen = draw_material_combo(has_a_list ? "All the parts" : "Material", Scene::get_common_material(object), is_assumed))
		scene->set_object_material(object_index, *chosen);
	if (has_a_list)
		ImGui::SetItemTooltip("Gives every part the same material, in place of the one that it has");
	if (const std::optional<std::size_t> common = Scene::get_common_material(object))
	{
		const Xray_Material& material = Scene_Material_Table::get_materials()[*common].xray;
		ImGui::TextWrapped("X-ray material: %s, %.3g g/cm3", material.compound.c_str(), material.density);
	}
	else // a line too, so that the list does not move under the mouse when the first part changes
		ImGui::TextUnformatted("X-ray material: not the same in all the parts");

	// what the user has to know before the list, which can hide the part concerned
	const std::size_t assumed_count = Scene::count_assumed_materials(object);
	if (assumed_count == part_count && has_a_list)
		ImGui::TextWrapped("The file does not say what the parts are made of: their materials were assumed. Choose them in the list");
	else if (assumed_count > 0 && has_a_list)
		ImGui::TextWrapped(
			"Parts whose material was assumed, because the file does not say it: %zu of %zu. Choose it in the list",
			assumed_count,
			part_count);
	else if (assumed_count > 0)
		ImGui::TextWrapped("The file does not say what the model is made of: this material was assumed. Choose one above");

	std::vector<std::string> warnings; // of each part (none if the X-ray image does not have the object)
#ifdef XRSIM_HAS_XRAY
	if (xray_view)
		warnings = xray_view->get_part_warnings(object.id);
#endif
	warnings.resize(part_count);
	const std::ptrdiff_t clear_count = std::count(warnings.begin(), warnings.end(), std::string{});
	const std::size_t    wrong_count = part_count - static_cast<std::size_t>(clear_count);
	ImGui::PushStyleColor(ImGuiCol_Text, WARNING_COLOUR);
	if (wrong_count > 0 && has_a_list)
		ImGui::TextWrapped("The X-ray image can be wrong behind %zu of the %zu parts: the list says why", wrong_count, part_count);
	else if (wrong_count > 0)
		ImGui::TextWrapped("The X-ray image can be wrong: %s", warnings.front().c_str());
	ImGui::PopStyleColor();
	if (!has_a_list)
		return;

	// the list: the number and the name of each part, its warning, and its material. It is as high as its rows, up to a limit
	const float row_height = ImGui::GetFrameHeight() + 2.0f * ImGui::GetStyle().CellPadding.y;
	const float max_height = VISIBLE_PARTS * row_height + 2.0f * ImGui::GetStyle().WindowPadding.y;
	ImGui::PushID(static_cast<int>(object.id)); // each object has its own place in the list
	ImGui::SetNextWindowSizeConstraints(ImVec2{ 0.0f, 0.0f }, ImVec2{ FLT_MAX, max_height });
	if (ImGui::BeginChild("Parts", ImVec2{ 0.0f, 0.0f }, ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY) &&
		ImGui::BeginTable("Parts", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchSame))
	{ // the columns share the width: in a window that takes the size of its contents, they would be as narrow as a letter
		for (std::size_t i = 0; i < part_count; ++i)
		{
			const Object_Part& part = object.parts[i];
			ImGui::PushID(static_cast<int>(i));
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::AlignTextToFramePadding();
			ImGui::TextWrapped("%zu. %s", i + 1, part.name.empty() ? "(without a name)" : part.name.c_str());
			if (!warnings[i].empty())
			{
				ImGui::PushStyleColor(ImGuiCol_Text, WARNING_COLOUR);
				ImGui::TextWrapped("%s", warnings[i].c_str());
				ImGui::PopStyleColor();
			}
			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN); // the whole column
			if (const auto chosen = draw_material_combo("##Material", part.material_index, part.is_material_assumed))
				scene->set_part_material(object_index, i, *chosen);
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	ImGui::EndChild();
	ImGui::PopID();
}

void Simulator_Gui::update_camera()
{
	Core* engine = Core::get_instance();
	if (!engine || !engine->get_input_manager())
		return;

	// the mouse moves the 3D view only where the 3D view is seen: not over a window of the GUI, and not in the single X-ray view, where
	// a drag that is going on also ends (the Engine ends a drag at the release of its button, and a release of a button that has no
	// drag does nothing), so the hidden camera does not move and a drag starts again only at a new press over the 3D view
	bool is_over_view = !ImGui::GetIO().WantCaptureMouse;
#ifdef XRSIM_HAS_XRAY
	if (xray_view && xray_view->get_is_single_view())
	{
		is_over_view = false;
		engine->get_input_manager()->mouse_button_callback("RMB_RELEASED");
		engine->get_input_manager()->mouse_button_callback("MIDDLE_RELEASED");
	}
#endif

	// the Engine starts a drag or dollies only while its control is enabled; the events of this frame were handled before the GUI is
	// drawn, so the setting applies to the events of the next frame, as in the Engine's own application
	engine->get_input_manager()->set_camera_control_enabled(is_over_view);
}

void Simulator_Gui::run_scene_change_test()
{
#ifdef XRSIM_HAS_XRAY
	const auto fail = [](const std::string& reason) {
		std::cerr << "[ERROR::SIMULATOR_GUI::run_scene_change_test] " << reason << std::endl;
	};

	Core* engine = Core::get_instance();
	if (!scene || !scene_sync || !xray_view || !engine || !engine->get_node_manager() || !engine->get_selection_manager())
	{
		fail("The scene, the nodes, or the X-ray view are not ready");
		return;
	}

	const auto find_object = [this](const std::string& name) {
		const std::vector<Scene_Object>& objects = scene->get_objects();
		for (std::size_t i = 0; i < objects.size(); ++i)
		{
			if (objects[i].name == name)
				return i;
		}
		return objects.size();
	};
	const std::size_t water     = find_object("Water Sphere");
	const std::size_t iron      = find_object("Iron Sphere");
	const std::size_t count     = scene->get_objects().size();
	const std::size_t aluminium = Scene_Material_Table::find("Aluminium");
	if (water == count || iron == count || aluminium == Scene_Material_Table::get_materials().size())
	{
		fail("The default scene has not the water sphere, the iron sphere, or the aluminium");
		return;
	}

	// a new material: the node takes its colour and the X-ray image takes it in place (aluminium attenuates more than water)
	const float  water_x      = scene->get_objects()[water].position[0];
	const float  water_y      = scene->get_objects()[water].position[1];
	const double water_before = xray_view->get_transmission_at(water_x, water_y);
	scene->set_part_material(water, 0, aluminium);
	scene_sync->update();
	xray_view->update_scene();

	const std::shared_ptr<Node> water_node = engine->get_node_manager()->get_node_by_id(scene_sync->get_node_id(water));
	if (!water_node)
	{
		fail("The node of the water sphere does not exist");
		return;
	}
	const std::array<float, 4>& albedo = Scene_Material_Table::get_materials()[aluminium].albedo;
	if (Scene_Builder::get_node_colour(*engine, *water_node) != albedo)
	{
		fail("The node of the water sphere has not the colour of aluminium");
		return;
	}
	const double water_after = xray_view->get_transmission_at(water_x, water_y);
	std::cout << "[INFO::SIMULATOR_GUI::run_scene_change_test] transmission behind the sphere: " << water_before << " as water, "
			  << water_after << " as aluminium" << std::endl;
	if (!(water_before > 0.0 && water_after >= 0.0 && water_after < 0.5 * water_before))
	{
		fail("The X-ray image did not take the new material (aluminium should attenuate more than water)");
		return;
	}

	// a transform: the node moves, turns, and scales with the object, and the X-ray image follows in place
	const std::size_t cube = find_object("Aluminium Cube");
	if (cube == count)
	{
		fail("The default scene has not the aluminium cube");
		return;
	}
	const float                cube_x        = scene->get_objects()[cube].position[0];
	const float                cube_y        = scene->get_objects()[cube].position[1];
	const double               cube_before   = xray_view->get_transmission_at(cube_x, cube_y);
	const std::array<float, 3> cube_rotation = scene->get_objects()[cube].rotation;
	scene->set_object_position(cube, { cube_x, cube_y + 5.0f, 0.0f });
	scene->set_object_rotation(cube, { 0.0f, 60.0f, 15.0f });
	scene->set_object_scale(water, { 0.5f, 0.5f, 0.5f });
	scene_sync->update();
	xray_view->update_scene();

	const std::shared_ptr<Node> cube_node = engine->get_node_manager()->get_node_by_id(scene_sync->get_node_id(cube));
	if (!cube_node || !water_node)
	{
		fail("A node of the cube or of the sphere does not exist");
		return;
	}
	const glm::quat expected_rotation{ glm::radians(glm::vec3{ 0.0f, 60.0f, 15.0f }) };
	if (cube_node->get_position() != glm::vec3{ cube_x, cube_y + 5.0f, 0.0f } ||
		std::abs(glm::dot(cube_node->get_rotation(), expected_rotation)) < 0.9999f || water_node->get_scale() != glm::vec3{ 0.5f })
	{
		fail("The nodes did not take the position, the rotation, and the scale");
		return;
	}
	const double cube_after         = xray_view->get_transmission_at(cube_x, cube_y);
	const double cube_moved         = xray_view->get_transmission_at(cube_x, cube_y + 5.0f);
	const double water_when_smaller = xray_view->get_transmission_at(water_x, water_y);
	std::cout << "[INFO::SIMULATOR_GUI::run_scene_change_test] transmission where the cube was: " << cube_before << " before, "
			  << cube_after << " after it moved up 5 cm (" << cube_moved
			  << " at its new place); behind the sphere at half its size: " << water_when_smaller << std::endl;
	if (!(cube_after > 0.5 && cube_after > 10.0 * cube_before && cube_moved < 0.5))
	{
		fail("The X-ray image did not follow the movement of the cube");
		return;
	}
	if (!(water_when_smaller > 3.0 * water_after))
	{
		fail("The X-ray image did not follow the scale of the sphere");
		return;
	}
	const double difference = xray_view->measure_difference_with_new_adapter();
	std::cout << "[INFO::SIMULATOR_GUI::run_scene_change_test] the image updated in place differs from the one of a new adapter by "
			  << difference << " of the unattenuated beam" << std::endl;
	if (!(difference >= 0.0 && difference < 1.0e-3))
	{
		fail("The image updated in place is not the one of a new adapter");
		return;
	}

	// the detector plate through an object: no image is computed, the last one stays, and the reason is given; the object back
	// out of the way, the image is computed again
	scene->set_object_position(water, { 0.0f, 0.0f, 49.5f }); // the detector is 50 cm behind the plane z = 0
	scene_sync->update();
	xray_view->update_scene();
	const double      cube_while_stopped = xray_view->get_transmission_at(cube_x, cube_y + 5.0f);
	const std::string problem            = xray_view->get_geometry_problem();
	std::cout << "[INFO::SIMULATOR_GUI::run_scene_change_test] with the sphere on the detector plate: '" << problem << "'" << std::endl;
	if (problem.find("in front of the detector") == std::string::npos || cube_while_stopped != cube_moved)
	{
		fail("The sphere around the detector was not refused, or the last image did not stay");
		return;
	}
	scene->set_object_position(water, { water_x, water_y, 0.0f });
	scene_sync->update();
	xray_view->update_scene();
	if (!xray_view->get_geometry_problem().empty() || !(xray_view->get_transmission_at(water_x, water_y) > 0.0))
	{
		fail("The image was not computed again when the sphere left the detector");
		return;
	}

	// the cube and the sphere are put back, so that the click of the next test finds the cube at the centre of the 3D view
	scene->set_object_position(cube, { cube_x, cube_y, 0.0f });
	scene->set_object_rotation(cube, cube_rotation);
	scene->set_object_scale(water, { 1.0f, 1.0f, 1.0f });
	scene_sync->update();
	xray_view->update_scene();

	// a node deleted in the Engine, as the Delete key does for the selected node: the object leaves the scene and the X-ray image
	const float  iron_x      = scene->get_objects()[iron].position[0];
	const float  iron_y      = scene->get_objects()[iron].position[1];
	const double iron_before = xray_view->get_transmission_at(iron_x, iron_y);
	engine->get_selection_manager()->set_selected_node_id(scene_sync->get_node_id(iron));
	engine->get_selection_manager()->delete_selected(engine->get_node_manager().get());
	scene_sync->update();
	xray_view->update_scene();

	const double iron_after = xray_view->get_transmission_at(iron_x, iron_y);
	std::cout << "[INFO::SIMULATOR_GUI::run_scene_change_test] transmission where the iron sphere was: " << iron_before << " before, "
			  << iron_after << " after the node was deleted" << std::endl;
	if (scene->get_objects().size() != count - 1 || find_object("Iron Sphere") != count - 1)
	{
		fail("The deleted node did not remove its object from the scene");
		return;
	}
	if (scene_sync->get_selected_object().has_value())
	{
		fail("An object is still selected after the deletion");
		return;
	}
	if (!(iron_after > 0.5 && iron_after > 10.0 * iron_before))
	{
		fail("The X-ray image still shows the deleted object");
		return;
	}

	std::cout << "[SUCCESS::SIMULATOR_GUI::run_scene_change_test] The changes of a material and of a transform and the deletion of a "
				 "node reach the node, the scene, and the X-ray image"
			  << std::endl;
#endif
}

void Simulator_Gui::run_object_list_test()
{
#ifdef XRSIM_HAS_XRAY
	const auto fail = [](const std::string& reason) {
		std::cerr << "[ERROR::SIMULATOR_GUI::run_object_list_test] " << reason << std::endl;
	};

	Core* engine = Core::get_instance();
	if (!scene || !scene_sync || !xray_view || !engine || !engine->get_node_manager() || !engine->get_selection_manager() ||
		scene->get_objects().size() < 3)
	{
		fail("The scene (at least three objects), the nodes, or the X-ray view are not ready");
		return;
	}

	const std::vector<Scene_Object>      original   = scene->get_objects();
	const std::shared_ptr<Node_Manager>& nodes      = engine->get_node_manager();
	const std::size_t                    node_count = nodes->get_nodes("MODEL").size(); // the objects and the parts of the tube
	const auto                           check_step = [&](const std::string& step) {
		scene_sync->update();
		xray_view->update_scene();

		// the 3D view: one node for each object, with its name, and no other
		if (nodes->get_nodes("MODEL").size() != node_count - original.size() + scene->get_objects().size())
		{
			fail(step + ": the 3D view has " + std::to_string(nodes->get_nodes("MODEL").size()) + " models");
			return false;
		}
		for (std::size_t i = 0; i < scene->get_objects().size(); ++i)
		{
			const Scene_Object&         object = scene->get_objects()[i];
			const std::shared_ptr<Node> node   = nodes->get_node_by_id(scene_sync->get_node_id(i));
			if (!node || node->get_name().find(object.name) == std::string::npos ||
				node->get_position() != glm::vec3{ object.position[0], object.position[1], object.position[2] })
			{
				fail(step + ": '" + object.name + "' has not its node");
				return false;
			}
		}

		// the X-ray image: from the same adapter, and the one of a new adapter; the beam is clear where an object was removed
		if (!xray_view->get_error().empty() || !xray_view->get_is_image_valid() || !xray_view->get_was_updated_in_place())
		{
			fail(step + ": the X-ray image was not updated in place: " + xray_view->get_error());
			return false;
		}
		for (const Scene_Object& object : original)
		{
			const bool is_in_scene =
				std::any_of(scene->get_objects().begin(), scene->get_objects().end(), [&object](const Scene_Object& other) {
					return other.name == object.name;
				});
			const double transmission = xray_view->get_transmission_at(object.position);
			if (is_in_scene != (transmission < 0.5))
			{
				fail(step + ": the transmission at '" + object.name + "' is " + std::to_string(transmission));
				return false;
			}
		}
		const double difference = xray_view->measure_difference_with_new_adapter();
		std::cout << "[INFO::SIMULATOR_GUI::run_object_list_test] " << step << ": " << scene->get_objects().size()
				  << " objects, the image differs from the one of a new adapter by " << difference << " of the unattenuated beam"
				  << std::endl;
		if (!(difference >= 0.0 && difference < 1.0e-3))
		{
			fail(step + ": the image updated in place is not the one of a new adapter");
			return false;
		}
		return true;
	};

	// one object at a time: the first, a middle one, and the last one, each added again after it (at the end of the list)
	scene->remove_object(0);
	if (!check_step("the first object removed"))
		return;
	scene->add_object(original[0]);
	if (!check_step("the first object added again"))
		return;
	const Scene_Object middle = scene->get_objects()[1];
	scene->remove_object(1);
	if (!check_step("a middle object removed"))
		return;
	scene->add_object(middle);
	if (!check_step("the middle object added again"))
		return;
	const Scene_Object last = scene->get_objects().back();
	engine->get_selection_manager()->set_selected_node_id(scene_sync->get_node_id(scene->get_objects().size() - 1));
	scene->remove_object(scene->get_objects().size() - 1); // the selected object, whose node leaves the selection too
	if (!check_step("the last object removed"))
		return;
	if (engine->get_selection_manager()->get_selected_node_id() != 0)
	{
		fail("The node of a removed object is still selected");
		return;
	}

	// two changes in one update: an object removed and another one added (the number of objects stays the same)
	const Scene_Object other = scene->get_objects().front();
	scene->remove_object(0);
	scene->add_object(last);
	if (!check_step("an object removed and another one added in one update"))
		return;
	scene->add_object(other);

	// every object removed: no image, no node, and no error
	while (!scene->get_objects().empty()) scene->remove_object(0);
	scene_sync->update();
	xray_view->update_scene();
	if (!xray_view->get_error().empty() || xray_view->get_is_image_valid() ||
		nodes->get_nodes("MODEL").size() != node_count - original.size())
	{
		fail("A scene without objects should have no image, no node, and no error: " + xray_view->get_error());
		return;
	}

	// the objects as they were, in one update
	for (const Scene_Object& object : original) scene->add_object(object);
	if (!check_step("every object removed, and then added again"))
		return;

	std::cout << "[SUCCESS::SIMULATOR_GUI::run_object_list_test] The objects that are removed and added reach the nodes and the X-ray "
				 "image in place, and a scene without objects has no image and no error"
			  << std::endl;
#endif
}

void Simulator_Gui::run_model_test()
{
#ifdef XRSIM_HAS_XRAY
	const auto fail = [](const std::string& reason) {
		std::cerr << "[ERROR::SIMULATOR_GUI::run_model_test] " << reason << std::endl;
	};

	Core* engine = Core::get_instance();
	if (!scene || !scene_sync || !xray_view || !engine || !engine->get_node_manager() || !engine->get_selection_manager())
	{
		fail("The scene, the nodes, or the X-ray view are not ready");
		return;
	}

	const std::vector<Scene_Object>      original        = scene->get_objects();
	const std::shared_ptr<Node_Manager>& nodes           = engine->get_node_manager();
	const std::size_t                    other_nodes     = nodes->get_nodes("MODEL").size() - original.size(); // the parts of the tube
	const std::size_t                    water           = Scene_Material_Table::find("Water");
	const std::size_t                    aluminium       = Scene_Material_Table::find("Aluminium");
	const double                         water_expected  = std::exp(-WATER_ATTENUATION * 4.0); // through 4 cm
	const double                         metal_expected  = std::exp(-ALUMINIUM_ATTENUATION * 4.0);
	const double                         metal_when_half = std::exp(-ALUMINIUM_ATTENUATION * 2.0);

	const auto update = [this]() {
		scene_sync->update();
		xray_view->update_scene();
	};
	const auto is_near = [this](const std::array<float, 3>& point, double expected, double tolerance = 0.02) {
		return std::abs(xray_view->get_transmission_at(point) - expected) <= tolerance * expected;
	};
	const auto is_clear = [this](const std::array<float, 3>& point) {
		return xray_view->get_transmission_at(point) > 0.999;
	};

	// the reference: two spheres of 2 cm of radius, 8 cm apart, one of water and one of aluminium, as shapes of the scene
	while (!scene->get_objects().empty()) scene->remove_object(0);
	const std::array<float, 3> left{ -4.0f, 0.0f, 0.0f };
	const std::array<float, 3> right{ 4.0f, 0.0f, 0.0f };
	for (const auto& [name, position, material] : { std::tuple{ "Left", left, water }, std::tuple{ "Right", right, aluminium } })
	{
		Scene_Object sphere;
		sphere.name     = name;
		sphere.type     = Shape_Type::SPHERE;
		sphere.shape    = Shape_Factory::make_sphere(2.0f, 128, 64);
		sphere.position = position;
		sphere.parts    = { Object_Part{ "", material } };
		scene->add_object(sphere);
	}
	update();
	if (!xray_view->get_is_image_valid() || !xray_view->get_geometry_problem().empty())
	{
		fail("The image of the reference spheres is not valid");
		return;
	}
	const Xray_Image reference = xray_view->get_image();
	while (!scene->get_objects().empty()) scene->remove_object(0);
	update();

	// the same two spheres as a model of a file in metres, whose origin is more than 3 m away, with a third mesh between them that is not
	// made of whole triangles, as a file with lines gives it
	const glm::vec3 centre{ 3.0f, -2.0f, 1.0f };
	const Vertex    corner{ centre, { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f } };
	const auto      node = std::make_shared<Generated_Model>(
		"Generated model",
		std::vector<std::shared_ptr<Mesh>>{ make_sphere_mesh(centre - glm::vec3{ 0.04f, 0.0f, 0.0f }, 0.02f),
											make_sphere_mesh(centre + glm::vec3{ 0.04f, 0.0f, 0.0f }, 0.02f),
											std::make_shared<Mesh>(std::vector<Vertex>(4, corner), std::vector<GLuint>{ 0, 1, 2, 3 }) });
	Scene_Object model;
	model.name                 = "Two Spheres";
	model.type                 = Shape_Type::MODEL;
	model.file_path            = "generated";
	model.millimetres_per_unit = 1000.0f;
	model.bounds               = Model_Geometry::compute_bounds(*node);
	model.parts                = { { "Left", water }, { "Right", aluminium }, { "Lines", water } };

	Scene_Object two_parts = model;
	two_parts.parts.pop_back();
	Scene_Object without_unit         = model;
	without_unit.millimetres_per_unit = 0.0f;
	if (scene_sync->add_model(two_parts, node) != 0 || scene_sync->add_model(without_unit, node) != 0 ||
		scene_sync->add_model(model, nullptr) != 0 || !scene->get_objects().empty())
	{
		fail("A model with fewer parts than its node, without a unit, or without a node was accepted");
		return;
	}
	if (scene_sync->add_model(model, node) == 0)
	{
		fail("The model was refused");
		return;
	}
	update();
	if (!xray_view->get_error().empty() || !xray_view->get_is_image_valid() || !xray_view->get_was_updated_in_place() ||
		nodes->get_nodes("MODEL").size() != other_nodes + 1 || scene_sync->get_node(0) != node)
	{
		fail("The model has no node or no image, or its image was not updated in place: " + xray_view->get_error());
		return;
	}

	const Xray_Image& image = xray_view->get_image();
	if (image.pixels.size() != reference.pixels.size())
	{
		fail("The image of the model has another size than the one of the shapes");
		return;
	}
	float largest_difference{ 0.0f };
	for (std::size_t i = 0; i < image.pixels.size(); ++i)
		largest_difference = std::max(largest_difference, std::abs(image.pixels[i] - reference.pixels[i]));
	largest_difference /= reference.beam_value;
	std::cout << "[INFO::SIMULATOR_GUI::run_model_test] transmission behind the parts of the model: "
			  << xray_view->get_transmission_at(left) << " (water, expected " << water_expected << ") and "
			  << xray_view->get_transmission_at(right) << " (aluminium, expected " << metal_expected
			  << "); the image differs from the one of the shapes by " << largest_difference << " of the unattenuated beam" << std::endl;
	if (!is_near(left, water_expected) || !is_near(right, metal_expected) || !is_clear({ 0.0f, 0.0f, 0.0f }) ||
		!(largest_difference <= 1.0e-2f))
	{
		fail("The image of the model is not the one of its two spheres");
		return;
	}

	// a material of one part, and then of all of them: the image and the colours of the meshes follow
	const std::vector<Scene_Material>& materials   = Scene_Material_Table::get_materials();
	const auto                         has_colours = [&](std::size_t first, std::size_t second) {
		return Scene_Builder::get_node_colour(*engine, *node, 0) == materials[first].albedo &&
			Scene_Builder::get_node_colour(*engine, *node, 1) == materials[second].albedo;
	};
	const auto is_changed_only_behind = [this](const Xray_Image& before, bool is_right_part) {
		// the shadow of a part is in its half of the image, which has +x on its right. The pixels that change have to be in it, and most
		// of it has to change
		const Xray_Image& after = xray_view->get_image();
		if (after.pixels.size() != before.pixels.size())
			return false;
		std::size_t shadow_count{ 0 }, changed_count{ 0 };
		for (std::size_t i = 0; i < after.pixels.size(); ++i)
		{
			const bool is_in_shadow =
				(i % before.width >= before.width / 2) == is_right_part && before.pixels[i] < 0.9999f * before.beam_value;
			const bool is_changed = std::abs(after.pixels[i] - before.pixels[i]) > 1.0e-3f * before.beam_value;
			if (is_changed && !is_in_shadow)
				return false;
			shadow_count += is_in_shadow ? 1 : 0;
			changed_count += is_changed ? 1 : 0;
		}
		std::cout << "[INFO::SIMULATOR_GUI::run_model_test] a new material of the " << (is_right_part ? "right" : "left")
				  << " part changes " << changed_count << " of the " << shadow_count << " pixels behind it, and no other" << std::endl;
		return changed_count > shadow_count / 2;
	};
	const bool has_first_colours = has_colours(water, aluminium);
	Xray_Image before            = xray_view->get_image();
	scene->set_part_material(0, 1, water);
	update();
	if (!has_first_colours || !has_colours(water, water) || !is_near(left, water_expected) || !is_near(right, water_expected) ||
		!is_changed_only_behind(before, true))
	{
		fail("The second part did not take its new material alone");
		return;
	}
	before = xray_view->get_image();
	scene->set_part_material(0, 0, aluminium);
	update();
	if (!has_colours(aluminium, water) || !is_near(left, metal_expected) || !is_near(right, water_expected) ||
		!is_changed_only_behind(before, false))
	{
		fail("The first part did not take its new material alone");
		return;
	}
	scene->set_object_material(0, aluminium);
	update();
	if (!has_colours(aluminium, aluminium) || !is_near(left, metal_expected) || !is_near(right, metal_expected))
	{
		fail("The parts did not take the same material");
		return;
	}

	// the parts move together: at half their size, one above the other, 2 cm above and below the new centre (a pixel is bigger next to
	// the smaller spheres, so the image is a little less exact)
	scene->set_object_position(0, { 3.0f, 2.0f, 0.0f });
	scene->set_object_rotation(0, { 0.0f, 0.0f, 90.0f });
	scene->set_object_scale(0, { 0.5f, 0.5f, 0.5f });
	update();
	const Bounding_Box box       = node->get_world_bounding_box();
	const bool         is_placed = glm::length(box.get_center() - glm::vec3{ 3.0f, 2.0f, 0.0f }) < 0.01f &&
		glm::length(box.get_size() - glm::vec3{ 2.0f, 6.0f, 2.0f }) < 0.01f;
	const double difference = xray_view->measure_difference_with_new_adapter();
	std::cout << "[INFO::SIMULATOR_GUI::run_model_test] after the model is moved, turned, and scaled: transmission "
			  << xray_view->get_transmission_at({ 3.0f, 4.0f, 0.0f }) << " and " << xray_view->get_transmission_at({ 3.0f, 0.0f, 0.0f })
			  << " behind its parts (expected " << metal_when_half << "); the image differs from the one of a new adapter by " << difference
			  << " of the unattenuated beam" << std::endl;
	if (!is_placed || !is_near({ 3.0f, 4.0f, 0.0f }, metal_when_half, 0.03) || !is_near({ 3.0f, 0.0f, 0.0f }, metal_when_half, 0.03) ||
		!is_clear(left) || !is_clear({ 6.0f, 0.0f, 0.0f }))
	{
		fail("The parts of the model did not move, turn, and scale together");
		return;
	}
	if (!(difference >= 0.0 && difference < 1.0e-3))
	{
		fail("The image of the model updated in place is not the one of a new adapter");
		return;
	}

	// the user deletes the node: every part leaves the image
	engine->get_selection_manager()->set_selected_node_id(scene_sync->get_node_id(0));
	engine->get_selection_manager()->delete_selected(nodes.get());
	update();
	if (!scene->get_objects().empty() || xray_view->get_is_image_valid() || !xray_view->get_error().empty())
	{
		fail("The deleted model did not leave the scene and the image: " + xray_view->get_error());
		return;
	}

	// a model that is added to the scene without its node: there is nothing to show, so it leaves the scene, without an error
	scene->add_object(model);
	update();
	update();
	if (!scene->get_objects().empty() || xray_view->get_is_image_valid() || !xray_view->get_error().empty())
	{
		fail("A model without a node did not leave the scene: " + xray_view->get_error());
		return;
	}

	// the objects of before come back. A mesh of the model that had stayed in the X-ray scene would show in their image
	for (const Scene_Object& object : original) scene->add_object(object);
	update();
	const double difference_after = xray_view->get_is_image_valid() ? xray_view->measure_difference_with_new_adapter() : -1.0;
	if (!(difference_after >= 0.0 && difference_after < 1.0e-3) || nodes->get_nodes("MODEL").size() != other_nodes + original.size())
	{
		fail(
			"The objects of the scene were not put back, or a part of the model stayed in the image: it differs from the one of a new "
			"adapter by " +
			std::to_string(difference_after));
		return;
	}
	std::cout << "[SUCCESS::SIMULATOR_GUI::run_model_test] A model with several parts gives the image of the same shapes, and its parts "
				 "take their materials one by one and move and leave the scene together"
			  << std::endl;
#endif
}

void Simulator_Gui::run_model_file_test()
{
#ifdef XRSIM_HAS_XRAY
	const auto fail = [](const std::string& reason) {
		std::cerr << "[ERROR::SIMULATOR_GUI::run_model_file_test] " << reason << std::endl;
	};
	if (!scene || !scene_sync || !xray_view || !xray_view->get_is_image_valid())
	{
		fail("The scene, the nodes, or the first X-ray image are not ready");
		return;
	}

	const Model_Test_Files files;
	if (!files.get_are_written())
	{
		fail("The files of the test cannot be written");
		return;
	}

	const std::vector<Scene_Object> original  = scene->get_objects();
	const std::size_t               aluminium = Scene_Material_Table::find("Aluminium");
	const auto                      update    = [this]() {
		scene_sync->update();
		xray_view->update_scene();
	};

	const auto is_right = [this](const glm::vec3& centre, double left_attenuation, double right_attenuation) {
		return is_image_of_spheres(*xray_view, centre, left_attenuation, right_attenuation);
	};

	// the units: the ones of the option --model-unit, and the one of each format
	if (Model_Loader::find_unit("mm") != 1.0f || Model_Loader::find_unit("cm") != 10.0f || Model_Loader::find_unit("m") != 1000.0f ||
		Model_Loader::find_unit("km") || Model_Loader::get_default_unit("folder.obj/model.GLB") != 1000.0f ||
		Model_Loader::get_default_unit("model.gltf") != 1000.0f || Model_Loader::get_default_unit("model.DAE") != 1000.0f ||
		Model_Loader::get_default_unit("model.zae") != 1000.0f || Model_Loader::get_default_unit("model.stl") != 1.0f ||
		Model_Loader::get_default_unit("model.fbx") != 1.0f || Model_Loader::get_default_unit("model") != 1.0f)
	{
		fail("A unit of the model files is not right");
		return;
	}

	// a file that does not exist leaves the scene as it was
	const std::uint64_t revision = scene->get_revision();
	if (load_model(files.get_path("missing.obj"), 1.0f).empty() || scene->get_revision() != revision)
	{
		fail("A file that does not exist was opened, or the scene changed");
		return;
	}

	// the two spheres, first of water
	while (!scene->get_objects().empty()) scene->remove_object(0);
	std::string error = load_model(files.get_path("two_spheres.obj"), 1.0f);
	update();
	if (!error.empty() || scene->get_objects().size() != 1)
	{
		fail("The file with two spheres was not opened: " + error);
		return;
	}
	const std::vector<Object_Part> parts = scene->get_objects()[0].parts;
	const std::shared_ptr<Node>    node  = scene_sync->get_node(0);
	if (parts.size() != 2 || parts[0].name != "Left" || parts[1].name != "Right" || !node ||
		!Model_Geometry::convert_part(*node, 0, 1.0).report.is_closed() || !Model_Geometry::convert_part(*node, 1, 1.0).report.is_closed())
	{
		fail("The model does not have the two closed parts of the file, with their names");
		return;
	}
	if (!parts[0].is_material_assumed || !parts[1].is_material_assumed)
	{
		fail("The materials of the parts are not marked as assumed");
		return;
	}
	if (!is_right({ 0.0f, 0.0f, 0.0f }, WATER_ATTENUATION, WATER_ATTENUATION))
	{
		fail("The image of the file is not the one of two spheres of water");
		return;
	}

	// a material of one part, and a move of the model
	scene->set_part_material(0, 1, aluminium);
	scene->set_object_position(0, { 2.0f, 3.0f, -1.0f });
	update();
	if (!is_right({ 2.0f, 3.0f, -1.0f }, WATER_ATTENUATION, ALUMINIUM_ATTENUATION))
	{
		fail("The image does not follow the material of a part and the position of the model");
		return;
	}

	// the deletion, and the same check with a file that lacks a sphere, which must notice it. Its centre is the one of the sphere, so it is
	// put where the left one was
	scene->remove_object(0);
	update();
	const bool is_deleted = scene->get_objects().empty() && !xray_view->get_is_image_valid() && xray_view->get_error().empty();
	error                 = load_model(files.get_path("one_sphere.obj"), 10.0f);
	if (!is_deleted || !error.empty())
	{
		fail("The model was not deleted, or the file with one sphere was not opened: " + error);
		return;
	}
	scene->set_object_position(0, { -4.0f, 0.0f, 0.0f });
	update();
	const bool is_left_right = std::abs(xray_view->get_transmission_at({ -4.0f, 0.0f, 0.0f }) - std::exp(-WATER_ATTENUATION * 4.0)) < 0.01;
	if (!is_left_right || is_right({ 0.0f, 0.0f, 0.0f }, WATER_ATTENUATION, WATER_ATTENUATION))
	{
		fail("The check of the image does not notice that a sphere is missing");
		return;
	}

	// a part with the name of a material of the simulator starts with it, and the other one as water
	scene->remove_object(0);
	error = load_model(files.get_path("named_sphere.obj"), 1.0f);
	update();
	const std::vector<Object_Part> named = error.empty() ? scene->get_objects()[0].parts : std::vector<Object_Part>{};
	if (named.size() != 2 || named[0].name != "Bone (calcium)" || named[0].material_index != Scene_Material_Table::find("Bone (calcium)") ||
		named[0].is_material_assumed || named[1].material_index != Scene_Material_Table::find("Water") || !named[1].is_material_assumed ||
		!is_right({ 0.0f, 0.0f, 0.0f }, CALCIUM_ATTENUATION, WATER_ATTENUATION))
	{
		fail("A part with the name of a material did not start with it, or the other one did not start as water: " + error);
		return;
	}

	scene->remove_object(0);
	for (const Scene_Object& object : original) scene->add_object(object);
	update();
	const double difference = xray_view->get_is_image_valid() ? xray_view->measure_difference_with_new_adapter() : -1.0;
	if (!(difference >= 0.0 && difference < 1.0e-3) || scene->get_objects().size() != original.size())
	{
		fail(
			"The objects of the scene were not put back: the image differs from the one of a new adapter by " + std::to_string(difference));
		return;
	}
	std::cout << "[SUCCESS::SIMULATOR_GUI::run_model_file_test] A model file is opened with its parts, its X-ray image is right and "
				 "follows the changes, and a missing part is noticed"
			  << std::endl;
#endif
}

void Simulator_Gui::run_model_window_test()
{
#ifdef XRSIM_HAS_XRAY
	// a test that fails ends, and puts the objects back
	const auto finish = [this](const std::string& problem) {
		model_window->cancel();
		while (!scene->get_objects().empty()) scene->remove_object(0);
		for (const Scene_Object& object : model_window_test->original) scene->add_object(object);
		if (problem.empty())
			std::cout
				<< "[SUCCESS::SIMULATOR_GUI::run_model_window_test] The window opens a model file, says what it does and what it read, and "
				   "adds the model as the user chooses"
				<< std::endl;
		else
			std::cerr << "[ERROR::SIMULATOR_GUI::run_model_window_test] Step " << model_window_test->step << ": " << problem << std::endl;
		model_window_test.reset();
	};
	Model_Window_Test& test = *model_window_test;
	using Stage             = Model_Window::Stage;

	// while the window works, count the frames that show what it does
	if (model_window->get_stage() == Stage::READING || model_window->get_stage() == Stage::ADDING)
	{
		const ImGuiWindow* window = ImGui::FindWindowByName(Model_Window::WINDOW_NAME);
		test.shown_frames += window && window->Active && !window->Hidden ? 1 : 0;
		if (++test.waited_frames > 10)
			finish("The window did not end its work");
		return;
	}
	const bool was_shown = std::exchange(test.shown_frames, 0) > 0; // before the work that just ended
	test.waited_frames   = 0;

	const Read_Model&               model     = model_window->get_model();
	const std::vector<Scene_Object> objects   = scene->get_objects();
	const bool                      is_as_was = scene->get_revision() == test.revision;
	const std::string               spheres   = test.files.get_path("two_spheres.obj");
	const auto                      has_size  = [&model](const std::array<float, 3>& expected) {
		const std::array<float, 3> size = Scene::get_size(model.object);
		return std::abs(size[0] - expected[0]) < 1.0e-3f * expected[0] && std::abs(size[1] - expected[1]) < 1.0e-3f * expected[1] &&
			std::abs(size[2] - expected[2]) < 1.0e-3f * expected[2];
	};
	const auto has_part_names = [](const Scene_Object& object) {
		return object.parts.size() == 2 && object.parts[0].name == "Left" && object.parts[1].name == "Right";
	};

	switch (++test.step)
	{
		case 1:
		{ // a big file is not read before the user says so (it has 200 MB, and nothing in it), and it can be left
			std::error_code error;
			{
				std::ofstream big{ test.files.get_file("big.obj") };
			}
			std::filesystem::resize_file(test.files.get_file("big.obj"), 200'000'000, error);
			model_window->choose_file(test.files.get_path("big.obj"));
			const bool does_wait = model_window->get_stage() == Stage::BIG_FILE;
			std::filesystem::remove(test.files.get_file("big.obj"), error);
			model_window->cancel();
			if (!test.files.get_are_written() || !does_wait || model_window->get_stage() != Stage::IDLE)
				return finish("A big file did not wait for the user, or the files of the test cannot be written");
			return model_window->choose_file(test.files.get_path("missing.obj"));
		}
		case 2: // a file that does not exist
			if (model_window->get_stage() != Stage::FAILED || model_window->get_error().empty() || !was_shown || !is_as_was)
				return finish("A file that does not exist did not give the reason, or the scene changed");
			return model_window->choose_file(spheres);
		case 3: // the file was read, and is not in the scene; the size follows the unit
		{
			const bool is_right = model_window->get_stage() == Stage::READ && was_shown && is_as_was && has_part_names(model.object) &&
				model.triangle_count == 2 * 16'128 && has_size({ 12.0f, 4.0f, 4.0f });
			model_window->set_unit(10.0f);
			if (!is_right || !has_size({ 120.0f, 40.0f, 40.0f }))
				return finish("The file was not read as it is, or its size does not follow the unit");
			if (!ImGui::GetIO().WantTextInput)
				return finish("The window leaves the keys to the Engine, where Escape closes the program");
			ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true);
			return ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false);
		}
		case 4: // Escape left the window, and freed the model
			if (model_window->get_stage() != Stage::IDLE || model.node || !is_as_was)
				return finish("Escape did not leave the window, or the model was not freed");
			return model_window->choose_file(test.files.get_path("tetrahedron.dae"));
		case 5: // a Collada file in millimetres, which the Engine gives in metres: its unit starts as the metre, with the right size
			if (model_window->get_stage() != Stage::READ || !is_as_was || !has_size({ 6.0f, 4.0f, 2.0f }))
				return finish("The Collada file was not read, or it does not start with its size");
			return model_window->choose_file(spheres);
		case 6: // read again: its parts have the same names, and its unit is the one of the format again
			if (model_window->get_stage() != Stage::READ || !is_as_was || !has_part_names(model.object) || !has_size({ 12.0f, 4.0f, 4.0f }))
				return finish("The file that is read again does not give the same parts and size, or the scene changed");
			return model_window->start_adding();
		case 7: // in place of the objects, and selected
			if (model_window->get_stage() != Stage::IDLE || !was_shown || objects.size() != 1 || !has_part_names(objects[0]) ||
				objects[0].file_path != spheres || scene_sync->get_selected_object() != std::size_t{ 0 } ||
				!is_image_of_spheres(*xray_view, glm::vec3{ 0.0f }, WATER_ATTENUATION, WATER_ATTENUATION) ||
				xray_view->get_part_warnings(objects[0].id) != std::vector<std::string>(2))
				return finish("The model did not take the place of the objects, or its image is not right");
			return model_window->choose_file(test.files.get_path("open_box.obj"));
		case 8: // a model with an open surface, beside the other one, in the unit that the user gives
			if (model_window->get_stage() != Stage::READ || !has_size({ 0.3f, 0.4f, 0.5f }))
				return finish("The open box was not read");
			model_window->set_unit(10.0f);
			model_window->set_are_objects_kept(true);
			return model_window->start_adding();
		case 9:
		{
			model_window->set_are_objects_kept(false);
			const std::vector<std::string> warnings =
				objects.size() == 2 ? xray_view->get_part_warnings(objects[1].id) : std::vector<std::string>{};
			if (model_window->get_stage() != Stage::IDLE || objects.size() != 2 || !has_part_names(objects[0]) ||
				objects[1].millimetres_per_unit != 10.0f || scene_sync->get_selected_object() != std::size_t{ 1 } || warnings.size() != 1 ||
				warnings[0].find("not closed (4 open edges)") == std::string::npos)
				return finish("The open box was not added beside the other model, or its warning is missing");
			return model_window->open_file_dialog();
		}
		default:
		{ // the file dialog opens where the last file was: on Windows, it only finds the folder if its path is read as UTF-8
			const bool        is_open = ImGuiFileDialog::Instance()->IsOpened(Model_Window::DIALOG_KEY);
			const std::string folder  = ImGuiFileDialog::Instance()->GetCurrentPath();
			ImGuiFileDialog::Instance()->Close();
			std::error_code error;
			const bool is_same = std::filesystem::equivalent(std::u8string{ folder.begin(), folder.end() }, test.files.get_file(), error);
			return finish(is_open && is_same ? "" : "The file dialog did not open in the folder of the last file, but in '" + folder + "'");
		}
	}
#endif
}

void Simulator_Gui::run_selection_test()
{
#ifdef XRSIM_HAS_XRAY
	const auto fail = [this](const std::string& reason) {
		selection_test_stage = 0;
		std::cerr << "[ERROR::SIMULATOR_GUI::run_selection_test] " << reason << std::endl;
	};

	Core* engine = Core::get_instance();
	if (!scene || !scene_sync || !engine || !engine->get_selection_manager())
	{
		fail("The scene or the selection are not ready");
		return;
	}

	if (selection_test_stage == 1)
	{ // the click: the centre of the window, in screen coordinates, and the size of the framebuffer
		const ImGuiIO& io = ImGui::GetIO();
		engine->get_selection_manager()->queue_pick(
			io.DisplaySize.x / 2.0f,
			io.DisplaySize.y / 2.0f,
			static_cast<GLsizei>(io.DisplaySize.x * io.DisplayFramebufferScale.x),
			static_cast<GLsizei>(io.DisplaySize.y * io.DisplayFramebufferScale.y));
		selection_test_stage = 2;
		return;
	}

	// the click is resolved in the frame after it was queued; it is looked for in two frames
	const std::optional<std::size_t> selected = scene_sync->get_selected_object();
	if (!selected)
	{
		if (++selection_test_tries >= 2)
			fail("The click at the centre of the 3D view did not select an object");
		return;
	}

	const std::string name = scene->get_objects()[*selected].name;
	std::cout << "[INFO::SIMULATOR_GUI::run_selection_test] the click at the centre of the 3D view selected '" << name << "'" << std::endl;
	if (name != "Aluminium Cube")
	{
		fail("The click at the centre of the 3D view selected '" + name + "', not the aluminium cube");
		return;
	}

	selection_test_stage = 0;
	std::cout << "[SUCCESS::SIMULATOR_GUI::run_selection_test] A click in the 3D view selects the object under it" << std::endl;
	is_camera_test_requested = true;
#endif
}

void Simulator_Gui::run_camera_test()
{
#ifdef XRSIM_HAS_XRAY
	is_camera_test_requested = false;
	const auto fail          = [](const std::string& reason) {
		std::cerr << "[ERROR::SIMULATOR_GUI::run_camera_test] " << reason << std::endl;
	};

	Core*                            engine   = Core::get_instance();
	const std::shared_ptr<Camera>    camera   = get_engine_camera();
	const std::optional<std::size_t> selected = scene_sync ? scene_sync->get_selected_object() : std::nullopt;
	if (!engine || !engine->get_input_manager() || !camera || !scene || !selected || !xray_view)
	{
		fail("The camera, the input of the Engine, or the selected object are not ready");
		return;
	}
	Input_Manager& input = *engine->get_input_manager();

	// update_camera has set the control of this frame: enabled only where the 3D view is seen
	const bool is_view_seen = !ImGui::GetIO().WantCaptureMouse && !xray_view->get_is_single_view();
	if (static_cast<bool>(input.get_camera_control_enabled()) != is_view_seen)
	{
		fail("The Engine's mouse camera is not enabled over the 3D view only");
		return;
	}

	const Scene_Viewport viewport = engine->get_scene_viewport();
	if (viewport.width == 0 || viewport.height == 0)
	{
		fail("The 3D view has no size");
		return;
	}

	// the camera and the setting are put back at the end, also after a failed check
	const Camera_Pose start       = get_engine_pose(*camera);
	const GLboolean   was_enabled = input.get_camera_control_enabled();
	const auto        put_back    = [&]() {
		set_engine_pose(*camera, start);
		input.set_camera_control_enabled(was_enabled);
	};

	// the selected object, in centimetres, the unit of the scene and of the Engine's camera; where it is on the screen, in pixels from
	// the top-left corner of the 3D view, with the Engine's matrices; and its depth along the view
	const std::array<float, 3>& position = scene->get_objects()[*selected].position;
	const glm::vec3             pivot{ position[0], position[1], position[2] };
	const auto                  on_screen = [&]() {
		const glm::vec4 clip =
			camera->get_projection_matrix(viewport.width, viewport.height) * camera->get_view_matrix() * glm::vec4{ pivot, 1.0f };
		return glm::vec2{ (clip.x / clip.w + 1.0f) * 0.5f * static_cast<float>(viewport.width),
						  (1.0f - clip.y / clip.w) * 0.5f * static_cast<float>(viewport.height) };
	};
	const auto depth = [&]() {
		return glm::dot(pivot - camera->get_position(), camera->get_front());
	};

	// a drag with a button, as the Engine's window gives it: the mouse is at a place, the button is pressed, the mouse moves by dx and
	// dy pixels, and the button is released (the first position only sets where the mouse is: no drag is active yet)
	const auto drag = [&input](const std::string& button, float dx, float dy) {
		input.cursor_pos_callback(100.0, 100.0);
		input.mouse_button_callback(button + "_PRESSED");
		input.cursor_pos_callback(100.0 + dx, 100.0 + dy);
		input.mouse_button_callback(button + "_RELEASED");
	};
	input.set_camera_control_enabled(true);

	// the orbit: 360 pixels to the right and 40 down turn the camera 90 degrees about the object and 10 degrees down, at the same
	// distance, and the object stays where it is on the screen
	const glm::vec2 screen_before   = on_screen();
	const float     distance_before = glm::length(pivot - camera->get_position());
	drag("RMB", 360.0f, 40.0f);
	if (std::abs(std::remainder(camera->get_yaw() - start.yaw - 90.0f, 360.0f)) > 1e-3f ||
		std::abs(camera->get_pitch() - (start.pitch - 10.0f)) > 1e-3f)
	{
		fail("The orbit did not turn the camera 90 degrees to the right and 10 degrees down");
		put_back();
		return;
	}
	if (std::abs(glm::length(pivot - camera->get_position()) - distance_before) > 1e-3f || glm::length(on_screen() - screen_before) > 0.05f)
	{
		fail("The orbit changed the distance to the selected object, or moved it on the screen");
		put_back();
		return;
	}

	// the pan: the object follows the mouse, at the same depth, and the direction of the view does not change
	const glm::vec2 screen_before_pan = on_screen();
	const glm::vec3 front_before_pan  = camera->get_front();
	const float     depth_before_pan  = depth();
	drag("MIDDLE", 50.0f, -30.0f);
	if (glm::length(on_screen() - (screen_before_pan + glm::vec2{ 50.0f, -30.0f })) > 0.05f ||
		std::abs(depth() - depth_before_pan) > 1e-3f || glm::length(camera->get_front() - front_before_pan) > 1e-5f)
	{
		fail("The pan did not move the selected object with the mouse, or changed its depth or the direction of the view");
		put_back();
		return;
	}

	// the dolly: a notch of the wheel forward takes 15 percent of the depth, and the limits are 5 times the near plane and half the
	// far plane (5 cm and 50 m)
	const float depth_before_dolly = depth();
	input.scroll_callback(0.0, 1.0);
	const float depth_after_notch = depth();
	input.scroll_callback(0.0, 100.0);
	const float closest = depth();
	input.scroll_callback(0.0, -100.0);
	const float farthest = depth();
	if (std::abs(depth_after_notch - 0.85f * depth_before_dolly) > 1e-3f || std::abs(closest - 5.0f * Scene_Builder::NEAR_PLANE) > 1e-3f ||
		std::abs(farthest - 0.5f * Scene_Builder::FAR_PLANE) > 1e-4f * Scene_Builder::FAR_PLANE ||
		glm::length(camera->get_front() - front_before_pan) > 1e-5f)
	{
		fail("The dolly did not take 15 percent of the depth for a notch, or did not stop at 5 cm and 50 m from the selected object");
		put_back();
		return;
	}
	std::cout << "[INFO::SIMULATOR_GUI::run_camera_test] the camera orbited about '" << scene->get_objects()[*selected].name
			  << "', panned, and moved from " << depth_before_dolly << " cm to " << depth_after_notch << " cm from it, between " << closest
			  << " cm and " << farthest << " cm" << std::endl;

	// with the control disabled (the mouse over a window of the GUI), a press and a turn of the wheel do not move the camera
	const auto is_at_start = [&]() {
		const Camera_Pose pose = get_engine_pose(*camera);
		return pose.position == start.position && pose.yaw == start.yaw && pose.pitch == start.pitch;
	};
	set_engine_pose(*camera, start);
	input.set_camera_control_enabled(false);
	drag("RMB", 360.0f, 40.0f);
	drag("MIDDLE", 50.0f, -30.0f);
	input.scroll_callback(0.0, 1.0);
	if (!is_at_start())
	{
		fail("The Engine's mouse camera moved the camera while it was disabled");
		put_back();
		return;
	}

	// the single X-ray view hides the 3D view: a drag that is going on when it is turned on ends, so the mouse that goes on with its
	// button held, the wheel, and a press do not move the hidden camera, and the drag does not come back when the 3D view does
	for (const std::string button : { "RMB", "MIDDLE" })
	{
		input.set_camera_control_enabled(true);
		input.cursor_pos_callback(100.0, 100.0);
		input.mouse_button_callback(button + "_PRESSED");
		xray_view->set_is_single_view(true);
		update_camera();
		input.cursor_pos_callback(460.0, 140.0);
		input.scroll_callback(0.0, 1.0);
		input.mouse_button_callback(button + "_PRESSED");
		input.cursor_pos_callback(100.0, 100.0);
		xray_view->set_is_single_view(false);
		update_camera();
		input.cursor_pos_callback(460.0, 140.0);
		input.mouse_button_callback(button + "_RELEASED");
		if (!is_at_start())
		{
			fail("The Engine's mouse camera moved the camera of the hidden 3D view in the single X-ray view");
			put_back();
			return;
		}
	}

	put_back();
	std::cout << "[SUCCESS::SIMULATOR_GUI::run_camera_test] The Engine's mouse camera orbits the 3D view about the selected object, "
				 "pans, and dollies, only over the 3D view and never in the single X-ray view"
			  << std::endl;
	is_tube_display_test_requested = true;
#endif
}

void Simulator_Gui::run_tube_display_test()
{
#ifdef XRSIM_HAS_XRAY
	is_tube_display_test_requested = false;
	const auto fail                = [](const std::string& reason) {
		std::cerr << "[ERROR::SIMULATOR_GUI::run_tube_display_test] " << reason << std::endl;
	};

	Core* engine = Core::get_instance();
	if (!engine || !engine->get_node_manager() || !engine->get_selection_manager() || !xray_view || !tube_display || !scene || !scene_sync)
	{
		fail("The Engine or the display of the tube are not ready");
		return;
	}
	auto& node_manager      = engine->get_node_manager();
	auto& selection_manager = engine->get_selection_manager();

	// checks that every node exists, is visible or hidden as the display and the style ask, and has the placement and the colour of
	// its part for a setup and a style
	const auto check_nodes = [&](const Xray_Setup& setup, const Tube_Display_Style& style, bool is_shown) {
		for (std::size_t part = 0; part < Tube_Display::NODE_COUNT; ++part)
		{
			const std::shared_ptr<Node> node = node_manager->get_node_by_id(tube_display->get_node_ids()[part]);
			if (!node || node->get_is_visible() != (is_shown && Tube_Display::get_is_part_shown(style, part)))
				return false;
			const Tube_Display::Part_Placement placement = Tube_Display::get_placement(setup, style, part);
			if (glm::length(node->get_position() - glm::vec3{ placement.centre[0], placement.centre[1], placement.centre[2] }) > 1e-3f ||
				glm::length(node->get_scale() - glm::vec3{ placement.size[0], placement.size[1], placement.size[2] }) > 1e-3f)
				return false;
			const glm::vec3 axis = node->get_rotation() * glm::vec3{ 0.0f, 0.0f, 1.0f };
			if (glm::length(axis - glm::vec3{ placement.axes[2][0], placement.axes[2][1], placement.axes[2][2] }) > 1e-4f)
				return false;
			if (Scene_Builder::get_node_colour(*engine, *node) != Tube_Display::get_part_colour(style, part))
				return false;
		}
		return true;
	};

	// the setup and the style of the X-ray view: the housing on the source, the plate on the detector, the edges to its corners, and
	// the volume of the beam between them
	const Xray_Setup&         setup = xray_view->get_setup();
	const Tube_Display_Style& style = xray_view->get_tube_style();
	if (!xray_view->get_is_tube_shown() || !check_nodes(setup, style, true))
	{
		fail("The nodes of the tube, of the detector, and of the beam are not where the setup puts them");
		return;
	}
	for (const std::uint32_t id : tube_display->get_node_ids())
	{
		const std::shared_ptr<Node> node = node_manager->get_node_by_id(id);
		if (node->get_is_selectable() || node->get_is_deletable())
		{
			fail("A node of the display of the tube can be selected or deleted");
			return;
		}
	}
	const std::shared_ptr<Node> plate = node_manager->get_node_by_id(tube_display->get_node_ids()[Tube_Display::PLATE]);
	std::cout << "[INFO::SIMULATOR_GUI::run_tube_display_test] the detector plate is at (" << plate->get_position().x << ", "
			  << plate->get_position().y << ", " << plate->get_position().z << ") cm" << std::endl;

	// another setup, the tube beside and above the scene, aimed at its centre, with the detector rolled; and another style, the volume
	// hidden, a transparent red plate, green edges through the volume's colour, and a wider housing
	Xray_Setup other_setup;
	other_setup.source_position = { 60.0f, 50.0f, -70.0f };
	other_setup.roll            = 30.0f;
	other_setup.aim_at({ 0.0f, 0.0f, 0.0f });
	Tube_Display_Style other_style;
	other_style.volume.is_shown = false;
	other_style.volume.colour   = { 0.0f, 1.0f, 0.0f, 0.3f };
	other_style.plate.colour    = { 1.0f, 0.0f, 0.0f, 0.5f };
	other_style.housing_radius  = 12.0f;
	tube_display->update(other_setup, true, other_style);
	if (!check_nodes(other_setup, other_style, true) || other_style.get_edge_colour() != std::array<float, 4>{ 0.0f, 1.0f, 0.0f, 1.0f })
	{
		fail("The nodes did not follow another setup and another style");
		return;
	}

	// hidden: the nodes are not drawn
	tube_display->update(other_setup, false, other_style);
	if (!check_nodes(other_setup, other_style, false))
	{
		fail("The nodes were not hidden");
		return;
	}

	// shown again with the first setup and style; an edge of the beam that the application selects is kept by a deletion (as the
	// Delete key asks for it) and stays where the setup puts it
	tube_display->update(setup, true, style);
	const std::uint32_t edge_id = tube_display->get_node_ids()[Tube_Display::FIRST_EDGE];
	selection_manager->set_selected_node_id(edge_id);
	selection_manager->delete_selected(node_manager.get());
	selection_manager->set_selected_node_id(0);
	tube_display->update(setup, true, style);
	if (!node_manager->get_node_by_id(edge_id) || tube_display->get_node_ids()[Tube_Display::FIRST_EDGE] != edge_id ||
		!check_nodes(setup, style, true))
	{
		fail("An edge of the beam was deleted, or is not where the setup puts it");
		return;
	}

	std::cout << "[SUCCESS::SIMULATOR_GUI::run_tube_display_test] The 3D view shows the tube, the detector, the edges, and the volume of "
				 "the beam where the setup puts them, with the style of the user, hides them on request, and keeps them at a deletion"
			  << std::endl;
	beam_click_test_stage = 1;
#endif
}

void Simulator_Gui::run_beam_click_test()
{
#ifdef XRSIM_HAS_XRAY
	const auto fail = [this](const std::string& reason) {
		beam_click_test_stage = 0;
		std::cerr << "[ERROR::SIMULATOR_GUI::run_beam_click_test] " << reason << std::endl;
	};

	Core*                         engine = Core::get_instance();
	const std::shared_ptr<Camera> camera = get_engine_camera();
	if (!engine || !engine->get_node_manager() || !engine->get_selection_manager() || !camera || !tube_display || !scene || !scene_sync)
	{
		fail("The Engine, its camera, or the display of the tube are not ready");
		return;
	}
	auto&                       selection_manager = engine->get_selection_manager();
	const std::shared_ptr<Node> volume = engine->get_node_manager()->get_node_by_id(tube_display->get_node_ids()[Tube_Display::VOLUME]);
	const ImGuiIO&              io     = ImGui::GetIO();
	const auto                  click  = [&]() { // at the centre of the window, as the selection test clicks
		selection_manager->set_selected_node_id(0);
		selection_manager->queue_pick(
			io.DisplaySize.x / 2.0f,
			io.DisplaySize.y / 2.0f,
			static_cast<GLsizei>(io.DisplaySize.x * io.DisplayFramebufferScale.x),
			static_cast<GLsizei>(io.DisplaySize.y * io.DisplayFramebufferScale.y));
		beam_click_test_tries = 0;
	};
	if (!volume || !volume->get_is_visible())
	{
		fail("The volume of the beam is not shown");
		return;
	}

	if (beam_click_test_stage == 1)
	{
		// the camera beside and above the beam (outside it: with the default setup the beam is about 41 cm wide and 20 cm high at
		// z = 20 cm), looking at the centre of the cube, which is then at the centre of the window; the centre of the water sphere (of
		// 4 cm) is about 6 cm from the line of the click, and nothing else is near it
		const std::vector<Scene_Object>& objects = scene->get_objects();
		const auto                       cube =
			std::find_if(objects.begin(), objects.end(), [](const Scene_Object& object) { return object.name == "Aluminium Cube"; });
		const std::optional<Camera_Pose> pose =
			cube != objects.end() ? Camera_Pose::look_at({ -30.0f, 35.0f, 20.0f }, cube->position) : std::nullopt;
		if (!pose)
		{
			fail("The view of the aluminium cube from beside the beam cannot be set");
			return;
		}
		beam_click_test_pose = get_engine_pose(*camera);
		set_engine_pose(*camera, *pose);

		// the first click, with the volume selectable for this check only: it must select the volume, in front of the cube
		volume->set_is_selectable(true);
		click();
		beam_click_test_stage = 2;
		return;
	}

	// a click is resolved in the frame after it was queued; it is looked for in two frames
	const std::uint32_t selected_id = selection_manager->get_selected_node_id();
	if (selected_id == 0)
	{
		if (++beam_click_test_tries >= 2)
		{
			volume->set_is_selectable(false);
			set_engine_pose(*camera, beam_click_test_pose);
			fail(
				beam_click_test_stage == 2 ? "The click from beside the beam selected nothing, not the volume of the beam"
										   : "The click through the volume of the beam selected nothing, not the aluminium cube");
		}
		return;
	}

	if (beam_click_test_stage == 2)
	{
		volume->set_is_selectable(false); // as the display leaves it
		if (selected_id != volume->get_id())
		{
			set_engine_pose(*camera, beam_click_test_pose);
			fail("The click from beside the beam did not meet the volume of the beam first, so it cannot show a click through it");
			return;
		}

		// the second click, the same, with the volume as the display leaves it: it must go through the volume to the cube
		click();
		beam_click_test_stage = 3;
		return;
	}

	// the camera and the selection are put back, after the selected object is read
	const std::optional<std::size_t> selected = scene_sync->get_selected_object();
	const std::string                name = selected ? "'" + scene->get_objects()[*selected].name + "'" : "a node that is not an object";
	set_engine_pose(*camera, beam_click_test_pose);
	selection_manager->set_selected_node_id(0);
	std::cout << "[INFO::SIMULATOR_GUI::run_beam_click_test] the click through the volume of the beam selected " << name << std::endl;
	if (name != "'Aluminium Cube'")
	{
		fail("The click through the volume of the beam selected " + name + ", not the aluminium cube");
		return;
	}

	beam_click_test_stage = 0;
	std::cout << "[SUCCESS::SIMULATOR_GUI::run_beam_click_test] A click on an object inside the volume of the beam goes through the "
				 "volume and selects the object"
			  << std::endl;
	single_view_test_stage = 1;
#endif
}

void Simulator_Gui::run_single_view_test()
{
#ifdef XRSIM_HAS_XRAY
	const auto fail = [this](const std::string& reason) {
		std::cerr << "[ERROR::SIMULATOR_GUI::run_single_view_test] " << reason << std::endl;
		single_view_test_stage = 0;
		if (xray_view)
			xray_view->set_is_single_view(false);
	};

	Core* engine = Core::get_instance();
	if (!engine || !engine->get_input_manager() || !xray_view)
	{
		fail("The Engine or the X-ray view are not ready");
		return;
	}

	if (single_view_test_stage == 1)
	{ // the X-ray view draws the single view from the next frame, as after a click on its checkbox
		xray_view->set_is_single_view(true);
		single_view_test_stage = 2;
		return;
	}

	// the window of the single view: drawn in this frame, over the whole display, taking the mouse, and behind the other windows
	const ImGuiContext& context = *ImGui::GetCurrentContext();
	const ImGuiWindow*  window  = ImGui::FindWindowByName(Xray_View::SINGLE_VIEW_WINDOW_NAME);
	const ImVec2        display = ImGui::GetIO().DisplaySize;
	if (!window || !window->Active || window->Pos.x != 0.0f || window->Pos.y != 0.0f || window->Size.x != display.x ||
		window->Size.y != display.y || (window->Flags & ImGuiWindowFlags_NoMouseInputs) != 0)
	{
		fail("The single X-ray view has no window over the whole display that takes the mouse");
		return;
	}
	const auto display_index = [&context](const ImGuiWindow* other) {
		for (int i = 0; i < context.Windows.Size; ++i)
		{
			if (context.Windows[i] == other)
				return i;
		}
		return -1;
	};
	const int window_index = display_index(window);
	for (const char* name : { "XRSim", "Scene", "X-ray", "X-ray setup" })
	{
		const ImGuiWindow* other = ImGui::FindWindowByName(name);
		if (!other || display_index(other) < window_index)
		{
			fail(std::string{ "The window of the single X-ray view is not behind the window '" } + name + "'");
			return;
		}
	}

	// update_camera has turned the Engine's mouse camera off for the hidden 3D view in this frame
	if (engine->get_input_manager()->get_camera_control_enabled())
	{
		fail("The Engine's mouse camera is on in the single X-ray view");
		return;
	}

	xray_view->set_is_single_view(false);
	single_view_test_stage = 0;
	std::cout << "[SUCCESS::SIMULATOR_GUI::run_single_view_test] The single X-ray view covers the 3D view for the mouse, behind the "
				 "other windows"
			  << std::endl;
#endif
}

void Simulator_Gui::run_xray_self_test()
{
#ifdef XRSIM_HAS_XRAY
	const auto fail = [](const std::string& reason) {
		std::cerr << "[ERROR::SIMULATOR_GUI::run_xray_self_test] " << reason << std::endl;
	};

	// point source 1000 mm before the cube and flat detector 500 mm behind it: the 128 by 128 pixels of 2 mm cover the
	// shadow of the cube (150 mm wide on the detector, with a magnification of 1.5) and its surroundings
	Xray_Beam beam;
	beam.source_position = { 0.0, 0.0, -1000.0 };
	beam.energy          = 80.0;

	Xray_Detector detector;
	detector.position         = { 0.0, 0.0, 500.0 };
	detector.up_vector        = { 0.0, 1.0, 0.0 };
	detector.width_in_pixels  = 128;
	detector.height_in_pixels = 128;
	detector.pixel_size       = 2.0;

	const std::vector<std::pair<std::string, GLint>> state_before = capture_gl_state();

	auto          adapter_owner = std::make_unique<Gvxr_Adapter>(); // destroyed before the check of the updates in place
	Gvxr_Adapter& adapter       = *adapter_owner;
	std::string   error         = adapter.initialise(beam, detector);
	if (!error.empty())
	{
		fail("The adapter could not be initialised: " + error);
		return;
	}

	std::uint32_t cube_id{ 0 };
	error = adapter.add_mesh(make_cube("Water cube", 100.0f, Xray_Material{ "H2O", 1.0 }), cube_id);
	if (!error.empty())
	{
		fail("The mesh could not be added: " + error);
		return;
	}

	Xray_Image image;
	error = adapter.compute_image(image);
	if (!error.empty())
	{
		fail("The image could not be computed: " + error);
		return;
	}

	const std::vector<std::pair<std::string, GLint>> state_after = capture_gl_state();

	// the times of the calls: one mesh, and the parts of the initialisation are not longer than the whole
	const Xray_Timings& timings = adapter.get_timings();
	std::cout << "[INFO::SIMULATOR_GUI::run_xray_self_test] times in ms: initialise " << timings.initialise_ms << " (GLEW "
			  << timings.glew_ms << ", renderer " << timings.renderer_initialise_ms << "), add meshes " << timings.add_meshes_ms
			  << ", computation " << timings.computation_ms << ", read-back " << timings.read_back_ms << ", state guard "
			  << timings.guard_ms << std::endl;
	if (timings.mesh_count != 1 || !(timings.initialise_ms > 0.0) || !(timings.computation_ms > 0.0) || !(timings.read_back_ms >= 0.0) ||
		timings.glew_ms + timings.renderer_initialise_ms > timings.initialise_ms || !(timings.guard_ms > 0.0))
	{
		fail("The times of the adapter are not valid");
		return;
	}

	// the state of OpenGL must be the same after the computation
	bool is_state_the_same{ true };
	for (std::size_t i = 0; i < state_before.size(); ++i)
	{
		if (state_before[i].second != state_after[i].second)
		{
			is_state_the_same = false;
			fail(
				"The state of OpenGL changed: " + state_before[i].first + " was " + std::to_string(state_before[i].second) +
				" and is now " + std::to_string(state_after[i].second));
		}
	}

	// the image must have the size of the detector and valid values
	if (image.width != detector.width_in_pixels || image.height != detector.height_in_pixels ||
		image.pixels.size() != static_cast<std::size_t>(image.width) * image.height)
	{
		fail("The image is " + std::to_string(image.width) + " by " + std::to_string(image.height) + " pixels");
		return;
	}
	if (!std::all_of(image.pixels.begin(), image.pixels.end(), [](float value) { return std::isfinite(value) && value >= 0.0f; }))
	{
		fail("The image has negative or non-finite values");
		return;
	}

	// the beam is attenuated behind the cube (centre) and not beside it (corners), by exp(-mu x): the mass attenuation
	// coefficient of water at 80 keV is 0.1837 cm2/g (NIST), so the 10 cm of water transmit exp(-1.837), 15.9 percent
	const double background = (mean_of_block(image, 0, 0, 8) + mean_of_block(image, 120, 0, 8) + mean_of_block(image, 0, 120, 8) +
							   mean_of_block(image, 120, 120, 8)) /
		4.0;
	const double behind_cube = mean_of_block(image, 60, 60, 8);
	if (!(background > 0.0) || !(std::abs(background - image.beam_value) <= 1.0e-3 * image.beam_value))
	{
		fail("The background of the image is " + std::to_string(background) + ", not the beam (" + std::to_string(image.beam_value) + ")");
		return;
	}
	const double transmission = behind_cube / image.beam_value;
	std::cout << "[INFO::SIMULATOR_GUI::run_xray_self_test] gVirtualXRay " << Gvxr_Adapter::get_version() << ": background " << background
			  << ", behind the cube " << behind_cube << ", transmission " << transmission << " (expected 0.159)" << std::endl;
	if (!(std::abs(transmission - EXPECTED_TRANSMISSION) < 0.03 * EXPECTED_TRANSMISSION))
	{
		fail(
			"The transmission through the cube is " + std::to_string(transmission) + ", not " + std::to_string(EXPECTED_TRANSMISSION) +
			" (within 3 percent)");
		return;
	}

	// what the adapter changes in place gives the image of a new adapter (the first adapter goes first: the library keeps one context)
	adapter_owner.reset();
	error = check_in_place_updates(beam, detector);
	if (!error.empty())
	{
		fail(error);
		return;
	}

	if (is_state_the_same)
	{
		std::cout << "[SUCCESS::SIMULATOR_GUI::run_xray_self_test] The X-ray image of the cube is valid, the state of OpenGL is unchanged, "
					 "and the changes in place give the image of a new adapter"
				  << std::endl;
	}
#endif
}
