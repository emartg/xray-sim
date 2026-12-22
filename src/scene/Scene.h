/*
 * Scene.h
 * This file defines the Scene class, which describes what the simulator shows: a list of objects, each with a shape, a
 * transform, and a material. The Engine draws it with its forward rendering, and the X-ray library images it, both
 * from the same description, so that they cannot disagree. It has no dependency on OpenGL, on the Engine, or on the
 * X-ray library (it only uses the plain types of the X-ray adapter).
 * The unit of length of a scene is the centimetre.
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "scene/Shape_Data.h"
#include "xray/Xray_Types.h"

enum class Shape_Type
{
	CUBE,
	SPHERE,
	CYLINDER
};

// The bounds of the geometry of an object, in its local space (without its transform): a box along the axes, and a sphere around the
// centre of the box. A long or flat object fills its box better, and a round one its sphere, so the checks use both
struct Object_Bounds
{
	std::array<float, 3> centre{ 0.0f, 0.0f, 0.0f };    // of the box and of the sphere, in centimetres
	std::array<float, 3> half_size{ 0.0f, 0.0f, 0.0f }; // half of the size of the box on each axis
	float                radius{ 0.0f };                // of the sphere: the distance to the farthest vertex
};

struct Scene_Object
{
	std::uint64_t        id{ 0 }; // given by the scene that has the object (see Scene::add_object); 0: in no scene yet
	std::string          name;
	Shape_Type           type{ Shape_Type::CUBE };
	Shape_Data           shape;                        // geometry, in the local space of the object
	Object_Bounds        bounds;                       // of the geometry, computed once by the scene (see Scene::add_object)
	std::array<float, 3> position{ 0.0f, 0.0f, 0.0f }; // in centimetres
	std::array<float, 3> rotation{ 0.0f, 0.0f, 0.0f }; // Euler angles in degrees (the Engine's convention)
	std::array<float, 3> scale{ 1.0f, 1.0f, 1.0f };
	std::size_t          material_index{ 0 }; // in Scene_Material_Table
};

class Scene
{
public:
	// Public Constants
	// ----------------
	static constexpr float MILLIMETRES_PER_UNIT{ 10.0f }; // the unit of a scene is the centimetre

	// The limits of the transform of an object. They only keep the scene valid (the objects stay near the tube, and a scale is positive:
	// a negative one would turn the triangles inside out); they carry no clinical meaning
	static constexpr float MIN_POSITION{ -50.0f }, MAX_POSITION{ 50.0f };   // on each axis, in centimetres
	static constexpr float MIN_ROTATION{ -180.0f }, MAX_ROTATION{ 180.0f }; // on each axis, in degrees
	static constexpr float MIN_SCALE{ 0.1f }, MAX_SCALE{ 5.0f };            // on each axis

	// The shortest distance from the source to an object along the beam, in centimetres (see find_object_not_in_front). It only keeps the
	// projection of the vertices finite, and carries no clinical meaning
	static constexpr float MIN_DISTANCE_IN_FRONT{ 0.1f };

	// Public Static Methods
	// ---------------------
	// Returns the name of a shape type ("Cube", "Sphere", or "Cylinder")
	static const char* get_shape_type_name(Shape_Type type);

	// Creates the default scene: a sphere of water, a rotated cube of aluminium, a cylinder of bone, and a small
	// sphere of iron, side by side
	static Scene make_default_scene();

	// Public Methods
	// --------------
	// Adds an object to the scene, after the others, and gives it an identifier (whatever the one it had): a number above 0 that stays
	// the same while the scene changes and that no other object of the scene gets, not even after the object is removed. The index of an
	// object changes when one before it is removed, so what is kept about an object is kept by its identifier. It also computes the
	// bounds of the object, whose geometry does not change afterwards. Returns the identifier
	std::uint64_t add_object(Scene_Object object);

	// Changes the material of an object. Returns false, and changes nothing, if the object or the material does not exist
	bool set_object_material(std::size_t object_index, std::size_t material_index);

	// Removes an object (the ones after it move one place down). Returns false, and changes nothing, if it does not exist
	bool remove_object(std::size_t object_index);

	// Change the position (in centimetres), the rotation (Euler angles in degrees), or the scale of an object. Every value is put
	// within its limits first (a value that is not a number goes to the lower limit). They return false, and change nothing, if the
	// object does not exist. The revision is raised only if the value changes
	bool set_object_position(std::size_t object_index, const std::array<float, 3>& position);
	bool set_object_rotation(std::size_t object_index, const std::array<float, 3>& rotation);
	bool set_object_scale(std::size_t object_index, const std::array<float, 3>& scale);

	// Returns the triangle meshes of the objects for the X-ray library, in millimetres, with the transform of each
	// object applied to its vertices and the X-ray material of its material
	std::vector<Xray_Mesh> make_xray_meshes() const;

	// Returns the triangle mesh of an object in millimetres, in the local space of the object (no transform applied), for the X-ray
	// library to move it in place with get_xray_transform (an empty mesh if the object does not exist)
	Xray_Mesh make_xray_local_mesh(std::size_t object_index) const;

	// Returns the transform of an object for the X-ray library: 16 floats in the column-major order of OpenGL, with the translation in
	// the last column in millimetres, to apply to the positions of make_xray_local_mesh (the identity if the object does not exist)
	std::array<float, 16> get_xray_transform(std::size_t object_index) const;

	// Returns the index of the object with the given identifier, or nothing if the scene has none
	std::optional<std::size_t> find_object_index(std::uint64_t object_id) const;

	// Returns the first object whose bounds contain the point, in centimetres, or null if there is none: the point is inside both the box
	// of the object, moved, turned, and scaled as the object is, and its sphere, enlarged by the largest scale. The tube must stay
	// outside of the objects. The time does not depend on the number of vertices
	const Scene_Object* find_object_around_point(const std::array<float, 3>& point) const;

	// Returns the first object whose bounds touch a rectangle (the detector plate), or null if there is none: the rectangle meets both the
	// box and the sphere of the object. The rectangle is given by its centre, two perpendicular unit vectors along its sides, and its
	// half width and half height, in centimetres
	const Scene_Object* find_object_touching_rectangle(
		const std::array<float, 3>& centre,
		const std::array<float, 3>& right,
		const std::array<float, 3>& up,
		float                       half_width,
		float                       half_height) const;

	// Returns the first object that is not wholly in front of a point (the source) along a direction (a unit vector, the one of the
	// beam), or null if there is none: a part of its bounds is behind the plane through the point that is perpendicular to the direction,
	// or less than MIN_DISTANCE_IN_FRONT in front of it. The X-ray library projects each vertex along the line through the source, on
	// both sides of it: an object that is partly behind the source gives a wrong image, and one that is wholly behind it takes its
	// thickness away from the objects of the same material in front
	const Scene_Object* find_object_not_in_front(const std::array<float, 3>& point, const std::array<float, 3>& direction) const;

	// Getters
	const std::vector<Scene_Object>& get_objects() const { return objects; }

	// Returns a number that grows with every change of the scene, so that the views know that they have to look at it again
	std::uint64_t get_revision() const { return revision; }

private:
	// Private Attributes
	// ------------------
	std::vector<Scene_Object> objects;
	std::uint64_t             next_object_id{ 1 }; // the identifier of the next object that is added
	std::uint64_t             revision{ 0 };
};
