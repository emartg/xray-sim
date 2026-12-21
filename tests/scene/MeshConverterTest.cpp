/*
 * MeshConverterTest.cpp
 * This file is the test of the Mesh_Converter class, which turns the triangles of a model file into a mesh for the X-ray library. It
 * checks the joined vertices, the unit, the empty triangles, the report (the open edges and the enclosed volume, which tell whether the
 * X-ray image of the mesh can be right), and the meshes that are refused. It needs no OpenGL context. It returns an error code if a
 * check fails.
 */

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "scene/Mesh_Converter.h"
#include "scene/Shape_Factory.h"

namespace
{
	int failures{ 0 };

	void check(bool condition, const std::string& description)
	{
		if (!condition)
		{
			std::cerr << "[ERROR::MESH_CONVERTER_TEST::check] " << description << std::endl;
			++failures;
		}
	}

	bool is_near(double value, double expected, double relative_tolerance = 1e-5)
	{
		return std::abs(value - expected) <= relative_tolerance * std::abs(expected);
	}

	// A mesh as a file gives it: the vertices (the position first) and the indices
	struct Source_Mesh
	{
		std::vector<float>         vertices;
		std::size_t                floats_per_vertex{ 3 };
		std::vector<std::uint32_t> indices;
	};

	Mesh_Conversion convert(const Source_Mesh& mesh, double millimetres_per_unit = 1.0)
	{
		return Mesh_Converter::convert(mesh.vertices, mesh.floats_per_vertex, mesh.indices, millimetres_per_unit);
	}

	// The cube of the simulator, with 24 vertices: four for each face
	Source_Mesh make_split_cube(float side)
	{
		Shape_Data shape = Shape_Factory::make_cube(side);
		return { std::move(shape.vertices), Shape_Data::FLOATS_PER_VERTEX, std::move(shape.indices) };
	}

	// A sphere of radius 1 whose vertices are all shared, so that it is closed without joining any
	Source_Mesh make_shared_sphere(std::uint32_t slices, std::uint32_t stacks)
	{
		Source_Mesh sphere;
		sphere.vertices = { 0.0f, 1.0f, 0.0f }; // the north pole
		for (std::uint32_t stack = 1; stack < stacks; ++stack)
			for (std::uint32_t slice = 0; slice < slices; ++slice)
			{
				const double polar   = std::numbers::pi * stack / stacks;
				const double azimuth = 2.0 * std::numbers::pi * slice / slices;
				sphere.vertices.insert(
					sphere.vertices.end(),
					{ static_cast<float>(std::sin(polar) * std::cos(azimuth)),
					  static_cast<float>(std::cos(polar)),
					  static_cast<float>(std::sin(polar) * std::sin(azimuth)) });
			}
		sphere.vertices.insert(sphere.vertices.end(), { 0.0f, -1.0f, 0.0f }); // the south pole

		const std::uint32_t south_pole = 1 + (stacks - 1) * slices;
		const auto          ring_index = [slices](std::uint32_t stack, std::uint32_t slice) {
			return 1 + (stack - 1) * slices + slice % slices;
		};
		for (std::uint32_t slice = 0; slice < slices; ++slice)
		{
			sphere.indices.insert(sphere.indices.end(), { 0, ring_index(1, slice + 1), ring_index(1, slice) });
			for (std::uint32_t stack = 1; stack + 1 < stacks; ++stack)
			{
				const std::uint32_t north_a = ring_index(stack, slice), north_b = ring_index(stack, slice + 1);
				const std::uint32_t south_a = ring_index(stack + 1, slice), south_b = ring_index(stack + 1, slice + 1);
				sphere.indices.insert(sphere.indices.end(), { north_a, north_b, south_a, north_b, south_b, south_a });
			}
			sphere.indices.insert(sphere.indices.end(), { south_pole, ring_index(stacks - 1, slice), ring_index(stacks - 1, slice + 1) });
		}
		return sphere;
	}

	// Gives each triangle three vertices of its own with six floats each, as an STL file gives them (a position and a normal vector)
	Source_Mesh split_vertices(const Source_Mesh& mesh)
	{
		Source_Mesh split;
		split.floats_per_vertex = 6;
		for (std::size_t i = 0; i < mesh.indices.size(); ++i)
		{
			const float* position = &mesh.vertices[mesh.indices[i] * mesh.floats_per_vertex];
			const float  other    = static_cast<float>(i / 3); // a value that differs between triangles, in place of the normal vector
			split.vertices.insert(split.vertices.end(), { position[0], position[1], position[2], other, other, other });
			split.indices.push_back(static_cast<std::uint32_t>(i));
		}
		return split;
	}

	void test_cube()
	{
		// a cube of 6 cm, converted to millimetres
		const Source_Mesh     cube       = make_split_cube(6.0f);
		const Mesh_Conversion conversion = convert(cube, 10.0);
		const Mesh_Report&    report     = conversion.report;
		check(conversion.error.empty(), "cube: it should be converted, not refused: " + conversion.error);
		check(report.source_vertex_count == 24 && report.vertex_count == 8, "cube: its 24 vertices should become 8");
		check(report.triangle_count == 12 && report.empty_triangle_count == 0, "cube: it should keep its 12 triangles");
		check(report.is_closed(), "cube: it should be closed");
		check(is_near(report.volume, 216000.0), "cube: the volume of a cube of 6 cm should be 216000 mm3");
		check(
			conversion.mesh.positions.size() == 24 && conversion.mesh.indices.size() == 36,
			"cube: the sizes of the mesh should be the ones of the report");

		// every corner of every triangle is where it was, in the same order
		bool is_in_place = conversion.mesh.indices.size() == cube.indices.size();
		for (std::size_t i = 0; is_in_place && i < cube.indices.size(); ++i)
			for (std::size_t axis = 0; axis < 3; ++axis)
				if (conversion.mesh.positions[conversion.mesh.indices[i] * 3 + axis] !=
					10.0f * cube.vertices[cube.indices[i] * cube.floats_per_vertex + axis])
					is_in_place = false;
		check(is_in_place, "cube: a corner of a triangle moved");
	}

	void test_sphere()
	{
		// the volume and the number of vertices are the ones of the sphere before its vertices were split
		const Source_Mesh     sphere = make_shared_sphere(48, 24);
		const Mesh_Conversion shared = convert(sphere, 1000.0);
		const Mesh_Conversion joined = convert(split_vertices(sphere), 1000.0);
		check(shared.error.empty() && joined.error.empty(), "sphere: it should be converted, not refused");
		check(shared.report.vertex_count == sphere.vertices.size() / 3, "sphere: no vertex should be joined or lost when all are shared");
		check(joined.report.source_vertex_count == sphere.indices.size(), "sphere: the split one should have three vertices per triangle");
		check(joined.report.vertex_count == shared.report.vertex_count, "sphere: joining should give the shared vertices back");
		check(shared.report.is_closed() && joined.report.is_closed(), "sphere: it should be closed");
		check(
			is_near(joined.report.volume, 1e9 * Shape_Factory::compute_signed_volume(sphere.vertices, 3, sphere.indices)),
			"sphere: its volume should be kept");
		check(
			joined.report.volume > 0.98e9 * 4.0 / 3.0 * std::numbers::pi && joined.report.volume < 1e9 * 4.0 / 3.0 * std::numbers::pi,
			"sphere: the volume should be a little below 4/3 pi r3 (an inscribed polyhedron)");
	}

	void test_open_and_inverted()
	{
		// without the two triangles of a face, the four edges of the face are open (its diagonal is gone with them)
		Source_Mesh open_cube = make_split_cube(2.0f);
		open_cube.indices.resize(open_cube.indices.size() - 6);
		const Mesh_Conversion open = convert(open_cube);
		check(open.error.empty() && open.report.open_edge_count == 4 && !open.report.is_closed(), "open cube: it should have 4 open edges");

		// inside out: still closed, with a negative volume
		Source_Mesh inverted_cube = make_split_cube(2.0f);
		for (std::size_t i = 0; i < inverted_cube.indices.size(); i += 3) std::swap(inverted_cube.indices[i], inverted_cube.indices[i + 1]);
		const Mesh_Conversion inverted = convert(inverted_cube);
		check(
			inverted.report.is_closed() && is_near(inverted.report.volume, -8.0),
			"inverted cube: it should be closed, with a volume of -8");

		// one triangle that faces the other way: its three edges do not match the ones of its neighbours
		Source_Mesh flipped_cube = make_split_cube(2.0f);
		std::swap(flipped_cube.indices[0], flipped_cube.indices[1]);
		check(convert(flipped_cube).report.open_edge_count == 3, "flipped triangle: its 3 edges should count as open");

		// two cubes that touch along an edge: four triangles share it, and the surface is closed
		Source_Mesh         two_cubes    = make_split_cube(1.0f);
		const Source_Mesh   second_cube  = make_split_cube(1.0f);
		const std::uint32_t first_vertex = static_cast<std::uint32_t>(two_cubes.vertices.size() / two_cubes.floats_per_vertex);
		for (std::size_t i = 0; i < second_cube.vertices.size(); ++i)
			two_cubes.vertices.push_back(
				second_cube.vertices[i] + (i % second_cube.floats_per_vertex < 2 ? 1.0f : 0.0f)); // moved in x and y
		for (const std::uint32_t index : second_cube.indices) two_cubes.indices.push_back(first_vertex + index);
		const Mesh_Conversion touching = convert(two_cubes);
		check(
			touching.report.vertex_count == 14 && touching.report.is_closed() && is_near(touching.report.volume, 2.0),
			"two cubes that share an edge: they should have 14 vertices, no open edge, and a volume of 2");
	}

	void test_shifted_triangles()
	{
		// a line (two indices) before the triangles and a point (one index) after them: the number of indices is still a multiple of
		// three, so the mesh is not refused, but every triangle takes a corner of the next one, and the open edges show it
		Source_Mesh shifted_cube = make_split_cube(2.0f);
		shifted_cube.indices.insert(shifted_cube.indices.begin(), { 0, 1 });
		shifted_cube.indices.push_back(2);
		const Mesh_Conversion shifted = convert(shifted_cube);
		check(shifted.error.empty() && shifted.report.open_edge_count > 0, "shifted triangles: they should show as open edges");
	}

	void test_joined_positions()
	{
		// a tetrahedron whose corner at the origin is written with 0.0 in some triangles and with -0.0 in the others
		const Source_Mesh signed_zeros{
			{ 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, -0.0f, 0.0f, 0.0f, 0.0f, 0.0f, -0.0f },
			3,
			{ 0, 2, 1, 4, 1, 3, 5, 3, 2, 1, 2, 3 }
		};
		const Mesh_Conversion zeros = convert(signed_zeros);
		check(
			zeros.report.vertex_count == 4 && zeros.report.is_closed() && is_near(zeros.report.volume, 1.0 / 6.0),
			"signed zeros: 0.0 and -0.0 should be the same position");

		// two positions that differ by the smallest normal float are not joined: the join is exact
		Source_Mesh with_gap      = signed_zeros;
		with_gap.vertices[4 * 3]  = std::numeric_limits<float>::min();
		const Mesh_Conversion gap = convert(with_gap);
		check(gap.report.vertex_count == 5 && !gap.report.is_closed(), "gap: two different positions should not be joined, however close");

		// a vertex that no triangle uses is left out, whatever it holds
		Source_Mesh with_unused = signed_zeros;
		with_unused.vertices.insert(with_unused.vertices.end(), { std::numeric_limits<float>::quiet_NaN(), 1e30f, 0.0f });
		const Mesh_Conversion unused = convert(with_unused);
		check(
			unused.error.empty() && unused.report.source_vertex_count == 7 && unused.report.vertex_count == 4,
			"unused vertex: it should be left out");
	}

	void test_empty_triangles()
	{
		// an empty triangle (two corners at the same place, here two copies of a corner of the cube) is dropped, and the cube is closed
		Source_Mesh        cube  = make_split_cube(2.0f);
		const auto         extra = static_cast<std::uint32_t>(cube.vertices.size() / cube.floats_per_vertex);
		std::vector<float> copy(cube.vertices.begin(), cube.vertices.begin() + static_cast<std::ptrdiff_t>(cube.floats_per_vertex));
		cube.vertices.insert(cube.vertices.end(), copy.begin(), copy.end());
		cube.indices.insert(cube.indices.begin(), { 0, extra, 1 });
		const Mesh_Conversion dropped = convert(cube);
		check(
			dropped.report.empty_triangle_count == 1 && dropped.report.triangle_count == 12 && dropped.report.vertex_count == 8 &&
				dropped.report.is_closed(),
			"empty triangle: it should be dropped, and the cube should stay closed");

		// a triangle with its three corners on a line has no area either, but it closes the surface: the edge 1-2 of this tetrahedron has
		// a point in its middle (4) on one side only
		const Source_Mesh     sliver{ { 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.5f, 0.5f, 0.0f },
									  3,
									  { 0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 4, 3, 4, 2, 3, 1, 2, 4 } };
		const Mesh_Conversion kept = convert(sliver);
		check(
			kept.report.triangle_count == 6 && kept.report.is_closed() && is_near(kept.report.volume, 1.0 / 6.0),
			"triangle on a line: it should be kept, because its neighbours would have open edges without it");
	}

	void check_refused(const Mesh_Conversion& conversion, const std::string& expected_text, const std::string& name)
	{
		check(conversion.error.find(expected_text) != std::string::npos, name + ": it should be refused, saying '" + expected_text + "'");
		check(
			conversion.mesh.positions.empty() && conversion.mesh.indices.empty() && conversion.report.triangle_count == 0 &&
				conversion.report.empty_triangle_count == 0,
			name + ": a refused mesh should give no mesh and no report");
	}

	void test_refused()
	{
		constexpr float   NOT_A_NUMBER{ std::numeric_limits<float>::quiet_NaN() }, INFINITE{ std::numeric_limits<float>::infinity() };
		const Source_Mesh cube = make_split_cube(2.0f);

		Source_Mesh mesh    = cube;
		mesh.indices.back() = 24;
		check_refused(convert(mesh), "index outside", "index out of range");

		for (const float value : { NOT_A_NUMBER, INFINITE, -INFINITE })
		{
			mesh                                       = cube;
			mesh.vertices[23 * cube.floats_per_vertex] = value; // the last vertex, after good triangles
			check_refused(convert(mesh), "not a number or is too large", "position " + std::to_string(value));
		}
		mesh                                       = cube;
		mesh.vertices[23 * cube.floats_per_vertex] = 1e36f;
		check(convert(mesh).error.empty(), "large position: it fits in a float in its own unit");
		check_refused(convert(mesh, 1000.0), "not a number or is too large", "position too large in millimetres");

		// one index too many, and one too few
		mesh = cube;
		mesh.indices.push_back(0);
		check_refused(convert(mesh), "groups of three", "37 indices");
		mesh = cube;
		mesh.indices.pop_back();
		check_refused(convert(mesh), "groups of three", "35 indices");

		mesh = cube;
		mesh.vertices.pop_back();
		check_refused(convert(mesh), "whole groups", "incomplete vertex");
		mesh = cube;
		for (const std::size_t floats_per_vertex : { std::size_t{ 0 }, std::size_t{ 2 } })
		{
			mesh.floats_per_vertex = floats_per_vertex;
			check_refused(convert(mesh), "whole groups", "vertices of " + std::to_string(floats_per_vertex) + " floats");
		}

		for (const double unit : { 0.0, -1.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity() })
			check_refused(convert(cube, unit), "unit", "unit " + std::to_string(unit));

		check_refused(convert(Source_Mesh{}), "no triangles", "nothing");
		mesh         = cube;
		mesh.indices = { 0, 0, 1, 2, 3, 3 };
		check_refused(convert(mesh), "no triangles", "only empty triangles");
	}
} // namespace

int main()
{
	test_cube();
	test_sphere();
	test_open_and_inverted();
	test_shifted_triangles();
	test_joined_positions();
	test_empty_triangles();
	test_refused();

	if (failures > 0)
	{
		std::cerr << "[ERROR::MESH_CONVERTER_TEST::main] " << failures << " check(s) failed" << std::endl;
		return 1;
	}

	std::cout << "[SUCCESS::MESH_CONVERTER_TEST::main] All the checks of the mesh conversion passed" << std::endl;
	return 0;
}
