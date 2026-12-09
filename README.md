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
