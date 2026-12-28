/*
 * Model_Loader.h
 * This file defines the Model_Loader class, which opens a model file and adds it to the scene. The Engine reads the file, in any of the
 * formats that it knows, and draws it, and each mesh that it gives, one for each material of the file, becomes a part of the object. The
 * X-ray view makes its own meshes from the ones of the Engine (see Model_Geometry).
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "scene/Scene.h"

class Node;
class Scene_Sync;

// A model that was read from its file and is not in a scene yet: the reason of the failure (empty if there was none), the node of the
// Engine that has its geometry, the object that describes it, whose unit can be changed until it is added, and what was read
struct Read_Model
{
	std::string           error;
	std::shared_ptr<Node> node;
	Scene_Object          object;
	std::size_t           triangle_count{ 0 };
	double                seconds{ 0.0 }; // the time that it took
};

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
	// Public Constants
	// ----------------
	// From this memory on (4 million triangles), a model is a big one, which is opened with a warning
	static constexpr double WARNING_BYTES{ 2.0e9 };

	// Public Static Methods
	// ---------------------
	// Reads a file, given by its path in UTF-8. The object gets the unit of the format (see get_default_unit). The names of the parts are
	// the ones of the materials of the file, whatever files were read before. A part with the name of a material of the simulator starts
	// with it, and the others as water, marked as assumed (see Scene::make_file_part). A big model is read with a warning. The Engine has
	// to be initialised
	static Read_Model read(const std::string& path);

	// Adds a model that was read to the scene, with its centre at the origin, and prints its parts, its triangles, and its size. The nodes
	// of the scene have to be set (see Scene_Sync::set_node_ids). After a failure the scene is as it was
	static Model_Load add(Scene_Sync& scene_sync, Read_Model model);

	// Reads a file and adds its model to the scene. The unit is the length of the one of the file in millimetres
	static Model_Load load(Scene_Sync& scene_sync, const std::string& path, float millimetres_per_unit);

	// Returns the memory that a file can need while it is read, in bytes, estimated from its size (0 if there is no such file)
	static double estimate_bytes(const std::string& path);

	// Returns the length in millimetres of a unit, given by its symbol ("mm", "cm", or "m"), or nothing for another text
	static std::optional<float> find_unit(std::string_view symbol);

	// Returns the unit to take for a file when nobody says it, in millimetres: the metre for glTF, as its standard says, and for Collada
	// (.dae, and .zae in a zip file), because Assimp applies the unit of the file and gives its geometry in metres; and the millimetre for
	// the other formats, because medical models usually have it
	static float get_default_unit(std::string_view path);
};
