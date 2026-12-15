/*
 * OrbitCameraTest.cpp
 * This file is the test of the Orbit_Camera struct. It checks the direction of the view (as the Engine's camera computes it from the
 * yaw and the pitch) and the camera that looks from a position at a target (the option --view), with the views that it refuses. It
 * returns an error code if a check fails.
 */

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <optional>
#include <string>

#include "scene/Orbit_Camera.h"

namespace
{
	int failures{ 0 };

	void check(bool condition, const std::string& description)
	{
		if (!condition)
		{
			std::cerr << "[ERROR::ORBIT_CAMERA_TEST::check] " << description << std::endl;
			++failures;
		}
	}

	bool is_near(double a, double b, double tolerance = 1e-4)
	{
		return std::abs(a - b) < tolerance;
	}

	bool is_near(const std::array<float, 3>& a, const std::array<float, 3>& b, double tolerance = 1e-4)
	{
		return is_near(a[0], b[0], tolerance) && is_near(a[1], b[1], tolerance) && is_near(a[2], b[2], tolerance);
	}

	double dot(const std::array<float, 3>& a, const std::array<float, 3>& b)
	{
		return static_cast<double>(a[0]) * b[0] + static_cast<double>(a[1]) * b[1] + static_cast<double>(a[2]) * b[2];
	}

	double distance(const std::array<float, 3>& a, const std::array<float, 3>& b)
	{
		const std::array<float, 3> difference{ a[0] - b[0], a[1] - b[1], a[2] - b[2] };
		return std::sqrt(dot(difference, difference));
	}

	// A camera 40 cm in front of the origin, looking at it along -z
	Orbit_Camera make_front_camera()
	{
		Orbit_Camera camera;
		camera.position = { 0.0f, 0.0f, 40.0f };
		camera.yaw      = -90.0f;
		camera.pitch    = 0.0f;
		return camera;
	}

	// Checks the direction of the view: a yaw of -90 degrees looks along -z, a yaw of 0 along +x, a pitch raises the view, and the
	// direction is a unit vector
	void test_front()
	{
		const Orbit_Camera camera = make_front_camera();
		check(is_near(camera.get_front(), { 0.0f, 0.0f, -1.0f }), "a yaw of -90 degrees looks along -z");

		Orbit_Camera turned;
		turned.yaw   = 0.0f;
		turned.pitch = 0.0f;
		check(is_near(turned.get_front(), { 1.0f, 0.0f, 0.0f }), "a yaw of 0 degrees looks along +x");
		turned.pitch = 30.0f;
		check(is_near(turned.get_front(), { static_cast<float>(std::sqrt(3.0) / 2.0), 0.5f, 0.0f }), "a pitch of 30 degrees looks up");

		Orbit_Camera tilted;
		tilted.yaw                       = 30.0f;
		tilted.pitch                     = -40.0f;
		const std::array<float, 3> front = tilted.get_front();
		check(is_near(dot(front, front), 1.0), "the direction is a unit vector");
		check(front[1] < 0.0f, "a negative pitch looks down");
	}

	// Checks look_at: the angles of a view from a position at a target, and the views that the camera cannot take
	void test_look_at()
	{
		const std::optional<Orbit_Camera> front = Orbit_Camera::look_at({ 0.0f, 0.0f, 40.0f }, { 0.0f, 0.0f, 0.0f });
		check(front && is_near(front->yaw, -90.0, 1e-3) && is_near(front->pitch, 0.0, 1e-3), "a view along -z has a yaw of -90 degrees");
		check(front && is_near(front->position, { 0.0f, 0.0f, 40.0f }), "the camera is at the position");

		// an oblique view: the direction of the camera is the one from the position to the target
		const std::array<float, 3>        position{ -120.0f, 60.0f, 95.0f };
		const std::array<float, 3>        target{ 25.0f, 5.0f, -20.0f };
		const std::optional<Orbit_Camera> oblique = Orbit_Camera::look_at(position, target);
		const double                      length  = distance(position, target);
		check(
			oblique &&
				is_near(
					oblique->get_front(),
					{ static_cast<float>((target[0] - position[0]) / length),
					  static_cast<float>((target[1] - position[1]) / length),
					  static_cast<float>((target[2] - position[2]) / length) }),
			"the camera looks at the target");
		const std::array<float, 3> offset{ target[0] - position[0], target[1] - position[1], target[2] - position[2] };
		check(oblique && is_near(dot(offset, oblique->get_front()), length, 1e-3), "the target is at the centre of the view");

		const float not_a_number = std::numeric_limits<float>::quiet_NaN();
		const float infinity     = std::numeric_limits<float>::infinity();
		check(!Orbit_Camera::look_at({ 1.0f, 2.0f, 3.0f }, { 1.0f, 2.0f, 3.0f }), "a position at the target is refused");
		check(!Orbit_Camera::look_at({ 0.0f, 40.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }), "a view straight down is refused");
		check(!Orbit_Camera::look_at({ 0.0f, -40.0f, 0.1f }, { 0.0f, 0.0f, 0.0f }), "a view too close to straight up is refused");
		check(!Orbit_Camera::look_at({ not_a_number, 0.0f, 40.0f }, { 0.0f, 0.0f, 0.0f }), "a position that is not a number is refused");
		check(!Orbit_Camera::look_at({ 0.0f, 0.0f, 40.0f }, { 0.0f, infinity, 0.0f }), "an infinite target is refused");
		check(!Orbit_Camera::look_at({ 0.0f, 0.0f, 1000.5f }, { 0.0f, 0.0f, 0.0f }), "a coordinate beyond the limit is refused");
		check(Orbit_Camera::look_at({ 0.0f, 0.0f, 1000.0f }, { 0.0f, 0.0f, 0.0f }).has_value(), "a coordinate at the limit is accepted");
	}
} // namespace

int main()
{
	test_front();
	test_look_at();

	if (failures > 0)
	{
		std::cerr << "[ERROR::ORBIT_CAMERA_TEST::main] " << failures << " check(s) failed" << std::endl;
		return 1;
	}

	std::cout << "[SUCCESS::ORBIT_CAMERA_TEST::main] All the checks of the camera view passed" << std::endl;
	return 0;
}
