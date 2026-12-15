/*
 * Camera_Pose.cpp
 * This file implements the Camera_Pose struct, which is the pose of the camera of the 3D view.
 */

#include "Camera_Pose.h"

#include <algorithm>
#include <cmath>

#include <glm/glm.hpp>

namespace
{
	glm::vec3 to_vec3(const std::array<float, 3>& values)
	{
		return glm::vec3{ values[0], values[1], values[2] };
	}

	std::array<float, 3> to_array(const glm::vec3& vector)
	{
		return { vector.x, vector.y, vector.z };
	}
} // namespace

// Public Static Methods
// ---------------------
std::optional<Camera_Pose> Camera_Pose::look_at(const std::array<float, 3>& position, const std::array<float, 3>& target)
{
	for (const std::array<float, 3>& point : { position, target })
		for (const float coordinate : point)
			if (!(std::abs(coordinate) <= MAX_COORDINATE)) // also false for a value that is not a number
				return std::nullopt;

	const glm::vec3 offset = to_vec3(target) - to_vec3(position);
	const float     length = glm::length(offset);
	if (length < MIN_LOOK_DISTANCE)
		return std::nullopt;

	// the inverse of get_front: the pitch from the height of the direction, and the yaw from its direction on the plane y = 0
	const glm::vec3 direction = offset / length;
	Camera_Pose     pose;
	pose.position = position;
	pose.yaw      = glm::degrees(std::atan2(direction.z, direction.x));
	pose.pitch    = glm::degrees(std::asin(std::clamp(direction.y, -1.0f, 1.0f)));
	if (pose.pitch < MIN_PITCH || pose.pitch > MAX_PITCH)
		return std::nullopt;
	return pose;
}

// Public Methods
// --------------
std::array<float, 3> Camera_Pose::get_front() const
{
	const float yaw_radians   = glm::radians(yaw);
	const float pitch_radians = glm::radians(pitch);
	return to_array(
		glm::normalize(
			glm::vec3{ std::cos(yaw_radians) * std::cos(pitch_radians),
					   std::sin(pitch_radians),
					   std::sin(yaw_radians) * std::cos(pitch_radians) }));
}
