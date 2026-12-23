/*
 * Scene_Sync.h
 * This file defines the Scene_Sync class, which keeps the Engine's nodes in step with the simulator's Scene. The Scene is the source
 * of truth: when a shape is added, it gets a node, and when an object is removed, its node goes; when the material of a part of an object
 * changes, the colour of its mesh follows; and when its position, rotation, or scale changes, the node moves. A model is added with its
 * node, which has the geometry of its file (see add_model). When the user deletes a node in the
 * Engine (the Delete key deletes the selected node), the object is removed from the Scene, so that the 3D view and the X-ray image keep
 * showing the same objects. The nodes are paired with the objects by the identifiers of both, not by their place in a list.
 * It also tells which object is selected, from the selection of the Engine (a click in the 3D view).
 * It uses the Engine's singleton, so it has to be used after the Engine is initialised, from the frame of the Engine.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "scene/Scene.h"

class Node;

class Scene_Sync
{
public:
	// Constructors
	// ------------
	explicit Scene_Sync(std::shared_ptr<Scene> scene);

	// Public Methods
	// --------------
	// Sets the ids of the nodes of the Engine, one for each object of the scene, in the order of the objects (see Scene_Builder::build)
	void set_node_ids(std::vector<std::uint32_t> ids);

	// Adds a model to the scene with the node that has its geometry, in the unit of its file and with one mesh for each part of the
	// object, in the same order. The node takes the name, the transform, and the colours of the object, and is added to the Engine; the
	// X-ray view reads the geometry from it. Used after set_node_ids. Returns the identifier of the object in the scene, or 0, without
	// adding anything, if the node has not these meshes or the scene refuses the object (see Scene::add_object)
	std::uint64_t add_model(Scene_Object object, const std::shared_ptr<Node>& node);

	// Brings the Engine's nodes and the scene in step: the node of an object that left the scene is removed; an object whose node does not
	// exist any more, or a model that was added to the scene without its node, is removed from the scene (a warning is printed); a new
	// shape gets a node; the mesh of a part whose material changed takes the colour of the new material; and the node of an object that
	// moved, turned, or was scaled takes its position, rotation, and scale. Does nothing before set_node_ids. Cheap when nothing changed
	void update();

	// Returns the index of the object whose node is selected in the Engine, or nothing if no node is selected or the selected node
	// is not an object of the scene (the camera and the light can be selected too)
	std::optional<std::size_t> get_selected_object() const;

	// Returns the id of the node of an object, or 0 if there is no such object
	std::uint32_t get_node_id(std::size_t object_index) const;

	// Returns the node of an object, or null if there is no such object or its node does not exist
	std::shared_ptr<Node> get_node(std::size_t object_index) const;

private:
	// Private Attributes
	// ------------------
	// The node of an object, and what it shows of the object
	struct Object_Node
	{
		std::uint64_t            object_id{ 0 };
		std::uint32_t            node_id{ 0 };
		std::vector<std::size_t> material_indices; // one for each part
		Geometry_Transform       transform;        // of the node, which is the one of the geometry of the object
	};

	// Returns the record of a node that was just built from an object, so that it shows what the object has now
	static Object_Node make_object_node(const Scene_Object& object, std::uint32_t node_id);

	std::shared_ptr<Scene>   scene;
	std::vector<Object_Node> object_nodes;           // one for each object that has a node
	bool                     are_nodes_set{ false }; // false: the nodes of the first objects are not known yet (see set_node_ids)
};
