# Build Instructions

This document explains how to build and run the simulator (`XRSim`). The simulator builds the engine as a
subdirectory, so the details of the prerequisites, the dependencies of the engine, and the troubleshooting of
the platforms are in the [engine's build instructions](https://github.com/emartg/opengl-graphics-engine/blob/v0.10.0/docs/build_instructions.md); this document
only covers what is specific to this repository. The simulator also builds the core library of the
gVXR submodule, the copy of gVirtualXRay (the X-ray part, option `XRSIM_BUILD_XRAY`, on by default with every compiler: GCC, Clang, MinGW, and MSVC). On
Linux its dependencies are the system packages, and on Windows they are built by vcpkg, like the engine's.

## Prerequisites

- **Operating System:** Windows or Linux, on x86-64 (gVirtualXRay has the prebuilt xraylib of these two only; `-DXRSIM_BUILD_XRAY=OFF` builds without it). macOS is not supported, since it only provides OpenGL up to 4.1.
- **GPU and drivers:** OpenGL 4.5 core profile support (a recent Mesa on Linux is enough, including the `llvmpipe` software renderer).
- **Compiler:** MSVC from Visual Studio 2022/2026, or GCC from a MinGW installation on Windows; GCC or Clang on Linux. The code is built as C++23, the standard of gVirtualXRay and of the Engine. The continuous integration uses GCC 13.3 and Clang 18.1 (Ubuntu 24.04), MSVC 14.51 (Visual Studio 2026) with Ninja, and MinGW GCC 15.2.
- **CMake:** 3.26 or newer (the minimum of gVirtualXRay), which also covers the presets in `CMakePresets.json`.
- **vcpkg (Windows):** a Git clone of [vcpkg](https://github.com/microsoft/vcpkg), with the `VCPKG_ROOT` environment variable pointing to it.
- **Git:** to clone the repository and its submodules.

## Getting the Sources

The engine and gVirtualXRay are Git submodules, so clone the repository with its submodules (see the [README](../README.md)), or fetch them afterwards:

```
git submodule update --init engine gvirtual-xray
```

CMake stops with a message if the engine, or gVirtualXRay when the X-ray part is on, is missing.

## The Submodules Must Be at the Recorded Commits

The repository records one commit for each submodule (the pin), but the build uses the contents of the folders `engine/` and `gvirtual-xray/`, whatever commit is checked out in them. So that what is built is what the repository says, CMake compares, when it configures, the commit checked out in each folder (gVirtualXRay only when the X-ray part is on) with the one that the index of the repository records for it (`git ls-files -s <folder>`), and stops with a message that names the folder, both commits, and the two ways out if they differ (see Troubleshooting):

- Go back to the recorded commit: `git -C engine switch --detach <the recorded commit>`, which the message gives in full (commit the work in the folder first, or move it to a separate clone: Git refuses to switch over it).
- Move the pin on purpose: `git add engine` and commit it. The index is compared, not the last commit, so a new pin can be tried after `git add` and before the commit.

To configure anyway, for example to try another version without recording it, add `-DXRSIM_ALLOW_UNPINNED_SUBMODULES=ON` (off by default): the stop becomes a warning with the same message. The check compares commits, not the files, so a folder with uncommitted work at the recorded commit passes. It is skipped, with a status message, when it cannot be made: Git is not available, the sources are not a Git checkout (for example, a source archive), a submodule was not fetched, or the repository records no commit for it.

Keep `engine/` and `gvirtual-xray/` at the recorded commits: to work on the Engine or on gVirtualXRay, use a separate clone of its repository, not these folders, so that a build of the simulator never meets another commit. `git submodule status` shows a `+` at the start of the line of a folder that is at another commit (see Troubleshooting for the commands that put it back).

## Dependencies

The dependencies are the ones of the engine, declared in the `vcpkg.json` manifest of this repository (vcpkg manifest mode), plus the ones of gVirtualXRay:

- **Windows (every preset):** vcpkg builds and installs them into the build directory during the first configuration, for the triplet of the preset: `x64-windows` with MSVC and `x64-mingw-dynamic` with MinGW, the standard triplets of vcpkg (every package, GLEW included, is a shared library; the simulator asks gVirtualXRay for a shared GLEW with `GLEW_USE_STATIC_LIBS OFF`). The MinGW one is replaced by the file of the same name in `cmake/vcpkg_triplets` (an overlay of the presets), which keeps the `PATH` out of the hash (ABI) of the packages: vcpkg needs the `PATH` to find the compiler, but with the triplet of vcpkg any difference in it (another terminal, VS Code started from another shell, a runner of the continuous integration) changes the hash of every package, and vcpkg builds them all again instead of restoring them. The first configuration takes a long time, and vcpkg stores the built packages in its binary cache for the next ones.
- **Linux:** the system packages. On Ubuntu:

```
sudo apt-get install ninja-build libglfw3-dev libassimp-dev libglm-dev nlohmann-json3-dev libgl-dev \
  libglu1-mesa-dev libegl-dev libglew-dev libtiff-dev libfreetype-dev zlib1g-dev libboost-dev libpng-dev libbz2-dev
```

gVirtualXRay is built with these system packages and with its own copy of xraylib. A missing package is not an error: gVirtualXRay would build that dependency from sources instead (and download it), so check that no line of the configuration log starts with `-- Build` followed by the name of a library. Pass `-DXRSIM_BUILD_XRAY=OFF` to build only the engine and the application.

The dependencies of the engine can change when the pinned version of the engine changes (the manifest and the package list above are kept in sync with the pinned version).

## Building and Running

Use one of the presets of `CMakePresets.json`. The names are the same as the engine's: `ninja-msvc-debug`, `ninja-msvc-release`, `vs2022-msvc-*`, `vs2026-msvc-*`, `mingw-gcc-vcpkg-*` (Windows), and `ninja-gcc-*`, `ninja-clang-*` (Linux). The `vs2022-msvc-*` presets need Visual Studio 2022 and the `vs2026-msvc-*` presets need Visual Studio 2026: without that version, the configuration stops with `could not find any instance of Visual Studio`, so use the presets of the version that is installed. Each group of presets needs its own environment, so use a new PowerShell for each group (an environment that one group leaves, such as MinGW first on the `PATH` or the variables of the developer shell, spoils the next).

The Ninja presets with MSVC need an x64 Visual Studio developer environment, in which `cl` is found. A plain PowerShell does not have it, and VS Code's CMake panel and integrated terminal may not have it either (they did not in our checks): configure these presets from a PowerShell in which you entered the developer environment, or use a Visual Studio preset, which finds its compiler without it. Entering the developer environment points `VCPKG_ROOT` to the vcpkg of Visual Studio, so put your own back (see Troubleshooting):

```powershell
# Windows (Ninja and MSVC): enter the x64 developer environment, then configure, build, and run
$vsPath = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
Import-Module "$vsPath\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vsPath -SkipAutomaticLocation -DevCmdArguments "-arch=x64 -host_arch=x64"
$env:VCPKG_ROOT = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "User")
if (-not (Get-Command cl -ErrorAction SilentlyContinue)) { throw "cl not found: the developer environment did not load" }
cmake --preset ninja-msvc-debug
cmake --build --preset ninja-msvc-debug
.\out\build\ninja-msvc-debug\bin\XRSim.exe
```

```powershell
# Windows (Visual Studio 2026 generator): no developer environment needed; the executable is in a folder of the configuration
cmake --preset vs2026-msvc-debug
cmake --build --preset vs2026-msvc-debug
.\out\build\vs2026-msvc-debug\bin\Debug\XRSim.exe
```

```powershell
# Windows (MinGW): its bin folder first on the PATH (for the compiler and, at run time, its runtime libraries), and CMake by its
# full path, because MinGW ships a cmake.exe of its own (see Troubleshooting); the folder of MinGW is the one of your installation
$env:PATH = "C:\path\to\mingw64\bin;$env:PATH"
& "C:\Program Files\CMake\bin\cmake.exe" --preset mingw-gcc-vcpkg-debug
& "C:\Program Files\CMake\bin\cmake.exe" --build --preset mingw-gcc-vcpkg-debug
.\out\build\mingw-gcc-vcpkg-debug\bin\XRSim.exe
```

```
# Linux
cmake --preset ninja-gcc-debug
cmake --build --preset ninja-gcc-debug
./out/build/ninja-gcc-debug/bin/XRSim
```

The build presets build every target (the application, the libraries, and the tests when they are on). `XRSim --frames N` renders `N` frames and exits (it is used by the automated tests). `XRSim --view X Y Z TX TY TZ` places the camera of the 3D view at the start, at `X Y Z` looking at `TX TY TZ`, in centimetres (each coordinate within 1000 cm, and the view no closer than 1 degree to the vertical); the mouse moves it from there as usual. For example, `XRSim --view -130 66 103 51 3 12` shows the whole default X-ray setup (the tube, the beam, the objects, and the detector) to the left of the X-ray windows. The button `Open model...` of the `Scene` window opens a model file, and `XRSim --model FILE` opens one at the start in place of the default scene, with its centre at the origin, and `--model-unit mm`, `cm`, or `m` gives the unit of the file: without it, a glTF or a Collada file is taken in metres and the others in millimetres, and the console says the size that results (see the [limitations](limitations.md#formats-units-and-parts)). A model needs about 500 bytes of memory for each triangle while it is opened, and the console warns from about 2 GB. For example, `XRSim --model head.obj --model-unit mm`. In many medical models the Z axis points up: a rotation of -90 degrees about X, in the `Scene` window, stands them up. The executable is at `bin/` in the build directory (`bin/Debug/` or `bin/Release/` with the Visual Studio generators).

## Tests

The tests are built with `-DXRSIM_BUILD_TESTS=ON` (off by default). The first ten are labelled `smoke`:

- `XRSim_Smoke_Test` renders 60 frames, and fails if the exit code is not zero or if a line contains `[ERROR`. It needs an OpenGL 4.5 display (on Linux without one, run it with `xvfb-run -a`, which needs the `xvfb` and `libgl1-mesa-dri` packages).
- `XRSim_Invalid_Argument_Test` checks that an invalid argument is rejected. It needs no display.
- `XRSim_Missing_Model_Test` and `XRSim_Invalid_Model_Test` open a model file that does not exist and one that is not a model, and check that the simulator says why it cannot open them. They need an OpenGL 4.5 display, like the smoke test.
- `XRSim_Model_File_Test` (only with the X-ray part) runs `XRSim --frames 60 --model-test`: after the first image, it writes a model file with two closed spheres of two materials, in millimetres, far from the origin, and in a temporary folder whose name is not in ASCII, and opens it. It checks the names of the parts, that the image is the one of the law of Beer-Lambert (within 2 percent), that it follows a change of the material of one part and of the position, and that the model is deleted; that the same check fails with a file that has only one of the spheres, in centimetres; that a file that does not exist leaves the scene as it was; and that a part with the name of a material of the simulator starts with it, and another one as water. Then it opens files through the window that opens a model, with the methods that its buttons call: a file of 200 MB waits for a confirmation; the window says that it is loading before it reads; a file that does not exist gives the reason; the size follows the unit; a Collada file in millimetres starts in metres, with its right size; Escape leaves the window, and with it a model that is read and not added, and does not close the program; a file that is read again gives its parts the same names; the model takes the place of the objects, or is added beside them, and is selected, with the right image; an open box gives its warning; and the file dialog opens in the folder of the last file. It passes only when that last check succeeds. It needs an OpenGL 4.5 display too.
- `XRSim_Open_Model_Test` (only with the X-ray part) opens a box without its lid with `--model` and `--model-unit cm`, and checks its size and the warning about its open surface. It needs an OpenGL 4.5 display too.
- `XRSim_Collada_Model_Test` and `XRSim_Zipped_Collada_Model_Test` (only with the X-ray part) open a Collada file in centimetres, alone and in a zip file (`.zae`), with `--model` and without `--model-unit`, and check its size. They need an OpenGL 4.5 display too.
- `XRSim_Xray_Self_Test` (only with the X-ray part) runs `XRSim --frames 3 --xray-self-test`: in the first frame, on the OpenGL context of the Engine's window, it computes the X-ray image of a cube of water of 10 cm with a beam of 80 keV, and checks that the cube transmits the beam as the Beer-Lambert law predicts (within 3 percent), that the pixels beside it have the value of the beam, and that the state of OpenGL is the same before and after the computation; then that what the adapter changes in place (the material and the transform of a mesh, the beam, the detector, another number of pixels, and the removal of meshes) gives the image of a new adapter. It needs an OpenGL 4.5 display, like the smoke test.
- `XRSim_Xray_View_Test` (only with the X-ray part) runs `XRSim --frames 8 --xray-view-test`: in the first frame the simulator computes the X-ray image of the default scene, and checks that the corners of the image are not attenuated, that the beam is attenuated where the centre of each object projects on the detector, and that the iron sphere attenuates more than the water sphere; then it changes the setup (a lower energy must attenuate more, a source or a detector with objects behind it must be refused, a detector wholly in the shadow of the water sphere must show it as dark as the first image does, another geometry and detector must resize the adapter in place and give a valid image of the new size, the one of a new adapter, and a free tube, beside and above the scene with the detector rolled, must put the shadow of each object where the projection of the setup says), checks that the image updated in place is the one of a new adapter, and goes back to the first setup. After that it changes the scene as the user does (the material of an object, a position, a rotation, a scale, a sphere on the detector plate, which must be refused, and a node deleted in the Engine) and checks the Engine's nodes, the scene, and the image; it removes the first, a middle, the last, and then every object, and adds them again, and checks that each object has its node, that the X-ray image updated in place is the one of a new adapter, and that a scene without objects has no image and no error; it adds a model with several parts, made in the test (two spheres of different materials in metres, away from the origin, and a mesh that is not made of whole triangles, which must be left out), and checks that its X-ray image is the one of the same spheres as shapes and the one of the law of Beer-Lambert, that a part takes a new material alone, which changes only the pixels behind it, that the parts move, turn, scale, and leave the scene together, and that a model without a node leaves the scene; it clicks at the centre of the 3D view and checks which object is selected; and it moves the camera of the 3D view through the Engine's mouse camera, as the mouse does: it checks that the simulator enables it only over the 3D view, that a drag with the right button turns the camera about that object, which stays where it is on the screen, that a drag with the middle button moves the object with the mouse, that a notch of the wheel takes 15 percent of the distance and that the wheel stops at 5 cm and 50 m, and that nothing moves while the control is disabled or in the single X-ray view, also with a drag that started before it, and it puts the camera back; and it checks that the tube, the detector plate, the four edges, and the volume of the beam are drawn where the setup puts them, follow another setup and another style (a hidden part, colours, a size), are hidden when the display is off, and can be neither selected nor deleted (a deletion keeps them); and, from a view beside and above the beam, it clicks on the aluminium cube inside the beam twice: with the volume of the beam made selectable for the check, the click must select the volume (so it crosses it), and as the display leaves the volume, it must go through it and select the cube; and it turns the single X-ray view on and checks that a window of the GUI covers the whole display behind the other windows, so that a click on the image does not select an object of the hidden 3D view, and that the camera of the 3D view does not move. It runs eight frames and passes only when that last check succeeds. It needs an OpenGL 4.5 display too. The smoke test shows the image as well, without checking it.
- `Submodule_Pin_Guard_Test` (label `unit`) checks the pin guard with small Git repositories that it creates in the build directory: the folder at the recorded commit passes; at another commit the configuration stops with the message that names the folder, both commits, and the two ways out (the command that detaches the folder at the recorded commit, and moving the pin), and no longer tells to put the folder back on a branch; the option turns the stop into a warning; a new pin in the index passes; and the check is skipped without Git, without a Git checkout, with a folder that was not fetched, and with no commit recorded. It needs Git (it is skipped without it) and no display.
- `Scene_Test` (label `unit`) checks the scene library without an OpenGL context: the shapes (closed surfaces, outward triangles, and the volume that each one should enclose, the pyramid of the beam included), the table of materials, and that the default scene gives X-ray meshes in millimetres with the transform of each object applied, the changes of the scene (a material, a position, a rotation, a scale, and a removal, with their limits), the identifiers of the objects, the transform that moves the local meshes for the X-ray library, and the bounds (a turned box and a sphere) that keep the tube outside of the objects, and the objects in front of the tube and of the detector, compared with other methods on many turned objects; and the objects that come from a model file: a cube in a file in metres, centimetres, or millimetres, away from the origin of the file, is where the cube of the scene is, for the X-ray library, for the Engine, and for those checks, the material of a part changes that part only, a part takes the material that its name in the file says, only if the name is exactly the one of the table, and the bounds of a geometry with several parts hold all of them and are refused with a position that is not a finite number.
- `Mesh_Converter_Test` (label `unit`) checks the conversion of a mesh, as a model file gives it, into a mesh for the X-ray library, without an OpenGL context: the vertices with the same position joined (a cube and a sphere with split vertices), the unit, the empty triangles dropped, the report (the open edges of a surface with a hole, of a triangle that faces the other way, and of shifted indices, and the negative volume of a surface that is inside out), and the meshes that are refused.
- `Xray_Setup_Test` (label `unit`) checks the setup of the source and the detector (the default values, the conversion from centimetres to the millimetres of the library, the free tube with the detector that follows the beam, the projection of a point on the detector, the magnification, the corners of the detector plate, and the limits of every value) without an OpenGL context.
- `Camera_Pose_Test` (label `unit`) checks the pose of the camera of the 3D view (its position and angles) without an OpenGL context: its direction (as the Engine's camera computes it from the yaw and the pitch), and the pose from a position at a target that the option `--view` gives, with the views that it refuses.
- `Xray_Display_Test` (label `unit`) checks the conversion of an X-ray image to grey values (the transmission relative to the beam, also when no pixel gets the whole beam, the linear and logarithmic scales, the negative, and the corners of the texture as seen from the detector or from the source), without an OpenGL context.
- `Gvxr_Adapter_Test` (label `unit`, only with the X-ray part) checks that the simulator can use gVirtualXRay: the version is reported and the library creates a mixture of chemical elements, without an OpenGL context.

```
# Linux (the smoke tests need a display: on a machine without one, run ctest under xvfb-run -a)
cmake --preset ninja-gcc-debug -DXRSIM_BUILD_TESTS=ON
cmake --build --preset ninja-gcc-debug
ctest --test-dir out/build/ninja-gcc-debug --output-on-failure --no-tests=error
```

```powershell
# Windows, Ninja and MSVC (in the developer environment, see Building and Running), and MinGW in the same way, with its environment
cmake --preset ninja-msvc-debug -DXRSIM_BUILD_TESTS=ON
cmake --build --preset ninja-msvc-debug
ctest --test-dir out/build/ninja-msvc-debug --output-on-failure --no-tests=error

# Windows, Visual Studio generator: ctest needs the configuration (-C Debug or -C Release)
cmake --preset vs2026-msvc-debug -DXRSIM_BUILD_TESTS=ON
cmake --build --preset vs2026-msvc-debug
ctest --test-dir out/build/vs2026-msvc-debug -C Debug --output-on-failure --no-tests=error
```

`--no-tests=error` makes `ctest` fail when it finds no test (a build folder configured without `-DXRSIM_BUILD_TESTS=ON`) instead of passing. The smoke tests open the window of the simulator for a few frames: do not type while they run, because a key that reaches it can make one fail (see Troubleshooting).

## Code Formatting

The code of `src/` and `tests/` is formatted with clang-format 23.1.1, using the `.clang-format` of the repository. The submodules are excluded (`.clang-format-ignore`). To check the formatting:

```
git ls-files '*.c' '*.cpp' '*.h' '*.hpp' | xargs clang-format --style=file --dry-run --Werror
```

## Continuous Integration

The workflow `.github/workflows/ci.yml` runs on every push to `main` and on every pull request:

- **Format:** the clang-format check above.
- **Submodules:** every build job checks out the Engine and gVirtualXRay at the recorded commits; that step stops after 10 minutes, so a clone that hangs on the network fails the job soon, and "Re-run failed jobs" runs it again.
- **Linux:** the `ninja-gcc-debug` and `ninja-clang-release` presets, with the system packages; it builds and runs the tests under a virtual display (Xvfb) with Mesa's software OpenGL 4.5 renderer.
- **Windows:** the `ninja-msvc-debug` and `mingw-gcc-vcpkg-release` presets, with the dependencies built by vcpkg (stored in a binary cache, with the triplets `x64-windows-ci` and `x64-mingw-dynamic-ci` of `cmake/vcpkg_triplets`, which leave the compiler out of the ABI hash of the packages so that a new build of the compiler in the runner image does not discard the cache; `x64-windows-ci` is also the host triplet, so it does the same for the tools that vcpkg builds for itself; a compiler upgrade does not rebuild a package in the CI, because the key of the cache has the versions of the compiler, of CMake, and of PowerShell (the hash of every package has them); the summary of each job shows how many packages vcpkg restored and the entries of the hash of `zlib` and `vcpkg-cmake`: if the cache does not restore, the entry that differs between two runs is the cause); it builds and runs only the tests that need no display (the invalid argument test, the unit tests of the scene, the setup, the camera, the display, and the pin guard, and the adapter test, because the X-ray part is built in every job), since the runners do not support OpenGL 4.5.

## Troubleshooting

### The pin guard stops the configuration

CMake stops with `The folder 'engine' is not at the commit that this repository records for it` (or `'gvirtual-xray'`). The folder is checked out at another commit than the one that the repository records (for example after a `git switch` or a `git pull` inside it), and the build uses the contents of the folder, not the recorded commit. From the root of the repository, in PowerShell, put the folders at the recorded commits (taken from Git, not from a hash written in a text), delete the build folder, and configure again:

```powershell
git -C engine status --short
git -C gvirtual-xray status --short
git -C engine switch --detach (git rev-parse :engine)
git -C gvirtual-xray switch --detach (git rev-parse :gvirtual-xray)
git submodule status
```

The first two commands must print nothing (otherwise commit the work in that folder first, or better, move it to a separate clone: Git refuses to switch over it), and `git submodule status` must show no `+` at the start of a line. Leave the folders there: the program reads the shaders and the resources of the Engine from `engine/` every time it runs, so an Engine at another commit crashes it at start-up.

`-DXRSIM_ALLOW_UNPINNED_SUBMODULES=ON` turns the stop into a warning, but then what is built is not the version that the repository says it builds (another version of the Engine can need other packages than the ones that `vcpkg.json` and the list above give), so use it only to try another version on purpose.

### `Restored 0 package(s)`: the first configure builds every package

The first configuration of each preset builds the dependencies with vcpkg (10 to 20 minutes) and stores them in its binary cache (`%LOCALAPPDATA%\vcpkg\archives`); later configurations, also in new build folders and with other presets of the same triplet, restore them in seconds (`Restored 38 package(s)`). If a later configuration says `Restored 0 package(s)` and builds everything again, the hash (ABI) of the packages changed. With MinGW the cause was the `PATH`, which the triplet of vcpkg puts in the hash (another terminal, VS Code, or a runner has another `PATH`); the MinGW triplet of this repository leaves it out, and the first configuration after updating builds the packages once more. With MSVC and in the CI the other cause was the compiler hash of the tools that vcpkg builds for itself, which the CI triplets leave out (see Continuous Integration). A compiler upgrade also builds the packages again on a developer's machine, on purpose. To find another cause, configure twice with `-DVCPKG_INSTALL_OPTIONS=--debug`, copy the lines between `<abientries for zlib:` and `</abientries>` of each run, and compare them: the entry that differs is what changed.

### vcpkg waits for a filesystem lock, or the installed folder is inconsistent

Two vcpkg runs on the same vcpkg folder (two terminals, or VS Code and a terminal) wait for each other's lock (`buildtrees\vcpkg-running.lock` in `VCPKG_ROOT`), and the second prints `waiting to take filesystem lock` until the first finishes: wait for it, or stop the other run (Ctrl+C in its terminal) if it is not needed. Never delete the lock file while a vcpkg runs. To see which runs are there:

```powershell
Get-CimInstance Win32_Process | Where-Object Name -match 'vcpkg|cmake' | Select-Object ProcessId, Name, CommandLine | Format-List
```

A run that was interrupted can leave the installed folder of the build inconsistent (packages missing or half installed): delete `out\build\<preset>\vcpkg_installed` and configure again; the packages come back from the binary cache.

### A build folder holds the tools of another compiler, or was configured in the wrong environment

A build folder keeps the tools that its first configuration found in its `CMakeCache.txt`. A folder that was configured with one compiler and then with another, or a `ninja-msvc-*` folder that was first configured without the developer environment (CMake then finds MinGW's `ld.exe` and `ar.exe` on the `PATH`), fails later with `unrecognised emulation mode` or with `cl ... no such file or directory`. To check, look at the tools of the folder (a linker or an archiver of MinGW in an MSVC folder is the cause):

```powershell
Select-String -Path out\build\ninja-msvc-debug\CMakeCache.txt -Pattern '^CMAKE_LINKER|^CMAKE_AR|^CMAKE_CXX_COMPILER:'
```

Delete the whole build folder (`Remove-Item -Recurse -Force out\build\ninja-msvc-debug`) or add `--fresh` to the configuration command, and configure again in the right environment.

### VS Code and a terminal configure the same build folder

A configuration in the terminal starts over from an empty cache, or the next one of VS Code does: VS Code's CMake Tools passes the compiler by its full path, a terminal passes `cl`, and CMake sees another compiler and clears the cache, in the environment of whichever configured last. Use one of them per build folder at a time; for a terminal experiment, use a separate folder, for example `cmake --preset ninja-msvc-debug -B out/build/terminal-msvc-debug`.

### `cl` is not found

The configuration of a Ninja preset with MSVC (`ninja-msvc-debug`, `ninja-msvc-release`) stops with `The CMAKE_C_COMPILER: cl is not a full path and was not found in the PATH`: it needs a Visual Studio developer environment, and `cl` is not in the `PATH` of a plain PowerShell, and may not be in the one of VS Code's CMake panel or integrated terminal either. The Visual Studio presets (`vs2022-msvc-*`, `vs2026-msvc-*`) do not need it. Delete the build folder that the failed configuration left (see the entry above), then, from a PowerShell, enter an x64 developer environment, restore `VCPKG_ROOT` (see the next entry), and stop if `cl` is still not found:

```powershell
$vsPath = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
Import-Module "$vsPath\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vsPath -SkipAutomaticLocation -DevCmdArguments "-arch=x64 -host_arch=x64"
$env:VCPKG_ROOT = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "User")
if (-not (Get-Command cl -ErrorAction SilentlyContinue)) { throw "cl not found: the developer environment did not load" }
```

### `VCPKG_ROOT` points to Visual Studio's own vcpkg

The Visual Studio developer shell sets `VCPKG_ROOT` to the vcpkg that comes with Visual Studio, which failed to build the packages of this repository. Use your own clone of vcpkg (one that contains the `builtin-baseline` commit of `vcpkg.json`): set `VCPKG_ROOT` as a user environment variable, and in a developer shell restore it after entering the shell (`$env:VCPKG_ROOT = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "User")`). Check it with `$env:VCPKG_ROOT` before configuring.

### A download fails with a certificate error (MinGW on the `PATH`)

A new build folder stops while CMake downloads a dependency, with `status 60` and `no trust anchors configured` or a TLS error, while older folders still work. MinGW ships its own `cmake.exe`, built without certificates, and with MinGW's `bin` folder first on the `PATH` a bare `cmake` is that one. Check which one it is (it should be the one of CMake, `C:\Program Files\CMake\bin\cmake.exe`), delete the build folder that failed, and call CMake and CTest by their full path:

```powershell
(Get-Command cmake).Source
& "C:\Program Files\CMake\bin\cmake.exe" --preset mingw-gcc-vcpkg-debug
```

### A program or a test of a MinGW build stops at once with the exit code `0xc0000135`

A DLL is not found, usually the runtime of MinGW (`libstdc++-6.dll` and the others of its `bin` folder). Run the program and `ctest` with MinGW's `bin` folder on the `PATH`, as for the build (see Building and Running).

### `ctest` says `No tests were found` and passes

The tests were not built: the build folder was configured without `-DXRSIM_BUILD_TESTS=ON`. `ctest` returns 0 when it finds no test, so a script goes on; with `--no-tests=error` it fails instead. Configure again with the option, build, and run `ctest` again.

### vcpkg stops: a download `had an unexpected hash`

The configuration stops while vcpkg builds a package, with `download from ... had an unexpected hash` and the expected and the actual SHA512: the archive that the port downloads changed on its host, so the hash that the port records at the `builtin-baseline` of `vcpkg.json` no longer matches (a warm binary cache hides it until the package is built again). It is fixed in the repository, by moving the baseline to the vcpkg commit that fixes the port; until then, an older build folder or the binary cache still has the package. Your vcpkg clone must contain the baseline that `vcpkg.json` names (`git -C $env:VCPKG_ROOT pull`).

### The configuration of gVirtualXRay stops at the download of `gzip` (Windows)

The build of gVirtualXRay compresses its shaders with `gzip`. On Windows, when no `gzip` is on the `PATH`, its configuration downloads one, and it stops with `gzip could not be downloaded from ...` or `The file downloaded from ... is not an archive with bin/gzip.exe` when that download fails or gives another file. Put a `gzip.exe` on the `PATH` (Git for Windows has one, with `msys-2.0.dll`, in `C:\Program Files\Git\usr\bin`; copy both to a folder of their own and add that folder, so that the other tools of Git do not hide yours), or give its path with `-DGZIP_TOOL=<path>`, and configure again: nothing is downloaded then. A build folder that recorded a `gzip` that no longer exists looks for one again at its next configuration.

### The tests crash right after `Creating Core instance...`

The smoke tests (`XRSim_Smoke_Test`, `XRSim_Xray_View_Test`, `XRSim_Xray_Self_Test`) segfault at start-up when `engine/` was switched to another commit after the build, because the program reads the Engine's shaders and resources from that folder at run time. Put the Engine at the recorded commit again (see the first entry) and run the tests again; a rebuild is not needed.

### The tools that the summary shows locally can differ from the ones of the runner

The summary of the CI, and the debug output of vcpkg (`-DVCPKG_INSTALL_OPTIONS=--debug`), list `cmake|<version>` and `powershell|<version>` among the entries of the hash of every package. vcpkg uses the CMake and the PowerShell of the `PATH` only when they are at least the versions that its own tool list pins, and downloads the pinned ones otherwise, so the versions in a log of this PC can differ from the versions in the summary of the runner, and so can the hashes. Compare logs of the same machine: if the versions differ between two runs on the same machine, the `PATH` changed (another CMake or PowerShell comes first), and the packages are built again.

### The tests open a window of the desktop in WSL

In WSL, WSLg sets `WAYLAND_DISPLAY` and has a Wayland socket in `XDG_RUNTIME_DIR`, so GLFW opens a real window on your desktop instead of using the virtual display of `xvfb-run`, and a key that you press in another window reaches the program under test (Escape closes it, and Delete deletes the selected object), which can make a smoke test fail. Unsetting `WAYLAND_DISPLAY` alone is not enough, because the Wayland library then looks for the socket `wayland-0` in `XDG_RUNTIME_DIR`; unset both for the run: `env -u WAYLAND_DISPLAY -u XDG_RUNTIME_DIR xvfb-run -a ctest --test-dir out/build/<preset> --output-on-failure`.