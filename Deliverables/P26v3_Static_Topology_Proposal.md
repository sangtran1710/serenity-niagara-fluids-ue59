# P26v3 static topology review and next-step proposal

## Scope and evidence

Reviewed `Codex_UE59_Harness/p26_pulled_spires_hlsl.py`, `apply_p26_lookdev.py`, `03_VISUAL_REVIEW_AND_3X4_HANDOFF.md`, and the 1:1/3:4 P26v3 previews in `Deliverables/P26_Lookdev_Preview/`. UE/MCP was unavailable during this review. No Niagara, material, level, or tracked asset was edited. This is a static design proposal only.

## Diagnosis

P26v3 has a dense ground bed and smooth fade, but the lifted forms remain ribbon sheets. The cause is structural.

1. `SP_P23_CurlVeilSpawn` stores one arc scalar, one lateral offset, a packed plume id, and random death. It samples a single 2D crease. There is no second cross-section coordinate and no depth coordinate for a curl volume.
2. `SP_P23_CurlVeilUpdate` reconstructs the target from `EVAL_P26_CREASE_PT`, then applies `s_norm0` along one normal. `target_pt` is therefore a moving strip. `converge_fac` changes `L_cur` for every particle as height increases, which creates broad mechanical fins and blunt sheet ends.
3. Camera-ward motion is supplied as a common +Z velocity. It is not represented by a camera-ward centerline/tip position, so the tip cannot read as a distinct 3D end from multiple views.
4. Color is selected from global `UVIn.x` quartiles in `build_hlsl_applycolor_p26`. The large bands therefore smear across formations instead of following a formation's local surface.
5. `final_alpha` is good for a slow fade, but the kill branch removes particles when `final_alpha < 0.004 && nAge > 0.45`. This can open holes while a formation is still visually present.
6. `EVAL_P26_GROUND_COUPLING` evaluates all seven plumes repeatedly in spawn and update. At the stated 390,000/s rate this is a risk to the 60 FPS target even before adding true volume geometry.

## Recommended topology

Keep the dense bed as a separate ground emitter. Replace the lifted emitter's strip representation with one parameterized curl volume and optional tip pass.

### Ground emitter

Keep E1 as the only PBD/contact emitter. It owns the continuous bed and its local height field. Do not use its floor sprite/material on the airborne curl pass.

### Curl volume emitter

Use these per-particle attributes at spawn.

- `P26PlumeId` as an integer 0..6
- `P26ArcU` in -1..1 using a deterministic low-discrepancy sequence
- `P26CrossXY` as a uniform disk sample, `r = sqrt(h0)`, `angle = 2*pi*h1`
- `P26TipSeed` for lifetime and fine breakup

A temporary `Particles.P26CrossXY` vec2 is cleaner than overloading the current `OutVeilData` packing. If a new attribute is unavailable, reserve `VeilData.x/y` for `ArcU/CrossX` and add `P26CrossY` as a second attribute. Do not encode alpha and cross-section in the same component.

At update, evaluate a centerline `C(u)` in 3D. The centerline must contain the height and camera-ward depth directly.

```hlsl
float3 C(float u, int k, float t)
{
    // Existing EVAL_P26_CREASE_PT supplies XY. Add an explicit Z profile.
    float2 xy = crease_xy(k, u, t);
    float s = saturate((u + 1.0) * 0.5);
    float z = FloorZ + rootHeight(k) + H_k * smoothstep(0.0, 1.0, s);
    float tip = smoothstep(0.72, 1.0, s);
    z += tip * tip * cameraWardDepth(k);
    return OwnerPos + float3(xy, z);
}
```

Build a stable frame from finite differences of `C(u)`.

```hlsl
float3 T = normalize(C(u+du,k,t) - C(u-du,k,t));
float3 R = normalize(float3(0,1,0) - T * dot(T,float3(0,1,0)));
float3 B = normalize(cross(T,R));
float tip = smoothstep(0.70, 1.0, (u+1.0)*0.5);
float width = lerp(rootWidth(k), tipWidth(k), tip);
float depth = lerp(rootDepth(k), tipDepth(k), tip);
float3 target = C(u,k,t) + R*(P26CrossXY.x*width) + B*(P26CrossXY.y*depth);
```

This gives each curl a real cross-section, preserves a connected body, and produces a tip whose centerline itself moves toward the camera. The tip should taper its cross-section, while `C(u)` stays continuous. Remove the current per-height `L_cur` collapse and do not converge every particle toward one 2D crease.

Blend the root into the bed with a short contact bridge. For `z < H_loc + bridgeWidth`, blend the centerline target to the E1 surface and retain a small cross-section. This closes the visible seam without making the entire curl flat.

### Optional tip pass

If the volume pass still lacks a readable point, add a low-rate `CurlTips` emitter using the same `P26PlumeId` and `P26ArcU` source attributes. It should cover only `ArcU > 0.70`, use a smaller 3D cross-section, and share the same centerline. This is a separate visual layer, not a second unrelated ribbon.

## Color separation

Replace global `UVIn.x` quartiles with formation-local coordinates.

- Select a base palette index from `P26PlumeId` using three scale families, large, medium, and small.
- Add one smooth local band coordinate from `ArcU`, cross-section angle, and a low-frequency noise term.
- Blend adjacent palette entries with `smoothstep` instead of hard quartile transitions.
- Preserve `User.ColorTexture` as the source of the palette. A black texture must still produce black output.
- Keep ground and curl palette coordinates consistent at the root bridge so pigment does not jump at the bed-to-curl seam.

## Fade and lifetime

Keep the current continuous alpha curve, but move the kill condition close to the end of life. A particle with alpha below 0.004 should only be killed after `nAge > 0.85` or when it leaves the simulation bounds. The visual fade can start around 0.55 normalized age and finish at 1.0. This prevents holes appearing in still-active curls.

## Performance and validation plan

1. Build the curl volume in a scratch Niagara system. Leave master untouched and use `save_asset=false` during iteration.
2. Compile, then inspect stack issues and material/renderer hygiene before any visual claim.
3. Capture isolated neutral-grey 1:1 frames for front, side, and 3:4. Inspect raw frames at 100% for square clipping, gaps, flat fins, and tip readability.
4. Capture 31-frame motion clips with fixed seed, `dt=1/60`, and 120 warmup ticks. Record manifest hashes.
5. Compare against the same reference frame and camera for 1:1 and 3:4. Evaluate bed continuity, curl bridge, scale hierarchy, camera-ward tip, color separation, and fade as separate checks.
6. Run a 300-frame standalone performance capture at 1080p for both aspect ratios. Record average FPS, p95 frame time, max frame time, and hitches above 50 ms. The seven-plume loop should be evaluated once per particle where possible. Avoid adding a new 7-plume loop to both spawn and update.

## Current verdict

P26v3 is useful as a dense-bed and fade baseline. It is not an acceptable organic 3D curl topology yet. The next experiment should change the lifted representation from a 2D strip to a centerline-driven 3D volume. Scalar tuning of the current `converge_fac`, `sweep_r`, or `TipTaperStrength` alone will not solve the visible mechanical sheets.
