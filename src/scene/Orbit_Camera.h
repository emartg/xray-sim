/*
 * Orbit_Camera.h
 * This file defines the Orbit_Camera struct, which is a view of the camera of the 3D view: its position, and a yaw and a pitch in
 * degrees that give the direction of the view, as the Engine describes its camera (a yaw of -90 degrees and a pitch of 0 look along
 * -z), with the axis y of the scene as the up of the world. The simulator places the Engine's camera with it at the start (the
 * option --view and the default view) and keeps a view to put back after a check; the Engine's own mouse camera moves it (see
 * Simulator_Gui::update_camera).
 * The lengths are in centimetres, like the rest of the scene, and the angles in degrees. The camera is independent of the X-ray tube.
 * It has no dependency on OpenGL, on the Engine, or on the X-ray library.
 */

#pragma once

#include <array>
#include <optional>

struct Orbit_Camera
{
	// Public Constants
	// ----------------
	// The limits of a view: a pitch that stops short of the vertical (as the Engine's camera does, where the yaw would lose its
	// meaning), the limit of each coordinate of the two points of look_at, in centimetres, and the least distance between them
	static constexpr float MIN_PITCH{ -89.0f }, MAX_PITCH{ 89.0f }; // in degrees
	static constexpr float MAX_COORDINATE{ 1000.0f }, MIN_LOOK_DISTANCE{ 0.001f };

	// Public Static Methods
	// ---------------------
	// Returns the camera at a position that looks at a target (both in centimetres), or nothing if the view cannot be one of the camera:
	// a coordinate that is not a number or is beyond MAX_COORDINATE, a position at the target, or a view so close to the vertical that
	// its pitch is beyond its limits
	static std::optional<Orbit_Camera> look_at(const std::array<float, 3>& position, const std::array<float, 3>& target);

	// Public Methods
	// --------------
	// Returns the direction of the view, a unit vector: (cos(yaw) cos(pitch), sin(pitch), sin(yaw) cos(pitch)), as the Engine's camera
	// computes it
	std::array<float, 3> get_front() const;

	// Public Attributes
	// -----------------
	std::array<float, 3> position{ 0.0f, 0.0f, 0.0f }; // in centimetres
	float                yaw{ -90.0f };                // in degrees
	float                pitch{ 0.0f };                // in degrees
};
