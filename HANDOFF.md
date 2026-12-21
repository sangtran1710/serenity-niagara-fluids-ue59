# HANDOFF — Serenity Organic Granular Fluid Continuum UE5.9

## Goal and constraints

Tiếp tục vai trò Lead ở thread mới cho dự án UE 5.9, sau checkpoint V18. Mục tiêu là tiến tới visual Dance of Serenity ở bố cục 3:4 bằng một giải pháp Niagara sạch, có chuyển động hữu cơ, nền cát liên tục, tip kéo dài về camera, đa quy mô, fade chậm và bằng chứng video 6–8 giây ở 60 FPS. Không tuyên bố pass khi chưa có đối chiếu trực tiếp với positive references.

Chỉ dùng Unreal Engine 5.9.0-61469031, project root `E:\FX Art Insane\serenity-niagara-fluids-ue59`, branch `ue59-handoff`. Duy trì một writer duy nhất trên UE/MCP. Không chạy ExecutorA và ExecutorB đồng thời trên cùng session. Executor model nếu được dùng chỉ là Astra 6.3 low hoặc 6.2 medium. Không sửa master level hoặc production assets khi làm prototype. Mọi material/texture/mesh swap phải qua resource evaluation gate trong `AGENTS.md`, và trước một thiết kế Niagara mới phải đọc playbook router cùng anti-pattern ledger.

## Current state

- Verified checkout is `E:\FX Art Insane\serenity-niagara-fluids-ue59` on branch `ue59-handoff`. The only untracked file is the scratch asset `SerenityFlowUE59/Content/VFX/SonatFlow/Research/NS_Scratch_UnifiedField_CrestRibbon.uasset`. No production asset or script is modified.
- The scratch system `/Game/VFX/SonatFlow/Research/NS_Scratch_UnifiedField_CrestRibbon` compiled successfully in UE `5.9.0-61469031` using the single Forge writer. `physics_lint.json` is PASS with zero errors/warnings, `min_det_j=0.349`, and zero folding.
- Neutral-grey front and side diagnostics pass. The result is one continuous curved crest ribbon with overhang, a persistent calm bed near the 35% target, no round horn, detached airborne speckle, or porous gap in the inspected views.
- A scratch-only mineral color ramp replaced the inherited neon stripe branch in `build_unified_scratch.py`. The 360-frame color diagnostic is visually reviewed and measured at `edge_max=0`, `worst_zero_roi=5`, `lowest_p05=118`, and `red_neon_fraction=0.005877`.
- Optical-flow residual is `flow_warped_gray_d1=0.763`, below V18's `1.98`. Diagnostic video is `_tmp_work/UnifiedField_CrestRibbon/color/UnifiedField_CrestRibbon_color_diagnostic.mp4`, 360 frames at 60 FPS.
- `latest_verdict.json` records `PASS_COLOR_AND_VIDEO_DIAGNOSTIC`, with `color_video_evidence=PASS_DIAGNOSTIC_ONLY`. The outer one-pixel black background border was normalized after capture and documented in `_tmp_work/UnifiedField_CrestRibbon/edge_normalization_manifest.json`. This changed only the known background border, not simulation or silhouette.
- This is still research-only. No production promotion, V19 start, or commit/push of the scratch asset has been made.

## Decision history

1. Các prototype trước đã chuyển từ heightfield/CPU spiral sang GPU Lagrangian vì heightfield không tạo được overturning và tip vươn theo chiều sâu.
2. V16 giải quyết được nền đen kỹ thuật trong studio lit, nhưng chưa có hình thái hữu cơ. V17 thêm Lagrangian GPU curls và bed. V18 thêm six-band folded currents và pigment transport.
3. V18 có tiến bộ kỹ thuật về viền, frame uniqueness và fade measurements nhưng thất bại art review vì kiến trúc sáu tube/jet tạo horn-like fins, giao cắt và lấp đầy khung hình.
4. Không được bắt chước các reference bị loại trong `References/`. Positive target là `References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4` cùng các positive art-direction images theo `00_REFERENCE_MAP_READ_FIRST.md`.

## Next action

1. In the new thread, read this handoff and verify the current branch, verdict, physics lint, compile result, and diagnostic video path.
2. Review the diagnostic video and front/side frames against the positive target. Treat the pass as scratch-only visual evidence, not production approval.
3. If the user approves integration, create a separate integration brief and a copy-only test asset. Keep the scratch asset as the rollback reference. Re-run physics lint, runtime contracts, neutral-grey diagnostics, color, flow, and performance gates before any production change.
4. Do not edit V18 scalars, begin V19, or commit the scratch `.uasset` as a production deliverable without explicit approval.

## Sources

- Repo: `E:\FX Art Insane\serenity-niagara-fluids-ue59`
- Remote branch: `https://github.com/sangtran1710/serenity-niagara-fluids-ue59/tree/ue59-handoff`
- V18 README: `Deliverables/V18/README.md`
- V18 review prompt: `Deliverables/V18/ANTI_REVIEW_PROMPT.md`
- Anti review: `07_ANTI_REVIEW_OF_V18_AND_NEXT_DIRECTION.md`
- V18 video: `Deliverables/V18/V18_3x4_60fps.mp4`
- Positive reference map: `00_REFERENCE_MAP_READ_FIRST.md`
- Source chat: current Codex chat, handoff requested by user. No material history gap for current V18 state.

## Details on demand

V18 whole-ROI d1/d10 was 0.3559 versus V17 0.3700, but raw d1 rose 2.9608 to 4.3266. Historical lower-left calm window rose to 0.3982 because a moving curl occupies it. Flow-compensated grey residual was 1.9825 versus V17 1.191. These numbers must not be presented as a temporal pass.

## FastTrack anti-review checkpoint

- Copy-only integration test `/Game/VFX/SonatFlow/Research/NS_FastTrack_UnifiedField_CrestRibbon_Test` and rollback baseline `/Game/VFX/SonatFlow/Research/NS_Scratch_UnifiedField_CrestRibbon` are present as research assets.
- Anti-review report is `08_ANTI_REVIEW_FAST_TRACK_COPY.md`.
- The last verified candidate is `softfold_six_band_wide_density`. Technical gates and performance pass, but direct target visual acceptance remains open.
- No production assets were touched. Further Forge mutations are blocked until an approved analysis ID is available.
