/*
 * Scene_Test.cpp
 * This file is the test of the scene library: the shapes (closed surfaces with outward triangles and the volume they
 * should have), the table of materials, the default scene with its conversion to X-ray meshes (the units and the
 * transforms), the identifiers of the objects, the changes that the panel makes (a material, a transform, and a removal), and the
 * bounds, with the objects that are not in front of the source. It needs no OpenGL context. It returns an error code if a check
 * fails, and prints each failure with the format of the Engine's messages.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <numbers>
#include <random>
#include <set>
#include <string>
#include <tuple>
#include <vector>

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
				object.material_index < Scene_Material_Table::get_materials().size(),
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
				mesh.material.compound == Scene_Material_Table::get_materials()[object.material_index].xray.compound,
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
		check(scene.set_object_material(0, aluminium), "changes: a valid change of material should succeed");
		check(scene.get_objects()[0].material_index == aluminium, "changes: the object should have the new material");
		check(scene.get_revision() > revision, "changes: a change of material should raise the revision");
		check(
			scene.make_xray_meshes()[0].material.compound == Scene_Material_Table::get_materials()[aluminium].xray.compound,
			"changes: the X-ray mesh should take the new material");

		// an object or a material that does not exist changes nothing
		revision                        = scene.get_revision();
		const std::size_t material_here = scene.get_objects()[1].material_index;
		check(!scene.set_object_material(99, aluminium), "changes: a material of an object that does not exist should be refused");
		check(
			!scene.set_object_material(1, Scene_Material_Table::get_materials().size()),
			"changes: a material that does not exist should be refused");
		check(scene.get_objects()[1].material_index == material_here, "changes: a refused change should change nothing");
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
		scene.set_object_material(1, 0);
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

		// a rectangle (the detector plate) touches the sphere through its inside, its edge, or its corner, not only through its centre
		single.set_object_scale(0, { 1.0f, 1.0f, 1.0f }); // radius 4 cm at the origin
		const std::array<float, 3> right{ 1.0f, 0.0f, 0.0f };
		const std::array<float, 3> up{ 0.0f, 1.0f, 0.0f };
		check(
			single.find_object_touching_rectangle({ 0.0f, 0.0f, 3.0f }, right, up, 1.0f, 1.0f) != nullptr,
			"bounds: a plate through the sphere touches it");
		check(
			single.find_object_touching_rectangle({ 0.0f, 0.0f, 4.5f }, right, up, 20.0f, 10.0f) == nullptr,
			"bounds: a plate in front of the sphere does not touch it");
		check(
			single.find_object_touching_rectangle({ 20.0f, 0.0f, 0.0f }, right, up, 17.0f, 5.0f) != nullptr,
			"bounds: a plate whose centre is outside of the sphere touches it with its side");
		check(
			single.find_object_touching_rectangle({ 20.0f, 0.0f, 0.0f }, right, up, 15.0f, 5.0f) == nullptr,
			"bounds: a plate that stops short of the sphere does not touch it");
		check(
			single.find_object_touching_rectangle({ 6.0f, 6.0f, 0.0f }, right, up, 3.5f, 3.5f) != nullptr,
			"bounds: a plate touches the sphere with its corner");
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

		// the source 40 cm in front of its centre, and a detector of 43 by 43 cm, 20 cm behind it: the sphere of the body has a radius of
		// 95 cm, so both would be refused with the sphere alone
		const std::array<float, 3> right{ 1.0f, 0.0f, 0.0f }, up{ 0.0f, 1.0f, 0.0f };
		check(!scene.find_object_around_point({ 0.0f, 0.0f, -40.0f }), "box: a source 40 cm in front of a body should be accepted");
		check(
			!scene.find_object_touching_rectangle({ 0.0f, 0.0f, 20.0f }, right, up, 21.5f, 21.5f),
			"box: a detector 20 cm behind the centre of a body should be accepted");
		check(scene.find_object_around_point({ 24.9f, 89.9f, -14.9f }) != nullptr, "box: a point just inside a corner should be found");
		check(!scene.find_object_around_point({ 25.1f, 0.0f, 0.0f }), "box: a point just outside of the side should not be found");
		check(!scene.find_object_around_point({ 0.0f, 90.1f, 0.0f }), "box: a point just above should not be found");
		check(
			scene.find_object_touching_rectangle({ 0.0f, 0.0f, 14.9f }, right, up, 21.5f, 21.5f) != nullptr,
			"box: a detector just inside the back should touch it");
		check(
			!scene.find_object_touching_rectangle({ 0.0f, 0.0f, 15.1f }, right, up, 21.5f, 21.5f),
			"box: a detector just behind the back should not touch it");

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

	// Returns the point of a box (its centre, its axes, and its half sizes) that is the closest to a point
	Point closest_point_of_box(const Point& point, const Point& centre, const std::array<Point, 3>& axes, const Point& half_size)
	{
		const Point offset{ point[0] - centre[0], point[1] - centre[1], point[2] - centre[2] };
		Point       closest = centre;
		for (std::size_t i = 0; i < 3; ++i)
		{
			const double along = std::clamp(dot(offset, axes[i]), -half_size[i], half_size[i]);
			for (std::size_t k = 0; k < 3; ++k) closest[k] += along * axes[i][k];
		}
		return closest;
	}

	// Returns how far the points of a box reach from its centre along a direction (a unit vector)
	double reach_of_box(const Point& direction, const std::array<Point, 3>& axes, const Point& half_size)
	{
		return half_size[0] * std::abs(dot(axes[0], direction)) + half_size[1] * std::abs(dot(axes[1], direction)) +
			half_size[2] * std::abs(dot(axes[2], direction));
	}

	// Compares the two checks with another method, on many turned boxes. The one of the source: the coordinates of the point along the axes
	// of the box. The one of the detector plate: going back and forth between the closest points of the plate and of the box comes nearer
	// and nearer to the two points that are the closest to each other. They touch if the distance falls to zero, and they are apart if a
	// plane across the line between the two points has the plate on one side and the box on the other, 0.01 mm away or more. A case in
	// which neither is reached (the two almost touch) is left out
	void test_checks_against_distances()
	{
		std::mt19937 generator{ 20261221 }; // its numbers are the same with every compiler, unlike the ones of the distributions
		const auto   pick = [&generator](double lower, double upper) {
			return lower + (upper - lower) * (generator() / 4294967295.0);
		};

		int touching{ 0 }, apart{ 0 }, wrong{ 0 }, inside{ 0 }, wrong_points{ 0 };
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

			// a plate at the origin, turned about y and then rolled
			const double yaw = pick(-3.1, 3.1), roll = pick(-3.1, 3.1);
			const Point  side{ std::cos(yaw), 0.0, -std::sin(yaw) }, y_axis{ 0.0, 1.0, 0.0 };
			Point        right, up;
			for (std::size_t k = 0; k < 3; ++k)
			{
				right[k] = std::cos(roll) * side[k] + std::sin(roll) * y_axis[k];
				up[k]    = -std::sin(roll) * side[k] + std::cos(roll) * y_axis[k];
			}
			const std::array<Point, 3> plate_axes{ right, up, Point{ 0.0, 0.0, 0.0 } };
			const Point                plate_half_size{ pick(0.2, 4), pick(0.2, 4), 0.0 };

			Point on_plate{ 0.0, 0.0, 0.0 };
			bool  is_touching{ false }, is_apart{ false };
			for (int step = 0; step < 20000 && !is_touching && !is_apart; ++step)
			{
				const Point on_box = closest_point_of_box(on_plate, centre, axes, half_size);
				on_plate           = closest_point_of_box(on_box, { 0.0, 0.0, 0.0 }, plate_axes, plate_half_size);
				const Point  gap{ on_box[0] - on_plate[0], on_box[1] - on_plate[1], on_box[2] - on_plate[2] };
				const double distance = std::sqrt(dot(gap, gap));
				is_touching           = distance < 1e-6;
				if (!is_touching)
				{ // the plate is at the origin, so its side of the plane is its reach
					const Point direction{ gap[0] / distance, gap[1] / distance, gap[2] / distance };
					is_apart = dot(centre, direction) - reach_of_box(direction, axes, half_size) -
							reach_of_box(direction, plate_axes, plate_half_size) >
						0.001;
				}
			}
			if (!is_touching && !is_apart)
				continue;

			const auto to_floats = [](const Point& point) {
				return std::array<float, 3>{ static_cast<float>(point[0]), static_cast<float>(point[1]), static_cast<float>(point[2]) };
			};
			const bool is_found = scene.find_object_touching_rectangle(
									  { 0.0f, 0.0f, 0.0f },
									  to_floats(right),
									  to_floats(up),
									  static_cast<float>(plate_half_size[0]),
									  static_cast<float>(plate_half_size[1])) != nullptr;
			++(is_touching ? touching : apart);
			if (is_found != is_touching)
				++wrong;
		}
		check(inside > 200 && inside < 3000, "points: there should be many cases of each kind, not " + std::to_string(inside) + " inside");
		check(wrong_points == 0, "points: " + std::to_string(wrong_points) + " of 4000 differ from their place in the box");
		check(
			touching > 500 && apart > 500 && touching + apart > 3800,
			"plates: there should be many cases of each kind, and few left out: " + std::to_string(touching) + " touch, " +
				std::to_string(apart) + " are apart");
		check(
			wrong == 0,
			"plates: " + std::to_string(wrong) + " of " + std::to_string(touching + apart) + " cases differ from the other method");
	}

	// Checks which objects are wholly in front of the source along the beam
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
			const double margin = start - Scene::MIN_DISTANCE_IN_FRONT;
			if (std::abs(margin) < 0.001) // almost at the limit
				continue;
			const bool is_found = turned.find_object_not_in_front(source, direction) != nullptr;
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
	test_checks_against_distances();
	test_objects_in_front();

	if (failures != 0)
	{
		std::cerr << "[ERROR::SCENE_TEST::main] " << failures << " checks failed" << std::endl;
		return 1;
	}

	std::cout << "[SUCCESS::SCENE_TEST::main] The shapes, the materials, the default scene, and the changes of the scene are valid"
			  << std::endl;
	return 0;
}
