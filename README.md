# F1 25 Enhanced

## Introduction

Custom single-player PC rendering tweaks for F1 25: native CAS bypass, experimental native VMB, adjustable original shutter, car/wheel rejection, and lens/lighting controls.

| Supported game | Graphics enhancements |
| --- | --- |
| [F1 25](https://github.com/takagiginjo/F125_Enhanced/tree/experiment/adaptive-vmb2) | Adaptive camera/object VMB, 8/16 samples on adaptive builds, CAS bypass, CA and defocus, native shutter and vehicle-edge protection. |

Features vary by branch and build; successful compilation does not imply in-game validation. Experimental effects may need adjustment or fallback to native rendering.

## How to install

1. Back up your existing mod files and configuration. Close the game.
2. Download the package for your exact game and branch from [Releases](../../releases) or a successful [Actions build](../../actions). Extract the archive; do not install probe/debug artifacts.
3. Install [ReShade 6.8 with full add-on support](https://github.com/crosire/reshade/releases/tag/v6.8.0), where the selected package requires it. Only use add-ons where permitted (offline/single-player recommended).
4. Follow the game's package instructions for the exact directory. Remove previous versions of the same addon; preserve any required companion folders and DLLs. Only install the game-specific binary.
5. Launch and open the ReShade overlay (Home by default). Verify that the mod's panel appears before enabling effects.

An RTX GPU and a compatible separately obtained NVIDIA runtime are required for DLSS/DLAA, where offered; they are not requirements for standalone effects unless the selected build specifically says so.

Use the packaged F125 add-on and matching `F125DXC/` folder, plus `F125Enhanced.ini` in the process working directory when provided. Keep native MB enabled. Use only in modes that permit add-ons; do not bypass anti-cheat. [Native live colour experiments](https://github.com/takagiginjo/F125_Enhanced/tree/native-live-colour) are separate builds.

## Menus and sliders

Motion Blur: Original or Vector, shutter and rejection. Lighting: CA, bloom/colour controls and certain lens options depending on branch. CAS bypass suppresses the stock sharpening pass. Start with neutral lens settings and the lower sample preset where offered.

## Acknowledgements

Thanks to the ReShade and Microsoft DirectX Shader Compiler contributors and the earlier Enhanced vector motion blur work.

Thanks to [crosire and the ReShade contributors](https://github.com/crosire/reshade) and the maintainers of the underlying SDKs. Custom rendering and testing by the Enhanced project, with AI-assisted development. All upstream credits and license notices remain applicable. Unofficial community mods.

---

## Previous build notes

# F125 Enhanced v0.4.1 experimental
CAS bypass unchanged. ReShade 6.8.0/API 20. Experimental native Vector Motion Blur replaces apply_new PSOs 0fb42390d3d14167 and 801bc1458756ac41. Other passes stay native. Native processed velocity t4, color t0, b0 c11 and b4 c343. 32 taps, depth-order and velocity rejection are experimental.
Install addon in permitted ReShade location; remove prior version. Place F125Enhanced.ini in process working directory. Vector=0 selects original motion blur with shutter adjustment; Vector=1 experimental. ShutterSpeed snaps to 0,25,50,75,100,150,200; 50 uses native radius. Changes affect new pipeline binds. No overlay slider. If clone fails original remains. Test 0/50/200 and original with game MB enabled; send F125Enhanced.log. Windows compilation and rendering not verified. Do not use where addons are prohibited.

Native shutter experiment: exact-hash gated runtime DXIL patch of generate_velocity_buffer and both legacy apply variants. The native length factor is multiplied by preset/50. No shared buffer mutation; native sampling and rejection retained. At 50 the original pipeline is used. The native generation shader is changed only in Original mode to avoid double scaling Vector mode. DXC assembly, validation and pipeline creation must succeed or the original pipeline remains. Keep the packaged F125DXC folder beside the addon; put INI in process working directory. At 0 native radius is scaled to zero but other native processing may remain. Test original 50 and 200 first. Native clone availability and actual bind are logged. Not yet Windows or game tested.

## v0.4.13 — saved bloom fence mode
The existing Wider, softer bloom override is the default for fresh and older INIs without a BloomFenceMode key. [Lighting] BloomFenceMode=0 uses the saved individual radius/threshold sliders, 1 forces 100%/100%, 2 forces 150%/75%. Changing the dropdown persists only that key; reset lighting to native saves 0. Intensity and other lighting controls remain independent. Radius/threshold sliders are not effective while either override is active; select Off for custom values. The diagnostic 800% boost remains temporary. Keep your existing F125Enhanced.ini when upgrading; no shader algorithms changed. Check startup log edge=2 by default or selected saved value after restart. Windows build and game validation required.

## v0.4.14 — Rockport atmosphere experiment
New Rockport Atmosphere colour grade and live strength slider (0–200%, 25% steps). Moving strength selects Rockport without changing the other lighting sliders. The visual preset also selects a suggested lighting balance; existing saved grade indices 0–4 are unchanged. Grade=5 selects Rockport; RockportStrength=100 is the default strength when selected. At 0% the native colour grade is used, with bloom still independently adjustable. Warm RGB balance and desaturation are artistic approximations, not a faithful reproduction of MW2005's colour pipeline. Existing DXIL validation and native fallback remain. More tonemap PSO variants can increase startup time. CA probe remains available, no CA effect or independent saturation/contrast sliders yet. No FPS limiter changes. Windows build and in-game SDR/HDR validation required.

## v0.4.15 — native chromatic aberration experiment
Lighting / Chromatic aberration (native scale), 0, 50, 75, 100, 125, 150, 200%. Default 100% preserves native behavior; 0% zeros chromaticAberrationParams.x, 100% uses the original PSO. The other values multiply the original coefficient rather than forcing CA when the engine supplies zero. Three exact shader hashes (527b8eb277113050, b770d200d46535dd, c10b4b9375cdb486) with checked DXIL anchors. Existing lens distortion, HUD composition, grading and motion blur are untouched. Visual presets leave CA independent; reset lighting restores 100%. Diagnostics show clone availability and binds. No radius or lens distortion slider in this build: their independent semantics are unverified. Runtime validation required; failed clones fall back to native.

## v0.4.16 — forced CA
Supersedes the multiplier experiment. ChromaticAberration=0 disables, 50–200 selects absolute coefficient 0.005–0.02, -1 selects native. The slider's last step is Native. Custom radial displacement uses centered input UV instead of native distortion delta so identity lens distortion does not zero the effect. Native RGB sampling and lens transform preserved. The engine CAS-active bypass is not changed. In-game verification required. Existing INI 100 now means custom 100, not native; fresh default 0.

## v0.4.17 — CA sampling branch
Log confirms all seven clones and replacement binds. For nonzero custom CA only, force casActive comparison to the native RGB sampling path; exact anchors verified in all three captured disassemblies. Off and Native retain the original CAS selection. This also bypasses the final CAS-active textureLoad path for custom CA; possible change in final resampling sharpness. Runtime test required.

## v0.4.18 — softer radial CA
Custom coefficient reduced fivefold to 0.002 at 100% (0.004 at 200%). Centered UV displacement now weighted by twice the squared radius, producing cubic radial falloff and near-zero displacement in the center. Existing CAS branch selection, RGB sampling, 0% and Native fallbacks preserved. No independent radius slider yet; avoids multiplying existing pipeline variants before validating the new falloff. In-game validation required.

## v0.4.19 — wheel protection and Colour Lab
Experimental car protection expands the near-depth region slightly, tolerates more center motion, and rejects depth/motion discontinuities near the car, including rotating tyres. Native fallback retains stock rejection at reverse depth >0.03 (previously 0.05); distant background remains unrestricted. This is a heuristic, not a car ID mask; replay validation required.

## v0.4.20 — native-only cleanup
Removes the optional Colour Lab effect and its UI notice. Retains v0.4.19 wheel protection unchanged, existing native grading presets and all other controls. Select Vector and Car protection (refined experimental) in the overlay; selection is persisted as [MotionBlur] Vector=1 and SoftRejection=4 in F125Enhanced.ini and restored at startup. Keep your existing INI when updating. If previously installed, delete F125ColourLab.fx from your ReShade shader directory. Native custom preset editor deferred; replay testing still required.
