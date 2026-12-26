/*
 * Scene_Test.cpp
 * This file is the test of the scene library: the shapes (closed surfaces with outward triangles and the volume they
 * should have), the table of materials, the default scene with its conversion to X-ray meshes (the units and the
 * transforms), the identifiers of the objects, the changes that the panel makes (a material, a transform, and a removal), and the
 * bounds, with the objects that are not in front of the source or of the detector, and the objects that come from a model file. It needs no
 * OpenGL context. It returns an error code if a check fails, and prints each failure with the format of the Engine's messages.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <numbers>
#include <random>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "scene/Mesh_Converter.h"
#include "scene/Scene.h"
#include "scene/Scene_Material_Table.h"
#include "scene/Shape_Factory.h"

namespace
{
	int failures{ 0 };

	void check(bool condition, const std::string& what)
	{
		if (!condition)
		{
			++failures;
			std::cerr << "[ERROR::SCENE_TEST::check] " << what << std::endl;
		}
	}

	bool is_near(double value, double expected, double relative_tolerance)
	{
		return std::abs(value - expected) <= relative_tolerance * std::abs(expected);
	}

	// Checks the indices, the normal vectors, and that the surface is closed (every edge is used once in each direction)
	void check_shape(const Shape_Data& shape, const std::string& name)
	{
		check(shape.vertices.size() % Shape_Data::FLOATS_PER_VERTEX == 0, name + ": the vertices are not in groups of eight floats");
		check(!shape.indices.empty() && shape.indices.size() % 3 == 0, name + ": the indices are not in groups of three");

		for (std::uint32_t index : shape.indices) check(index < shape.get_vertex_count(), name + ": an index is outside of the vertices");

		for (std::size_t i = 0; i < shape.get_vertex_count(); ++i)
		{
			const float* vertex = &shape.vertices[i * Shape_Data::FLOATS_PER_VERTEX];
			const double length = std::sqrt(
				static_cast<double>(vertex[3]) * vertex[3] + static_cast<double>(vertex[4]) * vertex[4] +
				static_cast<double>(vertex[5]) * vertex[5]);
			check(is_near(length, 1.0, 1e-4), name + ": a normal vector is not a unit vector");
		}

		// the vertices that share a position (the copies of the faces and of the seam) are the same point
		const auto key = [&shape](std::uint32_t index) {
			const float* vertex = &shape.vertices[static_cast<std::size_t>(index) * Shape_Data::FLOATS_PER_VERTEX];
			return std::make_tuple(std::lround(vertex[0] * 1000.0f), std::lround(vertex[1] * 1000.0f), std::lround(vertex[2] * 1000.0f));
		};
		std::map<std::pair<std::tuple<long, long, long>, std::tuple<long, long, long>>, int> directed_edges;
		for (std::size_t i = 0; i + 2 < shape.indices.size(); i += 3)
		{
			for (int corner = 0; corner < 3; ++corner)
				++directed_edges[{ key(shape.indices[i + corner]), key(shape.indices[i + (corner + 1) % 3]) }];
		}
		bool is_closed{ true };
		for (const auto& [edge, count] : directed_edges)
		{
			const auto opposite = directed_edges.find({ edge.second, edge.first });
			if (count != 1 || opposite == directed_edges.end() || opposite->second != 1)
				is_closed = false;
		}
		check(is_closed, name + ": the surface is not closed (an edge is not shared by two triangles with opposite directions)");
	}

	double volume_of(const Shape_Data& shape)
	{
		return Shape_Factory::compute_signed_volume(shape.vertices, Shape_Data::FLOATS_PER_VERTEX, shape.indices);
	}

	// Returns the x coordinate of the centre of the volume enclosed by the triangles (positions, three floats per vertex): the
	// average of the centres of the tetrahedra that join the triangles to the origin, weighted by their signed volumes
	double compute_centroid_x(const std::vector<float>& positions, const std::vector<std::uint32_t>& indices)
	{
		double weighted_x{ 0.0 }, volume{ 0.0 };
		for (std::size_t i = 0; i + 2 < indices.size(); i += 3)
		{
			const float* a           = &positions[static_cast<std::size_t>(indices[i]) * 3];
			const float* b           = &positions[static_cast<std::size_t>(indices[i + 1]) * 3];
			const float* c           = &positions[static_cast<std::size_t>(indices[i + 2]) * 3];
			const double tetrahedron = (static_cast<double>(a[0]) * (static_cast<double>(b[1]) * c[2] - static_cast<double>(b[2]) * c[1]) -
										static_cast<double>(a[1]) * (static_cast<double>(b[0]) * c[2] - static_cast<double>(b[2]) * c[0]) +
										static_cast<double>(a[2]) * (static_cast<double>(b[0]) * c[1] - static_cast<double>(b[1]) * c[0])) /
				6.0;
			weighted_x += tetrahedron * (static_cast<double>(a[0]) + b[0] + c[0]) / 4.0;
			volume += tetrahedron;
		}
		return weighted_x / volume;
	}

	void test_shapes()
	{
		constexpr double PI{ std::numbers::pi };

		const Shape_Data cube = Shape_Factory::make_cube(6.0f);
		check_shape(cube, "cube");
		check(cube.get_vertex_count() == 24 && cube.indices.size() == 36, "cube: it should have 24 vertices and 12 triangles");
		check(is_near(volume_of(cube), 216.0, 1e-4), "cube: the volume of a cube of 6 cm should be 216 cm3");

		const unsigned int slices{ 32 }, stacks{ 16 };
		const Shape_Data   sphere = Shape_Factory::make_sphere(4.0f, slices, stacks);
		check_shape(sphere, "sphere");
		const double sphere_volume = volume_of(sphere);
		check(
			sphere_volume > 0.97 * (4.0 / 3.0) * PI * 64.0 && sphere_volume < (4.0 / 3.0) * PI * 64.0,
			"sphere: the volume should be a little below 4/3 pi r3 (an inscribed polyhedron)");

		const Shape_Data cylinder = Shape_Factory::make_cylinder(2.0f, 10.0f, slices);
		check_shape(cylinder, "cylinder");
		const double polygon_area = 0.5 * slices * 4.0 * std::sin(2.0 * PI / slices);
		check(
			is_near(volume_of(cylinder), 10.0 * polygon_area, 1e-4),
			"cylinder: the volume should be the height times the area of the polygon of its section");

		const Shape_Data pyramid = Shape_Factory::make_pyramid();
		check_shape(pyramid, "pyramid");
		check(pyramid.get_vertex_count() == 16 && pyramid.indices.size() == 18, "pyramid: it should have 16 vertices and 6 triangles");
		check(is_near(volume_of(pyramid), 1.0 / 3.0, 1e-6), "pyramid: the volume of a pyramid of base 1 and height 1 should be 1/3");
	}

	void test_materials()
	{
		const std::vector<Scene_Material>& materials = Scene_Material_Table::get_materials();
		check(materials.size() >= 4, "materials: there should be at least four");
		check(Scene_Material_Table::find("Water") == 0, "materials: water should be the first");
		check(
			Scene_Material_Table::find("Unobtainium") == materials.size(),
			"materials: an unknown name should give the number of materials");

		std::set<std::string> names;
		for (const Scene_Material& material : materials)
		{
			names.insert(material.name);
			check(
				!material.xray.compound.empty() && material.xray.density > 0.0,
				"materials: " + material.name + " has no compound or density");
		}
		check(names.size() == materials.size(), "materials: the names should be unique");
	}

	void test_default_scene()
	{
		const Scene scene = Scene::make_default_scene();
		check(scene.get_objects().size() == 4, "scene: the default scene should have four objects");

		std::set<std::string> names;
		for (const Scene_Object& object : scene.get_objects())
		{
			names.insert(object.name);
			check(
				object.parts.size() == 1 && object.parts[0].material_index < Scene_Material_Table::get_materials().size(),
				"scene: " + object.name + " has an invalid material");
		}
		check(names.size() == scene.get_objects().size(), "scene: the names of the objects should be unique");

		// the X-ray meshes are in millimetres, with the transforms applied
		const std::vector<Xray_Mesh> meshes = scene.make_xray_meshes();
		check(meshes.size() == scene.get_objects().size(), "scene: there should be one X-ray mesh per object");
		for (std::size_t i = 0; i < meshes.size(); ++i)
		{
			const Scene_Object& object = scene.get_objects()[i];
			const Xray_Mesh&    mesh   = meshes[i];

			// a rotation and a translation keep the volume: cm3 to mm3 is a factor of 1000
			const double volume = Shape_Factory::compute_signed_volume(mesh.positions, 3, mesh.indices);
			check(
				is_near(volume, volume_of(object.shape) * 1000.0, 1e-3),
				"scene: the volume of the X-ray mesh of " + object.name + " should be the one of its shape in mm3");

			// the centre of the volume is on the position of the object, in millimetres (every shape is centred on its origin)
			check(
				std::abs(compute_centroid_x(mesh.positions, mesh.indices) - object.position[0] * 10.0) < 0.05,
				"scene: the X-ray mesh of " + object.name + " is not at its position (in millimetres)");

			check(
				mesh.material.compound == Scene_Material_Table::get_materials()[object.parts[0].material_index].xray.compound,
				"scene: the X-ray material of " + object.name + " is wrong");
		}
	}

	// Checks the changes of the scene that the panel makes: the material of an object, and the removal of an object
	void test_scene_changes()
	{
		Scene scene = Scene::make_default_scene();
		check(scene.get_revision() > 0, "changes: a scene with objects should have a revision above zero");

		const std::size_t aluminium = Scene_Material_Table::find("Aluminium");
		check(aluminium < Scene_Material_Table::get_materials().size(), "changes: the table should have aluminium");

		// a new material changes the object, the revision, and the X-ray mesh
		std::uint64_t revision = scene.get_revision();
		check(scene.set_part_material(0, 0, aluminium), "changes: a valid change of material should succeed");
		check(scene.get_objects()[0].parts[0].material_index == aluminium, "changes: the object should have the new material");
		check(scene.get_revision() > revision, "changes: a change of material should raise the revision");
		check(
			scene.make_xray_meshes()[0].material.compound == Scene_Material_Table::get_materials()[aluminium].xray.compound,
			"changes: the X-ray mesh should take the new material");

		// an object or a material that does not exist changes nothing
		revision                        = scene.get_revision();
		const std::size_t material_here = scene.get_objects()[1].parts[0].material_index;
		check(!scene.set_part_material(99, 0, aluminium), "changes: a material of an object that does not exist should be refused");
		check(
			!scene.set_part_material(1, 0, Scene_Material_Table::get_materials().size()),
			"changes: a material that does not exist should be refused");
		check(!scene.set_part_material(1, 1, aluminium), "changes: a shape should have one part only");
		check(scene.get_objects()[1].parts[0].material_index == material_here, "changes: a refused change should change nothing");
		check(scene.get_revision() == revision, "changes: a refused change should not raise the revision");

		// the removal moves the other objects down
		const std::string second_name = scene.get_objects()[1].name;
		const std::size_t count       = scene.get_objects().size();
		check(scene.remove_object(0), "changes: removing an object should succeed");
		check(scene.get_objects().size() == count - 1, "changes: the scene should have one object less");
		check(scene.get_objects()[0].name == second_name, "changes: the next object should take the place of the removed one");
		check(scene.get_revision() > revision, "changes: a removal should raise the revision");
		revision = scene.get_revision();
		check(!scene.remove_object(count), "changes: removing an object that does not exist should be refused");
		check(scene.get_revision() == revision, "changes: a refused removal should not raise the revision");
	}

	// Checks the identifiers of the objects: unique, the same while the scene changes, and never used again
	void test_object_identifiers()
	{
		Scene                              scene = Scene::make_default_scene();
		const std::array<std::uint64_t, 4> ids{ scene.get_objects()[0].id,
												scene.get_objects()[1].id,
												scene.get_objects()[2].id,
												scene.get_objects()[3].id };
		check(!std::set<std::uint64_t>(ids.begin(), ids.end()).contains(0), "identifiers: 0 is for an object in no scene");
		check(std::set<std::uint64_t>(ids.begin(), ids.end()).size() == ids.size(), "identifiers: they should be unique");

		// a removal and the changes of an object keep the identifiers, and the index follows the place of the object
		const Scene_Object removed = scene.get_objects()[1];
		scene.remove_object(1);
		scene.set_object_position(1, { 1.0f, 2.0f, 3.0f });
		scene.set_part_material(1, 0, 0);
		check(
			scene.find_object_index(ids[0]) == std::size_t{ 0 } && scene.find_object_index(ids[2]) == std::size_t{ 1 } &&
				scene.find_object_index(ids[3]) == std::size_t{ 2 },
			"identifiers: the other objects should be found at their new places");
		check(!scene.find_object_index(ids[1]) && !scene.find_object_index(0), "identifiers: a removed object should not be found");

		// the same object added again is a new one, at the end, also when the last one was the one removed
		const std::uint64_t new_id = scene.add_object(removed);
		check(
			std::find(ids.begin(), ids.end(), new_id) == ids.end() && scene.find_object_index(new_id) == std::size_t{ 3 },
			"identifiers: an object that is added again should get a new identifier, at the end");
		scene.remove_object(3);
		check(scene.add_object(removed) > new_id, "identifiers: the identifier of the last object should not be used again");
	}

	// Checks the changes of the transform of an object (the limits, the refusals, the revision), the transform that the X-ray library
	// applies to the local meshes (it must give the world meshes), and the bounds that keep the tube outside of the objects
	void test_scene_transforms()
	{
		Scene scene = Scene::make_default_scene();

		// a value within the limits is set and raises the revision; the same value again changes nothing
		std::uint64_t revision = scene.get_revision();
		check(scene.set_object_position(0, { 3.0f, -4.0f, 5.0f }), "transform: a valid position should be accepted");
		check(
			scene.get_objects()[0].position == std::array<float, 3>{ 3.0f, -4.0f, 5.0f },
			"transform: the object should have the position");
		check(scene.get_revision() > revision, "transform: a new position should raise the revision");
		revision = scene.get_revision();
		check(scene.set_object_position(0, { 3.0f, -4.0f, 5.0f }), "transform: the same position should be accepted");
		check(scene.get_revision() == revision, "transform: the same position should not raise the revision");

		// the values are put within their limits (a value that is not a number goes to the lower limit)
		scene.set_object_position(0, { 100.0f, -100.0f, std::nanf("") });
		check(
			scene.get_objects()[0].position == std::array<float, 3>{ Scene::MAX_POSITION, Scene::MIN_POSITION, Scene::MIN_POSITION },
			"transform: the position should be put within its limits");
		scene.set_object_rotation(0, { 400.0f, -400.0f, 90.0f });
		check(
			scene.get_objects()[0].rotation == std::array<float, 3>{ Scene::MAX_ROTATION, Scene::MIN_ROTATION, 90.0f },
			"transform: the rotation should be put within its limits");
		scene.set_object_scale(0, { 0.0f, 100.0f, -1.0f });
		check(
			scene.get_objects()[0].scale == std::array<float, 3>{ Scene::MIN_SCALE, Scene::MAX_SCALE, Scene::MIN_SCALE },
			"transform: the scale should be put within its limits, and stay positive");

		// an object that does not exist is refused
		revision = scene.get_revision();
		check(
			!scene.set_object_position(99, { 0.0f, 0.0f, 0.0f }),
			"transform: the position of an object that does not exist should be refused");
		check(
			!scene.set_object_rotation(99, { 0.0f, 0.0f, 0.0f }),
			"transform: the rotation of an object that does not exist should be refused");
		check(!scene.set_object_scale(99, { 1.0f, 1.0f, 1.0f }), "transform: the scale of an object that does not exist should be refused");
		check(scene.get_revision() == revision, "transform: a refused change should not raise the revision");

		// the transform of the X-ray library moves the local meshes (millimetres) to the world meshes
		scene.set_object_position(1, { 4.0f, -3.0f, 2.0f });
		scene.set_object_rotation(1, { 20.0f, 30.0f, 40.0f });
		scene.set_object_scale(1, { 1.5f, 0.5f, 2.0f });
		const std::vector<Xray_Mesh> world_meshes = scene.make_xray_meshes();
		check(
			scene.make_xray_local_mesh(world_meshes.size()).positions.empty(),
			"transform: an object that does not exist should have no mesh");
		for (std::size_t i = 0; i < world_meshes.size(); ++i)
		{
			const Xray_Mesh local_mesh = scene.make_xray_local_mesh(i);
			check(
				local_mesh.positions.size() == world_meshes[i].positions.size() && local_mesh.indices == world_meshes[i].indices &&
					local_mesh.name == world_meshes[i].name && local_mesh.material.compound == world_meshes[i].material.compound,
				"transform: the local mesh should be the one of the object");
			const std::array<float, 16> m = scene.get_xray_transform(i);
			double                      largest_difference{ 0.0 };
			for (std::size_t j = 0; j + 2 < local_mesh.positions.size(); j += 3)
			{
				const double x = local_mesh.positions[j];
				const double y = local_mesh.positions[j + 1];
				const double z = local_mesh.positions[j + 2];
				largest_difference =
					std::max(largest_difference, std::abs(m[0] * x + m[4] * y + m[8] * z + m[12] - world_meshes[i].positions[j]));
				largest_difference =
					std::max(largest_difference, std::abs(m[1] * x + m[5] * y + m[9] * z + m[13] - world_meshes[i].positions[j + 1]));
				largest_difference =
					std::max(largest_difference, std::abs(m[2] * x + m[6] * y + m[10] * z + m[14] - world_meshes[i].positions[j + 2]));
			}
			check(
				largest_difference < 1e-3,
				"transform: the transform of " + scene.get_objects()[i].name + " should move its local mesh to its world mesh");
		}
		const std::array<float, 16> identity{ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
		check(scene.get_xray_transform(99) == identity, "transform: the transform of an object that does not exist should be the identity");

		// the bounds of a sphere: its own surface, and nothing else, also where the corners of its box are outside of it
		Scene        single;
		Scene_Object object = Scene::make_default_scene().get_objects()[0]; // the water sphere of radius 4 cm at (-9, 0, 0)
		object.position     = { 0.0f, 0.0f, 0.0f };
		single.add_object(object);
		check(single.find_object_around_point({ 3.9f, 0.0f, 0.0f }) != nullptr, "bounds: a point inside the radius should be found");
		check(single.find_object_around_point({ 4.2f, 0.0f, 0.0f }) == nullptr, "bounds: a point outside the radius should not be found");
		check(single.find_object_around_point({ 0.0f, 0.0f, -100.0f }) == nullptr, "bounds: a far point should not be found");
		check(
			single.find_object_around_point({ 3.0f, 3.0f, 3.0f }) == nullptr,
			"bounds: a point inside the box of a sphere and outside of the sphere should not be found");
		single.set_object_scale(0, { 2.0f, 1.0f, 1.0f });
		check(
			single.find_object_around_point({ 7.9f, 0.0f, 0.0f }) != nullptr,
			"bounds: the scale should enlarge the bounds along its axis");
		check(
			single.find_object_around_point({ 0.0f, 4.2f, 0.0f }) == nullptr,
			"bounds: the scale of an axis should not enlarge the bounds along the others");
		check(
			single.find_object_around_point({ 0.0f, 0.0f, 0.0f })->name == object.name,
			"bounds: the object found should be the one around the point");
	}

	// Checks the bounds of long, flat, and turned objects, which a sphere would fit badly
	void test_object_bounds()
	{
		// a body of 50 by 180 by 30 cm (width, height, and depth), made of a cube of 36 cm, standing at the origin
		Scene_Object body;
		body.name  = "Body";
		body.shape = Shape_Factory::make_cube(36.0f);
		body.scale = { 50.0f / 36.0f, 180.0f / 36.0f, 30.0f / 36.0f };
		Scene scene;
		scene.add_object(body);

		// the source 40 cm in front of its centre, and a detector 20 cm behind it: the sphere of the body has a radius of 95 cm, so both
		// would be refused with the sphere alone
		const std::array<float, 3> to_source{ 0.0f, 0.0f, -1.0f };
		check(!scene.find_object_around_point({ 0.0f, 0.0f, -40.0f }), "box: a source 40 cm in front of a body should be accepted");
		check(
			!scene.find_object_not_in_front({ 0.0f, 0.0f, 20.0f }, to_source, 0.0f),
			"box: a detector 20 cm behind the centre of a body should be accepted");
		check(scene.find_object_around_point({ 24.9f, 89.9f, -14.9f }) != nullptr, "box: a point just inside a corner should be found");
		check(!scene.find_object_around_point({ 25.1f, 0.0f, 0.0f }), "box: a point just outside of the side should not be found");
		check(!scene.find_object_around_point({ 0.0f, 90.1f, 0.0f }), "box: a point just above should not be found");
		check(
			scene.find_object_not_in_front({ 0.0f, 0.0f, 14.9f }, to_source, 0.0f) != nullptr,
			"box: a detector just inside the back should be refused");
		check(
			!scene.find_object_not_in_front({ 0.0f, 0.0f, 15.1f }, to_source, 0.0f),
			"box: a detector just behind the back should be accepted");

		// lying down (a quarter of a turn about x): the height is along z now
		scene.set_object_rotation(0, { 90.0f, 0.0f, 0.0f });
		check(scene.find_object_around_point({ 0.0f, 0.0f, -40.0f }) != nullptr, "box: the box should turn with the object");
		check(!scene.find_object_around_point({ 0.0f, 40.0f, 0.0f }), "box: a source 40 cm above a lying body should be accepted");

		// geometry away from its origin: the bounds are around the geometry, not around the position of the object
		Scene_Object far_from_origin;
		far_from_origin.shape = Shape_Factory::make_pyramid(); // from its apex at the origin to its base at z = 1
		Scene pyramid;
		pyramid.add_object(far_from_origin);
		const Object_Bounds& bounds = pyramid.get_objects()[0].bounds;
		check(
			bounds.centre == std::array<float, 3>{ 0.0f, 0.0f, 0.5f } && bounds.half_size == std::array<float, 3>{ 0.5f, 0.5f, 0.5f } &&
				is_near(bounds.radius, std::sqrt(0.75), 1e-6),
			"box: the bounds of the pyramid should be around its geometry");
		check(
			pyramid.find_object_around_point({ 0.0f, 0.0f, 0.9f }) != nullptr && !pyramid.find_object_around_point({ 0.0f, 0.0f, -0.1f }),
			"box: a point should be compared with the box where it is");
	}

	using Point = std::array<double, 3>;

	double dot(const Point& a, const Point& b)
	{
		return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
	}

	// Compares the check of the source with another method, on many turned boxes: the coordinates of the point along the axes of the box
	void test_points_in_boxes()
	{
		std::mt19937 generator{ 20261221 }; // its numbers are the same with every compiler, unlike the ones of the distributions
		const auto   pick = [&generator](double lower, double upper) {
			return lower + (upper - lower) * (generator() / 4294967295.0);
		};

		int inside{ 0 }, wrong_points{ 0 };
		for (int i = 0; i < 4000; ++i)
		{
			Scene_Object object;
			object.shape    = Shape_Factory::make_cube(2.0f); // half sizes of 1, times the scale
			object.position = { static_cast<float>(pick(-4, 4)), static_cast<float>(pick(-4, 4)), static_cast<float>(pick(-4, 4)) };
			object.rotation = { static_cast<float>(pick(-180, 180)),
								static_cast<float>(pick(-90, 90)),
								static_cast<float>(pick(-180, 180)) };
			object.scale    = { static_cast<float>(pick(0.1, 5)), static_cast<float>(pick(0.1, 5)), static_cast<float>(pick(0.1, 5)) };
			Scene scene;
			scene.add_object(object);

			// the axes of the box from the transform of the X-ray library, which the test of the transforms checks
			const std::array<float, 16> m = scene.get_xray_transform(0);
			std::array<Point, 3>        axes;
			for (std::size_t axis = 0; axis < 3; ++axis)
				for (std::size_t k = 0; k < 3; ++k) axes[axis][k] = m[axis * 4 + k] / object.scale[axis];
			const Point centre{ object.position[0], object.position[1], object.position[2] };
			const Point half_size{ object.scale[0], object.scale[1], object.scale[2] };

			// a point near the box: inside if each of its coordinates along the axes is within the half size (a point almost on a side is
			// left out). A point inside the box is inside the sphere too, because the corners of a cube are on it
			const Point offset{ pick(-4, 4), pick(-4, 4), pick(-4, 4) };
			double      margin{ 100.0 }; // how far inside the point is, from the closest side; negative outside
			for (std::size_t axis = 0; axis < 3; ++axis) margin = std::min(margin, half_size[axis] - std::abs(dot(offset, axes[axis])));
			const bool is_point_found = scene.find_object_around_point(
											{ static_cast<float>(centre[0] + offset[0]),
											  static_cast<float>(centre[1] + offset[1]),
											  static_cast<float>(centre[2] + offset[2]) }) != nullptr;
			if (margin > 0.001)
				++inside;
			if (std::abs(margin) > 0.001 && is_point_found != (margin > 0.0))
				++wrong_points;
		}
		check(inside > 200 && inside < 3000, "points: there should be many cases of each kind, not " + std::to_string(inside) + " inside");
		check(wrong_points == 0, "points: " + std::to_string(wrong_points) + " of 4000 differ from their place in the box");
	}

	// Checks which objects are wholly in front of the source along the beam, and in front of the detector
	void test_objects_in_front()
	{
		using Vector = std::array<float, 3>;

		// the default scene from its source, from the other side of it, and from the middle of it
		const Scene default_scene = Scene::make_default_scene();
		check(
			!default_scene.find_object_not_in_front({ 0.0f, 0.0f, -100.0f }, { 0.0f, 0.0f, 1.0f }),
			"front: the objects of the default scene should be in front of its source");
		check(
			default_scene.find_object_not_in_front({ 0.0f, 0.0f, -100.0f }, { 0.0f, 0.0f, -1.0f }) != nullptr,
			"front: objects wholly behind the source should be found");
		check(
			default_scene.find_object_not_in_front({ 0.0f, 12.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }) != nullptr,
			"front: objects partly behind the source should be found");

		// only the object that is behind is found: a source between the bone cylinder and the iron sphere, looking along +x and along -x
		const Scene_Object* behind = default_scene.find_object_not_in_front({ 8.0f, 20.0f, 0.0f }, { -1.0f, 0.0f, 0.0f });
		check(behind && behind->name == "Iron Sphere", "front: the iron sphere should be the only object behind the source");

		// a body of 50 by 180 by 30 cm, standing, and a source 40 cm in front of its centre: with the beam raised by 15 degrees, the feet
		// are 0.85 cm in front of the source along the beam, and with 17 degrees, 2.4 cm behind it
		Scene_Object body;
		body.shape = Shape_Factory::make_cube(36.0f);
		body.scale = { 50.0f / 36.0f, 180.0f / 36.0f, 30.0f / 36.0f };
		Scene scene;
		scene.add_object(body);
		const auto raise = [](double degrees) {
			const double radians = degrees * std::numbers::pi / 180.0;
			return Vector{ 0.0f, static_cast<float>(std::sin(radians)), static_cast<float>(std::cos(radians)) };
		};
		check(!scene.find_object_not_in_front({ 0.0f, 0.0f, -40.0f }, raise(15.0)), "front: the body should be accepted at 15 degrees");
		check(
			scene.find_object_not_in_front({ 0.0f, 0.0f, -40.0f }, raise(17.0)) != nullptr,
			"front: the feet of the body should be found at 17 degrees");

		// a sphere of radius 4 cm: the shortest distance, and a direction towards a corner of its box, where only the sphere is close
		// enough to its surface (the box starts 6.9 cm before the centre)
		Scene_Object ball;
		ball.shape = Shape_Factory::make_sphere(4.0f);
		Scene single;
		single.add_object(ball);
		check(
			!single.find_object_not_in_front({ 0.0f, 0.0f, -4.0f - 1.5f * Scene::MIN_DISTANCE_IN_FRONT }, { 0.0f, 0.0f, 1.0f }),
			"front: a sphere farther than the shortest distance should be accepted");
		check(
			single.find_object_not_in_front({ 0.0f, 0.0f, -4.0f - 0.5f * Scene::MIN_DISTANCE_IN_FRONT }, { 0.0f, 0.0f, 1.0f }) != nullptr,
			"front: a sphere closer than the shortest distance should be found");
		const float diagonal = 1.0f / std::sqrt(3.0f);
		check(
			!single.find_object_not_in_front({ -5.0f * diagonal, -5.0f * diagonal, -5.0f * diagonal }, { diagonal, diagonal, diagonal }),
			"front: a sphere should start at its surface, not at the corner of its box");

		// the detector, with the opposite direction: an object can lie on it, but not reach behind it, wherever it is beside the axis
		const Vector to_source{ 0.0f, 0.0f, -1.0f };
		check(
			!single.find_object_not_in_front({ 0.0f, 0.0f, 4.0f }, to_source, 0.0f),
			"front: a sphere should be accepted on the detector");
		check(
			single.find_object_not_in_front({ 0.0f, 0.0f, 3.99f }, to_source, 0.0f) != nullptr &&
				single.find_object_not_in_front({ 100.0f, 0.0f, 3.99f }, to_source, 0.0f) != nullptr,
			"front: a sphere that reaches behind the plane of the detector should be found");
		check(
			single.find_object_not_in_front({ 0.0f, 0.0f, -50.0f }, to_source, 0.0f) != nullptr,
			"front: a sphere wholly behind the detector should be found");

		// a shape away from its origin: the pyramid goes from its apex at the origin to its base at z = 1
		Scene_Object far_from_origin;
		far_from_origin.shape = Shape_Factory::make_pyramid();
		Scene pyramid;
		pyramid.add_object(far_from_origin);
		check(
			!pyramid.find_object_not_in_front({ 0.0f, 0.0f, -0.2f }, { 0.0f, 0.0f, 1.0f }) &&
				pyramid.find_object_not_in_front({ 0.0f, 0.0f, 0.8f }, { 0.0f, 0.0f, -1.0f }) != nullptr,
			"front: an object should be looked for where its geometry is, not at its origin");

		// many turned boxes, cylinders, spheres, and pyramids (away from their origin), compared with their vertices in the X-ray scene: an
		// object with a vertex that is not in front is always found, and a box is found only then (its vertices are the corners of its
		// bounds)
		std::mt19937 generator{ 20261222 };
		const auto   pick = [&generator](double lower, double upper) {
			return static_cast<float>(lower + (upper - lower) * (generator() / 4294967295.0));
		};
		const std::array<Shape_Data, 4> shapes{ Shape_Factory::make_cube(2.0f),
												Shape_Factory::make_cylinder(1.0f, 3.0f),
												Shape_Factory::make_sphere(1.0f),
												Shape_Factory::make_pyramid() };
		int                             in_front{ 0 }, not_in_front{ 0 }, missed{ 0 }, wrong_boxes{ 0 };
		for (int i = 0; i < 4000; ++i)
		{
			Scene_Object object;
			object.shape    = shapes[static_cast<std::size_t>(i) % shapes.size()];
			object.position = { pick(-6, 6), pick(-6, 6), pick(-6, 6) };
			object.rotation = { pick(-180, 180), pick(-90, 90), pick(-180, 180) };
			object.scale    = { pick(0.1, 3), pick(0.1, 3), pick(0.1, 3) };
			Scene turned;
			turned.add_object(object);

			const double yaw = pick(-3.1, 3.1), pitch = pick(-1.5, 1.5);
			const Vector source{ pick(-3, 3), pick(-3, 3), pick(-3, 3) };
			const Vector direction{ static_cast<float>(std::sin(yaw) * std::cos(pitch)),
									static_cast<float>(std::sin(pitch)),
									static_cast<float>(std::cos(yaw) * std::cos(pitch)) };

			double                   start{ 1000.0 }; // the vertex that is the closest to the source along the beam, in centimetres
			const std::vector<float> positions = turned.make_xray_meshes()[0].positions;
			for (std::size_t j = 0; j + 2 < positions.size(); j += 3)
			{
				double along{ 0.0 };
				for (std::size_t k = 0; k < 3; ++k)
					along += (static_cast<double>(positions[j + k]) / Scene::MILLIMETRES_PER_UNIT - source[k]) * direction[k];
				start = std::min(start, along);
			}
			// half of the cases with the distance of the source, and the other half with the one of the detector
			const float  min_distance = i / 4 % 2 == 0 ? Scene::MIN_DISTANCE_IN_FRONT : 0.0f;
			const double margin       = start - min_distance;
			if (std::abs(margin) < 0.001) // almost at the limit
				continue;
			const bool is_found = turned.find_object_not_in_front(source, direction, min_distance) != nullptr;
			++(margin > 0.0 ? in_front : not_in_front);
			if (margin < 0.0 && !is_found)
				++missed;
			if (margin > 0.0 && is_found && i % 4 == 0)
				++wrong_boxes;
		}
		check(
			in_front > 300 && not_in_front > 300 && in_front + not_in_front > 3900,
			"front: there should be many cases of each kind, not " + std::to_string(in_front) + " and " + std::to_string(not_in_front));
		check(missed == 0, "front: " + std::to_string(missed) + " objects with a vertex that is not in front were not found");
		check(wrong_boxes == 0, "front: " + std::to_string(wrong_boxes) + " boxes that are in front were found");
	}

	// Checks the bounds of a geometry with several parts, against the ones of the same vertices in one part, and the positions that a file
	// should not have
	void test_bounds_of_parts()
	{
		// two boxes away from the origin, with five floats for each vertex, of which the last two do not count
		std::vector<float> first, second, both;
		for (int i = 0; i < 8; ++i)
		{
			const float x = (i & 1) != 0 ? 1.0f : 0.0f, y = (i & 2) != 0 ? 1.0f : 0.0f, z = (i & 4) != 0 ? 1.0f : 0.0f;
			first.insert(first.end(), { 10.0f + x, 20.0f + y, 30.0f + z, 999.0f, -999.0f });
			second.insert(second.end(), { 14.0f + 2.0f * x, 20.0f - y, 31.0f + 3.0f * z, 999.0f, -999.0f });
		}
		both = first;
		both.insert(both.end(), second.begin(), second.end());

		const std::vector<std::span<const float>> two_parts{ first, second };
		const std::vector<std::span<const float>> one_part{ both };
		const Object_Bounds                       bounds = Scene::compute_bounds(two_parts, 5);
		check(
			bounds.centre == std::array<float, 3>{ 13.0f, 20.0f, 32.0f } && bounds.half_size == std::array<float, 3>{ 3.0f, 1.0f, 2.0f },
			"bounds of parts: the box should hold both parts");
		check(
			std::abs(bounds.radius - std::sqrt(14.0f)) < 1.0e-5f,
			"bounds of parts: the sphere should reach the farthest vertex, not " + std::to_string(bounds.radius));
		const Object_Bounds same = Scene::compute_bounds(one_part, 5);
		check(
			same.centre == bounds.centre && same.half_size == bounds.half_size && same.radius == bounds.radius,
			"bounds of parts: they should not depend on how the vertices are divided");

		// without vertices, or with a position that is not a finite number, wherever it is, the bounds are not valid for a model
		const auto is_refused = [](const std::vector<std::span<const float>>& parts, std::size_t floats_per_vertex) {
			Scene_Object model;
			model.type   = Shape_Type::MODEL;
			model.bounds = Scene::compute_bounds(parts, floats_per_vertex);
			return Scene{}.add_object(model) == 0;
		};
		check(!is_refused(two_parts, 5), "bounds of parts: valid ones should be accepted");
		check(is_refused({}, 5) && is_refused({ std::span<const float>{} }, 5), "bounds of parts: no vertices should be refused");
		check(
			is_refused(two_parts, 2) && is_refused(two_parts, 0),
			"bounds of parts: vertices of less than three floats should be refused");
		for (const float value : { std::nanf(""), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity() })
			for (const std::size_t place : { std::size_t{ 0 }, std::size_t{ 6 }, second.size() - 3 })
			{
				std::vector<float> wrong = second;
				wrong[place]             = value;
				check(
					is_refused({ first, wrong }, 5) && is_refused({ wrong, first }, 5),
					"bounds of parts: a position with " + std::to_string(value) + " should be refused");
			}
		second[3] = std::nanf("");
		check(!is_refused({ first, second }, 5), "bounds of parts: a value that is not of a position should not count");
	}

	// A cube of 6 cm, as a model file gives it: in a unit of the given length, and with its centre away from the origin of the file
	struct Model_Cube
	{
		std::vector<float>         positions;
		std::vector<std::uint32_t> indices;
		Scene_Object               object; // its description, with the bounds of the positions and two parts
	};

	Model_Cube make_model_cube(float millimetres_per_unit, const std::array<float, 3>& centre)
	{
		const float      half_side = 30.0f / millimetres_per_unit;
		const Shape_Data shape     = Shape_Factory::make_cube(2.0f); // the coordinates are 1 and -1
		Model_Cube       cube;
		for (std::size_t i = 0; i < shape.get_vertex_count(); ++i)
			for (std::size_t k = 0; k < 3; ++k)
				cube.positions.push_back(centre[k] + half_side * shape.vertices[i * Shape_Data::FLOATS_PER_VERTEX + k]);
		cube.indices = shape.indices;

		cube.object.name                 = "Model Cube";
		cube.object.type                 = Shape_Type::MODEL;
		cube.object.file_path            = "cube.obj";
		cube.object.millimetres_per_unit = millimetres_per_unit;
		cube.object.bounds               = { centre, { half_side, half_side, half_side }, half_side * std::sqrt(3.0f) };
		cube.object.parts                = { { "Skin", 0 }, { "Bone", 0 } };
		return cube;
	}

	// Checks an object that comes from a model file: at the same place as the shape of the same size, whatever the unit and the origin of
	// its file, for the X-ray library, for the Engine, and for the checks of the source and of the detector
	void test_loaded_objects()
	{
		// a file in metres, in centimetres, and in millimetres, each with the cube at (3, -2, 1) m from its origin
		for (const float unit : { 1000.0f, 10.0f, 1.0f })
		{
			const std::string          name = "model in a unit of " + std::to_string(unit) + " mm: ";
			const std::array<float, 3> origin_to_centre{ 3000.0f / unit, -2000.0f / unit, 1000.0f / unit };
			const Model_Cube           cube = make_model_cube(unit, origin_to_centre);
			Scene_Object               shape;
			shape.shape = Shape_Factory::make_cube(6.0f);

			Scene scene; // the object 0 is the shape, and the object 1 is the model, with the same transform
			scene.add_object(shape);
			check(scene.add_object(cube.object) != 0, name + "it should be added");
			for (std::size_t i = 0; i < 2; ++i)
			{
				scene.set_object_position(i, { 5.0f, -4.0f, 7.0f });
				scene.set_object_rotation(i, { 20.0f, 30.0f, 40.0f });
				scene.set_object_scale(i, { 1.5f, 0.5f, 2.0f });
			}
			const std::vector<float> expected = scene.make_xray_meshes()[0].positions; // in millimetres

			// the X-ray library: the mesh of the file, converted, with the transform of the object. The converter joins the vertices, so
			// each vertex of the shape is looked for among them
			const Mesh_Conversion conversion = Mesh_Converter::convert(cube.positions, 3, cube.indices, unit);
			check(conversion.error.empty() && conversion.mesh.positions.size() == 24, name + "the converter should give eight vertices");
			const std::array<float, 16> m = scene.get_xray_transform(1);
			std::vector<Point>          moved;
			for (std::size_t j = 0; j + 2 < conversion.mesh.positions.size(); j += 3)
			{
				Point point{ m[12], m[13], m[14] };
				for (std::size_t axis = 0; axis < 3; ++axis)
					for (std::size_t k = 0; k < 3; ++k)
						point[k] += static_cast<double>(m[axis * 4 + k]) * conversion.mesh.positions[j + axis];
				moved.push_back(point);
			}
			double farthest{ 0.0 };
			for (std::size_t j = 0; j + 2 < expected.size(); j += 3)
			{
				double closest{ 1.0e9 };
				for (const Point& point : moved)
				{
					const Point offset{ point[0] - expected[j], point[1] - expected[j + 1], point[2] - expected[j + 2] };
					closest = std::min(closest, std::sqrt(dot(offset, offset)));
				}
				farthest = std::max(farthest, closest);
			}
			check(farthest < 0.005, name + "the X-ray mesh is " + std::to_string(farthest) + " mm away from the one of the shape");

			// the Engine: the vertices of the file as they are, with the scale, the rotation, and the translation of a node, in this order
			const Geometry_Transform node = Scene::make_geometry_transform(scene.get_objects()[1]);
			const glm::quat          rotation{ glm::radians(glm::vec3{ node.rotation[0], node.rotation[1], node.rotation[2] }) };
			double                   largest_difference{ 0.0 };
			for (std::size_t j = 0; j + 2 < expected.size() && expected.size() == cube.positions.size(); j += 3)
			{
				const glm::vec3 vertex{ cube.positions[j], cube.positions[j + 1], cube.positions[j + 2] };
				const glm::vec3 world = glm::vec3{ node.position[0], node.position[1], node.position[2] } +
					rotation * (glm::vec3{ node.scale[0], node.scale[1], node.scale[2] } * vertex);
				const glm::vec3 wanted = glm::vec3{ expected[j], expected[j + 1], expected[j + 2] } / Scene::MILLIMETRES_PER_UNIT;
				largest_difference     = std::max(largest_difference, static_cast<double>(glm::length(world - wanted)));
			}
			check(expected.size() == cube.positions.size(), name + "the shape and the file should have the same vertices");
			check(largest_difference < 0.0005, name + "the node is " + std::to_string(largest_difference) + " cm away from the shape");

			// the checks of the source and of the detector: the same answers as for the shape
			Scene shape_only = scene, model_only = scene;
			shape_only.remove_object(1);
			model_only.remove_object(0);
			std::mt19937 generator{ 20261223 };
			const auto   pick = [&generator](double lower, double upper) {
				return static_cast<float>(lower + (upper - lower) * (generator() / 4294967295.0));
			};
			int points_inside{ 0 }, planes_in_front{ 0 }, different{ 0 };
			for (int i = 0; i < 2000; ++i)
			{
				const std::array<float, 3> point{ 5.0f + pick(-7, 7), -4.0f + pick(-7, 7), 7.0f + pick(-7, 7) };
				const double               yaw = pick(-3.1, 3.1), pitch = pick(-1.5, 1.5);
				const std::array<float, 3> direction{ static_cast<float>(std::sin(yaw) * std::cos(pitch)),
													  static_cast<float>(std::sin(pitch)),
													  static_cast<float>(std::cos(yaw) * std::cos(pitch)) };

				const bool is_inside   = shape_only.find_object_around_point(point) != nullptr;
				const bool is_in_front = shape_only.find_object_not_in_front(point, direction) == nullptr;
				points_inside += is_inside;
				planes_in_front += is_in_front;
				different += is_inside != (model_only.find_object_around_point(point) != nullptr);
				different += is_in_front != (model_only.find_object_not_in_front(point, direction) == nullptr);
			}
			check(
				points_inside > 50 && planes_in_front > 50 && different == 0,
				name + std::to_string(different) + " checks differ from the ones of the shape (" + std::to_string(points_inside) +
					" points inside, " + std::to_string(planes_in_front) + " planes behind it)");

			// the scene has no geometry of the model, and its position is the one of its centre
			check(scene.make_xray_local_mesh(1).positions.empty(), name + "the scene should have no copy of the geometry");
			scene.set_object_position(1, { 100.0f, 0.0f, 0.0f });
			check(
				scene.get_objects()[1].position[0] == Scene::MAX_POSITION &&
					scene.find_object_around_point({ Scene::MAX_POSITION, 0.0f, 0.0f }) == &scene.get_objects()[1],
				name + "its centre should be at its position, within the limits");
		}

		// a shape keeps its own transform, exactly
		const Scene default_scene = Scene::make_default_scene();
		for (const Scene_Object& object : default_scene.get_objects())
		{
			const Geometry_Transform transform = Scene::make_geometry_transform(object);
			check(
				transform.position == object.position && transform.rotation == object.rotation && transform.scale == object.scale,
				"model: the transform of the geometry of " + object.name + " should be the one of the object");
		}

		// the parts of a file: a name that is exactly the one of a material gives it, and any other gives water, as an assumption
		for (std::size_t i = 0; i < Scene_Material_Table::get_materials().size(); ++i)
		{
			const Object_Part part = Scene::make_file_part(Scene_Material_Table::get_materials()[i].name);
			check(
				part.name == Scene_Material_Table::get_materials()[i].name && part.material_index == i && !part.is_material_assumed,
				"model: a part of a file with the name " + part.name + " should have that material");
		}
		for (const std::string name : { "Bone", "bone (calcium)", "Bone (calcium) ", "Iron (2)", "Ca", "" })
		{
			const Object_Part part = Scene::make_file_part(name);
			check(
				part.name == name && part.material_index == Scene_Material_Table::find("Water") && part.is_material_assumed,
				"model: a part of a file with the name '" + name + "' should have water, as an assumption");
		}

		// the material of a part changes that part only
		const Scene_Object model = make_model_cube(1000.0f, { 3.0f, -2.0f, 1.0f }).object;
		Scene              scene;
		scene.add_object(model);
		const std::size_t iron     = Scene_Material_Table::find("Iron");
		std::uint64_t     revision = scene.get_revision();
		check(scene.set_part_material(0, 1, iron), "model: a new material of its second part should be accepted");
		{ // a material that was assumed stops being so when somebody chooses it, also if it is the same one
			Scene        assumed_scene;
			Scene_Object assumed = scene.get_objects()[0];
			for (Object_Part& part : assumed.parts) part.is_material_assumed = true;
			assumed_scene.add_object(assumed);
			const auto is_assumed = [&assumed_scene](std::size_t part) {
				return assumed_scene.get_objects()[0].parts[part].is_material_assumed;
			};
			const auto count_assumed = [&assumed_scene]() {
				return Scene::count_assumed_materials(assumed_scene.get_objects()[0]);
			};
			check(is_assumed(0) && is_assumed(1) && count_assumed() == 2, "model: the scene should keep that a material was assumed");
			assumed_scene.set_part_material(0, 0, assumed.parts[0].material_index);
			check(
				!is_assumed(0) && is_assumed(1) && count_assumed() == 1,
				"model: a material chosen for a part should not be an assumed one");
			assumed_scene.set_object_material(0, iron);
			check(
				!is_assumed(0) && !is_assumed(1) && count_assumed() == 0,
				"model: a material chosen for every part should not be an assumed one");
		}
		check(
			scene.get_objects()[0].parts[0].material_index == 0 && scene.get_objects()[0].parts[1].material_index == iron &&
				scene.get_objects()[0].parts[1].name == "Bone",
			"model: only the material of the second part should change");
		check(scene.get_revision() > revision, "model: a new material of a part should raise the revision");
		revision = scene.get_revision();
		check(!scene.set_part_material(0, 2, iron), "model: the material of a part that does not exist should be refused");
		check(!Scene::get_common_material(scene.get_objects()[0]), "model: two parts of different materials should have none in common");

		// the size: the one of the box of the geometry, with the unit and the scale, whatever the rotation is
		Scene_Object sized                        = model;
		sized.bounds.half_size                    = { 1.0f, 2.0f, 3.0f };
		sized.millimetres_per_unit                = 1.0f;
		sized.rotation                            = { 90.0f, 0.0f, 45.0f };
		sized.scale                               = { 1.0f, 2.0f, 0.5f };
		const std::array<float, 3> size           = Scene::get_size(sized);
		sized.millimetres_per_unit                = 1000.0f;
		const std::array<float, 3> size_in_metres = Scene::get_size(sized);
		const std::array<float, 3> expected_size{ 0.2f, 0.8f, 0.3f };
		for (std::size_t axis = 0; axis < 3; ++axis)
			check(
				std::abs(size[axis] - expected_size[axis]) < 1.0e-5f &&
					std::abs(size_in_metres[axis] - 1000.0f * expected_size[axis]) < 1.0e-2f,
				"model: the size should follow the unit and the scale");

		// one material for all the parts
		revision = scene.get_revision();
		check(
			!scene.set_object_material(1, iron) && !scene.set_object_material(0, Scene_Material_Table::get_materials().size()) &&
				scene.get_revision() == revision,
			"model: a material for an object or of a table row that does not exist should be refused");
		const std::size_t aluminium = Scene_Material_Table::find("Aluminium");
		check(
			scene.set_object_material(0, aluminium) && scene.get_objects()[0].parts[0].material_index == aluminium &&
				Scene::get_common_material(scene.get_objects()[0]) == aluminium && scene.get_revision() > revision,
			"model: every part should take the material of the object");
		scene.set_part_material(0, 0, 0);
		scene.set_part_material(0, 1, iron);
		revision = scene.get_revision();

		// what cannot be shown right is refused, and changes nothing
		const auto is_refused = [&scene, &model](const auto& change) {
			Scene_Object wrong = model;
			change(wrong);
			return scene.add_object(wrong) == 0;
		};
		const float infinity = std::numeric_limits<float>::infinity();
		check(is_refused([](Scene_Object& wrong) { wrong.parts.clear(); }), "model: an object without parts should be refused");
		check(
			is_refused([](Scene_Object& wrong) { wrong.parts[1].material_index = Scene_Material_Table::get_materials().size(); }),
			"model: a part with a material that does not exist should be refused");
		for (const float unit : { 0.0f, -1.0f, infinity, std::nanf("") })
			check(
				is_refused([unit](Scene_Object& wrong) { wrong.millimetres_per_unit = unit; }),
				"model: a unit of " + std::to_string(unit) + " should be refused");
		check(is_refused([](Scene_Object& wrong) { wrong.bounds = {}; }), "model: empty bounds should be refused");
		check(
			is_refused([](Scene_Object& wrong) { wrong.bounds.centre[1] = std::nanf(""); }) &&
				is_refused([](Scene_Object& wrong) { wrong.bounds.half_size[2] = std::nanf(""); }) &&
				is_refused([infinity](Scene_Object& wrong) { wrong.bounds.half_size[0] = infinity; }) &&
				is_refused([infinity](Scene_Object& wrong) { wrong.bounds.radius = infinity; }),
			"model: bounds that are not finite should be refused");
		check(
			scene.get_objects().size() == 1 && scene.get_revision() == revision,
			"model: an object that is refused should not change the scene");

		// removed and added again: it keeps what its file gave
		const Scene_Object copy = scene.get_objects()[0];
		scene.remove_object(0);
		check(scene.add_object(copy) > copy.id, "model: it should be added again, with a new identifier");
		const Scene_Object& again = scene.get_objects()[0];
		check(
			again.file_path == copy.file_path && again.bounds.centre == copy.bounds.centre && again.bounds.radius == copy.bounds.radius &&
				again.parts.size() == 2 && again.parts[1].material_index == iron,
			"model: an object that is added again should keep its file, its bounds, and its parts");
	}
} // namespace

int main()
{
	test_shapes();
	test_materials();
	test_default_scene();
	test_scene_changes();
	test_object_identifiers();
	test_scene_transforms();
	test_object_bounds();
	test_points_in_boxes();
	test_objects_in_front();
	test_bounds_of_parts();
	test_loaded_objects();

	if (failures != 0)
	{
		std::cerr << "[ERROR::SCENE_TEST::main] " << failures << " checks failed" << std::endl;
		return 1;
	}

	std::cout << "[SUCCESS::SCENE_TEST::main] The shapes, the materials, the default scene, and the changes of the scene are valid"
			  << std::endl;
	return 0;
}
