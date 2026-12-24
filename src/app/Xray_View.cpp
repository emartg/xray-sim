/*
 * Xray_View.cpp
 * This file implements the Xray_View class, which shows the scene as an X-ray image.
 */

#include "Xray_View.h"

#include <algorithm>
#include <chrono>
#include <cfloat>
#include <cmath>
#include <iostream>
#include <optional>
#include <utility>
#include <vector>

#include <glad/glad.h>
#include <imgui.h>

#include "Model_Geometry.h"
#include "Scene_Sync.h"
#include "core/Node.h"
#include "scene/Mesh_Converter.h"
#include "scene/Scene_Material_Table.h"
#include "xray/Gvxr_Adapter.h"

namespace
{
	// The ID that ImGui uses for an OpenGL texture
	ImTextureID get_texture_id(unsigned int texture)
	{
		return static_cast<ImTextureID>(texture);
	}

	// The steps of the drag fields per pixel of the mouse: 1 mm for the lengths and 0.2 degrees for the angles
	constexpr float POSITION_DRAG_SPEED{ 0.1f }; // in centimetres
	constexpr float ANGLE_DRAG_SPEED{ 0.2f };    // in degrees

	// The smallest size of the X-ray window outside of the single view, so that a smaller size stored by ImGui (the single view makes the
	// window short, and ImGui keeps the size of a window for the next start in its file imgui.ini) cannot leave the image without room
	constexpr float MIN_WINDOW_WIDTH{ 420.0f };
	constexpr float MIN_WINDOW_HEIGHT{ 330.0f };

	// The images that are counted are the ones of the last seconds (an image takes more than a second, so a shorter period would count
	// none)
	constexpr int IMAGE_COUNT_SECONDS{ 5 };

	// Milliseconds since the time point
	double get_milliseconds_since(std::chrono::steady_clock::time_point start)
	{
		return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	}

	// Rectangle of the given aspect ratio (width over height) that fits in the area, centred in it
	void fit_in_area(const ImVec2& area, float aspect_ratio, ImVec2& offset, ImVec2& size)
	{
		size = ImVec2{ area.x, area.x / aspect_ratio };
		if (size.y > area.y)
			size = ImVec2{ area.y * aspect_ratio, area.y };
		offset = ImVec2{ (area.x - size.x) / 2.0f, (area.y - size.y) / 2.0f };
	}
} // namespace

// Constructors
// ------------
Xray_View::Xray_View(std::shared_ptr<const Scene> scene, const Scene_Sync* scene_sync, bool should_check) :
	scene{ std::move(scene) },
	scene_sync{ scene_sync },
	is_check_requested{ should_check },
	is_console_output_enabled{ should_check }
{}

// Destructor
// ----------
Xray_View::~Xray_View()
{
	if (texture != 0)
		glDeleteTextures(1, &texture);
	adapter.reset();
}

// Public Methods
// --------------
void Xray_View::draw()
{
	if (!scene)
		return;

	if (!adapter && error.empty())
	{ // the first time: the context of the window is current, so the adapter can start, and the image is computed
		apply_setup();
	}

	update_scene();

	if (is_check_requested && is_image_valid)
	{
		is_check_requested = false;
		check_image();
	}

	// the setup is drawn first, so that the image that it changes is the one that the X-ray window shows in the same frame
	draw_setup_window();
	draw_window();
	if (is_single_view)
		draw_background();
}

// Private Methods
// ---------------
void Xray_View::apply_setup(bool should_recreate)
{
	setup.clamp();

	// the source and the detector have to be outside of the objects, and the objects in front of the source: if not, the last image stays
	const std::string problem = find_geometry_problem(setup);
	if (problem != geometry_problem && !problem.empty())
		std::cerr << "[WARNING::XRAY_VIEW::apply_setup] No image is computed: " << problem << std::endl;
	geometry_problem = problem;
	if (!problem.empty())
	{
		is_setup_dirty = false;
		return;
	}

	const bool had_error = !error.empty();
	error.clear();
	is_setup_dirty = false;

	const auto apply_start = std::chrono::steady_clock::now();

	// the adapter is kept: the library takes the beam and the detector in place, a new number of pixels included (the renderer is
	// initialised again, faster than a new adapter). A new adapter is needed only if the last one failed
	const bool can_update = adapter && adapter->get_is_initialised() && !had_error && !should_recreate;
	const bool is_resize  = setup.width_in_pixels != image_setup.width_in_pixels || setup.height_in_pixels != image_setup.height_in_pixels;
	was_updated_in_place  = false;
	was_resized_in_place  = false;
	update_ms             = 0.0;
	if (can_update)
	{
		adapter->reset_timings(); // the times of this image only
		const auto update_start = std::chrono::steady_clock::now();
		error                   = adapter->update_beam(setup.make_beam());
		if (error.empty())
			error = adapter->update_detector(setup.make_detector());
		update_ms = get_milliseconds_since(update_start);

		if (error.empty())
		{
			was_updated_in_place = true;
			was_resized_in_place = is_resize;
			adapter_reset_ms     = 0.0;
			adapter_create_ms    = 0.0;
			scene_ms             = 0.0;
		}
		else
		{ // the controls keep working: a new adapter takes the setup
			std::cerr << "[WARNING::XRAY_VIEW::apply_setup] The adapter could not be updated (" << error << "), a new one is created"
					  << std::endl;
			error.clear();
			update_ms = 0.0;
		}
	}

	if (!was_updated_in_place)
	{
		// the old adapter is destroyed first: the library keeps one graphics context, which the new adapter registers
		adapter.reset();
		adapter_reset_ms        = get_milliseconds_since(apply_start);
		const auto create_start = std::chrono::steady_clock::now();
		auto       new_adapter  = std::make_unique<Gvxr_Adapter>();
		adapter_create_ms       = get_milliseconds_since(create_start);

		// the meshes are uploaded in millimetres, one at a time, and moved by the transform of each object
		scene_ms = 0.0;
		applied_objects.clear();
		error = new_adapter->initialise(setup.make_beam(), setup.make_detector());
		for (std::size_t i = 0; i < scene->get_objects().size() && error.empty(); ++i) error = add_object_meshes(*new_adapter, i);

		adapter          = std::move(new_adapter); // kept even after a failure, so that the initialisation is not tried again every frame
		applied_revision = scene->get_revision();
	}
	image_setup = setup;

	if (!error.empty())
	{
		is_image_valid = false;
		std::cerr << "[ERROR::XRAY_VIEW::apply_setup] " << error << std::endl;
		return;
	}
	compute();

	apply_ms = get_milliseconds_since(apply_start);
	if (!is_image_valid) // a failure, or an X-ray scene without meshes
		return;
	image_times.push_back(std::chrono::steady_clock::now());
	if (!is_console_output_enabled)
		return;
	std::cout << "[INFO::XRAY_VIEW::apply_setup] " << image.width << " by " << image.height << " pixels, " << timings.mesh_count
			  << " meshes: total " << apply_ms << " ms; ";
	if (was_updated_in_place)
	{
		std::cout << (was_resized_in_place ? "the adapter updated and resized in place " : "the adapter updated in place ") << update_ms;
	}
	else
	{
		std::cout << "destroy the adapter " << adapter_reset_ms << ", create the adapter " << adapter_create_ms << ", initialise "
				  << timings.initialise_ms << " (GLEW " << timings.glew_ms << ", renderer " << timings.renderer_initialise_ms
				  << ") + scene " << scene_ms << ", add meshes " << timings.add_meshes_ms;
	}
	std::cout << ", compute call " << compute_time_ms << " (computation " << timings.computation_ms << ", read-back "
			  << timings.read_back_ms << "), mirror " << mirror_ms << "; state guard " << timings.guard_ms
			  << " ms in all the calls; images in the last " << IMAGE_COUNT_SECONDS << " seconds: " << get_images_in_last_seconds()
			  << std::endl;
}

std::string Xray_View::make_part_mesh(std::size_t object_index, std::size_t part_index, Xray_Mesh& mesh, std::string& warning) const
{
	const Scene_Object& object = scene->get_objects()[object_index];
	const Object_Part&  part   = object.parts[part_index];
	if (object.type != Shape_Type::MODEL)
	{
		mesh = scene->make_xray_local_mesh(object_index);
		return "";
	}

	const std::shared_ptr<Node> node = scene_sync ? scene_sync->get_node(object_index) : nullptr;
	if (!node)
		return "The model has no node";
	Mesh_Conversion conversion = Model_Geometry::convert_part(*node, part_index, object.millimetres_per_unit);
	if (conversion.error.empty() && (!conversion.report.is_closed() || conversion.report.volume < 0.0))
	{ // the part is shown all the same
		warning = conversion.report.is_closed()
			? "its surface is inside out"
			: "its surface is not closed (" + std::to_string(conversion.report.open_edge_count) + " open edges)";
		std::cerr << "[WARNING::XRAY_VIEW::make_part_mesh] The X-ray image of the part " << part_index + 1 << " of '" << object.name
				  << "' ('" << part.name << "') can be wrong: " << warning << std::endl;
	}
	mesh          = std::move(conversion.mesh);
	mesh.name     = object.name + ": " + part.name;
	mesh.material = Scene_Material_Table::get_materials()[part.material_index].xray;
	return conversion.error;
}

std::string Xray_View::add_object_meshes(Gvxr_Adapter& target, std::size_t object_index)
{
	const Scene_Object& object = scene->get_objects()[object_index];
	Applied_Object      applied{ object.id, scene->get_xray_transform(object_index), {} };
	for (std::size_t i = 0; i < object.parts.size(); ++i)
	{
		const auto        scene_start = std::chrono::steady_clock::now();
		Xray_Mesh         mesh;
		Applied_Part      part{ 0, object.parts[i].material_index, "" };
		const std::string problem = make_part_mesh(object_index, i, mesh, part.warning);
		scene_ms += get_milliseconds_since(scene_start);

		if (problem.empty())
		{
			std::string reason = target.add_mesh(mesh, part.mesh_id);
			if (reason.empty())
				reason = target.set_mesh_transform(part.mesh_id, applied.transform);
			if (!reason.empty())
				return reason;
		}
		else
		{
			std::cerr << "[WARNING::XRAY_VIEW::add_object_meshes] The part " << i + 1 << " of '" << object.name << "' ('"
					  << object.parts[i].name << "') is not in the X-ray image: " << problem << std::endl;
			part.warning = "it is not in the image. " + problem;
		}
		applied.parts.push_back(part);
	}
	applied_objects.push_back(std::move(applied));
	return "";
}

bool Xray_View::has_meshes() const
{
	return std::any_of(applied_objects.begin(), applied_objects.end(), [](const Applied_Object& object) {
		return std::any_of(object.parts.begin(), object.parts.end(), [](const Applied_Part& part) { return part.mesh_id != 0; });
	});
}

void Xray_View::update_scene()
{
	// a reason that stopped the last change is looked at again every frame, because the scene may have changed back
	const bool was_stopped = !geometry_problem.empty();
	if (!scene || !adapter || (scene->get_revision() == applied_revision && !was_stopped))
		return;

	// the source and the detector have to be outside of the objects, and the objects in front of the source: if not, the last image stays
	const std::string problem = find_geometry_problem(setup);
	if (problem != geometry_problem && !problem.empty())
		std::cerr << "[WARNING::XRAY_VIEW::update_scene] No image is computed: " << problem << std::endl;
	geometry_problem = problem;
	if (!problem.empty())
		return;

	// the adapter failed: a new adapter takes the scene
	if (!error.empty())
	{
		apply_setup(true);
		return;
	}

	const auto  update_start = std::chrono::steady_clock::now();
	std::size_t removed_count{ 0 }, added_count{ 0 }; // of meshes
	bool        is_changed{ was_stopped };

	// the objects that left the scene: their meshes leave the X-ray scene, and the other meshes stay on the GPU
	for (std::size_t i = applied_objects.size(); i-- > 0 && error.empty();)
	{
		if (scene->find_object_index(applied_objects[i].object_id))
			continue;
		for (const Applied_Part& part : applied_objects[i].parts)
		{
			if (part.mesh_id == 0 || !error.empty())
				continue;
			error = adapter->remove_mesh(part.mesh_id);
			++removed_count;
		}
		if (error.empty())
			applied_objects.erase(applied_objects.begin() + static_cast<std::ptrdiff_t>(i));
	}

	// the new objects, and the materials and the transforms of the others, which the renderer takes in place
	const std::vector<Scene_Object>&   objects   = scene->get_objects();
	const std::vector<Scene_Material>& materials = Scene_Material_Table::get_materials();
	for (std::size_t i = 0; i < objects.size() && error.empty(); ++i)
	{
		const auto applied = std::find_if(applied_objects.begin(), applied_objects.end(), [&objects, i](const Applied_Object& other) {
			return other.object_id == objects[i].id;
		});
		if (applied == applied_objects.end())
		{
			error = add_object_meshes(*adapter, i);
			if (error.empty())
			{
				for (const Applied_Part& part : applied_objects.back().parts) added_count += part.mesh_id != 0 ? 1 : 0;
			}
			continue;
		}

		const std::array<float, 16> transform = scene->get_xray_transform(i);
		const bool                  is_moved  = transform != applied->transform;
		for (std::size_t k = 0; k < applied->parts.size() && error.empty(); ++k)
		{
			Applied_Part&     part           = applied->parts[k];
			const std::size_t material_index = objects[i].parts[k].material_index;
			const bool        is_new         = material_index != part.material_index;
			if (part.mesh_id == 0 || (!is_new && !is_moved))
				continue;
			if (is_new)
				error = adapter->set_mesh_material(part.mesh_id, materials[material_index].xray);
			if (is_moved && error.empty())
				error = adapter->set_mesh_transform(part.mesh_id, transform);
			part.material_index = material_index;
			is_changed          = true;
		}
		applied->transform = transform;
	}
	if (removed_count > 0 || added_count > 0)
	{
		is_changed = true;
		if (is_console_output_enabled)
			std::cout << "[INFO::XRAY_VIEW::update_scene] " << removed_count << " meshes removed and " << added_count
					  << " added in place in " << get_milliseconds_since(update_start) << " ms" << std::endl;
	}
	applied_revision = scene->get_revision();

	if (!error.empty())
	{ // a new adapter takes the scene, and the controls keep working
		std::cerr << "[WARNING::XRAY_VIEW::update_scene] The scene could not be updated (" << error << "), a new adapter is created"
				  << std::endl;
		apply_setup(true);
	}
	else if (is_changed)
	{
		apply_setup();
	}
}

std::vector<std::string> Xray_View::get_part_warnings(std::uint64_t object_id) const
{
	std::vector<std::string>         warnings;
	const std::optional<std::size_t> object_index = scene ? scene->find_object_index(object_id) : std::nullopt;
	const auto                       applied      = std::ranges::find(applied_objects, object_id, &Applied_Object::object_id);
	if (!object_index || applied == applied_objects.end())
		return warnings;
	const std::vector<Object_Part>& parts = scene->get_objects()[*object_index].parts;
	for (std::size_t i = 0; i < applied->parts.size(); ++i)
	{
		if (!applied->parts[i].warning.empty())
			warnings.push_back("Part " + std::to_string(i + 1) + " ('" + parts[i].name + "'): " + applied->parts[i].warning);
	}
	return warnings;
}

double Xray_View::measure_difference_with_new_adapter()
{
	if (!is_image_valid || !(image.beam_value > 0.0f))
		return -1.0;

	const Xray_Image in_place_image = image;
	apply_setup(true);
	if (!is_image_valid || image.pixels.size() != in_place_image.pixels.size())
		return -1.0;

	float largest_difference{ 0.0f };
	for (std::size_t i = 0; i < image.pixels.size(); ++i)
		largest_difference = std::max(largest_difference, std::abs(in_place_image.pixels[i] - image.pixels[i]));
	return static_cast<double>(largest_difference) / in_place_image.beam_value;
}

std::string Xray_View::find_geometry_problem(const Xray_Setup& setup_to_check) const
{
	if (!scene)
		return "";

	const std::array<float, 3> direction     = setup_to_check.get_direction();
	const Scene_Object*        source_object = scene->find_object_around_point(setup_to_check.source_position);
	if (source_object)
		return "the source is inside '" + source_object->name + "'";

	// the library also projects what is behind the source, which spoils the image of what is in front
	const Scene_Object* behind_object = scene->find_object_not_in_front(setup_to_check.source_position, direction);
	if (behind_object)
		return "'" + behind_object->name + "' is not wholly in front of the source";

	// and it counts what is behind the detector, which follows the beam, as if it were in front. An object can touch the detector
	const Scene_Object* detector_object =
		scene->find_object_not_in_front(setup_to_check.get_detector_position(), { -direction[0], -direction[1], -direction[2] }, 0.0f);
	if (detector_object)
		return "'" + detector_object->name + "' is not wholly in front of the detector";

	return "";
}

void Xray_View::compute()
{
	if (!adapter || !error.empty())
		return;
	if (!has_meshes())
	{ // the library needs at least one mesh: a scene without objects has no image
		is_image_valid = false;
		return;
	}

	const auto start = std::chrono::steady_clock::now();
	error            = adapter->compute_image(image);
	compute_time_ms  = get_milliseconds_since(start);
	timings          = adapter->get_timings();

	if (!error.empty())
	{
		is_image_valid = false;
		std::cerr << "[ERROR::XRAY_VIEW::compute] " << error << std::endl;
		return;
	}

	is_image_valid = image.width > 0 && image.height > 0 && image.pixels.size() == static_cast<std::size_t>(image.width) * image.height;
	if (!is_image_valid)
	{
		error = "The image has " + std::to_string(image.pixels.size()) + " pixels for " + std::to_string(image.width) + " by " +
			std::to_string(image.height);
		std::cerr << "[ERROR::XRAY_VIEW::compute] " << error << std::endl;
		return;
	}

	// the library numbers the columns as seen from the source, looking along +z, where +x is on the left. The image is mirrored so
	// that it is seen from the detector, looking along -z, as the 3D camera of the scene looks: +x is on the right and +y is up
	const auto mirror_start = std::chrono::steady_clock::now();
	for (unsigned int row = 0; row < image.height; ++row)
	{
		const auto first = image.pixels.begin() + static_cast<std::ptrdiff_t>(row) * image.width;
		std::reverse(first, first + image.width);
	}

	mirror_ms        = get_milliseconds_since(mirror_start);
	is_texture_dirty = true;
	if (is_console_output_enabled)
	{
		std::cout << "[INFO::XRAY_VIEW::compute] X-ray image of " << image.width << " by " << image.height << " pixels computed in "
				  << compute_time_ms << " ms" << std::endl;
	}
}

void Xray_View::update_texture()
{
	if (!is_image_valid)
		return;

	if (texture != 0 && (texture_width != image.width || texture_height != image.height))
	{ // the storage of a texture cannot change its size: it is created again
		glDeleteTextures(1, &texture);
		texture = 0;
	}

	const auto creation_start = std::chrono::steady_clock::now();
	if (texture == 0)
	{ // one byte per pixel, shown as grey (the red channel is copied to the three colour channels)
		texture_width  = image.width;
		texture_height = image.height;
		glCreateTextures(GL_TEXTURE_2D, 1, &texture);
		glTextureStorage2D(texture, 1, GL_R8, static_cast<GLsizei>(image.width), static_cast<GLsizei>(image.height));
		glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTextureParameteri(texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTextureParameteri(texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		const GLint swizzle[4]{ GL_RED, GL_RED, GL_RED, GL_ONE };
		glTextureParameteriv(texture, GL_TEXTURE_SWIZZLE_RGBA, swizzle);
	}

	const double creation_ms = get_milliseconds_since(creation_start);

	const auto                      grey_start = std::chrono::steady_clock::now();
	const std::vector<std::uint8_t> grey       = Xray_Display::convert_to_grey(image, display_settings);
	grey_ms                                    = get_milliseconds_since(grey_start);

	// the rows are tightly packed (one byte per pixel), whatever the width
	const auto copy_start = std::chrono::steady_clock::now();
	GLint      alignment{ 4 };
	glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTextureSubImage2D(
		texture,
		0,
		0,
		0,
		static_cast<GLsizei>(image.width),
		static_cast<GLsizei>(image.height),
		GL_RED,
		GL_UNSIGNED_BYTE,
		grey.data());
	glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);

	// the driver may finish the transfer to the GPU later, so this is the time that the application waits
	upload_ms        = creation_ms + get_milliseconds_since(copy_start);
	is_texture_dirty = false;
	if (is_console_output_enabled)
	{
		std::cout << "[INFO::XRAY_VIEW::update_texture] grey conversion " << grey_ms << " ms, texture upload " << upload_ms << " ms"
				  << std::endl;
	}
}

unsigned int Xray_View::get_images_in_last_seconds()
{
	const auto now = std::chrono::steady_clock::now();
	std::erase_if(image_times, [now](std::chrono::steady_clock::time_point time) {
		return now - time > std::chrono::seconds{ IMAGE_COUNT_SECONDS };
	});

	const auto count            = static_cast<unsigned int>(image_times.size());
	most_images_in_last_seconds = std::max(most_images_in_last_seconds, count);
	return count;
}

void Xray_View::draw_setup_window()
{
	// the window is under the X-ray window, at the right of the 3D view
	const ImVec2 display = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos(ImVec2{ std::max(display.x - 580.0f, 0.0f), 410.0f }, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2{ 560.0f, 470.0f }, ImGuiCond_FirstUseEver);
	ImGui::Begin("X-ray setup");

	// the values are clamped by the sliders (also when a value is typed), so that they are always valid
	bool      is_changed{ false };
	const int clamp_flag = ImGuiSliderFlags_AlwaysClamp;
	is_changed |= ImGui::SliderFloat("Energy (keV)", &setup.energy, Xray_Setup::MIN_ENERGY, Xray_Setup::MAX_ENERGY, "%.0f", clamp_flag);


	// the tube is free: its position, where it points (yaw about the axis y, pitch towards +y), and the detector, which follows the beam
	// at a distance of the source and is turned about the beam by the roll. They are drag fields with a fine step per pixel (Shift drags
	// 10 times faster, Alt 100 times slower, and a double click or Ctrl+click types a value), so that a threshold can be reached exactly
	is_changed |= ImGui::DragFloat3(
		"Source position (cm)",
		setup.source_position.data(),
		POSITION_DRAG_SPEED,
		Xray_Setup::MIN_SOURCE_POSITION,
		Xray_Setup::MAX_SOURCE_POSITION,
		"%.1f",
		clamp_flag);
	is_changed |=
		ImGui::DragFloat("Yaw (degrees)", &setup.yaw, ANGLE_DRAG_SPEED, Xray_Setup::MIN_YAW, Xray_Setup::MAX_YAW, "%.1f", clamp_flag);
	is_changed |= ImGui::DragFloat(
		"Pitch (degrees)",
		&setup.pitch,
		ANGLE_DRAG_SPEED,
		Xray_Setup::MIN_PITCH,
		Xray_Setup::MAX_PITCH,
		"%.1f",
		clamp_flag);
	is_changed |=
		ImGui::DragFloat("Roll (degrees)", &setup.roll, ANGLE_DRAG_SPEED, Xray_Setup::MIN_ROLL, Xray_Setup::MAX_ROLL, "%.1f", clamp_flag);
	if (ImGui::Button("Aim at the centre of the scene"))
	{ // the yaw and the pitch that point the beam at the origin from where the source is
		setup.aim_at({ 0.0f, 0.0f, 0.0f });
		is_changed = true;
	}
	is_changed |= ImGui::DragFloat(
		"Source to detector (cm)",
		&setup.source_detector_distance,
		POSITION_DRAG_SPEED,
		Xray_Setup::MIN_SOURCE_DETECTOR_DISTANCE,
		Xray_Setup::MAX_SOURCE_DETECTOR_DISTANCE,
		"%.1f",
		clamp_flag);
	is_changed |= ImGui::SliderFloat(
		"Pixel size (mm)",
		&setup.pixel_size,
		Xray_Setup::MIN_PIXEL_SIZE,
		Xray_Setup::MAX_PIXEL_SIZE,
		"%.1f",
		clamp_flag);

	// a new number of pixels is applied in place like the other values, so the image follows the slider while it is dragged
	int width  = static_cast<int>(setup.width_in_pixels);
	int height = static_cast<int>(setup.height_in_pixels);
	if (ImGui::SliderInt("Detector width (pixels)", &width, Xray_Setup::MIN_PIXELS, Xray_Setup::MAX_PIXELS, "%d", clamp_flag))
	{
		setup.width_in_pixels = static_cast<unsigned int>(width);
		is_changed            = true;
	}
	if (ImGui::SliderInt("Detector height (pixels)", &height, Xray_Setup::MIN_PIXELS, Xray_Setup::MAX_PIXELS, "%d", clamp_flag))
	{
		setup.height_in_pixels = static_cast<unsigned int>(height);
		is_changed             = true;
	}

	// the texts wrap at the right edge of the window, whatever its size
	const float magnification = setup.get_magnification();
	if (magnification > 0.0f)
	{
		ImGui::TextWrapped(
			"Magnification of the centre of the scene %.2f, detector %.0f x %.0f mm",
			magnification,
			setup.width_in_pixels * setup.pixel_size,
			setup.height_in_pixels * setup.pixel_size);
	}
	else
	{
		// in the colour of the other warnings (the wrap position of 0 is the edge of the content region)
		ImGui::PushTextWrapPos(0.0f);
		ImGui::TextColored(
			ImVec4{ 1.0f, 0.75f, 0.3f, 1.0f },
			"The centre of the scene is behind the source, detector %.0f x %.0f mm",
			setup.width_in_pixels * setup.pixel_size,
			setup.height_in_pixels * setup.pixel_size);
		ImGui::PopTextWrapPos();
	}

	ImGui::Checkbox("Recompute on change", &is_auto_recompute);
	ImGui::SameLine();
	const bool is_apply_pressed = ImGui::Button("Apply");
	ImGui::SameLine();
	if (ImGui::Button("Reset"))
	{
		setup      = Xray_Setup{};
		is_changed = true;
	}
	ImGui::Checkbox("Print the times to the console", &is_console_output_enabled);
	ImGui::Checkbox("Show the tube and the detector in the 3D view", &is_tube_shown);
	draw_tube_options();

	if (is_changed)
		is_setup_dirty = true;
	if (is_setup_dirty && (is_auto_recompute || is_apply_pressed))
		apply_setup();

	// the times of the last image, in milliseconds
	ImGui::Separator();
	if (is_image_valid)
	{
		ImGui::TextWrapped(
			"Last image: %.1f ms in all, %u meshes, %s",
			apply_ms,
			timings.mesh_count,
			was_updated_in_place ? (was_resized_in_place ? "the adapter updated and resized in place" : "the adapter updated in place")
								 : "a new adapter");
		if (was_updated_in_place)
		{
			ImGui::TextWrapped("Update of the beam and the detector %.1f", update_ms);
		}
		else
		{
			ImGui::TextWrapped(
				"Destroy %.1f, create %.1f, initialise %.1f (GLEW %.1f, renderer %.1f), scene %.1f, add meshes %.1f",
				adapter_reset_ms,
				adapter_create_ms,
				timings.initialise_ms,
				timings.glew_ms,
				timings.renderer_initialise_ms,
				scene_ms,
				timings.add_meshes_ms);
		}
		ImGui::TextWrapped(
			"Computation %.1f, read-back %.1f, mirror %.1f, grey %.1f, texture %.1f",
			timings.computation_ms,
			timings.read_back_ms,
			mirror_ms,
			grey_ms,
			upload_ms);
		ImGui::TextWrapped("Compute call %.1f, state guard %.1f in all the calls", compute_time_ms, timings.guard_ms);
	}
	ImGui::TextWrapped(
		"Images computed in the last %d seconds: %u (most: %u), frames per second: %.0f",
		IMAGE_COUNT_SECONDS,
		get_images_in_last_seconds(),
		most_images_in_last_seconds,
		ImGui::GetIO().Framerate);

	ImGui::End();
}

void Xray_View::draw_tube_options()
{
	if (!ImGui::CollapsingHeader("Display options of the tube, the detector, and the beam"))
		return;

	// the options only change the look of the 3D view, never the X-ray image; they are greyed out while the display is off
	ImGui::BeginDisabled(!is_tube_shown);
	const int  clamp_flag   = ImGuiSliderFlags_AlwaysClamp;
	const int  colour_flags = ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf;
	const auto part_line    = [&](const char* label, Tube_Display_Style::Part& part) {
		ImGui::PushID(label);
		ImGui::Checkbox("##shown", &part.is_shown);
		ImGui::SameLine();
		ImGui::ColorEdit4(label, part.colour.data(), colour_flags);
		ImGui::PopID();
	};

	part_line("Volume of the beam", tube_style.volume);
	ImGui::PushID("edges");
	ImGui::Checkbox("##shown", &tube_style.edges.is_shown);
	ImGui::SameLine();
	ImGui::BeginDisabled(tube_style.are_edges_linked_to_volume);
	ImGui::ColorEdit4("Edges of the beam", tube_style.edges.colour.data(), colour_flags);
	ImGui::EndDisabled();
	ImGui::PopID();
	ImGui::Checkbox("Edges in the colour of the volume (opaque)", &tube_style.are_edges_linked_to_volume);
	ImGui::DragFloat(
		"Edge thickness (cm)",
		&tube_style.edge_thickness,
		0.01f,
		Tube_Display_Style::MIN_EDGE_THICKNESS,
		Tube_Display_Style::MAX_EDGE_THICKNESS,
		"%.2f",
		clamp_flag);
	part_line("Detector plate", tube_style.plate);
	ImGui::DragFloat(
		"Plate thickness (cm)",
		&tube_style.plate_thickness,
		0.05f,
		Tube_Display_Style::MIN_PLATE_THICKNESS,
		Tube_Display_Style::MAX_PLATE_THICKNESS,
		"%.2f",
		clamp_flag);
	part_line("Tube housing", tube_style.housing);
	ImGui::DragFloat(
		"Housing radius (cm)",
		&tube_style.housing_radius,
		0.1f,
		Tube_Display_Style::MIN_HOUSING_RADIUS,
		Tube_Display_Style::MAX_HOUSING_RADIUS,
		"%.1f",
		clamp_flag);
	ImGui::DragFloat(
		"Housing length (cm)",
		&tube_style.housing_length,
		0.1f,
		Tube_Display_Style::MIN_HOUSING_LENGTH,
		Tube_Display_Style::MAX_HOUSING_LENGTH,
		"%.1f",
		clamp_flag);
	if (ImGui::Button("Reset the display options"))
		tube_style = Tube_Display_Style{};
	ImGui::EndDisabled();
}

void Xray_View::draw_window()
{
	// the window is at the right of the 3D view, where it is visible from the first frame
	const ImVec2 display = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos(ImVec2{ std::max(display.x - 580.0f, 0.0f), 20.0f }, ImGuiCond_FirstUseEver);
	// the window has room for the image, or only for the controls in the single view, and is resized when the view changes
	const ImVec2 size{ 560.0f, is_single_view ? 140.0f : 380.0f };
	ImGui::SetNextWindowSize(size, is_single_view != was_single_view ? ImGuiCond_Always : ImGuiCond_FirstUseEver);
	if (!is_single_view)
		ImGui::SetNextWindowSizeConstraints(ImVec2{ MIN_WINDOW_WIDTH, MIN_WINDOW_HEIGHT }, ImVec2{ FLT_MAX, FLT_MAX });
	was_single_view = is_single_view;
	ImGui::Begin("X-ray");

	ImGui::Checkbox("Single X-ray view", &is_single_view);
	ImGui::SameLine();
	if (ImGui::Button("Recompute"))
	{ // after an error, the adapter is created again
		if (error.empty() && adapter)
			compute();
		else
			apply_setup();
	}

	int mode = static_cast<int>(display_settings.mode);
	if (ImGui::Combo("Scale", &mode, "Linear\0Logarithmic\0"))
	{
		display_settings.mode = static_cast<Xray_Display_Mode>(mode);
		is_texture_dirty      = true;
	}
	if (ImGui::Checkbox("Negative", &display_settings.is_negative))
		is_texture_dirty = true;
	ImGui::SameLine();
	ImGui::Checkbox("Seen from the source", &display_settings.is_seen_from_source); // only the drawing changes, not the texture
	ImGui::SetItemTooltip(
		"Off: the image is seen from the detector, looking back at the source, as the first 3D view looks.\n"
		"On: the image is seen from the source, looking along the beam (left and right are swapped).");

	if (!error.empty())
	{
		// the text wraps at the right edge of the window (a wrap position of 0 is the edge of the content region)
		ImGui::PushTextWrapPos(0.0f);
		ImGui::TextColored(ImVec4{ 1.0f, 0.4f, 0.4f, 1.0f }, "Error: %s", error.c_str());
		ImGui::PopTextWrapPos();
	}
	else if (scene->get_objects().empty())
	{
		ImGui::TextWrapped("The scene has no objects, so there is no X-ray image.");
	}
	else if (geometry_problem.empty() && !has_meshes())
	{
		ImGui::TextWrapped("No object has a mesh that the X-ray image can show, so there is no image (the console says why).");
	}
	else
	{
		if (!geometry_problem.empty())
		{ // the wrap position of 0 is the edge of the content region
			ImGui::PushTextWrapPos(0.0f);
			ImGui::TextColored(
				ImVec4{ 1.0f, 0.75f, 0.3f, 1.0f },
				"Not computed: %s.%s",
				geometry_problem.c_str(),
				is_image_valid ? " The last image is shown." : "");
			ImGui::PopTextWrapPos();
		}
		if (is_image_valid)
		{
			ImGui::TextWrapped(
				"%u x %u pixels of %.1f mm, %.0f keV, computed in %.0f ms",
				image.width,
				image.height,
				image_setup.pixel_size,
				image_setup.energy,
				compute_time_ms);
		}
	}

	if (is_texture_dirty)
		update_texture();

	if (get_is_image_shown() && !is_single_view)
	{ // the first row of the image is the bottom of the detector, which is the bottom of the texture: the image is flipped vertically,
	  // and also horizontally when it is seen from the source (see Xray_Display::get_texture_corners)
		ImVec2 offset;
		ImVec2 size;
		fit_in_area(ImGui::GetContentRegionAvail(), static_cast<float>(image.width) / static_cast<float>(image.height), offset, size);
		const std::array<float, 4> corners = Xray_Display::get_texture_corners(display_settings);
		ImGui::Image(get_texture_id(texture), size, ImVec2{ corners[0], corners[1] }, ImVec2{ corners[2], corners[3] });
	}
	else if (get_is_image_shown())
	{
		ImGui::TextWrapped("The image is shown behind the windows.");
	}

	ImGui::End();
}

void Xray_View::draw_background() const
{
	const ImVec2 display   = ImGui::GetIO().DisplaySize;
	ImDrawList*  draw_list = ImGui::GetBackgroundDrawList();
	draw_list->AddRectFilled(ImVec2{ 0.0f, 0.0f }, display, IM_COL32(0, 0, 0, 255));
	if (get_is_image_shown())
	{
		ImVec2 offset;
		ImVec2 size;
		fit_in_area(display, static_cast<float>(image.width) / static_cast<float>(image.height), offset, size);

		const std::array<float, 4> corners = Xray_Display::get_texture_corners(display_settings);
		draw_list->AddImage(
			get_texture_id(texture),
			offset,
			ImVec2{ offset.x + size.x, offset.y + size.y },
			ImVec2{ corners[0], corners[1] },
			ImVec2{ corners[2], corners[3] });
	}

	// the image is drawn behind every window, where ImGui does not see the mouse: without a window there, the Engine would take a click
	// on the image for a click in the hidden 3D view and select the node behind it. This window covers the whole display, draws
	// nothing, and takes no focus; with NoBringToFrontOnFocus, ImGui puts it behind the other windows when it is created and never
	// brings it to the front, so the other windows stay usable over it
	ImGui::SetNextWindowPos(ImVec2{ 0.0f, 0.0f });
	ImGui::SetNextWindowSize(display);
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
		ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoFocusOnAppearing |
		ImGuiWindowFlags_NoNav;
	ImGui::Begin(SINGLE_VIEW_WINDOW_NAME, nullptr, flags);
	ImGui::End();
}

double Xray_View::get_transmission_at(float x, float y) const
{
	return get_transmission_at(std::array<float, 3>{ x, y, 0.0f });
}

double Xray_View::get_transmission_at(const std::array<float, 3>& point) const
{
	// the source of the setup of the image projects the point on the detector, in millimetres from its centre, which is the pixel at
	// half of the width and of the height (the image is mirrored, so that +x of the detector is on its right: see compute)
	double x_on_detector{ 0.0 };
	double y_on_detector{ 0.0 };
	if (!image_setup.project(point, x_on_detector, y_on_detector))
		return -1.0;

	const double column   = image.width / 2.0 + x_on_detector / image_setup.pixel_size;
	const double row      = image.height / 2.0 + y_on_detector / image_setup.pixel_size;
	const int    centre_x = static_cast<int>(std::floor(column));
	const int    centre_y = static_cast<int>(std::floor(row));
	if (centre_x < 1 || centre_y < 1 || centre_x + 1 >= static_cast<int>(image.width) || centre_y + 1 >= static_cast<int>(image.height))
		return -1.0;

	double sum{ 0.0 };
	for (int j = centre_y - 1; j <= centre_y + 1; ++j)
		for (int i = centre_x - 1; i <= centre_x + 1; ++i) sum += image.pixels[static_cast<std::size_t>(j) * image.width + i];
	return sum / 9.0 / image.beam_value;
}

std::string Xray_View::check_current_image(double& water_transmission, double& iron_transmission) const
{
	water_transmission = -1.0;
	iron_transmission  = -1.0;

	if (!error.empty() || !is_image_valid)
		return "There is no valid image: " + error;
	if (!(image.beam_value > 0.0f))
		return "The image has no beam";
	if (!std::all_of(image.pixels.begin(), image.pixels.end(), [](float value) { return std::isfinite(value) && value >= 0.0f; }))
		return "The image has negative or non-finite values";

	// the corners of the detector are far from the objects: the beam there is nearly unattenuated
	double corner_transmission{ 1.0 };
	for (const std::size_t index : { std::size_t{ 0 },
									 std::size_t{ image.width - 1 },
									 std::size_t{ image.pixels.size() - image.width },
									 std::size_t{ image.pixels.size() - 1 } })
		corner_transmission = std::min(corner_transmission, static_cast<double>(image.pixels[index]) / image.beam_value);
	std::cout << "[INFO::XRAY_VIEW::check_image] lowest transmission in the corners: " << corner_transmission << std::endl;
	if (corner_transmission < 0.9)
		return "The corners of the image are attenuated (transmission " + std::to_string(corner_transmission) + ")";

	// each object attenuates the beam where its centre projects
	for (const Scene_Object& object : scene->get_objects())
	{
		const double transmission = get_transmission_at(object.position);
		std::cout << "[INFO::XRAY_VIEW::check_image] transmission behind '" << object.name << "': " << transmission << std::endl;
		if (!(transmission >= 0.0 && transmission < 0.9))
			return "The beam is not attenuated behind '" + object.name + "' (transmission " + std::to_string(transmission) + ")";
		if (object.name == "Water Sphere")
			water_transmission = transmission;
		if (object.name == "Iron Sphere")
			iron_transmission = transmission;
	}
	return "";
}

void Xray_View::check_image()
{
	const auto fail = [](const std::string& reason) {
		std::cerr << "[ERROR::XRAY_VIEW::check_image] " << reason << std::endl;
	};

	// the first image, with the setup of the start
	double      water{ -1.0 };
	double      iron{ -1.0 };
	std::string reason = check_current_image(water, iron);
	if (!reason.empty())
	{
		fail(reason);
		return;
	}
	if (water >= 0.0 && iron >= 0.0 && !(iron < water))
	{
		fail(
			"The iron sphere does not attenuate more than the water sphere (" + std::to_string(iron) + " and " + std::to_string(water) +
			")");
		return;
	}

	// a lower energy attenuates more (the mass attenuation coefficient of water is 0.268 cm2/g at 40 keV and 0.184 cm2/g at 80 keV, so
	// the 8 cm of the water sphere transmit 12 percent instead of 23 percent)
	const Xray_Setup original = setup;
	setup.energy              = 40.0f;
	apply_setup();
	double water_at_40_kev{ -1.0 };
	double iron_at_40_kev{ -1.0 };
	reason = check_current_image(water_at_40_kev, iron_at_40_kev);
	std::cout << "[INFO::XRAY_VIEW::check_image] transmission behind the water sphere: " << water << " at 80 keV, " << water_at_40_kev
			  << " at 40 keV" << std::endl;
	if (!reason.empty())
	{
		fail("At 40 keV: " + reason);
		return;
	}
	if (water >= 0.0 && !(water_at_40_kev < 0.8 * water))
	{
		fail(
			"The water sphere does not attenuate more at 40 keV (" + std::to_string(water_at_40_kev) + ") than at 80 keV (" +
			std::to_string(water) + ")");
		return;
	}

	// objects behind the source, which looks along +z: partly (the source above the middle of them) and wholly (the source past all of
	// them); and objects behind the detector: partly (a small detector above them, which touches none) and wholly. The setup is refused
	// with the reason, and the last image stays
	const std::vector<float> last_pixels = image.pixels;
	const auto               is_refused  = [&](const std::string& expected) {
		apply_setup();
		std::cout << "[INFO::XRAY_VIEW::check_image] with the source at (" << setup.source_position[0] << ", " << setup.source_position[1]
				  << ", " << setup.source_position[2] << ") cm and the detector " << setup.source_detector_distance << " cm from it: '"
				  << geometry_problem << "'" << std::endl;
		return geometry_problem.find(expected) != std::string::npos && is_image_valid && image.pixels == last_pixels;
	};
	setup = original;
	for (const std::array<float, 3>& position : { std::array<float, 3>{ 0.0f, 12.0f, 0.0f }, std::array<float, 3>{ 0.0f, 0.0f, 20.0f } })
	{
		setup.source_position = position;
		if (!is_refused("in front of the source"))
		{
			fail("The objects behind the source were not refused, or the last image did not stay");
			return;
		}
	}
	setup                  = original;
	setup.width_in_pixels  = 64;
	setup.height_in_pixels = 64;
	for (const std::array<float, 3>& position :
		 { std::array<float, 3>{ 0.0f, 30.0f, -100.0f }, std::array<float, 3>{ 0.0f, 0.0f, -120.0f } })
	{
		setup.source_position          = position;
		setup.source_detector_distance = 100.0f; // the detector at z = 0, through the middle of the objects, and at z = -20
		if (!is_refused("in front of the detector"))
		{
			fail("The objects behind the detector were not refused, or the last image did not stay");
			return;
		}
	}

	// a detector of 32 by 32 mm wholly in the shadow of the water sphere (12 cm wide on it): no pixel gets the whole beam, and the
	// sphere is as dark as in the first image, because the image is relative to the beam and not to its brightest pixel
	const auto water_sphere = std::ranges::find(scene->get_objects(), "Water Sphere", &Scene_Object::name);
	if (water_sphere != scene->get_objects().end())
	{
		setup = original;
		setup.aim_at(water_sphere->position);
		setup.width_in_pixels  = 64;
		setup.height_in_pixels = 64;
		setup.pixel_size       = 0.5f;
		apply_setup();
		const double covered = is_image_valid ? get_transmission_at(water_sphere->position) : -1.0;
		const double brightest =
			is_image_valid ? static_cast<double>(*std::max_element(image.pixels.begin(), image.pixels.end())) / image.beam_value : -1.0;
		std::cout << "[INFO::XRAY_VIEW::check_image] with the detector in the shadow of the water sphere: transmission " << covered
				  << " (in the first image " << water << "), brightest pixel " << brightest << std::endl;
		if (!is_image_valid || !(std::abs(covered - water) <= 0.03 * water) || !(brightest < 0.5))
		{
			fail("An object that covers the whole detector is not as dark as in the first image");
			return;
		}
	}

	// another geometry and another detector: the adapter is resized in place, the image has the new size, and the shadows are where
	// the new magnification puts them
	setup                          = original;
	setup.source_position          = { 0.0f, 0.0f, -150.0f };
	setup.source_detector_distance = 250.0f;
	setup.pixel_size               = 4.0f;
	setup.width_in_pixels          = 128;
	setup.height_in_pixels         = 64;
	apply_setup();
	if (!was_updated_in_place || !was_resized_in_place)
	{
		fail("A new number of pixels did not resize the adapter in place");
		return;
	}
	reason = check_current_image(water, iron);
	if (reason.empty() && (image.width != 128 || image.height != 64))
		reason = "The image is " + std::to_string(image.width) + " by " + std::to_string(image.height) + " pixels, not 128 by 64";
	if (reason.empty())
	{ // the texture is created again with the new size, without an error of OpenGL
		while (glGetError() != GL_NO_ERROR)
		{}
		update_texture();
		if (glGetError() != GL_NO_ERROR || texture == 0 || texture_width != 128 || texture_height != 64)
			reason = "The texture of the image was not created again with the new size";
	}
	if (reason.empty() && water >= 0.0 && iron >= 0.0 && !(iron < water))
		reason = "The iron sphere does not attenuate more than the water sphere";
	if (!reason.empty())
	{
		fail("With another geometry and detector: " + reason);
		return;
	}
	{ // the image resized in place is the one of a new adapter with the same setup
		const Xray_Image resized_image = image;
		apply_setup(true);
		float resized_difference{ 0.0f };
		for (std::size_t i = 0; i < image.pixels.size() && i < resized_image.pixels.size(); ++i)
			resized_difference = std::max(resized_difference, std::abs(resized_image.pixels[i] - image.pixels[i]));
		std::cout
			<< "[INFO::XRAY_VIEW::check_image] the image resized in place to 128 by 64 pixels differs from the one of a new adapter by "
			<< resized_difference << " (the unattenuated beam is " << image.beam_value << ")" << std::endl;
		if (was_updated_in_place || !is_image_valid || resized_image.pixels.size() != image.pixels.size() ||
			!(resized_difference <= 1.0e-3f * image.beam_value))
		{
			fail("The image resized in place is not the one of a new adapter");
			return;
		}
	}

	// a free tube: the source beside and above the scene, aimed at its centre, with the detector rolled. It is set in place (from a new
	// adapter with the setup of the start), the shadow of each object is where the projection of the setup puts its centre, and the
	// corners are clear
	setup = original;
	apply_setup(true);
	setup.source_position = { 60.0f, 30.0f, -90.0f };
	setup.aim_at({ 0.0f, 0.0f, 0.0f });
	setup.roll                     = 25.0f;
	setup.source_detector_distance = 170.0f;
	setup.pixel_size               = 3.0f;
	apply_setup();
	if (!was_updated_in_place)
	{
		fail("A change of the geometry with the same number of pixels did not update the adapter in place");
		return;
	}
	std::cout << "[INFO::XRAY_VIEW::check_image] free tube: source (60, 30, -90) cm, yaw " << setup.yaw << ", pitch " << setup.pitch
			  << ", roll " << setup.roll << " degrees" << std::endl;
	reason = check_current_image(water, iron);
	if (!reason.empty())
	{
		fail("With a free tube: " + reason);
		return;
	}

	// the update in place gives the image of a new adapter: the same geometry, once in place and once with a new adapter
	const Xray_Image in_place_image = image;
	apply_setup(true);
	if (was_updated_in_place || !is_image_valid)
	{
		fail("The new adapter was not created, or its image is not valid");
		return;
	}
	if (in_place_image.width != image.width || in_place_image.height != image.height)
	{
		fail("The image updated in place and the one of a new adapter have different sizes");
		return;
	}
	float largest_difference{ 0.0f };
	for (std::size_t i = 0; i < image.pixels.size(); ++i)
		largest_difference = std::max(largest_difference, std::abs(in_place_image.pixels[i] - image.pixels[i]));
	std::cout << "[INFO::XRAY_VIEW::check_image] the image updated in place differs from the one of a new adapter by " << largest_difference
			  << " (the unattenuated beam is " << image.beam_value << ")" << std::endl;
	if (!(largest_difference <= 1.0e-3f * image.beam_value))
	{
		fail("The image updated in place is not the one of a new adapter");
		return;
	}

	// the setup of the start again (it also checks that the image comes back)
	setup = original;
	apply_setup();
	reason = check_current_image(water, iron);
	if (reason.empty() && (image.width != original.width_in_pixels || image.height != original.height_in_pixels))
		reason = "The image has not its first size again";
	if (!reason.empty())
	{
		fail("With the setup of the start again: " + reason);
		return;
	}

	std::cout << "[SUCCESS::XRAY_VIEW::check_image] The X-ray images of the scene are valid, each object attenuates the beam, the "
				 "changes of the setup take effect, a free tube puts the shadows where its projection says, and the update in place gives "
				 "the image of a new adapter"
			  << std::endl;
	is_check_passed = true;
}
