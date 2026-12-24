/*
 * Model_Geometry.cpp
 * This file implements the Model_Geometry class, which reads the geometry of a model from its node of the Engine.
 */

#include "Model_Geometry.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <span>
#include <type_traits>
#include <vector>

#include "core/Node.h"
#include "core/model/mesh/Mesh.h"

namespace
{
	// A vertex of the Engine is only floats, and the first three are its position, so its vertices can be read as a list of floats
	constexpr std::size_t FLOATS_PER_VERTEX{ sizeof(Vertex) / sizeof(float) };
	static_assert(std::is_standard_layout_v<Vertex> && offsetof(Vertex, position) == 0 && sizeof(Vertex) == 8 * sizeof(float));
	static_assert(std::is_same_v<GLuint, std::uint32_t>);

	std::span<const float> get_vertices(const Mesh& mesh)
	{
		const std::vector<Vertex>& vertices = mesh.get_vertices();
		return { reinterpret_cast<const float*>(vertices.data()), vertices.size() * FLOATS_PER_VERTEX };
	}
} // namespace

// Public Static Methods
// ---------------------
Object_Bounds Model_Geometry::compute_bounds(const Node& node)
{
	std::vector<std::span<const float>> vertices_of_parts;
	for (const std::shared_ptr<Mesh>& mesh : node.get_meshes())
	{
		if (mesh)
			vertices_of_parts.push_back(get_vertices(*mesh));
	}
	return Scene::compute_bounds(vertices_of_parts, FLOATS_PER_VERTEX);
}

std::size_t Model_Geometry::count_triangles(const Node& node)
{
	std::size_t triangle_count{ 0 };
	for (const std::shared_ptr<Mesh>& mesh : node.get_meshes())
	{
		if (mesh && mesh->get_geometry())
			triangle_count += mesh->get_geometry()->get_indices().size() / 3;
	}
	return triangle_count;
}

Mesh_Conversion Model_Geometry::convert_part(const Node& node, std::size_t part_index, double millimetres_per_unit)
{
	Mesh_Conversion             conversion;
	const std::shared_ptr<Mesh> mesh = part_index < node.get_meshes().size() ? node.get_meshes()[part_index] : nullptr;
	if (!mesh || !mesh->get_geometry())
	{
		conversion.error = "The node has no mesh for the part";
		return conversion;
	}
	try
	{
		conversion =
			Mesh_Converter::convert(get_vertices(*mesh), FLOATS_PER_VERTEX, mesh->get_geometry()->get_indices(), millimetres_per_unit);
	}
	catch (const std::bad_alloc&)
	{
		conversion.error = "There is not enough memory to convert it";
	}
	return conversion;
}
