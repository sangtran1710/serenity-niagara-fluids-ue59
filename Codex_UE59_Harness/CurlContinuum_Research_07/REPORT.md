# Research_07 structural update

UE 5.9.0-61469031, branch `ue59-handoff`.

A fresh copy of Research_06 was created as `NS_CurlContinuum_Research_07`. The copy preserves the runtime `User.ColorTexture` and `PhaseLife` paths. A GPU Simulation Stage named `CurlAdvectionStage` was added to the single GPU emitter `Serenity_CurlVeils`, with native NiagaraFluids modules `Grid3D_ComputeCurlAtPosition` and `Grid3D_Advect_Particle`.

The stage compiles through the Niagara compile tool. The native stage inspection confirms both modules are present. The modules currently use their stock Grid3D defaults and are not yet connected to a fully initialized velocity Grid3D collection. This is an intermediate research milestone, not a visual or completion pass.

Known remaining gates include Grid3D initialization and binding, neutral-grey and color/flow visual review, SimCache speed/overhang/fade, lit black/white runtime contract, performance, warning-free cleanup, and cold-load verification.
