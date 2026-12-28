/*
 * Model_Loader.cpp
 * This file implements the Model_Loader class, which opens a model file and adds it to the scene.
 */

#include "Model_Loader.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <new>
#include <set>
#include <system_error>
#include <utility>

#include "Model_Geometry.h"
#include "Scene_Sync.h"
#include "core/Core.h"
#include "core/material/Material.h"
#include "core/material/Material_Library.h"
#include "core/model/Assimp_Model.h"
#include "core/model/mesh/Mesh.h"
#include "scene/Scene.h"

namespace
{
	// The memory that a model needs at the most while it is opened, for each of its triangles: about 500 bytes were measured with OBJ, STL,
	// PLY, and glTF files of 0.5 to 3.6 million triangles, because the Engine keeps three vertices for each of them
	constexpr double BYTES_PER_TRIANGLE{ 500.0 };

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
		if (bytes < Model_Loader::WARNING_BYTES)
			return false;
		std::cerr << "[WARNING::MODEL_LOADER::read] '" << path << "' is a big model: it can need about " << std::round(bytes / 1.0e8) / 10.0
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

	// Gives the materials of a file that was read names that no file has. The library of the Engine keeps them until the program ends, also
	// without the model, and gives a number to a name that it has already: a file that is read again would give "Left (2)" for "Left"
	void free_material_names(const Node& node)
	{
		const Core* engine = Core::get_instance();
		if (!engine || !engine->get_material_library())
			return;
		const std::string   suffix = " #" + std::to_string(engine->get_material_library()->get_materials().size()); // it only grows
		std::set<Material*> materials; // two meshes can share one
		for (const std::shared_ptr<Mesh>& mesh : node.get_meshes()) materials.insert(mesh->get_material().get());
		for (Material* material : materials)
		{
			if (material)
				material->set_name(material->get_name() + suffix);
		}
	}
} // namespace

// Public Static Methods
// ---------------------
Read_Model Model_Loader::read(const std::string& path)
{
	const auto start = std::chrono::steady_clock::now();
	Read_Model model;
	try
	{
		const std::filesystem::path file{ std::u8string{ path.begin(), path.end() } };
		std::error_code             file_error;
		if (!std::filesystem::is_regular_file(file, file_error))
			return { "There is no file '" + path + "'" };

		Scene_Object&       object  = model.object;
		const std::u8string stem    = file.stem().u8string();
		object.name                 = std::string{ stem.begin(), stem.end() };
		object.type                 = Shape_Type::MODEL;
		object.file_path            = path;
		object.millimetres_per_unit = get_default_unit(path);
		object.parts.clear();

		const std::uintmax_t file_size = std::filesystem::file_size(file, file_error);
		const bool           is_big    = !file_error && warn_if_big(path, estimate_triangle_count(path, file_size));

		// the Engine reads the file and uploads it. If it cannot, it prints the reason, and the node has no mesh
		const auto node = std::make_shared<Assimp_Model>(object.name, path);
		if (node->get_meshes().empty())
			return { "'" + path + "' is not a model that the Engine can read, or it has no geometry" };

		for (const std::shared_ptr<Mesh>& mesh : node->get_meshes()) object.parts.push_back(Scene::make_file_part(get_part_name(*mesh)));
		free_material_names(*node);
		model.triangle_count = Model_Geometry::count_triangles(*node);
		if (!is_big) // the size of the file did not tell it (a glTF file can keep its geometry in another one)
			warn_if_big(path, static_cast<double>(model.triangle_count));
		object.bounds = Model_Geometry::compute_bounds(*node);
		model.node    = node;
		model.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		return model;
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

Model_Load Model_Loader::add(Scene_Sync& scene_sync, Read_Model model)
{
	if (!model.error.empty())
		return { model.error };

	const std::string          path          = model.object.file_path;
	const std::size_t          part_count    = model.object.parts.size();
	const std::size_t          assumed_count = Scene::count_assumed_materials(model.object);
	const std::array<float, 3> size          = Scene::get_size(model.object);
	const std::uint64_t        object_id     = scene_sync.add_model(std::move(model.object), model.node);
	if (object_id == 0)
		return { "The scene cannot take the model of '" + path + "': it has no size, or a position that is not a finite number" };

	std::cout << "[SUCCESS::MODEL_LOADER::add] '" << path << "': " << part_count << (part_count == 1 ? " part, " : " parts, ")
			  << model.triangle_count << " triangles, " << size[0] << " by " << size[1] << " by " << size[2] << " cm.";
	if (assumed_count < part_count)
		std::cout << " Parts that start with the material of their name: " << part_count - assumed_count << ".";
	if (assumed_count > 0)
		std::cout << " Parts taken as water, because the file does not say what they are made of: " << assumed_count << ".";
	std::cout << std::endl;
	return { "", object_id };
}

Model_Load Model_Loader::load(Scene_Sync& scene_sync, const std::string& path, float millimetres_per_unit)
{
	Read_Model model                  = read(path);
	model.object.millimetres_per_unit = millimetres_per_unit;
	return add(scene_sync, std::move(model));
}

double Model_Loader::estimate_bytes(const std::string& path)
{
	try
	{
		std::error_code      error;
		const std::uintmax_t file_size = std::filesystem::file_size(std::u8string{ path.begin(), path.end() }, error);
		return error ? 0.0 : estimate_triangle_count(path, file_size) * BYTES_PER_TRIANGLE;
	}
	catch (const std::exception&)
	{ // a path that the system cannot write in its encoding: the reading says it
		return 0.0;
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
	const std::string extension  = get_extension(path);
	const bool        is_gltf    = extension == ".gltf" || extension == ".glb";
	const bool        is_collada = extension == ".dae" || extension == ".zae"; // alone, and in a zip file
	return is_gltf || is_collada ? 1000.0f : 1.0f;
}
