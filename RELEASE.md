# v0.1.0-alpha.1 — experimental source release

A standalone, host-owned WebGPU temporal reconstruction library for Blood.
Six compute modules are unchanged from pmndrs/upscaler v0.6.2 (MIT, Dennis Smolek;
AMD attribution and applicable MIT notices retained). Original contributions
include the Blood API, resource and temporal-history orchestration, diagnostic
and timing tools, and optional quality refinements.

No official AMD FSR2/FSR3 parity, frame generation, application FPS improvement,
or universal hardware compatibility is claimed. Native/physical qualification
remains incomplete for the exact release package. Included Linux Vulkan
(llvmpipe) receipts establish correctness only; prior Apple M5 Pro Metal
scratch-build data is summarized in TIMESTAMP.md. Not a game engine.

Start with README.md and API.md; read PORTABLE.md for compatibility and
reproducibility. The default loader is wgpu-native 29.0.1.1; bgpu-native 0.1.5
is optional. No prebuilt SDK, binary, private source history or game assets are
distributed. Preserve LICENSE and notices/. Experimental interfaces may change.
