# Limitations and Known Issues

What the simulator cannot do right with some inputs, how to recognise it, and what to do. The [README](../README.md#status) lists the known issues of the model files in short.

## Model Files

### Open and Inside-Out Surfaces

**What happens.** gVirtualXRay finds the thickness of an object along each ray from the points where the ray enters its surface and leaves it. This is right only when the surface of each part is closed, like a balloon, and its triangles face outwards. A part with a hole, or cut without a lid, is open: a ray that goes through the opening crosses the surface once less than it should, so its thickness is wrong. A part whose triangles face inwards is inside out, and its thickness is wrong everywhere.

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

**What is not found.** Two parts that overlap give no warning: both attenuate the beam, so an organ inside a body adds to it and does not replace it. A small closed piece that is inside out, in a part with a larger one that is right, is not found either.
