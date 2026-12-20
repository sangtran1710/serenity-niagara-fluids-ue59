# Scratch Pad graph examples (UE 5.8)

Open systems under `/Game/VFXForge/Tests`. Double-click the named module in
the emitter stack to see its editable graph. These are small learning examples,
not the MagneticCore effect or a production-ready VFX pack.

| System | Local module / stage | What to try |
| --- | --- | --- |
| NS_ScratchPadNodeDemo | SP_AddDemo / ParticleUpdate | Change A/B; Map Get -> Add -> Map Set writes Particles.VFXForgeDemoValue. |
| NS_Scratch_MultiplyClamp | SP_MultiplyClamp / ParticleUpdate | Value × Gain clamped between Min/Max. Defaults 0.8 × 2 -> 1. This writes a diagnostic float, not visible sprite color. Keep Min <= Max. |
| NS_Scratch_PulseSize | SP_PulseSize / ParticleUpdate | Size × max(BaseScale + Amplitude × sin(2π × System.Age / safePeriod), 0.05). Period has a 0.01-second minimum. Default Size 40×40, Period 1.5s, Amplitude 0.65, BaseScale 1. Stationary particles make the size pulse easy to inspect. |
| NS_Scratch_VectorScale | SP_VectorScale / ParticleSpawn | Direction × Speed writes initial Velocity before the update solver. Instance defaults Direction (0.8,0,0.6), Speed 120cm/s. Direction is NOT normalized: its length also scales speed. |
| NS_Scratch_ColorLerp | SP_ColorLerp / ParticleUpdate | ColorA/ColorB blended by clamped Alpha into Particles.Color (RGBA, linear space). Alpha 0 selects A, 1 selects B, 0.5 mixes them. Place after other Color writers. |
| NS_Scratch_SpringAttraction | SP_SaveHome / ParticleSpawn; SP_SpringAttraction / ParticleUpdate BEFORE Solve Forces and Velocity | Save HomePosition after location; add spring, damping and moving-anchor acceleration converted to Transient.PhysicsForce with particle Mass. Solver alone integrates Position/Velocity. |

## Graph layout

`layout_niagara_scratch_pad_graph` packs Spring into Anchor, Falloff, Attraction,
Spring, Damping and Force. Six small Map Gets read the same incoming map. Node
spacing uses native widget measurements; primary internal connections align by
arranged pin rows when available. A map junction and an anchor bypass keep long
wires out of the calculation groups. Map Set is near Force, on the map trunk.
Math operations, input types, fallback values and stack overrides are preserved;
reader pins and routing links change. Individual annotation bubbles are hidden.

Small single-reader native graphs (Multiply/Clamp, Pulse, Vector Scale, Color
Lerp and Save Home) also use measured widget widths/heights. Dependency columns
are packed with clearance, the map trunk stays above the calculations, and Map
Set follows the final column. Their exact pin links/types/defaults are unchanged;
they do not receive additional readers or reroutes. Other multiple-reader graphs
are refused before mutation rather than partially arranged.

Close the System asset editor before layout and reopen afterward. Changes are
transactional and repeated layout reuses comments, readers and junctions. Scope:
the known 23-operation Spring recipe or simple single-Map-Get math scaffolds,
up to 128 math nodes. Linked fallback graphs and arbitrary function-call/custom
graphs are not rewritten. Existing unrelated comments remain untouched; their
positions may need manual adjustment. Legacy `layout_only` is still position-only
on a single-reader scaffold; use the layout tool to split Spring reads.

Verified on UE 5.8.3: Development build, all 13 Structure tests, normalized math
sources/types/fallback preservation and repeatability. Optional
`-ScratchLayoutCapture -RenderOffscreen` writes
`Saved/ScratchLayoutQA/SpringCompact.png` using a native graph widget. This is a
test fixture capture, not a screenshot of the user's docked tab.

The single-reader extension passed the same 13 Structure tests on UE 5.8.3
(2026-10-02 local date). New assertions cover all five small recipes: exact
links/types/literals, non-overlapping measured native rectangles, stable repeated
positions, and no position mutation when unrecognized multiple readers are
refused. Evidence: `Saved/Logs/ScratchCompactValidation.log`, exit code 0.
The loaded bridge schema was checked after restarting the editor. Fixture
captures show the calculation groups; Pulse's right edge is cropped and is not
a complete handoff screenshot. No new effect-motion or performance claim is
made for this editor-layout-only extension.

## Useful variations

- MultiplyClamp: Value 0.2 / Gain 2 -> 0.4; Value 0.8 / Gain 2 -> 1;
  Value -0.5 / Gain 2 -> 0, with Min 0 / Max 1.
- Pulse: Amplitude 0 disables modulation; Period 0 remains finite via the
  safety clamp. Size components should stay positive. Reset restarts System.Age.
- Vector: Speed 0 stops new particles; negative Speed reverses motion;
  Direction (0,0,1) points up. Changes in ParticleSpawn affect newly spawned
  particles, so Reset before comparing.
- ColorLerp: Alpha -1 behaves like 0; Alpha 2 behaves like 1. RGBA alpha is
  blended too; transparent endpoints can hide sprites. Niagara's Lerp UI Alpha
  pin is internally named `C`, not `Alpha`.

## Authoring through MCP

1. Create/open a System and insert a blank local module using
   `create_niagara_scratch_pad_module`.
2. Close that System asset editor, preserving/applying any artist edits first.
3. Run `build_niagara_scratch_pad_example` with `recipe` set to
   `multiply_clamp`, `pulse_size`, `vector_scale`, `color_lerp`, `spring_home`, or `spring_attraction`. It refuses a nonblank graph.
4. Reopen the System, inspect exposed inputs, and review rendered motion.
5. `layout_only` preserves values and wiring. `pulse_simulation_time` upgrades
   a legacy six-operation pulse from Engine.Time to System.Age without rewiring.

The builder uses typed native Niagara math nodes, transactions, compile/save,
and closed-original-graph editing. It does not claim to repair all Scratch Pad
Apply clone crashes or implement arbitrary graph/HLSL authoring.

## Spring Attraction contract

- Use `spring_home` in ParticleSpawn **after** location. Build this graph before the Update graph.
- Use `spring_attraction` in ParticleUpdate **before** Solve Forces and Velocity.
- All positions and MotionOffset must use the same simulation space. HomePosition is Niagara Position, not a truncated world-space vector. Local-space emitter is easiest to move as an actor.
- `anchor = AttractorPosition + MotionOffset * sin(2*pi*System.Age / max(PeriodSeconds,0.1))`.
- `w = saturate(1 - length(anchor-HomePosition)/max(Radius,1))`.
- `a = K*(HomePosition-Position) - D*Velocity + Strength*w*(anchor-Position)`.
- `Transient.PhysicsForce += Mass*a`. **Physics.Force is not the UE 5.8 solver binding.** No direct integration and no manual DeltaTime multiplication. `spring_solver_force` repairs only the legacy 23-op demo namespace while preserving wires/defaults.
- This is a radial tether demo, **not** inverse-square magnetism or a finished torn-shell solver. K/Strength clamp to 0..100, D to 0..30 for the test envelope; not a blanket hitch-stability guarantee.
- Defaults: K=9, D=6, Strength=18, Radius=300cm, Period=3s, anchor=(100,0,0), MotionOffset=(0,0,60). Strength=0 removes attraction; MotionOffset=0 gives a static anchor; Radius=0 stays finite.
- `capture_vfx_review_sequence.simulation_step_seconds` supports 1/30, 1/60, 1/120. This changes DesiredAge integration, **not** measured display FPS. Optional `sample_cpu_particles` reads Position/HomePosition/Velocity from the CPU buffer (up to 16 per emitter/frame), in simulation space; no GPU readback. Buffer indices are not persistent particle IDs. Bounds alone are not proof of motion.

## Saved live spring example

The saved `NS_Scratch_SpringAttraction` instance uses one CPU sprite, burst once
per five-second loop, zero initial velocity, and a five-second lifetime. Its
SystemLocation Offset is (0,0,150)cm, Home is stored after that location, and
AttractorPosition is (100,0,150)cm. The height avoids clipping the review floor.
This instance is world-space: moving its actor does not move the authored anchor.

Strength is a FloatFromCurve dynamic input sampled by particle normalized age:
18 through age 0.4, linearly falling to 0 at 0.45, then remaining 0. Thus each
loop attracts for about two seconds, releases over 0.25 seconds, and returns
toward Home. Change MotionOffset to zero to compare a static anchor. To replace
the curve with a constant, use the explicit `set_niagara_module_input_source`
literal operation; the ordinary constant setter deliberately refuses to erase it.

Live verification on UE 5.8.3: motion and fixed Home were read from the actual
CPU buffer, and rendered onset/attraction/release/return frames were reviewed.
See [Spring test report](ScratchSpringVerification.md) for scope and limitations.
