/*
 * Gvxr_Adapter.h
 * This file defines the Gvxr_Adapter class, which is the entry point of the simulator to the gVirtualXRay
 * library. It owns the X-ray renderer, the beam, the detector, and the meshes, and computes the X-ray image of the
 * meshes on the OpenGL context that is current when it is used (the context of the Engine's window).
 * The header includes no header of gVirtualXRay or of the Engine, so that the simulator can use it without the
 * preprocessor definitions or the OpenGL loader of the library (GLEW, which cannot share a file with the Engine's GLAD). The
 * methods report failures with a message instead of throwing exceptions.
 * This is a prototype: the interface will change.
 */

#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>

#include "xray/Xray_Types.h"

class Gvxr_Adapter
{
public:
	// Constructors
	// ------------
	Gvxr_Adapter();
	Gvxr_Adapter(const Gvxr_Adapter&) = delete; // copy constructor (the adapter owns the OpenGL objects of the renderer)

	// Operator overloads
	// ------------------
	Gvxr_Adapter& operator=(const Gvxr_Adapter&) = delete; // copy assignment operator

	// Destructor
	// ----------
	// Releases the renderer (the OpenGL context has to be current, or the objects are leaked by the driver)
	~Gvxr_Adapter();

	// Public Static Methods
	// ---------------------
	// Returns the version of the gVirtualXRay library as "major.minor.patch"
	static std::string get_version();

	// Checks that the gVirtualXRay library works without an OpenGL context (it creates a mixture of chemical
	// elements and verifies its label and its molar mass). Returns an empty string if the check succeeds, or
	// the reason of the failure
	static std::string run_self_check();

	// Public Methods
	// --------------
	// Loads the OpenGL functions of the library on the current context (the Engine has loaded its own already),
	// and initialises the renderer with the beam and the detector. Returns an empty string if it succeeds, or the
	// reason of the failure
	std::string initialise(const Xray_Beam& beam, const Xray_Detector& detector);

	// Adds a mesh to the X-ray scene (its data is copied, and uploaded to the GPU once) as an object that can be moved afterwards
	// (see set_mesh_transform). The mesh gets an identifier, a number above 0 that no other mesh of this adapter gets, not even after
	// the mesh is removed. Returns an empty string if it succeeds, or the reason of the failure (the identifier is then 0)
	std::string add_mesh(const Xray_Mesh& mesh, std::uint32_t& mesh_id);

	// The following functions change what the adapter holds in place, with no new renderer: the next image takes the change. They
	// return an empty string if they succeed, or the reason of the failure

	// Changes the position of the source, the energy, and the number of photons of the beam
	std::string update_beam(const Xray_Beam& beam);

	// Changes the position, the up vector, the pixel size, and the number of pixels of the detector. A new number of pixels
	// initialises the renderer again in place, and keeps the meshes, their transforms, and their materials
	std::string update_detector(const Xray_Detector& detector);

	// Removes a mesh from the X-ray scene and frees its data. The other meshes keep their identifiers, and are not uploaded again
	std::string remove_mesh(std::uint32_t mesh_id);

	// Sets the transform of a mesh: 16 floats in the column-major order of OpenGL, with the translation in the last column, in
	// millimetres, applied to the positions that add_mesh received
	std::string set_mesh_transform(std::uint32_t mesh_id, const std::array<float, 16>& matrix);

	// Changes the material of a mesh
	std::string set_mesh_material(std::uint32_t mesh_id, const Xray_Material& material);

	// Sets to zero the times that add up over the calls (the state guard, the initialisation, the meshes, and the updates), so that
	// the next calls are measured alone. The number of meshes and the times of the last image are kept
	void reset_timings();

	// Computes the X-ray image of the meshes, with the value that the beam has without them. The state of OpenGL (framebuffers, viewport,
	// program, vertex array, buffers, textures, and the depth, blend, cull, and scissor settings) is the same before and after the call.
	// Returns an empty string if it succeeds, or the reason of the failure
	std::string compute_image(Xray_Image& image);

	// Getters
	bool get_is_initialised() const;

	// The times that the calls of the adapter took (see Xray_Timings)
	const Xray_Timings& get_timings() const;

private:
	// Private Attributes
	// ------------------
	struct Implementation; // the objects of the library, hidden from the header
	std::unique_ptr<Implementation> implementation;
};
