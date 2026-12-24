/*
 * Model_Geometry.h
 * This file defines the Model_Geometry class, which reads the geometry of a model from its node of the Engine, the only place that keeps
 * it on the CPU: the bounds that the scene needs, and the mesh of each part for the X-ray library. A node has one mesh for each part of
 * its object, in the same order. The vertices of the node are in the unit of the file, and the transform of the node is not applied.
 */

#pragma once

#include <cstddef>

#include "scene/Mesh_Converter.h"
#include "scene/Scene.h"

class Node;

class Model_Geometry
{
public:
	// Public Static Methods
	// ---------------------
	// Returns the bounds of all the meshes of a node, in the unit of its vertices (see Scene::compute_bounds)
	static Object_Bounds compute_bounds(const Node& node);

	// Returns the number of triangles of all the meshes of a node
	static std::size_t count_triangles(const Node& node);

	// Converts the mesh of a part for the X-ray library, in millimetres, given the length of the unit of its vertices (see
	// Mesh_Converter::convert). It makes a copy, which can be large, so the parts are converted one at a time. It returns an error if the
	// node has no such mesh, or if there is not enough memory, too
	static Mesh_Conversion convert_part(const Node& node, std::size_t part_index, double millimetres_per_unit);
};
