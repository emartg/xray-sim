/*
 * Scene_Builder.h
 * This file defines the Scene_Builder class, which fills the Engine's scene from the simulator's description of a scene:
 * the camera, the lights, and a node for each object, drawn with the Engine's forward rendering. The transform and the colours of
 * each node come from the Scene, and so does the geometry of a shape; the node of a model has the geometry of its file, with a mesh
 * for each part. The Engine's view is in centimetres, as the scene is.
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "scene/Camera_Pose.h"
#include "scene/Scene.h"

class Core;
class Node;

class Scene_Builder
{
public:
	// Public Constants
	// ----------------
	// The clip planes of the Engine's camera, in centimetres: the view draws what is between 1 cm and 100 m from the camera, which
	// holds the whole X-ray setup (a tube up to 3 m from the centre of the scene and its detector) with room to spare. The far plane is
	// 10^4 times the near one, ten times the ratio of the Engine's defaults (0.1 and 100), and the depth of the scene stays exact enough
	static constexpr float NEAR_PLANE{ 1.0f }, FAR_PLANE{ 10000.0f };

	// Public Static Methods
	// ---------------------
	// Gives a node its colour (red, green, blue, alpha), as the two overrides of its material: the colour and the opacity
	static void set_node_colour(Node& node, const std::array<float, 4>& colour);

	// Gives a part of an object its colour (red, green, blue, alpha): the mesh of the node with the index of the part gets a material of
	// its own, the Engine's default one with that colour. The overrides of set_node_colour would change every part. The Engine has to be
	// initialised, and the node must have the mesh
	static void set_part_colour(const Core& engine, const Node& node, std::size_t part_index, const std::array<float, 4>& colour);

	// Returns the colour (red, green, blue, alpha) that the Engine draws a mesh of a node with: the one of the mesh's material with the
	// node's overrides. The Engine has to be initialised, and the node must have the mesh
	static std::array<float, 4> get_node_colour(const Core& engine, const Node& node, std::size_t mesh_index = 0);

	// Gives a node the position, the rotation, and the scale of the geometry of an object (see Scene::make_geometry_transform)
	static void set_node_transform(Node& node, const Geometry_Transform& transform);

	// Creates the node of a shape of a scene, with its geometry, its transform, and the colour of its material, and adds it to the
	// Engine, which has to be initialised. Returns the id of the node, or 0 for a model, whose geometry is not in the scene
	static std::uint32_t add_object_node(const Scene_Object& object, Core* engine);

	// Gives a node that has the geometry of an object, with one mesh for each of its parts, the name and the transform of the object and
	// the colours of its materials, and adds it to the Engine, which has to be initialised. Returns the id of the node
	static std::uint32_t add_object_node(const Scene_Object& object, const std::shared_ptr<Node>& node, Core* engine);

	// Creates the camera (at the start view, or else looking at the objects from the front and above), a directional light, and a node
	// for each object of the scene, and adds them to the Engine. The Engine has to be initialised. Returns the id of the node of each
	// object, in the order of the objects of the scene (the camera and the light have ids too, and are not in the list)
	static std::vector<std::uint32_t> build(const Scene& scene, Core* engine, const std::optional<Camera_Pose>& start_view = std::nullopt);
};
