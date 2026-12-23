/*
 * Gvxr_Adapter.cpp
 * This file implements the Gvxr_Adapter class, which is the entry point of the simulator to the gVirtualXRay library.
 * It is the only place that includes the headers of the library (and the OpenGL loader of the library, GLEW).
 */

// GLEW has to be included before any other OpenGL header
#include <GL/glew.h>

#include "xray/Gvxr_Adapter.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <map>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

#include "gVirtualXRay/Context.h"
#include "gVirtualXRay/Mixture.h"
#include "gVirtualXRay/PolygonMesh.h"
#include "gVirtualXRay/SceneGraphNode.h"
#include "gVirtualXRay/ResourceManager.h"
#include "gVirtualXRay/Units.h"
#include "gVirtualXRay/XRayBeam.h"
#include "gVirtualXRay/XRayDetector.h"
#include "gVirtualXRay/XRayRenderer.h"
#include "gVirtualXRay/gVirtualXRayConfig.h"

namespace
{
	// Number of texture units whose 2D texture binding is saved and restored
	constexpr GLuint SAVED_TEXTURE_UNITS{ 8 };

	// Mixed-precision flag of the renderer: every buffer in full precision (the default of the library's own interface)
	constexpr std::uint8_t FULL_PRECISION_FLAG{ 255 };

	// Adds the time between its creation and its destruction to a total, in milliseconds
	class Scoped_Timer
	{
	public:
		explicit Scoped_Timer(double& total_ms) : total_ms{ total_ms }, start{ std::chrono::steady_clock::now() } {}

		Scoped_Timer(const Scoped_Timer&)            = delete;
		Scoped_Timer& operator=(const Scoped_Timer&) = delete;

		~Scoped_Timer() { total_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(); }

	private:
		double&                                     total_ms;
		const std::chrono::steady_clock::time_point start;
	};

	// Returns the milliseconds since the time point
	double get_milliseconds_since(std::chrono::steady_clock::time_point start)
	{
		return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	}

	// Saves the state of OpenGL that the library changes when it is created, and restores it when it is destroyed. The time that it
	// takes (the creation and the destruction) is added to the total that is given
	class Gl_State_Guard
	{
	public:
		// Constructors
		// ------------
		explicit Gl_State_Guard(double& total_ms) : total_ms{ total_ms }
		{
			const Scoped_Timer timer{ total_ms };
			glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_framebuffer);
			glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_framebuffer);
			glGetIntegerv(GL_VIEWPORT, viewport);
			glGetIntegerv(GL_SCISSOR_BOX, scissor_box);
			glGetIntegerv(GL_CURRENT_PROGRAM, &program);
			glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertex_array);
			glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &array_buffer);
			glGetIntegerv(GL_ACTIVE_TEXTURE, &active_texture);
			for (GLuint unit = 0; unit < SAVED_TEXTURE_UNITS; ++unit)
			{
				glActiveTexture(GL_TEXTURE0 + unit);
				glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture_2d[unit]);
			}
			glActiveTexture(static_cast<GLenum>(active_texture));

			is_scissor_test_enabled = glIsEnabled(GL_SCISSOR_TEST);
			is_depth_test_enabled   = glIsEnabled(GL_DEPTH_TEST);
			is_blend_enabled        = glIsEnabled(GL_BLEND);
			is_cull_face_enabled    = glIsEnabled(GL_CULL_FACE);
			is_stencil_test_enabled = glIsEnabled(GL_STENCIL_TEST);
			glGetBooleanv(GL_DEPTH_WRITEMASK, &depth_write_mask);
			glGetBooleanv(GL_COLOR_WRITEMASK, color_write_mask);
			glGetIntegerv(GL_DEPTH_FUNC, &depth_func);
			glGetIntegerv(GL_CULL_FACE_MODE, &cull_face_mode);
			glGetIntegerv(GL_FRONT_FACE, &front_face);
			glGetIntegerv(GL_BLEND_SRC_RGB, &blend_source_rgb);
			glGetIntegerv(GL_BLEND_DST_RGB, &blend_destination_rgb);
			glGetIntegerv(GL_BLEND_SRC_ALPHA, &blend_source_alpha);
			glGetIntegerv(GL_BLEND_DST_ALPHA, &blend_destination_alpha);
			glGetIntegerv(GL_BLEND_EQUATION_RGB, &blend_equation_rgb);
			glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &blend_equation_alpha);
			glGetIntegerv(GL_POLYGON_MODE, polygon_mode);
			glGetFloatv(GL_COLOR_CLEAR_VALUE, clear_color);
			glGetIntegerv(GL_PACK_ALIGNMENT, &pack_alignment);
			glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpack_alignment);

			set_default_state();
		}

		Gl_State_Guard(const Gl_State_Guard&)            = delete;
		Gl_State_Guard& operator=(const Gl_State_Guard&) = delete;

		// Destructor
		// ----------
		~Gl_State_Guard()
		{
			const Scoped_Timer timer{ total_ms };
			glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(draw_framebuffer));
			glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read_framebuffer));
			glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
			glScissor(scissor_box[0], scissor_box[1], scissor_box[2], scissor_box[3]);
			glUseProgram(static_cast<GLuint>(program));
			glBindVertexArray(static_cast<GLuint>(vertex_array));
			glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(array_buffer));
			for (GLuint unit = 0; unit < SAVED_TEXTURE_UNITS; ++unit)
			{
				glActiveTexture(GL_TEXTURE0 + unit);
				glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(texture_2d[unit]));
			}
			glActiveTexture(static_cast<GLenum>(active_texture));

			set_capability(GL_SCISSOR_TEST, is_scissor_test_enabled);
			set_capability(GL_DEPTH_TEST, is_depth_test_enabled);
			set_capability(GL_BLEND, is_blend_enabled);
			set_capability(GL_CULL_FACE, is_cull_face_enabled);
			set_capability(GL_STENCIL_TEST, is_stencil_test_enabled);
			glDepthMask(depth_write_mask);
			glColorMask(color_write_mask[0], color_write_mask[1], color_write_mask[2], color_write_mask[3]);
			glDepthFunc(static_cast<GLenum>(depth_func));
			glCullFace(static_cast<GLenum>(cull_face_mode));
			glFrontFace(static_cast<GLenum>(front_face));
			glBlendFuncSeparate(
				static_cast<GLenum>(blend_source_rgb),
				static_cast<GLenum>(blend_destination_rgb),
				static_cast<GLenum>(blend_source_alpha),
				static_cast<GLenum>(blend_destination_alpha));
			glBlendEquationSeparate(static_cast<GLenum>(blend_equation_rgb), static_cast<GLenum>(blend_equation_alpha));
			glPolygonMode(GL_FRONT_AND_BACK, static_cast<GLenum>(polygon_mode[0]));
			glClearColor(clear_color[0], clear_color[1], clear_color[2], clear_color[3]);
			glPixelStorei(GL_PACK_ALIGNMENT, pack_alignment);
			glPixelStorei(GL_UNPACK_ALIGNMENT, unpack_alignment);

			// the library leaves error flags behind, which would be reported by the next check of the application
			while (glGetError() != GL_NO_ERROR)
			{}
		}

	private:
		// Private Static Methods
		// ----------------------
		// Sets the state of a new context: the library was written for a context that nobody has used, and it does not set
		// every setting that it relies on (e.g., the face culling and the depth test of the Engine's scene would make the
		// thickness of an object wrong)
		static void set_default_state()
		{
			glDisable(GL_SCISSOR_TEST);
			glDisable(GL_DEPTH_TEST);
			glDisable(GL_BLEND);
			glDisable(GL_CULL_FACE);
			glDisable(GL_STENCIL_TEST);
			glDepthMask(GL_TRUE);
			glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
			glDepthFunc(GL_LESS);
			glCullFace(GL_BACK);
			glFrontFace(GL_CCW);
			glBlendFunc(GL_ONE, GL_ZERO);
			glBlendEquation(GL_FUNC_ADD);
			glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
			glPixelStorei(GL_PACK_ALIGNMENT, 4);
			glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		}

		static void set_capability(GLenum capability, GLboolean is_enabled)
		{
			if (is_enabled)
				glEnable(capability);
			else
				glDisable(capability);
		}

		// Private Attributes
		// ------------------
		double&   total_ms;
		GLint     draw_framebuffer{ 0 }, read_framebuffer{ 0 };
		GLint     viewport[4]{}, scissor_box[4]{};
		GLint     program{ 0 }, vertex_array{ 0 }, array_buffer{ 0 }, active_texture{ GL_TEXTURE0 };
		GLint     texture_2d[SAVED_TEXTURE_UNITS]{};
		GLboolean is_scissor_test_enabled{ GL_FALSE }, is_depth_test_enabled{ GL_FALSE }, is_blend_enabled{ GL_FALSE };
		GLboolean is_cull_face_enabled{ GL_FALSE }, is_stencil_test_enabled{ GL_FALSE };
		GLboolean depth_write_mask{ GL_TRUE }, color_write_mask[4]{};
		GLint     depth_func{ GL_LESS }, cull_face_mode{ GL_BACK }, front_face{ GL_CCW };
		GLint     blend_source_rgb{ GL_ONE }, blend_destination_rgb{ GL_ZERO }, blend_source_alpha{ GL_ONE };
		GLint     blend_destination_alpha{ GL_ZERO }, blend_equation_rgb{ GL_FUNC_ADD }, blend_equation_alpha{ GL_FUNC_ADD };
		GLint     polygon_mode[2]{ GL_FILL, GL_FILL };
		GLfloat   clear_color[4]{};
		GLint     pack_alignment{ 4 }, unpack_alignment{ 4 };
	};

	// The numbers of the library are single-precision floats, and its unit of length is set by the factor mm
	gVirtualXRay::RATIONAL_NUMBER to_number(double value)
	{
		return static_cast<gVirtualXRay::RATIONAL_NUMBER>(value * gVirtualXRay::mm);
	}

	gVirtualXRay::VEC3 to_vector(const std::array<double, 3>& array)
	{
		return gVirtualXRay::VEC3{ to_number(array[0]), to_number(array[1]), to_number(array[2]) };
	}

	// Sets the point source and the energy channel of the beam of the library: the position of the source is held by the detector
	// object, and the beam has only the energy and the number of photons. Returns an empty string, or the reason of the failure
	std::string set_beam(gVirtualXRay::XRayDetector& detector, gVirtualXRay::XRayBeam& library_beam, const Xray_Beam& beam)
	{
		detector.setXrayPointSource(to_vector(beam.source_position));
		library_beam.clear();
		if (!library_beam.addChannelPerPixelAtSDD(beam.photons_per_pixel, beam.energy * gVirtualXRay::keV))
		{
			return "The beam has an invalid energy or number of photons";
		}
		return "";
	}

	// Returns the description of an exception that was thrown by the library or by the standard library
	std::string describe_current_exception()
	{
		try
		{
			throw;
		}
		catch (const std::exception& exception)
		{
			return exception.what();
		}
		catch (...)
		{
			return "Unknown exception";
		}
	}
} // namespace

// Objects of the library, which need an OpenGL context to be created, used, and destroyed
struct Gvxr_Adapter::Implementation
{
	// A mesh of the X-ray scene: its geometry, with its material, and the node that the renderer takes, whose transform is the one of
	// the mesh. The node points to the geometry, so it is declared after it, to be destroyed first
	struct Mesh
	{
		std::uint32_t                                 id{ 0 };
		std::unique_ptr<gVirtualXRay::PolygonMesh>    geometry;
		std::unique_ptr<gVirtualXRay::SceneGraphNode> node;
	};

	// Returns the mesh with the given identifier, or the end of the meshes if there is none
	std::vector<Mesh>::iterator find_mesh(std::uint32_t mesh_id)
	{
		return std::find_if(meshes.begin(), meshes.end(), [mesh_id](const Mesh& mesh) { return mesh.id == mesh_id; });
	}

	gVirtualXRay::Context      context; // declared first, so that it is destroyed last; it adopts the context of the Engine's window
	gVirtualXRay::XRayDetector detector;
	gVirtualXRay::XRayBeam     beam;
	gVirtualXRay::XRayRenderer renderer;
	std::vector<Mesh>          meshes;            // in the order in which they were added
	std::uint32_t              next_mesh_id{ 1 }; // the identifier of the next mesh that is added
	unsigned int               width{ 0 }, height{ 0 };
	bool                       is_initialised{ false };
	Xray_Timings               timings;
};

// Constructors
// ------------
Gvxr_Adapter::Gvxr_Adapter() : implementation{ std::make_unique<Implementation>() } {}

// Destructor
// ----------
Gvxr_Adapter::~Gvxr_Adapter()
{
	if (implementation && implementation->is_initialised)
	{
		try
		{
			double         guard_ms{ 0.0 };   // the time of the release is not reported
			Gl_State_Guard guard{ guard_ms }; // the release of the renderer changes the state of OpenGL
			implementation->renderer.release();
			implementation->meshes.clear();
			implementation->context.release(); // the context is the Engine's: only what the library holds is freed
			gVirtualXRay::ResourceManager::getInstance().setGraphicsContext(nullptr);
		}
		catch (...)
		{
			// a destructor must not throw: the objects are left to the driver
		}
	}
}

// Public Static Methods
// ---------------------
std::string Gvxr_Adapter::get_version()
{
	return std::string{ gVirtualXRay_VERSION_MAJOR } + "." + gVirtualXRay_VERSION_MINOR + "." + gVirtualXRay_VERSION_PATCH;
}

std::string Gvxr_Adapter::run_self_check()
{
	// hydrogen, helium, lithium, and beryllium, with the weights used by the tests of the library
	const std::map<int, double> weights{ { 1, 1.0 }, { 2, 2.0 }, { 3, 1.0 }, { 4, 2.0 } };
	const gVirtualXRay::Mixture mixture{ weights };

	if (mixture.getLabel() != "H17He33Li17Be33")
	{
		return "Unexpected label of the mixture: " + mixture.getLabel();
	}

	if (!(mixture.getMolarMass() > 0.0))
	{
		return "The molar mass of the mixture is not positive";
	}

	return "";
}

// Public Methods
// --------------
std::string Gvxr_Adapter::initialise(const Xray_Beam& beam, const Xray_Detector& detector)
{
	if (implementation->is_initialised)
	{
		return "The adapter is already initialised";
	}

	const Scoped_Timer initialise_timer{ implementation->timings.initialise_ms };
	try
	{
		// the library adopts the OpenGL context that is current (the one of the Engine's window): it loads its OpenGL
		// functions (GLEW) and checks the version. It frees what the library holds, so it comes before the renderer is created
		const auto adopt_start = std::chrono::steady_clock::now();
		if (!implementation->context.adoptCurrentContext())
		{
			return "The library could not adopt the current OpenGL context (none is current, or it is older than 3.2)";
		}
		implementation->timings.glew_ms = get_milliseconds_since(adopt_start);

		if (detector.width_in_pixels == 0 || detector.height_in_pixels == 0 || !(detector.pixel_size > 0.0))
		{
			return "The detector has no pixels, or a pixel has no size";
		}

		// the point source and the flat detector
		implementation->detector.setXrayPointSource(to_vector(beam.source_position));
		implementation->detector.setDetectorPosition(to_vector(detector.position));
		implementation->detector.setUpVector(to_vector(detector.up_vector).normal());
		implementation->detector.setNumberOfPixels(gVirtualXRay::Vec2ui{ detector.width_in_pixels, detector.height_in_pixels });
		implementation->detector.setResolutionInUnitsOfLengthPerPixel(
			gVirtualXRay::VEC2{ to_number(detector.pixel_size), to_number(detector.pixel_size) });
		implementation->width  = detector.width_in_pixels;
		implementation->height = detector.height_in_pixels;

		// the monochromatic beam
		if (const std::string reason = set_beam(implementation->detector, implementation->beam, beam); !reason.empty())
		{
			return reason;
		}

		Gl_State_Guard guard{ implementation->timings.guard_ms }; // the initialisation of the renderer creates framebuffers and textures

		// register the adopted context as the graphics context of the library (a context registers itself when it is
		// constructed; this makes sure that it is the one in use)
		gVirtualXRay::ResourceManager::getInstance().setGraphicsContext(&implementation->context);
		const auto renderer_start = std::chrono::steady_clock::now();
		implementation->renderer
			.initialise(gVirtualXRay::XRayRenderer::OPENGL, FULL_PRECISION_FLAG, &implementation->detector, &implementation->beam);
		implementation->timings.renderer_initialise_ms = get_milliseconds_since(renderer_start);
		implementation->renderer.enableArtifactFilteringOnGPU();
		implementation->renderer.useNegativeFilteringFlag(false);
		implementation->is_initialised = true; // the renderer is ready once it has meshes (see compute_image)
	}
	catch (...)
	{
		return describe_current_exception();
	}

	return "";
}

std::string Gvxr_Adapter::add_mesh(const Xray_Mesh& mesh, std::uint32_t& mesh_id)
{
	mesh_id = 0;
	if (!implementation->is_initialised)
	{
		return "The adapter is not initialised";
	}
	if (mesh.positions.empty() || mesh.positions.size() % 3 != 0 || mesh.indices.empty() || mesh.indices.size() % 3 != 0)
	{
		return "The mesh '" + mesh.name + "' needs positions and indices in groups of three";
	}
	for (const std::uint32_t index : mesh.indices)
	{
		if (index >= mesh.positions.size() / 3)
		{
			return "The mesh '" + mesh.name + "' has an index outside of its vertices";
		}
	}

	const Scoped_Timer add_mesh_timer{ implementation->timings.add_meshes_ms };
	try
	{
		Gl_State_Guard guard{ implementation->timings.guard_ms }; // the upload of the mesh changes the buffer bindings

		auto polygon_mesh = std::make_unique<gVirtualXRay::PolygonMesh>();
		polygon_mesh->setInternalData(
			GL_TRIANGLES,
			mesh.positions.data(),
			static_cast<unsigned int>(mesh.positions.size() / 3),
			GL_FLOAT,
			mesh.indices.data(),
			static_cast<unsigned int>(mesh.indices.size()),
			GL_UNSIGNED_INT,
			true,
			GL_STATIC_DRAW);
		polygon_mesh->setCompound(mesh.material.compound);
		polygon_mesh->setDensity(mesh.material.density * gVirtualXRay::g / gVirtualXRay::cm3);

		// the renderer takes the object through a node that the adapter owns, so that the transform of the object can change
		// later without rebuilding the mesh (with a bare mesh, the library wraps it in a node that the adapter cannot reach)
		auto node = std::make_unique<gVirtualXRay::SceneGraphNode>(mesh.name);
		node->setGeometry(polygon_mesh.get());
		const gVirtualXRay::SceneGraphNode* const constant_node = node.get();

		implementation->renderer.addInnerSurface(constant_node);
		implementation->renderer.needUpdateSurfacePerMaterial();
		mesh_id = implementation->next_mesh_id++;
		implementation->meshes.push_back({ mesh_id, std::move(polygon_mesh), std::move(node) });
		implementation->timings.mesh_count = static_cast<unsigned int>(implementation->meshes.size());
	}
	catch (...)
	{
		mesh_id = 0;
		return describe_current_exception();
	}

	return "";
}

std::string Gvxr_Adapter::remove_mesh(std::uint32_t mesh_id)
{
	const auto removed = implementation->find_mesh(mesh_id);
	if (removed == implementation->meshes.end())
	{
		return "There is no mesh " + std::to_string(mesh_id);
	}

	const Scoped_Timer update_timer{ implementation->timings.update_ms };
	try
	{
		Gl_State_Guard guard{ implementation->timings.guard_ms }; // the buffers of the mesh are deleted

		// the renderer can only forget all its surfaces at once. It only holds pointers to the nodes, so the others are given to it
		// again at no cost: their geometry stays on the GPU. This comes before the mesh is destroyed, so that it never holds its node
		implementation->renderer.removeInnerSurfaces();
		for (const Implementation::Mesh& mesh : implementation->meshes)
		{
			const gVirtualXRay::SceneGraphNode* const constant_node = mesh.node.get();
			if (mesh.id != mesh_id)
				implementation->renderer.addInnerSurface(constant_node);
		}
		implementation->renderer.needUpdateSurfacePerMaterial();

		// the node goes first, because it points to the geometry (erasing the mesh would assign the next one over it, geometry first)
		removed->node.reset();
		removed->geometry.reset();
		implementation->meshes.erase(removed);
		implementation->timings.mesh_count = static_cast<unsigned int>(implementation->meshes.size());
	}
	catch (...)
	{
		return describe_current_exception();
	}

	return "";
}

std::string Gvxr_Adapter::update_beam(const Xray_Beam& beam)
{
	if (!implementation->is_initialised)
	{
		return "The adapter is not initialised";
	}

	const Scoped_Timer update_timer{ implementation->timings.update_ms };
	try
	{
		return set_beam(implementation->detector, implementation->beam, beam);
	}
	catch (...)
	{
		return describe_current_exception();
	}
}

std::string Gvxr_Adapter::update_detector(const Xray_Detector& detector)
{
	if (!implementation->is_initialised)
	{
		return "The adapter is not initialised";
	}
	if (detector.width_in_pixels == 0 || detector.height_in_pixels == 0 || !(detector.pixel_size > 0.0))
	{
		return "The detector has no pixels, or a pixel has no size";
	}

	const Scoped_Timer update_timer{ implementation->timings.update_ms };
	try
	{
		implementation->detector.setDetectorPosition(to_vector(detector.position));
		implementation->detector.setUpVector(to_vector(detector.up_vector).normal());
		implementation->detector.setResolutionInUnitsOfLengthPerPixel(
			gVirtualXRay::VEC2{ to_number(detector.pixel_size), to_number(detector.pixel_size) });

		// a new number of pixels: the renderer sizes its images again with a second initialise, which keeps the meshes (their
		// transforms and materials), the beam, the detector, and the filtering options (gVirtualXRay's TestDetectorResize). Only an
		// outer surface would have to be added again, and the adapter has none
		if (detector.width_in_pixels != implementation->width || detector.height_in_pixels != implementation->height)
		{
			implementation->detector.setNumberOfPixels(gVirtualXRay::Vec2ui{ detector.width_in_pixels, detector.height_in_pixels });

			Gl_State_Guard guard{ implementation->timings.guard_ms }; // the renderer creates its framebuffers and textures again
			implementation->renderer
				.initialise(gVirtualXRay::XRayRenderer::OPENGL, FULL_PRECISION_FLAG, &implementation->detector, &implementation->beam);
			implementation->renderer.needUpdateSurfacePerMaterial();
			implementation->width  = detector.width_in_pixels;
			implementation->height = detector.height_in_pixels;
		}
	}
	catch (...)
	{
		return describe_current_exception();
	}

	return "";
}

std::string Gvxr_Adapter::set_mesh_transform(std::uint32_t mesh_id, const std::array<float, 16>& matrix)
{
	const auto mesh = implementation->find_mesh(mesh_id);
	if (mesh == implementation->meshes.end())
	{
		return "There is no mesh " + std::to_string(mesh_id);
	}

	// the library reads 16 numbers of its own type: the array is copied as it is, which needs the same type
	static_assert(std::is_same_v<gVirtualXRay::RATIONAL_NUMBER, float>, "The matrix is given to the library as floats");

	const Scoped_Timer update_timer{ implementation->timings.update_ms };
	try
	{
		mesh->node->setLocalTransformation(gVirtualXRay::MATRIX4{ matrix.data() });
	}
	catch (...)
	{
		return describe_current_exception();
	}

	return "";
}

std::string Gvxr_Adapter::set_mesh_material(std::uint32_t mesh_id, const Xray_Material& material)
{
	const auto mesh = implementation->find_mesh(mesh_id);
	if (mesh == implementation->meshes.end())
	{
		return "There is no mesh " + std::to_string(mesh_id);
	}

	const Scoped_Timer update_timer{ implementation->timings.update_ms };
	try
	{
		mesh->geometry->setCompound(material.compound);
		mesh->geometry->setDensity(material.density * gVirtualXRay::g / gVirtualXRay::cm3);
		implementation->renderer.needUpdateSurfacePerMaterial(); // the renderer groups the meshes by material
	}
	catch (...)
	{
		return describe_current_exception();
	}

	return "";
}

void Gvxr_Adapter::reset_timings()
{
	Xray_Timings& timings = implementation->timings;

	timings.guard_ms               = 0.0;
	timings.initialise_ms          = 0.0;
	timings.glew_ms                = 0.0;
	timings.renderer_initialise_ms = 0.0;
	timings.add_meshes_ms          = 0.0;
	timings.update_ms              = 0.0;
}

std::string Gvxr_Adapter::compute_image(Xray_Image& image)
{
	if (!implementation->is_initialised)
	{
		return "The adapter is not initialised";
	}

	try
	{
		Gl_State_Guard guard{ implementation->timings.guard_ms }; // the computation binds its own framebuffers, programs, and textures

		if (!implementation->renderer.isReady())
		{
			return "The X-ray renderer is not ready (it needs a valid detector, beam, and shaders, and at least one mesh)";
		}

		// the commands of the GPU are asynchronous: they are finished before the clock stops, so that the read-back below is only the copy
		const auto computation_start = std::chrono::steady_clock::now();
		implementation->renderer.computeImage(gVirtualXRay::MATRIX4{}, true);
		glFinish();
		implementation->timings.computation_ms = get_milliseconds_since(computation_start);

		const auto read_back_start = std::chrono::steady_clock::now();
		image.width                = implementation->width;
		image.height               = implementation->height;
		image.pixels.assign(static_cast<std::size_t>(image.width) * image.height, 0.0f);
		implementation->renderer.getFBO(XRAY_DETECTOR_ENERGY_FLUENCE_FBO_ID, image.pixels.data(), image.width, image.height);
		implementation->timings.read_back_ms = get_milliseconds_since(read_back_start);

		// the pixels hold the energy that they receive, in MeV: without an object, the photons times their energy (80 for 1000 photons
		// of 80 keV)
		image.beam_value = static_cast<float>(implementation->beam.getTotalEnergy() / gVirtualXRay::MeV);
	}
	catch (...)
	{
		return describe_current_exception();
	}

	return "";
}

// Getters
// -------
bool Gvxr_Adapter::get_is_initialised() const
{
	return implementation->is_initialised;
}

const Xray_Timings& Gvxr_Adapter::get_timings() const
{
	return implementation->timings;
}
