# AirStrike 3D Vulkan — v17
Experimental native Vulkan renderer, based on the Alpha 3 replay milestone. The stable OpenGL remaster remains the reference. This public repository contains renderer source and synthetic tests only; no original game executable, assets or private captures.

## Build
On Debian/Ubuntu install cmake, g++, libvulkan-dev, glslang-tools, mesa-vulkan-drivers and vulkan-validationlayers.
```sh
cmake -S vulkan17 -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
python3 vulkan17/tests/make_synthetic.py build
build/asvk-render build/synthetic.asvk build/terrain.vert.spv build/terrain.frag.spv build/synthetic.ppm build/synthetic.asvs
python3 vulkan17/tests/check_render.py build/synthetic.ppm
```
CI uses Lavapipe, validation layers, synthetic terrain, texture-array mipmaps, cutouts, alpha and additive depth tests. This is an offscreen replay, not a playable native Vulkan engine yet. The live bridge, scene compiler import and swapchain integration are separate milestones.

## Alpha 4: private gameplay replay
The recovered MDL/ASTX compiler is now in vulkan17/tools/compile_scene.py.
Install Python 3, NumPy and Pillow. Game assets remain local.

    python3 vulkan17/tools/compile_scene.py frame.asvk data.zip scene.asvs --tiles terrain.astx --size 512

Optional --overrides ZIP applies loose assets. Missing terrain tiles use diagnostic
colors; unsupported geometry is counted in the JSON report. No full parity claim.
Use an ASVS scene generated from the same capture by that compiler; an ASVK alone
contains model draw records but not the model mesh/texture data. Do not upload
captures, scene binaries, or replay reports containing asset names to public CI.

Run locally (use a new output directory each time):

    python3 vulkan17/tools/replay.py --build build --frame /path/frame.asvk --scene /path/scene.asvs --out /tmp/asvk-replay

The tool validates both binary formats, reports draw-record queues and asset names,
hashes inputs, runs Vulkan, checks output structure and saves logs and report.json.
For a same-resolution P6 reference image, optionally add --reference FILE and
--max-mae N (mean absolute 8-bit RGB error). No threshold is assumed for game scenes.
--terrain-only is explicitly incomplete and must not be treated as full replay.
Successful replay does not prove model completeness, visual parity or live gameplay.
CI tests this runner exclusively with generated synthetic data.

## Alpha 5 foundation: persistent offscreen submission

The Vulkan renderer now separates one-time scene preparation and texture upload from per-frame submission. Pipelines, descriptors, buffers, images, command pool and fence persist. Each frame resets and records the command buffer, updates camera/environment push constants and submits; the repeat CLI only reads back the final frame. This is a serial, static-scene replay, not live integration or a performance benchmark. Changed scene geometry, camera-dependent transparent sorting, multiple frames in flight, resize and presentation remain future work.

    build/asvk-render frame.asvk build/terrain.vert.spv build/terrain.frag.spv final.ppm scene.asvs --repeat 12

CI compares repeated renders byte-for-byte with single-frame baselines for both synthetic scenes and checks validation logs. Real captures remain local.

## Dynamic snapshots (Alpha 5)

Two independent offscreen frame slots permit consecutive unchanged-geometry frames to be queued before waiting. Geometry changes wait for both slots and update existing host-visible mesh buffers (grow only when required). Atlas bytes are compared exactly; changed atlases rebuild the renderer. This is a single resident atlas and whole-scene geometry cache, not a per-mesh GPU instance cache. Transparent triangles are stably sorted by current eye depth in sequence mode (centroid approximation). Each manifest line specifies a complete ASVK and matching ASVS, relative to the manifest location; quote paths containing spaces. Render the final frame:

    build/asvk-render --sequence sequence.txt build/terrain.vert.spv build/terrain.frag.spv final.ppm

The snapshot sequence is a replay transport, not yet a live producer. The game retains its original OpenGL executable; no native presentation or fallback hook is installed.

## Standalone native swapchain preview (Linux/X11)
Build with libxcb development headers and Vulkan, then append --window before --repeat N. The preview uses an XCB Vulkan surface, FIFO swapchain and GPU blit from the existing offscreen color image. A standalone window is not the original game's window. Presentation is serial while offscreen submissions use two slots; it handles out-of-date/suboptimal surfaces and refreshes the swapchain. Closing the window or pressing a key stops further presentations. Win32/Wayland-native WSI and in-game rendering takeover are not implemented here. The original OpenGL game remains usable independently.

## Experimental sampled live preview
Apply the guarded patch vulkan17/tools/patch_capture_stream.py to the private Alpha 3 source tree, then rebuild using its modern/build.py and original executable. In the game's modern.ini [Modern], set VulkanStream=3 for one snapshot per 30 world frames (1..9 = every 10..90 frames, 0 disables). F10 capture remains available. The game continues OpenGL; the producer publishes a matching stamped ASVK/ASTX pair through temporary files. On a Linux desktop, run:

    python3 vulkan17/tools/stream_preview.py --game /path/to/game --assets /path/to/data.zip --build build

NumPy/Pillow required. The consumer validates captures, keeps a CPU mesh and decoded texture cache, and sends complete snapshots to a persistent Vulkan process. The XCB preview uses its own native swapchain; atlas replacement no longer destroys the device or window. Close/stop the preview or disable VulkanStream to return to ordinary OpenGL gameplay. This is not an in-game renderer switch: GL capture/readback remains expensive, live throughput and correctness have not been measured in the actual game, and the native renderer is still missing UI, lighting, particles and special geometry.

## Texture fidelity and natural-light preview

The offline scene compiler now defaults to 1024-square texture layers. Native-size RGBA sources bypass resampling, and the atlas budget uses the exact mip byte count. Larger scenes may exceed the 192 MiB cap; use an explicit smaller size until heterogeneous GPU texture storage is available. The live preview retains its lower-resolution performance-oriented setting. Hardware anisotropic filtering up to 8x is enabled when supported.

The replay renderer defaults to linear-light diffuse shading with modest normal-dependent sky/ground fill, directional sunlight and linear-light fog. Set ASVK_LIGHTING=legacy to reproduce the old shading approximation. This is not real global illumination: shadow maps, irradiance visibility/bounce and HDR compositing remain separate host integration work. No procedural detail or full-screen sharpening is forced onto artwork. Additive materials keep the existing emissive path. The existing pixel regression tests explicitly select legacy shading; an additional test checks natural-light directional contrast.
