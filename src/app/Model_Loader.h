/*
 * Model_Loader.h
 * This file defines the Model_Loader class, which opens a model file and adds it to the scene. The Engine reads the file, in any of the
 * formats that it knows, and draws it, and each mesh that it gives, one for each material of the file, becomes a part of the object. The
 * X-ray view makes its own meshes from the ones of the Engine (see Model_Geometry).
 */

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

class Scene_Sync;

// Result of opening a file: the reason of the failure (empty if there was none), and the identifier of the object in the scene (0 after a
// failure)
struct Model_Load
{
	std::string   error;
	std::uint64_t object_id{ 0 };
};

class Model_Loader
{
public:
	// Public Static Methods
	// ---------------------
	// Opens a file and adds its model to the scene, with its centre at the origin, and prints its parts, its triangles, and its size. The
	// path is in UTF-8, and the unit is the length of the one of the file in millimetres. A file does not say what its parts are made of,
	// so all of them start as water, marked as assumed (see Object_Part). A model that can need about 2 GB of memory or more is opened with
	// a warning. The Engine has to be initialised, and the nodes of the scene set (see Scene_Sync::set_node_ids). After a failure the scene
	// is as it was
	static Model_Load load(Scene_Sync& scene_sync, const std::string& path, float millimetres_per_unit);

	// Returns the length in millimetres of a unit, given by its symbol ("mm", "cm", or "m"), or nothing for another text
	static std::optional<float> find_unit(std::string_view symbol);

	// Returns the unit to take for a file when nobody says it, in millimetres: the metre for glTF, as its standard says, and the millimetre
	// for the other formats, which do not say it, because medical models usually have it
	static float get_default_unit(std::string_view path);
};
