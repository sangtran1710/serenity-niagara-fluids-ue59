> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Spring Scratch Pad verification — 2026-10-02 ICT

## Compact arrangement update

Development DLL rebuilt on UE 5.8.3; all 13 Structure tests passed. The compact
case checks normalized math sources, input types, read fallback literals and
repeatability across the six local readers. Native graph fixture screenshot
`Saved/ScratchLayoutQA/SpringCompact.png` reviewed: compact section bounds,
local reads, horizontal map trunk and anchor bypass.

Live Spring graph saved with 23 math nodes, six Map Gets and three reroutes.
All four System/emitter scripts are NCS_UpToDate; the embedded Module's standalone
compile-status field is NCS_Unknown and is not used as System compile evidence.
No dirty map/content packages remained before reopening the System editor.

CPU sequence compared at 0.2, 2.5 and 4.8 seconds with identical 1/60 DesiredAge
integration. Maximum sampled Position difference was 0.0000457764cm; Home remained
identical. Small floating-point differences remain; this is not an exact-bit or
all-times equivalence claim. Existing instance overrides were retained.

- Before: `Saved/VFXForge/Reviews/72BB3D9443BD48A86956F0A6F2E90355/Sequences/A1D1909B4E31/sequence_manifest.json`.
- After: `Saved/VFXForge/Reviews/6DFF44704AF0E00C765CC9B5B7E8C036/Sequences/E39FAD494B57/sequence_manifest.json`.
- Backup: `Saved/ScratchLayoutBackup/NS_Scratch_SpringAttraction_BeforeCompact.uasset`.

Scope remains the known Spring graph and simple native math scaffolds. Arbitrary
function calls, custom code and linked Map Get fallback graphs are not rewritten.
No performance improvement is claimed from rearranging editor nodes.

Target: ExampleProject, Unreal Engine 5.8.3-58210709, Win64 Editor.
Asset: `/Game/VFXForge/Tests/NS_Scratch_SpringAttraction`.
No MagneticCore, existing artist FX, original UE 5.7 project, or persistent level
content was changed. Transient review actors were destroyed and camera restored.
The new System editor is open; final dirty content/map package lists are empty.

## Technical checks

- Development editor DLL built successfully against the installed UE 5.8.
- Focused automation command:
  `Automation RunTests VFXForge.Niagara.Structure+VFXForge.VFXReview.RegistrationAndKnowledgeGate;Quit`.
  All 14 selected tests passed (13 Structure and one VFXReview registration/gate).
- ScratchExamples covers six recipes, typed Position, linked Home, additive force
  binding and narrow legacy migration. Repeating migration is refused.
- Final live System force-compile reports all four scripts NCS_UpToDate and
  compile_healthy=true. Asset saved and read back; Strength curve persists.
- Actual UE 5.8 solver graph reads `Transient.PhysicsForce`, not `Physics.Force`.
  The initial wrong namespace produced a compiled but stationary particle;
  correcting the binding was necessary for actual motion.

## Runtime and render evidence

CPU buffer Position/HomePosition/Velocity sampled from one particle at nine ages
from 0.2 to 4.8 seconds. Home stayed constant. Constant Strength=0 stayed exactly
at Home with zero velocity at the three sampled ages. With moving anchor and
Strength=18, the particle moved away from Home and followed the vertical motion.
With the release curve, its distance to Home decreased after the attraction ended.

Measured integration-step comparison before elevating the final visual example:

| DesiredAge step | Distance to Home at 4.8s | Maximum sampled position difference from 1/120 |
| --- | --- | --- |
| 1/30s | 0.283cm | 2.372cm |
| 1/60s | 0.243cm | 0.772cm |
| 1/120s | 0.222cm | reference |

These are sampled CPU integration results, **not measured display FPS**, an
all-times error bound, or a universal hitch-stability guarantee.

Radius=0 capture remained finite and returned near Home, but its first sample
retained 2.249cm residual displacement immediately after a live input edit.
Do not claim zero-radius stayed exactly motionless from spawn; fresh-instance
initialization after parameter edits needs a separate regression test.

Rendered onset, attraction, release and return were inspected with a fixed
camera. The final example is a deliberately plain white sprite, not a point-cloud
shell, torn cavity, magnetic orbit effect, or polished art asset.

Evidence relative to the project root:

- `Saved/VFXForge/Reviews/7F2B70884986CC15D6C465B1E42D6C9D/Sequences/7624856A46DE/sequence_manifest.json`: constant moving attraction.
- Release comparison manifests under the same review directory:
  `Sequences/46B1F1BF4527/sequence_manifest.json` (1/30),
  `Sequences/05F067874D42/sequence_manifest.json` (1/60),
  `Sequences/34DEB64B4959/sequence_manifest.json` (1/120).
- `Sequences/186BBB404D06/sequence_manifest.json`: Strength=0.
- `Sequences/0B57FA074819/sequence_manifest.json`: zero-radius finite-value check.
- `Saved/VFXForge/Reviews/7F2B70884986CC15D6C465B1E42D6C9D/Sequences/F79B0A3B4804/sequence_manifest.json`: final elevated example, images and CPU samples.
- `Saved/VFXForge/Reviews/7F2B70884986CC15D6C465B1E42D6C9D/session_end.json`: transient cleanup.

## Remaining limitations

An earlier broader run passed Structure and registration, but the unrelated
existing `VFXForge.VFXReview.FixedBoundsCompileReadBack` test failed; the next
TransientLifecycle test did not complete. The full VFXReview suite is not green
and was not repaired in this focused Scratch Pad change.

No GPU particle readback, many-particle visual validation, cost profiling,
packaged runtime, or production-readiness assessment was performed. CPU samples
are limited to 16 particles/emitter/frame, simulation-space coordinates, and
buffer indices rather than persistent IDs.
