# Sources and Attribution

This file credits the third-party libraries and resources that are part of the simulator itself and are
meant to stay in it: who made each one, where it comes from, and under which license. The engine has the
same kind of file (`docs/sources.md`), and gVXR has the same file (`docs/sources.md`) in its own `docs/`
folder. The links below open both files as they are at the releases that this repository pins.

## What Is Credited Where

| Repository | File | What it credits |
|---|---|---|
| The engine (`engine/`) | [engine/docs/sources.md](https://github.com/emartg/opengl-graphics-engine/blob/v0.10.0/docs/sources.md) | GLFW, GLM, Assimp, nlohmann/json, GoogleTest, Dear ImGui, ImGuiFileDialog, stb_image, glad, the Roboto Mono fonts, and the engine's placeholder assets |
| gVXR (`gvirtual-xray/`) | [gvirtual-xray/docs/sources.md](https://github.com/emartg/gvirtual-xray/blob/v0.1.0/docs/sources.md) | The gVirtualXRay project and its developers, xraylib, XrayPhysics, glad, GLEW, Assimp, zlib, and the other libraries of its build, the Welsh dragon mesh, and its other resources |
| The simulator (this repository) | This file | Whatever the simulator adds itself (below) |

The simulator is built on those two projects, which are credited in full in their own files: the engine
is the owner's OpenGL graphics engine (MIT License), and gVirtualXRay is the library of Dr Franck P.
Vidal and contributors (BSD 3-Clause License). When the simulator copies or uses an asset of either, list
it here too.

## How to Use This File

- Add an entry when a library or a resource becomes part of the simulator: its name and version, author,
  source link, and license.
- A temporary asset goes under "Placeholders". When it is kept, move it up and complete its entry; when it
  is replaced, remove it.

## Libraries

(None of its own yet: the simulator links the engine and the library above.)

## Resources

The demo assets of the simulator will live in `resources/`. No model file is part of the repository yet, but a picture of one is:

- **Chest model** in `docs/images/gui/chest_model.png`. Made from subject s1384 of the "Small subset of TotalSegmentator Dataset 2.0.1", by Jakob Wasserthal, University Hospital Basel: [doi 10.5281/zenodo.10047263](https://doi.org/10.5281/zenodo.10047263), license [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); its paper: [doi 10.1148/ryai.230024](https://doi.org/10.1148/ryai.230024). Modified: cut to the chest, its structures joined in six parts, the soft tissue added from the scan, the lungs left empty, and the surfaces made and smoothed. Neither the author nor the hospital made, checked, or supports the simulator.

## Placeholders

(None yet.)
