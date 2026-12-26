/*
 * Scene.cpp
 * This file implements the Scene class, which describes what the simulator shows.
 */

#include "scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "scene/Scene_Material_Table.h"
#include "scene/Shape_Factory.h"

namespace
{
	// Creates an object of the default scene
	Scene_Object make_object(
		const std::string&   name,
		Shape_Type           type,
		Shape_Data           shape,
		std::array<float, 3> position,
		std::array<float, 3> rotation,
		const std::string&   material_name)
	{
		Scene_Object object;
		object.name     = name;
		object.type     = type;
		object.shape    = std::move(shape);
		object.position = position;
		object.rotation = rotation;
		object.parts    = { Object_Part{ "", Scene_Material_Table::find(material_name) } };
		return object;
	}

	glm::vec3 to_vector(const std::array<float, 3>& values)
	{
		return { values[0], values[1], values[2] };
	}

	// Returns the rotation of Euler angles in degrees, as the Engine's constructors of shapes build it
	glm::quat make_rotation(const std::array<float, 3>& angles)
	{
		return glm::quat{ glm::radians(to_vector(angles)) };
	}

	// Returns the matrix of a translation, a rotation, and a scale: the same composition as the Engine's nodes
	glm::mat4 make_matrix(const glm::vec3& position, const std::array<float, 3>& rotation, const std::array<float, 3>& scale)
	{
		return glm::translate(glm::mat4{ 1.0f }, position) * glm::mat4_cast(make_rotation(rotation)) *
			glm::scale(glm::mat4{ 1.0f }, to_vector(scale));
	}

	// Returns the matrix that brings the geometry of an object, in its own unit, to the scene, in centimetres
	glm::mat4 make_model_matrix(const Scene_Object& object)
	{
		const Geometry_Transform transform = Scene::make_geometry_transform(object);
		return make_matrix(to_vector(transform.position), transform.rotation, transform.scale);
	}

	// Returns the transform of an object for the X-ray library: the translation is in millimetres, as the vertices that it moves are, and
	// the scale is the one of the object alone, because the vertices have their unit applied
	glm::mat4 make_xray_model_matrix(const Scene_Object& object)
	{
		const Geometry_Transform transform = Scene::make_geometry_transform(object);
		return make_matrix(to_vector(transform.position) * Scene::MILLIMETRES_PER_UNIT, object.rotation, object.scale);
	}

	// Puts a value within its limits (a value that is not a number goes to the lower limit)
	float clamp_value(float value, float lower, float upper)
	{
		if (!(value >= lower))
			return lower;
		return value > upper ? upper : value;
	}

	std::array<float, 3> clamp_values(const std::array<float, 3>& values, float lower, float upper)
	{
		return { clamp_value(values[0], lower, upper), clamp_value(values[1], lower, upper), clamp_value(values[2], lower, upper) };
	}

	// Returns whether the bounds of a model can keep the source and the detector outside of it: finite, and not empty
	bool are_bounds_valid(const Object_Bounds& bounds)
	{
		float sum{ bounds.radius };
		for (std::size_t i = 0; i < 3; ++i)
		{
			if (!(bounds.half_size[i] >= 0.0f))
				return false;
			sum += std::abs(bounds.centre[i]) + bounds.half_size[i];
		}
		return bounds.radius > 0.0f && std::isfinite(sum);
	}

	// The bounds of an object in the scene, with its transform applied: a box with its own axes, and a sphere, around the same centre
	struct World_Bounds
	{
		glm::vec3 centre{ 0.0f };
		glm::mat3 axes{ 1.0f }; // the unit vectors along the sides of the box, one per column
		glm::vec3 half_size{ 0.0f };
		float     radius{ 0.0f };
	};

	World_Bounds make_world_bounds(const Scene_Object& object)
	{
		const Geometry_Transform transform = Scene::make_geometry_transform(object);
		const glm::mat3          rotation  = glm::mat3_cast(make_rotation(transform.rotation));
		const glm::vec3          scale     = to_vector(transform.scale); // positive

		World_Bounds bounds;
		bounds.centre    = to_vector(transform.position) + rotation * (scale * to_vector(object.bounds.centre));
		bounds.axes      = rotation;
		bounds.half_size = scale * to_vector(object.bounds.half_size);
		bounds.radius    = object.bounds.radius * std::max({ scale.x, scale.y, scale.z });
		return bounds;
	}
} // namespace

// Public Static Methods
// ---------------------
const char* Scene::get_shape_type_name(Shape_Type type)
{
	switch (type)
	{
		case Shape_Type::CUBE: return "Cube";
		case Shape_Type::SPHERE: return "Sphere";
		case Shape_Type::CYLINDER: return "Cylinder";
		case Shape_Type::MODEL: return "Model";
	}
	return "Unknown";
}

std::array<float, 3> Scene::get_size(const Scene_Object& object)
{
	const Geometry_Transform transform = make_geometry_transform(object);
	const glm::vec3          size      = 2.0f * to_vector(transform.scale) * to_vector(object.bounds.half_size);
	return { size.x, size.y, size.z };
}

Geometry_Transform Scene::make_geometry_transform(const Scene_Object& object)
{
	const float     centimetres_per_unit = object.millimetres_per_unit / MILLIMETRES_PER_UNIT;
	const glm::vec3 scale                = to_vector(object.scale) * centimetres_per_unit;

	// the point of the geometry that is at the position of the object
	const glm::vec3 pivot    = object.type == Shape_Type::MODEL ? to_vector(object.bounds.centre) : glm::vec3{ 0.0f };
	const glm::vec3 position = to_vector(object.position) - make_rotation(object.rotation) * (scale * pivot);
	return { { position.x, position.y, position.z }, object.rotation, { scale.x, scale.y, scale.z } };
}

Object_Bounds Scene::compute_bounds(std::span<const std::span<const float>> vertices_of_parts, std::size_t floats_per_vertex)
{
	Object_Bounds bounds;
	if (floats_per_vertex < 3)
		return bounds;

	const auto for_each_position = [vertices_of_parts, floats_per_vertex](auto&& action) {
		for (const std::span<const float> vertices : vertices_of_parts)
			for (std::size_t i = 0; i + floats_per_vertex <= vertices.size(); i += floats_per_vertex)
				action(glm::vec3{ vertices[i], vertices[i + 1], vertices[i + 2] });
	};

	constexpr float INFINITE{ std::numeric_limits<float>::infinity() };
	glm::vec3       lowest{ INFINITE };
	glm::vec3       highest{ -INFINITE };
	bool            is_empty{ true };
	bool            is_finite{ true };
	for_each_position([&](const glm::vec3& position) {
		lowest    = glm::min(lowest, position);
		highest   = glm::max(highest, position);
		is_empty  = false;
		is_finite = is_finite && std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z);
	});
	if (is_empty)
		return bounds;
	if (!is_finite)
	{ // the comparisons above pass over a value that is not a number, so the box says nothing about it
		bounds.radius = INFINITE;
		return bounds;
	}

	const glm::vec3 centre    = (lowest + highest) / 2.0f;
	const glm::vec3 half_size = (highest - lowest) / 2.0f;
	for_each_position([&](const glm::vec3& position) { bounds.radius = std::max(bounds.radius, glm::length(position - centre)); });
	bounds.centre    = { centre.x, centre.y, centre.z };
	bounds.half_size = { half_size.x, half_size.y, half_size.z };
	return bounds;
}

std::optional<std::size_t> Scene::get_common_material(const Scene_Object& object)
{
	if (object.parts.empty())
		return std::nullopt;

	const std::size_t material_index = object.parts.front().material_index;
	for (const Object_Part& part : object.parts)
	{
		if (part.material_index != material_index)
			return std::nullopt;
	}
	return material_index;
}

Object_Part Scene::make_file_part(const std::string& name)
{
	const std::size_t material_index = Scene_Material_Table::find(name);
	if (material_index < Scene_Material_Table::get_materials().size())
		return { name, material_index, false };
	return { name, Scene_Material_Table::find("Water"), true };
}

std::size_t Scene::count_assumed_materials(const Scene_Object& object)
{
	return static_cast<std::size_t>(
		std::count_if(object.parts.begin(), object.parts.end(), [](const Object_Part& part) { return part.is_material_assumed; }));
}

Scene Scene::make_default_scene()
{
	Scene scene;
	scene.add_object(make_object(
		"Water Sphere",
		Shape_Type::SPHERE,
		Shape_Factory::make_sphere(4.0f),
		{ -9.0f, 0.0f, 0.0f },
		{ 0.0f, 0.0f, 0.0f },
		"Water"));
	scene.add_object(make_object(
		"Aluminium Cube",
		Shape_Type::CUBE,
		Shape_Factory::make_cube(6.0f),
		{ -2.0f, 0.0f, 0.0f },
		{ 0.0f, 25.0f, 0.0f },
		"Aluminium"));
	scene.add_object(make_object(
		"Bone Cylinder",
		Shape_Type::CYLINDER,
		Shape_Factory::make_cylinder(2.0f, 10.0f),
		{ 5.0f, 0.0f, 0.0f },
		{ 0.0f, 0.0f, 0.0f },
		"Bone (calcium)"));
	scene.add_object(make_object(
		"Iron Sphere",
		Shape_Type::SPHERE,
		Shape_Factory::make_sphere(1.5f),
		{ 10.0f, 0.0f, 0.0f },
		{ 0.0f, 0.0f, 0.0f },
		"Iron"));
	return scene;
}

// Public Methods
// --------------
std::uint64_t Scene::add_object(Scene_Object object)
{
	const std::size_t material_count = Scene_Material_Table::get_materials().size();
	if (object.parts.empty() ||
		std::any_of(
			object.parts.begin(),
			object.parts.end(),
			[material_count](const Object_Part& part) { return part.material_index >= material_count; }) ||
		!(object.millimetres_per_unit > 0.0f) || !std::isfinite(object.millimetres_per_unit) ||
		(object.type == Shape_Type::MODEL && !are_bounds_valid(object.bounds)))
		return 0;

	object.id = next_object_id++;
	if (object.type != Shape_Type::MODEL)
	{
		const std::span<const float> vertices{ object.shape.vertices };
		object.bounds = compute_bounds({ &vertices, 1 }, Shape_Data::FLOATS_PER_VERTEX);
	}
	objects.push_back(std::move(object));
	++revision;
	return objects.back().id;
}

bool Scene::set_part_material(std::size_t object_index, std::size_t part_index, std::size_t material_index)
{
	if (object_index >= objects.size() || part_index >= objects[object_index].parts.size() ||
		material_index >= Scene_Material_Table::get_materials().size())
		return false;

	Object_Part& part        = objects[object_index].parts[part_index];
	part.material_index      = material_index;
	part.is_material_assumed = false;
	++revision;
	return true;
}

bool Scene::set_object_material(std::size_t object_index, std::size_t material_index)
{
	if (object_index >= objects.size() || material_index >= Scene_Material_Table::get_materials().size())
		return false;

	for (Object_Part& part : objects[object_index].parts)
	{
		part.material_index      = material_index;
		part.is_material_assumed = false;
	}
	++revision;
	return true;
}

bool Scene::remove_object(std::size_t object_index)
{
	if (object_index >= objects.size())
		return false;

	objects.erase(objects.begin() + static_cast<std::ptrdiff_t>(object_index));
	++revision;
	return true;
}

bool Scene::set_object_position(std::size_t object_index, const std::array<float, 3>& position)
{
	if (object_index >= objects.size())
		return false;

	const std::array<float, 3> clamped = clamp_values(position, MIN_POSITION, MAX_POSITION);
	if (objects[object_index].position != clamped)
	{
		objects[object_index].position = clamped;
		++revision;
	}
	return true;
}

bool Scene::set_object_rotation(std::size_t object_index, const std::array<float, 3>& rotation)
{
	if (object_index >= objects.size())
		return false;

	const std::array<float, 3> clamped = clamp_values(rotation, MIN_ROTATION, MAX_ROTATION);
	if (objects[object_index].rotation != clamped)
	{
		objects[object_index].rotation = clamped;
		++revision;
	}
	return true;
}

bool Scene::set_object_scale(std::size_t object_index, const std::array<float, 3>& scale)
{
	if (object_index >= objects.size())
		return false;

	const std::array<float, 3> clamped = clamp_values(scale, MIN_SCALE, MAX_SCALE);
	if (objects[object_index].scale != clamped)
	{
		objects[object_index].scale = clamped;
		++revision;
	}
	return true;
}

Xray_Mesh Scene::make_xray_local_mesh(std::size_t object_index) const
{
	Xray_Mesh mesh;
	if (object_index >= objects.size())
		return mesh;

	const Scene_Object& object = objects[object_index];
	mesh.name                  = object.name;
	mesh.positions.reserve(object.shape.get_vertex_count() * 3);
	for (std::size_t i = 0; i < object.shape.get_vertex_count(); ++i)
	{
		const float* vertex = &object.shape.vertices[i * Shape_Data::FLOATS_PER_VERTEX];
		mesh.positions.insert(
			mesh.positions.end(),
			{ vertex[0] * object.millimetres_per_unit, vertex[1] * object.millimetres_per_unit, vertex[2] * object.millimetres_per_unit });
	}
	mesh.indices  = object.shape.indices;
	mesh.material = Scene_Material_Table::get_materials()[object.parts.front().material_index].xray;
	return mesh;
}

std::array<float, 16> Scene::get_xray_transform(std::size_t object_index) const
{
	std::array<float, 16> transform;
	const glm::mat4       matrix = object_index < objects.size() ? make_xray_model_matrix(objects[object_index]) : glm::mat4{ 1.0f };
	std::copy_n(glm::value_ptr(matrix), transform.size(), transform.begin());
	return transform;
}

std::optional<std::size_t> Scene::find_object_index(std::uint64_t object_id) const
{
	const auto object =
		std::find_if(objects.begin(), objects.end(), [object_id](const Scene_Object& other) { return other.id == object_id; });
	if (object == objects.end())
		return std::nullopt;
	return static_cast<std::size_t>(object - objects.begin());
}

const Scene_Object* Scene::find_object_around_point(const std::array<float, 3>& point) const
{
	const glm::vec3 position{ point[0], point[1], point[2] };
	for (const Scene_Object& object : objects)
	{
		// the point in the space of the box: its coordinates along the axes of the box, from the centre
		const World_Bounds bounds = make_world_bounds(object);
		const glm::vec3    offset = position - bounds.centre;
		const glm::vec3    local  = glm::abs(offset * bounds.axes);
		if (glm::length(offset) < bounds.radius && glm::all(glm::lessThan(local, bounds.half_size)))
			return &object;
	}
	return nullptr;
}

const Scene_Object*
Scene::find_object_not_in_front(const std::array<float, 3>& point, const std::array<float, 3>& direction, float min_distance) const
{
	const glm::vec3 origin{ point[0], point[1], point[2] };
	const glm::vec3 axis{ direction[0], direction[1], direction[2] };
	for (const Scene_Object& object : objects)
	{
		// the object is inside both its box and its sphere, so it starts, along the direction, where the last of the two starts
		const World_Bounds bounds = make_world_bounds(object);
		float              box_reach{ 0.0f };
		for (int i = 0; i < 3; ++i) box_reach += bounds.half_size[i] * std::abs(glm::dot(bounds.axes[i], axis));
		const float start = glm::dot(bounds.centre - origin, axis) - std::min(box_reach, bounds.radius);
		if (start < min_distance)
			return &object;
	}
	return nullptr;
}

std::vector<Xray_Mesh> Scene::make_xray_meshes() const
{
	std::vector<Xray_Mesh> meshes;
	meshes.reserve(objects.size());

	for (const Scene_Object& object : objects)
	{
		const glm::mat4 model = make_model_matrix(object);

		Xray_Mesh mesh;
		mesh.name = object.name;
		mesh.positions.reserve(object.shape.get_vertex_count() * 3);
		for (std::size_t i = 0; i < object.shape.get_vertex_count(); ++i)
		{
			const float*    vertex = &object.shape.vertices[i * Shape_Data::FLOATS_PER_VERTEX];
			const glm::vec3 world  = glm::vec3{ model * glm::vec4{ vertex[0], vertex[1], vertex[2], 1.0f } } * MILLIMETRES_PER_UNIT;
			mesh.positions.insert(mesh.positions.end(), { world.x, world.y, world.z });
		}
		mesh.indices  = object.shape.indices;
		mesh.material = Scene_Material_Table::get_materials()[object.parts.front().material_index].xray;

		meshes.push_back(std::move(mesh));
	}

	return meshes;
}
