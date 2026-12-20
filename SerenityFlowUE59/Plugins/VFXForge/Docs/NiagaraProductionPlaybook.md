# Niagara Production Playbook

This document is a project-neutral evidence and decision guide for AI-assisted
Niagara work. It does not prescribe one effect style. Its purpose is to prevent
an agent from mutating a Niagara asset before it understands the active module
branches, visual roles, scale, timing, renderer contract, and rejection criteria.

The Unreal Editor, the active project brief, and inspected reference assets are
the sources of truth. Example content teaches construction conventions; it is
not permission to copy its literal counts, sizes, colours, lifetimes, materials,
camera effects, or performance costs.

This document describes what a correct effect looks like. `TechArtFailureModes.md`
describes why an agent that has read this document still produces a wrong effect:
the missing art oracle, regression between passes, preset recall in place of
physical reasoning, blindness to absent modules, and the calibration gap between a
number and a perceived magnitude. Read both before planning a mutation.

## Required order of work

1. Read the task brief and identify the gameplay event, camera, scale, palette,
   duration, performance limits, and prohibited visual language.
2. Inspect at least one relevant proven Niagara example with structured tools.
3. Decompose the target into visual roles and define one primary read.
4. Record two or three implementation hypotheses and observable rejection
   criteria through the Knowledge Gateway.
5. Inspect the exact target system, emitter stacks, active static-switch branches,
   input source trees, renderers, materials, bindings, bounds, and exposed values.
6. Make the smallest reversible mutation that tests the chosen hypothesis.
7. Compile, inspect readback, and review early, peak, and decay frames at gameplay
   scale. A compile pass is not visual approval.
8. Stop or roll back when a rejection criterion is met. Do not tune a failed
   representation indefinitely.

## Visual role decomposition

An emitter or renderer should have a clear visual job. Typical impact roles are:

- primary read: the silhouette and value event that communicates the action;
- contact: decal, fissure, flash, or surface-normal cue at the origin;
- volume: dust, smoke, mist, or energy supporting the main silhouette;
- fragments: debris, sparks, embers, motes, or secondary particles;
- illumination: a brief light or emissive core when justified;
- persistence: a restrained residue, trail, or decal after the peak.

Do not force one population to own all roles. Separate populations make timing,
scalability, material choice, bounds, collision, and art direction independently
controllable. The hierarchy must still read as one event:

1. contact/impulse establishes the cause;
2. primary silhouette establishes magnitude and direction;
3. supporting volume connects the shape;
4. fragments provide speed and detail;
5. decay clears the gameplay view.

## Static-switch and source-tree preflight

Before reading or writing module values:

1. Inspect the module's active static-switch mode.
2. Read the input attached to that active mode.
3. Follow linked parameters and Dynamic Input source trees.
4. Treat hidden, inactive, inherited, or unresolved child values as non-authorial
   until the active branch proves otherwise.
5. Never copy a serialized `0` from an unconnected or inactive child pin.
6. Use the exact names, types, indices, script paths, and writable flags returned
   by Forge. Do not infer them from a screenshot.

For `Initialize Particle`, the selected Sprite Size Mode determines the authored
branch. For `Scale Sprite Size`, curve mode inputs and curve Data Interfaces are
the authored scale path; `Initial Sprite Size` aliases are intrinsic dataflow and
must not be overwritten merely because inspection reports zero defaults.

## Spawn size, aspect, and coverage

Spawn size establishes the per-particle authored footprint. Size-over-life then
multiplies that footprint. Keep them separate.

### Aspect by role

- soft smoke or dust puff: use `Uniform` or `Random Uniform` unless the reference
  explicitly requires directional deformation;
- debris mesh: use mesh scale and orientation appropriate to the mesh;
- spark or ember: use a compact base size and a proven velocity-stretch contract;
- beam, slash, or directional sprite: non-uniform size is valid only when the
  long axis has a clear facing/alignment rule.

A non-uniform smoke sprite with a roughly 2:1 ratio commonly reads as a rice grain
or leaf. Randomness does not repair a wrong base aspect.

### Coverage is a coupled problem

For a circular distribution with radius `r` and particle count `n`, approximate
centre spacing is:

```text
spacing = 2 * pi * r / n
```

The visible alpha footprint at the peak must overlap enough relative to this
spacing to form the intended continuous mass. Authored quad size is not the same
as visible atlas occupancy. Evaluate together:

- spawn radius and angular distribution;
- count or rate;
- random size range;
- visible alpha occupancy inside the texture cell;
- size-over-life curve;
- velocity and drag;
- lifetime and alpha curve;
- camera angle and world scale.

Increasing count alone creates cost and can preserve a bead necklace. Increasing
size alone can create giant isolated puffs. Fix the representation as a system.

### Variation

Avoid identical particles by varying several independent attributes within a
controlled range: size, lifetime, mass, speed, direction, rotation, atlas start,
colour/value, alpha, and secondary timing. Variation should support the role;
it must not destroy the primary silhouette.

## Motion construction and solver order

Build motion in a readable order:

1. spawn position or shape;
2. initial impulse/velocity;
3. continuous forces such as buoyancy, curl, wind, gravity, or attraction;
4. drag and collision where required;
5. `Solve Forces and Velocity`;
6. render-facing, colour, size, SubUV, and material parameters.

The stack order is part of the effect. A radial shock needs velocity derived from
the radial/tangent-plane construction, not an arbitrary linear vector. Surface
impacts must distinguish the hit normal from a tangent direction. Collision is
appropriate for physical fragments and selected sparks; it is often unnecessary
for smoke and adds cost.

## Size and alpha over life

Size and alpha solve different problems:

- size curve controls growth, contraction, and silhouette;
- alpha curve hides hard birth, establishes the peak, and clears the frame;
- colour/value curve controls emphasis and thermal or magical evolution.

Do not use alpha as a substitute for missing spatial coverage, or size as a
substitute for a broken atlas. A useful puff often starts below full size, grows
quickly into overlap, then holds or drifts while alpha fades. Exact curves must
come from the target role and captured timing, not a copied preset.

## Material, renderer, and SubUV contract

Treat these as one inseparable contract:

- renderer class and enabled state;
- sprite facing and alignment;
- position, colour, velocity, size, rotation, visibility, and SubImage bindings;
- SubImage grid dimensions and blending;
- SubUV module frame range, animation mode, and play rate;
- material blend mode, shading model, Particle Color use, depth behaviour,
  emissive response, flipbook channels, and dynamic parameters;
- texture atlas cell count, alpha/opacity packing, normals, and visible occupancy.

A material swap is not validated because the atlas dimensions match. It must be
captured in context. Dark cores, hard square edges, near-white wash, poor depth
intersection, or frame-popping are representation failures, not merely tint
problems.

## Construction patterns

### Ground dust or concussion

- Prefer a square/random-uniform puff footprint.
- Spawn on a ring/disc or a compact origin appropriate to the desired wave.
- Derive outward velocity from the shape or surface tangent plane.
- Use strong initial motion followed by drag; keep vertical lift subordinate for
  a low ground-hugging role.
- Randomize spawn footprint, rotation, lifetime, and modest value/alpha.
- Use an explicit normalized-age growth curve and a separate alpha fade.
- Confirm the visible peak overlaps rather than forming isolated beads.
- Keep the hero and gameplay targets readable through the centre and beyond.

Reject the approach if it reads as rice grains, a necklace of puffs, a mushroom
cloud, black smoke blobs, a uniform circular stamp, or screen-filling fog.

### Sparks and embers

- Separate a primary impulse population from shorter secondary fragments when
  the reference requires both force and richness.
- Randomize lifetime, mass, base size, speed, direction, and colour/value.
- Use a proven velocity-stretch implementation: renderer alignment, material WPO,
  or another inspected contract. Do not assume the renderer setting alone.
- Bind `Particles.Velocity` and `Particles.SpriteSize` correctly.
- Use drag, gravity, curl, and collision only to the degree required by the role.
- Sparse embers should preserve negative space; welding-spray density is a
  different visual language.

Reject identical rods, uniform radial spray, invisible motes, unrelated gravity,
or a bright particle field that competes with the primary read.

### Smoke or plume

- Use random-uniform square initialization for general puffs.
- Apply controlled size growth and independent alpha fade.
- Use buoyancy, curl, wind, drag, and solver in deliberate order.
- Use long lifetime and continuous rates only for persistent environmental smoke.
- Select CPU/GPU and bounds based on population and measurement, not habit.

Reject rice-grain silhouettes, straight bead chains, hard births, popping deaths,
uncontrolled black cores, or copied plume motion in a low one-shot impact.

### Contact flash, light, and decal

- Keep contact timing brief and earlier than the supporting volume.
- Orient decals and directional contact shapes from the surface normal.
- Use camera-facing flash sprites only when they preserve the intended surface
  read from the gameplay camera.
- Treat lights, post process, and camera shake as explicit optional costs and side
  effects, not default polish.
- Size decals to the event footprint and prevent z-fighting, stretching, and
  implausible projection across unrelated geometry.

### Trails and ribbons

- Use `Spawn Per Unit` when spatial density should remain stable as the source
  speed changes; use `Spawn Rate` when cadence is time-based.
- Separate bright core/flare, smoke/body, and fragment trail roles when their
  timing or materials differ.
- Verify facing, width, tangent, age, alpha, and source-motion behaviour.
- Test slow, fast, stopped, teleporting, and camera-crossing motion.

Reject trail gaps, bunching, width flips, camera-facing cards that reveal their
plane, excessive overdraw, or a persistent trail that obscures gameplay.

## Scale and gameplay-context gate

Do not approve a hero or combat effect only in the Niagara Preview.

The review scene must contain:

- a human-scale mannequin or known gameplay character;
- a measured world-space footprint;
- the intended third-person or gameplay camera distance and angle;
- representative ground value and at least one alternate bright/dark context;
- relevant targets or simple blockers when readability depends on them.

Structured inspection can prove stack order, inputs, bindings, counts, bounds,
and compile state. It cannot prove silhouette quality, perceived scale, hierarchy,
timing, occlusion, or client readiness.

Capture at minimum:

- pre-impact or frame zero;
- early/contact;
- peak silhouette;
- decay;
- complete state;
- one gameplay-context sequence, not only isolated stills.

## User parameter design

Expose a small semantic control surface. Prefer shared controls that affect
related emitters through internal multipliers:

- overall scale or radius;
- intensity;
- duration or motion scale;
- primary palette controls;
- one or two role-specific amount/scale controls only when truly necessary.

Do not expose every emitter literal. Internal ratios preserve art direction and
reduce integration mistakes. Verify every exposed parameter at minimum, default,
and maximum, with reset/restart semantics documented when the value is spawn-time.

## Performance and scalability

- Use CPU for small counts or CPU-only features when profiling supports it.
- Use GPU for larger populations when its fixed/dynamic bounds and platform cost
  are appropriate.
- Set and test bounds; a compiling GPU effect with bad bounds can disappear.
- Avoid collision on particles that do not need physical response.
- Separate expensive roles so lights, decals, secondary particles, collision,
  post process, and camera effects can scale independently.
- Treat renderer count as a structural submission proxy, not a measured draw-call
  count. Profile in the target project and platform.
- Review translucency overdraw and screen coverage, especially for large puffs,
  smoke, decals, and trails.

## Forge evidence gate

### Before mutation

- select and verify the intended Unreal session;
- read the current tool manifest;
- search and read relevant playbook context;
- inspect the exact asset and its compile state;
- inspect target module inputs and source trees;
- inspect renderer properties and material/texture dependencies;
- record visual structure, competing hypotheses, risks, and rejection criteria;
- approve one hypothesis.

### During mutation

- change one hypothesis-bearing variable group at a time;
- use exact emitter/stage/module/input names from inspection;
- use stale-state guards for structural edits;
- prefer transient preview tuning for existing user parameters;
- keep asset saves explicit;
- never create backup assets unless the user asks for one.

### After mutation

- compile and read diagnostics;
- read back every authored value and active branch;
- capture early/peak/decay with a repeatable transport procedure;
- profile particle counts, renderers, bounds, and materials;
- review at gameplay scale and at least two value contexts;
- compare against rejection criteria;
- save only an accepted state, or roll back the failed probe.

## Stop conditions

Stop tuning and return to analysis when any of these is true:

- the representation cannot form the required silhouette without excessive count,
  size, opacity, or screen coverage;
- the atlas/material produces a persistent visual defect that parameter tuning
  cannot remove;
- the active static-switch/input contract cannot be expressed safely by the tool;
- two bounded iterations fail the same rejection criterion;
- scale has not been verified against a mannequin or gameplay camera;
- evidence cannot distinguish a capture/transport issue from an art issue;
- production and preview/runtime assets are no longer proven to match;
- compile passes but the effect fails visual hierarchy or gameplay readability.

## Capture validity

A capture is evidence only when it proves the effect was running:

- the reviewed component reports a non-zero particle count for the emitter under
  review;
- the emitter's visible footprint sits inside the framing at gameplay distance;
- the transport completed: activation, seek, render warmup, and camera framing.

A frame with no visible effect is a failed capture, not a failed look, and must be
retaken before any conclusion is recorded. An art verdict drawn from an empty frame,
or from compile status alone, invalidates the pass.

## Representation before parameters

Numeric tuning may begin only after the population contract is fixed and recorded
in one pass:

- spawn model: burst, rate, or per-unit, and whether the emitter loops;
- death model: finite lifetime with kill-on-elapsed, or an explicitly immortal
  population with a documented reason;
- playback model: how atlas frame time maps onto that lifetime.

Contradictory combinations, such as an infinitely looping burst feeding particles
whose lifetime also loops, produce unbounded overdraw and must be caught here rather
than compensated later with counts, sizes, or frame rates. A run of serial edits in
which each edit repairs the previous edit's symptom indicates the contract was never
fixed.

## Sign-off and scope

Values the owner has accepted, or authored by hand in the editor, are frozen until
the owner reopens them. Each element carries an explicit ledger of what is accepted
and what is still failing, so an accepted quality is not silently retuned while
fixing a different one.

A request is scoped to the modules it names. Adding a module, retargeting a
material, or reworking an adjacent role is a separate proposal.

Taste-bearing quantities - population density, random size spread, smoke opacity,
palette warmth - cannot be derived from this document or from example content. Where
the brief does not fix them, request a reference before tuning.

## Blind analysis test

Before an agent is trusted with production Niagara mutation, give it an unseen
example system and require a read-only report that identifies:

1. visual roles and primary read;
2. active initialization modes;
3. spawn-size source and variation;
4. size and alpha evolution;
5. motion/solver ordering;
6. renderer/material/SubUV contract;
7. scale and timing evidence still missing;
8. performance/scalability risks;
9. what is safe to copy and what is context-specific;
10. at least three observable rejection criteria.

Pass only when the report separates inspected facts, documented conventions, and
art inference. A confident aesthetic verdict without gameplay-context captures is
an automatic failure.
