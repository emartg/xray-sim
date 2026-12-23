/*
 * Model_Loader.cpp
 * This file implements the Model_Loader class, which opens a model file and adds it to the scene.
 */

#include "Model_Loader.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <new>
#include <system_error>
#include <utility>

#include "Model_Geometry.h"
#include "Scene_Sync.h"
#include "core/material/Material.h"
#include "core/model/Assimp_Model.h"
#include "core/model/mesh/Mesh.h"
#include "scene/Scene.h"
#include "scene/Scene_Material_Table.h"

namespace
{
	// The memory that a model needs at the most while it is opened, for each of its triangles: about 500 bytes were measured with OBJ, STL,
	// PLY, and glTF files of 0.5 to 3.6 million triangles, because the Engine keeps three vertices for each of them. From 2 GB (4 million
	// triangles) a warning says it, and the file is opened all the same
	constexpr double BYTES_PER_TRIANGLE{ 500.0 };
	constexpr double WARNING_BYTES{ 2.0e9 };

	// Returns the extension of a path, in lowercase and with its dot (empty if it has none)
	std::string get_extension(std::string_view path)
	{
		std::string extension{ path.substr(std::min(path.rfind('.'), path.size())) };
		std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char character) {
			return static_cast<char>(std::tolower(character));
		});
		return extension;
	}

	// Returns the triangles that a file can have at the most, from its size: a triangle takes 50 bytes in a binary STL file, about 19 in a
	// binary PLY or glTF one, and about 36 in an OBJ one without normals, which is also taken for the other formats
	double estimate_triangle_count(const std::string& path, std::uintmax_t file_size)
	{
		const std::string extension = get_extension(path);
		const double      bytes     = extension == ".stl" ? 50.0 : (extension == ".ply" || extension == ".glb" ? 19.0 : 36.0);
		return static_cast<double>(file_size) / bytes;
	}

	// Warns about a model that needs much memory, given its triangles. Returns true if it does
	bool warn_if_big(const std::string& path, double triangle_count)
	{
		const double bytes = triangle_count * BYTES_PER_TRIANGLE;
		if (bytes < WARNING_BYTES)
			return false;
		std::cerr << "[WARNING::MODEL_LOADER::load] '" << path << "' is a big model: it can need about " << std::round(bytes / 1.0e8) / 10.0
				  << " GB of memory, and the window does not answer while it is opened" << std::endl;
		return true;
	}

	// Returns the name of a part: the one of the material of its mesh, which the Engine writes as "<file>: <material>"
	std::string get_part_name(const Mesh& mesh)
	{
		const std::string name      = mesh.get_material() ? mesh.get_material()->get_name() : "";
		const std::size_t separator = name.find(": ");
		return separator == std::string::npos ? name : name.substr(separator + 2);
	}
} // namespace

// Public Static Methods
// ---------------------
Model_Load Model_Loader::load(Scene_Sync& scene_sync, const std::string& path, float millimetres_per_unit)
{
	try
	{
		const std::filesystem::path file{ std::u8string{ path.begin(), path.end() } };
		std::error_code             file_error;
		if (!std::filesystem::is_regular_file(file, file_error))
			return { "There is no file '" + path + "'" };

		Scene_Object        object;
		const std::u8string stem    = file.stem().u8string();
		object.name                 = std::string{ stem.begin(), stem.end() };
		object.type                 = Shape_Type::MODEL;
		object.file_path            = path;
		object.millimetres_per_unit = millimetres_per_unit;
		object.parts.clear();

		const std::uintmax_t file_size = std::filesystem::file_size(file, file_error);
		const bool           is_big    = !file_error && warn_if_big(path, estimate_triangle_count(path, file_size));

		// the Engine reads the file and uploads it. If it cannot, it prints the reason, and the node has no mesh
		const auto node = std::make_shared<Assimp_Model>(object.name, path);
		if (node->get_meshes().empty())
			return { "'" + path + "' is not a model that the Engine can read, or it has no geometry" };

		const std::size_t water = Scene_Material_Table::find("Water");
		std::size_t       triangle_count{ 0 };
		for (const std::shared_ptr<Mesh>& mesh : node->get_meshes())
		{
			object.parts.push_back({ get_part_name(*mesh), water, true });
			triangle_count += mesh->get_geometry()->get_indices().size() / 3;
		}
		if (!is_big) // the size of the file did not tell it (a glTF file can keep its geometry in another one)
			warn_if_big(path, static_cast<double>(triangle_count));
		object.bounds = Model_Geometry::compute_bounds(*node);

		const std::size_t          part_count = object.parts.size();
		const std::array<float, 3> half_size  = object.bounds.half_size;
		const float centimetres       = 2.0f * object.millimetres_per_unit / Scene::MILLIMETRES_PER_UNIT; // for each unit of half the size
		const std::uint64_t object_id = scene_sync.add_model(std::move(object), node);
		if (object_id == 0)
			return { "The scene cannot take the model of '" + path + "': it has no size, or a position that is not a finite number" };

		std::cout << "[SUCCESS::MODEL_LOADER::load] '" << path << "': " << part_count << (part_count == 1 ? " part, " : " parts, ")
				  << triangle_count << " triangles, " << half_size[0] * centimetres << " by " << half_size[1] * centimetres << " by "
				  << half_size[2] * centimetres << " cm. The file does not say what the parts are made of: they are taken as water"
				  << std::endl;
		return { "", object_id };
	}
	catch (const std::bad_alloc&)
	{
		return { "There is not enough memory for the model of '" + path + "'" };
	}
	catch (const std::exception& exception)
	{ // for example, a path that the system cannot write in its encoding
		return { "The file '" + path + "' cannot be opened: " + exception.what() };
	}
}

std::optional<float> Model_Loader::find_unit(std::string_view symbol)
{
	if (symbol == "mm")
		return 1.0f;
	if (symbol == "cm")
		return 10.0f;
	if (symbol == "m")
		return 1000.0f;
	return std::nullopt;
}

float Model_Loader::get_default_unit(std::string_view path)
{
	const std::string extension = get_extension(path);
	return extension == ".gltf" || extension == ".glb" ? 1000.0f : 1.0f;
}
