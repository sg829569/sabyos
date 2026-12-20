sabyWine 1.5.1 - sabyOS Wine layer
===================================

sabyWine is the sabyOS build of Wine. It starts from the Wine 11.0
combined 32-bit/64-bit runtime (Kron4ek/Wine-Builds) and adds:

- sabyOS profile settings: Windows 10 mode, short app close timeouts,
  no Mono/Gecko installer prompts, esync/fsync.
- DXVK support when a real Vulkan device is present (WineD3D fallback on
  VMware and software Vulkan).
- Microsoft open-source components used by the layer:
  - DirectX-Headers (MIT) in ms-oss/DirectX-Headers
  - DirectX Shader Compiler DXC (LLVM/MIT) in ms-oss/dxc;
    dxcompiler.dll and dxil.dll are copied into the Wine profile for
    Direct3D 12 programs.
- Optional LiberNT NT mode: starts LiberNT (GPL-3.0, ReactOS fork) in a
  QEMU virtual machine for programs that do not run in Wine yet.
  LiberNT is a complete NT operating system, not a Linux library, so it
  runs as a virtual machine beside Wine.

Where sabyWine runs
-------------------
1. Inside the combined sabyOS Compatibility Layer (runner "compat",
   profile ~/.wine-sabyos). sabyWine is the default engine there when it
   is installed.
2. As its own layer (runner "sabywine", profile ~/.wine-sabywine) with
   its own DXVK and tuning.

Tools in the same layer
-----------------------
- GE-Proton and Proton (UMU-Proton) are started with umu-launcher
  (bundled) from the combined layer. Use engine "ge-proton" or "proton".
- Run: sabyos-win-layer run --engine ge-proton -- game.exe
- Or in sabyOS Settings choose the Proton layer.
