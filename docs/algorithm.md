# Two-pass depth-prioritized reprojection

## Coordinate mapping

Let `VP_r` be the view-projection matrix that rendered the source color/depth frame, and `VP_t` be the newest target camera's view-projection matrix. With DirectX row-vector convention:

```text
SourceClipToTargetClip = inverse(VP_r) * VP_t
TargetClipToSourceClip = inverse(VP_t) * VP_r
```

The two matrices are inverses. The CPU supplies both; the shader does not invert a 4x4 matrix per pixel.

## Pass 1: forward projection and depth competition

For every source pixel, reconstruct its source clip-space point from its pixel-centre NDC and source device depth. Transform it into target clip space, divide by `w`, and map it to a target pixel. The pixel competes for that target pixel through an atomic minimum on an `R32_UINT` depth-key texture.

Standard-Z stores increasing depth keys, so nearer samples win. Reversed-Z reverses the key order before the atomic operation, so nearer samples still win. `0xFFFFFFFF` is reserved as the uncovered sentinel. The key is quantized from a 32-bit float depth; it is not a higher-precision depth representation.

## Pass 2: resolve winning surfaces

For each target pixel, read its winning target-space depth. Reconstruct a target clip-space point at the target pixel centre, transform it back into source clip space, and gather the source color. The output alpha is `1` for a successfully resolved pixel and `0` for an uncovered or invalid pixel. A later compositor can use the unwarped frame or a history buffer behind transparent holes.

## Relationship to upstream work

This is an independent, deliberately small version of a forward-project / depth-priority / resolve structure discussed in XPAR's FrameWarp architecture. XPAR's full renderer additionally uses a continuous displacement field, camera/motion validation, background memory, HUD handling and a separately paced presenter. OptiScaler's D3D12 camera-motion shader is a useful reference for a future path that derives missing camera motion from depth. No GPL source has been copied into this project.

## Known limitations

- The forward pass writes one target pixel per source pixel. There is no footprint expansion, so fast motion and depth discontinuities can leave pinholes.
- The resolve reconstructs the source sample from the quantized target pixel centre and winning depth. Subpixel projection can therefore select a neighboring source texel; this is not a continuous displacement field.
- Newly revealed scenery cannot be recovered from one frame. The shader marks it with alpha zero rather than fabricating detail.
- There is no camera discovery, motion-vector validation, jitter correction, HUD/no-warp mask, background memory, asynchronous presenter or mouse-pose prediction yet.
- No claim is made that this reduces simulation, click or game-logic latency. It only changes the displayed camera view.

## Validation

`tests/scatter_resolve_reference.py` checks identity mapping with standard and reversed depth, explicit holes after translation, and nearer-surface ownership when samples collide at one target pixel. It is a CPU reference, not proof of GPU correctness.

`tests/shader_compile.cpp` compiles both new HLSL entry points as `cs_5_0` without creating a GPU device. The existing D3D12 executable still runs the earlier `WarpCS` shader from `shaders/warp.hlsl`; it does **not** yet dispatch the two-pass shader.

The next integration milestone is to wire `ScatterCS` and `ResolveCS` into the GPU harness, then run identity, translation, standard-Z, reversed-Z and overlap tests on actual D3D12 hardware.
