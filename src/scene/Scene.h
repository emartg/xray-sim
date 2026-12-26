/*
 * Scene.h
 * This file defines the Scene class, which describes what the simulator shows: a list of objects, each with a shape or a model
 * file, a transform, and a material for each of its parts. The Engine draws it with its forward rendering, and the X-ray library images it,
 * both from the same description, so that they cannot disagree. It has no dependency on OpenGL, on the Engine, or on the X-ray library (it
 * only uses the plain types of the X-ray adapter). The unit of length of a scene is the centimetre.
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "scene/Shape_Data.h"
#include "xray/Xray_Types.h"

enum class Shape_Type
{
	CUBE,
	SPHERE,
	CYLINDER,
	MODEL // the geometry is in a file
};

// The bounds of the geometry of an object, in its local space (without its transform) and in the unit of the geometry: a box along the
// axes, and a sphere around the centre of the box. A long or flat object fills its box better, and a round one its sphere, so the checks
// use both
struct Object_Bounds
{
	std::array<float, 3> centre{ 0.0f, 0.0f, 0.0f };    // of the box and of the sphere
	std::array<float, 3> half_size{ 0.0f, 0.0f, 0.0f }; // half of the size of the box on each axis
	float                radius{ 0.0f };                // of the sphere: the distance to the farthest vertex
};

// A part of an object, with a material of its own. A shape is one part, and a model has one for each of the meshes that its file gives
struct Object_Part
{
	std::string name;                         // in the file (empty for a shape)
	std::size_t material_index{ 0 };          // in Scene_Material_Table
	bool        is_material_assumed{ false }; // nobody chose the material: the file does not say it. A change of the material clears it
};

// An object of the scene: a shape, with its geometry, or a model, whose geometry stays in its file: the scene keeps no copy of it, which
// can be of millions of triangles, and only knows its unit, its bounds, and its parts. The position of a shape is the one of the origin of
// its geometry, and the position of a model is the one of the centre of its bounds, because a file can have its origin far from its body
struct Scene_Object
{
	std::uint64_t            id{ 0 }; // given by the scene that has the object (see Scene::add_object); 0: in no scene yet
	std::string              name;
	Shape_Type               type{ Shape_Type::CUBE };
	Shape_Data               shape;                         // geometry of a shape, in the local space of the object (empty for a model)
	std::string              file_path;                     // of a model (empty for a shape)
	float                    millimetres_per_unit{ 10.0f }; // of the geometry: 10 for the shapes, in centimetres; 1000 for a file in metres
	Object_Bounds            bounds;                       // of the geometry: computed once by the scene for a shape, and given for a model
	std::vector<Object_Part> parts{ Object_Part{} };       // one or more
	std::array<float, 3>     position{ 0.0f, 0.0f, 0.0f }; // in centimetres
	std::array<float, 3>     rotation{ 0.0f, 0.0f, 0.0f }; // Euler angles in degrees (the Engine's convention)
	std::array<float, 3>     scale{ 1.0f, 1.0f, 1.0f };    // apart from the unit, which is not a change of size
};

// What brings the geometry of an object, in its own unit, to its place in the scene, in centimetres: a scale, then a rotation, and then a
// translation, as the nodes of the Engine do
struct Geometry_Transform
{
	std::array<float, 3> position{ 0.0f, 0.0f, 0.0f }; // of the origin of the geometry, in centimetres
	std::array<float, 3> rotation{ 0.0f, 0.0f, 0.0f }; // Euler angles in degrees (the Engine's convention)
	std::array<float, 3> scale{ 1.0f, 1.0f, 1.0f };    // with the unit of the geometry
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
	// Returns the name of a shape type ("Cube", "Sphere", "Cylinder", or "Model")
	static const char* get_shape_type_name(Shape_Type type);

	// Returns the transform of the geometry of an object. For a shape, whose geometry is in centimetres, it is the one of the object. For a
	// model, the scale has the unit of its file too, and the position is the one that puts the centre of its bounds on the object's
	static Geometry_Transform make_geometry_transform(const Scene_Object& object);

	// Returns the bounds of a geometry, given as the vertices of each of its parts, stored with the given number of floats each (the
	// position comes first). They are not finite if a position is not a finite number, so that add_object refuses the object, and empty
	// without vertices
	static Object_Bounds compute_bounds(std::span<const std::span<const float>> vertices_of_parts, std::size_t floats_per_vertex);

	// Returns the size of the box of an object on each of its axes, in centimetres, with its unit and its scale and without its rotation
	static std::array<float, 3> get_size(const Scene_Object& object);

	// Returns the material that all the parts of an object have, or nothing if they have different ones
	static std::optional<std::size_t> get_common_material(const Scene_Object& object);

	// Makes a part of a model file, given its name in the file. If the name is exactly the one of a material of Scene_Material_Table, the
	// part has that material. Otherwise nothing says what it is made of, so it has water, marked as assumed
	static Object_Part make_file_part(const std::string& name);

	// Returns how many parts of an object have a material that was assumed
	static std::size_t count_assumed_materials(const Scene_Object& object);

	// Creates the default scene: a sphere of water, a rotated cube of aluminium, a cylinder of bone, and a small
	// sphere of iron, side by side
	static Scene make_default_scene();

	// Public Methods
	// --------------
	// Adds an object to the scene, after the others, and gives it an identifier (whatever the one it had): a number above 0 that stays
	// the same while the scene changes and that no other object of the scene gets, not even after the object is removed. The index of an
	// object changes when one before it is removed, so what is kept about an object is kept by its identifier. It also computes the
	// bounds of a shape, whose geometry does not change afterwards. Returns the identifier, or 0, without adding the object, if it has no
	// part, a part with a material that does not exist, a unit that is not a positive number, or, for a model, bounds that are not finite
	// or are empty (the checks of the source and of the detector would let it pass everywhere)
	std::uint64_t add_object(Scene_Object object);

	// Changes the material of a part of an object (a shape has one, the part 0). Returns false, and changes nothing, if the object, the
	// part, or the material does not exist
	bool set_part_material(std::size_t object_index, std::size_t part_index, std::size_t material_index);

	// Changes the material of every part of an object. Returns false, and changes nothing, if the object or the material does not exist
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
	// object applied to its vertices and the X-ray material of its part (an empty mesh for a model, whose geometry is not in the scene)
	std::vector<Xray_Mesh> make_xray_meshes() const;

	// Returns the triangle mesh of an object in millimetres, in the local space of the object (no transform applied), for the X-ray
	// library to move it in place with get_xray_transform (an empty mesh if the object does not exist, or for a model, whose geometry is
	// not in the scene)
	Xray_Mesh make_xray_local_mesh(std::size_t object_index) const;

	// Returns the transform of an object for the X-ray library: 16 floats in the column-major order of OpenGL, with the translation in
	// the last column in millimetres, to apply to the positions of make_xray_local_mesh, or to the ones that Mesh_Converter gives for the
	// file of a model: both are in millimetres, so the unit is not in the transform (the identity if the object does not exist)
	std::array<float, 16> get_xray_transform(std::size_t object_index) const;

	// Returns the index of the object with the given identifier, or nothing if the scene has none
	std::optional<std::size_t> find_object_index(std::uint64_t object_id) const;

	// Returns the first object whose bounds contain the point, in centimetres, or null if there is none: the point is inside both the box
	// of the object, moved, turned, and scaled as the object is, and its sphere, enlarged by the largest scale. The tube must stay
	// outside of the objects. The time does not depend on the number of vertices
	const Scene_Object* find_object_around_point(const std::array<float, 3>& point) const;

	// Returns the first object that is not wholly in front of a plane, or null if there is none. The plane goes through the point, and the
	// direction (a unit vector) is perpendicular to it and points to its front; a part of the bounds of the object found is less than
	// the minimum distance, in centimetres, in front of the plane, or behind it. The X-ray library looks at neither end of the beam:
	// - The source, with the direction of the beam: the library projects each vertex along the line through the source, on both sides of
	//   it. An object that is partly behind the source gives a wrong image, and one that is wholly behind it takes its thickness away from
	//   the objects of the same material in front
	// - The detector, with the opposite direction and a minimum distance of 0, because an object can lie on it: the library adds the
	//   thickness of an object behind the detector as if it were in front
	const Scene_Object* find_object_not_in_front(
		const std::array<float, 3>& point,
		const std::array<float, 3>& direction,
		float                       min_distance = MIN_DISTANCE_IN_FRONT) const;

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
