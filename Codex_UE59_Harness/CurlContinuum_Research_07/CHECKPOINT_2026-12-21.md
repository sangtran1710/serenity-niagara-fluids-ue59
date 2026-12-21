# Research_07 checkpoint
- Branch: ue59-handoff, HEAD 0a34fe5, Research_06/FastTrack untouched.
- Cold compile: error_script_count=0, warning_script_count=0, compile_healthy=true.
- Current runtime SimCache remains FAIL. Lagrangian speed p50/p90=0, while CurlVeils speed p50=0.639 cm/s.
- Overhang gate currently passes at 0.1667 ratio and heightfield collapse warning false.
- Color seam contract fails with p90 dE2000=100.0.
- Optical flow remains invalid at 0 px/s.
- The stock field emitter is restored under exact `Grid3D_Gas_Master_Emitter` name. Its retained stock source path is the remaining dependency risk. Do not delete modules blindly because the source stage rollback previously caused missing ParticleSourceReader/DataChannelReader compile errors.

Next implementation step is a controlled copy-only edit of the Lagrangian reader bindings or a clean source-path dependency removal, followed by compile and SimCache re-probe.
