# P25N Stage 1 Active Capture Update

The active-editor deterministic capture was rerun after restoring the Niagara component path.

- Capture mode `active_editor_world`
- 1920x1080, 30 frames, 60-tick warmup
- All assets fully resident
- Mean active coverage `0.2029`
- Median optical speed `73.63 px/s` (`18.41 px / 0.25 s`, above the 16.5 upper gate)
- Four-edge clean `true`
- The proof is now visibly populated. The first frame is stored at `Deliverables/Stage1_P25N_Proof_Active/frame_0000.png`.

The frame is useful for diagnosis, but it is not a Stage 1 pass. It shows an over-bright, mound-like silhouette and the previous SimCache failures remain unresolved. Cold QC and Stage 2 stay blocked.
