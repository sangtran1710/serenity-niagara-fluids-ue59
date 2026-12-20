# P25N Physics / Simulation Stage Review

## Playbook receipts
- `E:\VFXForge-Suite\playbook\00. Meta\EFFECT_RECIPE_INDEX.json`
- `E:\VFXForge-Suite\playbook\02. VFX Field Guide & Masterclass\Field Guide\09. Agent Recipes\12. Procedural Caustic and Volumetric Energy Flow Material.md`
- `E:\VFXForge-Suite\playbook\02. VFX Field Guide & Masterclass\Field Guide\01. Foundations\31. Divergence và Curl ở Mức ...md` (targeted curl/divergence note)
- Verified-techniques JSON was not present at the prescribed `C:\Users\ADMIN\.gemini\config\skills\vfx-reference-art-qc\knowledge\verified-techniques.json` path in this runtime.

## Evidence inspected
- Reset brief `02_PROJECT_RESET_SITUATION_AND_GOALS.md`
- Acceptance `P25N_ACCEPTANCE_GOAL.md`
- Active capture `P25N_ACTIVE_CAPTURE_UPDATE.md`
- `Deliverables/Stage1_P25N_Proof_Active/frame_0000.png`, 1920x1080
- `Deliverables/Stage1_FOV78/CaptureManifest.json`
- `get_niagara_compile_diagnostics.json`
- `Deliverables/Validation_AfterRestart/get_niagara_stack_issues.json`

## Findings
The front proof is edge-clean and populated, but reads as a broad bright mound. Tips are blunt, the camera-ward pull is not legible, and internal curl continuity has sparse holes. The measured median optical speed is 18.41 px / 0.25 s, above the 16.5 gate. Niagara compile diagnostics report healthy compilation with zero errors and zero warnings. Stack validation still reports 24 warnings, including repeated `Zero attributes defined on grid` on Grid3D FLIP data interfaces.

## Proposed topology / physics repair (scratch brief, no asset mutation)
1. Preserve the existing smooth bounded curl warp and edge tapers. Add a separate **tip carrier** in Simulation Stage, evaluated after the broad ridge field and before render sampling. Use three seeded ridge anchors with deterministic hash, each carrying a normalized tangent and camera-ward depth component.
2. Advect tip particles with divergence-free curl velocity plus a bounded camera-ward term `v_cam = tipPull * smoothstep(0.35,0.92,tipProgress) * cameraForward`, then project back toward the local ridge tangent. Clamp `|v_cam|` and use critically damped integration to avoid optical overshoot.
3. Replace the current uniform ridge activation with hierarchical weights `0.55 / 0.30 / 0.15` for hero / companion / micro formations. Scale cross-section inversely with progress so tips taper continuously instead of ending as bulbs.
4. Close curl gaps by adding a signed-distance cohesion pass around the ridge centerline. Deposit only when distance is below one particle diameter and fade density with `smoothstep` rather than deleting isolated particles. This maintains one continuous ground-to-curl manifold.
5. Couple ground depth motion to the same velocity field with a low-gain Z component. The ground should receive `0.18 * tipPull` of the curl field, preserving continuity without lifting the bed into a mound.
6. Use a two-window fade. Hold radius and cohesion through the first 62% of fade, then reduce alpha and radius over the remaining 38%. This follows the current P25N intent while avoiding polka-dot breakup.
7. Simulation Stage ordering should be `sample ridge field -> compute tangent/depth pull -> divergence-free advection -> cohesion/deposit -> fade`. Do not introduce a new renderer material or texture in this pass.

## Acceptance prediction
- Compile: PASS from existing diagnostics, pending actual graph edit.
- Tip camera-ward: FAIL in current proof, expected improvement with tip carrier.
- Scale hierarchy: FAIL/currently weak, addressed by 0.55/0.30/0.15 weights.
- Ground-curl continuity: FAIL/current mound and holes, addressed by shared field and cohesion pass.
- Fade: NOT proven in still, requires motion capture.
- Overall P25N: FAIL current checkpoint. No claim of pass is made.

## Capture metadata
Existing active capture manifest: seed 42, 1920x1080, dt 0.0166666667, warmup 60 ticks, camera location X=-450 Y=0 Z=140, rotation P=-17.28 Y=0 R=0, FOV 60, ACES tonemapped, EV100 0. Frame 0000 SHA256 `F197155D658F9B018E051EA55CF72F15C7F86293F994919E4B857B5C785B8807`.
Compile diagnostics SHA256 `3ADE88171AE880C1EBFF26E7A8B23D4D25B2739D649B28AD4A9FBECC4A79969F`.

This is a scratch review only. No Unreal asset was edited and no save/commit/push was performed.
