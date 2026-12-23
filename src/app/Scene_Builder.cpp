/*
 * Scene_Builder.cpp
 * This file implements the Scene_Builder class, which fills the Engine's scene from the simulator's description of a scene.
 */

#include "Scene_Builder.h"

#include <memory>
#include <utility>

#include <glm/glm.hpp>

#include "core/Core.h"
#include "core/camera/Camera.h"
#include "core/light/Directional_Light.h"
#include "core/managers/Node_Manager.h"
#include "core/managers/Scene_Manager.h"
#include "core/material/Material.h"
#include "core/material/Material_Library.h"
#include "core/model/Shape_Model.h"
#include "core/model/mesh/Mesh.h"
#include "core/renderer/Renderer.h"
#include "core/utils/string/String_Utils.h"

#include "scene/Scene_Material_Table.h"

// Public Static Methods
// ---------------------
std::vector<std::uint32_t> Scene_Builder::build(const Scene& scene, Core* engine, const std::optional<Camera_Pose>& start_view)
{
	auto& node_manager  = engine->get_node_manager();
	auto& scene_manager = engine->get_scene_manager();

	// the camera: at the start view if there is one, and by default 40 cm in front of the objects, 12 cm above them, looking slightly
	// down (the default yaw looks along -z)
	const Camera_Pose pose = start_view.value_or(Camera_Pose{ { 0.0f, 12.0f, 40.0f }, -90.0f, -15.0f });
	const glm::vec3   position{ pose.position[0], pose.position[1], pose.position[2] };
	auto              camera = std::make_shared<Camera>("Camera", position, glm::vec3{ 0.0f, 1.0f, 0.0f }, pose.yaw, pose.pitch);
	camera->set_name(String_Utils::generate_id_prefixed_name(camera));
	scene_manager->set_camera(camera);

	// the Engine's view in centimetres: the unit first (it gives the camera the defaults of that unit, 10 cm and 100 m), then the
	// near plane of the simulator, closer for a close look at the objects
	scene_manager->set_units_per_metre(100.0f);
	camera->set_clip_planes(NEAR_PLANE, FAR_PLANE);
	node_manager->add_node(std::move(camera));

	// a directional light from above, in front, and to the right
	auto light = std::make_shared<Directional_Light>(
		"Directional Light",
		glm::vec3{ 0.25f },                   // ambient colour
		glm::vec4{ 1.0f, 1.0f, 0.95f, 1.0f }, // diffuse colour
		glm::vec3{ 1.0f },                    // specular colour
		glm::vec3{ 10.0f, 30.0f, 20.0f },     // position
		glm::vec3{ -0.3f, -0.8f, -0.5f });    // direction
	light->set_name(String_Utils::generate_id_prefixed_name(light));
	node_manager->add_node(std::move(light));

	// a node for each object
	std::vector<std::uint32_t> node_ids;
	node_ids.reserve(scene.get_objects().size());
	for (const Scene_Object& object : scene.get_objects()) node_ids.push_back(add_object_node(object, engine));

	return node_ids;
}

std::uint32_t Scene_Builder::add_object_node(const Scene_Object& object, Core* engine)
{
	if (object.type == Shape_Type::MODEL)
		return 0;
	return add_object_node(object, std::make_shared<Shape_Model>(object.name, object.shape.vertices, object.shape.indices), engine);
}

std::uint32_t Scene_Builder::add_object_node(const Scene_Object& object, const std::shared_ptr<Node>& node, Core* engine)
{
	// what brings the geometry to the scene (in centimetres, as the view is), and a colour for each part
	set_node_transform(*node, Scene::make_geometry_transform(object));
	const std::vector<Scene_Material>& materials = Scene_Material_Table::get_materials();
	for (std::size_t i = 0; i < object.parts.size(); ++i)
		set_part_colour(*engine, *node, i, materials[object.parts[i].material_index].albedo);

	node->set_name(object.name);
	node->set_name(String_Utils::generate_id_prefixed_name(node));
	engine->get_node_manager()->add_node(node);
	return node->get_id();
}

void Scene_Builder::set_node_transform(Node& node, const Geometry_Transform& transform)
{
	// the angles are Euler angles in degrees, as the scene has them
	node.set_position(glm::vec3{ transform.position[0], transform.position[1], transform.position[2] });
	node.set_rotation_in_euler_angles(glm::vec3{ transform.rotation[0], transform.rotation[1], transform.rotation[2] });
	node.set_scale(glm::vec3{ transform.scale[0], transform.scale[1], transform.scale[2] });
}

void Scene_Builder::set_node_colour(Node& node, const std::array<float, 4>& colour)
{
	node.set_material_override(Material::COLOR_PARAMETER, glm::vec3{ colour[0], colour[1], colour[2] });
	node.set_material_override(Material::OPACITY_PARAMETER, colour[3]);
}

void Scene_Builder::set_part_colour(const Core& engine, const Node& node, std::size_t part_index, const std::array<float, 4>& colour)
{
	const std::shared_ptr<Material> default_material = engine.get_material_library()->get(Material_Library::DEFAULT_MATERIAL);
	if (!default_material)
		return; // the Engine reports it when it draws the node

	// a new material each time, and not in the library of the Engine: the meshes of a file can share the one that they came with, and
	// the library keeps its materials until the program ends
	auto material = std::make_shared<Material>(*default_material);
	material->set_file_path({});
	material->set_name("Part of an object");
	material->set_parameter(Material::COLOR_PARAMETER, glm::vec3{ colour[0], colour[1], colour[2] });
	material->set_parameter(Material::OPACITY_PARAMETER, colour[3]);
	node.get_meshes()[part_index]->set_material(material);
}

std::array<float, 4> Scene_Builder::get_node_colour(const Core& engine, const Node& node, std::size_t mesh_index)
{
	const std::shared_ptr<Material> material = engine.get_renderer()->get_mesh_material(node, *node.get_meshes()[mesh_index]);
	const glm::vec3                 colour   = material->get_color(node.get_material_overrides());
	return { colour.r, colour.g, colour.b, material->get_opacity(node.get_material_overrides()) };
}
