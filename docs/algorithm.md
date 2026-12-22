# Reprojection model

## Coordinate mapping

Let `VP_r` be the view-projection matrix that rendered the source color/depth frame, and `VP_t` be the newest target camera's view-projection matrix. With DirectX row-vector convention, a target clip-space point maps into the rendered clip space as:

```text
M = inverse(VP_t) * VP_r
sourceClip = targetClip * M
```

`targetClip` contains the target pixel's normalized device coordinates and the sampled device-depth value. The shader divides by `sourceClip.w`, converts the result back to UV coordinates and gathers the source color.

## Current limitations

The 0.1 shader uses the depth value at the target pixel as an initial approximation. It is suitable for a first GPU smoke test and controlled scenes, but it is not a production-quality inverse reprojection for arbitrary camera motion. The next algorithm milestone should evaluate a more robust gather formulation and a forward scatter/resolve path with depth ordering. The source implementation deliberately preserves the original pixel when the projected sample falls outside the source image; no invented disocclusion fill is attempted.

## Required next tests

- Identity matrices: output must equal input exactly.
- Pure translation and pure yaw: verify direction and expected pixel displacement.
- Near/far discontinuity: verify foreground surfaces win in overlap regions.
- Standard-Z and reversed-Z depth: make the convention explicit and test both.
- Camera jitter: confirm source and target matrices are in the same jitter convention.
- First-person weapon/HUD: test a no-warp mask or separate HUD composite.
