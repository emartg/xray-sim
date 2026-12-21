## CMakeLists.txt for the tests of the libraries of the simulator

# Test of the pin guard (cmake/submodule_pins.cmake): it creates small Git repositories in the build directory and runs the guard on them, so it
# needs Git (it is skipped without it) and no display
add_test(NAME Submodule_Pin_Guard_Test COMMAND ${CMAKE_COMMAND}
	-DGUARD_MODULE=${PROJECT_SOURCE_DIR}/cmake/submodule_pins.cmake
	-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/submodule_pin_guard
	-P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/submodule_pin_guard_test.cmake)
set_tests_properties(Submodule_Pin_Guard_Test PROPERTIES
	LABELS unit
	PASS_REGULAR_EXPRESSION "SUCCESS::SUBMODULE_PIN_GUARD_TEST"
	SKIP_REGULAR_EXPRESSION "SKIPPED"
	FAIL_REGULAR_EXPRESSION "[[]ERROR"
	TIMEOUT 120
)

# Test of the scene library (shapes, materials, and the default scene): it needs no OpenGL context, so it runs on any machine
add_executable(Scene_Test scene/SceneTest.cpp)
target_link_libraries(Scene_Test PRIVATE XRSim::Scene)

add_test(NAME Scene_Test COMMAND Scene_Test)
set_tests_properties(Scene_Test PROPERTIES
	LABELS unit
	FAIL_REGULAR_EXPRESSION "[[]ERROR"
	TIMEOUT 60
)

# Test of the conversion of a mesh for the X-ray library (joined vertices, open edges, and volume): it needs no OpenGL context either
add_executable(Mesh_Converter_Test scene/MeshConverterTest.cpp)
target_link_libraries(Mesh_Converter_Test PRIVATE XRSim::Scene)

add_test(NAME Mesh_Converter_Test COMMAND Mesh_Converter_Test)
set_tests_properties(Mesh_Converter_Test PROPERTIES
	LABELS unit
	FAIL_REGULAR_EXPRESSION "[[]ERROR"
	TIMEOUT 60
)

# Test of the setup of the source and the detector (conversion and limits): it needs no OpenGL context either
add_executable(Xray_Setup_Test scene/XraySetupTest.cpp)
target_link_libraries(Xray_Setup_Test PRIVATE XRSim::Scene)

add_test(NAME Xray_Setup_Test COMMAND Xray_Setup_Test)
set_tests_properties(Xray_Setup_Test PROPERTIES
	LABELS unit
	FAIL_REGULAR_EXPRESSION "[[]ERROR"
	TIMEOUT 60
)

# Test of the pose of the camera of the 3D view (its direction, and the pose from a position at a target of --view): it needs no
# OpenGL context either
add_executable(Camera_Pose_Test scene/CameraPoseTest.cpp)
target_link_libraries(Camera_Pose_Test PRIVATE XRSim::Scene)

add_test(NAME Camera_Pose_Test COMMAND Camera_Pose_Test)
set_tests_properties(Camera_Pose_Test PROPERTIES
	LABELS unit
	FAIL_REGULAR_EXPRESSION "[[]ERROR"
	TIMEOUT 60
)

# Test of the display library (the conversion of an X-ray image to grey values): it needs no OpenGL context either
add_executable(Xray_Display_Test display/XrayDisplayTest.cpp)
target_link_libraries(Xray_Display_Test PRIVATE XRSim::Display)

add_test(NAME Xray_Display_Test COMMAND Xray_Display_Test)
set_tests_properties(Xray_Display_Test PROPERTIES
	LABELS unit
	FAIL_REGULAR_EXPRESSION "[[]ERROR"
	TIMEOUT 60
)

# Test of the adapter of gVirtualXRay (only with the X-ray part): it needs no OpenGL context, so it runs on any machine
if(XRSIM_BUILD_XRAY)
	add_executable(Gvxr_Adapter_Test xray/Gvxr_AdapterTest.cpp)
	target_link_libraries(Gvxr_Adapter_Test PRIVATE XRSim::Xray)

	# Copy the runtime dependencies (DLLs) beside the executable (MinGW only, see the function of the Engine)
	engine_stage_runtime_dependencies(Gvxr_Adapter_Test)

	# The executables of the simulator and of its tests are in the same folder. The DLL of xraylib is copied there once, by a
	# target that the application and this test both depend on (see src/CMakeLists.txt), so that two copies of the file never
	# run at the same time: a copy that finds the file open by another one fails with "permission denied". The function of the
	# Engine above does the same for the DLLs of vcpkg (one copy target per output folder)
	if(TARGET XRSim_Xraylib_Dll)
		add_dependencies(Gvxr_Adapter_Test XRSim_Xraylib_Dll)
	endif()

	add_test(NAME Gvxr_Adapter_Test COMMAND Gvxr_Adapter_Test)
	set_tests_properties(Gvxr_Adapter_Test PROPERTIES
		LABELS unit
		FAIL_REGULAR_EXPRESSION "[[]ERROR"
		TIMEOUT 60
	)
endif()
