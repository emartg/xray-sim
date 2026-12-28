# Limitations and Known Issues

What the simulator leaves out, what it cannot do right with some inputs, how to recognise it, and what to do. It is an early prototype, for trying the scene, the setup, and the X-ray image together, and none of its images is meant for a diagnosis.

- [The X-ray Image](#the-x-ray-image)
- [Materials and Parts](#materials-and-parts)
- [Model Files](#model-files)
- [The Setup](#the-setup)
- [Using the Program](#using-the-program)
- [Platforms](#platforms)
- [Not Designed Yet](#not-designed-yet)
- [The Engine and gVirtualXRay](#the-engine-and-gvirtualxray)

## The X-ray Image

The image is the part of the beam that crosses the objects without interacting, by the law of Beer-Lambert. What a real radiograph has besides that is left out:

- **One energy.** All the photons have the energy of the slider (20 to 150 keV). A real tube gives a spectrum, whose low energies are absorbed first, so the contrast is not the one of a tube set to the same number of kV.
- **A point source.** A real focal spot has a size, which blurs the edges, more with a larger magnification. Here every edge is as sharp as the pixels allow.
- **The same beam over the whole detector.** The corners get as much as the centre, at any distance: there is no fall-off with the distance or the angle, and no heel effect.
- **No scatter, no noise, and an ideal detector.** The same setup gives the same image each time, a longer distance or a thicker object does not make it noisier, and a pixel takes all the energy that reaches it, with no blur between pixels.
- **A fixed scale of greys.** They are relative to the beam without objects. The logarithmic scale is black from 1 percent of the beam down (white in the negative), so what is behind 3 cm of iron, for example, cannot be told from what is behind 10. The window and the level cannot be changed.

**Large triangles.** gVirtualXRay does not take the perspective into account inside a triangle, so the thickness is slightly wrong behind a large one. Measured with cubes made of 12 triangles: up to 0.6 mm in the one of the default scene (6 cm, turned 25 degrees), and up to 10 mm in one of 20 cm. With the same cubes cut into 1,728 triangles the error is below 0.1 mm. A model with small triangles, as the ones from a scan are, does not have this problem; a simple shape from a drawing program can be subdivided before it is exported.

## Materials and Parts

- **There are four materials:** `Water` (H2O, 1 g/cm3), `Aluminium` (2.699 g/cm3), `Iron` (7.874 g/cm3), and `Bone (calcium)` (calcium, 1.55 g/cm3). There is no soft tissue apart from water, and nothing for the lungs. A material cannot be added or changed from the program.
- **The material of a part is assumed** unless its name in the file is exactly the one of a material, with the same capital letters: `Bone` or `iron` start as water. The `Scene` window marks it as `(assumed)` until you choose one.
- **Parts that overlap are added.** An organ inside a body does not take the place of the tissue around it: both attenuate the beam. For example, 4 cm of aluminium inside 10 cm of water attenuate as 10 cm of water and 4 cm of aluminium, and not as 6 and 4. The simulator does not notice it, so the parts of a model must not share any space: the body needs a hole where the organ is.

## Model Files

### Formats, Units, and Parts

- **Formats.** OBJ, STL, PLY, glTF (`.gltf` and `.glb`), FBX, Collada (`.dae`), and 3DS files were opened with the right size. The file dialog also lists `.blend`, and shows any other file with the filter `.*`: the engine reads the formats that its import library, Assimp, knows.
- **The unit is yours to check.** Most formats do not say it, and the simulator does not read it from the ones that do. A glTF file starts in metres and the others in millimetres; the window that opens a model shows the size for each unit, and the option `--model` needs `--model-unit` for another one. Two formats often need a change:
  - **Collada (`.dae`): choose metres.** The import library has already brought the file to metres, whatever its unit was, so in millimetres it is a thousand times too small.
  - **FBX: try centimetres,** the usual unit of this format.
- **A part for each material of the file,** and not for each of its objects: two organs with the same material are one part. An STL or a PLY file is one part.
- **Not used:** the colours and the textures of the file (each part has the colour of its X-ray material in the 3D view, and the image only depends on the material), its animations, its cameras, and its lights.

### Lines and Points

A file with an object made only of lines or points can end the program without a message, because of an error in the engine's v0.10.0. An object that mixes lines or points with triangles does not end it, but the triangles that come after the first line or point are wrong, and the size of the model can be too large. Export only the triangles. The engine's next version, v0.11.0, corrects both.

### Big Models

- **Memory:** about 500 bytes for each triangle while the model is opened. The engine and gVirtualXRay were tried with up to 20 million triangles, but on a computer with 16 GB an OBJ file of 15 to 20 million is estimated to fill the memory.
- **Time:** the program does not answer while it reads a file and adds the model, and the window says so. From the start of the program to the image, a chest of 2.4 million triangles in OBJ takes 6 seconds and 1.25 GB in Release (Intel Core i7-10700, 16 GB, NVIDIA GeForce GTX 1660 SUPER); a Debug build takes about eight times longer.
- **The question before a big file** (from about 2 GB, 4 million triangles) looks only at the size of the file that you choose: 200 MB for STL, 76 MB for PLY and `.glb`, and 144 MB for the others. It is a guess for a format such as FBX, whose data can be compressed. A `.gltf` file with its geometry in a `.bin` file beside it is read without the question, and the console warns afterwards. The option `--model` never asks: the console warns.
- The materials and the textures of a file stay in memory until the program ends, also after the model is deleted.

### Open and Inside-Out Surfaces

**What happens.** gVirtualXRay finds the thickness of an object along each ray from the points where the ray enters its surface and leaves it. This is right only when the surface of each part is closed, like a balloon, and its triangles face outwards. A part with a hole, or cut without a lid, is open: a ray that goes through the opening crosses the surface once less than it should, so its thickness is wrong. A part whose triangles face inwards is inside out: a closed one leaves no trace in the image, as if it were not there.

**What the simulator does.** It opens the file, shows every part in both views, and computes the image, but it does not repair the surface. The console prints a warning for each part concerned. When the model is selected, the `Scene` window says in orange how many parts have one, and shows it in the list of the parts, under the name of each. In the console:

```
[WARNING::XRAY_VIEW::make_part_mesh] The X-ray image of the part 21 of 'body' ('Bone') can be wrong: its surface is not closed (766 open edges)
```

This is a warning about the file, not a failure of the import. An open edge is an edge that does not have a triangle on each side, or whose two triangles do not face the same way. Their number says how long the border of the opening is in triangles, not how wrong the image is.

**What it looks like.** Only the rays that go through an opening are wrong: areas that are too bright or white, or black patches, where the rest of the image is right. So the same model can give a good image from one side and a bad one from another. For example, a body from a scan that ends at the pelvis is often open there:

| Position of the body | Image |
|---|---|
| The beam goes along the body, through the open end | Wrong in most of the trunk: white, with black patches |
| The beam goes across the body, from back to front | Right, except for a thin line along the cut |

**What to do.**

- Turn the model, or move the tube, so that the beam does not go through the opening.
- Close the surface in a program that edits meshes (it is often called "fill holes" or "make manifold"), or make its triangles face outwards, and open the file again.
- Do not trust the grey values where a ray goes through a part with a warning.

**What is not found.** Two parts that overlap give no warning (see [Materials and Parts](#materials-and-parts)). A small closed piece that is inside out, in a part with a larger one that is right, is not found either.

## The Setup

- **Every object must be wholly between the source and the plane of the detector.** gVirtualXRay would also count what is behind either of them. Otherwise no image is computed: the `X-ray` window says which object it is, and the last image stays. An object that only passes beside the detector plate is refused too, if a part of it is behind the plane of the plate; it can lie on the plate.
- **The check looks at a box and a sphere around the object,** and not at its surface, so an object can be refused when it is close to the source or to the plate but does not reach it.
- **The limits of the values** only keep the scene valid, and have no clinical meaning:

| Value | Limits |
|---|---|
| Detector | 32 to 512 pixels on each side, of 0.5 to 5 mm: with the smallest pixel, a plate of 25.6 cm at most |
| Source | within 300 cm of the centre of the scene on each axis, with a pitch of -89 to 89 degrees |
| Source to detector | 60 to 500 cm |
| Position of an object | within 50 cm of the centre of the scene on each axis |
| Scale of an object | 0.1 to 5 on each axis |

## Using the Program

- **Nothing can be saved:** neither the scene nor the X-ray image. Only the places and the sizes of the windows are kept, in the file `imgui.ini` of the folder where the program starts.
- **There is no undo.** `All the parts` replaces the materials that were chosen one by one, and the `Delete` key deletes the selected object. The shapes of the default scene cannot be added again: start the program again to have them.
- **`Escape` closes the program,** without a question, except when it leaves the window that opens a model or a text field.
- **A click selects a whole model,** and not one of its parts, which are chosen in the list of the `Scene` window.
- **Some letters are shown as `?`:** the font of the windows has the ones of most languages of western Europe (`é`, `ñ`, or `ü`), and not the others. The file opens all the same.

## Platforms

Windows and Linux on x86-64, with a graphics card and a driver that support OpenGL 4.5. It does not run on macOS, whose OpenGL stops at 4.1, or on ARM: the xraylib that comes with gVirtualXRay is only built for the two systems above.

## Not Designed Yet

The medical features: the types of examination, the patients and their positioning, the exposure, the image quality, the dose, and the exercises. The controls of today are free geometry.

## The Engine and gVirtualXRay

This document has what a user of the simulator meets, whichever part it comes from. The rest is in the documents of each project at the release that the simulator is built on:

- The OpenGL graphics engine: its [docs/limitations.md of v0.10.0](https://github.com/emartg/opengl-graphics-engine/blob/v0.10.0/docs/limitations.md).
- gVXR: its [docs/limitations.md of v0.1.0](https://github.com/emartg/gvirtual-xray/blob/v0.1.0/docs/limitations.md). Its known issues do not concern the simulator, which uses only its core library and saves no image.
