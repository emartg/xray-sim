/*
 * Model_Window.h
 * This file defines the Model_Window class, which opens a model file from the window of the simulator. The user chooses the file in the
 * file dialog, the file is read, and a modal window shows what it holds and asks for its unit, with the size that it gives, before the
 * model enters the scene, in place of the objects or beside them. The window does not answer while a file is read, so what it is doing is
 * drawn before the work starts. The buttons call the public methods, so the tests can go through the same steps without a mouse.
 */

#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "Model_Loader.h"

class Scene;
class Scene_Sync;

class Model_Window
{
public:
	// Where the opening of a file is
	enum class Stage
	{
		IDLE,     // no file is being opened (the file dialog can be open)
		BIG_FILE, // the file can need much memory: the user decides if it is read
		READING,  // the window says that the file is being read, and then it is read
		READ,     // the file is read and not in the scene yet: the user gives its unit
		ADDING,   // the window says that the model is being added, and then it is added
		FAILED    // the file was not opened, and the window says why
	};

	// Public Constants
	// ----------------
	static constexpr const char* WINDOW_NAME{ "Open a model" };
	static constexpr const char* DIALOG_KEY{ "Open_Model_Dialog" }; // of the file dialog, which finds it by this key

	// Constructors
	// ------------
	// Both must live longer than the window
	Model_Window(Scene& scene, Scene_Sync& scene_sync);

	// Public Methods
	// --------------
	// Draws the file dialog and the window, if they are open, and does the work of the stage once the window has been seen saying it.
	// Called every frame, before the scene and the X-ray image are updated, so that a model that is added is shown in the same frame
	void draw();

	// Opens the file dialog, in the folder of the last file
	void open_file_dialog();

	// Takes a file, given by its path in UTF-8, as the file dialog does. It is read in the next frames, or, if it can need much memory
	// (see Model_Loader::WARNING_BYTES), after start_reading. The unit starts as the one of the format (see Model_Loader::get_default_unit)
	void choose_file(const std::string& chosen_path);

	// Reads a big file, as the user decided (only in the stage BIG_FILE)
	void start_reading();

	// Adds the model that was read to the scene, in the next frames (only in the stage READ). The model is selected. The objects of the
	// scene leave it after the model is in it, so that a model that the scene refuses leaves it as it was, unless they are kept
	void start_adding();

	// Closes the window, and frees the model if it was not added
	void cancel();

	// Getters
	Stage              get_stage() const { return stage; }
	const Read_Model&  get_model() const { return model; } // the one that was read (empty in the other stages)
	const std::string& get_error() const { return error; } // why the file was not opened (empty in the other stages)

	// Setters
	void set_unit(float millimetres) { model.object.millimetres_per_unit = millimetres; } // of the model that was read
	void set_are_objects_kept(bool are_kept) { are_objects_kept = are_kept; }

private:
	// Private Methods
	// ---------------
	// Goes to a stage and asks the Engine for the frames that show it
	void set_stage(Stage new_stage);

	// Draws the file dialog, if it is open, and takes the file that the user chooses
	void draw_file_dialog();

	// Keeps the keys from the Engine while the window or the file dialog is open, and leaves them with Escape, unless the window works
	void handle_keys();

	// Draws the contents of the window: a text and its buttons, for each stage
	void draw_contents();

	// Draws what was read, the unit with the size that it gives, and what to do with the objects of the scene
	void draw_read_model();

	// Reads the file, or adds the model to the scene, which can take seconds
	void read_file();
	void add_model();

	// Private Attributes
	// ------------------
	Scene&      scene;
	Scene_Sync& scene_sync;
	Stage       stage{ Stage::IDLE };
	int         stage_frames{ 0 };  // the frames in which the stage has been drawn
	int         frames_to_ask{ 0 }; // the frames that are still to be asked for (see draw)
	std::string path;               // of the file, in UTF-8
	std::string folder{ "." };      // where the file dialog opens
	std::string error;
	double      needed_bytes{ 0.0 }; // the memory that the file can need, estimated from its size
	Read_Model  model;
	bool        are_objects_kept{ false };
};
