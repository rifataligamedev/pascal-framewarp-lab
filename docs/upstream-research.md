# Upstream implementation research

This prototype is independently implemented and remains MIT-licensed. The projects below were inspected for architecture and algorithmic guidance; no GPL-licensed source files have been copied into this repository.

## XPAR / ReShade Asynchronous Reprojection

Repository: https://github.com/xPoiler/Reshade-Asynchronous-Reprojection

Architecture notes: https://github.com/xPoiler/Reshade-Asynchronous-Reprojection/blob/main/docs/architecture.md

The current source architecture has two main parts: a ReShade add-on in the game that acquires depth, camera/motion and HUD data, and a separate D3D12 presenter that consumes shared textures/fences and reprojects the most recently completed frame for display refreshes. Its current XPAR path uses a continuous displacement field; it can either search the field for source pixels or use a forward-splat path where nearer surfaces win. It also has camera/motion validation, background memory, HUD compositing, input prediction and display pacing.

What this repository adopts at this stage: the forward-project / depth-priority / resolve shape. What it does not adopt: XPAR's source code, presenter, continuous displacement field, input model or capture integration. XPAR is GPL-3.0; keeping this project MIT means any future direct code reuse would need a separate licensing decision before copying or linking covered code.

## OptiScaler

Repository: https://github.com/optiscaler/OptiScaler

Relevant source: https://github.com/optiscaler/OptiScaler/blob/master/OptiScaler/shaders/camera_motion/CM_Dx12.h

OptiScaler contains a D3D12 camera-motion shader path that fills motion-vector information from depth and camera motion in cases where a game's supplied vectors are incomplete. This is useful evidence for a later integration strategy: a game integration layer may be able to obtain camera/depth and syntheze missing camera motion, rather than requiring a game's full motion-vector buffer. It is not a drop-in reprojection module, and this prototype does not call OptiScaler or depend on its APIs.

OptiScaler is GPL-3.0. No source code from it is included here.

## Reflex 2 / NVIDIA Latewarp research

Repository: https://github.com/chasmlol/reflex2-warp-lab

Findings: https://github.com/chasmlol/reflex2-warp-lab/blob/main/docs/FINDINGS.md

The reverse-engineering notes report a Turing-class minimum architecture requirement for the examined NVIDIA Latewarp runtime and no Pascal-compatible kernel in that build. This project therefore does not attempt to load, patch or bypass `nvngx_latewarp.dll`. It is an independent shader experiment targeting the broad D3D12 / Shader Model 5.0 feature level instead.

## Practical development order

Get the scatter/resolve math and GPU synchronization correct in the standalone D3D12 harness, add splat coverage and a better edge/hole strategy, then build a ReShade add-on that can consistently capture color/depth/camera resources. Adding a separate presenter and late-camera sampling only comes after capture and reprojection are stable. GPU/latency results must be measured on actual hardware.
