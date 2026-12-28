/*
 * Simulator_Gui.h
 * This file defines the Simulator_Gui class, which is the graphical user interface of the simulator.
 * It implements the Gui_Layer interface: the platform renderer owns the ImGui context and backends,
 * and calls this class to draw the windows every frame.
 * For now it draws a placeholder window, the list of the objects of the scene with the panel of the selected object (its data, and the
 * material of each of its parts) and the button that opens a model file (see Model_Window), and the X-ray view of the scene (see
 * Xray_View) with the tube and the detector in the 3D view (see Tube_Display), it lets the Engine's mouse camera move the 3D view only over
 * the 3D view (see update_camera), and it can run the self-test of the X-ray library inside the first frame (see run_xray_self_test), until
 * the panels of the simulator are written.
 */

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "platform/gui/Gui_Layer.h"
#include "scene/Camera_Pose.h"
#include "scene/Scene.h"

class Model_Window;
class Scene_Sync;
#ifdef XRSIM_HAS_XRAY
class Tube_Display;
class Xray_View;
struct Model_Window_Test;
#endif

class Simulator_Gui : public Gui_Layer
{
public:
	// Constructors
	// ------------
	// The scene is the one that the list of objects and the X-ray view show (it can be null). If run_xray_self_test is true,
	// the first frame computes the X-ray image of a test object with the X-ray library, on the context of the window, and
	// checks it (see run_xray_self_test). If run_xray_view_test is true, the first X-ray image of the scene is checked (see
	// Xray_View::check_image). If run_model_test is true, model files are opened and checked after the first image (see
	// run_model_file_test and run_model_window_test). Without the X-ray part of the simulator, they have no effect
	explicit Simulator_Gui(
		std::shared_ptr<Scene> scene              = nullptr,
		bool                   run_xray_self_test = false,
		bool                   run_xray_view_test = false,
		bool                   run_model_test     = false);

	// Destructor
	// ----------
	// Releases the X-ray view while the OpenGL context is current (the renderer destroys the GUI before the window)
	~Simulator_Gui() override;

	// Public Methods
	// --------------
	// Draws the ImGui windows of the simulator. Called every frame by the renderer
	void draw() override;

	// Sets the ids of the Engine's nodes of the objects of the scene, in the order of the objects (see Scene_Builder::build). Until
	// then the panel cannot tell which object is selected
	void set_node_ids(std::vector<std::uint32_t> node_ids);

	// Opens a model file and adds it to the scene, given its path in UTF-8 and the length of its unit in millimetres (see
	// Model_Loader::load). Used after set_node_ids. Returns an empty string if it succeeds, or the reason of the failure
	std::string load_model(const std::string& path, float millimetres_per_unit);

private:
	// Private Methods
	// ---------------
	// Computes the X-ray image of a cube of water of 10 cm, with a monochromatic beam of 80 keV, and checks that the
	// image is valid, that the cube attenuates the beam as the Beer-Lambert law predicts (within a tolerance), and that
	// the state of OpenGL is the same before and after the computation. It prints the result with the format of the
	// Engine ("[SUCCESS::..." or "[ERROR::...")
	void run_xray_self_test();

	// Draws the button that opens a model file, the table of the objects, and the panel of the selected object, with its materials (see
	// draw_materials) and its transform. The panel of a model also shows its file, its triangles, and its size
	void draw_scene_window();

	// Draws the materials of an object of the scene, and gives it the ones that the user chooses: one combo for the whole object, and, for
	// an object with several parts, a list with the combo of each part, which scrolls when it is long. It also says which materials were
	// assumed, and why the X-ray image of a part can be wrong
	void draw_materials(std::size_t object_index);

	// Enables the Engine's mouse camera (its Input_Manager) while the mouse is over the 3D view, and disables it over a window of the
	// GUI and in the single X-ray view, where the 3D view is not seen and a drag that is going on ends. The Engine moves the camera: a drag
	// with the right button orbits about the selected object (the centre of its bounding box) or the origin, a drag with the middle button
	// pans, and the wheel dollies towards that point, between 5 times the near plane and half the far plane (5 cm and 50 m). A drag that
	// started over the 3D view goes on over a window until its button is released. Called every frame after the X-ray window (its checkbox
	// hides the 3D view); the setting applies to the events of the next frame
	void update_camera();

	// Changes the material of an object and deletes the node of another one, as the user does, and checks that the colour of the node,
	// the scene, and the X-ray image follow. Runs once, after the checks of the first X-ray image (--xray-view-test). It prints the
	// result with the format of the Engine
	void run_scene_change_test();

	// Removes the first, a middle, the last, and then every object of the scene, and adds them again, and checks after each step that each
	// object has its node, that the X-ray image was updated in place and is the one of a new adapter, and that a scene without objects has
	// no image and no error. It leaves the objects as they were, with new nodes, so the click of the next test also checks that a node
	// that was added later can be selected. Runs once, after run_scene_change_test (--xray-view-test). It prints the result with the
	// format of the Engine
	void run_object_list_test();

	// Checks an object with several parts, as a model file gives it: a node with two closed spheres, in metres and away from the origin,
	// and a third mesh that is not made of whole triangles, is added to an empty scene (see Scene_Sync::add_model). The X-ray image must be
	// the one of the same spheres as shapes, and the one that the law of Beer-Lambert gives at their centres; the material of a part must
	// change that part only, in the image and in the 3D view; and the parts must move, turn, scale, and leave the scene together. The third
	// part must be left out of the image without an error, and a model without a node must leave the scene. It puts the objects back. Runs
	// once, after run_object_list_test (--xray-view-test). It prints the result with the format of the Engine
	void run_model_test();

	// Checks the opening of model files (see Model_Loader): it writes one with two closed spheres of two materials, in millimetres and far
	// from the origin, in a temporary folder whose name is not in ASCII, and opens it. Each part must have its name, and the X-ray image
	// must be the one that the law of Beer-Lambert gives, also after the model moves and a part takes another material, and until it is
	// deleted. The same check must fail with a file that has only one of the spheres, in centimetres, so that it is known to notice an
	// error, and a file that does not exist must leave the scene as it was. In a third file one of the parts has the name of a material of
	// the simulator, and must start with it. It puts the objects back. Runs once, after the first image (--model-test). It prints the
	// result with the format of the Engine
	void run_model_file_test();

	// Checks the window that opens a model file, through the methods that its buttons call: a big file waits for the user; a file that does
	// not exist leaves the scene as it was, and so does a model that is read and left with Escape, a key that the Engine must not see; the
	// window says that it is loading before it reads; the size follows the unit, which starts as the one of the format, the metre for a
	// Collada file; a file that is read again gives its parts the same names; and the model takes the place of the objects, or is added
	// beside them, and is selected, with the right X-ray image and with the warnings of an open surface. On Windows it also checks that the
	// file dialog opens a folder whose name is not in ASCII. Each call does the next step when the window is ready, so the check takes
	// several frames. Runs after run_model_file_test (--model-test), and puts the objects back. It prints the result with the format of
	// the Engine
	void run_model_window_test();

	// Checks that a click in the 3D view selects an object: the first call queues a click at the centre of the window, where the default
	// scene shows the aluminium cube, and the next frames check which object is selected (the Engine resolves a click in the frame
	// after it). Runs after run_model_test (--xray-view-test). It prints the result with the format of the Engine
	void run_selection_test();

	// Checks the camera of the 3D view through the Engine's mouse camera: update_camera enables it as the mouse and the view ask, and
	// the events of the mouse given to the Engine's Input_Manager orbit the camera about the selected object (which stays where it is
	// on the screen), pan it (the object follows the mouse), and dolly it (a notch takes 15 percent of the depth, and the limits are 5
	// cm and 50 m), while the same events with the control disabled, or in the single X-ray view (also a drag that started before it),
	// leave the camera where it is. It puts the camera and the setting
	// back. Runs after run_selection_test, with the aluminium cube selected (--xray-view-test). It prints the result with the format
	// of the Engine
	void run_camera_test();

	// Checks the display of the tube in the 3D view: its seven nodes exist, can be neither selected nor deleted, and are where the setup
	// puts them, they follow another setup and another style (a hidden part, colours, a size), they are hidden when the display is off,
	// and the Delete key keeps them. Runs after run_camera_test (--xray-view-test), and puts the display back. It prints the result with
	// the format of the Engine
	void run_tube_display_test();

	// Checks that a click in the 3D view goes through the volume of the beam to the object inside it: the camera looks at the aluminium
	// cube from beside and above the beam, and a click at the centre of the window is queued twice, first with the volume made
	// selectable for the check, when it must select the volume (so the click crosses it), then as the display leaves it, when it must
	// select the cube. The Engine resolves a click in the frame after it is queued, so the check takes several frames. Runs after
	// run_tube_display_test (--xray-view-test), and puts the camera back. It prints the result with the format of the Engine
	void run_beam_click_test();

	// Checks that the single X-ray view covers the 3D view for the mouse: the first call turns the single view on, as its checkbox does,
	// and the next frame checks that the X-ray view drew its window over the whole display (Xray_View::SINGLE_VIEW_WINDOW_NAME), which
	// takes the mouse and is behind the other windows, and that the Engine's mouse camera is off; then it turns the single view off.
	// Runs after run_beam_click_test (--xray-view-test). It prints the result with the format of the Engine
	void run_single_view_test();

	// Private Attributes
	// ------------------
	std::shared_ptr<Scene>        scene;
	std::unique_ptr<Scene_Sync>   scene_sync;   // keeps the Engine's nodes and the scene in step, and tells which object is selected
	std::unique_ptr<Model_Window> model_window; // opens a model file (null without a scene)
	bool                          is_xray_self_test_requested{ false };
	bool                          is_scene_change_test_requested{ false };
	bool                          is_model_file_test_requested{ false };
	int                           selection_test_stage{ 0 }; // 0: not requested or done, 1: queue the click, 2: check the selection
	int                           selection_test_tries{ 0 };
	bool                          is_camera_test_requested{ false };
	bool                          is_tube_display_test_requested{ false };
	int                           beam_click_test_stage{ 0 }; // 0: not requested or done, 1: the first click, 2: the second, 3: the end
	int                           beam_click_test_tries{ 0 };
	int                           single_view_test_stage{ 0 }; // 0: not requested or done, 1: turn the single view on, 2: check it
	Camera_Pose                   beam_click_test_pose;        // the pose of the camera of the 3D view before the check, put back after it
#ifdef XRSIM_HAS_XRAY
	std::unique_ptr<Xray_View>         xray_view;         // the X-ray image of the scene (only with the X-ray part)
	std::unique_ptr<Tube_Display>      tube_display;      // the tube, the detector, and the edges of the beam in the 3D view
	std::unique_ptr<Model_Window_Test> model_window_test; // the state of run_model_window_test, null when it does not run
#endif
};
