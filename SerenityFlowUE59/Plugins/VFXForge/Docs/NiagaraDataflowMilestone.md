# Kiểm tra luồng dữ liệu Niagara — trạng thái triển khai

Hiện hành: DLL321 UE5.8.3 /247 UE5.3.2 build tuần tự đạt57.9688796s/63.8133082s. Dataflow112/83,Selected45/37,CPU141/122,GPU107/104,Pure44/45,Material152/153 đã kết thúc verified_exit_code=0,không test thất bại. Ca bảo toàn byte uasset đã lưu sau validator thành công/từ chối đạt trên cả hai engine. Hash,thời gian và cảnh báo tại PERSISTED_VALIDATOR_PRESERVATION_CHECKPOINT.md. Crash CPU119 vẫn chưa rõ nguyên nhân,không tuyên bố đã sửa. Audit Axion637/637 không đổi; Malignant local miễn audit theo người dùng. Gói1 chưa đóng: ma trận nguồn/native còn phải đối chiếu và MCP thật chưa có công cụ trong phiên Codex dù người dùng đã cập nhật gateway config. Không chuyển gói2/triển khai.

## Lịch sử kiểm chứng

Toàn bộ checkpoint dưới đây là lịch sử, không phải trạng thái hoặc kết quả của DLL hiện hành. Dùng bảng nghiệm thu ở trên để quyết định công việc còn lại.

Hiện hành: DLL295 UE5.8.3 /226 UE5.3.2. Bảng nghiệm thu tại PACKAGE1_ACCEPTANCE.md; hash, thời gian và giới hạn tại ROOT_METADATA_PRESERVATION_CHECKPOINT.md. Đã sửa mất metadata khi sao chép system cô lập; Dataflow92/63 và SelectedSource29/22 đạt, hồi quy CPU/GPU/Blueprint/session/PureHlsl/Material-layout đạt cùng DLL (giữ cảnh báo cũ). System paging25994/26114 records, filter37; không thiếu/trùng, mỗi trang <=64KiB, dirty/revision giữ nguyên. Đây là RPC trong tiến trình, chưa phải connector/network MCP. Binding target/provider đúng ngữ cảnh không chứng minh toàn chuỗi nguồn. GÓI1 CHƯA ĐÓNG: resolver xuyên usage/Initial/Previous tổng quát, matrix event/renderer và MCP còn mở. Axion637/637 khớp baseline mới; Malignant local miễn audit theo người dùng. Không chuyển gói2/triển khai. Các đoạn dưới là lịch sử.

Ứng viên hiện tại: DLL256 UE5.8 /200 UE5.3. Bước kết luận nguồn đã nối Binding lồng trong biểu thức với receipt native có đúng đích/kiểu/GUID writer và dependency đã kiểm toàn bộ. SelectedSource hai engine đạt nguồn literal/nối dây trong Binding và Custom default; literal sai, NaN và writer ở nhánh khác bị từ chối. Build, Dataflow, CPU/GPU/Blueprint/session/PureHlsl và Material/layout đạt; hash, thời gian, số kiểm thử, lỗi gọi runner đã sửa và cảnh báo tại NESTED_BINDING_SOURCE_CHECKPOINT.md ở root project thử. Cảnh báo UE5.3 D3D12 offscreen giữ nguyên. MCP DLL mới chưa kiểm chứng do connector Forge không khả dụng. Axion637/637 tệp khớp baseline; Malignant local bỏ kiểm tra theo người dùng. GÓI1 CHƯA ĐÓNG; Initial ngoài literal, Binding/cross-usage, Previous toàn chuỗi và toàn ma trận event/renderer/phân trang/MCP còn mục mở. Không chuyển gói2 hoặc triển khai. Các checkpoint và bảng phía dưới là lịch sử.

Ứng viên hiện hành216 UE5.8 /172 UE5.3 đã build, chạy fixture native (true/false map Local default và ca âm), hồi quy CPU/GPU/Material-layout/Blueprint/session và MCP sau reopen: STATIC_MAP_BOOL_CHECKPOINT.md. Mỗi asset30/30 mục qua8 trang, hash/dirty không đổi. Resolver dùng đúng native history/call path; system callback đã nối nhưng positive fixture system riêng chưa kiểm chứng. Static providers/overrides, prior static writer fixture, nguồn xuyên usage/Initial/Previous và toàn ma trận event/renderer còn thiếu; GÓI1 CHƯA ĐÓNG. Checkpoint213/170 và các đoạn phía dưới là lịch sử. Không chuyển gói2.

Các checkpoint196/156 trở về trước dưới đây là lịch sử, không phải DLL hiện hành.

Ứng viên hiện hành196 UE5.8 /156 UE5.3 bổ sung read_branch_context theo GUID lượt đọc, đường gọi và dependency đầu vào; một selector chưa giải ở nhánh không liên quan không còn khóa mọi lượt đọc. Dependency upstream chưa giải, danh tính thiếu và hết ngân sách vẫn trả giới hạn. Build, fixture04, hồi quy CPU/GPU/Material-layout và MCP hai engine đã kiểm; READ_BRANCH_CONTEXT_CHECKPOINT.md ghi bằng chứng. MCP xác minh ngữ cảnh nhánh15/603 lượt đọc ở5.8 và8/608 ở5.3, không phải số nguồn đã giải; source_resolution positive lần lượt0 và1 (Engine.DeltaTime). Gói1 chưa đóng: compiler/linked/int/enum selector, nguồn xuyên usage/Initial/Previous/nested Binding và ma trận event/renderer còn thiếu. Không chứng nhận runtime/art/hiệu năng; không chuyển gói2. UE5.3 còn handled ensure D3D12 offscreen gói0.

Checkpoint195/155 và SELECTED_SOURCE_VERIFICATION.md là bằng chứng lịch sử; không phải DLL hiện hành.

Checkpoint189/150 dưới đây là lịch sử, không phải DLL hiện hành.

Ứng viên189 UE5.8 /150 UE5.3 bổ sung `temporal_storage.spawn_translation.source_literal`: đối chiếu float literal hữu hạn ghi cuối trước native Initial copy, gồm một hop local constant và helper Previous có definition được kiểm tra. Fixture hai engine xác minh literal9; build, hồi quy và MCP đạt phạm vi trong INITIAL_SOURCE_LITERAL_CHECKPOINT.md. UE5.8 thiếu bản dịch transient sau reopen trả unknown, không compile ngầm; UE5.3 giữ bản dịch, xác minh copy và literal9 qua MCP. Không chứng minh danh tính node nguồn, ưu tiên nguồn tổng quát, VM execution hoặc toàn chuỗi; `initialization_verified`, `runtime_value_verified`, `whole_source_chain_verified` giữ false. Validator không compile/save hoặc sửa asset. Gói1 chưa đóng, chưa chuyển gói2 hoặc triển khai; không chứng nhận art/hiệu năng.

`sprite_fallback.binding_checks` liệt kê từng binding đã kiểm: SpriteSize, Color, Velocity, SpriteRotation, UVScale, MaterialRandom, CameraOffset, NormalizedAge, SubImageIndex và DynamicMaterialParameter (0–3). Chỉ nhận CPU particle source, tên chính xác và kiểu/layout float phù hợp. Thiếu thuộc tính tùy chọn trả fallback hằng số native, không mặc định là vi phạm. Sai kiểu, tên trùng, thiếu layout, nguồn ngoài particle hoặc GPU trả giới hạn. Giá trị này chưa bao gồm runtime uniform override, dynamic parameter channel mask hay chất lượng hình ảnh. Position, hướng/alignment, pivot và previous bindings chưa thuộc phạm vi này. `verified` chỉ phản ánh 13 mục trong receipt; `runtime_value_verified` và chứng nhận toàn renderer vẫn false. Không gọi Finalize, compile/save hoặc sửa renderer.

GUID explicit thiếu trong versioned script bị chặn trước GetCalledGraph/native GetSource. Null GUID vẫn theo exposed version native. Preflight yêu cầu selected output đúng usage trước duplication/precompile; sai usage trả selected_function_output_usage_missing_or_ambiguous. FixtureV1/V1.1 chứng minh nguồn selected không mượn version exposed khác;đây không phải runtime/default-selection proof.

Fixture158/127 có Module Auxiliary(float0),Map(writer1),BypassMap(input2). Custom và Binding không mượn writer khi wrapper chọn bypass; restore writer branch phục hồi dependency proof. Đây là đường graph theo dây, không phải resolved static-switch hay proven missing-source sau xét mọi default.

`map_output_selections` báo caller/body pin GUID, name/index/count theo body declarations. Chọn map theo dây thực/name/type duy nhất, không index0. Fixture Module Auxiliary float0/Map1 và name trùng đã kiểm; không chứng nhận output phụ hoặc mọi nhánh của nhiều map output.

`writer_function_contexts.script_usage` ghi usage native. Provider Function/Module cần graph/version được chọn, output node cùng usage và pin map được chọn đúng name/type/pin. Module leaf dưới Function wrapper có fixture Custom/Binding; disabled provider từ chối. Scalar output phụ,writer/bypass map branches,V1/V1.1 source,GUID thiếu và output usage sai đã có fixture riêng. Không suy nguồn từ namespace hoặc tên graph;không chứng nhận toàn source/default chain.

Fixture155/124 giữ2 writer_function_contexts và map_output_boundaries_crossed=2 qua provider wrapper/leaf trong Custom và Binding. Inner provider disabled/NaN bị từ chối. Không coi nghiệm thu2 lớp là mọi độ sâu/Module/multiple outputs đã hỗ trợ.

`map_output_boundaries_crossed` đếm đường output map đã truy; `writer_function_contexts` giữ GUID/version/graph của writer. Các fixture hiện hành có provider sibling qua hai lớp Function/Module, gồm map kèm scalar output phụ trong Custom/Binding expression. Chưa chứng nhận mọi độ sâu, output phụ hoặc nhiều map branch. Đọc input/output counts riêng, không suy từ chênh lệch depth; graph path transient không dùng làm asset path để ghi.

`binding_default.prior_writer_dependencies` dùng cùng adapter với Custom. Fixture153/122 xác nhận Binding có biểu thức4 function context và2 imported read đi qua2 map-input boundary; literal caller lỗi bị từ chối. Đây không phải chuỗi Binding-default lồng, không xác nhận Binding được chọn hoặc giá trị runtime; `whole_source_chain_verified` giữ false.

`writer_relative_call_path_guids` giữ ngữ cảnh writer; `map_argument_boundaries_crossed` đếm ranh giới map input đã đi qua. Native read/previous writer phải khớp đường map của đúng caller, đúng type/selected graph/scope. Fixture đã kiểm chứng một và hai boundary ở hai caller, gồm Custom và Binding writer expression, và từ chối nhánh sai. Function/Module map-output đã có nghiệm thu giới hạn riêng; ngoài hai lớp và cross-usage chưa nghiệm thu. Không dùng receipt này chứng nhận toàn nguồn.

`parameter_read_dependencies.relative_call_path_guids` xác định từng caller tương đối với read cha. Read/write nội bộ function yêu cầu pin/alias native duy nhất và writer cùng graph/ngữ cảnh trên dây map upstream. Writer ngoài graph chỉ được nhận khi từng map input boundary đã được đối chiếu theo hợp đồng trên; cross-usage vẫn chưa giải. Đường gọi được giữ riêng khi dùng lại function; không tự chọn occurrence mơ hồ.

`custom_default.function_dependencies` ghi boundary function graph/version theo caller. Input required được đối chiếu pin caller duy nhất đúng tên/float; body một output float, Add/Multiply/reroute và input argument trong phạm vi hỗ trợ. Function dùng lại không mượn kết quả caller trước. Optional/auto-binding, nhiều output và map-read khác context không được nối bằng boundary đã xác minh vẫn chưa hỗ trợ; `whole_source_chain_verified` vẫn false. Graph path trong receipt có thể là bản sao compilation transient, không dùng làm đường asset để ghi.

`compiled_read_registers` và `compiled_write_registers` đối chiếu bản dịch CPU hiện hành theo buffer/register/dataset slot. `native_register_mapping_available` yêu cầu mọi component có bằng chứng; `native_register_mapping_compatible` không chứng minh thực thi VM hoặc giao sự kiện. Mismatch đã chứng minh có `register_mapping_differences` và proven_violation. Thiếu bản dịch transient sau reopen trả limitation rõ ràng, không compile ngầm. Các receipt schema chỉ phản ánh tên/kiểu/thứ tự, không thay thế receipt mapping.

`temporal_storage.compiled_storage_verified` xác nhận field basic attribute đúng kiểu/slot, đúng emitter bật, ParticleUpdate usage GUID duy nhất và executable đồng bộ nguồn. Previous dùng field cơ sở; Initial cần field Initial riêng. Tên Particles.* được ánh xạ bằng cách bỏ đúng tiền tố native, không đoán suffix. GPU, event, usage khác, ClearEachFrame và cache cũ có giới hạn riêng. Đây không phải chứng nhận khởi tạo hay ánh xạ VM: `initialization_verified`, `load_mapping_verified`, `whole_source_chain_verified` vẫn false. Không lấy write hiện tại làm Previous.

Với Previous, đọc thêm `load_translation.translated_load_mapping_verified`: chỉ nhận phần đầu SimulateMain không có nhánh/preprocessor, component InputData dataset 0 đúng offset Attributes và copy từ field cơ sở sau khi đọc. Khoảng trắng native được chuẩn hóa; sai token không được bỏ qua. Lệnh thống kê native được nhận theo envelope riêng; HLSL tùy ý không được chạy hoặc tự đánh giá. `vm_execution_verified` vẫn false. Bản dịch vắng/cũ hoặc ngoài profile trả limitation, không compile để bổ sung bằng chứng. UE5.8 LastHlslTranslation là transient, UE5.3 là property lưu được; không suy ra hành vi lưu giống nhau giữa engine.

Với Initial, receipt này chỉ đọc attribute `Initial.*` đã persist, không copy từ base ở Update. Đọc được không chứng minh Spawn đã khởi tạo đúng: `initialization_verified=false`. Fixture có writer ở Spawn và read Initial ở Update; ca load base thay Initial bị từ chối. Root read không có function vẫn phải giữ danh tính graph/node/pin và đường `/`; NAME_None chỉ chuẩn hóa thành stack gọi rỗng native, không suy ra nguồn từ tên.

`binding_default.binding_prior_literal_write_verified` không phải chứng nhận toàn chuỗi Binding: chỉ nhận MapSet enabled, đúng đường upstream, đúng native write occurrence và literal đúng kiểu không nối dây. Write trên nhánh khác hoặc literal lỗi không được nhận. Linked value, function boundary, ưu tiên nguồn translator và cross-usage vẫn có giới hạn riêng; `whole_source_chain_verified` giữ false. Validator không sửa graph hoặc asset.

Default tại lượt đọc được nhận diện bằng cặp persistent GUID của chính node/pin đó, không lấy default đầu tiên của biến ở module khác. Đây là candidate default tại node, không tự chứng minh nó được bộ dịch ưu tiên; native_source_selection vẫn báo nguồn ghi trước riêng. GUID cũ, trùng hoặc pin orphan không được suy đoán hoặc tự sửa.

`native_source_selection.parameter_map_selection_verified` xác nhận native đã ghi nhận nguồn tại đúng lượt đọc: `native_previous_write` hoặc `native_first_read_default`. Không có nghĩa bộ dịch shader ưu tiên cùng nguồn, dataset đã được khởi tạo hoặc giá trị runtime đúng. Synthetic Binding read không được lấy nguồn ghi sau đó làm bằng chứng. Đọc limitation trước khi kết luận.

`module_path_verified` xác nhận alias và GUID node đọc khớp một đường gọi. `module_path_guids` chứa GUID của các function trên đường đó; `filter_module_guid` dùng được để lấy actual read và các receipt con. Giữ bộ lọc GUID node cũ. Không khớp hoặc mơ hồ có `module_path_limitation`. Các fixture hiện có đã nghiệm thu đường gọi dùng lại; không suy ra bộ lọc bao phủ mọi graph/system ngoài phạm vi fixture.

custom_default.custom_dependencies_verified chỉ xác nhận dependency float Add/Multiply/reroute trong phạm vi hỗ trợ. Không có nghĩa kết quả phép toán hữu hạn, default được ưu tiên hoặc giá trị runtime đúng. Đọc limitation, literal_dependencies và GUID lỗi. Không tự tăng lực hoặc sửa asset theo một cờ success. Node/kiểu ngoài phạm vi và HLSL không được chạy để đoán nguồn.

Agent bắt đầu bằng report_mode=summary, rồi đọc details theo snapshot_token và vùng liên quan. temporal_alias_mapping_verified chỉ nói ánh xạ tên đã khớp; typed_source_observed_in_history không có nghĩa nguồn được ghi trước lần đọc. Đọc required_evidence và limitation trước khi đề xuất thay đổi. Receipt chỉ xuất cho read temporal để tránh làm phình payload; không có receipt không phải chứng nhận biến thường đã có nguồn.

Mốc 1 chưa hoàn thành. Công cụ hiện có kiểm tra dependency khai báo; trường parameter_map_history cung cấp tiền kiểm tra graph và quan sát lịch sử native trong phạm vi giới hạn. Không được dùng kết quả này để phê duyệt luồng dữ liệu, hình ảnh hay hiệu năng.

## Luồng dùng

1. Xác minh project và session bằng gateway đang cấu hình. Không suy ra project từ thư mục chat.
2. Dùng schema của call_tool và validate_niagara_stack trong session đó. Ví dụ phần đối số công cụ:

```json
{"toolset_name":"Niagara","tool_name":"validate_niagara_stack","arguments":{"script_path":"<đường dẫn object UNiagaraScript chính xác>","report_mode":"summary"}}
```

Ví dụ dùng đúng schema call_tool hiện có: arguments, tool_name, toolset_name. script_path là trường bắt buộc dạng chuỗi, phải trỏ đến stage UNiagaraScript chính xác, không phải tên module hoặc đường dẫn package thay thế. report_mode và các trường phân trang/bộ lọc bên dưới là tùy chọn theo schema đăng ký trong VFXForgeNiagaraStackAudit.cpp. Không truyền report_mode sẽ giữ phản hồi cũ. Thay chuỗi giữ chỗ bằng object path đọc được từ project thử đang kết nối.

3. Đọc checks và parameter_map_history riêng. success=true chỉ nghĩa là truy vấn tạo được báo cáo, không nghĩa mọi dependency đạt.
4. Nếu status=unknown, đọc limitation. Thiếu graph/output, chu trình, vượt giới hạn hoặc nhánh chưa xác định đều không được bỏ qua.

## Giới hạn và phục hồi

Phần đọc nguồn bổ sung: source_kind phân biệt previous_write, default_pin, external_namespace_unverified và unresolved. Nếu có pin viết trước, báo writer_node_id/writer_pin_id/writer_type_matches; không chứng nhận giá trị nguồn viết. native_warnings giữ cảnh báo gốc và chuyển classification thành warning. Mỗi lần đọc có stage_usage/stage_usage_id.

finite_float_value_default_verified chỉ xác nhận default float thập phân hữu hạn, chế độ Value, metadata đúng kiểu, không nối dây và đối chiếu duy nhất GUID node/pin với graph nguồn. Chế độ Binding, kiểu khác, literal không hợp lệ và danh tính mơ hồ không được xác nhận. Ký pháp số mũ hiện không thuộc phạm vi xác nhận này. API metadata graph biên tập không được gọi trên bản sao compilation-only. Unknown hoặc warning không phải vi phạm đã chứng minh; chưa có kiểm tra nguồn Engine/User đầy đủ hoặc chứng nhận toàn bộ luồng dữ liệu.

`scalar_default.value_default_verified` giữ tên trường cũ nhưng nay kiểm tra ứng viên Value float/int32/bool/vector2/vector3/vector4/color theo kiểu thực tế. Float chấp nhận số mũ hữu hạn; vector3/4 dùng CSV native, vector2 dùng `(X=..., Y=...)`, màu dùng `(R=...,G=...,B=...,A=...)`. Mỗi thành phần được kiểm tra nghiêm ngặt; thiếu/thừa/trùng thành phần, chuỗi sai kiểu, NaN/Inf, overflow và ký tự thừa đều không được xác nhận. HDR color hữu hạn không bị ép về khoảng 0–1. Không lấy thành công do native parser dùng giá trị dự phòng làm bằng chứng. Định dạng ngoài phạm vi nhận diện giữ limitation, không sửa asset.

Metadata nguồn lập chỉ mục một lần theo GUID node/pin trước compilation copy, tối đa 4096 pin/node và 131072 pin tổng. Danh tính trùng giữ mơ hồ. `source_candidate_kind` giữ giá trị `scalar_value_default` cũ để không đổi định danh client, dù adapter Value hỗ trợ thêm vector/màu. `whole_source_chain_verified` vẫn false: ứng viên cục bộ không chứng minh ưu tiên nguồn hoặc mọi nhánh/giai đoạn. Vòng thử cross-emitter dùng sender/receiver native, đối chiếu payload và native dependency groups; không chứng nhận giao sự kiện runtime.

API dựng lịch sử trực tiếp không được DLL engine xuất ra, nhưng bản thử đã dùng Precompile và PrecompileDuplicate qua INiagaraModule để engine dựng lịch sử trên bản sao, rồi giải phóng các bản sao qua ReleaseCompilationCopies. Khi đường này đạt, status là native_history_observed_not_source_validated. Mỗi lần đọc có variable, module_name, node_id, pin_id, previous_write_observed và constant_default_observed. Hai trường observed chỉ là bằng chứng quan sát, không xác nhận kiểu default, nguồn ngoài hoặc dữ liệu từ giai đoạn trước. classification vẫn unknown; variable_dataflow_checked và complete_dataflow_certificate vẫn false.

Phạm vi lịch sử từng stage: một output stage; graph và function graph đã được tiền kiểm tra, không có graph con, node không được tiền kiểm tra hoặc nhánh static/custom/emitter chưa xác định. Function graph dùng lại được tiền kiểm tra theo từng đường gọi, không bị từ chối chỉ vì dùng lại. Chu trình gọi đệ quy vẫn bị chặn. Adapter đọc cấu trúc dữ liệu riêng của NiagaraEditor đúng hai engine thử; chưa hỗ trợ thay thế bộ tiền biên dịch native. Đường gọi này không biên dịch shader, không compile/save asset nguồn.

`external_declaration` đối chiếu đúng tên và kiểu với exposed parameters của system hoặc registry constant native. `declaration_verified` không xác nhận giá trị runtime; nguồn Engine vẫn cần đối chiếu provider theo giai đoạn. Sai kiểu khai báo có thể là vi phạm khai báo đã chứng minh, nhưng không được suy ra thiếu nguồn chỉ từ tiền tố tên hoặc bỏ qua default.

## Adapter ngữ cảnh toàn hệ thống

### Dependency của nguồn ghi cho Binding

Candidate 139/112 dùng chung resolver contextual cho `custom_default` ở hai validator hiện có. Custom float Add/Multiply/reroute có thể truy đọc ParameterMapGet đến writer MapSet trước đó, cùng kiểu/ngữ cảnh gọi và đúng dây map. `parameter_read_dependencies` ghi danh tính cả hai phía; literal lỗi, writer nhánh khác, operation/kiểu chưa hỗ trợ giữ giới hạn. Không chạy HLSL hoặc chọn ưu tiên nguồn translator. Helper `InspectCustomDefault` không có history vẫn giữ phạm vi cũ; không suy ra ngữ cảnh còn thiếu. Xem `CUSTOM_MAP_READ_CHECKPOINT.md` để phân biệt ca MCP stage mới với hồi quy system hiện có.

Candidate 138/111 mở rộng biểu thức writer bằng đọc ParameterMapGet trong cùng đường gọi. `parameter_read_dependencies` ghi GUID node/pin đọc, biến và GUID writer native. Chỉ nhận đúng một occurrence, cùng kiểu và alias module, MapSet enabled thực sự nằm upstream trên dây map của lượt đọc đó. Writer trên nhánh khác hoặc literal lỗi không được nhận. Việc tra history có giới hạn công việc riêng; đệ quy dùng chung giới hạn node/pin/depth và phát hiện chu trình của adapter biểu thức.

Không suy ra nguồn Engine/User/Initial/Previous chỉ từ history. Đọc qua function/giai đoạn, danh tính mơ hồ và ưu tiên nguồn translator còn chưa giải. `binding_prior_source_dependencies_verified` chỉ xác nhận dependency thuộc phạm vi này, không chọn default hoặc tính giá trị runtime; `whole_source_chain_verified=false`. Adapter Custom default công khai vẫn chưa có resolver map-read tổng quát. Bằng chứng hiện hành ở `BINDING_MAP_READ_CHECKPOINT.md` trong project thử.

`binding_default.binding_prior_source_dependencies_verified` bổ sung bằng chứng dependency của nguồn ghi trước trong cùng graph/module. Nó chỉ được bật khi node MapSet nằm trên đúng dây parameter map trước read, pin đúng kiểu, và đúng một write occurrence native xác nhận pin đó. Literal dùng adapter kiểu hiện có. Input nối dây dùng lại adapter dependency float Add/Multiply/reroute có giới hạn; `prior_writer_dependencies` báo từng literal, GUID node/pin và vị trí thất bại. Kiểu hoặc phép toán chưa hỗ trợ giữ giới hạn, không tự tính biểu thức hay chạy HLSL.

Input nối dây không được báo là literal: `binding_prior_literal_write_verified=false`. Bằng chứng dependency này không chứng minh default Binding thực sự được translator chọn, không giải nguồn qua mọi function/giai đoạn, không xác nhận giá trị runtime và không bật `whole_source_chain_verified`. Metadata Custom tạm chỉ chọn adapter cho input writer, không thay DefaultMode của graph nguồn. Xem `BINDING_DEPENDENCY_CHECKPOINT.md` trong project thử cho candidate 134/109 và nghiệm thu hai engine.

`system_parameter_map_history` là báo cáo bổ sung, không thay đổi schema gọi. Trước native traversal, kiểm tra tất cả node và đường gọi trong graph của các script system/emitter, kể cả nhánh chưa chọn và node rời. Giới hạn: 32 emitter, 256 script, 256 graph, độ sâu graph 64, độ sâu dây 128, 32768 lượt node, 65536 dây, 1024 lần mở rộng function. Graph con chưa hỗ trợ; chu trình hoặc vượt giới hạn trả nguyên nhân và vị trí kiểm tra, không bỏ qua.

Sau tiền kiểm tra, tạo bản sao system tạm, kiểm chứng script/source thuộc bản sao rồi dùng `UNiagaraPrecompileContainer` và `PrecompileDuplicate` native. Native nhận context system/emitter, các phiên bản và trạng thái spawn nội suy. Hai nhóm usage system/emitter và particle được dựng riêng theo API native, không ép sự kiện vào thứ tự tuyến tính giả định. Không gọi `RequestCompile` hoặc lưu asset trong validator.

Mỗi context giữ GUID emitter, usage/usage GUID, tên module, GUID node/pin đọc, pin viết quan sát được, khai báo ngoài và cảnh báo native. Tối đa 16384 read receipt. `native_system_history_observed_not_complete_source_validation` chỉ xác nhận đọc được lịch sử có ngữ cảnh; chưa là chứng nhận nguồn/default/nhánh đầy đủ.

Custom HLSL được giới hạn 65536 ký tự/node trước khi native đọc lịch sử, không biên dịch hoặc chạy. `unsupported_node_semantics` giữ vị trí và lý do chưa chứng nhận ngữ nghĩa; không được dùng lịch sử của node đó làm bằng chứng shader đúng. Trạng thái kiểm thử bản adapter mới được ghi riêng trong bảng nghiệm thu của project thử.

## Sự kiện và renderer trong báo cáo hệ thống

### Bằng chứng bổ sung: nguồn Engine và payload CPU

`engine_provider` đối chiếu biến đọc với parameter buffer Global/System/Owner/Emitter native trong usage tương ứng. Emitter buffer yêu cầu ngữ cảnh emitter xác định. `provider_declaration_verified` không chứng minh giá trị runtime; biến ngoài các buffer đã hỗ trợ giữ giới hạn rõ ràng.

`compiled_contract` đối chiếu dataset phát sự kiện với Spawn/Update executable CPU đã đồng bộ nguồn của toàn system. `sender_dataset_verified` chỉ xác nhận dataset phát đã biên dịch. Schema phía nhận lấy từ node ReadDataSet native đã được history thăm, theo GUID usage và GUID emitter; không lấy toàn bộ node trong graph rồi giả định mọi nhánh đều hoạt động.

`receiver_payload_schema_verified` chỉ true khi có đúng một node/schema nhận được đối chiếu với đúng một compiled read dataset và toàn bộ tên/kiểu/thứ tự field khớp mọi dataset phát hiện hành. Tên dataset phía nhận không bắt buộc bằng SourceEventName vì native bind dataset nguồn vào slot sự kiện. Trường hợp nhiều node, không khớp hoặc thiếu executable giữ trạng thái chưa xác định; không tự sửa shader/asset.

`compiled_contract.payload_layout_comparisons` bổ sung từng dataset phát và danh sách sai khác theo `field_index`, tên và kiểu bên phát/nhận. Lý do phân biệt field thiếu, field thừa, sai tên/thứ tự, sai kiểu và thiếu danh tính. `exact_ordered_layout_match` chỉ là đối chiếu layout; `native_mapping_compatibility_verified` và `runtime_delivery_verified` vẫn false. Không nâng layout mismatch thành vi phạm khi chưa có contract mapping native chứng minh. Helper đã kiểm thử sai tên/thứ tự/kiểu/số field; fixture sự kiện thật không tương thích vẫn là ca chưa đạt trong bảng nghiệm thu.

`execution_relation` báo native overlap group hoặc self-emitter event phase, không ép event vào thứ tự module tuyến tính. SingleParticle được cảnh báo riêng vì implementation native không được thực thi ở hai engine đã hỗ trợ. `runtime_event_delivery_verified` vẫn false: static schema không chứng minh số lần/thời điểm giao sự kiện.

Adapter có giới hạn 32 dataset/script, 4096 field/dataset, 32 payload observation/context. GPU event contract chưa hỗ trợ. Freshness từ chối script không có source trước khi gọi native readiness; không dùng dữ liệu cũ hoặc gây ensure trên system chưa khởi tạo. Các cờ chứng nhận toàn hệ thống vẫn false vì mốc 1 còn thiếu nghiệm thu toàn phạm vi.

`validate_niagara_system_dependencies` vẫn yêu cầu `asset_path` chính xác trong `/Game/`. Mỗi emitter có thêm `event_handlers` và `renderer_declarations`. Cách gọi chỉ có đường dẫn giữ nguyên phản hồi cũ; các trường phân trang bên dưới là tùy chọn mới.

## Đọc báo cáo theo trang

Không thêm tool mới. Cả hai validator nhận `report_mode` là `summary` hoặc `details`. Bắt đầu bằng tóm tắt để tránh tải toàn bộ báo cáo. Ví dụ dưới đây dùng đúng tên trường schema đăng ký; thay object path bằng fixture của project thử đang kết nối.

```json
{"toolset_name":"Niagara","tool_name":"validate_niagara_system_dependencies","arguments":{"asset_path":"/Game/Tests/NS_Probe.NS_Probe","report_mode":"summary"}}
```

Tóm tắt chứa `snapshot_token`, `source_revision`, `summary.record_count` và `summary.record_counts`. Đây là số record báo cáo, không phải số hạt hoặc số lỗi độc lập; một lần đọc có thể có nhiều receipt con. `complete_dataflow_certificate=false` vẫn giữ nguyên. Trang chưa đọc không phải giới hạn phân tích.

`summary.legacy_report_utf8_bytes` là kích thước JSON đầy đủ, không phải số đo hiệu năng mô phỏng. Với system report, `read_branch_context.static_selector_checks` có thể chứa `evidence_reference=true` và `evidence_id`. Receipt đầy đủ nằm trong `system_parameter_map_history.static_selector_evidence`; đừng coi reference là thiếu bằng chứng hoặc tự suy giá trị selector. Đọc receipt và provenance bằng cùng snapshot:

```json
{"toolset_name":"Niagara","tool_name":"validate_niagara_system_dependencies","arguments":{"asset_path":"/Game/Tests/NS_Probe.NS_Probe","report_mode":"details","snapshot_token":"TOKEN_TU_TOM_TAT","filter_evidence_id":"ID_TU_REFERENCE","page_size":32}}
```

Schema đăng ký của cả hai validator có `filter_evidence_id`. Tra cứu này trả receipt gốc và các mục con, không lặp lại mọi reference. Token/ID ví dụ là chỗ điền dữ liệu thực, không phải ID thực thi. Tổng kết vẫn trên toàn snapshot; bộ lọc không giới hạn dependency đã phân tích. Ngân sách phân tích hết là giới hạn cần xử lý, không phải dữ liệu còn ở trang sau.

```json
{"toolset_name":"Niagara","tool_name":"validate_niagara_system_dependencies","arguments":{"asset_path":"/Game/Tests/NS_Probe.NS_Probe","report_mode":"details","snapshot_token":"TOKEN_TU_TOM_TAT","page_size":32,"filter_variable":"Particles.Position"}}
```

Đọc `records`; nếu `has_more=true`, gửi lại cùng đường dẫn/token/bộ lọc và thêm `cursor` đúng bằng `next_cursor`. Không tự tạo hoặc sửa cursor. `record_id` là đường dẫn JSON duy nhất trong snapshot. Record object giữ các trường scalar và ngữ cảnh; record `record_kind=array` giữ `item_count`, phần tử scalar của mảng được giữ trong record `record_kind=value`. Mảng rỗng cũng có record, không bị bỏ im lặng.

`validate_niagara_stack` dùng cùng các tùy chọn, thay `asset_path` bằng `script_path`. Hai token không dùng chéo giữa hai tool. Bộ lọc chính xác: `filter_emitter` là GUID handle, `filter_usage` là chuỗi số enum native, `filter_variable` là tên biến, `filter_module_guid` đối chiếu GUID node được báo trong ngữ cảnh record. Bộ lọc GUID hiện chưa mở rộng toàn bộ read con về GUID module gọi; không quảng cáo đây là bộ lọc đường gọi function hoàn chỉnh. Bộ lọc chỉ tác động đầu ra; tổng kết giữ toàn snapshot và `filters_affect_analysis=false`.

Giới hạn: mặc định 32 record/trang, tối đa 100, 64 KiB UTF-8/trang; một record không vừa trang trả `AUDIT_RECORD_EXCEEDS_PAGE_BYTES`, không cắt chuỗi. Tối đa 8 snapshot trong process, snapshot thứ 9 loại bản cũ nhất; hết hạn sau 600 giây. Token gắn với phiên MCP đã xác thực, thế hệ server, tool và asset. Snapshot không được cấp cho lệnh C++ trực tiếp không có phiên MCP (`AUDIT_PAGING_MCP_SESSION_REQUIRED`).

Dấu revision serialize trạng thái object nguồn/objects thuộc asset và graph function gọi, có giới hạn 32768 object, 1024 call, 32 MiB dữ liệu hash. Vượt giới hạn trả `AUDIT_REVISION_BUDGET_EXCEEDED`. Sửa nguồn làm `AUDIT_CURSOR_STALE`; khác phiên/asset/tool/thế hệ trả `AUDIT_CURSOR_CONTEXT_MISMATCH`; token hết hạn, bị loại hoặc server process mới trả `AUDIT_SNAPSHOT_EXPIRED_OR_UNKNOWN`. Hãy lấy tóm tắt mới, không tự ghi asset để vượt lỗi. Không có thao tác compile/save trong đường phân trang.

Candidate 132/107 bổ sung danh tính đường gọi theo bản sao compilation, phiên bản script, visitation native và đối chiếu read nhập từ emitter. Fixture MCP trên hai engine xác minh lần lượt 602/602 và 607/607 read; bộ lọc GUID module trả 72 record duy nhất ở mỗi engine. Đây là bằng chứng fixture, không bảo đảm mọi graph tùy ý. Xem `CALL_IDENTITY_CHECKPOINT.md` tại thư mục project thử và bảng nghiệm thu `UPGRADE_STATUS.md`.

Các giới hạn còn mở: nguồn Binding/Custom/Initial/Previous đầy đủ, ưu tiên nguồn/default, contract native chưa giải được và nghiệm thu toàn gói. Phân trang chỉ vận chuyển báo cáo hiện có, không nâng unknown thành resolved.

Mỗi sự kiện báo GUID emitter nhận/nguồn, tên sự kiện, script, GUID giai đoạn và chế độ thực thi. SourceEmitterID rỗng được giải nghĩa là chính emitter nhận theo native Unreal. Nguồn không tồn tại, thiếu tên/script hoặc script sai ParticleEventScript là `proven_violation` trong ngữ cảnh danh tính đã xác định; nguồn tắt là `warning`. Danh tính mơ hồ và dữ liệu/thời điểm phát chưa xác định là `unknown`. Stack sự kiện được kiểm tra riêng, không chèn vào thứ tự tuyến tính AllScripts. Mỗi emitter giới hạn 32 event handler và 32 renderer; module/kiểm tra sự kiện tính vào giới hạn hệ thống 4096.

Renderer báo riêng required_attributes, optional_attributes và bindings lấy từ native descriptor, tối đa 256 mục mỗi loại. Cached binding source chỉ là dữ liệu cache, không phải bằng chứng mới. Dataset chỉ được dùng khi system sẵn sàng, các script system/emitter đã đồng bộ nguồn và không còn compile đang chờ; nếu không, dữ liệu là chưa xác định. `required_attribute_checks` đối chiếu tên/kiểu với dataset hiện hành. Fallback Ribbon CPU đối chiếu native single-ribbon khi không có ID, ưu tiên link order tường minh, UniqueID rồi normalized age; GPU và các contract renderer khác chưa được chứng nhận. Thiếu RibbonID không tự động là lỗi. `event_handlers_checked`, `renderer_bindings_checked` và chứng nhận toàn bộ dataflow vẫn false vì phạm vi đầy đủ chưa đạt. Không dùng các khai báo này để tuyên bố emitter hiển thị đúng.

Công cụ chỉ đọc, không compile/save/reorder hoặc tự sửa Solver/Force/renderer; vì vậy không có bước phục hồi asset của công cụ này. Nếu truy vấn bị từ chối, dừng thao tác ghi, đọc giới hạn và bổ sung ngữ cảnh/chẩn đoán. Không tự sửa engine hay triển khai DLL vào project chính để vượt qua giới hạn.
