# F125 Enhanced v0.3 preview

Experimental source overlay for the existing F125_Enhanced checkout. Only CAS and motion blur are targeted. ReShade 6.8.0 / API 20, D3D12, x64. Use only where add-ons are permitted.

## Implemented
- Exact FNV-1a 64-bit matches for the three captured CAS compute shaders. Quality and Fast replace sharpening with bilinear resizing; Sharpen Only copies RGB. Original resource registers, dispatch tile and alpha=1 retained. Shader bytecode is compiled by DXC and embedded in the addon.
- Motion blur: exact matches for eight captured pixel shaders, logging pipeline layouts and binding event types. No motion blur data is modified in this preview; live shutter speed is NOT implemented. The 236-byte b0 layout has dynamic/static velocity scales at 208/212, maximum length at 216 and length scale at 220. The runtime binding type and data lifetime still need to be established before patching.

## Build and test
1. Extract this ZIP into the root of the existing repository (including .github). Do not replace .git. Commit changes in GitHub Desktop, push main. The existing build workflow runs on push, or use Actions > Windows F125 Enhanced > Run workflow.
2. Download F125Enhanced-v0.3-preview artifact. Remove the old F1GraphicsProbe addon from the addon directory, install F125Enhanced.addon64. Use a permitted offline session. Revert by removing the new addon and restoring the old one.
3. Test CAS at native resolution and at a scaled resolution. If the image breaks, remove the addon. Collect F125Enhanced.log from the game's process working directory after a short race/replay. It records replacement requests, not proof that the GPU executed them; compare screenshots to confirm.

No Windows compilation or runtime validation has been performed here. No FPS limiter, other features, or protection changes. No live controls in this preview.
