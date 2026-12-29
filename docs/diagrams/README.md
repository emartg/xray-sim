# Diagrams

Each diagram is kept twice, side by side, in a subfolder named after its topic:

```
docs/diagrams/<subfolder>/<name>.mmd   the Mermaid source (the file to edit)
docs/diagrams/<subfolder>/<name>.png   the rendered image (generated from the source)
```

The images are regenerated and reviewed whenever a release is about to come out, so that every `.png` matches its `.mmd`.

## Index

| Diagram | Source | Image | What it shows |
|---|---|---|---|
| The architecture overview (the top of the UML set) | [uml/architecture_overview.mmd](uml/architecture_overview.mmd) | [uml/architecture_overview.png](uml/architecture_overview.png) | A UML class diagram of the four modules of the simulator (app, scene, display, xray) and of the two packages that it uses (the Engine and gVirtualXRay): the blocks have stereotypes that start with their module and the colors of their kind, `Simulator_Gui`, `Xray_View`, and `Gvxr_Adapter` show their main operations, the other blocks list the classes that they group, and the arrows are UML (composition, aggregation, realization, dependency) with a word on each |
| The app module (detail of the overview) | [uml/app_module.mmd](uml/app_module.mmd) | [uml/app_module.png](uml/app_module.png) | The blocks `main`, `Simulator_Gui`, and `Xray_View`: the functions of `main.cpp`, the GUI layer that realizes the Engine's `Gui_Layer` and owns the views and the window that opens a model, and the X-ray view with its setup, its image, and its adapter; the classes of the Engine and of the other modules are reference blocks with only the members that the app uses |
| The opening of a model (detail of the overview and of the app module) | [uml/model_opening.mmd](uml/model_opening.mmd) | [uml/model_opening.png](uml/model_opening.png) | The block "Model opening": `Model_Window` (the window, stage by stage), `Model_Loader` (it reads a file with the Engine and adds the model to the scene), and `Model_Geometry` (the geometry of a model, from its node of the Engine), with the conversion of the mesh of a part for the X-ray image (`Mesh_Converter` and its report, from the scene library) |
| The scene views (detail of the overview and of the app module) | [uml/scene_views.mmd](uml/scene_views.mmd) | [uml/scene_views.png](uml/scene_views.png) | The block "Scene views": `Scene_Builder` (the Engine's nodes and camera, in centimetres as the scene), `Scene_Sync` (the Engine's nodes in step with the scene), and `Tube_Display` with its `Tube_Display_Style` (the tube, the detector plate, and the beam in the 3D view) |
| The scene module (detail of the overview) | [uml/scene_module.mmd](uml/scene_module.mmd) | [uml/scene_module.png](uml/scene_module.png) | The library `XRSim_Scene`: `Scene` and its objects in centimetres, shapes (`Shape_Factory`, `Shape_Data`) or models, with their parts, their bounds, and their materials (`Scene_Material_Table`), `Xray_Setup` (the tube, the beam, and the detector), and `Camera_Pose` (the pose of the camera of the 3D view), with the types of the X-ray interface that it makes |
| The xray module (detail of the overview) | [uml/xray_module.mmd](uml/xray_module.mmd) | [uml/xray_module.png](uml/xray_module.png) | The library `XRSim_Xray`: `Gvxr_Adapter` with its private `Implementation`, which owns the objects of gVirtualXRay and a mesh with an identifier for each part (one reference block with the calls that the adapter makes), and the plain types of `Xray_Types.h` that are its interface |
| The display module (detail of the overview) | [uml/display_module.mmd](uml/display_module.mmd) | [uml/display_module.png](uml/display_module.png) | The library `XRSim_Display`: the functions of `Xray_Display` that convert an X-ray image to grey values, their settings, and the image that they read |
| A frame of the simulator | [sequence/frame.mmd](sequence/frame.mmd) | [sequence/frame.png](sequence/frame.png) | A sequence diagram of one frame of the Engine's main loop (`Core::run`) and where the simulator acts in it: the Engine polls the events (its mouse camera moves the view where the simulator enables it), then the GUI is built (`Simulator_Gui::draw`: a model read or added when the user opens one, the Engine's nodes in step with the scene, the X-ray image computed with gVirtualXRay when something changed, the mouse camera enabled only over the 3D view, the tube display), then the Engine processes the pick of a click, draws the scene and the GUI, and swaps the buffers |
| From the scene to the image | [data_flow/scene_to_image.mmd](data_flow/scene_to_image.mmd) | [data_flow/scene_to_image.png](data_flow/scene_to_image.png) | The data and their units, from a model file (its own unit), the scene, and the X-ray setup (cm, degrees, keV) to the Engine's 3D view (cm, the same unit) and to gVirtualXRay (mm, a factor 10), and from the energy of each pixel to the grey values and the texture that the X-ray window shows; each arrow names the function that converts |
| The dependencies and packages | [dependencies/dependencies_and_packages.mmd](dependencies/dependencies_and_packages.mmd) | [dependencies/dependencies_and_packages.png](dependencies/dependencies_and_packages.png) | The CMake targets of the simulator (`XRSim` and its three libraries), the targets of the Engine and of gVirtualXRay that they link, and the packages that gVirtualXRay links in the simulator's configuration, each with where it comes from (vcpkg or system, a system library, or bundled); every arrow reads "links to", and the dotted one is private |
| The timeline of the simulator | [chronology/simulator_timeline.mmd](chronology/simulator_timeline.mmd) | [chronology/simulator_timeline.png](chronology/simulator_timeline.png) | The development of the simulator by month, from the architecture analysis (est.) to the last merge, named by the work done, with what is planned without dates |
| The foundations (gantt) | [chronology/simulator_gantt_foundations.mmd](chronology/simulator_gantt_foundations.mmd) | [chronology/simulator_gantt_foundations.png](chronology/simulator_gantt_foundations.png) | The groups of merges from 25 September (est.) to 29 October 2026, by area |
| The prototype and the releases v0.1.0 and v0.2.0 (gantt) | [chronology/simulator_gantt_prototype.mmd](chronology/simulator_gantt_prototype.mmd) | [chronology/simulator_gantt_prototype.png](chronology/simulator_gantt_prototype.png) | The groups of merges from 5 November to 18 December 2026, by area, up to the release v0.2.0 |

Each diagram gets its line here when it is added. An image that has no source yet would be listed in `pending_sources.txt` (one path per line, relative to this folder), which the check accepts; the simulator has no such image, so the file does not exist.

**The UML set is a hierarchy**, as the Engine's. `uml/architecture_overview` is the top: it shows the modules and how they relate, and each of its blocks that groups classes has a detailed diagram: `main`, `Simulator_Gui`, and `Xray_View` are `uml/app_module`; "Model opening" is `uml/model_opening`; "Scene views" is `uml/scene_views` (split from the app module, whose single diagram was too wide to read); `XRSim_Scene` is `uml/scene_module`; `Gvxr_Adapter` and `Xray_Types` are `uml/xray_module`; and `XRSim_Display` is `uml/display_module`. Each `.mmd` of the set says in its first lines which module it shows and which block of the overview it details. A class that one diagram details and another only refers to is drawn in the second with a dashed border and few members (the overview has no dashed border: a detailed diagram exists for every block of the simulator in it). The Engine and gVirtualXRay appear as reference blocks with only what the simulator uses, in the color of the other repositories and with a solid border; their own diagrams are in their repositories.

## Rendering

The images are made by the Mermaid command-line tool, **`@mermaid-js/mermaid-cli` version 11.17.0** (Mermaid 11.17), which needs Node.js and a Chromium-based browser (the tool downloads one the first time it runs). One command renders every diagram:

```
python docs/diagrams/diagrams.py render
```

It runs this command for each `.mmd` (the version is written in the script, `MERMAID_CLI_VERSION`):

```
npx --yes @mermaid-js/mermaid-cli@11.17.0 -i docs/diagrams/<subfolder>/<name>.mmd -o docs/diagrams/<subfolder>/<name>.png -b white -s 2
```

The environment variable `DIAGRAMS_PUPPETEER_CONFIG` names a Puppeteer configuration file (to choose another browser or to pass flags), and `DIAGRAMS_MMDC` names an installed `mmdc` program to use instead of `npx`. The fonts and the colors are in the source of each `.mmd` (the `config:` block of its front matter and its `classDef` or `style` lines), and the position of every box is written in it, so that the source alone produces the image. The size of the text depends on the fonts of the browser, so two renders of the same source can differ in size and layout, not only by a few pixels (in the Engine, a render on another machine was 2400 by 1350 pixels where the committed one is 1568 by 882).

**A render is committed only when it is more accurate or clearer than the image it replaces, and together with the `.mmd` that produced it.** Look at every image before committing it, and check it against the code. A render of a source that did not change, which only looks different, is discarded (`git restore` the image). A source that does not reproduce the committed image is first brought to its quality (a title, a theme, a legend that says what each color is), or the committed image is kept.

## Checking

```
python docs/diagrams/diagrams.py check
```

stops with an error when a `.png` has no `.mmd` and is not listed in `pending_sources.txt`, when a `.mmd` has no `.png` (the image was not rendered), when a listed image already has its `.mmd` or does not exist (the line is removed), when an image is not a PNG file, when a source is empty, or when Git ignores a source or an image that it does not track. It needs only Python (and Git for the ignored files) and runs in the workflow `diagrams.yml` on every pull request and push to `main`, in a few seconds. It does not check that an image is up to date with its source: that is what rendering and reviewing before a release is for.

**Ignored files.** An ignore rule can match the path of a diagram without anyone noticing: the rules of `.gitignore` for build output ignore any folder named `release`, `debug`, `logs`, or `build`, for example, so `git add -A` would leave a diagram in `docs/diagrams/release/` out without a message. The check names each such file, and `git check-ignore -v <path>` shows the rule that matches it (rename the file or its folder, or change the rule). A file that Git already tracks is not reported, even if a rule matches it, because its changes are committed. Run the check on the machine where the diagram is made: the workflow cannot see a file that was never committed. Without Git, or when Git cannot answer (outside a repository, for example), the check prints a warning that says why it skipped this part, and does the rest.

## Adding a diagram

1. Write `docs/diagrams/<subfolder>/<name>.mmd` (names in lowercase with underscores) from the code, not from memory, and add its line to the index above.
2. Render it with `python docs/diagrams/diagrams.py render` and look at the image. Commit only the image of a diagram whose source changed and whose render is more accurate or clearer (see the note on rendering).
3. If the image was in `pending_sources.txt`, remove its line.
4. Run `python docs/diagrams/diagrams.py check` (see Checking: it also tells if Git ignores a new file).
5. Commit the `.mmd` and the `.png` together, in a `docs/` commit of its own (never with code), and show the image in the documentation where it belongs.

Choose the Mermaid diagram type for the layout that the diagram needs: a `flowchart` places the boxes by itself, and a `block-beta` diagram places every box in a grid that the source writes (the Engine's dependency diagram uses it: the targets are stacked in the middle and each one has its libraries beside it, never more than one row away, so that no arrow crosses a box and the image stays compact). Arrows go straight between the centers of two boxes, so keep a box off the line between two others. A block diagram has no `linkStyle`, so the kind of an arrow is written as the text on it.

**Class diagrams** (`classDiagram`) are laid out with the ELK engine (`layout: elk` in the front matter), which draws orthogonal arrows around the boxes instead of through them; `class: useMaxWidth: false` keeps the natural size. The image is the diagram scaled to the width of the browser window of the tool (about 784 px, times the scale 2), so a diagram whose natural width is larger than that gets smaller text: read the natural size from the `viewBox` of the SVG (`mmdc -i name.mmd -o name.svg`) and keep it under about 1600 px, which gives text of about 1% of the width of the image, the size of the images that the Engine's UML set replaced. When the layout of a class diagram grows too tall or too wide, remove the members that do not explain the diagram, give a box at least one member so that it has no empty compartment, and try `direction LR` against `direction TB`. A catalogue of classes that are not related to each other (like the Engine's `utilities_and_geometry_data`) cannot be laid out as a class diagram, because the automatic layouts put unrelated classes in one row or one column: draw it as a block diagram whose blocks imitate the class compartments (see below).

**UML diagrams use UML class blocks and keep one style** (the owner's decision for every repository, 2026-11-09): every diagram of `uml/` draws its classes, interfaces, and subsystems as class blocks (the stereotype and the name, then the attributes and the operations, with the arrowheads of UML), with the fonts, the colors, and the stereotypes of the others, and plain boxes (`block-beta`, flowcharts) are for the diagrams that are not UML (dependencies, data flows, sequences, and charts). Legibility and correctness come first, and the size of the image that is replaced is a reference, never a reason to drop the notation or the information. When a class diagram cannot be laid out legibly by the tool, as for a catalogue of unrelated classes, a block diagram can draw the blocks with the compartments of a class: each block is a label of HTML with `<br/>`, `<hr/>` between the compartments, `<div align='left'>` for the members, `&laquo;` and `&raquo;` for the stereotype (the source stays in ASCII, except the full-block and bullet characters of the legend), `<u>` for static members, and the colors of the legend below (set with `classDef`, which block diagrams honor), with a legend block of its own; its relations that are real are drawn as dotted arrows with a free cell between the blocks they join.

**The colors of the blocks say what kind of class each one is, and every UML diagram has a legend**, with the palette and the look of the Engine's set. The stereotype says the module, and the color says the kind:

| Color | Fill and border | Kind of class |
|---|---|---|
| Pink | `#fbe4ef`, `#c2557f` | The application: `main`, the GUI and its windows, the X-ray view, the opening of a model, and the views of the scene |
| Yellow | `#fff2cc`, `#c9a227` | The scene: its objects and their parts, the materials, and the X-ray setup |
| Blue | `#dbe9f6`, `#4a7ab0` | The X-ray computation: `Gvxr_Adapter` with its private `Implementation` and `Mesh` |
| Teal | `#dcf0f0`, `#3d9a9a` | Helpers that need no OpenGL context: `Shape_Factory`, `Mesh_Converter`, and `Xray_Display` |
| Grey | `#f2f2f2`, `#8c8c8c` | Data: the types of `Xray_Types.h`, the enumerations, the settings, and the other plain structures |
| Sand | `#efe6d8`, `#9c7f4f` | Other repositories: the Engine with its `Gui_Layer`, and gVirtualXRay |

A block that groups classes has the color of its main ones. The other three colors of the Engine's palette (green for managers, purple for libraries and registries, and orange for OpenGL objects) are not used, because the simulator has no such classes; one that comes later takes its color from there. The central class of a diagram has a border of 2 px, and a class that another diagram of the set details has a dashed one (`stroke-dasharray:6 4`). In a class diagram each class gets a `style <Class> fill:...,stroke:...` line, because Mermaid 11.17 ignores `classDef` there.

**The legend** is a note (white, with a grey border: `noteBkgColor` and `noteBorderColor` in the front matter, and no `noteTextColor`, which would hide the colors) with two lists in bold headings, "Colors of the blocks" and "Arrows". Each color is a swatch with the border and the fill of its blocks (an outer span with the border, and an inner span whose text color is the fill, around three full-block characters, since Mermaid removes backgrounds), followed by its name in bold and a short description. Each kind of arrow is a line that starts with a literal bullet character. A legend lists only the colors and the arrows of its diagram, and all of them. Write the note without a class (`note "..."`): with `note for <Class>`, Mermaid draws a line from the legend to that class.

**The arrows follow the code:** a filled diamond ("owns") is a member held by value, in a container, or by `std::unique_ptr`; a hollow diamond ("shares") is a `std::shared_ptr`; a plain arrow ("refers to") is a reference, a pointer, or an enumeration that a member holds; a dashed arrow ("uses") is any other use; and a dashed line with a hollow triangle ("implements") is the realization of an interface. Between two classes, the strongest relation is drawn. An arrow to or from a block that groups classes names the use that matters in that diagram.
