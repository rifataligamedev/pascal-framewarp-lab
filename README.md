# Pascal Frame Warp Lab

An experimental, independent D3D12/HLSL camera-reprojection prototype targeting Shader Model 5.0. The first hardware target is NVIDIA Pascal (including the GTX 1050 Ti), but **Pascal hardware validation has not happened yet**.

This project does **not** load, patch or bypass NVIDIA's RTX-class `nvngx_latewarp.dll`. It explores an independent depth-assisted warp path.

## Current status

**Milestone 0.2 — two-pass depth-prioritized shader prototype**

- `shaders/scatter_resolve.hlsl` implements forward projection, atomic depth competition and a resolve pass.
- Standard-Z and reversed-Z depth ordering are covered.
- Uncovered pixels are marked with alpha zero rather than pretending missing scenery can be reconstructed.
- CPU reference tests cover identity, translation, holes and near-surface priority in both depth conventions.
- CI compiles both new HLSL entry points as `cs_5_0`.

**Important distinction:** the existing `pascal-framewarp-lab.exe` still runs the original single-pass `WarpCS` GPU smoke harness in `shaders/warp.hlsl`. The new two-pass shader is compile-checked and CPU-reference-tested, but is **not yet dispatched by the D3D12 harness**. The next milestone is integrating the two-pass shader into that harness and validating it on real hardware.

This remains a controlled compute prototype, not a ReShade add-on or game injector. It does not capture arbitrary game depth, discover camera matrices, sample mouse input, separate the HUD, or present independently at monitor refresh.

## Build (Windows 10/11)

Requirements:

- Visual Studio 2022 (Desktop development with C++).
- Windows 10/11 SDK with D3D12 headers and libraries.
- CMake 3.24 or newer.
- A D3D12-capable GPU for the existing GPU smoke test.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release

# Compile the new two-pass shader as cs_5_0; no physical GPU required.
ctest --test-dir build -C Release -R warp-shader-compile --output-on-failure

# Existing GPU smoke test (currently the original one-pass harness).
ctest --test-dir build -C Release -L gpu --output-on-failure
```

## Upstream projects studied

- [XPAR / ReShade Asynchronous Reprojection](https://github.com/xPoiler/Reshade-Asynchronous-Reprojection) — architectural reference for forward splatting, nearer-surface priority, camera/depth acquisition, HUD handling and separate presentation. Its current continuous-warp system is much more advanced than this prototype.
- [OptiScaler](https://github.com/optiscaler/OptiScaler) — reference for D3D12 depth-to-camera-motion synthesis, useful for a future camera-motion acquisition layer.
- [Reflex 2 Warp Lab](https://github.com/chasmlol/reflex2-warp-lab) — reverse-engineering reference for the hardware boundary of NVIDIA Latewarp. This project does not use the proprietary DLL.

The implementation in this repository is independently written. The inspected XPAR and OptiScaler projects are GPL-3.0; no GPL source code has been copied into this MIT-licensed project. See [docs/upstream-research.md](docs/upstream-research.md) for technical notes.

## Important limitations

- This is not yet a game mod and cannot be used alongside OptiScaler or XPAR as a plug-in.
- The new two-pass shader is not yet connected to the D3D12 runtime harness.
- No game-resource capture, camera discovery, HUD/no-warp mask, background history, continuous displacement field or independent presenter exists yet.
- The scatter pass currently sends one source pixel to one target pixel. Subpixel motion and thin geometry can produce gaps.
- Reprojection does not reduce simulation, click or game-logic latency. That requires a later presenter that samples a fresher camera pose, and it must be measured rather than assumed.
- No Pascal GPU result is claimed until the D3D12 two-pass harness is run on the GTX 1050 Ti.

## Tests

```powershell
python tests\reference_mapping.py
python tests\scatter_resolve_reference.py
```

Hosted CI also compiles the two new shader entry points as `cs_5_0`. Its shader-compile and CPU reference checks do not replace testing on the target GPU.

## Safety

Do not inject experimental builds into anti-cheat-protected multiplayer games. Begin with a standalone test or an offline single-player title.

## License

MIT. See [LICENSE](LICENSE).
