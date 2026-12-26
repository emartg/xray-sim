/*
 * Xray_View.h
 * This file defines the Xray_View class, which shows the scene as an X-ray image. It owns the adapter of gVirtualXRay, gives it a mesh
 * for each part of the objects of the scene, computes the image when it is requested (the first time it is drawn, when the user presses the
 * button, and when the setup of the source and the detector changes), converts it to grey values (see Xray_Display), and draws it with
 * ImGui as a window next to the 3D view or as the background of the whole window (the single X-ray view). A second window has the controls
 * of the setup (see Xray_Setup). Everything here needs the OpenGL context of the window to be current: the Simulator_Gui calls draw() from
 * the frame of the Engine. This file is part of the X-ray part of the simulator (it is not built without it).
 */

#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "display/Xray_Display.h"
#include "scene/Scene.h"
#include "Tube_Display.h"
#include "scene/Xray_Setup.h"
#include "xray/Xray_Types.h"

class Gvxr_Adapter;
class Scene_Sync;

class Xray_View
{
public:
	// Public Constants
	// ----------------
	// The name of the window that covers the whole display in the single X-ray view: it draws nothing, sits behind the other windows,
	// and takes the mouse, so that ImGui reports the mouse as over the GUI there and the Engine neither picks a node of the hidden 3D
	// view nor moves its camera (see draw_background)
	static constexpr const char* SINGLE_VIEW_WINDOW_NAME{ "##single_xray_view" };

	// Constructors
	// ------------
	// The scene is the one that the image shows, and the Scene_Sync, which must live longer than the view, gives the nodes that have the
	// geometry of the models (it can be null for a scene of shapes only). If should_check is true, the first image is checked, and then
	// the setup is changed to check that the changes take effect (see check_image); the results are printed with the format of the Engine
	// ("[SUCCESS::..." or "[ERROR::..."). The times of each image are printed to the console only if the user turns the option on
	// in the setup window, or if the first image is checked (should_check)
	explicit Xray_View(std::shared_ptr<const Scene> scene, const Scene_Sync* scene_sync = nullptr, bool should_check = false);
	Xray_View(const Xray_View&) = delete; // copy constructor (the view owns an OpenGL texture and the adapter)

	// Operator overloads
	// ------------------
	Xray_View& operator=(const Xray_View&) = delete; // copy assignment operator

	// Destructor
	// ----------
	// Releases the adapter and the texture (the OpenGL context has to be current)
	~Xray_View();

	// Public Methods
	// --------------
	// Draws the windows of the X-ray view and, in the single view, the image as the background. Called every frame by the
	// Simulator_Gui between the start of the ImGui frame and its rendering. The first call starts the adapter and computes the image
	void draw();

	// Takes the changes of the scene (called every frame by draw): the X-ray scene follows the materials and the transforms of the objects
	// in place, and the meshes of the objects that were added or removed are added or removed in place too. Without objects there is no
	// image, which is not an error (the X-ray window says it). Does nothing if the scene did not change since the last image. If the
	// geometry has a problem (see get_geometry_problem), nothing is computed and the last image stays
	void update_scene();

	// Returns the mean of the image in the block of 3 by 3 pixels at the projection of a point of the scene (in centimetres) on the
	// detector, relative to the unattenuated beam. Returns -1 if the point is not in front of the source or its projection is outside
	// of the detector. The second form takes a point of the plane z = 0
	double get_transmission_at(const std::array<float, 3>& point) const;
	double get_transmission_at(float x, float y) const;

	// Creates a new adapter with the scene and the setup, computes the image again, and returns the largest difference between this image
	// and the previous one (updated in place) relative to the unattenuated beam, or -1 if there is no valid image to compare. For the tests
	double measure_difference_with_new_adapter();

	// Getters
	// true if the checks of the first image (see check_image) were all successful
	bool get_is_check_passed() const { return is_check_passed; }

	// Returns whether the image is shown as the background of the whole window, in place of the 3D view
	bool get_is_single_view() const { return is_single_view; }

	// Returns the setup that the user chooses in the X-ray setup window (the one of the image while it is applied)
	const Xray_Setup& get_setup() const { return setup; }

	// Returns whether the user wants the tube, the detector, and the beam drawn in the 3D view (see Tube_Display)
	bool get_is_tube_shown() const { return is_tube_shown; }

	// Returns the look of the tube, the detector, and the beam in the 3D view that the user chooses (see Tube_Display_Style)
	const Tube_Display_Style& get_tube_style() const { return tube_style; }

	// The reason why the last change of the scene or of the setup was not computed (the source is inside an object, or an object is
	// not wholly in front of the source or of the detector), or an empty string. The last image stays on the screen while there is a reason
	const std::string& get_geometry_problem() const { return geometry_problem; }

	// Returns why the image of each part of an object can be wrong, given the identifier of the object in the scene, in the order of the
	// parts: its surface is open or inside out, or it is not in the image because it could not be converted. The text of a part without a
	// problem is empty, and the list is empty for an object that the image does not have
	std::vector<std::string> get_part_warnings(std::uint64_t object_id) const;

	// Returns the last image, seen from the detector (see compute), which is the one of the scene if get_is_image_valid (for the tests)
	const Xray_Image& get_image() const { return image; }

	// Returns whether there is an image of the scene that is valid (not after a failure, and not for a scene without objects)
	bool get_is_image_valid() const { return is_image_valid; }

	// Returns whether the last image came from the adapter updated in place, and not from a new one (the view test uses it)
	bool get_was_updated_in_place() const { return was_updated_in_place; }

	// The reason why the adapter or the image failed, or an empty string
	const std::string& get_error() const { return error; }

	// Setters
	// Shows the image as the background of the whole window, in place of the 3D view, or not, as the checkbox of the X-ray window does
	// (the view test uses it)
	void set_is_single_view(bool is_single) { is_single_view = is_single; }

private:
	// Private Methods
	// ---------------
	// Puts the setup within its limits and computes the image. The adapter is kept between the images, and the beam and the detector
	// are updated in place, a new number of pixels included; a new adapter, with the meshes of the scene, is created if there is none,
	// if the last one failed, or if should_recreate is true. Sets the error on failure (and
	// clears it first, so that the user can try again). Measures the time of each stage, prints it, and counts the images (see
	// get_images_in_last_seconds)
	void apply_setup(bool should_recreate = false);

	// Gives the mesh of each part of an object of the scene, with the transform of the object and the material of the part, to an adapter,
	// and remembers what it shows. The meshes are made one at a time, and each one is freed when the adapter has it. A part of a model
	// that cannot be converted (see Mesh_Converter) is left out of the X-ray scene, with a warning that says why. Returns an empty string
	// if it succeeds, or the reason of the failure
	std::string add_object_meshes(Gvxr_Adapter& target, std::size_t object_index);

	// Makes the mesh of a part of an object of the scene for the X-ray library, in millimetres: from the scene for a shape, and from the
	// node of the Engine for a model. If the surface of a part of a model is open or inside out, its image can be wrong: the warning says
	// so, and is printed (it is left as it was otherwise). Returns an empty string if it succeeds, or the reason of the failure
	std::string make_part_mesh(std::size_t object_index, std::size_t part_index, Xray_Mesh& mesh, std::string& warning) const;

	// Computes the X-ray image of the scene with the adapter, and measures the time it takes. Sets the error on failure. Without a mesh
	// there is no image, and no error
	void compute();

	// Converts the image to grey values with the display settings and uploads them to the texture (it is created the first time,
	// and again if the image has another size)
	void update_texture();

	// Draws the controls of the setup and the times of the last image. The changes are applied when they are made, or with the button
	// if the option is off
	void draw_setup_window();

	// Draws the display options of the tube, the detector, and the beam in the 3D view (a collapsing header of the setup window)
	void draw_tube_options();

	// Returns how many images apply_setup computed in the last few seconds, and keeps the highest number
	unsigned int get_images_in_last_seconds();

	// Draws the controls of the display, the status, and the image (if it is not the single view) in the "X-ray" window
	void draw_window();

	// Draws the image as the background of the whole window, with its aspect ratio, on a black background (black only, before the
	// first image), and the window SINGLE_VIEW_WINDOW_NAME over the whole window, behind the other windows, which takes the mouse
	void draw_background() const;

	// Returns an empty string if the current image is valid and physically plausible, or the reason it is not: the corners (no
	// object) are nearly unattenuated, and each object of the scene attenuates the beam at the projection of its centre. The
	// transmissions behind the water sphere and the iron sphere (-1 if the scene has none) are returned, and the transmissions behind
	// each object are printed
	std::string check_current_image(double& water_transmission, double& iron_transmission) const;

	// Returns why the X-ray library cannot give a right image of the scene with the setup, or an empty string if it can: the source must
	// be outside of the objects, and every object must be between the source and the detector along the beam, on the detector at most
	std::string find_geometry_problem(const Xray_Setup& setup_to_check) const;

	// Checks the first image of the scene and that the iron sphere attenuates more than the water sphere; then changes the setup (a
	// lower energy must attenuate more, a source or a detector with objects behind it must be refused, an object that covers the whole
	// detector must be as dark as before, and another geometry and detector must still give a valid image of the right size) and checks the
	// images, checks that the update in place gives the image of a new adapter, and restores the setup. Prints the result with the format
	// of the Engine
	void check_image();

	// Returns whether the X-ray scene has a mesh: not without objects, nor if none of their parts could be converted
	bool has_meshes() const;

	// Returns whether the texture has an image to show: not before the first one, nor when the X-ray scene has no mesh
	bool get_is_image_shown() const { return texture != 0 && has_meshes(); }

	// Private Attributes
	// ------------------
	// What the X-ray scene shows of a part of an object: the identifier of its mesh in the adapter, or 0 if it has none because it could
	// not be converted, its material, and why its image can be wrong (empty if nothing says so)
	struct Applied_Part
	{
		std::uint32_t mesh_id{ 0 };
		std::size_t   material_index{ 0 };
		std::string   warning;
	};

	// What the X-ray scene shows of an object: its identifier in the scene, its transform, which all its meshes have, and its parts
	struct Applied_Object
	{
		std::uint64_t             object_id{ 0 };
		std::array<float, 16>     transform{};
		std::vector<Applied_Part> parts;
	};

	std::shared_ptr<const Scene>  scene;
	const Scene_Sync*             scene_sync{ nullptr }; // gives the nodes of the models; not owned
	std::unique_ptr<Gvxr_Adapter> adapter;
	std::string                   error; // the reason the adapter or the image failed; empty if there is none
	bool                          is_check_requested{ false };
	bool                          is_check_passed{ false };
	std::uint64_t                 applied_revision{ 0 }; // the revision of the scene that the X-ray scene shows
	std::vector<Applied_Object>   applied_objects;       // the objects that the X-ray scene shows, in the order of its meshes
	std::string                   geometry_problem;      // why the scene or the setup was not computed; empty if it was
	bool is_console_output_enabled{ false }; // true: every image prints its times to the console (the user's option, and the check's)

	Xray_Setup         setup;                     // the values that the user chooses
	Xray_Setup         image_setup;               // the values of the current image
	bool               is_auto_recompute{ true }; // true: the image is computed again whenever a value of the setup changes
	bool               is_setup_dirty{ false };   // true: a value of the setup changed and is not applied yet
	bool               is_tube_shown{ true };     // true: the 3D view draws the tube, the detector, and the beam
	Tube_Display_Style tube_style;                // their look: what is shown, the colours, the transparency, and the sizes

	// Times of the last image, in milliseconds (the ones of the adapter are in timings)
	Xray_Timings timings;
	double       apply_ms{ 0.0 };               // the whole apply_setup
	bool         was_updated_in_place{ false }; // true: the last image came from the adapter updated in place, not from a new one
	bool         was_resized_in_place{ false }; // true: that update in place also changed the number of pixels of the detector
	double       update_ms{ 0.0 };              // the update of the beam and of the detector in place (0 for a new adapter)
	double       adapter_reset_ms{ 0.0 };       // the destruction of the old adapter
	double       adapter_create_ms{ 0.0 };      // the construction of the new adapter (the objects of the library, before initialise)
	double       scene_ms{ 0.0 };               // the meshes of the scene in the units of the library, for a new adapter
	double       mirror_ms{ 0.0 };              // the mirror of the image
	double       grey_ms{ 0.0 };                // the conversion to grey values
	double       upload_ms{ 0.0 };              // the creation of the texture, if it is new, and the copy of the grey values to it

	std::vector<std::chrono::steady_clock::time_point> image_times; // when the images of the last few seconds were computed
	unsigned int                                       most_images_in_last_seconds{ 0 };

	Xray_Image            image;
	double                compute_time_ms{ 0.0 };
	bool                  is_image_valid{ false };
	Xray_Display_Settings display_settings;
	bool                  is_single_view{ false };
	bool                  was_single_view{ false }; // the view of the previous frame, to resize the window when it changes

	unsigned int texture{ 0 }; // OpenGL name of the texture of the grey values (0 if it has not been created)
	unsigned int texture_width{ 0 }, texture_height{ 0 };
	bool         is_texture_dirty{ false };
};
