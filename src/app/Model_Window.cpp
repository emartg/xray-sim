/*
 * Model_Window.cpp
 * This file implements the Model_Window class, which opens a model file from the window of the simulator.
 */

#include "Model_Window.h"

#include <array>
#include <cstddef>
#include <optional>
#include <utility>

#define GLFW_INCLUDE_NONE // the Engine loads OpenGL
#include <GLFW/glfw3.h>
#include <ImGuiFileDialog.h>
#include <imgui.h>

#include "Scene_Sync.h"
#include "core/Core.h"
#include "core/managers/Selection_Manager.h"
#include "scene/Scene.h"

namespace
{
	// The frames that say what the window is doing before the work starts: ImGui does not show a new window in its first frame, and the
	// last of them is on the screen when the next one starts
	constexpr int FRAMES_BEFORE_WORK{ 3 };

	// The frames that a new stage asks for: the ones above, the one of the work, and the ones that close the window
	constexpr int FRAMES_OF_A_STAGE{ FRAMES_BEFORE_WORK + 3 };

	constexpr float TEXT_WIDTH{ 460.0f };                            // of the window, where its texts wrap
	constexpr float DIALOG_WIDTH{ 860.0f }, DIALOG_HEIGHT{ 520.0f }; // of the file dialog

	// The formats of the Engine's own file dialog, and every file, because the Engine can read others too
	constexpr const char* FILE_FILTERS{ "Models{.obj,.stl,.ply,.gltf,.glb,.fbx,.dae,.3ds,.blend},.*" };

	// Returns the name of a file, without its folder
	std::string get_file_name(const std::string& path)
	{
		return path.substr(path.find_last_of("/\\") + 1); // the whole path if it has no folder
	}
} // namespace

// Constructors
// ------------
Model_Window::Model_Window(Scene& scene, Scene_Sync& scene_sync) : scene{ scene }, scene_sync{ scene_sync } {}

// Public Methods
// --------------
void Model_Window::draw()
{
	draw_file_dialog();

	if (stage != Stage::IDLE && !ImGui::IsPopupOpen(WINDOW_NAME))
		ImGui::OpenPopup(WINDOW_NAME);
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2{ 0.5f, 0.5f });
	if (ImGui::BeginPopupModal(WINDOW_NAME, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (stage == Stage::IDLE)
			ImGui::CloseCurrentPopup();
		else
			draw_contents();
		ImGui::EndPopup();
	}
	handle_keys();

	if ((stage == Stage::READING || stage == Stage::ADDING) && ++stage_frames > FRAMES_BEFORE_WORK)
	{
		if (stage == Stage::READING)
			read_file();
		else
			add_model();
	}

	// the Engine draws a few frames after each event and then waits for the next one: without an event of its own, the window would stop
	// before the work, or before it shows the result, until the user moves the mouse
	if (frames_to_ask > 0)
	{
		--frames_to_ask;
		glfwPostEmptyEvent();
	}
}

void Model_Window::open_file_dialog()
{
	IGFD::FileDialogConfig config;
	config.path              = folder;
	config.countSelectionMax = 1;
	config.flags             = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DisableCreateDirectoryButton |
		ImGuiFileDialogFlags_DontShowHiddenFiles | ImGuiFileDialogFlags_CaseInsensitiveExtentionFiltering;
#ifdef _WIN32
	config.flags |= ImGuiFileDialogFlags_ShowDevicesButton; // to go to another drive
#endif
	ImGuiFileDialog::Instance()->OpenDialog(DIALOG_KEY, "Open a Model", FILE_FILTERS, config);
}

void Model_Window::choose_file(const std::string& chosen_path)
{
	path   = chosen_path;
	folder = path.substr(0, path.size() - get_file_name(path).size());
	if (folder.empty())
		folder = ".";
	model        = Read_Model{};
	needed_bytes = Model_Loader::estimate_bytes(path);
	set_stage(needed_bytes >= Model_Loader::WARNING_BYTES ? Stage::BIG_FILE : Stage::READING);
}

void Model_Window::start_reading()
{
	if (stage == Stage::BIG_FILE)
		set_stage(Stage::READING);
}

void Model_Window::start_adding()
{
	if (stage == Stage::READ)
		set_stage(Stage::ADDING);
}

void Model_Window::cancel()
{
	model = Read_Model{};
	set_stage(Stage::IDLE);
}

// Private Methods
// ---------------
void Model_Window::set_stage(Stage new_stage)
{
	stage         = new_stage;
	stage_frames  = 0;
	frames_to_ask = FRAMES_OF_A_STAGE;
	if (stage != Stage::FAILED)
		error.clear();
}

void Model_Window::draw_file_dialog()
{
	ImGui::SetNextWindowSize(ImVec2{ DIALOG_WIDTH, DIALOG_HEIGHT }, ImGuiCond_Appearing);
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2{ 0.5f, 0.5f });
	if (!ImGuiFileDialog::Instance()->Display(DIALOG_KEY))
		return;

	const bool        is_chosen = ImGuiFileDialog::Instance()->IsOk();
	const std::string chosen    = ImGuiFileDialog::Instance()->GetFilePathName(IGFD_ResultMode_KeepInputFile); // no extension is added
	ImGuiFileDialog::Instance()->Close();
	if (is_chosen)
		choose_file(chosen);
}

void Model_Window::handle_keys()
{
	const bool is_dialog_open = ImGuiFileDialog::Instance()->IsOpened(DIALOG_KEY);
	if (stage == Stage::IDLE && !is_dialog_open)
		return;

	// the Engine leaves the keys to the GUI only while a text field takes them: otherwise Escape, which leaves a dialog, would close the
	// program, and Delete would delete the selected object behind it. ImGui sets the flag again at the start of the next frame
	ImGui::GetIO().WantTextInput = true;

	if (!ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsAnyItemActive()) // a text field takes the key for itself
		return;
	if (is_dialog_open)
		ImGuiFileDialog::Instance()->Close();
	else if (stage != Stage::READING && stage != Stage::ADDING)
		cancel();
}

void Model_Window::draw_contents()
{
	const std::string name = get_file_name(path);
	ImGui::PushTextWrapPos(TEXT_WIDTH);
	switch (stage)
	{
		case Stage::BIG_FILE:
			ImGui::TextWrapped(
				"'%s' is a big model: it can need about %.1f GB of memory while it is read, besides what the scene needs. The window does "
				"not answer meanwhile.",
				name.c_str(),
				needed_bytes / 1.0e9);
			if (ImGui::Button("Open it"))
				start_reading();
			ImGui::SameLine();
			if (ImGui::Button("Cancel"))
				cancel();
			break;
		case Stage::READING:
			ImGui::TextWrapped("Loading '%s'...", name.c_str());
			ImGui::TextWrapped("The window does not answer until the file is read.");
			break;
		case Stage::READ: draw_read_model(); break;
		case Stage::ADDING:
			ImGui::TextWrapped("Adding '%s' to the scene...", name.c_str());
			ImGui::TextWrapped("The window does not answer until the model is in the scene.");
			break;
		case Stage::FAILED:
			ImGui::TextWrapped("The model was not opened, and the scene is as it was.");
			ImGui::TextWrapped("%s", error.c_str());
			if (ImGui::Button("Close"))
				cancel();
			break;
		case Stage::IDLE: break;
	}
	ImGui::PopTextWrapPos();
}

void Model_Window::draw_read_model()
{
	const std::size_t part_count = model.object.parts.size();
	ImGui::TextWrapped("%s", get_file_name(path).c_str());
	ImGui::TextWrapped(
		"%zu %s, %zu triangles, read in %.1f s",
		part_count,
		part_count == 1 ? "part" : "parts",
		model.triangle_count,
		model.seconds);
	ImGui::Separator();

	// most formats do not say their unit, so the size in centimetres is what tells the user if it is the right one
	constexpr std::array<std::pair<const char*, float>, 3> UNITS{
		{ { "Millimetres", 1.0f }, { "Centimetres", 10.0f }, { "Metres", 1000.0f } }
	};
	ImGui::TextUnformatted("Unit of the file:");
	for (const auto& [label, millimetres] : UNITS)
	{
		ImGui::SameLine();
		if (ImGui::RadioButton(label, model.object.millimetres_per_unit == millimetres))
			set_unit(millimetres);
	}
	const std::array<float, 3> size = Scene::get_size(model.object);
	ImGui::TextWrapped("Size with this unit: %.4g by %.4g by %.4g cm", size[0], size[1], size[2]);
	ImGui::Separator();

	const std::size_t assumed_count = Scene::count_assumed_materials(model.object);
	if (assumed_count == part_count)
		ImGui::TextWrapped(
			"The file does not say what the model is made of, so it starts as water. The Scene window gives each part another material.");
	else if (assumed_count == 0)
		ImGui::TextWrapped("Every part has the name of a material of the simulator, and starts with it.");
	else
		ImGui::TextWrapped(
			"Parts that start with the material of their name: %zu of %zu. The file does not say what the others are made of, so they "
			"start as water. The Scene window gives each part another material.",
			part_count - assumed_count,
			part_count);
	ImGui::Checkbox("Keep the current objects", &are_objects_kept);
	ImGui::SetItemTooltip(
		"Off: the model takes the place of the objects of the scene.\nOn: the model is added at the origin, beside them.");

	if (ImGui::Button("Add to the scene"))
		start_adding();
	ImGui::SameLine();
	if (ImGui::Button("Cancel"))
		cancel();
}

void Model_Window::read_file()
{
	model = Model_Loader::read(path);
	set_stage(model.error.empty() ? Stage::READ : Stage::FAILED);
	error = model.error;
}

void Model_Window::add_model()
{
	const Model_Load added = Model_Loader::add(scene_sync, std::exchange(model, Read_Model{}));
	if (!added.error.empty())
	{
		set_stage(Stage::FAILED);
		error = added.error;
		return;
	}

	if (!are_objects_kept)
	{
		for (std::size_t i = scene.get_objects().size(); i-- > 0;)
		{
			if (scene.get_objects()[i].id != added.object_id)
				scene.remove_object(i);
		}
	}
	scene_sync.update(); // the nodes of the objects that left go, and with them the selection if it was one of them

	Core*                            engine = Core::get_instance();
	const std::optional<std::size_t> index  = scene.find_object_index(added.object_id);
	if (index && engine && engine->get_selection_manager())
		engine->get_selection_manager()->set_selected_node_id(scene_sync.get_node_id(*index));
	set_stage(Stage::IDLE);
}
