/*
 * Scene_Sync.cpp
 * This file implements the Scene_Sync class, which keeps the Engine's nodes in step with the simulator's Scene.
 */

#include "Scene_Sync.h"

#include <algorithm>
#include <iostream>
#include <utility>

#include "Scene_Builder.h"
#include "core/Core.h"
#include "core/Node.h"
#include "core/managers/Node_Manager.h"
#include "core/managers/Selection_Manager.h"
#include "core/model/mesh/Mesh.h"
#include "scene/Scene_Material_Table.h"

// Constructors
// ------------
Scene_Sync::Scene_Sync(std::shared_ptr<Scene> scene) : scene{ std::move(scene) } {}

// Private Static Methods
// ----------------------
Scene_Sync::Object_Node Scene_Sync::make_object_node(const Scene_Object& object, std::uint32_t node_id)
{
	Object_Node object_node{ object.id, node_id, {}, Scene::make_geometry_transform(object) };
	for (const Object_Part& part : object.parts) object_node.material_indices.push_back(part.material_index);
	return object_node;
}

// Public Methods
// --------------
void Scene_Sync::set_node_ids(std::vector<std::uint32_t> ids)
{
	object_nodes.clear();
	if (!scene || ids.size() != scene->get_objects().size())
	{
		std::cerr << "[ERROR::SCENE_SYNC::set_node_ids] There are " << ids.size() << " nodes for "
				  << (scene ? scene->get_objects().size() : 0) << " objects" << std::endl;
		return;
	}

	for (std::size_t i = 0; i < ids.size(); ++i) object_nodes.push_back(make_object_node(scene->get_objects()[i], ids[i]));
	are_nodes_set = true;
}

std::uint64_t Scene_Sync::add_model(Scene_Object object, const std::shared_ptr<Node>& node)
{
	Core* engine = Core::get_instance();
	if (!scene || !are_nodes_set || !engine || !engine->get_node_manager() || !node || object.type != Shape_Type::MODEL ||
		node->get_meshes().size() != object.parts.size() ||
		std::any_of(node->get_meshes().begin(), node->get_meshes().end(), [](const std::shared_ptr<Mesh>& mesh) { return !mesh; }))
		return 0;

	const std::uint64_t object_id = scene->add_object(std::move(object));
	if (object_id != 0)
	{
		const Scene_Object& added = scene->get_objects().back();
		object_nodes.push_back(make_object_node(added, Scene_Builder::add_object_node(added, node, engine)));
	}
	return object_id;
}

void Scene_Sync::update()
{
	Core* engine = Core::get_instance();
	if (!scene || !are_nodes_set || !engine || !engine->get_node_manager())
		return;

	const std::shared_ptr<Node_Manager>& node_manager = engine->get_node_manager();

	for (std::size_t i = object_nodes.size(); i-- > 0;)
	{
		const std::optional<std::size_t> object_index  = scene->find_object_index(object_nodes[i].object_id);
		const bool                       is_node_alive = node_manager->get_node_by_id(object_nodes[i].node_id) != nullptr;
		if (object_index && is_node_alive)
			continue;

		if (object_index)
		{ // the user deleted the node in the Engine, or a model was added without one: the object goes
			std::cout << "[WARNING::SCENE_SYNC::update] '" << scene->get_objects()[*object_index].name << "' "
					  << (object_nodes[i].node_id != 0 ? "lost its node, which was deleted in the Engine" : "is a model without a node")
					  << ": the object is removed from the scene" << std::endl;
			scene->remove_object(*object_index);
		}
		else if (is_node_alive)
		{ // the object left the scene: its node goes, through the selection if it is selected, which clears the selection and its outline
			const std::shared_ptr<Selection_Manager>& selection_manager = engine->get_selection_manager();
			if (selection_manager && selection_manager->get_selected_node_id() == object_nodes[i].node_id)
				selection_manager->delete_selected(node_manager.get());
			else
				node_manager->remove_node_by_id(object_nodes[i].node_id);
		}
		object_nodes.erase(object_nodes.begin() + static_cast<std::ptrdiff_t>(i));
	}

	// the new objects: each shape gets a node. A model has none here (its id is 0), and leaves the scene in the next update
	for (const Scene_Object& object : scene->get_objects())
	{
		if (std::none_of(object_nodes.begin(), object_nodes.end(), [&object](const Object_Node& other) {
				return other.object_id == object.id;
			}))
			object_nodes.push_back(make_object_node(object, Scene_Builder::add_object_node(object, engine)));
	}

	// the nodes whose objects changed: the colours of the new materials, and the new position, rotation, and scale
	const std::vector<Scene_Material>& materials = Scene_Material_Table::get_materials();
	for (Object_Node& state : object_nodes)
	{
		const std::optional<std::size_t> object_index = scene->find_object_index(state.object_id);
		const std::shared_ptr<Node>      node         = node_manager->get_node_by_id(state.node_id);
		if (!object_index || !node)
			continue;
		const Scene_Object& object = scene->get_objects()[*object_index];

		for (std::size_t i = 0; i < object.parts.size(); ++i)
		{
			const std::size_t material_index = object.parts[i].material_index;
			if (material_index != state.material_indices[i])
			{
				Scene_Builder::set_part_colour(*engine, *node, i, materials[material_index].albedo);
				state.material_indices[i] = material_index;
			}
		}

		const Geometry_Transform transform = Scene::make_geometry_transform(object);
		if (transform.position != state.transform.position || transform.rotation != state.transform.rotation ||
			transform.scale != state.transform.scale)
		{
			Scene_Builder::set_node_transform(*node, transform);
			state.transform = transform;
		}
	}
}

std::uint32_t Scene_Sync::get_node_id(std::size_t object_index) const
{
	if (!scene || object_index >= scene->get_objects().size())
		return 0;

	const std::uint64_t object_id   = scene->get_objects()[object_index].id;
	const auto          object_node = std::find_if(object_nodes.begin(), object_nodes.end(), [object_id](const Object_Node& other) {
		return other.object_id == object_id;
	});
	return object_node != object_nodes.end() ? object_node->node_id : 0;
}

std::shared_ptr<Node> Scene_Sync::get_node(std::size_t object_index) const
{
	Core*               engine  = Core::get_instance();
	const std::uint32_t node_id = get_node_id(object_index);
	return node_id != 0 && engine && engine->get_node_manager() ? engine->get_node_manager()->get_node_by_id(node_id) : nullptr;
}

std::optional<std::size_t> Scene_Sync::get_selected_object() const
{
	Core* engine = Core::get_instance();
	if (!scene || !engine || !engine->get_selection_manager())
		return std::nullopt;

	const std::uint32_t selected_id = engine->get_selection_manager()->get_selected_node_id();
	if (selected_id == 0)
		return std::nullopt;

	for (const Object_Node& object_node : object_nodes)
	{
		if (object_node.node_id == selected_id)
			return scene->find_object_index(object_node.object_id);
	}
	return std::nullopt;
}
