# Pascal Frame Warp Lab

An experimental, independent D3D12/HLSL camera-reprojection prototype targeting Shader Model 5.0. The initial hardware target is NVIDIA Pascal (including the GTX 1050 Ti), but **Pascal hardware validation has not happened yet**.

This project does **not** attempt to bypass or load NVIDIA's RTX-only `nvngx_latewarp.dll`. It implements the underlying depth-assisted image-warping operation independently.

## Current status

**Milestone 0.1 — compute backend smoke test**

- Enumerates a hardware D3D12 adapter.
- Compiles `shaders/warp.hlsl` as `cs_5_0`.
- Creates a D3D12 compute pipeline with two SRVs and one UAV.
- Uploads a synthetic color/depth image, runs an identity warp, and verifies pixel-exact output.
- Runs a small camera-translation warp and checks that a meaningful number of pixels move.

It is a controlled compute test, not yet a ReShade add-on or a game injector. It does not yet sample mouse input, capture arbitrary game depth, separate the HUD, or present at monitor refresh independently of the game.

## Build (Windows 10/11)

Requirements:

- Visual Studio 2022 (Desktop development with C++).
- Windows 10/11 SDK with D3D12 headers and libraries.
- CMake 3.24 or newer.
- A D3D12-capable GPU and driver.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Run the smoke test:

```powershell
.\build\Release\pascal-framewarp-lab.exe
```

The executable expects `shaders\warp.hlsl` beside it; CMake copies that directory after building.

## Algorithm notes

The shader performs a gather reprojection. For every output pixel it reads the old frame's depth, forms a clip-space position in the target view, transforms that position into the rendered view, and samples the old color at the resulting source coordinate. When the source is outside the old image, it keeps the unwarped pixel because a single frame cannot reveal missing scenery.

Matrix convention follows DirectXMath: row-major storage and row-vector multiplication. The supplied matrix is `inverse(VP_target) * VP_rendered`, so `targetClip * matrix` maps to the old frame. See [docs/algorithm.md](docs/algorithm.md).

## Compatibility caveats

- Shader Model 5.0 is deliberately used to avoid depending on newer shader features. A GTX 1050 Ti supports D3D12, but this exact project still needs to be built and tested on that machine.
- The initial shader is a minimal gather pass. It is not intended to match NVIDIA's complete Latewarp implementation or XPAR's more advanced continuous warp.
- Reprojection quality depends on correct depth convention, camera matrices, jitter handling and the game frame's source-camera metadata.
- Reprojection does not reduce simulation latency, click latency or game logic latency. It only changes the displayed camera view.

## Development plan

1. **0.1:** D3D12/CS 5.0 smoke test (this commit).
2. **0.2:** Add CPU reference tests for matrix conventions, depth conventions and camera rotations.
3. **0.3:** Add GPU gather/scatter path, depth ordering, edge mask and debug visualization.
4. **0.4:** Add a standalone interactive scene with raw mouse input and late camera sampling.
5. **0.5:** Prototype capture integration, initially through ReShade.
6. **0.6:** Separate presenter / refresh pacing and measure end-to-end latency.
7. **0.7:** Test on GTX 1050 Ti and profile at 720p/1080p.

## Safety

Do not inject this prototype into anti-cheat-protected multiplayer games. Early testing should use an offline single-player title or the standalone scene.

## License

MIT. See [LICENSE](LICENSE).

## CPU reference check

This check validates the shader's pixel-centre / NDC / UV mapping independent of D3D12:

```powershell
python tests\reference_mapping.py
```

It checks exact identity mapping, a horizontal camera displacement and uncovered source-frame edges. It does not substitute for the GPU smoke test.
