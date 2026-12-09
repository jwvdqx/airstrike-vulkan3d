# Alpha 6 shader library (development milestone)

This generator ports the nine production remaster shader pairs and the shadow-filter test to GLSL 450 with Vulkan 1.0 SPIR-V. Three new programs implement soft-knee separable bloom, optional linear-light display grading, and premultiplied UI with optional SDF coverage. The original compatibility sources are required to build the nine original programs; copy the shader-only files from the Alpha 3 modern directory into vulkan17/legacy, keeping the new files. The downloadable development bundle includes them. No original executable or game assets are required for shader compilation.

    python3 vulkan17/tools/port_shaders.py --out build/shader-port
    python3 vulkan17/tools/port_shaders.py --out build/shader-parity --strict-parity

Public CI builds the three new shaders without requiring the private Alpha 3 archive. The generator outputs explicit UBO member offsets, sampler bindings and vertex input locations in abi.json. Do not replace the existing atlas replay pipeline's shaders blindly: they have a different ABI. The original matrices use GL clip space, and the vertex wrapper maps depth into Vulkan's 0..1 clip range. Use logical bottom-left intermediate row ordering with a positive viewport and a final vertical presentation flip. Match winding and texture orientation to that convention. Legacy scene colors are display encoded; do not decode twice. The new display pass can preserve neutral RGB or apply exposure, bloom, saturation, contrast and filmic mapping; a true HDR chain needs floating-point render targets. UI should be composed after display grading with ONE / ONE_MINUS_SRC_ALPHA blend factors.

Optional water micro-ripples and filtered solar glints use modernTuning.x/y (0..1). Safety bounds cap light, particle and wake loops at declared array sizes; inverse-transpose model normals support nonuniform scaling. The strict-parity option disables these modifications (not the coordinate/ABI conversion).

Host work remains: per-draw uniform packing, original texture bindings, dynamic sun/local shadow maps and sampled depth, reflection/refraction passes, particle capture/instancing, UI submission, blend/depth state mapping and actual game frame presentation. This is a compiled shader library, not a completed live render graph. 
