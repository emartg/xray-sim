## CMakeLists.txt for the simulator application (XRSim)

# Collect header and source files of the application (the libraries have their own directories)
set(HEADERS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/app)
file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS ${HEADERS_DIR}/*.h*)

set(SOURCES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/app)
file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS ${SOURCES_DIR}/*.cpp)

# The X-ray view is part of the X-ray part of the simulator
if(NOT XRSIM_BUILD_XRAY)
	list(FILTER SOURCES EXCLUDE REGEX "Xray_View[.]cpp$")
endif()

# The library that describes the scenes (shapes, materials, and objects)
add_subdirectory(scene)

# The library that converts an X-ray image to the grey values that the screen shows
add_subdirectory(display)

# The library that adapts gVirtualXRay to the simulator
if(XRSIM_BUILD_XRAY)
	add_subdirectory(xray)
endif()

# Create the executable (headers and sources are listed so the IDEs display them), linked only against
# the Platform library of the Engine (which provides the Core library)
add_executable(XRSim ${SOURCES} ${HEADERS})
target_link_libraries(XRSim PRIVATE Engine::Platform XRSim::Scene XRSim::Display)

# Copy the runtime dependencies (DLLs) beside the executable (MinGW only, see the function of the Engine)
engine_stage_runtime_dependencies(XRSim)

# The X-ray part: the application uses the adapter of gVirtualXRay
if(XRSIM_BUILD_XRAY)
	target_link_libraries(XRSim PRIVATE XRSim_Xray)
	target_compile_definitions(XRSim PRIVATE XRSIM_HAS_XRAY)

	# The DLL of xraylib (a shared library on Windows, bundled with gVirtualXRay) is copied once beside the executables
	# of the simulator, by a target that they depend on. If each executable copied it in its own post-build step, the two
	# copies could run at the same time (the executables are in the same folder and are linked in parallel), and one of
	# them would fail with "permission denied" because the other has the file open
	if(WIN32 AND XRAYLIB_SHARED_LIB_PATH)
		# The folder is created first: with the Visual Studio generators the folder of the configuration (bin/Debug) does not exist
		# when this target runs, and the copy would create a file with that name
		add_custom_target(XRSim_Xraylib_Dll
			COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:XRSim>
			COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XRAYLIB_SHARED_LIB_PATH} $<TARGET_FILE_DIR:XRSim>
			COMMENT "Copying the DLL of xraylib beside the executables")
		add_dependencies(XRSim XRSim_Xraylib_Dll)
	endif()
endif()

# Organize files into source groups for Visual Studio
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${HEADERS} ${SOURCES})

# Smoke test: create a window, render a few frames, and exit.
# It fails if the executable exits with an error code or prints an error message (the pattern is a character
# class, so that it needs no escape sequence).
# It needs an OpenGL 4.5 display (e.g., xvfb-run with Mesa on Linux)
if(XRSIM_BUILD_TESTS)
	add_test(NAME XRSim_Smoke_Test COMMAND XRSim --frames 60)
	set_tests_properties(XRSim_Smoke_Test PROPERTIES
		LABELS smoke
		FAIL_REGULAR_EXPRESSION "[[]ERROR"
		TIMEOUT 300
	)

	# An invalid argument must be rejected before the window is created (no display is needed)
	add_test(NAME XRSim_Invalid_Argument_Test COMMAND XRSim --frames 0)
	set_tests_properties(XRSim_Invalid_Argument_Test PROPERTIES
		LABELS smoke
		WILL_FAIL TRUE
		TIMEOUT 60
	)

	# Files that cannot be opened as a model: the simulator must say why, and not crash (a crash prints no reason). They need an OpenGL
	# 4.5 display, because the Engine reads the files
	set(TEST_MODELS_DIR ${CMAKE_CURRENT_BINARY_DIR}/test_models)
	file(WRITE ${TEST_MODELS_DIR}/not_a_model.obj "This is a text\n")
	add_test(NAME XRSim_Missing_Model_Test COMMAND XRSim --frames 1 --model ${TEST_MODELS_DIR}/missing.obj)
	set_tests_properties(XRSim_Missing_Model_Test PROPERTIES
		LABELS smoke
		PASS_REGULAR_EXPRESSION "ERROR::MAIN::main. There is no file"
		TIMEOUT 60
	)
	add_test(NAME XRSim_Invalid_Model_Test COMMAND XRSim --frames 1 --model ${TEST_MODELS_DIR}/not_a_model.obj)
	set_tests_properties(XRSim_Invalid_Model_Test PROPERTIES
		LABELS smoke
		PASS_REGULAR_EXPRESSION "ERROR::MAIN::main. .*not_a_model.obj' is not a model"
		TIMEOUT 60
	)

	# Self-test of the X-ray library: in the first frame, on the context of the window, it computes the X-ray image of
	# a cube of water and checks it and the state of OpenGL. It needs an OpenGL 4.5 display, like the smoke test
	if(XRSIM_BUILD_XRAY)
		# Test of the X-ray view: in the first frame, it computes the X-ray image of the default scene and checks that each
		# object attenuates the beam where it projects and that the corners are not attenuated; then it changes the material of an
		# object and deletes the node of another one, as the user does, and checks that the Engine's nodes, the scene, and the X-ray
		# image follow; it removes objects of the scene and adds them again, and checks the same; it adds a model with several parts and
		# checks its image, its materials, and its transform; it clicks at the centre of the 3D
		# view and checks which object is selected; and it orbits the camera of the 3D view about that object, pans it, and dollies
		# it, and checks where the Engine's camera is; it checks that the tube, the detector, and the edges of the beam are drawn
		# where the setup puts them, follow another setup, and can be hidden; and it clicks through the volume of the beam from
		# beside it; and it turns the single X-ray view on and checks that it covers the 3D view for the mouse (the Engine answers a
		# click in the next frame, and the single view is drawn in the next frame, so the test runs eight frames, and it passes only
		# when the last check reports its success). The smoke test above shows the image too, without checking it
		add_test(NAME XRSim_Xray_View_Test COMMAND XRSim --frames 8 --xray-view-test)
		set_tests_properties(XRSim_Xray_View_Test PROPERTIES
			LABELS smoke
			PASS_REGULAR_EXPRESSION "SUCCESS::SIMULATOR_GUI::run_single_view_test"
			FAIL_REGULAR_EXPRESSION "[[]ERROR"
			TIMEOUT 300
		)

		# Test of the model files: after the first image, it writes a file with two closed spheres of two materials, opens it, and checks
		# the X-ray image against the law of Beer-Lambert, also after a change of a material and of the position, and the deletion; the
		# same check must fail with a file that has only one of the spheres. Then it opens files through the window that opens a model,
		# which works in several frames, so the test runs sixty, and it passes only when that last check reports its success
		add_test(NAME XRSim_Model_File_Test COMMAND XRSim --frames 60 --model-test)
		set_tests_properties(XRSim_Model_File_Test PROPERTIES
			LABELS smoke
			PASS_REGULAR_EXPRESSION "SUCCESS::SIMULATOR_GUI::run_model_window_test"
			FAIL_REGULAR_EXPRESSION "[[]ERROR"
			TIMEOUT 300
		)

		# Test of the options --model and --model-unit: a box of 3 by 4 by 5 cm without its lid. The size must be right, and a warning
		# must say that its surface is not closed (10 triangles and 4 open edges)
		file(WRITE ${TEST_MODELS_DIR}/open_box.obj
			"v 0 0 0\nv 3 0 0\nv 3 4 0\nv 0 4 0\nv 0 0 5\nv 3 0 5\nv 3 4 5\nv 0 4 5\n"
			"f 1 4 3 2\nf 5 6 7 8\nf 1 2 6 5\nf 2 3 7 6\nf 1 5 8 4\n")
		add_test(NAME XRSim_Open_Model_Test COMMAND XRSim --frames 2 --model ${TEST_MODELS_DIR}/open_box.obj --model-unit cm)
		set_tests_properties(XRSim_Open_Model_Test PROPERTIES
			LABELS smoke
			PASS_REGULAR_EXPRESSION "1 part, 10 triangles, 3 by 4 by 5 cm.*its surface is not closed .4 open edges"
			FAIL_REGULAR_EXPRESSION "[[]ERROR"
			TIMEOUT 300
		)

		# Test of the option --model with a Collada file and without --model-unit: a closed tetrahedron of 6 by 4 by 2 cm, whose file says
		# that it is in centimetres. Assimp brings such a file to metres, so the size is right only if the simulator takes it in metres
		file(WRITE ${TEST_MODELS_DIR}/tetrahedron.dae [[<?xml version="1.0"?>
<COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.1">
<asset><unit name="centimeter" meter="0.01"/><up_axis>Y_UP</up_axis></asset>
<library_geometries><geometry id="shape"><mesh>
<source id="points"><float_array id="values" count="12">0 0 0 6 0 0 0 4 0 0 0 2</float_array>
<technique_common><accessor source="#values" count="4" stride="3">
<param name="X" type="float"/><param name="Y" type="float"/><param name="Z" type="float"/></accessor></technique_common></source>
<vertices id="corners"><input semantic="POSITION" source="#points"/></vertices>
<triangles count="4"><input semantic="VERTEX" source="#corners" offset="0"/><p>0 2 1 0 1 3 0 3 2 1 2 3</p></triangles>
</mesh></geometry></library_geometries>
<library_visual_scenes><visual_scene id="scene"><node><instance_geometry url="#shape"/></node></visual_scene></library_visual_scenes>
<scene><instance_visual_scene url="#scene"/></scene>
</COLLADA>
]])
		add_test(NAME XRSim_Collada_Model_Test COMMAND XRSim --frames 2 --model ${TEST_MODELS_DIR}/tetrahedron.dae)
		set_tests_properties(XRSim_Collada_Model_Test PROPERTIES
			LABELS smoke
			PASS_REGULAR_EXPRESSION "1 part, 4 triangles, 6 by 4 by 2 cm"
			FAIL_REGULAR_EXPRESSION "[[]ERROR"
			TIMEOUT 300
		)

		# The same file in a zip file (.zae), which Assimp opens too: its size must be the same
		execute_process(COMMAND ${CMAKE_COMMAND} -E tar cf tetrahedron.zae --format=zip tetrahedron.dae
			WORKING_DIRECTORY ${TEST_MODELS_DIR}
			COMMAND_ERROR_IS_FATAL ANY
		)
		add_test(NAME XRSim_Zipped_Collada_Model_Test COMMAND XRSim --frames 2 --model ${TEST_MODELS_DIR}/tetrahedron.zae)
		set_tests_properties(XRSim_Zipped_Collada_Model_Test PROPERTIES
			LABELS smoke
			PASS_REGULAR_EXPRESSION "1 part, 4 triangles, 6 by 4 by 2 cm"
			FAIL_REGULAR_EXPRESSION "[[]ERROR"
			TIMEOUT 300
		)

		add_test(NAME XRSim_Xray_Self_Test COMMAND XRSim --frames 3 --xray-self-test)
		set_tests_properties(XRSim_Xray_Self_Test PROPERTIES
			LABELS smoke
			PASS_REGULAR_EXPRESSION "SUCCESS::SIMULATOR_GUI::run_xray_self_test"
			FAIL_REGULAR_EXPRESSION "[[]ERROR"
			TIMEOUT 300
		)
	endif()
endif()
