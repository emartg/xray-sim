/*
 * Scene.cpp
 * This file implements the Scene class, which describes what the simulator shows.
 */

#include "scene/Scene.h"

#include <algorithm>
#include <cmath>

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
		object.name           = name;
		object.type           = type;
		object.shape          = std::move(shape);
		object.position       = position;
		object.rotation       = rotation;
		object.material_index = Scene_Material_Table::find(material_name);
		return object;
	}

	// Returns the model matrix of an object: the same composition as the Engine's nodes (translation, rotation, scale), with the
	// rotation built from the Euler angles in degrees as the Engine's constructors of shapes do
	glm::mat4 make_model_matrix(const Scene_Object& object)
	{
		const glm::quat rotation{ glm::radians(glm::vec3{ object.rotation[0], object.rotation[1], object.rotation[2] }) };
		return glm::translate(glm::mat4{ 1.0f }, glm::vec3{ object.position[0], object.position[1], object.position[2] }) *
			glm::mat4_cast(rotation) * glm::scale(glm::mat4{ 1.0f }, glm::vec3{ object.scale[0], object.scale[1], object.scale[2] });
	}

	// Returns the transform of an object for the X-ray library: the model matrix with the translation in millimetres, as the vertices
	// that it moves are
	glm::mat4 make_xray_model_matrix(const Scene_Object& object)
	{
		const glm::quat rotation{ glm::radians(glm::vec3{ object.rotation[0], object.rotation[1], object.rotation[2] }) };
		return glm::translate(
				   glm::mat4{ 1.0f },
				   glm::vec3{ object.position[0], object.position[1], object.position[2] } * Scene::MILLIMETRES_PER_UNIT) *
			glm::mat4_cast(rotation) * glm::scale(glm::mat4{ 1.0f }, glm::vec3{ object.scale[0], object.scale[1], object.scale[2] });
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

	// Returns the bounds of a shape, in its local space
	Object_Bounds compute_bounds(const Shape_Data& shape)
	{
		Object_Bounds     bounds;
		const std::size_t vertex_count = shape.get_vertex_count();
		if (vertex_count == 0)
			return bounds;

		const auto get_position = [&shape](std::size_t i) {
			const float* vertex = &shape.vertices[i * Shape_Data::FLOATS_PER_VERTEX];
			return glm::vec3{ vertex[0], vertex[1], vertex[2] };
		};
		glm::vec3 lowest  = get_position(0);
		glm::vec3 highest = lowest;
		for (std::size_t i = 1; i < vertex_count; ++i)
		{
			lowest  = glm::min(lowest, get_position(i));
			highest = glm::max(highest, get_position(i));
		}

		const glm::vec3 centre    = (lowest + highest) / 2.0f;
		const glm::vec3 half_size = (highest - lowest) / 2.0f;
		for (std::size_t i = 0; i < vertex_count; ++i) bounds.radius = std::max(bounds.radius, glm::length(get_position(i) - centre));
		bounds.centre    = { centre.x, centre.y, centre.z };
		bounds.half_size = { half_size.x, half_size.y, half_size.z };
		return bounds;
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
		const glm::mat4      model = make_model_matrix(object);
		const Object_Bounds& local = object.bounds;
		const glm::vec3      scale{ object.scale[0], object.scale[1], object.scale[2] };

		World_Bounds bounds;
		bounds.centre = glm::vec3{ model * glm::vec4{ local.centre[0], local.centre[1], local.centre[2], 1.0f } };
		for (int axis = 0; axis < 3; ++axis) bounds.axes[axis] = glm::vec3{ model[axis] } / scale[axis]; // the scales are positive
		bounds.half_size = glm::vec3{ local.half_size[0], local.half_size[1], local.half_size[2] } * scale;
		bounds.radius    = local.radius * std::max({ scale.x, scale.y, scale.z });
		return bounds;
	}

	// Returns whether two boxes have a point in common, each with its axes (unit vectors, one per column) and its half sizes, which can
	// be zero (a rectangle). The offset goes from the centre of one to the centre of the other. Two boxes are apart if and only if their
	// projections on some axis are apart, and it is enough to look at the axes of both and at the cross products of an axis of each
	bool do_boxes_touch(
		const glm::vec3& offset,
		const glm::mat3& first_axes,
		const glm::vec3& first_half_size,
		const glm::mat3& second_axes,
		const glm::vec3& second_half_size)
	{
		const auto are_apart_along = [&](const glm::vec3& axis) {
			float reach{ 0.0f }; // how far the two boxes reach from their centres along the axis
			for (int i = 0; i < 3; ++i)
				reach += first_half_size[i] * std::abs(glm::dot(first_axes[i], axis)) +
					second_half_size[i] * std::abs(glm::dot(second_axes[i], axis));
			return std::abs(glm::dot(offset, axis)) >= reach;
		};

		constexpr float MIN_CROSS_LENGTH{ 1.0e-3f }; // the cross product of two parallel axes is no axis: theirs are looked at already
		for (int i = 0; i < 3; ++i)
		{
			if (are_apart_along(first_axes[i]) || are_apart_along(second_axes[i]))
				return false;
			for (int j = 0; j < 3; ++j)
			{
				const glm::vec3 cross  = glm::cross(first_axes[i], second_axes[j]);
				const float     length = glm::length(cross);
				if (length > MIN_CROSS_LENGTH && are_apart_along(cross / length))
					return false;
			}
		}
		return true;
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
	}
	return "Unknown";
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
	object.id     = next_object_id++;
	object.bounds = compute_bounds(object.shape);
	objects.push_back(std::move(object));
	++revision;
	return objects.back().id;
}

bool Scene::set_object_material(std::size_t object_index, std::size_t material_index)
{
	if (object_index >= objects.size() || material_index >= Scene_Material_Table::get_materials().size())
		return false;

	objects[object_index].material_index = material_index;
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

	const Scene_Object&                object    = objects[object_index];
	const std::vector<Scene_Material>& materials = Scene_Material_Table::get_materials();
	mesh.name                                    = object.name;
	mesh.positions.reserve(object.shape.get_vertex_count() * 3);
	for (std::size_t i = 0; i < object.shape.get_vertex_count(); ++i)
	{
		const float* vertex = &object.shape.vertices[i * Shape_Data::FLOATS_PER_VERTEX];
		mesh.positions.insert(
			mesh.positions.end(),
			{ vertex[0] * MILLIMETRES_PER_UNIT, vertex[1] * MILLIMETRES_PER_UNIT, vertex[2] * MILLIMETRES_PER_UNIT });
	}
	mesh.indices  = object.shape.indices;
	mesh.material = materials[object.material_index < materials.size() ? object.material_index : 0].xray;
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

const Scene_Object* Scene::find_object_touching_rectangle(
	const std::array<float, 3>& centre,
	const std::array<float, 3>& right,
	const std::array<float, 3>& up,
	float                       half_width,
	float                       half_height) const
{
	const glm::vec3 rectangle_centre{ centre[0], centre[1], centre[2] };
	const glm::vec3 right_vector{ right[0], right[1], right[2] };
	const glm::vec3 up_vector{ up[0], up[1], up[2] };
	const glm::mat3 rectangle_axes{ right_vector, up_vector, glm::cross(right_vector, up_vector) };
	const glm::vec3 rectangle_half_size{ half_width, half_height, 0.0f };
	for (const Scene_Object& object : objects)
	{
		// the point of the rectangle that is the closest to the centre of the sphere: its coordinates along the sides, within the sides
		const World_Bounds bounds      = make_world_bounds(object);
		const glm::vec3    offset      = bounds.centre - rectangle_centre;
		const float        along_right = std::clamp(glm::dot(offset, right_vector), -half_width, half_width);
		const float        along_up    = std::clamp(glm::dot(offset, up_vector), -half_height, half_height);
		const glm::vec3    closest     = rectangle_centre + right_vector * along_right + up_vector * along_up;
		if (glm::length(bounds.centre - closest) < bounds.radius &&
			do_boxes_touch(offset, rectangle_axes, rectangle_half_size, bounds.axes, bounds.half_size))
			return &object;
	}
	return nullptr;
}

const Scene_Object* Scene::find_object_not_in_front(const std::array<float, 3>& point, const std::array<float, 3>& direction) const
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
		if (start < MIN_DISTANCE_IN_FRONT)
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
		mesh.indices = object.shape.indices;

		const std::vector<Scene_Material>& materials = Scene_Material_Table::get_materials();
		mesh.material                                = materials[object.material_index < materials.size() ? object.material_index : 0].xray;

		meshes.push_back(std::move(mesh));
	}

	return meshes;
}
