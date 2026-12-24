/*
 * main.cpp
 * This file is the entry point of the simulator. It follows these steps:
 * - It reads the command line (--frames N renders N frames and exits, e.g., for automated smoke tests,
 *   --model FILE opens a model file in place of the default scene, --model-unit UNIT is the unit of that file (mm, cm, or m),
 *   --view X Y Z TX TY TZ places the camera of the 3D view at the start, at X Y Z looking at TX TY TZ, in centimetres,
 *   --model-test opens model files that it writes and checks their X-ray images,
 *   --xray-self-test computes the X-ray image of a test object in the first frame and checks it, and
 *   --xray-view-test checks the X-ray image of the scene that is computed in the first frame).
 * - It creates a GLFW_Renderer with the simulator's GUI, and initializes the Core engine.
 * - It creates the default scene of the simulator, or an empty one for a model, and fills the Engine's scene from it (camera, light,
 *   and shapes), and then it opens the model.
 * - It runs the main loop of the engine and shuts it down.
 */

#include <array>
#include <charconv>
#include <clocale>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "core/Core.h"

#include "platform/renderer/GLFW_Renderer.h"

#include "Model_Loader.h"
#include "Scene_Builder.h"
#include "Simulator_Gui.h"
#include "scene/Camera_Pose.h"
#include "scene/Scene.h"

#ifdef _WIN32
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include <windows.h>
	#include <shellapi.h>
#endif

// What the command line asks for
struct Command_Line
{
	std::uint64_t              max_frames{ 0 }; // 0: no limit, the simulator runs until the window is closed
	bool                       xray_self_test{ false };
	bool                       xray_view_test{ false };
	bool                       model_test{ false };
	std::optional<Camera_Pose> start_view;
	std::string                model_path; // in UTF-8; empty for the default scene
	std::optional<float>       model_unit; // in millimetres; nothing to take the one of the format of the file
};

// Returns an argument of the command line in UTF-8, which the Engine takes for the path of a model. On Windows, argv has the encoding of
// the system, which cannot write every path, so the argument is read again from the command line of the process
std::string get_argument_in_utf8(int argc, char** argv, int index)
{
#ifdef _WIN32
	int         count{ 0 };
	wchar_t**   arguments = CommandLineToArgvW(GetCommandLineW(), &count);
	std::string argument  = argv[index];
	if (arguments && count == argc)
	{
		const std::u8string converted = std::filesystem::path{ arguments[index] }.u8string();
		argument.assign(converted.begin(), converted.end());
	}
	LocalFree(arguments);
	return argument;
#else
	static_cast<void>(argc);
	return argv[index];
#endif
}

// Reads the six values of --view, the position of the camera and the point that it looks at, from the arguments that follow the option.
// Returns the view, or nothing (after printing the reason) if a value is missing or is not a number, or if the view is not valid
std::optional<Camera_Pose> parse_view(int argc, char** argv, int option_index)
{
	std::array<float, 6> values{};
	if (option_index + static_cast<int>(values.size()) >= argc)
	{ // if there are fewer than six arguments after the option, print an error message and return nothing
		std::cerr << "[ERROR::MAIN::parse_view] --view needs six values: the position X Y Z and the target TX TY TZ, in centimetres"
				  << std::endl;
		return std::nullopt;
	}

	for (std::size_t k{ 0 }; k < values.size(); k++)
	{ // convert each value to a number (the whole value must be a number)
		const std::string_view value{ argv[option_index + 1 + static_cast<int>(k)] };
		auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), values[k]);
		if (error != std::errc{} || end != value.data() + value.size())
		{ // if the value is not a number, print an error message and return nothing
			std::cerr << "[ERROR::MAIN::parse_view] Invalid value of --view: '" << value << "' (expected a number)" << std::endl;
			return std::nullopt;
		}
	}

	std::optional<Camera_Pose> view = Camera_Pose::look_at({ values[0], values[1], values[2] }, { values[3], values[4], values[5] });
	if (!view)
	{ // if the camera cannot take the view, print an error message and return nothing
		std::cerr << "[ERROR::MAIN::parse_view] Invalid view: each coordinate must be within " << Camera_Pose::MAX_COORDINATE
				  << " cm, the position must differ from the target, and the pitch must be between " << Camera_Pose::MIN_PITCH << " and "
				  << Camera_Pose::MAX_PITCH << " degrees" << std::endl;
	}
	return view;
}

// Reads the command line. Returns nothing (after printing the reason) if an argument is not valid
std::optional<Command_Line> parse_command_line(int argc, char** argv)
{
	Command_Line command_line;

	for (int i{ 1 }; i < argc; i++)
	{ // iterate through the arguments (the first one is the program name)
		const std::string_view argument{ argv[i] };
		if (argument == "--xray-self-test" || argument == "--xray-view-test" || argument == "--model-test")
		{ // the tests of the X-ray library, of the X-ray view, and of the model files, which need the X-ray part of the simulator
#ifdef XRSIM_HAS_XRAY
			command_line.xray_self_test = command_line.xray_self_test || argument == "--xray-self-test";
			command_line.xray_view_test = command_line.xray_view_test || argument == "--xray-view-test";
			command_line.model_test     = command_line.model_test || argument == "--model-test";
			continue;
#else
			std::cerr << "[ERROR::MAIN::parse_command_line] This build of the simulator has no X-ray part (" << argument << ")"
					  << std::endl;
			return std::nullopt;
#endif
		}

		if (argument == "--view")
		{ // the camera of the 3D view at the start: the six values that follow the option
			command_line.start_view = parse_view(argc, argv, i);
			if (!command_line.start_view)
				return std::nullopt;
			i += 6;
			continue;
		}

		if (argument != "--frames" && argument != "--model" && argument != "--model-unit")
		{ // if the argument is unknown, print an error message and return nothing
			std::cerr << "[ERROR::MAIN::parse_command_line] Unknown argument: " << argument << std::endl;
			return std::nullopt;
		}

		if (i + 1 >= argc)
		{ // if there is no next argument, print an error message and return nothing
			std::cerr << "[ERROR::MAIN::parse_command_line] Missing value for " << argument << std::endl;
			return std::nullopt;
		}
		const std::string_view value{ argv[++i] };

		if (argument == "--model")
		{ // the file of the model that takes the place of the default scene (an empty path is a missing one)
			command_line.model_path = get_argument_in_utf8(argc, argv, i);
			if (command_line.model_path.empty())
			{
				std::cerr << "[ERROR::MAIN::parse_command_line] Missing value for --model" << std::endl;
				return std::nullopt;
			}
			continue;
		}

		if (argument == "--model-unit")
		{ // the unit of that file
			command_line.model_unit = Model_Loader::find_unit(value);
			if (!command_line.model_unit)
			{ // if the unit is unknown, print an error message and return nothing
				std::cerr << "[ERROR::MAIN::parse_command_line] Invalid unit of the model: '" << value << "' (expected mm, cm, or m)"
						  << std::endl;
				return std::nullopt;
			}
			continue;
		}

		// convert the value to a positive integer (the whole value must be a number)
		std::uint64_t& max_frames = command_line.max_frames;
		auto [end, error]         = std::from_chars(value.data(), value.data() + value.size(), max_frames);
		if (error != std::errc{} || end != value.data() + value.size() || max_frames == 0)
		{ // if the value is not a positive integer, print an error message and return nothing
			std::cerr << "[ERROR::MAIN::parse_command_line] Invalid number of frames: '" << value << "' (expected a positive integer)"
					  << std::endl;
			return std::nullopt;
		}
	}

	if (command_line.model_unit && command_line.model_path.empty())
	{ // a unit without a file is a mistake
		std::cerr << "[ERROR::MAIN::parse_command_line] --model-unit needs --model" << std::endl;
		return std::nullopt;
	}
	if (!command_line.model_path.empty() && (command_line.xray_view_test || command_line.model_test))
	{ // these tests look for the objects of the default scene
		std::cerr << "[ERROR::MAIN::parse_command_line] --xray-view-test and --model-test need the default scene, without --model"
				  << std::endl;
		return std::nullopt;
	}
	return command_line;
}

int main(int argc, char** argv)
{
#ifdef _WIN32
	// the paths of the simulator are in UTF-8, as the ones of ImGui are: the C library, which the file dialog lists the folders with, must
	// take them so, or it does not open a folder whose name is not in the encoding of the system
	std::setlocale(LC_CTYPE, ".UTF-8");
#endif

	const std::optional<Command_Line> command_line = parse_command_line(argc, argv);
	if (!command_line)
	{ // if the command line is not valid, exit with an error code
		return -1;
	}

	Core* engine = Core::get_instance(); // retrieve the singleton instance of the Core class

	// the scene that the simulator shows, drawn by the Engine and imaged by the X-ray library (empty until a model is opened)
	const std::string& model_path = command_line->model_path;
	const auto         scene      = std::make_shared<Scene>(model_path.empty() ? Scene::make_default_scene() : Scene{});

	// create a GLFW_Renderer instance with the simulator's GUI, and set it as the renderer for the engine (the renderer owns the GUI)
	GLFW_Renderer* renderer = new GLFW_Renderer();
	auto gui = std::make_unique<Simulator_Gui>(scene, command_line->xray_self_test, command_line->xray_view_test, command_line->model_test);
	Simulator_Gui* gui_view = gui.get();
	renderer->set_gui_layer(std::move(gui));
	engine->set_renderer(renderer);

	if (!engine->init())
	{ // if the initialization fails, shut down the engine and exit with an error code
		engine->shutdown();
		return -1;
	}

	// fill the Engine's scene with the camera, the light, and the shapes of the scene
	// and tell the GUI which node is which object
	gui_view->set_node_ids(Scene_Builder::build(*scene, engine, command_line->start_view));

	if (!model_path.empty())
	{ // open the model, which needs the Engine; if it cannot be opened, say why, shut down the engine, and exit with an error code
		const std::string error =
			gui_view->load_model(model_path, command_line->model_unit.value_or(Model_Loader::get_default_unit(model_path)));
		if (!error.empty())
		{
			std::cerr << "[ERROR::MAIN::main] " << error << std::endl;
			engine->shutdown();
			return -1;
		}
	}

	engine->run(command_line->max_frames); // run the main loop of the engine (0 means until the window is closed)
	engine->shutdown();                    // clean up resources in the correct order and shut down the engine

	return 0;
}
