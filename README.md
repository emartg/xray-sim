# Projectional Radiography Simulator

[![Language](https://img.shields.io/badge/C%2B%2B-23-blue.svg)](https://isocpp.org/)
[![OpenGL](https://img.shields.io/badge/OpenGL-4.5-red.svg)](https://www.opengl.org/)
[![CI](https://github.com/emartg/xray-sim/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/emartg/xray-sim/actions/workflows/ci.yml)
[![CMake](https://img.shields.io/badge/CMake-%E2%89%A53.26-brightgreen.svg)](https://cmake.org/)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)
[![Engine](https://img.shields.io/badge/Engine-v0.9.0-informational.svg)](https://github.com/emartg/opengl-graphics-engine/releases/tag/v0.9.0)
[![gVXR](https://img.shields.io/badge/gVXR-v0.1.0-informational.svg)](https://github.com/emartg/gvirtual-xray/releases/tag/v0.1.0)

Desktop application that uses a custom OpenGL graphics engine, the gVirtualXRay library and ImGui, among other tools and libraries.
It allows radiology professionals and students to test X-ray scanning and imaging in a virtual environment.

## Screenshots

![The main window of the simulator](docs/images/gui/main_window.png)

*The main window with the default scene, started with `--view -130 66 103 51 3 12` (see the [build instructions](docs/build_instructions.md#building-and-running)). The Engine's 3D view shows the whole X-ray setup: the tube, the beam with its edges, the four objects (a water sphere, an aluminium cube, a bone cylinder, and a small iron sphere), and the detector plate. On the right are the X-ray image and its setup.*

| X-ray image | X-ray setup |
|---|---|
| ![The X-ray window](docs/images/gui/xray_window.png) | ![The X-ray setup window](docs/images/gui/xray_setup_window.png) |
| *The X-ray image of the four objects, computed by gVirtualXRay on the Engine's OpenGL context (80 keV, 256 by 128 pixels of 2 mm, logarithmic scale).* | *The setup of the beam and the detector: the energy, the free position and direction of the tube, the source-to-detector distance, the pixels, and the time of each stage of the last image.* |

The captures were taken on a virtual display with software OpenGL (Mesa), so the times that they show are longer than on a graphics card.

## Repository Structure

- `engine/`: Git submodule with the [OpenGL graphics engine](https://github.com/emartg/opengl-graphics-engine) (`Engine::Core` and `Engine::Platform`).
- `gvirtual-xray/`: Git submodule with [gVXR](https://github.com/emartg/gvirtual-xray), a downstream copy of gVirtualXRay, which computes the X-ray images.
- `src/`: the code of the simulator, which connects both: the application (`src/app`), the description of the scenes, the materials, and the X-ray setup (`src/scene`), the conversion of an X-ray image to grey values (`src/display`), and the library that adapts gVirtualXRay (`src/xray`).
- `tests/`: the tests of the simulator's libraries and of its build.
- `cmake/`: the vcpkg triplets of the MinGW presets and of the continuous integration, and the check that the submodules are at the commits that the repository records.
- `CHANGELOG.md`: the changes of the project, version by version.
- `docs/`: documentation (the build instructions, the credits of the third-party libraries and resources, the captures of the program, in `docs/images/`, and the diagrams, in `docs/diagrams/`, whose [README](docs/diagrams/README.md) says how they are rendered and checked).

The simulator depends on the engine and on gVirtualXRay. The engine never depends on, or mentions, the simulator or gVirtualXRay. The [architecture overview](docs/diagrams/uml/architecture_overview.png) shows the modules of the simulator and how they use the two, and the [diagrams' index](docs/diagrams/README.md) lists the diagram of each module.

## Getting the Sources

Clone the repository with its submodules:

```
git clone --recurse-submodules https://github.com/emartg/xray-sim.git
```

If the repository was cloned without `--recurse-submodules`, run `git submodule update --init --recursive`. The engine's resources are large (hundreds of megabytes), so the first clone takes a while.

## Status

Early prototype, released as the pre-release v0.1.0 (see the [changelog](CHANGELOG.md)). The simulator is built on the engine and on gVirtualXRay, and it already connects them: it shows a scene of simple shapes (a sphere of water, a rotated cube of aluminium, a cylinder of bone, and a small sphere of iron) drawn by the engine, and the X-ray image of the same scene, which gVirtualXRay computes. The image is shown in a window beside the normal view, or as the whole window. A second window sets the energy of the beam (a single energy: the beam is monochromatic, a simplification of the prototype), the position of the X-ray tube and where it points (the detector follows the beam, at a distance that can be set, and can be turned about it), and the number of pixels and the pixel size of the detector, and the image is computed again when a value changes. These controls, like the ones of the objects, are free geometry: their limits only keep the scene valid and are not tied to a medical limit. The normal view also shows the X-ray tube, the detector plate at its real size, and the edges and the volume of the beam, which follow the setup; each of them can be hidden, coloured, and made transparent, and their sizes changed. The mouse moves the camera of the normal view: a drag with the right button turns it about the selected object (or about the centre of the scene when nothing is selected), a drag with the middle button moves it across the view, and the wheel brings it closer or farther; the option `--view` sets where it starts. A click on an object in the normal view selects it, and the `Scene` window then shows its data and lets you change its material and its position, rotation, and scale, which the X-ray image follows. The scale of the image can be linear or logarithmic, and negative, and the image can be seen from the detector (looking back at the source, as the first 3D view looks) or from the source (looking along the beam, the mirror image).

The simulator is built and tested on Linux (GCC and Clang) and on Windows (MinGW and MSVC), and CMake checks that the two submodules are at the commits that the repository records. The next version moves to a newer release of the engine, which removes the known issues below. The medical features (exam types, patients, exposure, image quality, dose, and exercises) are not designed yet. See [docs/build_instructions.md](docs/build_instructions.md) to build and run it.

## Known Issues

The simulator is built on the engine's v0.9.0, and meets these limitations of that version. The engine has fixed them since, and the simulator removes them when it moves to the engine's next release.

- **A key typed into a field also reaches the engine.** While a value is typed in a field (after a double click or Ctrl+click), Delete deletes the selected object, which leaves the scene and the X-ray image, and Escape closes the program. Finish a value with Enter, erase with Backspace, and restart the program to get a deleted object back.
- **The console shows `[ERROR::INPUTMANAGER::key_callback] Unknown key input` for keys that the engine does not use** (Shift, Ctrl, Alt, and the keys typed into a field). The message is harmless; a smoke test that receives such a key fails (see the [build instructions](docs/build_instructions.md#a-smoke-test-fails-with-unknown-key-input)).
- **A Debug build stops when its window is minimized:** the assertion of `glm::perspective` fails on the empty window. A Release build goes on (see the [build instructions](docs/build_instructions.md#a-debug-build-aborts-when-its-window-is-minimized)).
- **The 3D view draws nothing farther than 10 m from its camera**, and the wheel moves the camera at most 6 m from the point that it turns about. With the X-ray tube far from the centre of the scene, the parts of the setup beyond 10 m are not drawn: bring the camera nearer to them. The X-ray image is not affected.
- **The tube, the detector plate, and the beam of the 3D view can be selected** like objects (the engine outlines them, and the `Scene` window shows no object), and Delete removes the selected part only until the next frame. Click an object to select it.

gVXR's own known issues ([docs/limitations.md of its v0.1.0](https://github.com/emartg/gvirtual-xray/blob/v0.1.0/docs/limitations.md)) do not concern the simulator, which uses only its core library and saves no image; its prebuilt xraylib limits the simulator to Windows and Linux on x86-64.

## Assets and Credits

The third-party libraries and resources of the simulator are credited, with their authors, sources, and licenses, in [docs/sources.md](docs/sources.md). The engine and gVXR have their own files: [engine/docs/sources.md](https://github.com/emartg/opengl-graphics-engine/blob/main/docs/sources.md) and [gvirtual-xray/docs/sources.md](gvirtual-xray/docs/sources.md).
