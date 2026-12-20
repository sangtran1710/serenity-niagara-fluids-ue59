# Forge — bản thử tích hợp

Mark-driven review6–7 is starting in the UE5.8 lab only. See
[ForgeReviewLoop](Docs/ForgeReviewLoop.md) for the read-only MCP slice and limits.
Package8 stays unclosed; no TechLab deployment.

Source Art Link đang phát triển trong lab UE 5.8, chưa phát hành. Resolver/CLI/PNG
gate native không cần Python hệ thống hoặc Pillow; xem
[SourceArtNativeGate](Docs/SourceArtNativeGate.md) để biết phạm vi đã kiểm thử và
phần UI/job/import còn thiếu. Không dùng fixture allowlist như phê duyệt của người dùng.

Mặc định mới: nguồn cạnh FX trong `_Source/`, shortcut editor-only liên kết theo
Job ID; dữ liệu sinh ra ở Saved. Xem [SourceArtLinks](Docs/SourceArtLinks.md).
Đây là lớp nền đã build, chưa phải workflow Create/Export/Import hoàn chỉnh.

## Editor entry points

The **Forge** dropdown next to Play offers **Forge: Connect**, **Open Review Lab**, **FX Mat Pro** and **FX Nia Pro**. The existing Tools entries remain; Open Review Lab is also reachable there on narrow windows. UE 5.8 keeps the Forge toolbar widget out of clipping; UE 5.3 retains the Tools fallback.

Review Lab reads **Review Lab Port** (default 4318) and **Review Lab Data Directory** (default Saved/ReviewLab, relative to the project) from the existing Forge MCP Editor Preferences class. The launcher verifies /api/config matches that workspace before opening a system browser. If cold, it starts Tools/ReviewLab/Start-ReviewLab.ps1 hidden, with bounded asynchronous probes. Node.js 22+ must already be installed. Port 4319 is reserved and refused; no reference workspace or scheduled task is selected or modified. Closing the Editor does not stop the shared web server.

This is a display rename only. Module/classes, config section [/Script/VFXForge.VFXForgeMcpSettings], MCP registration vfxforge, vfxforge_gateway.py, tools, tests, script filenames and historical receipts retain their technical identities. Legacy protocol product/handshake identity strings remain for compatibility. UI changes are not an art/performance certificate.

CPU death-event workflow: [NiagaraEventOrigins.md](Docs/NiagaraEventOrigins.md) documents versioned persistent IDs, source checkpoints, event-origin sampling and recovery receipts.

Công cụ dùng lại cho nhiều project. Danh tính project/session, tài sản và chính sách đầu ra thuộc project chủ; không lấy tên project làm quy tắc năng lực. Bản này chỉ dành cho build/kiểm thử cô lập, chưa được phép triển khai đè plugin gốc.

## Trạng thái và bằng chứng

Package1, Package2 and Package3 have bounded technical acceptance on UE5.8.3 and UE5.3.2; see their PACKAGE*_ACCEPTANCE.md reports in the trial project root. Package3 registers audit_vfx_budget and poll_vfx_budget_audit; final builds368/283 passed native checks, regressions and real MCP CPU sampling. This does not certify visual quality, frame timing or all Niagara/platform contracts. Production deployment remains separate. Historical README content is retained outside the plugin in the trial project root.

### Package3 development boundary

GetCachedShaderStats is an internal C++ collector for already-loaded materials with complete, finished editor shader resources. It does not load assets or request compilation; unavailable representative counts are null. Existing GetShaderStats retains its synchronous contract, so agents must not use it as a default budget query.

The core deduplicates texture paths, reports resident-byte estimates, retains native sampling intervals, and distinguishes missing measurements from completed zero-population samples. Renderer inventory is not draw calls; instructions and particle counts are not CPU/GPU frame timings. Limits require explicit units supplied by the brief. The public schema, explicit compile queue and owned CPU sampling are implemented; consult PACKAGE3_ACCEPTANCE.md for exact verification and support limits. No asset or production plugin migration is part of this candidate.

## Luồng sử dụng cho agent
See [Observation and request correctness](Docs/ObservationCorrectness.md) for the lab-only revision diagnostics, strict declared argument boundaries, per-source Knowledge coverage, retained simulation jobs and read-only native stack issues. Current verification and unresolved cases belong to OBSERVATION_ACCEPTANCE.md in the lab root; this addition is not deployed to any production project.


1. Khám phá toolset/schema qua kết nối đã cấu hình. Xác nhận đúng project và session trước khi thao tác.
2. Gọi công cụ con qua `call_tool`; giữ mọi gate Knowledge/Material/session/ownership hiện có. Không dùng Python hoặc đường gọi trực tiếp để bỏ gate.
3. Đọc bản tóm tắt Niagara trước, sau đó chỉ lấy chi tiết vùng liên quan. GUID/object path phải lấy từ project đang kết nối, không đoán tên gần giống.
4. Phân biệt vi phạm đã chứng minh, cảnh báo và chưa đủ thông tin. Nguồn được phân giải không chứng minh giá trị runtime, art hoặc hiệu năng.
5. Khi cần sửa asset, dùng quy trình plan/phê duyệt/checkpoint của toolset tương ứng. Hai validator dưới đây chỉ kiểm tra; không compile/save/reorder, thêm Solver hay sửa renderer/Force.

## Niagara — ví dụ đúng schema

### Batch literal số

Đọc schema của plan_niagara_input_batch/apply_niagara_input_batch trước khi dùng. Cần analysis_id được duyệt trong đúng phiên và system đang dùng rapid iteration ở chế độ chỉnh sửa. Chỉ nạp asset không bảo đảm điều kiện này; RAPID_ITERATION_DISABLED là từ chối có chủ đích. Chuẩn bị chế độ tác giả bằng workflow native trước khi lập kế hoạch; plan không tự đổi cờ hoặc compile.

Kế hoạch nhận1–32 mục, mỗi mục có emitter_name, stage, module_name, input_name, input_type và value. Danh tính phải lấy từ get_niagara_module_inputs. Không nhận curve, source hoặc kiểu ngoài numeric input guard; không dùng bool/enum/static.

Apply dùng đúng plan_id/checkpoint/analysis_id được trả về, không truyền edits thay thế. Kế hoạch thuộc session, dùng một lần và hết hạn sau300 giây. Khi graph/RI snapshot thay đổi, lập kế hoạch mới thay vì ép apply.

Batch không lưu asset và không khóa toàn hệ thống. Khi lỗi, kiểm rollback_succeeded: false nghĩa là phục hồi chưa được chứng minh, phải dừng và inspect. Phục hồi giá trị không đồng nghĩa dirty state đã trở về trạng thái cũ hoặc disk save là nguyên tử. Ngay cả khi receipt thành công, phải đọc lại giá trị đích; không suy ra art/performance.

Gọi `call_tool` với các đối số sau; thay đường dẫn ví dụ bằng object path thực tế:

```json
{"toolset_name":"Niagara","tool_name":"validate_niagara_system_dependencies","arguments":{"asset_path":"/Game/Tests/NS_Probe.NS_Probe","report_mode":"summary"}}
```

Lấy token từ phản hồi tóm tắt:

```json
{"toolset_name":"Niagara","tool_name":"validate_niagara_system_dependencies","arguments":{"asset_path":"/Game/Tests/NS_Probe.NS_Probe","report_mode":"details","snapshot_token":"TOKEN_TU_TOM_TAT","filter_variable":"Particles.Position","page_size":32}}
```

Trang sau dùng `next_cursor` làm `cursor`, giữ cùng path/token/bộ lọc. `validate_niagara_stack` dùng `script_path` trỏ chính xác đến object UNiagaraScript thay cho `asset_path`. Không truyền `report_mode` giữ phản hồi mặc định cũ.

Ví dụ stack, với đường dẫn script lấy từ kết quả inspection thực tế:

```json
{"toolset_name":"Niagara","tool_name":"validate_niagara_stack","arguments":{"script_path":"DUONG_DAN_OBJECT_UNIAGARASCRIPT_THUC_TE","report_mode":"summary"}}
```

Không dùng đường dẫn system hoặc module thay cho stage script. Placeholder trong ví dụ phải được thay trước khi gọi. Bản tóm tắt chỉ nhận hai trường path và `report_mode`; bộ lọc,token,cursor và `page_size` dành cho `details`. Các bộ lọc đã đăng ký là `filter_emitter`, `filter_usage`, `filter_module_guid`, `filter_variable`, `filter_evidence_id`; lấy định danh từ receipt,không đoán tên. Schema từ chối thuộc tính không được khai báo và `page_size` không phải số nguyên1–100.

Bộ lọc chỉ giảm đầu ra, không bỏ dependency khỏi phân tích. Mặc định32 mục, tối đa100; mỗi trang chi tiết không quá64KiB. Snapshot tối đa8, hết hạn600 giây; gắn với server/session, asset và revision. Token hai validator không dùng chéo.

## Phạm vi và xử lý từ chối

- Value default dùng adapter đúng kiểu; không dùng parser fallback làm bằng chứng. User cần khai báo system đúng kiểu; Engine cần provider native đúng ngữ cảnh.
- Binding/Custom/Initial/Previous phải có bằng chứng tại đúng read/version/đường gọi. Custom float Add/Multiply/reroute và function closure được kiểm tra trong phạm vi adapter; node/kiểu/HLSL hoặc provider chưa hỗ trợ phải trả giới hạn, không tự đánh giá biểu thức.
- Event/renderer cần dữ liệu biên dịch hiện hành; binding khai báo hoặc thiếu RibbonID không tự động là lỗi hay bằng chứng fallback.
- Chu trình, vượt ngân sách hoặc danh tính mơ hồ phải dừng trước native traversal. Không tăng giới hạn hay đổi unknown thành pass.
- Cursor hết hạn, khác session/server/asset/revision: bỏ token cũ, xác nhận kết nối rồi gọi summary mới. Không dùng cursor cũ với graph đã thay đổi.
- Thiếu dữ liệu biên dịch/provider: giữ trạng thái chưa đủ thông tin. Validator không tự compile; chỉ yêu cầu compile qua workflow được phép nếu thực sự cần.
- Chưa có kết nối MCP: ghi chưa kiểm chứng giao tiếp, không dùng shell localhost thay thế hoặc tự cài/chuyển integration.

## Tài liệu chức năng

Lỗi pin Material `INVALID_TARGET_INPUT`, `INVALID_OUTPUT_INDEX` và `INVALID_MATERIAL_INPUT` có gợi ý trong từng mục `errors`; lỗi đầu tiên của batch cũng đưa các trường này ra phản hồi chính. `object_context` ghi asset, phiên chỉnh sửa, reference và nguồn danh sách. Node hiện có: gọi `inspect_material`; alias đang dựng: gọi `get_material_edit` và đối chiếu schema loại node. Danh sách tối đa10, không tự chọn hoặc ghi kết nối. Danh sách rỗng không có nghĩa mọi pin đều hợp lệ.

Khi lỗi có `valid_candidates`, đây là danh sách định danh lấy từ đối tượng đã xác minh, tối đa10 mục; không phải lựa chọn được tự động áp dụng. Giữ mã lỗi và đọc `object_context`, sau đó gọi `suggested_next_tool` để kiểm tra trước khi gửi lại. Với pin Blueprint thiếu hoặc mơ hồ, `PIN_NOT_FOUND` được giữ nguyên; gọi `inspect_blueprint_graph` và chọn chính xác node/pin. Pin trùng tên không được tự chọn theo vị trí hoặc độ giống tên. Đổi tên/gắn lại dây chỉ khi có yêu cầu chỉnh graph và đủ gate hiện hành.

Đọc [Niagara dataflow](Docs/NiagaraDataflowMilestone.md), [Niagara input guard](Docs/NiagaraInputGuard.md), [simulation audit](Docs/NiagaraSimulationAudit.md), [Blueprint expansion](Docs/BlueprintExpansion.md), [Blueprint read expansion](Docs/BlueprintReadExpansion.md), [Blueprint graph edit](Docs/BlueprintGraphEditPlan.md) và [scalar declarations](Docs/BlueprintScalarDeclarations.md) theo phần cần dùng.

Bằng chứng kỹ thuật, hình ảnh và hiệu năng là ba lớp riêng. Thành công của tool, compile hoặc lưu asset không chứng nhận chất lượng art, gameplay hay production readiness.

## Budget audit (Package3 — bounded technical acceptance)

Available only in the isolated candidate builds. Verify list_sessions, select the intended trial, and describe_toolset("VFXReview") first. Call through the existing call_tool API.

Default, loaded-resource-only request:

```json
{"toolset_name":"VFXReview","tool_name":"audit_vfx_budget","arguments":{"material_paths":["/Game/Effects/M_Effect.M_Effect"],"compile_shaders":false,"thresholds":{"texture_resident_bytes":{"max":16777216,"unit":"bytes"}}}}
```

Explicit queued compilation (no implicit asset load):

```json
{"toolset_name":"VFXReview","tool_name":"audit_vfx_budget","arguments":{"material_paths":["/Game/Effects/M_Effect.M_Effect"],"compile_shaders":true}}
```

Use returned job_id; never invent or reuse a token from another session:

```json
{"toolset_name":"VFXReview","tool_name":"poll_vfx_budget_audit","arguments":{"job_id":"<returned-job-id>"}}
```

At most32 exact material object paths. Optional niagara_system_path must already be loaded. Optional sampling requires emitter_name and expected_emitter_handle_id; sample_steps has1–3 strictly increasing integers0–30. No other sampling types are accepted. Platform defaults to current native editor platform; quality defaults to current. Other platform/quality data is unavailable, never substituted.

Inspect state, per-metric availability, limitations and threshold checks independently. Complete is not proof all metrics are available, compilation occurred, art is good or a performance budget passed. Absent resources remain null even when compilation was requested. Texture resident bytes are a deduplicated native estimate, renderers are authored enabled counts, observed particles are sample maxima. No draw-call or frame-time inference.

Recovery: stale source/context or foreign/expired token requires a fresh request in the verified session. Jobs are not durable across server shutdown. Do not rerun native failures indefinitely; inspect the receipt before retrying. Queue capacity is8, work deadline120 seconds, receipt lifetime600 seconds.

Final shader/instance, CPU sampling, failure-path and same-DLL regression evidence is recorded in the trial PACKAGE3_ACCEPTANCE.md. Follow its explicit platform, profiling and protected-origin audit limits. English API identifiers remain unchanged.

## Material Function extraction (Package4 trial)

Use the existing Material edit session: exact GUID selection, owned preview, native compile/image comparison, matching MaterialAnalysis approval and exact candidate approval, then commit_material_edit with save_asset=true. Two-asset publication uses a durable recovery journal, not an atomic transaction.
Read [MaterialFunctionExtraction.md](Docs/MaterialFunctionExtraction.md) for registered-schema examples, supported adapters, refusal limits and pending-journal recovery. Source parameters stay outside the extracted function. No Custom HLSL; unknown kinds/types or unsafe graph references refuse.
The trial PACKAGE4_ACCEPTANCE.md is the single current acceptance matrix. Implementation and historical successes do not imply final acceptance, production deployment, art quality or performance. Keep all project/session/Knowledge/Material gates; never bypass refusal through Python or direct transient saves.

## Forge editor entry points

The Level Editor Play toolbar includes **Forge**: Forge: Connect (checked while the MCP listener is running), Open Review Lab, FX Mat Pro and FX Nia Pro. The existing Tools menu remains available, including on narrow windows.

In Editor Preferences > Plugins > Forge MCP, ReviewLabPort defaults to 4318 and ReviewLabDataDirectory defaults to Saved/ReviewLab relative to the current project. Open Review Lab probes the selected workspace asynchronously, starts the bundled Start-ReviewLab.ps1 hidden when needed, then opens the system browser. Node.js must be available on PATH. The server remains running when the Editor exits.

Port 4319 is reserved and refused by this launcher. An existing server with another data directory is also refused; it is never replaced or silently adopted. On failure, read the notification and Saved/ReviewLabLauncher log, verify Node and the configured path, then retry. Do not stop a shared server without confirming ownership.

Only display branding changed. Module/config identifiers VFXForge and [/Script/VFXForge.VFXForgeMcpSettings], server vfxforge, gateway/script filenames and tool identifiers remain unchanged; existing saved settings continue to use their original section.


