/*
 * Mesh_Converter.h
 * This file defines the Mesh_Converter class, which turns the triangles of a mesh, as a model file gives them, into a mesh for the
 * X-ray library, and the Mesh_Report struct, which says what the conversion found. The vertices with the same position are joined:
 * the drawing needs a copy of a vertex for each normal vector and texture coordinate, and the X-ray library only needs its position.
 * An X-ray image is right only for a closed surface whose triangles face outwards, so the report counts the open edges and
 * gives the enclosed volume. It has no dependency on OpenGL, on the Engine, or on the X-ray library.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

#include "xray/Xray_Types.h"

struct Mesh_Report
{
	std::size_t source_vertex_count{ 0 };  // the vertices that were given
	std::size_t vertex_count{ 0 };         // the vertices of the converted mesh, after joining the ones with the same position
	std::size_t triangle_count{ 0 };       // the triangles of the converted mesh
	std::size_t empty_triangle_count{ 0 }; // the triangles that were dropped because two of their corners have the same position

	// The edges that the triangles do not use as many times in one direction as in the other: the border of a hole, or the edges of
	// a triangle that faces the other way than its neighbours. With none, every ray that enters the surface also leaves it
	std::size_t open_edge_count{ 0 };

	// The signed volume that the triangles enclose, in cubic millimetres. It only has a meaning for a closed surface, and then a
	// negative volume says that the surface is inside out
	double volume{ 0.0 };

	bool is_closed() const { return open_edge_count == 0; }
};

// Result of a conversion: the reason of the failure (empty if there was none), and the mesh and its report (empty after a failure)
struct Mesh_Conversion
{
	std::string error;
	Xray_Mesh   mesh; // in millimetres, with the default name and material, which are the caller's to set
	Mesh_Report report;
};

class Mesh_Converter
{
public:
	// Public Static Methods
	// ---------------------
	// Converts a mesh. The vertices are stored with the given number of floats each (the position comes first), the indices are three
	// per triangle, and the last value is the length of the unit of the positions in millimetres (e.g., 1000 for a file in metres).
	// It refuses, with an error, a unit that is not a positive number, vertices or indices that are not in whole groups, an index
	// outside of the vertices, a position that is not a number or does not fit in a float, and a mesh without a triangle
	static Mesh_Conversion convert(
		std::span<const float>         vertices,
		std::size_t                    floats_per_vertex,
		std::span<const std::uint32_t> indices,
		double                         millimetres_per_unit);
};
