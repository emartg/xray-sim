/*
 * Mesh_Converter.cpp
 * This file implements the Mesh_Converter class, which turns the triangles of a mesh into a mesh for the X-ray library.
 */

#include "scene/Mesh_Converter.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "scene/Shape_Factory.h"

namespace
{
	using Position = std::array<float, 3>;

	// Hash of a position, from the bits of its coordinates. The positions of a mesh often differ only in a few bits (e.g., the points
	// of a grid), so the bits are mixed well: a table with a power of two of buckets only looks at the lowest ones
	struct Position_Hash
	{
		std::size_t operator()(const Position& position) const
		{
			std::uint64_t hash{ 0 };
			for (const float coordinate : position)
			{
				hash = (hash ^ std::bit_cast<std::uint32_t>(coordinate)) * 0x9E3779B97F4A7C15ull;
				hash ^= hash >> 32;
			}
			return static_cast<std::size_t>(hash);
		}
	};

	// Reads the position of a vertex and converts it to millimetres. Returns false if it is not a number or does not fit in a float
	bool read_position(const float* vertex, double millimetres_per_unit, Position& position)
	{
		for (std::size_t axis = 0; axis < position.size(); ++axis)
		{
			const double value = vertex[axis] * millimetres_per_unit;
			if (!(std::abs(value) <= std::numeric_limits<float>::max())) // also false for a value that is not a number
				return false;
			position[axis] = static_cast<float>(value) + 0.0f; // the sum turns -0.0 into 0.0, which has other bits and another hash
		}
		return true;
	}

	// Returns the number of edges that are not used as many times in one direction as in the other. Every edge is stored with its
	// vertex of the lowest index, so that only the few edges of each vertex have to be sorted, not the ones of the whole mesh
	std::size_t count_open_edges(const std::vector<std::uint32_t>& indices, std::size_t vertex_count)
	{
		const auto for_each_edge = [&indices](auto&& action) {
			for (std::size_t i = 0; i < indices.size(); i += 3)
				for (std::size_t corner = 0; corner < 3; ++corner) action(indices[i + corner], indices[i + (corner + 1) % 3]);
		};

		// the place of the edges of each vertex: from first_edge[v] to first_edge[v + 1]
		std::vector<std::size_t> first_edge(vertex_count + 1, 0);
		for_each_edge(
			[&first_edge](std::uint32_t from, std::uint32_t to) { ++first_edge[static_cast<std::size_t>(std::min(from, to)) + 1]; });
		for (std::size_t v = 0; v < vertex_count; ++v) first_edge[v + 1] += first_edge[v];

		// an edge is its other vertex, with the direction in the lowest bit, so that the uses of an edge are together once sorted
		std::vector<std::uint64_t> edges(indices.size());
		std::vector<std::size_t>   next_edge(first_edge.begin(), first_edge.end() - 1);
		for_each_edge([&edges, &next_edge](std::uint32_t from, std::uint32_t to) {
			edges[next_edge[std::min(from, to)]++] = (static_cast<std::uint64_t>(std::max(from, to)) << 1) | (from < to ? 1u : 0u);
		});

		std::size_t open_edge_count{ 0 };
		for (std::size_t v = 0; v < vertex_count; ++v)
		{
			const std::size_t end = first_edge[v + 1];
			std::sort(edges.begin() + first_edge[v], edges.begin() + end);
			for (std::size_t i = first_edge[v]; i < end;)
			{
				const std::uint64_t other_vertex = edges[i] >> 1;
				std::ptrdiff_t      balance{ 0 };
				for (; i < end && edges[i] >> 1 == other_vertex; ++i) balance += (edges[i] & 1u) != 0 ? 1 : -1;
				if (balance != 0)
					++open_edge_count;
			}
		}
		return open_edge_count;
	}

	Mesh_Conversion make_failure(std::string error)
	{
		Mesh_Conversion conversion;
		conversion.error = std::move(error);
		return conversion;
	}
} // namespace

// Public Static Methods
// ---------------------
Mesh_Conversion Mesh_Converter::convert(
	std::span<const float>         vertices,
	std::size_t                    floats_per_vertex,
	std::span<const std::uint32_t> indices,
	double                         millimetres_per_unit)
{
	// a comparison with a value that is not a number is false, so the negation refuses it too
	if (!(millimetres_per_unit > 0.0 && millimetres_per_unit <= std::numeric_limits<double>::max()))
		return make_failure("The unit of the mesh is not a positive number of millimetres");
	if (floats_per_vertex < 3 || vertices.size() % floats_per_vertex != 0)
		return make_failure("The vertices of the mesh are not in whole groups of at least three floats");
	if (indices.size() % 3 != 0)
		return make_failure("The indices of the mesh are not in groups of three");

	const std::size_t source_vertex_count = vertices.size() / floats_per_vertex;

	Mesh_Conversion             conversion;
	std::vector<float>&         positions = conversion.mesh.positions;
	std::vector<std::uint32_t>& triangles = conversion.mesh.indices;

	// a closed surface has about half as many vertices as triangles (any other mesh only makes the table grow)
	const std::size_t expected_vertex_count = std::min(source_vertex_count, indices.size() / 6 + 2);
	positions.reserve(expected_vertex_count * 3);
	triangles.reserve(indices.size());

	// the vertices are taken in the order of the triangles, so that one that no triangle uses, or only an empty one, is left out
	constexpr std::uint32_t                                    NOT_JOINED{ std::numeric_limits<std::uint32_t>::max() };
	std::vector<std::uint32_t>                                 joined_index(source_vertex_count, NOT_JOINED);
	std::unordered_map<Position, std::uint32_t, Position_Hash> index_of_position;
	index_of_position.reserve(expected_vertex_count);

	for (std::size_t i = 0; i < indices.size(); i += 3)
	{
		std::array<Position, 3> corners;
		for (std::size_t corner = 0; corner < 3; ++corner)
		{
			const std::size_t index = indices[i + corner];
			if (index >= source_vertex_count)
				return make_failure("The mesh has an index outside of its vertices");
			if (!read_position(&vertices[index * floats_per_vertex], millimetres_per_unit, corners[corner]))
				return make_failure("The mesh has a position that is not a number or is too large");
		}

		// a triangle with two equal corners has no area. A triangle whose corners are on a line has none either, but it stays: it
		// adds nothing to the image, and its neighbours would have an open edge without it
		if (corners[0] == corners[1] || corners[1] == corners[2] || corners[2] == corners[0])
		{
			++conversion.report.empty_triangle_count;
			continue;
		}

		for (std::size_t corner = 0; corner < 3; ++corner)
		{
			std::uint32_t& joined = joined_index[indices[i + corner]];
			if (joined == NOT_JOINED)
			{
				const auto [entry, is_new] =
					index_of_position.try_emplace(corners[corner], static_cast<std::uint32_t>(index_of_position.size()));
				if (is_new)
					positions.insert(positions.end(), corners[corner].begin(), corners[corner].end());
				joined = entry->second;
			}
			triangles.push_back(joined);
		}
	}
	if (triangles.empty())
		return make_failure("The mesh has no triangles, or only empty ones");

	Mesh_Report& report        = conversion.report;
	report.source_vertex_count = source_vertex_count;
	report.vertex_count        = positions.size() / 3;
	report.triangle_count      = triangles.size() / 3;
	report.open_edge_count     = count_open_edges(triangles, report.vertex_count);
	report.volume              = Shape_Factory::compute_signed_volume(positions, 3, triangles);
	return conversion;
}
