> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Báo Cáo Kỹ Thuật: Build & Automated Test Execution (`set_niagara_emitter_local_space`)

**Mã tài liệu:** `FORGE-LOCALSPACE-VERIFICATION-20261007-FINAL`  
**Dự án mục tiêu:** `D:/01_Work_Projects/ExampleProject/ExampleProject.uproject`  
**Engine mục tiêu:** Unreal Engine 5.8.3 CL 58210709 (`C:/Program Files/Epic Games/UE_5.8`)  
**Target:** `ExampleProjectEditor Win64 Development`  
**Trạng thái kiểm thử:** **BUILD SUCCEEDED; 4 OF 4 AUTOMATION TESTS PASSED (100% CLEAN RUN)**  

---

## 1. Lịch Sử Biên Dịch (Build History & Diagnosed Fixes)

### 1.1. Lần Build 1 (Thất bại do thiếu `#include`):
- **Command:** `"C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" ExampleProjectEditor Win64 Development -Project="D:/01_Work_Projects/ExampleProject/ExampleProject.uproject" -WaitMutex -NoHotReload`
- **File log:** [`Saved/Logs/ForgeLocalSpaceBuild_20261007.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/ForgeLocalSpaceBuild_20261007.log)
- **Exit Code:** `6` sau `33.96 s`.
- **Lỗi:** `error C2027: use of undefined type 'UNiagaraScriptSourceBase'` và `error C2039: 'MarkNotSynchronized'` tại dòng 2529 & 2558 của `VFXForgeNiagaraToolset.cpp`.
- **Chẩn đoán:** `UNiagaraScriptSourceBase` chỉ được forward-declare qua header trung gian; việc gọi `GraphSource->MarkNotSynchronized(...)` yêu cầu include trực tiếp `NiagaraScriptSourceBase.h`.

### 1.2. Sửa lỗi Include (Snapshot & 1-line Include):
- Snapshot tệp trước sửa đổi tại: [`Saved/ForgeCoordination/LocalSpaceCandidatePreIncludeFix_20261007/VFXForgeNiagaraToolset.cpp`](file:///D:/01_Work_Projects/ExampleProject/Saved/ForgeCoordination/LocalSpaceCandidatePreIncludeFix_20261007/VFXForgeNiagaraToolset.cpp).
- Bổ sung duy nhất 1 dòng `#include "NiagaraScriptSourceBase.h"` vào phần include riêng tư của [`Plugins/VFXForge/Source/VFXForge/Private/VFXForgeNiagaraToolset.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeNiagaraToolset.cpp#L35). Không sửa bất kỳ logic, header công khai hay tệp `Build.cs` nào.

### 1.3. Lần Build 2 (Thành công sau Include fix):
- **File log:** [`Saved/Logs/ForgeLocalSpaceIncludeFix_20261007_20261007_082839.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/ForgeLocalSpaceIncludeFix_20261007_20261007_082839.log)
- **Exit Code:** `0` (`Result: Succeeded`) sau `20.88 s`.

### 1.4. Lần Build 3 (Rebuild sau hiệu chỉnh Test Schema/Alias):
- **Command:** `"C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" ExampleProjectEditor Win64 Development -Project="D:/01_Work_Projects/ExampleProject/ExampleProject.uproject" -WaitMutex -NoHotReload`
- **File log:** [`Saved/Logs/ForgeLocalSpaceSchemaBuild_20261007_20261007_084209.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/ForgeLocalSpaceSchemaBuild_20261007_20261007_084209.log)
- **Exit Code:** `0` (`Result: Succeeded`) sau `11.19 s`.
- **Chi tiết actions:**
  * `[1/4] Compile [x64] VFXForgeNiagaraEmitterSimulationTests.cpp`
  * `[2/4] Link [x64] UnrealEditor-VFXForge.lib`
  * `[3/4] Link [x64] UnrealEditor-VFXForge.dll`
  * `[4/4] WriteMetadata ExampleProjectEditor.target`

---

## 2. Thẩm Định Tính Toàn Vẹn Asset (Pre/Post Asset Audit)

Toàn bộ 5 asset được bảo vệ khớp 100% mã băm SHA-256 trước và sau chu kỳ build/test:
- `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`:  
  `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B`
- `Content/VFXTest/Maps/L_VFX.umap`:  
  `FA8F087CE68FB817E397D082EA59E1F9EE25173EEAB438EAA6178F29CBD93B07` (Khớp tuyệt đối baseline hiện tại của user)
- `Content/VFXTest/VFX/NS_MagneticCore.uasset`:  
  `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18`
- `Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`:  
  `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595`
- `Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`:  
  `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE`

**Thư mục Content:** Giữ nguyên chính xác **4667 files**. Không có asset Content nào bị tạo mới, thất thoát hoặc lưu đè.

---

## 3. Bằng Chứng & Kết Quả Chạy 4 Test Commandlet Độc Lập

Toàn bộ 4 test được chạy tuần tự trên tiến trình `UnrealEditor-Cmd.exe` cô lập với cấu hình:  
`-Unattended -NoSplash -NoSound -d3d12 -RenderOffScreen /Engine/Maps/Entry -TestExit="Automation Test Queue Empty"`  
(Thiết bị RHI: `NVIDIA GeForce RTX 3070`, `D3D12_SM6`, Windows 11).

| Automation Test Name | Selector | Exit Code | Test State | Succeeded | Failed | Warnings | Errors | Duration |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **Stage A: LocalSpaceRefusal** | `VFXForge.Niagara.EmitterLocalSpaceRefusal` | `0` | **Success** | 1 (w/warn) | 0 | 2* | 0 | 0.0076 s |
| **Stage B: LocalSpaceExecution** | `VFXForge.Niagara.EmitterLocalSpaceExecution` | `0` | **Success** | 1 | 0 | 0 | 0 | 2.12 s |
| **Stage C1: SimulationRefusal** | `VFXForge.Niagara.EmitterSimulationRefusal` | `0` | **Success** | 1 | 0 | 0 | 0 | 0.59 s |
| **Stage C2: SimulationConfig** | `VFXForge.Niagara.EmitterSimulationConfig` | `0` | **Success** | 1 | 0 | 0 | 0 | 2.14 s |

*\*2 cảnh báo trong Stage A là log UObject dự kiến khi truy vấn các asset không tồn tại (`DoesNotExist` và `DoesNotExistAlias`).*

---

### 3.1. Stage A: `VFXForge.Niagara.EmitterLocalSpaceRefusal` -> **PASSED**
- **Log:** [`Saved/Logs/LocalSpaceRefusal_20261007_20261007_084236.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/LocalSpaceRefusal_20261007_20261007_084236.log)
- **Export Report:** [`Saved/Automation/Reports/LocalSpaceRefusal_20261007_20261007_084236/index.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/Reports/LocalSpaceRefusal_20261007_20261007_084236/index.json)
- **Thời lượng Commandlet:** `28.39 s` | **Thời lượng Test:** `0.0076 s`
- **Kết quả:** `succeededWithWarnings: 1`, `failed: 0`, `errors: 0`.
- **Nội dung kiểm chứng:**
  1. Khai báo thuộc tính Schema: `asset_path`, `system_path`, `emitter_name` là kiểu `string`; `local_space`, `save_asset` là kiểu `boolean`.
  2. Mảng `required` của Schema: `asset_path` và `system_path` được loại bỏ hợp lệ do cơ chế hỗ trợ alias của `NSchema`; `emitter_name` và `local_space` nằm trong `required`; `save_asset` không bắt buộc.
  3. Dispatch qua Registry công khai từ chối khi thiếu cả 2 đường dẫn (`INVALID_ARGUMENT`).
  4. Dispatch qua Registry từ chối khi truyền cả 2 đường dẫn xung đột (`INVALID_ARGUMENT`).
  5. Dispatch qua Registry với đường dẫn chính tắc không tồn tại trả về `ASSET_NOT_FOUND`.
  6. Dispatch qua Registry chỉ dùng alias `system_path` không tồn tại được chuẩn hóa chính xác và trả về `ASSET_NOT_FOUND`.
  7. Từ chối chặt chẽ các kiểu dữ liệu không hợp lệ: `local_space` null, numeric, string; `save_asset` numeric; đường dẫn không thuộc project (`TARGET_NOT_PROJECT_ASSET`).

### 3.2. Stage B: `VFXForge.Niagara.EmitterLocalSpaceExecution` (CORE WRITER LIFECYCLE) -> **PASSED (100%)**
- **Log:** [`Saved/Logs/LocalSpaceExecution_20261007_20261007_084322.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/LocalSpaceExecution_20261007_20261007_084322.log)
- **Export Report:** [`Saved/Automation/Reports/LocalSpaceExecution_20261007_20261007_084322/index.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/Reports/LocalSpaceExecution_20261007_20261007_084322/index.json)
- **Thời lượng Commandlet:** `30.16 s` | **Thời lượng Test:** `2.12 s`
- **Kết quả:** `succeeded: 1`, `failed: 0`, `errors: 0`, `warnings: 0`.
- **Các tiêu chí đã thẩm định thực tế trên Runtime:**
  1. Thẩm định baseline sẵn sàng của fixture qua `EnsureFullyLoaded()` và `IsReadyToRun()`.
  2. Từ chối Stateless mode qua `SetEmitterMode(*System, ENiagaraEmitterMode::Stateless)` với mã `STATELESS_EMITTER_UNSUPPORTED`.
  3. Khôi phục về `Standard` giữ lại con trỏ `StatelessEmitter != nullptr` được công cụ chấp nhận với no-op thành công.
  4. Tái xác nhận baseline module input `SpawnRate = 17.5` sau khôi phục mode.
  5. Từ chối `NO_OP_SAVE_REFUSED` khi `local_space` không đổi và `save_asset=true`.
  6. Chấp nhận no-op sạch khi `local_space` không đổi và `save_asset=false` (không compile, không dirty, không transaction).
  7. Bảo toàn trạng thái pre-existing dirty của package khi gọi no-op.
  8. Thực thi chuyển đổi `false -> true` thành công: `bLocalSpace = true`, `compile_healthy = true`.
  9. Bảo toàn 100%: `SimTarget = CPUSim`, `CalculateBoundsMode`, `FixedBounds`, System bounds (`bFixedBounds`, `Min`, `Max`), danh tính renderer ổn định `Class::Name`, và parent asset (`NE_LocalSpace`) local space bool + package dirty state.
  10. Thực thi chuyển đổi roundtrip `true -> false` thành công, phục hồi mọi giá trị ban đầu và đối soát qua inspection công khai.

### 3.3. Stage C1: `VFXForge.Niagara.EmitterSimulationRefusal` (REGRESSION) -> **PASSED**
- **Log:** [`Saved/Logs/SimulationRefusal_20261007_20261007_084403.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/SimulationRefusal_20261007_20261007_084403.log)
- **Export Report:** [`Saved/Automation/Reports/SimulationRefusal_20261007_20261007_084403/index.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/Reports/SimulationRefusal_20261007_20261007_084403/index.json)
- **Thời lượng Commandlet:** `28.80 s` | **Thời lượng Test:** `0.59 s`
- **Kết quả:** `succeeded: 1`, `failed: 0`, `errors: 0`, `warnings: 0`.

### 3.4. Stage C2: `VFXForge.Niagara.EmitterSimulationConfig` (REGRESSION) -> **PASSED**
- **Log:** [`Saved/Logs/SimulationConfig_20261007_20261007_084443.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/SimulationConfig_20261007_20261007_084443.log)
- **Export Report:** [`Saved/Automation/Reports/SimulationConfig_20261007_20261007_084443/index.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/Reports/SimulationConfig_20261007_20261007_084443/index.json)
- **Thời lượng Commandlet:** `30.47 s` | **Thời lượng Test:** `2.14 s`
- **Kết quả:** `succeeded: 1`, `failed: 0`, `errors: 0`, `warnings: 0`.

---

## 4. Tình Trạng Rủi Ro Tồn Đọng (Residual Risks)

1. **GPU Simulation Execution:** Bộ test writer hiện tại tập trung vào CPU sim fixtures theo đúng phạm vi được giao; GPU compute simulation chưa được sweep qua bộ test này.
2. **Thực thi ghi đĩa (`save_asset=true`):** Các ca kiểm thử hiện tại sử dụng `save_asset=false` unsaved fixtures để bảo vệ disk content; tính năng ghi đĩa thực tế của `SavePackages` chưa được test ghi đè file thật trên Content.
3. **Trì hoãn kiểm thử Synthetic Outer:** Các ca `AMBIGUOUS_EMITTER` và `PARENT_ASSET_PROTECTED` được ghi chú trì hoãn minh bạch trong code test để tránh memory hack không an toàn.

---

## 5. Tài Liệu Liên Quan
- Báo cáo phản ứng động học hạt CPU (Non-Circularity & Translation Response): [`Plugins/VFXForge/Docs/NiagaraLocalSpaceResponseVerification.md`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraLocalSpaceResponseVerification.md)
- Báo cáo kiểm chứng giao tiếp HTTP Bridge & Negative Probes: [`Plugins/VFXForge/Docs/NiagaraLocalSpaceHttpVerification.md`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraLocalSpaceHttpVerification.md)


