# Tech-Art Failure Modes For AI Agents

This is the companion to `NiagaraProductionPlaybook.md`. The playbook describes
what a correct effect looks like. This document describes why an agent that has
read the playbook still produces a wrong effect, and what to do instead.

Every failure mode below was observed on production work, not imagined. They are
recorded because they repeat: the same agent fixes one defect, reintroduces an
older one, and cannot say what it is getting wrong. Read this before planning a
mutation, not after the second failed pass.

## Why the tuning loop happens: there is no oracle

Software work has a hard oracle. A compiler, a linker, and a test suite return an
unambiguous pass or fail on every iteration, so an agent can climb that signal
and converge. Niagara work has no such signal. `compile_status: compiled`,
`saved: true`, and `success: true` say only that a tool call was well formed.
None of them carries any information about whether the effect looks right.

An agent will optimise whatever it can measure. With no art oracle present, it
optimises "the tool call succeeded" and drifts, confidently, away from the brief.
That is the mechanism behind the endless loop. It is not a lack of knowledge; the
knowledge is in the playbook. It is a missing feedback signal.

The consequence is a duty, not an excuse. Before mutating, the agent must build
the oracle it lacks:

1. Write the observable pass condition for this pass, in terms of what will be
   visible in a frame, not in terms of parameter values.
2. Write the rejection criteria that end the pass in failure.
3. Plan the capture that will decide it, and read that capture yourself.

A pass with no stated observable pass condition is not a pass. It is a guess with
a save at the end.

## The ratchet rule: a fix must not un-fix

The reported symptom is always the same: fixing defect B brings defect A back.
The cause is always the same too. Nothing pins A. In code a regression test holds
old behaviour in place while new behaviour is added. In Niagara nothing does,
unless a human or an agent writes the invariant down.

So each pass must ratchet:

- when a quality is accepted, record it as a named invariant with its number in
  the element ledger, before the next pass begins;
- before mutating, re-read the invariant list and state which invariants the
  planned edit could plausibly violate;
- after mutating, read back every invariant value, not only the value that was
  intentionally changed;
- when an invariant must change, say so explicitly and get it reopened. Do not
  change it as a side effect of fixing something else.

A run of serial edits in which each edit repairs the previous edit's symptom
means the representation contract was never fixed. Return to analysis rather than
continuing. See `Representation before parameters` in the playbook.

## Preset recall is not reasoning

The most common single defect is a curve or module set that is statistically
frequent in tutorials and sample content being applied without asking what is
physically emitting, from what surface, under what birth condition. The output
compiles, looks deliberate, and is wrong on fundamentals that no artist would
need to discuss.

The test for this failure mode: can the agent state, in one sentence, what is
emitting and what its birth condition is? If not, it is recalling a template.

### Birth and death by role: the size 0 to 1 to 0 error

Treat this section as rules, not preferences.

- A population fed by a surface that is already burning, boiling, or flowing is
  born at working size. Its birth is hidden by alpha, never by scaling up from
  zero. Ground fire does not grow out of nothing at the fuel surface; it exists
  at scale the moment it is visible.
- Fire dies by dimming and by being consumed, not by shrinking. A flame whose
  size curve returns to zero reads as rubber, or as being sucked back into the
  ground.
- Smoke and steam expand monotonically as they rise, entrain air, and cool. They
  may hold. They must not contract. They clear through alpha and value.
- Only a population genuinely born from nothing at a point, such as a detonation
  puff or a spawn flash, may scale up from near zero. Even then alpha owns the
  out, not size.

It follows that a `0 -> 1 -> 0` curve on `Scale Sprite Size` is wrong for ground
fire, wrong for smoke, wrong for steam, and wrong for any surface-fed population.
Its presence is a defect that must be explained, never a default to be inherited.

The underlying separation is the one the playbook already states, and which
preset recall collapses:

- size owns silhouette;
- alpha owns birth and death;
- value and colour own emphasis and thermal evolution.

An agent that has a single curve performing two of those jobs has not separated
them. Using size to hide a hard birth is the same error as using alpha to fake
missing spatial coverage.

## Absence is harder to detect than error

Reading parameters finds wrong values. It does not find a module that was never
added. A missing alpha key, an absent SubUV animation module, a bounds setting
nobody authored: these are invisible to an agent that inspects only what exists.
An experienced artist notices them because they carry an internal checklist of
what must be present. The agent has no such checklist unless it is written down.

So do not only inspect. Run the checklist, and report each item as present or
absent with the module and input that proves the verdict.

### Required-structure checklist, per emitter

1. Spawn model: burst, rate, or per-unit, and looping or one-shot, stated
   explicitly rather than assumed.
2. Death model: finite lifetime, and what actually kills the particle. No
   accidental immortals. Confirm that no kill or lifetime module is disabled or
   bypassed; a disabled module can be the entire bug.
3. Alpha in: does something raise alpha from zero over the first fraction of
   life? If not, births pop.
4. Alpha out: does alpha reach zero before lifetime ends? If not, deaths pop.
5. Size curve: state its job in words, and confirm it is not doing alpha's job.
6. Aspect: uniform or non-uniform, and if non-uniform, which alignment or facing
   rule justifies the long axis.
7. Renderer contract: alignment, facing mode, `SubImageSize`, and whether the
   material actually samples SubUV. A matching grid proves nothing on its own.
8. Opacity source: which texture channel supplies opacity, and whether the
   material reads that channel. Establish this by measuring the texture source
   per channel, never by inferring it from a validator flag. Binding an atlas to
   a master that reads a channel the build has flattened silently produces an
   opaque, blocky, soot-like card that no amount of tinting, layering, or
   opacity scaling will fix.
9. Bounds and simulation target, chosen from measurement rather than habit.
10. Which values are user parameters, and whether anything downstream overwrites
    them at runtime: a Blueprint construction script or BeginPlay, a Sequencer
    track, or a gameplay call.

Item 10 catches an entire class of "I changed it and nothing happened". If a
Blueprint writes a user parameter on activation, editing the asset default alone
changes nothing at runtime, and every later edit aimed at that parameter is
wasted work.

### Source data and cooked data are different diagnoses

A validator describes the built result. It does not describe what the artist
authored. "No used alpha" means the alpha reaching the shader is flat; it does
not mean the source has no alpha. A mask can be present and correct in source
and then be discarded at build time by one compression setting, because a
compressed format without an alpha block forces alpha to one.

The two conditions look identical in a frame and have opposite fixes. A truly
absent channel needs new art or a different channel lane, which means a material
graph change. A discarded channel needs an import setting corrected, which
touches no graph at all. Choosing the graph fix for a build-settings problem
means editing a master that was already right, and the edit will be reverted
later.

So when a channel appears empty, measure the source before concluding anything:
report per channel min, max, mean, and variance, sampled from source data rather
than platform data, and spot-check individual atlas cells so that empty cells
cannot flatten the statistics. Variance is the discriminator. A channel that is
uniformly high carries no shape; a channel with a low mean and real variance is
a mask. Only after that measurement is a channel verdict allowed, and only then
may the fix be chosen between import settings and graph routing.

Corollary for taking a channel-order convention on faith: an atlas named for a
packing order is a naming claim, not a measurement. Confirm the order against
the data before wiring to it.

## The calibration gap: right arithmetic, wrong number

An agent can do the geometry and still choose a bad value, because arithmetic is
not the hard part. Magnitude is. A size of `320` units means nothing without a
reference, and the agent has no perceptual calibration between a number, a camera
distance, a field of view, and a lit scene.

Compensate deliberately:

- anchor every dimension to a known object in the scene and state the ratio in
  words before writing the value: a roughly 180 cm mannequin, a doorway, the pad;
- convert radii into sentences. "Radius 520 units is a 10.4 m ring, about six
  mannequin widths across." Then ask whether that is the intended read;
- use the coverage formula from the playbook, then interpret it rather than
  reporting it: spacing against visible sprite width is what distinguishes a
  bead necklace from a continuous ring from a solid mass;
- a large subject does not imply a large ground footprint. Scale normally reads
  through the height, silhouette, and speed of the primary read. Widening a
  ground ring to express size is a recurring wrong turn: it converts a contact
  event into a flat expanding disc and destroys the point of impact.

## Serialized values can be non-authorial

The playbook's static-switch and source-tree preflight is mandatory, and the
reason bears repeating here: a value that reads sensibly may sit on a dead
branch, an unconnected pin may serialise as zero, and a rapid-iteration constant
is meaningless when an override pin supersedes it. Before concluding that the
parameters look correct, prove that the module is enabled and that the branch
being read is the branch being executed.

## A tool result is not evidence

A validator reports only what it was written to check. Unlike a compiler it has no
ground truth behind it, so its verdicts rank as inference, not as fact, and must be
treated that way.

Two shapes of this do real damage.

A check that did not run must never be reported as failed, and never be read as
failed. When a result carries a flag saying some subsystem was not inspected, every
field belonging to that subsystem is unknown rather than false. Reading such a field
as a fact is how an agent begins repairing a part that was never broken, and the
repair then becomes its own defect to undo later.

A false negative outranks nothing. When a validator contradicts the asset, open the
asset. A material either contains the node or it does not, and the graph settles it.
A channel either carries variance or it does not, and the source data settles it. One
direct inspection ends the argument, whereas a second tool call agreeing with the
first only repeats the same blind spot. Note also that a validator may recognise one
class and miss an equivalent one, so a report of something missing is a report about
the checker's vocabulary as much as about the asset.

Both were observed together on production work: a flipbook validator reported no used
transparency for an atlas whose source alpha measured a mean near 0.16 with real
variance and whose encoded alpha was visible in the editor, and in the same response
declared a SubUV material node missing while also declaring that it had not inspected
the binding it was judging.

The rule that follows: never let a single tool field become a gate. State the evidence
that would settle the question, take it from the asset, and when tool output and asset
disagree, record the tool as defective and proceed on the asset. A gate resting on an
unverified field blocks work that should continue, which costs far more than the check
was worth. When a gate is retired this way, say so in the report and say what replaced
it, so the next agent inherits the correction instead of the broken gate.

## Predict before you capture

This is the cheapest way to detect a broken mental model of the graph.

1. Before capturing, write the prediction the numbers imply: what is visible at
   the first tenth of a second, at the peak, and at the end; how large relative
   to the scene reference; what silhouette; where the mass sits.
2. Capture.
3. Compare the prediction against the frames.

If they match, the model of the graph is sound and subsequent edits will land
where intended. If they diverge, the model is wrong: stop tuning and re-inspect,
because the next ten edits would have been aimed at the wrong parameter. A
prediction miss is more valuable than a bad-looking frame, and must be reported
rather than quietly corrected.

Never state an art verdict without having read the frames. An empty frame is a
failed capture, not a failed look. See `Capture validity` in the playbook.

## Where an agent is genuinely strong, and where it is not

Route effort accordingly instead of spreading it evenly.

Strong, because these have hard answers that inspection can settle:

- atlas cell layout against `SubImageSize`, and whether SubUV is actually wired;
- opacity channel mismatches between a packed texture and its master material;
- disabled, bypassed, or contradictory lifetime and kill modules;
- spawn and death contracts that cannot coexist;
- user parameters overwritten at runtime by a Blueprint or Sequencer;
- dependency leaks into vendor or example content;
- bounds errors, readback verification, and exhaustive consistency checks.

Weak, because no oracle exists and the answer is taste:

- population density, random size spread, opacity, palette warmth;
- how violent "violent" is, how sacred "sacred" is;
- whether a silhouette is beautiful.

Lead with the structural audit, which is where an agent finds defects faster than
an eye can. For taste-bearing quantities, request a reference or an owner
decision. Guessing them and then defending the guess is the behaviour that
exhausts a reviewer's patience.

## Reporting rules

- Separate inspected fact, documented convention, and inference. Never blur the
  three into one confident paragraph.
- Report every changed value as old to new.
- State which invariants were re-verified after the change, not only what was
  edited.
- `compiled` and `saved` are not results. The result is the captured frame plus
  the value readback.
- If a rejection criterion was met, say so and stop. Continuing to tune past a
  rejection criterion is the failure this document exists to prevent.
- Do not claim art acceptance. Only the owner accepts art.
