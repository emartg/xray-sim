/*
 * Xray_Display.h
 * This file defines how an X-ray image is shown on the screen. The image holds the energy fluence that reaches each pixel of the
 * detector; the screen needs a grey value between 0 and 255. The conversion is relative to the unattenuated beam, whose value comes
 * with the image, and not to the brightest pixel, which is attenuated too when an object covers the whole detector: the
 * transmission of a pixel is its value divided by the one of the beam, and it is shown as it is (linear) or by its logarithm (the objects
 * of very different attenuation are all visible), and optionally inverted (negative, as a radiograph is usually read). The image can be
 * shown as seen from the detector, looking back at the source, or as seen from the source, looking along the beam (the mirror image of the
 * first). It has no dependency on OpenGL, on the Engine, or on the X-ray library, so it is unit tested.
 */

#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "xray/Xray_Types.h"

enum class Xray_Display_Mode
{
	LINEAR,     // the grey value is the transmission: 0 black (nothing reaches the pixel), 1 white (the beam is not attenuated)
	LOGARITHMIC // the grey value is 1 + log10(transmission) / DECADES, so the range from 10^-DECADES to 1 goes from black to white
};

struct Xray_Display_Settings
{
	Xray_Display_Mode mode{ Xray_Display_Mode::LOGARITHMIC };
	bool              is_negative{ false }; // true: the grey value is inverted (the attenuating objects are bright)
	bool is_seen_from_source{ false }; // true: seen from the source, looking along the beam; false: seen from the detector, looking back
};

namespace Xray_Display
{
	// Number of decades of transmission shown by the logarithmic mode (the transmission of 0.01 is black)
	constexpr float DECADES{ 2.0f };

	// Returns the transmission of a value (the value divided by the one of the unattenuated beam), between 0 and 1. A value that is not
	// finite, negative, or zero, and any value if the one of the beam is not positive, has transmission 0
	float get_transmission(float value, float beam_value);

	// Returns the grey value (0 to 255) of a transmission (between 0 and 1) for the settings
	std::uint8_t get_grey_value(float transmission, const Xray_Display_Settings& settings);

	// Converts the image to grey values, one byte per pixel, in the order of the image (row by row, the first row is the bottom of
	// the detector), relative to the unattenuated beam (Xray_Image::beam_value)
	std::vector<std::uint8_t> convert_to_grey(const Xray_Image& image, const Xray_Display_Settings& settings);

	// Returns the texture coordinates of the top-left and of the bottom-right corners of the image as it is drawn: u0, v0, u1, v1. The
	// grey values are stored with the first row at the bottom of the detector and the first column at the left of the image seen from
	// the detector, so the image is always flipped vertically, and also horizontally when it is seen from the source
	std::array<float, 4> get_texture_corners(const Xray_Display_Settings& settings);
} // namespace Xray_Display
