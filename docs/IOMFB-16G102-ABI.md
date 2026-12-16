# IOMobileFramebuffer 16G102 user-client ABI (extracted, read-only)

Source: 048-78033-095.dmg dyld_shared_cache_arm64 -> dsc_extractor.bundle;
IOMobileFramebuffer sha256 ee9d6b3caa4999e523a55cc477f42574e6125e9e9f13ff648f0eaec59b267214,
backboardd sha256 4979e93a9e8e775ee3875e1cf94d4e544a2d724296c5f0e538593e9de23211ba.
Method: otool -tV, IOConnect* call sites resolved against cache IOKit addresses
(logs/iomfb-selectors.txt). Counts read from w3 / [sp] output-count stores.

| sel | framework fn | call | scalar in | out |
|---|---|---|---|---|
| 3 | kern_GetLayerDefaultSurface | Scalar | 2 | 1 scalar |
| 4 | kern_SwapBegin | Scalar | 0 | 1 scalar (swap id) |
| 5 | kern_SwapEnd | Struct | struct 0x278 bytes | none |
| 6 | kern_SwapWait / WithTimeout | Scalar | 3 | 0 |
| 7 | kern_GetID | Scalar | 0 | 1 |
| 8 | kern_GetDisplaySize | Scalar | 0 | 2 (w,h) |
| 17/27 | Set/GetGammaTable | Struct | - | - |
| 18 | IsMainDisplay | Scalar | 0 | 1 |
| 20 | SwapSignal | Scalar | - | - |
| 52 | SwapCancel | Scalar | - | - |
| 53 | SetCanvasSize | Scalar | - | - |
| 72 | Enable/DisableNotifications | Scalar | - | - |

SwapSetLayer issues NO kernel call: layer state is batched into the
SwapEnd 0x278-byte transaction struct (framework copies from fb+0x18).
Matching: IOServiceMatching("IOMobileFramebuffer") (also AppleWirelessDisplay,
AppleADBE1 for virtual/external); property keys seen: external, built-in,
IOMFBMaxSrcPixels, IOMFBScalingLimits, DisplayPipePlaneBaseAlignment,
DisplayPipeStrideRequirements, MaxSrcRectWidth, MaxSrcRectTotal.
backboardd imports only _IOMobileFramebufferOpen, _IOMobileFramebufferSetDebugFlags.
Unresolved: field layout inside the 0x278 SwapEnd struct (layer surface id /
rects offsets) — driver treats it as opaque-sized, validated length only.
