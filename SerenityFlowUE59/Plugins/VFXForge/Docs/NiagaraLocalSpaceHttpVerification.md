> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Báo Cáo Kỹ Thuật: Kiểm Chứng HTTP Bridge Public Tool (`set_niagara_emitter_local_space`)

**Mã tài liệu:** `FORGE-LOCALSPACE-HTTP-20261007-RECEIPT-CLOSE`  
**Dự án mục tiêu:** `D:/01_Work_Projects/ExampleProject/ExampleProject.uproject`  
**Engine mục tiêu:** Unreal Engine 5.8.3 CL 58210709 (`C:/Program Files/Epic Games/UE_5.8`)  
**Executable kiểm thử:** `C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe` (Child PID: `56144`, Child ReturnCode: `1` qua `TerminateProcess`)  
**Test Runner:** [`Plugins/VFXForge/Tools/MCP/test_native_http_workflow.py`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Tools/MCP/test_native_http_workflow.py) (`--selector LOCAL_SPACE_HTTP_ROUNDTRIP`)  
**Mã chạy (Tag):** `ForgeHttpWorkflow_20261007_101659_d14044c0`  
**Trạng thái kiểm thử:** **SUCCESS (Runner Exit Code: 0; TIER_4_LOCAL_SPACE_HTTP_ROUNDTRIP_PASSED; 53/53 HTTP STEPS CLEAN)**  
**Thời lượng thực thi:** `22.83 s` (Wall Clock)  
**File log chi tiết:** [`Saved/Logs/ForgeHttpWorkflow_20261007_101659_d14044c0.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/ForgeHttpWorkflow_20261007_101659_d14044c0.log)  
**File kết quả JSON:** [`Saved/Automation/ForgeHttpWorkflow_20261007_101659_d14044c0_record.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/ForgeHttpWorkflow_20261007_101659_d14044c0_record.json)  

---

## 1. Mục Tiêu & Phạm Vi Kiểm Chứng (Scope & Non-Claims)

Kiểm chứng này hoàn tất chặng giao tiếp từ xa (Remote HTTP Interface Milestone) và đóng tính chặt chẽ của biên nhận (Strict Receipt Closure) của công cụ `set_niagara_emitter_local_space` thông qua giao thức MCP JSON-RPC trên hạ tầng runner native có sẵn của plugin `VFXForge`.

- **Phạm vi chứng minh (Proven Claims):**
  1. Tính toàn vẹn của JSON schema phản hồi qua endpoint MCP công khai (`/mcp` tại port 19090).
  2. Sự nghiêm ngặt về kiểu dữ liệu boolean (Strict Boolean Typing) – từ chối số nguyên, chuỗi, và giá trị null.
  3. Chuẩn hóa bí danh đường dẫn (Path Alias Normalization) giữa `asset_path` và `system_path`.
  4. Hợp đồng biên nhận đột biến nghiêm ngặt (Strict Mutation Receipt Contract): Bắt buộc `success: True`, `no_op` kiểu boolean tường minh, `saved: False`, `compile_healthy: True`, `outstanding_compilation: False`, `local_space` khớp kỳ vọng, `asset_path`, `emitter_name`, và GUID chuẩn hóa khớp 100% với baseline inspection.
  5. Hợp đồng biên nhận từ chối lỗi (Strict Refusal Receipt Contract): Bắt buộc `success: False`, mã lỗi (`error_code`) khớp chính xác, và thông điệp lỗi (`error_message`) là chuỗi không rỗng.
  6. Đối soát tính bất biến trạng thái sau từng ca kiểm thử lỗi (Per-Probe Invariance Checks): Kiểm tra độc lập ngay sau mỗi ca trong 8 ca negative probes (A - H) đối soát với baseline inspection ban đầu, chứng minh không có probe nào làm suy chuyển bất kỳ thuộc tính nào của emitter.
  7. Cổng an toàn trước ca probe từ chối lưu (`save_asset=true` trên no-op): Tái kiểm tra danh tính phiên qua `ping` và thực hiện fresh inspection xác nhận trạng thái vẫn là `False` trước khi gửi yêu cầu `NO_OP_SAVE_REFUSED`.
  8. Chu kỳ chuyển đổi 3 trạng thái hợp lệ (`False -> True -> False`) đối soát qua `inspect_niagara_system` và `compile_niagara_system`.
  9. Thực thi thành công và no-op sạch thông qua alias kế thừa `system_path`.
  10. Đối soát số lượng tệp `Content/` động (`count_content_files()`) trước và sau khi chạy: Khớp chính xác 4667 tệp (Zero Scratch Content File Leakage).
- **Phạm vi không tuyên bố (Non-Claims):**
  - Không tuyên bố kết quả mô phỏng động học hạt (đã được kiểm chứng riêng tại [NiagaraLocalSpaceResponseVerification.md](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraLocalSpaceResponseVerification.md)).
  - Không tuyên bố lưu trữ bền vững qua 2 tiến trình (Two-Process Persistence remains Plan-Only).
  - Không tuyên bố hiệu năng GPU, rasterization bounds hoặc shader compilation time.
  - Không tạo thêm REST endpoint, microservice bên ngoài hay giao thức truyền thông độc lập nào.

---

## 2. Kiến Trúc Kiểm Thử & Quản Lý Vòng Đời Tiến Trình

Quy trình sử dụng trực tiếp runner tích hợp [`test_native_http_workflow.py`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Tools/MCP/test_native_http_workflow.py) và bộ kiểm thử giả lập [`test_native_http_runner_mocked.py`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Tools/MCP/test_native_http_runner_mocked.py).

### 2.1. Quản lý tiến trình Unreal Engine sở hữu riêng (Owned Child Process):
- Khởi chạy `UnrealEditor-Cmd.exe` tại port 19090 theo đúng đối số thực tế từ `_launch_owned_editor`:
  `[executable, UPROJECT_PATH, "/Engine/Maps/Entry", "-Unattended", "-NoSplash", "-NoSound", f"-AbsLog={abs_log}"]` cùng `creationflags = subprocess.CREATE_NO_WINDOW`. (Không sử dụng các cờ suy đoán như `-NullRHI`, `-stdout`, `-FullStdOutOutput` hay `-NoPause`).
- Quản lý thu hồi tiến trình trong khối `try...finally`: Sử dụng lệnh gọi `proc.terminate()` tương ứng với Win32 API `TerminateProcess`. Đây là cơ chế cưỡng bức dừng tiến trình con (`child_returncode = 1`), không phải là một chu trình thoát tự nhiên (graceful engine exit code 0) từ bên trong Engine loop.
- Ghi nhận `child_pid = 56144`, toàn bộ runner hoàn tất sau `22.83 s`.

### 2.2. Kiểm định danh tính 5 điểm (5-Point Session Identity Check):
Trước khi thực hiện bất kỳ thao tác thay đổi asset nào, runner đối soát nghiêm ngặt 5 trường thông tin từ `System.ping`:
- `PID`: Khớp tuyệt đối với PID của tiến trình con (`56144`).
- `project_dir`: Chuẩn hóa khớp với thư mục dự án `D:/01_Work_Projects/ExampleProject/`.
- `game_thread`: Xác nhận máy chủ MCP đang thực thi trực tiếp trên luồng chính (`GameThread == True`).
- `server_instance_id`: Chuỗi định danh phiên làm việc duy nhất (`ABFE971E42384569454DE88A87952404`).
- `engine_version`: Phiên bản Unreal Engine mục tiêu (`5.8.3-58210709+++UE5+Release-5.8`).

### 2.3. Cổng phê duyệt tri thức (Knowledge Gate Approval):
- `set_niagara_emitter_local_space` là công cụ sửa đổi dữ liệu (mutation tool) bắt buộc phải có `analysis_id` hợp lệ.
- Runner tự động chuẩn bị chuỗi phân tích kỹ thuật:
  - Nguồn tri thức đối soát: Runner sử dụng các tài liệu tri thức kỹ thuật liên quan ([`NiagaraLocalSpaceResponseVerification.md`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraLocalSpaceResponseVerification.md) và [`PriorityModulesAndDataInterfaces.md`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Inventory/PriorityModulesAndDataInterfaces.md)).
  - Khởi tạo và phê duyệt giả thuyết `LOCAL_SPACE_HTTP_ROUNDTRIP` với định danh phân tích `analysis-70576FEF4A3BBB434F1EF4B8DFEE7F75`.

---

## 3. Khám Phá Hợp Đồng JSON Schema (Tier 2 Contract Discovery)

Kiểm tra cấu trúc schema của `set_niagara_emitter_local_space` trả về từ RPC `describe_toolset` cho toolset `Niagara`:

```json
{
  "name": "set_niagara_emitter_local_space",
  "description": "Sets the Local Space property (bLocalSpace) of a Niagara emitter...",
  "parameters": {
    "type": "object",
    "properties": {
      "asset_path": { "type": "string" },
      "system_path": { "type": "string" },
      "emitter_name": { "type": "string" },
      "local_space": { "type": "boolean" },
      "save_asset": { "type": "boolean" },
      "analysis_id": { "type": "string" }
    },
    "required": [
      "emitter_name",
      "local_space",
      "analysis_id"
    ]
  }
}
```

- **Đặc tính hợp đồng đã xác thực:**
  - `emitter_name` và `local_space` nằm trong danh sách `required`.
  - `asset_path` và `system_path` là các chuỗi thuộc tính tùy chọn trong schema cấp cao (do `NSchema` hỗ trợ cơ chế alias), nhưng được registry C++ bắt buộc phải có ít nhất một trong hai và không được mâu thuẫn.
  - `save_asset` là kiểu boolean tùy chọn.

---

## 4. Dữ Liệu Đo Đạc 53 Bước Chạy Thực Tế (Execution Log Evidence)

Tài nguyên thử nghiệm tạm thời (In-Memory Scratch Fixture):
- **Đường dẫn System:** `/Game/VFXForge/Tests/HttpLocalSpace_b3887d7da8cb/NS_LocalSpaceHttp`
- **Đường dẫn Emitter Cha:** `/Game/VFXForge/Tests/HttpLocalSpace_b3887d7da8cb/NE_Source`
- **Tên Emitter trong System:** `LocalSpaceEmitter`
- **Handle ID:** `7D2283F546F26796BC7F76A73CEFE4DF`
- **Giá trị Local Space ban đầu:** `false` (World Space)

### 4.1. Bảng 8 Ca Thăm Dò Lỗi Từ Chối Kèm Đối Soát Tính Bất Biến Riêng Biệt (Per-Probe Invariance)

Toàn bộ 8 ca thăm dò được gửi tuần tự; hệ thống từ chối chính xác với HTTP status `200` và mã lỗi ứng dụng tương ứng. Sau **mỗi một ca thăm dò đơn lẻ**, runner ngay lập tức thực hiện một inspection độc lập đối soát với baseline ban đầu thông qua `_assert_negative_probe_invariance` (khẳng định duy nhất 1 emitter tồn tại với đúng `name`, `emitter_handle_id` khớp baseline GUID, và `local_space == False` không đổi; không suy diễn thêm về bounds ngoài phạm vi hàm kiểm tra):

| Bước Gửi | Tên Ca Kiểm Thử (Probe) | Tham Số Đầu Vào Thử Nghiệm | Mã Lỗi & Thông Điệp Lỗi | Bước Đối Soát Bất Biến | Kết Quả Bất Biến Sau Ca Thử |
| :---: | :--- | :--- | :--- | :---: | :--- |
| **21** | Probe A: Missing `local_space` | Bỏ trường `local_space` | `INVALID_ARGUMENT`: `local_space is required.` | **22** | `local_space == False`, Name & GUID bất biến |
| **23** | Probe B: Numeric bool (1) | `local_space = 1` | `INVALID_ARGUMENT`: `...must be a JSON boolean, not a number.` | **24** | `local_space == False`, Name & GUID bất biến |
| **25** | Probe C: String bool ("true") | `local_space = "true"` | `INVALID_ARGUMENT`: `...must be a JSON boolean, not a number.` | **26** | `local_space == False`, Name & GUID bất biến |
| **27** | Probe D: Null bool | `local_space = null` | `INVALID_ARGUMENT`: `...must be a JSON boolean, not a number.` | **28** | `local_space == False`, Name & GUID bất biến |
| **29** | Probe E: Invalid `save_asset` | `save_asset = 1` | `INVALID_ARGUMENT`: `...must be a JSON boolean, not a number.` | **30** | `local_space == False`, Name & GUID bất biến |
| **31** | Probe F: Missing both paths | Bỏ cả `asset_path` & `system_path` | `INVALID_ARGUMENT`: `asset_path and emitter_name are required strings.` | **32** | `local_space == False`, Name & GUID bất biến |
| **33** | Probe G: Conflicting paths | `asset_path = "/Path/A"`, `system_path = "/Path/B"` | `INVALID_ARGUMENT`: `asset_path and system_path must match...` | **34** | `local_space == False`, Name & GUID bất biến |
| **35** | Probe H: Non-existent asset | Đường dẫn tới asset không tồn tại | `ASSET_NOT_FOUND`: `Could not load UNiagaraSystem at: ...` | **36** | `local_space == False`, Name & GUID bất biến |

- **Kiểm tra biên dịch sau 8 probe (Bước 37):** `compile_niagara_system` xác nhận `compile_healthy: true`, không có compilation outstanding nào.

### 4.2. Cổng An Toàn & Ca Thăm Dò Từ Chối Lưu No-Op (`NO_OP_SAVE_REFUSED`)

Trước khi gửi thao tác no-op có cờ `save_asset = true` (vốn là một thao tác nguy hiểm nếu trạng thái bị lệch):
- **Bước 38 (Pre-NoOp Identity Ping):** Xác thực lại PID `56144`, `GameThread == True`, và project root.
- **Bước 39 (Pre-NoOp Fresh Inspection):** Thực hiện inspection tươi xác nhận chắc chắn `local_space == False` và GUID khớp baseline.
- **Bước 40 (Refusal Probe):** Gửi yêu cầu `local_space = False` (trùng trạng thái hiện tại) kèm `save_asset = True`.
  - Phản hồi từ chối nghiêm ngặt:
    ```json
    {
      "success": false,
      "error_code": "NO_OP_SAVE_REFUSED",
      "error_message": "save_asset is refused on a no-op operation to prevent saving unrelated editor drafts."
    }
    ```
- **Bước 41 (Post-Probe Invariance):** Inspection xác nhận `local_space` vẫn duy trì tuyệt đối là `false`.

### 4.3. Chu Kỳ Chuyển Đổi 3 Trạng Thái Chuẩn & Biên Nhận Nghiêm Ngặt (Canonical 3-State Cycle)

Kiểm tra chu trình chuyển đổi trạng thái sử dụng tham số chuẩn `asset_path`, áp dụng hàm `_validate_local_space_mutation_receipt`:

| Bước | Hành Động | Input Tham Số | Xác Thực Biên Nhận Trả Về | Đối Soát Qua Inspection (Bước Sau) | Trạng Thái Compile |
| :---: | :--- | :--- | :--- | :--- | :---: |
| **42** | Chuyển đổi 1 (`False -> True`) | `local_space: true`, `save_asset: false` | `success: true`, `no_op: false`, `saved: false`, `local_space: true`, `compile_healthy: true` | Bước 43: `local_space == true` | Bước 44: `compile_healthy: true` |
| **45** | Chuyển đổi 2 (`True -> False`) | `local_space: false`, `save_asset: false` | `success: true`, `no_op: false`, `saved: false`, `local_space: false`, `compile_healthy: true` | Bước 46: `local_space == false` | Bước 47: `compile_healthy: true` |

### 4.4. Chu Kỳ Chuyển Đổi Qua Bí Danh (Legacy `system_path` Alias Cycle)

Kiểm tra tính năng hỗ trợ tương thích ngược thông qua thuộc tính bí danh duy nhất `system_path`:

| Bước | Hành Động | Input Tham Số | Xác Thực Biên Nhận Trả Về | Đối Soát Qua Inspection (Bước Sau) | Trạng Thái Compile |
| :---: | :--- | :--- | :--- | :--- | :---: |
| **48** | Alias Change (`False -> True`) | `system_path: <path>`, `local_space: true` | `success: true`, `no_op: false`, `saved: false`, `local_space: true`, `compile_healthy: true` | Bước 49: `local_space == true` | - |
| **50** | Alias Clean No-Op (`True -> True`) | `system_path: <path>`, `local_space: true`, `save_asset: false` | `success: true`, `no_op: true`, `saved: false`, `local_space: true`, `compile_healthy: true` | - | - |
| **51** | Alias Change Back (`True -> False`) | `system_path: <path>`, `local_space: false` | `success: true`, `no_op: false`, `saved: false`, `local_space: false`, `compile_healthy: true` | Bước 52: `local_space == false` | Bước 53: `compile_healthy: true` |

- **Bảo toàn các thuộc tính định danh đã đối soát xuyên suốt mọi lần chuyển đổi:**
  - `emitter_name`: Giữ nguyên `LocalSpaceEmitter`.
  - `emitter_handle_id`: Giữ nguyên định danh chuẩn hóa `7D2283F546F26796BC7F76A73CEFE4DF`.
  - Không có bất kỳ tuyên bố suy diễn nào về bounds hay các thuộc tính không nằm trong đối soát của `_assert_negative_probe_invariance`.

---

## 5. Thẩm Định Bảo Toàn Dự Án & Dọn Dẹp Scratch (Post-Audit Hashes & Cleanup)

### 5.1. Kiểm Tra Bộ Nhớ Đệm & Thư Mục Rác (Scratch Cleanliness):
- Đường dẫn thư mục đĩa tương ứng với fixture tạm thời:  
  `D:\01_Work_Projects\ExampleProject\Content\VFXForge\Tests\HttpLocalSpace_b3887d7da8cb`
- **Kết quả kiểm tra:** **Không tồn tại trên ổ đĩa (`Exists == False`)**. Toàn bộ quá trình tạo, chỉnh sửa và compile diễn ra hoàn toàn trên bộ nhớ đệm (transient memory packages), không có bất kỳ tệp asset nào bị ghi xuống thư mục Content. Cần lưu ý rằng việc thư mục đĩa không xuất hiện chứng minh không có file lọt ra ổ cứng (zero file leakage), nhưng không chứng minh tuyệt đối trạng thái rò rỉ bộ nhớ nội bộ (memory leak-free) của tiến trình Editor.

### 5.2. Đối Soát Mã Băm Asset & Số Lượng Tệp Dự Án Động (5 Hashes & Dynamic Content Count):

| Asset / Tài Nguyên Được Bảo Vệ | Đường Dẫn Tệp | SHA-256 Hash Kỳ Vọng / Hiện Tại | Trạng Thái |
| :--- | :--- | :--- | :--- |
| `NS_Explosion.uasset` | `Content/NiagaraExamples/FX_Explosions/` | `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` | KHỚP 100% |
| `L_VFX.umap` | `Content/VFXTest/Maps/` | `FA8F087CE68FB817E397D082EA59E1F9EE25173EEAB438EAA6178F29CBD93B07` | KHỚP 100% |
| `NS_MagneticCore.uasset` | `Content/VFXTest/VFX/` | `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` | KHỚP 100% |
| `NS_RoundtripSystem.uasset` | `Saved/ForgePersistence/a1b2c3d4.../` | `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` | KHỚP 100% |
| `NS_RoundtripSystem.uasset` | `Saved/ForgePersistence/c3d4e5f6.../` | `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` | KHỚP 100% |
| **Số lượng tệp Content động** | `Content/` (đo động: `initial=4667`, `final=4667`) | **4667 files** | KHỚP 100% (`match: True`) |

---

## 6. Kết Quả Kiểm Thử Giả Lập Hồi Quy (Mocked Regression Suite)

Thực thi bộ test hồi quy giả lập [`Plugins/VFXForge/Tools/MCP/test_native_http_runner_mocked.py`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Tools/MCP/test_native_http_runner_mocked.py):
- **Chế độ thông thường (`python`):** `Ran 47 tests in 1.895s -> OK` (47/47 Unit Tests PASSED).
- **Chế độ tối ưu hóa (`python -O`):** `Ran 47 tests in 1.882s -> OK` (47/47 Unit Tests PASSED).
- Bao phủ đầy đủ các hàm test mới:
  1. `test_local_space_schema_discovery_negatives`: Kiểm tra Tier 2 schema validation từ chối công cụ thiếu, sai kiểu, hoặc mảng required sai.
  2. `test_local_space_http_roundtrip_full_mock`: Mô phỏng trọn vẹn chuỗi 53 HTTP steps của live runner.
  3. `test_local_space_receipt_validator_missing_no_op_fails`: Xác nhận từ chối biên nhận thiếu trường `no_op`.
  4. `test_local_space_receipt_validator_non_bool_no_op_fails`: Xác nhận từ chối biên nhận có `no_op` không phải kiểu bool.
  5. `test_local_space_receipt_validator_unexpected_saved_true_fails`: Xác nhận từ chối biên nhận báo `saved: true` ngoài ý muốn.
  6. `test_local_space_receipt_validator_guid_mismatch_fails`: Xác nhận từ chối biên nhận có GUID lệch với baseline inspection.
  7. `test_local_space_receipt_validator_asset_path_mismatch_fails`: Xác nhận từ chối biên nhận sai lệch asset path.
  8. `test_local_space_receipt_validator_compile_unhealthy_fails`: Xác nhận từ chối biên nhận báo compile không lành mạnh.
  9. `test_local_space_refusal_receipt_validator`: Kiểm thử hợp đồng từ chối lỗi (`success: false`, mã lỗi, chuỗi thông điệp).

---

## 7. Tài Liệu Kỹ Thuật Liên Quan (Cross-Links)

1. Báo cáo kiểm chứng tác vụ writer C++ & Automation Test: [`Plugins/VFXForge/Docs/NiagaraLocalSpaceVerification.md`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraLocalSpaceVerification.md)
2. Báo cáo kiểm chứng phản ứng động học hạt CPU (Anti-Circularity): [`Plugins/VFXForge/Docs/NiagaraLocalSpaceResponseVerification.md`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraLocalSpaceResponseVerification.md)
3. Bản kế hoạch nghiên cứu lưu trữ bền vững 2 tiến trình: [`Saved/ForgeCoordination/NiagaraHttpPersistencePlan_20261007.md`](file:///D:/01_Work_Projects/ExampleProject/Saved/ForgeCoordination/NiagaraHttpPersistencePlan_20261007.md)
4. Snapshot mã nguồn Python runner trước sửa đổi: [`Saved/ForgeCoordination/LocalSpaceHttpReceiptClosePreEdit_20261007/test_native_http_workflow.py`](file:///D:/01_Work_Projects/ExampleProject/Saved/ForgeCoordination/LocalSpaceHttpReceiptClosePreEdit_20261007/test_native_http_workflow.py)
