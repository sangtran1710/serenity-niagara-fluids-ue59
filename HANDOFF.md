# HANDOFF — Serenity Organic Granular Fluid Continuum UE5.9

## Goal and constraints

Tiếp tục vai trò Lead ở thread mới cho dự án UE 5.9, sau checkpoint V18. Mục tiêu là tiến tới visual Dance of Serenity ở bố cục 3:4 bằng một giải pháp Niagara sạch, có chuyển động hữu cơ, nền cát liên tục, tip kéo dài về camera, đa quy mô, fade chậm và bằng chứng video 6–8 giây ở 60 FPS. Không tuyên bố pass khi chưa có đối chiếu trực tiếp với positive references.

Chỉ dùng Unreal Engine 5.9.0-61469031, project root `E:\FX Art Insane\serenity-niagara-fluids-ue59`, branch `ue59-handoff`. Duy trì một writer duy nhất trên UE/MCP. Không chạy ExecutorA và ExecutorB đồng thời trên cùng session. Executor model nếu được dùng chỉ là Astra 6.3 low hoặc 6.2 medium. Không sửa master level hoặc production assets khi làm prototype. Mọi material/texture/mesh swap phải qua resource evaluation gate trong `AGENTS.md`, và trước một thiết kế Niagara mới phải đọc playbook router cùng anti-pattern ledger.

## Current state

- Local checkout đã pull fast-forward tới `87d027c3b37a494a7230e5ec86f9853f23166d81`, khớp `origin/ue59-handoff`, working tree sạch.
- V18 đã commit và push ở `316bb37`. Asset scratch là `SerenityFlowUE59/Content/VFX/SonatFlow/Research/NS_Scratch_V18_FoldedCurrents.uasset`.
- Evidence V18 nằm trong `Deliverables/V18/`, gồm video `V18_3x4_60fps.mp4`, front/side neutral grey và color PNG, comparison boards, `checks.json`, `flow.json`, `video_metrics.json`, `compile18.json`, `issues18.json`, README và Anti prompt.
- V18 technical evidence đã xác minh 810x1080, 60 FPS, 6.0 s, 360/360 source và decoded frames, bốn viền RGB=0, minimum interior margin above RGB15 là 80 px. Particle count 1,424,692, peak height 75.25–104.87 cm, alpha medians 1.0 ở 3.0 s, 0.50 ở 4.6 s, 0.003 ở 6.1 s. Compile không có error, nhưng còn warning kế thừa `User.Collide_Meshes` thiếu `FindActors`.
- Anti report mới nhất ở root `07_ANTI_REVIEW_OF_V18_AND_NEXT_DIRECTION.md`, commit `87d027c`. Kết luận độc lập là **Overall Art FAIL**. Gate 1 partial, Gate 2 fail, Gate 3 fail, Gate 4 partial, Gate 5 partial.
- Anti xác định V18 còn dạng cọc/sừng và ống tròn giao nhau, thiếu 25–35% nền cát yên, có hốc rỗng xốp vùng `grey_front x=[335..410], y=[240..365]`, speckle vùng `x=[420..530], y=[180..350]`, dải đỏ neon dày và temporal residual sau flow compensation tăng khoảng 65.5% so với V17.
- Anti đề xuất **một thử nghiệm kiến trúc duy nhất**. Hợp nhất 6 trường vận tốc riêng thành **một trường vận tốc 3D không phân kỳ duy nhất `u(x,t)`** với một dải mép cong 1D được kéo giãn trên không gian nền thoáng khoảng 35%. Không tiếp tục chỉnh lẻ các hệ số `rx, rz, w, k, shear` hoặc màu của V18.

## Decision history

1. Các prototype trước đã chuyển từ heightfield/CPU spiral sang GPU Lagrangian vì heightfield không tạo được overturning và tip vươn theo chiều sâu.
2. V16 giải quyết được nền đen kỹ thuật trong studio lit, nhưng chưa có hình thái hữu cơ. V17 thêm Lagrangian GPU curls và bed. V18 thêm six-band folded currents và pigment transport.
3. V18 có tiến bộ kỹ thuật về viền, frame uniqueness và fade measurements nhưng thất bại art review vì kiến trúc sáu tube/jet tạo horn-like fins, giao cắt và lấp đầy khung hình.
4. Không được bắt chước các reference bị loại trong `References/`. Positive target là `References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4` cùng các positive art-direction images theo `00_REFERENCE_MAP_READ_FIRST.md`.

## Next action

1. Trong thread mới, đọc lại `AGENTS.md`, `00_REFERENCE_MAP_READ_FIRST.md`, `06_ANTI_REVIEW_OF_V16_AND_NEXT_DIRECTION.md` và `07_ANTI_REVIEW_OF_V18_AND_NEXT_DIRECTION.md`.
2. Đọc playbook router `D:\03_TechArt\VFXForge-Suite\playbook\00. Meta\EFFECT_RECIPE_INDEX.json` và anti-pattern ledger `C:\Users\ADMIN\.gemini\config\skills\vfx-reference-art-qc\knowledge\verified-techniques.json`, sau đó tìm 1–3 field-guide notes về incompressible/advection ribbon, depth-writing granular material và shadowed lit particles. Ghi rõ receipts trước khi sửa asset.
3. Thiết kế một prototype scratch kế tiếp theo đúng hypothesis hợp nhất một divergence-free 3D field + curved crest ribbon, có 35% calm bed. Dùng một writer duy nhất. Không bắt đầu bằng scalar tuning.
4. Trước khi làm rộng, tạo neutral-grey front/side diagnostic và kiểm tra rejection criteria trong Anti report. Bác bỏ ngay nếu còn horn/jet đối xứng, calm bed dưới 25%, giao cắt, hốc xốp, red neon bands, hoặc flow-warped residual không cải thiện rõ dưới V18.
5. Chỉ khi prototype vượt diagnostic mới capture màu, video 6–8 s 3:4 60 FPS, side-by-side với target, đo border, temporal flow, fade và compile. Chỉ commit/push evidence đã kiểm chứng.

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
