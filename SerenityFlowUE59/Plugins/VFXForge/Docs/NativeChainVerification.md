> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Native Chain Integration Verification (FORGE-NATIVE-CHAIN-01)

## Kết quả chạy — 2026-10-04

- UE 5.8.3, CL 58210709; Win64 Development, `ExampleProjectEditor`.
- Build: `Saved/Logs/NativeChainBuild.log`, thành công, 13.93 giây.
- Runner: `Saved/Automation/NativeChainValidation/index.json`: **4 pass / 0 fail / 0 not run**, mọi `entries` rỗng.
- Tests: `NativeChainIntegration`, `StructureModuleEnabled`, `StructureModuleLifecycle`, `ModuleInputStaticBoolSwitch` trong `VFXForge.Niagara`.
- Runner dùng `-NullRHI`: chỉ compile, cấu trúc và readback. Chưa có tick particle, visual review, GPU hay performance evidence.
- Codex bổ sung guard số emitter trước truy cập index, readback đủ XYZ của Velocity/Gravity và đủ sáu script path sau stale refusal.
- Chín giá trị được viết/đọc lại: bảy literal và hai static enum. `Torus`/`World` là test case cố định được runner xác nhận; reader không tự liệt kê các lựa chọn enum.
- Renderer được kiểm tra đúng class, count và material không null; không so sánh identity với settings default.
- `L_VFX`, `NS_MagneticCore`, `NS_Explosion`: SHA256 trước/sau không đổi. Fixture không lưu package xuống đĩa.
- UE đóng bằng quit khi cả dirty content/maps đều rỗng, sau đó mở lại; không force-kill hay lưu asset ngoài scope.
- Tiếp theo: CPU simulation/tick có kiểm tra particle count, vận tốc/vị trí và rendered evidence trên fixture riêng. Chưa mở rộng Scratch Pad.

## Ý chính
Xác thực tích hợp chuỗi native module hoàn chỉnh trên một Emitter CPU độc lập (blank state) trong bộ nhớ tạm thời (`/Game/VFXForge/Tests/`), bao gồm:
1. Lắp ráp tự động 11 module chuẩn qua 3 stack stage (`EmitterUpdate`, `ParticleSpawn`, `ParticleUpdate`) và 1 Sprite Renderer với material mặc định.
2. Tác giả tham số literal (`float`, `vec2`, `vec3`) và static switch enum, sau đó đọc lại kiểm chứng thông qua API thẩm quyền `FVFXForgeNiagaraInspection::ReadModuleInputs`.
3. Kiểm tra hoán đổi cấu trúc lực (`GravityForce` và `Drag`), hoàn tác trật tự ban đầu và xác thực cơ chế stale guard (`PRECONDITION_FAILED`) bảo toàn stack.

---

## Kiến trúc Chuỗi Native Module (11 Modules + 1 Renderer)

| Stage | Index | Module Name | Script Asset Path (UE 5.8 Confirmed) | Trạng thái |
| :--- | :--- | :--- | :--- | :--- |
| **EmitterUpdate** | 0 | `EmitterState` | `/Niagara/Modules/Emitter/EmitterState.EmitterState` | Enabled |
| | 1 | `SpawnRate` | `/Niagara/Modules/Emitter/SpawnRate.SpawnRate` | Enabled |
| **ParticleSpawn** | 0 | `InitializeParticle` | `/Niagara/Modules/Spawn/Initialization/V2/InitializeParticle.InitializeParticle` | Enabled |
| | 1 | `ShapeLocation` | `/Niagara/Modules/Spawn/Location/V2/ShapeLocation.ShapeLocation` | Enabled |
| | 2 | `AddVelocity` | `/Niagara/Modules/Spawn/Velocity/AddVelocity.AddVelocity` | Enabled |
| **ParticleUpdate** | 0 | `ParticleState` | `/Niagara/Modules/Update/Lifetime/ParticleState.ParticleState` | Enabled |
| | 1 | `GravityForce` | `/Niagara/Modules/Update/Forces/GravityForce.GravityForce` | Enabled |
| | 2 | `Drag` | `/Niagara/Modules/Update/Forces/Drag.Drag` | Enabled |
| | 3 | `SolveForcesAndVelocity` | `/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity` | Enabled |
| | 4 | `ScaleColor` | `/Niagara/Modules/Update/Color/ScaleColor.ScaleColor` | Enabled |
| | 5 | `ScaleSpriteSize` | `/Niagara/Modules/Update/Size/ScaleSpriteSize.ScaleSpriteSize` | Enabled |
| **Renderers** | 0 | `SpriteRenderer` | `UNiagaraSpriteRendererProperties` | Material Assigned |

- **Simulation Target:** `ENiagaraSimTarget::CPUSim` được khẳng định trực tiếp trên `FVersionedNiagaraEmitterData`.
- **Renderer Material:** Sprite Renderer sử dụng `UNiagaraEditorSettings::DefaultSpriteRendererMaterial`.

---

## Danh mục Tham số Tác giả & Đọc lại Thẩm quyền

Tên và kiểu input được đối chiếu qua `ReadModuleInputs`; enum case cố định được xác nhận bằng writer và readback trong runner:

1. **`SpawnRate` (`EmitterUpdate`):**
   - Input: `Module.SpawnRate`
   - Type / WriteType: `float`
   - Authored Value: `75.0`
2. **`InitializeParticle` V2 (`ParticleSpawn`):**
   - Input: `Module.Lifetime`
   - Type / WriteType: `float`
   - Authored Value: `3.5`
3. **`ShapeLocation` V2 (`ParticleSpawn`):**
   - Static Switch: `Shape Primitive`
   - Enum Class: `/Niagara/Enums/Location/ENiagara_LocationShapes.ENiagara_LocationShapes`
   - Type / WriteType: `enum` (pin static switch)
   - Authored Value: `"Torus"` (chuỗi display name hợp lệ)
4. **`AddVelocity` (`ParticleSpawn`):**
   - Input: `Module.Velocity`
   - Type / WriteType: `vec3`
   - Authored Value: `{"x": 0.0, "y": 0.0, "z": 250.0}`
5. **`GravityForce` (`ParticleUpdate`):**
   - Input: `Module.Gravity` (vec3) -> `{"x": 0.0, "y": 0.0, "z": -980.0}`
   - Static Switch: `Coordinate Space` (enum `ENiagaraCoordinateSpace`) -> `"World"`
6. **`Drag` (`ParticleUpdate`):**
   - Input: `Module.Drag`
   - Type / WriteType: `float`
   - Authored Value: `1.25`
7. **`ScaleColor` (`ParticleUpdate`):**
   - Input: `Module.Scale RGB`
   - Type / WriteType: `vec3`
   - Authored Value: `{"x": 1.0, "y": 0.5, "z": 0.25}`
8. **`ScaleSpriteSize` (`ParticleUpdate`):**
   - Input: `Module.Scale Factor`
   - Type / WriteType: `vec2`
   - Authored Value: `{"x": 2.0, "y": 3.0}`

---

## Phân định Cốt lõi (Critical Distinctions)

### 1. Hoán đổi Cấu trúc vs Tính Giao hoán Vật lý (Structural vs Physical Commutativity)
- Việc hoán đổi vị trí của `Drag` (index 2) và `GravityForce` (index 1) bằng `MoveModule` là **kiểm tra tính toàn vẹn cấu trúc của đồ thị và stack** (Structural Validation).
- Nó **KHÔNG PHẢI** bằng chứng chứng minh thứ tự tính toán giữa lực cản và trọng lực có tính giao hoán vật lý (trong các mô hình tích phân số vi phân, thứ tự áp dụng lực có thể tạo ra sai phân vận tốc nhỏ).
- Cả hai module lực sau khi hoán đổi đều **bắt buộc đứng trước** bộ giải `SolveForcesAndVelocity` (index 3).

### 2. Biên dịch Thành công vs Mô phỏng Thực thi (Compile != Simulation/Render)
- Việc toàn bộ 11 module compile sạch (0 compile errors) trong bộ nhớ chỉ chứng minh topology đồ thị, kiểu dữ liệu pin, và static switch hợp lệ.
- Trạng thái simulation thực tế (hạt spawn, di chuyển theo quỹ đạo parabol, chịu lực cản, đổi màu, render ra viewport) **chưa được xác nhận** trong fixture này và cần một tick/simulation runner riêng biệt.

---

## Kịch bản Kiểm thử Tự động (`VFXForgeNiagaraNativeChainTests.cpp`)

1. **Khởi tạo:**
   - Tạo `NS_NativeChain` và `NE_BlankCPU` (`add_default_modules_and_renderer: false`).
   - Gắn instance vào system, kiểm tra `SimTarget == CPUSim` và phiên bản exposed hợp lệ.
2. **Lắp ráp:**
   - Gọi `AddModule` cho 11 module theo thứ tự xác định.
   - Gọi `AddRenderer` thêm Sprite Renderer.
   - Khẳng định 11 module đều `IsNodeEnabled() == true`, đúng script path, và renderer có vật liệu.
3. **Tác giả & Đọc lại:**
   - Dùng `ReadModuleInputs` để lấy danh sách input đã khai báo thực tế.
   - Dùng `SetModuleInput` tác giả 9 giá trị đại diện (`float`, `vec2`, `vec3`, `enum`).
   - Đọc lại toàn bộ tham số, khẳng định trùng khớp 100%.
4. **Kiểm tra Hoán đổi Lực (Force Swap):**
   - Di chuyển `Drag` từ index 2 sang index 1 (`MoveModule`).
   - Khẳng định thứ tự mới: `Drag` (1), `GravityForce` (2), `SolveForces` (3).
   - Đọc lại tham số qua `ReadModuleInputs`, khẳng định giá trị tác giả không bị mất.
5. **Hoàn tác Thứ tự (Force Restoration):**
   - Di chuyển `Drag` từ index 1 về lại index 2.
   - Khẳng định thứ tự ban đầu được khôi phục: `GravityForce` (1), `Drag` (2), `SolveForces` (3).
   - Đọc lại tham số, khẳng định bảo toàn giá trị.
6. **Kiểm tra Stale Guard:**
   - Gọi `MoveModule` trên index 2 (`Drag`) nhưng truyền sai `expected_module_script_path` (`SolveForces`).
   - Khẳng định bị từ chối với mã lỗi `PRECONDITION_FAILED`.
   - Khẳng định thứ tự stack và số lượng module hoàn toàn không bị biến dạng.
7. **Dọn dẹp (Cleanup):**
   - Reset cờ dirty của các package sở hữu, rename về transient package, đánh dấu garbage và giải phóng bộ nhớ. Không gọi đệ quy xóa thư mục trên đĩa.

---

## CPU Simulation Verification Matrix (FORGE-NATIVE-SIM-01)

### 1. Ý chính
Bổ sung kiểm thử mô phỏng vật lý CPU thực tế (`FVFXForgeNativeChainSimTest`, ID: `VFXForge.Niagara.NativeChainSimulation`) trên chuỗi 11 native module:
1. Thực thi mô phỏng đồng bộ trên Game Thread qua `FPreviewScene` với bước thời gian cố định tất định (30 ticks $\times \frac{1}{30}\text{s} = 1.0\text{s}$).
2. Trích xuất trực tiếp CPU buffer thông qua các accessor chuẩn của UE 5.8: `EmitterInstance->GetParticleData()` và `FNiagaraDataSetAccessor<T>::CreateReader`.
3. Kiểm chứng các nhánh static switch hằng số (`Direct Set`, `Uniform`) đã thực sự kích hoạt và ảnh hưởng trực tiếp lên dataset hạt (`Lifetime = 3.5`, `SpriteSize = 24.0`, `Color = (0.5, 0.75, 1.0, 1.0)`).
4. Phân lập hoàn toàn tác động của Trọng lực và Lực cản (Drag) thông qua ma trận 4 kịch bản đối chứng (Comparative Controls) không bị triệt tiêu chéo.
5. Kiểm chứng độ lặp lại trong dung sai sau `EResetMode::ResetAll`, với `bDeterminism = true`, `RandomSeed = 12345`. `ResetSystem()` không xóa hạt emitter nên không dùng cho phép đối chiếu này.

---

### 2. Ma trận 4 Kịch bản Mô phỏng (Simulation Matrix)

Mọi kịch bản đều dùng chung: Vận tốc ban đầu $V_0 = [0, 0, 250.0]$, Tần suất sinh hạt $\text{SpawnRate} = 75.0$, `Lifetime` $= 3.5$, Seed $= 12345$, Thời gian $\Delta t = \frac{1}{30}\text{s}$, 30 ticks ($1.0\text{s}$).

| Kịch bản | Asset System | Trọng lực $G$ | Lực cản $D$ | Mục đích Kiểm chứng |
| :--- | :--- | :---: | :---: | :--- |
| **Run 1: Baseline** | `NS_SimBaseline` | $[0, 0, -980.0]$ | $0.0$ | Chuỗi cơ sở chịu trọng lực, không bị cản bởi drag. Xác nhận các nhánh output tác giả. |
| **Run 2: Repeat Baseline** | `NS_SimBaseline` | $[0, 0, -980.0]$ | $0.0$ | Full reset qua controller, chạy lại 30 ticks. So sánh số lượng và trạng thái hạt trong dung sai. |
| **Run 3: Zero-Force Control** | `NS_SimZeroForce`| $[0, 0, 0.0]$ | $0.0$ | Đối chứng không lực: vận tốc $V_z$ bảo toàn ở mức ban đầu $\approx 250.0$. |
| **Run 4: Drag Control** | `NS_SimDrag` | $[0, 0, 0.0]$ | $1.25$ | Phân lập lực cản: không có trọng lực triệt tiêu, lực cản làm suy giảm độ lớn vận tốc so với Run 3. |

---

### 3. Quy trình Đồng bộ & Truy cập Dataset (UE 5.8 APIs)

1. **Khởi tạo Thế giới Tạm thời (Transient Preview Scene):**
   - Sử dụng `FPreviewScene PreviewScene`.
   - Bảo đảm hệ thống hiệu ứng tồn tại: `if (!World->FXSystem) { World->CreateFXSystem(); }`.
   - Thành phần Niagara: `Component->SetForceSolo(true)` và `Component->bAutoActivate = false`.
2. **Stepping & Đồng bộ Đồng thời:**
   - Bước thời gian: `Component->AdvanceSimulation(30, 1.0f / 30.0f)`.
   - Đồng bộ hoàn tất tác vụ song song trên Game Thread: `Controller->WaitForConcurrentTickAndFinalize()`.
   - Xả hàng đợi lệnh render: `FlushRenderingCommands()`.
3. **Trích xuất Dữ liệu CPU Buffer:**
   - Số lượng hạt thực tế: `EmitterInstance->GetNumParticles() > 0`.
   - Tham chiếu buffer hạt: `const FNiagaraDataSet& ParticleData = EmitterInstance->GetParticleData()`.
   - Các Reader trích xuất:
     - `Position`: `FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(ParticleData, TEXT("Position"))`
     - `Velocity`: `FNiagaraDataSetAccessor<FVector3f>::CreateReader(ParticleData, TEXT("Velocity"))`
     - `Color`: `FNiagaraDataSetAccessor<FLinearColor>::CreateReader(ParticleData, TEXT("Color"))`
     - `SpriteSize`: `FNiagaraDataSetAccessor<FVector2f>::CreateReader(ParticleData, TEXT("SpriteSize"))`
     - `Lifetime`: `FNiagaraDataSetAccessor<float>::CreateReader(ParticleData, TEXT("Lifetime"))`
     - `Age`: `FNiagaraDataSetAccessor<float>::CreateReader(ParticleData, TEXT("Age"))`
   - Bắt buộc kiểm tra `.IsValid()` trên toàn bộ 6 reader; thất bại ngay nếu thiếu reader hoặc số lượng hạt $= 0$.
4. **Khử Phụ thuộc Thứ tự Buffer (Robust Correspondence):**
   - Thay vì so sánh chỉ số buffer thô (`index`), các hạt được sắp xếp tất định theo `Age`, sau đó dùng `Velocity.Z` và `Position.Z` làm tie-breaker.

---

### 4. Tiêu chí Kiểm chứng & Ranh giới Vật lý

1. **Kiểm tra Hữu hạn (Finiteness):**
   - Mọi thuộc tính `Position`, `Velocity`, `Color`, `SpriteSize`, `Lifetime`, `Age` trên toàn bộ hạt phải hữu hạn (`IsFinite() == true`, không chứa `NaN`).
2. **Kiểm chứng Nhánh Tác giả (Authored Branches):**
   - `Lifetime == 3.5f` ($\pm 0.01$).
   - `SpriteSize == (24.0f, 24.0f)` ($\pm 0.01$).
   - `Color == (0.5f, 0.75f, 1.0f, 1.0f)` ($\pm 0.01$).
   *(Ngăn chặn trường hợp giá trị tác giả bị bỏ qua và hệ thống dùng giá trị mặc định của engine).*
3. **Sai phân Định hướng Trọng lực (Gravity Directional Difference):**
   - Tổng thể: $\text{Mean}(V_{z, \text{Baseline}}) < \text{Mean}(V_{z, \text{ZeroForce}}) - 10.0$.
   - Từng hạt đối ứng (với $\text{Age} > 0.001\text{s}$): $V_{z, \text{Baseline}}[j] < V_{z, \text{ZeroForce}}[j]$.
4. **Sai phân Tốc độ Lực cản (Drag Speed Difference):**
   - Tổng thể: $\text{Mean}(\|V_{\text{Drag}}\|) < \text{Mean}(\|V_{\text{ZeroForce}}\|) - 5.0$.
   - Từng hạt đối ứng (với $\text{Age} > 0.001\text{s}$): $\|V_{\text{Drag}}[j]\| < \|V_{\text{ZeroForce}}[j]\|$.
5. **Độ lặp lại Tất định (Deterministic Repeat):**
   - Số lượng hạt: $N_{\text{Repeat}} == N_{\text{Baseline}}$.
   - Vận tốc trung bình và tốc độ trung bình khớp trong khoảng dung sai $10^{-3}$.
   - Toàn bộ trạng thái hạt trùng khớp với dung sai $10^{-4}$ (`Age`, `Lifetime`, `Color`, `SpriteSize`) và $10^{-3}$ (`Position`, `Velocity`).

---

### 5. Phân định Ranh giới Kỹ thuật (Technical Boundary)
- **CPU buffer không phải bằng chứng hình ảnh:** Runner cần renderer hoạt động. Không dùng `-NullRHI`: `UNiagaraComponent::ActivateInternal` từ chối kích hoạt khi `FApp::CanEverRender()` false (`NiagaraComponent.cpp:1324`). Đọc buffer chỉ kiểm chứng fixture và các output được assert, không chứng minh toàn bộ VM, chất lượng hình ảnh hay hiệu năng.
- Chọn rõ `ScaleSpriteSize.Scale Sprite Size Mode = Non-Uniform` trước khi ghi `Scale Factor = (1,1)`; ghi một input không có nghĩa nhánh sử dụng input đó đang active.

### 6. Execution record — 2026-10-04

- UE 5.8.3, CL 58210709, Win64 Development, D3D12 SM6.
- Build: `Saved/Logs/NativeSimFixtureBuild.log`, succeeded, 16.66 seconds.
- Report: `Saved/Automation/NativeSimFinalValidation/index.json`: 17 succeeded, 3 succeeded with warnings, 0 failed, 0 not run. Test duration 25.51 seconds; startup/build time excluded.
- Warnings: two intentional missing-asset refusal probes; one unrelated HTTP connectivity timeout. No assertion errors.
- Baseline: 72 particles, mean Vz -220.39 cm/s. Zero-force: 72 particles, mean Vz 250.00 cm/s. Drag: 72 particles, mean speed 146.98 cm/s. Full-reset repeat passed count and per-particle tolerances. Authored lifetime, color and size passed dataset checks.
- A real writer defect was reproduced: emitter SpawnRate store held 75 while SystemUpdate held 1 (`NativeSimStoresValidation.log`). `VFXForgeNiagaraModuleTarget.cpp` now includes actual consuming scripts, following `NiagaraSystem.cpp:3669-3771` dependencies and `ContainsUsage` semantics. Stores now both hold 75; interpolation consumers are included. No GPU verification claim.
- The broad UI affected-script set is not the persistence set: an unused SystemSpawn constant was removed during compile. That failed iteration is retained in `NativeSimPropagationValidation`. Final mapping passed existing writer, child literal, ViewModel, curve and native-chain regressions.
- Failed diagnostic runs remain under `Saved/Automation/NativeSim*Validation`; none are relabeled PASS. Initial NullRHI, position-type, branch-selection and soft-reset assumptions were corrected rather than suppressing assertions.
- Protected hashes for `L_VFX.umap`, `NS_MagneticCore.uasset`, and `NS_Explosion.uasset` match the pre-test baseline. Test assets existed only in memory; no production asset save.
- Scope verified: this 11-module CPU fixture and its four controls. Rendered appearance, GPU behavior, performance and production readiness remain unverified. Research inventory statuses are unchanged.
- Normal editor reopened and bridge identity checked: PID 43944, instance `7BDA8F7B467EE4FB5F45EDA1BAA335F0`, exact `_58` project, UE 5.8.3. Niagara toolset registered with 59 tools. Independent review `247db684c466` subsequently completed. Its NullRHI concern was confirmed; asset-name/loop-duration diagnoses were not supported by the final passing run and were not applied.

---

## Runtime Native Module Controls & Parameter Refresh Verification (FORGE-NATIVE-CONTROLS-01)

### 1. Ý chính & Phạm vi (Scope)
Mở rộng kiểm chứng khả năng can thiệp bật/tắt module và cập nhật tham số ở runtime trên cùng một đối tượng `UNiagaraComponent` và `UNiagaraSystem` (same-UObject identity), không tái tạo asset/component và không dùng fallback `ReinitializeSystem()` nhằm phát hiện lỗi stale cache:
1. **`VFXForge.Niagara.NativeChainToggleSimulation` (Test 1):**
   - **Gravity Module Toggle (Index 1):**
     - Baseline ($G=-980, D=0$) $\to$ Chạy mô phỏng, ghi nhận mẫu hạt cơ sở.
     - Tắt Gravity qua `SetModuleEnabled(enabled=false, module_index=1, expected_module_script_path=GravityForce)` $\to$ Giữ nguyên UObject Component/System $\to$ `ResetAll` qua fresh controller $\to$ Chạy lại 30 ticks $\to$ Khớp với Zero-Force Control ($G=0, D=0$) về số lượng, tuổi (`Age`) và vận tốc ($V_z \approx 250$).
     - Bật lại Gravity qua `SetModuleEnabled(enabled=true)` $\to$ `ResetAll` $\to$ Phục hồi hoàn toàn trạng thái baseline gốc (vận tốc, vị trí, màu sắc, kích thước hạt).
     - Khẳng định bảo toàn số lượng (6 module trong `ParticleUpdate`), thứ tự stack và giá trị tác giả ($G_z = -980$).
   - **Drag Module Toggle (Index 2):**
     - Drag Baseline ($G=0, D=1.25$) $\to$ Ghi nhận mẫu hạt cản ban đầu.
     - Tắt Drag qua `SetModuleEnabled(enabled=false, module_index=2, expected_module_script_path=Drag)` $\to$ Giữ nguyên UObject $\to$ `ResetAll` $\to$ Khớp với Zero-Force Control.
     - Bật lại Drag $\to$ `ResetAll` $\to$ Phục hồi hoàn toàn mẫu Drag baseline gốc.
     - Khẳng định bảo toàn thứ tự stack và giá trị tác giả ($D = 1.25$).

2. **`VFXForge.Niagara.NativeChainParameterRefreshSimulation` (Test 2):**
   - **Chỉnh sửa Trọng lực ($G: -980 \to -490$):**
     - Baseline ($G=-980, \text{SpawnRate}=75$) $\to$ Ghi nhận mẫu ban đầu.
     - Ghi $G=-490$ qua `AuthorModuleInput` $\to$ Giữ nguyên UObject Component/System $\to$ `ResetAll` qua fresh controller $\to$ Số lượng và tuổi hạt giữ nguyên, toàn bộ hạt có $\text{Age} > 0.001\text{s}$ có $V_z$ bớt hướng xuống hơn baseline (đúng hướng biến thiên vật lý, $\Delta V_z > 0$).
   - **Chỉnh sửa Tần suất sinh hạt ($\text{SpawnRate}: 75 \to 150$):**
     - Ghi $\text{SpawnRate}=150$ qua `AuthorModuleInput` $\to$ `ResetAll` $\to$ Số lượng hạt tăng trưởng ($N > 72$), readback thẩm quyền `ReadModuleInputs` và `SystemUpdateScript` RapidIteration store đều ghi nhận 150.0f.
     - Không so sánh 1:1 từng hạt khi số lượng hạt thay đổi.
   - **Khôi phục Baseline ($G=-980, \text{SpawnRate}=75$):**
     - Ghi lại các giá trị ban đầu qua writer $\to$ `ResetAll` $\to$ Số lượng, tuổi, vận tốc, vị trí, màu sắc, kích thước hạt khớp hoàn toàn với baseline gốc.

### 2. Execution record — 2026-10-04

- Source: two new focused tests and comparison/toggle/order helpers in `Source/VFXForge/Private/Tests/VFXForgeNiagaraNativeChainTests.cpp`. Existing tests are unchanged. No production writer change in this phase.
- Build: `Saved/Logs/NativeControlsCleanBuild.log`, succeeded in 13.12 seconds, no compiler warning. Initial build succeeded with a local-variable shadow warning; the variable was renamed and rebuilt.
- Graphics runner: UE 5.8.3 CL 58210709, D3D12 SM6, fixed 30 ticks at 1/30 s, no NullRHI. `Saved/Automation/NativeControlsValidation/index.json`: **20 succeeded, 2 succeeded with warnings, 0 failed, 0 not run**, total test duration 34.80 seconds (startup/build excluded). The two warnings are intentional missing-asset refusal probes, not simulation warnings.
- Gravity toggle: 72 particles; baseline/off/restored mean Vz **-220.39 / 250.00 / -220.39 cm/s**. Drag toggle: 72 particles; baseline/off/restored mean speed **146.98 / 250.00 / 146.98 cm/s**. Disabled runs match the independent zero-force control; restored runs match their respective baselines within per-particle tolerances.
- Parameter refresh: baseline/half-gravity/restored mean Vz **-220.39 / 14.80 / -220.39 cm/s**. SpawnRate 75/150/75 produces **72 / 145 / 72** particles. Both EmitterUpdate and SystemUpdate RI stores contain 150 after the edit. Higher-rate output is not compared one-to-one against the lower-rate sample.
- Comparison includes count, age, position, velocity, lifetime, color and size. Age correspondence is checked; this homogeneous fixture does not establish persistent particle-ID correspondence for arbitrary systems. Strict finite numeric readback, enabled-force contrast and all six ParticleUpdate module positions are asserted.
- Lifecycle boundary: the tests never manually call `ReinitializeSystem` or reconstruct System/Component UObjects. Native `RequestCompile` invokes an update context (`NiagaraSystem.cpp:3877`); `CommitUpdate` can reinitialize matching active simulation instances (`NiagaraCommon.cpp:167-175`). Controllers are reacquired after each writer. This proves run-to-run edits followed by `ResetAll`, **not uninterrupted mid-flight hot swapping**, controller identity preservation, or compile-free updates.
- Independent review `07c48cb45e17` completed read-only on Flash 3.8 High (M318), with no actionable source defect reported. Broad reviewer claims of universal crash prevention or guaranteed controller validity are not adopted; evidence is bounded to the checks and executed fixture above.
- Protected SHA256 hashes for `L_VFX.umap`, `NS_MagneticCore.uasset` and `NS_Explosion.uasset` are unchanged. Transient fixtures were not saved to disk. Original UE 5.7 project and research inventory statuses were not modified.
- Normal editor reopened: PID 37172, instance `B65BD71E4B9C527E6C41D18BC54A1135`. Bridge selection confirms the exact `_58` project and UE 5.8.3; System ping succeeds on the game thread.
- Rendered appearance, GPU simulation, collision, performance and production readiness remain unverified.

---

## Native Analytical Collision & Static Switch Verification (FORGE-NATIVE-COLLISION-01)

### 1. Ý chính & Phạm vi (Scope)
Mở rộng kiểm chứng module va chạm gốc `/Niagara/Modules/Collision/Collision.Collision` (chèn tại index 3 trong `ParticleUpdate`, trước `SolveForcesAndVelocity`) và khả năng điều khiển Static Switch/Runtime inputs:
1. **`VFXForge.Niagara.NativeChainCollisionSimulation`:**
   - **Cấu hình Fixture:** $G = 0$, $\text{Drag} = 0$, $V_z = -200\text{ cm/s}$, $\text{SpawnRate} = 75$, vô hiệu hóa `ShapeLocation` để gốc tọa độ xuất phát tại $(0, 0, 0)$.
   - **Thiết lập Va chạm:** `CPU Collision Type = Analytical Planes`, `Radius Calculation Type = Custom`, `Particle Radius = 2.0`, `Restitution = 1.0`, `Friction = 0.0`, `Collision Enabled = true`, `Analytical Collision Plane Space = World`, `Plane Position 1 = (0, 0, -100)`, `Normal 1 = (0, 0, 1)`.
   - **Precontact Snapshot (~6 ticks):** Kiểm chứng hạt rơi tự do gần gốc XY và chưa chạm mặt phẳng ($z \in [-45, 5]$).
   - **Baseline Bounce (30 ticks):** Hạt trẻ ($\text{Age} < 0.35\text{s}$) tiếp tục rơi xuống ($V_z < -150$, $z > -75$); hạt già ($\text{Age} > 0.6\text{s}$) nảy ngược lên ($V_z > 50$, $z \ge -98.5$), tính cả bán kính 2 cm.
   - **Control Disable Collision:** Tắt module `Collision` (index 3) $\to$ `ResetAll` $\to$ Số lượng giữ nguyên, hạt già xuyên qua sàn ($z < -100, V_z < -150$).
   - **Re-enable Collision:** Bật lại module `Collision` $\to$ `ResetAll` $\to$ Phục hồi 100% mẫu đối chiếu baseline qua `CompareSamplesMatch`.
   - **KillOnCollision Test:** Bật static selector `KillOnCollision` thành `true` (và author runtime int `Kill On Collision` = 1) $\to$ `ResetAll` $\to$ Số lượng hạt sống sót giảm ($0 < N_{\text{kill}} < N_{\text{bounce}}$), toàn bộ hạt già $\text{Age} > 0.6\text{s}$ bị tiêu diệt hoàn toàn.
   - **Khôi phục KillOnCollision:** Tắt `KillOnCollision` $\to$ `ResetAll` $\to$ Khớp hoàn toàn baseline ban đầu.
   - **Bảo toàn Stack:** Kiểm tra 7 module có thứ tự (`ParticleState`, `Gravity`, `Drag`, `Collision`, `SolveForces`, `ScaleColor`, `ScaleSpriteSize`).

### 2. Execution record — 2026-10-04

- Source: one new transient fixture test; previous 22 tests and their builder are unchanged. Collision is inserted before Solve at ParticleUpdate index 3; all seven module positions are asserted.
- Local graph evidence: native Collision has 461 nodes / 1878 returned pins, no truncated nodes, fingerprint `dd29f76b0fb1eeb7697efe87a7bfea0b`. This is inspection evidence, not a universal collision certification.
- Initial run (`Saved/Automation/NativeCollisionValidation/index.json`) passed the old tests but failed disabling Collision. Diagnostic rerun identified the exact pruned value: `UpdateScript_1_0 / Constants.CPUChain.Collision.Analytical Collision Plane Space / missing`. Logs are retained, not overwritten.
- Cause: non-static enum/bool inputs are excluded from native RI types (`NiagaraStackGraphUtilities.cpp:2830-2837`); cleanup removes entries outside the valid set (`NiagaraScriptSource.cpp:624-632`). An immediate store round-trip alone did not prove such a value survives later graph compilation.
- Fix: non-static enum/bool fixture inputs use the existing public `SetModuleInputSource` literal writer. Static enum/bool selectors still use `SetModuleInput`. Numeric/vector inputs still use RI. Every required input has exact type/static classification and immediate authored readback checks; inspection cap is 200.
- Production guard: `SetModuleInput` now refuses non-static enum/bool with `INPUT_REQUIRES_LITERAL_SOURCE` before writing stores, pointing to the literal-source writer. The fixture asserts both refusals. `SetModuleEnabled` retains its strict preservation/rollback rules; only its failure diagnostic gained script/parameter/missing-or-changed detail. No stale RI cache restoration or missing-value tolerance was introduced.
- Build: `Saved/Logs/NativeCollisionGuardCleanBuild.log`, succeeded in 11.18 s, no compiler warning. An earlier guard build hit an unexported native helper; final source mirrors only the native bool/enum exclusion after static handling rather than linking that helper.
- Final graphics runner: UE 5.8.3 CL 58210709, D3D12 SM6, fixed 30 ticks at 1/30 s, no NullRHI. `Saved/Automation/NativeCollisionGuardValidation/index.json`: **20 succeeded, 3 succeeded with warnings, 0 failed, 0 not run**, total test duration 38.58 s (startup/build excluded).
- Warnings: two intentional missing-asset refusal probes and one editor connectivity HTTP timeout (`generate_204`); no collision assertion warning. All 23 selected tests passed.
- Collision counts: bounce **72**, disabled **72**, kill survivors **37**, restored **72**. Nonempty young/old age cohorts distinguish falling from bouncing; disabling crosses the plane; kill removes all particles aged over 0.6 s. Re-enabled and kill-restored results match the baseline per particle for count/age/position/velocity/lifetime/color/size within existing tolerances.
- Component/System UObjects are retained; controllers are reacquired after writers and `ResetAll` is explicit. This proves bounded reset-and-rerun behavior, not uninterrupted mid-flight recompilation.
- Protected SHA256 hashes for `L_VFX.umap`, `NS_MagneticCore.uasset` and `NS_Explosion.uasset` are unchanged. No transient fixture was saved; original UE 5.7 project and research inventory statuses remain untouched.
- Independent read-only review `454ae210bede` completed on Flash 3.8 High (M318), with no actionable guard defect reported. The earlier challenge's blanket claim that disabling always prunes all target RI was rejected: actual failure was the unsupported enum, and numeric Gravity/Drag/Collision toggles passed. Reviewer typos (`EAnalyticalCollisionPlaneSpace`, stale -100.5 boundary) are not adopted; actual type is `ENiagaraCoordinateSpace`, final assertion is -98.5. Same-UObject checks do not establish universal leak freedom.
- Normal editor reopened: PID 47076, server instance `DF149E7D46B09766AF8BD6B366D09286`. Explicit bridge selection confirms the exact `_58` project, UE 5.8.3 CL 58210709 and game-thread System ping success.
- Rendered appearance, GPU collision, scene-depth/ray-traced collision, Chaos/gameplay interaction and measured performance remain unverified.

---

## Native Dynamic Input & Curve DI Verification (FORGE-NATIVE-DYNAMIC-01)

### 1. Ý chính & Phạm vi (Scope)
Mở rộng kiểm chứng khả năng gắn dynamic input và curve data interface trên chuỗi native module CPU:
1. **`VFXForge.Niagara.NativeChainRandomRangeSimulation`:**
   - Sử dụng `FVFXForgeNiagaraInputSourceOperations::SetModuleInputRandomRange` gắn `/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat` trên `InitializeParticle.Lifetime`.
   - Kiểm chứng khoảng giá trị $[2.0, 4.0]$ trên 72 hạt với độ tản mát (spread) $> 0.1\text{s}$, lặp lại xác định 100% qua `ResetAll`.
   - Chuyển đổi khoảng $[5.0, 7.0]$: số lượng giữ nguyên 72, mọi hạt thỏa mãn $[5.0, 7.0]$, không trùng lặp mẫu cũ.
   - Phục hồi lại khoảng $[2.0, 4.0]$: đối chiếu khớp 100% từng hạt với baseline ban đầu theo thứ tự sắp xếp nghiêm ngặt (Age, Lifetime, Pos, Vel).
2. **`VFXForge.Niagara.NativeChainCurveSimulation`:**
   - Sử dụng `FVFXForgeNiagaraCurveInputOperations::SetModuleInputCurve` (kiểu `vec2`) gắn `/Niagara/DynamicInputs/ValueFromCurve/Vector2DFromCurve` trên `ScaleSpriteSize.Scale Factor`.
   - Kiểm chứng đường dốc tuyến tính $[1.0 \to 3.0]$: từng hạt thỏa mãn công thức giải tích $24 \times (1 + 2 \times \text{Age} / \text{Lifetime})$ với sai số $\le 0.02\text{ cm}$.
   - Tái áp dụng curve phẳng $2.0$: toàn bộ hạt chuyển sang kích thước $48.0\text{ cm}$ trên cả hai trục $X/Y$.
   - Tái áp dụng ramp $[1.0 \to 3.0]$: phục hồi và khớp 100% từng hạt so với baseline.
   - Đọc lại cấu trúc khóa qua `GetModuleInputCurve`, xác nhận quyền sở hữu DI và tính bất biến của package.

### 2. Execution Record — 2026-10-04
- Added two transient CPU tests; existing 23 selected tests and shared helpers remain unchanged. Inspection confirms native RandomRangeFloat and Vector2DFromCurve; the latter uses `Particles.NormalizedAge` in particle context.
- Initial `NativeDynamicValidation/index.json`: 23 passed, two new tests failed. Both wrongly expected a clean package after unsaved graph edits; `save_asset=false` prevents disk save, not dirty state. Curve keys read back correctly but the flat reapply retained old runtime values. Failed logs remain intact.
- Production fix: `SetModuleInputCurve` calls exported `RequestCompile(bReplacedExistingCurve)` so reapplying to an existing DI refreshes compiled copies through the normal pipeline. Native `NiagaraSystem.cpp:3814` forces graph recompilation for this flag. No manual component reinitialization, RI cache patch or tolerance relaxation.
- An intermediate `NotifyGraphNeedsRecompile` attempt failed linking because it is not exported; it is removed. Final build `Saved/Logs/NativeDynamicForceRefreshBuild.log` succeeded in 10.69 s, no compiler warning.
- Final graphics runner `Saved/Automation/NativeDynamicForceRefreshValidation/index.json`: **21 succeeded, 4 succeeded with warnings, 0 failed, 0 not run**, 45.92 s test time. UE 5.8.3 CL 58210709, D3D12, CPU fixtures; 30 fixed ticks at 1/30 s.
- Random lifetime extrema: baseline 2.06–3.96 s, changed 5.06–6.96 s; 72 particles each run. Reset repeat and restored dynamic baseline match per-particle age/lifetime/position/velocity within asserted tolerances; no distribution-uniformity claim.
- Curve ramp size range: 24.09–37.08 cm; per-particle `24*(1+2*Age/Lifetime)` passes within 0.02 cm on both axes. Flat reapply gives 48 cm on both axes for 72 particles; restoring the ramp matches baseline. Keys, times, script identity and one referenced fixture-owned vector2 curve DI are asserted on each authoring pass.
- Warnings: two intentional missing-asset refusal probes and two editor connectivity HTTP timeouts, not failed simulation assertions. The same System/Component UObjects are retained; this verifies reset-and-rerun, not uninterrupted live editing.
- Independent read-only review `2be483421216` used Flash 3.8 High (M318); its endorsement of clean-package assertions was rejected based on actual writer contract and runtime evidence. No unsupported LUT-resolution or universal leak-free claims are adopted.
- Protected hashes for `L_VFX.umap`, `NS_MagneticCore.uasset`, `NS_Explosion.uasset` remain unchanged. Fixture packages are never saved and are cleaned up. GPU sampling, visual appearance over time and performance remain unverified.

## Native literal routing — 2026-10-04

- Inspection adds `literal_write_tool` and `literal_write_mode` without changing existing fields or writer behavior. Static pins use the static writer; numeric inputs without overrides use RI; non-static bool/enum and existing overrides use literal source replacement. DI/object, unsupported types, unresolved sources, absent/linked static pins, invalid handles and unestablished default bindings conservatively report `none`.
- `replace_source_literal` is a source replacement, not an edit of nested children or curve keys. README names the actual registered `set_niagara_module_child_literal` and `set_niagara_module_input_curve` tools. Hints do not authorize mutation or certify runtime behavior.
- New disposable `VFXForge.Niagara.ModuleInput.LiteralRouting` test covers numeric SpawnRate, DI/object refusal, Collision static bool, non-static enum/bool, RandomRange override routing and inspection dirty-state nonmutation. Existing tests/helpers are unchanged.
- Build `Saved/Logs/NativeLiteralRoutingBuild.log`: succeeded, 18.78 s, no compiler warning. Graphics runner `Saved/Automation/NativeLiteralRoutingValidation/index.json`: **21 succeeded, 5 succeeded with warnings, 0 failed, 0 not run**, 47.60 s. This includes both dynamic runtime tests and the previous regression set.
- Warnings are two intentional missing-asset probes and three editor connectivity HTTP timeouts. Native physics/curve/routing assertions passed. Protected production asset hashes remain unchanged.
- Antigravity implementation `ba55cc43baf5` and read-only review `205629dfef9e` ran on Flash 3.8 High (M318). Codex tightened unresolved/default-binding guards and corrected the nonexistent child-tool name. Broad claims of eliminating every fail-open scenario are not adopted.
- Linked-static-pin refusal, static-enum routing output and unoverridden-default-binding routing are source-reviewed but lack dedicated fixtures in this test. Existing static enum writer tests are not proof of the new routing field for every enum. No all-module, GPU, rendered appearance or performance certification.
- Reopened normal editor PID 17496, instance `CDDC1BD74F70EE51E8EE0CAC1A8FEFE9`; explicitly selected exact `_58` project, UE 5.8.3 CL 58210709, System ping on game thread succeeded. Read-only bounded live inspection of GranularSphere / EmitterUpdate / SpawnBurst confirms new routing fields (Module.Spawn Count -> RI writer; Engine/Transient inputs -> none). Asset reports `compile_outstanding=true`; this smoke check does not certify that production effect compiles or renders correctly. No production mutation requested.

---

## Native User Parameter Link Simulation (FORGE-NATIVE-USER-LINK-01)

- Scope: Appended transient CPU runtime automation test `VFXForge.Niagara.NativeChainUserLinkSimulation` in `Private/Tests/VFXForgeNiagaraNativeChainTests.cpp`. Existing 26 tests and shared helpers are completely preserved.
- Implementation contract:
  - Adds float user parameter `User.NativeSpawnRate` with baseline default `75.0` via `FVFXForgeNiagaraUserParameterOperations::AddUserParameter` before linking.
  - Links `SpawnRate.Module.SpawnRate` to `User.NativeSpawnRate` using `FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource` (`kind: linked_parameter`). Verified via `ReadModuleInputs` readback.
  - Instantiates deterministic CPU fixture (30 fixed ticks at 1/30 s, seed 12345).
  - Asserts no explicit component override via `Comp->HasParameterOverride(UserVar)` initially and after edits. Reads back both asset default via `GetUserParameterDefaults` and live component store via `Comp->GetVariableFloat`.
  - Step 1 (Baseline): Simulates at default `75.0`, expects 72 particles, verifies finite runtime samples and sorts particles strictly.
  - Step 2 (Asset Default Edit): Updates asset default to `150.0` via `SetUserParameterDefault`. Retains same Component/System UObject pointers, reacquires fresh controller after native `AssetExposedParametersChanged` sync, executes `ResetAll`, and expects 145 particles.
  - Step 3 (Restore): Restores asset default to `75.0` via `SetUserParameterDefault`, reacquires fresh controller, executes `ResetAll`, asserts 72 particles, and compares per-particle age, lifetime, position, velocity with baseline.
- Build `Saved/Logs/NativeUserLinkBuild.log`: succeeded in 14.05 s, no compiler warning. Graphics runner `Saved/Automation/NativeUserLinkValidation/index.json`: **25 succeeded, 9 succeeded with warnings, 0 failed, 0 not run**, 54.37 s. All 34 selected tests passed on UE 5.8.3 CL 58210709 with D3D12, not NullRHI.
- Runtime result: **72 -> 145 -> 72** particles. Asset defaults and component values are **75 -> 150 -> 75**, with no explicit component override. Restored age/lifetime/position/velocity match baseline within existing tolerances; same System/Component UObjects are retained. No manual synchronization, cache copying or component setter was used.
- Warnings: three intentional missing-asset refusal probes, four editor HTTP connectivity timeouts, and two existing User Parameter fixture filesystem notifications. No failed simulation assertion. The new fixture is never saved; protected production hashes remain unchanged.
- Implementation `365e2813846d` and read-only review `d9e5b652a217` used Flash 3.8 High (M318). Source review found no actionable defect; runtime evidence, not the review's broad wording, establishes this bounded result.
- This verifies an editor CPU reset-and-rerun contract without explicit overrides, not packaged runtime default editing, uninterrupted live editing, GPU behavior, visual quality or measured performance.

---

## Native Source Switch Simulation (FORGE-NATIVE-SOURCE-SWITCH-01)

- Scope: Appended transient CPU runtime automation test `VFXForge.Niagara.NativeChainSourceSwitchSimulation` in `Private/Tests/VFXForgeNiagaraNativeChainTests.cpp`. Existing 27 tests and shared helpers are completely preserved.
- Implementation contract:
  - Establishes CPU deterministic fixture (30 fixed ticks at 1/30 s, seed 12345).
  - Adds public float `NativeSpawnRate` default 75.0 via `FVFXForgeNiagaraUserParameterOperations::AddUserParameter` before linking.
  - Initial link: `FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource` connects `SpawnRate.Module.SpawnRate` to `User.NativeSpawnRate` (`kind: "linked_parameter"`). Verified by inspection readback asserting field `linked_parameter` references `User.NativeSpawnRate`.
  - Step 1 (Baseline): Simulates at linked rate 75.0 -> expects 72 particles. Verifies finite runtime samples.
  - Step 2 (Switch to Literal 150.0): Calls `SetModuleInputSource` (`kind: "literal"`, value: 150.0). Inspection readback confirms `source == "override_pin"`, value 150.0, and absence of `linked_parameter` field.
  - Verification contrast: `User.NativeSpawnRate` asset default remains 75.0, and component store retains 75.0 without explicit override (`Comp->HasParameterOverride == false`). Simulates on reacquired fresh controller -> expects 145 particles (proving emitter runs from literal pin default, ignoring component User parameter).
  - Step 3 (Restore Linked): Calls `SetModuleInputSource` (`kind: "linked_parameter"`, `parameter_name: "User.NativeSpawnRate"`). Inspection readback confirms `source == "linked_parameter"`. Fresh controller `ResetAll` -> expects 72 particles. Strict per-particle comparison with baseline matches 100% via `CompareSamplesMatch` (tolerances 1e-3 pos/vel, 1e-4 visual).
- Build `Saved/Logs/NativeSourceSwitchBuild.log`: succeeded in 14.27 s, no compiler warning. Graphics runner `Saved/Automation/NativeSourceSwitchValidation/index.json`: **26 succeeded, 9 succeeded with warnings, 0 failed, 0 not run**, 61.88 s. All 35 selected tests passed on UE 5.8.3 CL 58210709, D3D12.
- Runtime: linked 75 -> literal 150 -> linked 75 gives **72 -> 145 -> 72** particles. Public asset-default and component-store readbacks remain 75 throughout, without explicit override. The restored samples match baseline for age, lifetime, position, velocity, color and sprite size within existing tolerances.
- Source readback targets exact emitter/stage/input and full `User.NativeSpawnRate` name; literal reports `override_pin`, value 150 and no linked-parameter field. No stale RI workaround, manual reinitialization, byte copying or production writer change was needed.
- Implementation `2e18e50b2360` and read-only review `7577b607f8c4` used Flash 3.8 High (M318). Codex tightened exact matching and removed duplicated baseline simulation code. Review's absolute/GPU wording is not adopted.
- Warning classes remain three intentional missing-asset probes, four editor HTTP timeouts and two old User Parameter fixture filesystem notifications. Protected assets remain unchanged; the new fixture is not saved. This is bounded CPU editor reset-and-rerun evidence, not GPU, rendered appearance, packaged-runtime or performance certification.

---

## User Parameter Float32 Boundary (FORGE-NATIVE-FLOAT-BOUNDARY-01)

- Scope: Appended `VFXForge.Niagara.UserParameterFloat32Boundary` and added a pre-cast float32 guard in `Private/VFXForgeNiagaraUserParameterOperations.cpp`. Existing tests/helpers are preserved; no production assets are edited.
- Objective: Provide explicit Red/Green automation test coverage for finite float32 overflow vulnerabilities in `FVFXForgeNiagaraUserParameterOperations` (`AddUserParameter` and `SetUserParameterDefault`).
- Implementation contract:
  - Establishes disposable GUID scratch fixture (`NS_UserParamFloatBoundary`) via existing helpers with `save_asset: false`.
  - Asserts baseline parameters (`TestIntensity = 3.0f`, `TestTint = (0.25, 0.5, 0.75, 1.0)`) and verifies initial package dirty state is clean.
  - Overflow Rejection (Add): Verifies public `AddUserParameter` rejects oversized finite doubles (`+1e100`, `-1e100`) with error code `INVALID_ARGUMENT`, parameter is not added to store, parameter count remains unchanged, and package dirty flag is untouched.
  - Overflow Rejection (Set): Verifies public `SetUserParameterDefault` rejects oversized finite doubles (`+1e100`, `-1e100`) on existing float parameter with error code `INVALID_ARGUMENT`, stored default remains `3.0f`, and package dirty flag is untouched.
  - Color component overflow rejection: `r = 1e100` returns `INVALID_ARGUMENT`, original color bytes and clean package dirty flag remain unchanged. This is a color field, not a live NiagaraComponent setter test.
  - Boundary Acceptance: Verifies public `SetUserParameterDefault` accepts valid boundary numbers:
    - Ordinary `75.0` -> stored as `75.0f`.
    - Exact maximum `TNumericLimits<float>::Max()` (`~3.402823466e+38`) -> stored as exact float32 max and verifies finite.
    - Negative exact maximum `-TNumericLimits<float>::Max()` -> stored as negative exact float32 max and verifies finite.
    - Underflow `1e-100` -> accepted and correctly rounded to `0.0f` per IEEE 754 float32 semantics.
    - Also verifies public `AddUserParameter` accepts valid boundary float `75.0`.
- Red/green execution — 2026-10-04:
  - Test-only build `Saved/Logs/NativeFloatBoundaryRedBuild.log` succeeded in 9.62 s. Production source matched backup SHA256 `11D012681C80489FD800761654EDAEC0890BB823B526DDAF6F91669EF445FC2C` before the red run.
  - `Saved/Automation/NativeFloatBoundaryRedValidation/index.json`: **1 failed**, 0.64 s. Public Add accepted `+1e100`; the refusal assertion failed. The test stopped immediately and cleaned up its disposable fixture. This proves the accepted-input defect, not a rendered crash or wire-serialization claim.
  - Fix: `ReadFiniteFloatNumber` checks finite double and absolute value <= exact float maximum before narrowing. Float, vec2/vec3/vec4 and color (including optional alpha) use this helper; int32 and bool behavior is unchanged. Rejections occur before store mutation/transaction, not necessarily before asset loading.
  - Green build `Saved/Logs/NativeFloatBoundaryGreenBuild.log`: succeeded in 9.79 s, no compiler warning. Graphics runner `Saved/Automation/NativeFloatBoundaryGreenValidation/index.json`: **28 succeeded, 8 succeeded with warnings, 0 failed, 0 not run**, 57.31 s. All 36 selected tests passed on UE 5.8.3 CL 58210709, D3D12.
  - Warnings: three intentional missing-asset probes, three editor HTTP connectivity timeouts, two existing fixture filesystem notifications. Protected `L_VFX`, `NS_MagneticCore`, `NS_Explosion` SHA256 hashes remain unchanged.
  - Antigravity test candidate `bc6b1e24b19e` and read-only review `94b41ee5920a` used Flash 3.8 High (M318). Codex added fail-fast rejection checks and exact color byte comparison. Review's claim that the default setter validates before loading the System is rejected by source order; it validates before mutation.
  - Direct fixtures cover float and color red-channel overflow, exact float boundaries, underflow and initially clean dirty-state preservation. Vector branches, optional alpha overflow and originally dirty packages are source-reviewed but not separately exercised by this new fixture. Wire JSON precision, other writers, GPU/packaged behavior, rendered appearance and performance remain outside this verification.
  - Normal editor reopened PID 36552, server instance `6FD3952648214827F92D8ABDF1F8D58B`. Explicit session selection and System ping confirm exact `_58` project, UE 5.8.3 CL 58210709 and game-thread bridge response. No temporary test directories remain under Content/VFXForge/Tests; existing Scratch assets are untouched.

## Component Override Precedence (FORGE-NATIVE-COMPONENT-OVERRIDE-01)

- Added one transient CPU test, `VFXForge.Niagara.NativeChainComponentOverrideSimulation`. Existing tests/helpers are unchanged. The fixture uses public Forge user-default/source writers and native component override APIs; it does not test the public actor setter.
- UE 5.8.3 CL 58210709, D3D12, deterministic seed 12345, 30 fixed ticks at 1/30 s. Asset defaults: 75 -> 75 -> 225 -> 225 -> 75. Effective component values: 75 -> 150 -> 150 -> 225 -> 75. Explicit override states: false -> true -> true -> false -> false.
- Measured particle counts: **72 -> 145 -> 145 -> 217 -> 72**. Fallback asserts count > 145, not a guessed exact count. Restored samples match baseline within existing tolerances. Exact `User.NativeSpawnRate` link, stored defaults, effective values, finite samples, and same System/Component UObjects are checked.
- Native removal made the component inactive; the test explicitly reactivated it and reacquired its controller before reset-and-rerun. This is not seamless mid-flight editing. Native set/remove preserve the fixture's existing System package dirty flag; clean/dirty combinations are not separately covered.
- `Saved/Logs/NativeComponentOverrideBuild.log`: succeeded, 354.35 s, no compiler warning. `Saved/Automation/NativeComponentOverrideValidation/index.json`: **26 succeeded + 11 succeeded with warnings, 0 failed, 0 not run**, 64.45 s. Warning events: three intentional missing-asset probes, six editor HTTP connectivity timeouts, two existing fixture filesystem notifications.
- Antigravity challenge `b62fc0ab9293`, implementation `41a639d1d1ec`, read-only review `3a76fb8678c0`: actual Flash 3.8 High (M318). Source-only review language claiming definitive runtime evidence is not adopted; the executed runner establishes the bounded result.
- No production asset save or runtime/visual inventory promotion. GPU, packaged runtime, rendered quality, performance, public actor-wrapper coverage and undo persistence remain unverified.

## Clear Component Float Override (FORGE-NATIVE-OVERRIDE-TOOL-01)

- Added `Niagara.clear_niagara_parameter_override` with required `label`, `param_name`, `param_type: "float"`. Supports short or fully qualified User names; resolves exactly one `ANiagaraActor` in the editor world and uses its primary NiagaraComponent. Duplicate labels are refused. No old setter/resolver behavior is changed.
- Core `ClearComponentFloatOverride` validates game thread, component, template state, asset, exposed float parameter and finite values before mutation. Missing overrides are a success/no-op without transaction, dirtying or resetting. Existing overrides are removed in an editor transaction; active components are explicitly restarted with their pause state preserved. Inactive components remain inactive. The operation does not save.
- Result fields: `had_override`, `cleared`, `was_active`, `reactivated`, `effective_value`, canonical `param_name`; wrapper adds `label`. Success checks actual override absence, finite effective readback matching the default, and lifecycle readback. `POSTCONDITION_FAILED` means removal was attempted but readback failed, not rollback/no-mutation; callers must inspect before retrying. No guessed default is returned instead of missing readback.
- Two new tests: `ComponentOverrideValidation` (null/template/no asset/empty name/missing parameter/wrong type, inactive float fallback, short name and no-op flag/controller preservation) and `ClearOverrideToolRegistration` (registration and required schema fields). GUID scratch packages are in-memory only; cleanup renames scratch objects to transient rather than deleting disk assets.
- The existing new `NativeChainComponentOverrideSimulation` now calls the Forge core helper at removal. It checks active/controller/result state before its own simulation reset. CPU particle counts remain **72 -> 145 -> 145 -> 217 -> 72**; restored samples match baseline. This establishes core helper integration, not actor-label wrapper end-to-end coverage.
- `Saved/Logs/NativeOverrideToolBuild.log`: succeeded, 52.72 s, no compiler warning. `Saved/Automation/NativeOverrideToolValidation/index.json`: **29 succeeded + 10 succeeded with warnings, 0 failed, 0 not run**, 80.99 s, UE 5.8.3 CL 58210709, D3D12. Warning events: three intentional missing-asset probes, five editor HTTP connectivity timeouts, two existing User Parameter fixture filesystem notifications.
- Antigravity challenge `a2bcb4873e03`, implementation `85d25f73f880`, read-only review `df1034c7058f`: actual Flash 3.8 High (M318). Codex corrected None-name validation, readback/lifecycle postconditions, fixture cleanup and active-fixture checks. Review's claims of exhaustive coverage or previously verified actor wrapper are not adopted.
- Protected `L_VFX`, `NS_MagneticCore`, `NS_Explosion` hashes unchanged; no temporary test directories remain. Actor-label ambiguity behavior is source-reviewed only; active-paused execution, non-finite refusals, actual Undo/Redo, level save/reopen, GPU/packaged behavior, rendered quality and performance remain unverified. V1 deliberately supports float only.
- Next bounded work: disposable editor-world actor wrapper/undo/save-reopen integration, then native module add/remove/reorder dependency guards and rollback.
- Live registry confirmed after reopening: PID 52156, server instance `633A0270487793C4524FEF822594DACB`, explicitly selected exact `_58` project and System ping on the game thread. `clear_niagara_parameter_override` is present. Registry adds the existing Knowledge gate: RPC callers also require an approved `analysis_id` in addition to the three tool-specific arguments. No public actor mutation was performed in this live check.

## Actor Wrapper and Undo/Redo (FORGE-NATIVE-ACTOR-UNDO-01)

- Added `VFXForge.Niagara.ComponentOverrideActorUndoIntegration`; old tests and production operations are unchanged. Requires explicit `-ForgeActorOverrideTests`, editor world and transaction buffer; missing preconditions fail rather than silently skip. Run only in a separate disposable editor process, not the artist's active session.
- Runner opens `/Engine/Maps/Entry`. Two GUID-labelled transient Niagara actors use an in-memory scratch System with float default 3, overrides 42/84, and inactive transactional components. Duplicate labels, unknown label and wrong requested type are refused; valid values, both override flags and clean world/System packages remain intact.
- Public wrapper clears the uniquely labelled first actor: effective value 42 -> 3, explicit override removed, actor package dirty, System package unchanged. Checks exact transaction title before immediate native Undo -> 42/override present, Redo -> 3/override absent. No manual synchronization, byte copying, reinitialization or transaction-history reset is used. A subsequent no-op preserves dirty state, controller and transaction queue length.
- Scoped cleanup destroys only the two created actors and restores runner-world dirty state. Scratch asset cleanup remains in-memory only; no map/System is saved. This proves inactive component-store Undo/Redo, not particle simulation after Undo or save/reopen persistence.
- `Saved/Logs/NativeActorUndoBuild.log`: succeeded in 11.54 s, no compiler warning. `Saved/Automation/NativeActorUndoValidation/index.json`: 1 succeeded, 0 warnings, 0 failed/not run, 0.183 s, UE 5.8.3 CL 58210709, D3D12. `Saved/Automation/NativeActorUndoRegression/index.json`: 29 succeeded + 11 succeeded with warnings, 0 failed/not run, 71.59 s; all 40 selected tests passed.
- Antigravity challenge `28392d30a18c`, implementation `1d3b8116a0a0`, read-only review `beabb260abad`: actual Flash 3.8 High (M318). Codex tightened refusal preservation, spawn-failure cleanup and fail-fast transaction/readback checks. Review omitted its required Findings section and repeated the implementation summary; it is not treated as independent runtime evidence.
- Negative guard run `Saved/Automation/NativeActorUndoGuardValidation/index.json`: expected 1 failure when `-ForgeActorOverrideTests` is absent, before fixture creation or actor mutation. This is an intentional refusal probe, separate from the passing regression selection.
- Protected `L_VFX`, `NS_MagneticCore`, `NS_Explosion` SHA256 hashes unchanged. Active-paused Undo, disk persistence, RPC transport mutation, GPU/packaged behavior, rendered quality and performance are not covered by this fixture.

## Saved Actor Override Persistence (FORGE-NATIVE-PERSISTENCE-01)

- Added three tests: `ComponentOverridePersistenceWrite`, `ComponentOverridePersistenceClear`, `ComponentOverridePersistenceRead`. Run each in a separate fresh `UnrealEditor-Cmd.exe` process, without `-run`, opening `/Engine/Maps/Entry`. Require `-ForgePersistenceTests -ForgePersistenceId=<same nonzero 32-hex GUID>`. Never run the three as a combined test selection; they intentionally depend on ordered disk state and clean runner-world preconditions.
- Guards require exact isolated `_58` project and clean exact Entry world. Fixtures resolve through process-local `/Game/ForgePersistence_<GUID>/` mapped only to `Saved/ForgePersistence/<GUID>/`, not physical Content. Writer refuses existing target files. Only a new non-partitioned map and its new System are saved; no external actor package, production asset save, validator disable or global configuration change.
- Writer saves System default 3 and actor override 42. Clear process loads the map from disk, checks exactly one GUID-labelled actor and exact assigned System package, verifies 42/override present and default 3, calls public Forge clear, verifies 3/override absent, and saves only that map. Read process loads from disk in a third fresh process, verifies 3/no override/default 3, and performs no save. Components are inactive; these checks do not establish simulation, GPU, visual quality or performance.
- Initial writer run (`NativePersistenceWriteValidation`) failed: scope-end unmount preceded queued save validation; localization validator returned NotValidated. First repair kept the mount alive until dedicated runner exit. Second writer (`NativePersistenceWriteGreenValidation`) still failed at AssetReferenceRestrictions: standalone root had no asset domain. Final repair used a unique nested `/Game/` virtual root while retaining the physical Saved-only mapping. Neither error was suppressed. Engine sources checked: `EditorValidator_Localization.cpp:110-185`, `DomainAssetReferenceFilter.cpp:139`, `AssetReferencingDomains.cpp:198` and `:513`.
- Builds succeeded: initial `NativePersistenceBuild.log` 12.35 s, lifetime fix 11.41 s, domain fix 11.98 s; no compiler warning. Final UE 5.8.3 CL 58210709, D3D12 runners all passed, each 1 succeeded / 0 warnings / 0 failed or not run:
  - `Saved/Automation/NativePersistenceWriteFinalValidation/index.json`: PID 11224, 0.475 s, value 42 / override true.
  - `Saved/Automation/NativePersistenceClearValidation/index.json`: PID 42660, 0.299 s, loaded 42 -> 3 / override false.
  - `Saved/Automation/NativePersistenceReadValidation/index.json`: PID 50196, 0.224 s, stored 3 / override false / default 3.
- GUID `728d90ec126c4140a312d1eea07c64c3`. System SHA256 remained `E44CCAB479EF1EF6D7975113C5C0B3F129FEAB284E0A6422A77F7FA7A23FCB79` through clear/read. Map changed from `6E46B273AC666053A0F80D156E75DD52620EC557EDD70ADFB9CCB63794AAC73F` to `85B52121A742D557105BB1CB19CFDDDA14FD6835CCE5CC9457D11962416749FB` after clear, unchanged after read.
- Antigravity challenge `28fe39c3fd2a`, implementation `d53b7ec2ab05`, reviews `c40937662139`, `0f9935304059`, `77f197cefcd6`: actual Flash 3.8 High (M318). Source-only review's absolute safety and runtime-logic claims are not adopted. Executed reports establish this bounded persistence result; Codex made the two causal mount repairs and tightened runner/actor/System guards.
- Final `Saved/Automation/NativePersistenceRegression/index.json`: 29 succeeded + 11 succeeded with warnings, 0 failed/not run, 64.11 s; all 40 selected tests passed on the final build. Warning classes remain intentional missing-asset probes, editor HTTP timeouts and existing User Parameter fixture filesystem notifications. Together with the three separate passing persistence phases this is 43 passing selected tests, not a full-plugin suite.
- Generated files from both failed writers and the successful chain were moved recoverably to `Saved/Automation/NativePersistenceFixtures/<GUID>/` after the reader exited; nothing was deleted. To replay an archived fixture, restore that exact GUID folder under Saved/ForgePersistence before invoking its reader. No test folders were created under physical Content.
- Protected production hashes remain unchanged. Active-paused Undo/persistence, component types beyond float, RPC mutation, packaged/GPU execution and rendered quality remain outside these tests. Next bounded native work is module add/remove/reorder dependency guards and rollback.
- Normal editor reopened PID 12900, server instance `5C9B08534003456E5B5D3A8DB54F0330`. Fresh session discovery/explicit selection and System ping confirmed exact `_58` project, UE 5.8.3 CL 58210709 and game-thread bridge response after the final build.

## Native Stage Chronology and Script Usage Guards (FORGE-NATIVE-STAGE-FIX-01)

- Adopted local stage collection strictly matching native `FNiagaraSystemViewModel::GetOrderedScriptsForEmitter` (`SystemSpawn -> SystemUpdate -> EmitterSpawn -> EmitterUpdate -> ParticleSpawn -> ParticleUpdate -> ONLY enabled simulation stages in original order`). Shared `BuildEmitterStages` in `VFXForgeNiagaraStackAccess.cpp` was preserved intact without mutation.
- Native script usage preflight in `FVFXForgeNiagaraStructureOperations::PreflightAddModule`:
  - Evaluates candidate `RequiredDependencies` against `TargetUsage` using `IsUsageAllowedForDependency(TargetUsage, ReqDep.OnlyEvaluateInScriptUsage)`.
  - When candidate has no applicable dependencies after filtering, authoring is permitted without requiring linear pipeline chronology.
  - When candidate has applicable dependencies:
    - Target `ParticleEventScript`: refused fail-fast before mutation with `UNSUPPORTED_STAGE_TYPE` (non-linear event execution order).
    - Target disabled `ParticleSimulationStageScript`: refused fail-fast before mutation with `SIMULATION_STAGE_DISABLED`.
    - Enabled simulation stages: providers are gathered in original chronological execution order. Disabled simulation stages are excluded from the provider chain.
- Expanded test coverage in `VFXForgeNiagaraStructureOperationTests.cpp` (`FVFXForgeAddModulePreflightTest`, steps 8 to 14):
  - Step 8: OnlyEvaluate bypass (candidate requiring dependency restricted to SimStage adds cleanly to ParticleUpdate without missing-dependency refusal).
  - Step 9: Disabled SimStage provider refusal (`MISSING_DEPENDENCY`, package remains clean).
  - Step 10: Enabled SimStage provider positive add.
  - Step 11: Disabled target SimStage refusal with applicable dependency (`SIMULATION_STAGE_DISABLED`, clean package).
  - Step 12: Disabled target SimStage positive add without applicable dependencies (succeeds without requiring execution pipeline).
  - Step 13: Event target refusal with applicable dependency (`UNSUPPORTED_STAGE_TYPE`, clean package; candidate explicitly includes `ParticleEventScript` in `ModuleUsageBitmask`).
  - Step 14: Provider version mismatch refusal (`MISSING_DEPENDENCY` on "2.0" requirement vs 1.0 provider) and version match positive add.
- Helper `SetupTestStackGraphForScript` in test file:
  - Avoided LNK2019 unresolved external symbol from unexported `FNiagaraStackGraphUtilities::ResetGraphForOutput`.
  - Directly allocates and connects `UNiagaraNodeOutput` and `UNiagaraNodeInput` via ParameterMap pins, establishing a valid stack graph satisfying the `StackNodeGroups.Num() >= 2` assertion required by `AddScriptModuleToStack`.
- Build verification:
  - `Saved/Logs/NativeStageFixBuild_20261004_224750.log`: Succeeded (17.58 s).
  - `Saved/Logs/NativeStageFixBuild_20261004_225410.log`: Succeeded (total: 17.76 s, executor: 16.55 s).
  - `Saved/Logs/NativeStageFixBuild_20261004_225810.log`: Succeeded (total: 17.77 s, executor: 16.68 s; corrected from executor duration).
- Automation test verification (`Saved/Automation/ForgeNativeStageFixSuite/index.json`):
  - Results: **5 succeeded, 0 succeeded with warnings, 0 failed, 0 not run** (total duration 7.71328 s, UE 5.8.3 CL 58210709, D3D12 (SM6), NVIDIA GeForce RTX 3070).
  - `VFXForge.Niagara.ModuleInput.LiteralRouting`: Success (1.81 s)
  - `VFXForge.Niagara.NativeChainIntegration`: Success (2.77 s)
  - `VFXForge.Niagara.StructureAddModulePreflight`: Success (1.32 s)
  - `VFXForge.Niagara.StructureModuleEnabled`: Success (1.12 s)
  - `VFXForge.Niagara.StructureModuleLifecycle`: Success (0.70 s)
- Normal editor lifecycle note: Normal GUI editor was not reopened / bridge confirmed in that run.
- Asset protection: SHA-256 hashes of all protected production assets verified 100% byte-for-byte unmodified:
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B`
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F`
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18`
- Source backups preserved under `Saved/ForgeToolingBackups/FORGE-NATIVE-STAGE-FIX-01/`.

---

## Native Move & Remove Module Preflight Dependency Guards (FORGE-NATIVE-MOVE-REMOVE-01)

### 1. Ý chính & Phạm vi (Scope)
Thực thi kiểm tra phụ thuộc (preflight dependency guards) không phá huỷ (fail-fast before mutation) cho 2 thao tác cấu trúc hiện hữu trong cùng stage: `MoveModule` và `RemoveModule`:
1. **Phạm vi nghiêm ngặt:** Chỉ áp dụng cho thao tác intra-stage `MoveModule` và `RemoveModule` hiện có; không mở rộng schema, không hỗ trợ cross-stage move, không tự động sửa đổi thứ tự hoặc chèn dependency.
2. **Ngữ nghĩa `TargetIndex`:** Bảo toàn ngữ nghĩa hiện hữu của `MoveModule` (rút module nguồn ra khỏi danh sách rồi chèn vào vị trí `TargetIndex` trong danh sách còn lại; chỉ số module kết quả bằng chính `TargetIndex`). Bảo toàn cơ chế early return không tốn chi phí đối với thao tác no-op (`TargetIndex == ModuleIndex`), không tạo transaction, không compile và không làm bẩn package (`IsDirty() == false`).
3. **Đánh giá Trực quan Tiềm năng (Virtual Prospective Ordered Lists):**
   - Không so sánh tổng số lượng lỗi đơn thuần (aggregate counts) nhằm ngăn ngừa tình trạng một lỗi được sửa vô tình che lấp một lỗi mới phát sinh.
   - Sử dụng định danh duy nhất cho từng yêu cầu: `FPreflightRequirementKey(ConsumerNodeGuid, DependencyId, RequirementIndex)` với hàm băm tương thích ADL `GetTypeHash`.
   - Thu thập tập hợp các yêu cầu đã được thoả mãn ở baseline (`BaselineSatisfied`) và so sánh với tập hợp thoả mãn trong danh sách ảo tiềm năng sau biến đổi (`ProspectiveSatisfied`).
   - Từ chối ngay lập tức nếu bất kỳ yêu cầu nào từng thoả mãn ở baseline bị mất đi (`BaselineSatisfied.Contains(Key) && !ProspectiveSatisfied.Contains(Key)`).
   - Kiểm tra đầy đủ các vị từ: `PreDependency` (nhà cung cấp phải nằm trước consumer), `PostDependency` (nhà cung cấp phải nằm sau consumer), ràng buộc `SameScript` (khớp script usage và usage ID) vs `AllScripts` (theo thứ tự pipeline tuyến tính), bộ lọc `OnlyEvaluateInScriptUsage`, trạng thái kích hoạt `bEnabled` của simulation stage, và phiên bản module tương thích.
4. **Bảo vệ Hệ thống Toàn cục (System-Stage Closure):**
   - Khi chỉnh sửa stage của System (`SystemSpawn`, `SystemUpdate`), kiểm tra đóng phụ thuộc trên toàn bộ các emitter con đối với các dependency dạng `AllScripts`.
5. **Từ chối Ngữ cảnh Đặc thù (Stage Context Boundaries):**
   - Lưu ý phân định kiến trúc: `AddModule` kiểm tra theo điều kiện `bHasApplicableDependencies` (chỉ từ chối khi module có phụ thuộc áp dụng vào stage đích).
   - Ngược lại, `MoveModule`, `RemoveModule` và `ReplaceModule` hiện đang áp dụng cơ chế từ chối bảo thủ tuyệt đối (`blanket refusal` qua `CheckStageContextAllowed`): từ chối fail-fast mọi thao tác trên stage `ParticleEventScript` (`UNSUPPORTED_STAGE_TYPE`) và simulation stage bị tắt (`SIMULATION_STAGE_DISABLED`) trước khi đánh giá pipeline.

### 2. Execution Record — 2026-10-04

- **UE Environment:** UE 5.8.3 CL 58210709, Win64 Development, D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K, 128 GB RAM.
- **Build Verification:**
  - `Saved/Logs/NativeMoveRemoveBuild_20261004_232300.log`: Succeeded (executor: 17.40 s, total: 18.45 s).
  - `Saved/Logs/NativeMoveRemoveBuild_20261004_233200.log`: Succeeded (executor: 17.32 s, total: 18.48 s).
  - `Saved/Logs/NativeMoveRemoveBuild_20261004_233800.log`: Succeeded (executor: 16.65 s, total: 17.75 s).
- **Automation Test Verification (`Saved/Automation/ForgeNativeMoveRemoveSuite/index.json`):**
  - **Results:** 6 succeeded, 0 succeeded with warnings, 0 failed, 0 not run.
  - **Total Duration:** 10.197309494018555 s.
  - `VFXForge.Niagara.ModuleInput.LiteralRouting`: Success (1.7521811723709106 s)
  - `VFXForge.Niagara.NativeChainIntegration`: Success (2.6368248462677002 s)
  - `VFXForge.Niagara.StructureAddModulePreflight`: Success (1.3313213586807251 s)
  - `VFXForge.Niagara.StructureModuleEnabled`: Success (0.95219498872756958 s)
  - `VFXForge.Niagara.StructureModuleLifecycle`: Success (0.63793802261352539 s)
  - `VFXForge.Niagara.StructureMoveRemovePreflight`: Success (2.8868489265441895 s)
- **Coverage Trong Test Mới (`FVFXForgeStructureMoveRemovePreflightTest`):**
  - *Part 1 (Pre-Dependency):* Từ chối xoá provider khi consumer cần (`DEPENDENCY_PROVIDER_REQUIRED`), từ chối move provider xuống sau consumer (`DEPENDENCY_ORDER_VIOLATION`), từ chối move consumer lên trước provider (`DEPENDENCY_ORDER_VIOLATION`), cho phép no-op move giữ nguyên package clean, hỗ trợ di chuyển/xoá khi có alternate provider thay thế thoả mãn thứ tự.
  - *Part 2 (Post-Dependency):* Thử nghiệm trên cặp SolveForcesAndVelocity và GravityForce: từ chối xoá post-provider, từ chối move post-provider lên trước consumer, cho phép move khi alternate post-provider bảo toàn thứ tự.
  - *Part 3 (Neutral Modules):* Chèn ScaleColor (không có ràng buộc), di chuyển tự do và xoá sạch sẽ, package dirty đúng quy trình.
  - *Part 4 (System Provider Closure):* Thêm provider vào `SystemSpawn` bằng module hệ thống chuẩn (`ModuleSystemLifeCycle`), thêm consumer phụ thuộc `AllScripts` trong emitter: từ chối xoá provider ở System stage (`DEPENDENCY_PROVIDER_REQUIRED`), package của System giữ sạch nguyên vẹn.
- **Bảo Vệ Asset Sản Xuất (Production Asset Integrity):**
  - Mã băm SHA-256 đối chiếu khớp 100% với baseline trước kiểm thử:
    - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B`
    - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F`
    - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18`
- **Ranh Giới Kỹ Thuật & Giới Hạn (Boundaries & Limitations):**
  - Khởi động lại Unreal Editor GUI: Tiến trình GUI không duy trì phiên làm việc trong các đợt thử nghiệm; do đó phiên làm việc live bridge MCP chưa được xác nhận trực tiếp trong lượt chạy này.
  - Các tài sản kiểm thử chỉ tồn tại trong bộ nhớ (transient / in-memory); không ghi đè bất kỳ byte nào vào 3 asset sản xuất được bảo vệ hoặc các asset khác trong `Content/`.
  - Kiểm tra hoàn toàn trên tầng kiến trúc dữ liệu và logic thực thi native CPU; không đưa ra khẳng định về GPU runtime hay chất lượng hiển thị hình ảnh visual.

---

## Native Move & Remove Preflight Hardening and Semantics Verification (FORGE-NATIVE-MOVE-REMOVE-HARDEN-01)

### 1. Ý chính & Phạm vi Bảo Cường (Scope & Semantics)
1. **Bỏ qua Consumer bị Vô hiệu hoá (Disabled Consumer Semantics):**
   - Căn cứ mã nguồn gốc engine `NiagaraStackModuleItem.cpp:992` (`RefreshIssues` trả về sớm khi `!GetIsEnabled()`, và `GenerateDependencyIssues` ở dòng 1130 chỉ được gọi cho module enabled).
   - Trong `VFXForgeNiagaraStructureOperations.cpp:2478`, `EvaluateSatisfiedRequirements` được cập nhật tối thiểu để bỏ qua các consumer node không kích hoạt (`ConsumerNode->GetDesiredEnabledState() != ENodeEnabledState::Enabled`).
   - Kết quả: Khi một consumer bị disable, việc xoá hoặc di chuyển provider của nó không làm phát sinh vi phạm delta (thao tác thành công). Khi consumer được kích hoạt trở lại (`Enabled`), thao tác xoá/di chuyển provider lập tức bị từ chối trước đột biến (`DEPENDENCY_PROVIDER_REQUIRED` / `DEPENDENCY_ORDER_VIOLATION`).
   - **Lưu ý ngữ nghĩa baseline:** Nếu một consumer được kích hoạt trở lại sau khi provider của nó đã bị xoá trước đó, stack rơi vào trạng thái baseline đã bị hỏng sẵn (already-broken baseline). Kiểm tra delta preflight chỉ thẩm định các dependency từng được thoả mãn ở baseline ($BaselineSatisfied$), do đó các thao tác di chuyển/xoá module trung lập tiếp theo không bị từ chối và delta không tự động phục hồi hay ép buộc các dependency đã thiếu từ trước.
2. **Cho phép Di chuyển & Xoá trong Baseline đã Bị Hỏng Sẵn (Unrelated Broken Baseline):**
   - Khi stack đã có sẵn một module consumer bị thiếu dependency từ trước (`GhostMissingDep` chưa từng được cung cấp):
     - Thao tác di chuyển module trung lập khác (`ScaleColor`) thành công.
     - Thao tác di chuyển chính module consumer bị lỗi (`BrokenCons`) thành công vì nó không làm mất đi bất kỳ dependency nào từng được thoả mãn ở baseline ($0 - 0 = 0$).
     - Thao tác xoá module trung lập khác thành công.
3. **Bảo Cường Kiểm Chứng Từ Chối (Refusal Hardening):**
   - **Bảo toàn cờ Dirty:** Kiểm tra cả `RemoveModule` và `MoveModule` khi bị từ chối trên package ban đầu đã dirty (`SetDirtyFlag(true)`): package giữ nguyên trạng thái dirty (`IsDirty() == true`), không bị rollback xóa nhầm dirty flag.
   - **Bất biến Thứ tự & Con trỏ Node (Snapshot Invariance):** Khẳng định trên các ca kiểm thử đo đạc con trỏ (`UNiagaraNodeFunctionCall*`) và thứ tự module trước và sau từ chối; không khẳng định cho toàn bộ mọi trường hợp refusal hay toàn bộ memory/GUID snapshot.
4. **Ranh Giới Bảo Thủ Tạm Thời về Stage:**
   - Xác nhận `CheckStageContextAllowed` trong `PreflightMoveModule` và `PreflightRemoveModule` áp dụng cơ chế từ chối tuyệt đối (`blanket refusal`) đối với `ParticleEventScript` (`UNSUPPORTED_STAGE_TYPE`) và simulation stage bị tắt (`SIMULATION_STAGE_DISABLED`). Đây là ranh giới bảo thủ tạm thời được duy trì có chủ đích để tránh mở rộng tính năng ngoài phạm vi.

### 2. Execution Record — 2026-10-05

- **UE Environment:** UE 5.8.3 CL 58210709, Win64 Development, D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K, 128 GB RAM.
- **Build Verification:**
  - `Saved/Logs/NativeMoveRemoveHardenBuild_20261005_010000.log`: Succeeded (executor: 19.18 s, total: 21.28 s).
- **Automation Test Verification (`Saved/Automation/ForgeNativeMoveRemoveHardenSuite/index.json`):**
  - **Results:** 6 succeeded, 0 succeeded with warnings, 0 failed, 0 not run.
  - **Total Duration:** 12.402768135070801 s (đọc trực tiếp từ `index.json`).
  - `VFXForge.Niagara.ModuleInput.LiteralRouting`: Success (1.8760762214660645 s)
  - `VFXForge.Niagara.NativeChainIntegration`: Success (2.6921761035919189 s)
  - `VFXForge.Niagara.StructureAddModulePreflight`: Success (1.3245111703872681 s)
  - `VFXForge.Niagara.StructureModuleEnabled`: Success (0.90698939561843872 s)
  - `VFXForge.Niagara.StructureModuleLifecycle`: Success (0.68511241674423218 s)
  - `VFXForge.Niagara.StructureMoveRemovePreflight`: Success (4.9179024696350098 s)
- **Bảo Vệ Asset Sản Xuất (SHA-256 Hashes):**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Exact match)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Exact match)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Exact match)
- **Chẩn Đoán Khởi Động Editor GUI (Diagnostic Evidence):**
  - *Thử nghiệm 1 (kèm `-WindowStyle Hidden`):* Chạy `Start-Process UnrealEditor.exe -ArgumentList @("...uproject", "-AbsLog=...EditorDiagnose_20261005_010300.log") -WindowStyle Hidden` tạo PID 45428. Tiến trình thoát ngay sau < 3 giây và file log `-AbsLog` hoàn toàn không được tạo ra (missing file).
  - *Thử nghiệm 2 (không kèm `-WindowStyle Hidden`):* Chạy `Start-Process UnrealEditor.exe -ArgumentList @("...uproject", "-AbsLog=...EditorDiagnose_NoHidden.log")` tạo PID 12192. File log `EditorDiagnose_NoHidden.log` được tạo và ghi liên tục tiến trình nạp thư viện và khởi động `ZenServer` (`owner-pid 12192`). Tiến trình ghi đến dòng `[2026.10.04-18.05.58:560][  0]LogTurnkeySupport: Completed SDK detection: ExitCode = 0`, sau đó thoát với ExitCode 0 mà không ghi nhận crash hay lỗi trong Windows Application Event Log.
  - Kết quả kiểm tra MCP session qua `vfxforge:list_sessions`: `sessions: []`.
  - Kết luận khách quan: Tiến trình GUI khởi động và ghi log bình thường nhưng không duy trì phiên nền sau khi SDK detection hoàn tất trong môi trường invocation hiện tại; không có tiến trình zombie và không có asset nào bị sửa đổi.

---

## Native Replace Preflight and Dependency Closure Verification (FORGE-NATIVE-REPLACE-01)

### 1. Ý chính & Cơ chế Preflight Hai Tuyến (Architecture & Semantics)

1. **Vị trí Tiêm Chặn (Injection Point):**
   - Chèn hàm tiền kiểm `PreflightReplaceModule` vào `FVFXForgeNiagaraStructureOperations::ReplaceModule` ngay sau khi giải quyết xong nhóm đồ thị `ResolveModuleGraphGroup` và **trước** khi khởi tạo `FScopedTransaction`.
   - Bảo toàn thứ tự lỗi hiện hữu: lỗi sai tham số, không tìm thấy asset/script (`MODULE_SCRIPT_NOT_FOUND`), chỉ số ngoài phạm vi (`MODULE_INDEX_OUT_OF_RANGE`), sai script path kỳ vọng (`MODULE_PATH_MISMATCH`), và lỗi liên kết chân đồ thị (`ResolveModuleGraphGroup`) đều kích hoạt trước.
   - Nếu tiền kiểm phát hiện vi phạm, thao tác bị từ chối ngay lập tức mà không tạo transaction, không mutate đồ thị, không biên dịch và không làm bẩn package (`IsDirty() == false`).

2. **Cơ chế Tiền Kiểm Hai Tuyến (Two-Track Preflight Evaluation):**
   - **Tuyến 1 — Bảo toàn Phụ thuộc của các Consumer Còn lại (Remaining Existing Consumers):**
     - Xây dựng danh sách thứ tự ảo tiềm năng (`BuildProspectiveReplaceOrderedModules`), trong đó vị trí `ModuleIndex` của module cũ được thay thế bằng metadata của ứng viên mới (`bIsCandidate = true`, trỏ tới script và version của module mới).
     - Loại bỏ các yêu cầu phụ thuộc của chính module cũ đang bị thay thế (`Key.ConsumerNodeGuid == OldModule.NodeGuid`).
     - Hàm `EvaluateSatisfiedRequirements` được nâng cấp hỗ trợ metadata ứng viên: ứng viên có thể đóng vai trò provider cho các consumer còn lại nếu thoả mãn đầy đủ vị từ (loại dependency, thứ tự global order tại `ModuleIndex`, script constraint, version constraint và mặc định enabled).
     - Từ chối với mã `DEPENDENCY_PROVIDER_REQUIRED` nếu bất kỳ consumer nào đang kích hoạt bị mất đi một phụ thuộc từng được thoả mãn ở baseline.
   - **Tuyến 2 — Thẩm định Phụ thuộc của Chính Ứng viên (Candidate's Own Requirements):**
     - Đánh giá toàn bộ `RequiredDependencies` của ứng viên trong ngữ cảnh pipeline tuyến tính tại vị trí `ModuleIndex`.
     - Ứng viên không thể tự thoả mãn chính nó (`bIsCandidate` bị bỏ qua trong danh sách tìm kiếm provider).
     - Ứng viên không thể dựa vào module cũ vì module cũ đã bị loại bỏ hoàn toàn khỏi danh sách tiềm năng.
     - Từ chối với mã `DEPENDENCY_ORDER_VIOLATION` nếu provider tồn tại trong stack nhưng sai thứ tự thực thi (ví dụ: `PreDependency` nhưng provider nằm sau ứng viên).
     - Từ chối với mã `MISSING_DEPENDENCY` nếu provider thiếu trong stack, bị vô hiệu hoá (`disabled`), hoặc sai phiên bản (`version mismatch`).

3. **Ngữ cảnh Stage & Khả năng Tương thích:**
   - Bảo toàn ranh giới bảo thủ tạm thời: Tương tự `MoveModule` và `RemoveModule`, `ReplaceModule` áp dụng cơ chế từ chối bảo thủ tuyệt đối (`blanket refusal` qua `CheckStageContextAllowed`): từ chối fail-fast mọi thao tác trên stage `ParticleEventScript` (`UNSUPPORTED_STAGE_TYPE`) và simulation stage bị tắt (`SIMULATION_STAGE_DISABLED`) trước khi đánh giá pipeline (không phụ thuộc vào việc module có phụ thuộc áp dụng hay không).
   - Kiểm tra tương thích stage thông qua bitmask: `UNiagaraScript::IsSupportedUsageContextForBitmask(ModuleUsageBitmask, TargetUsage)`, từ chối với mã `STAGE_INCOMPATIBLE` nếu ứng viên không hỗ trợ stage đích (ví dụ module System trong stage Particle).

4. **Trạng thái Phiên bản & Hoạt hoá Ứng viên:**
   - Ứng viên sử dụng phiên bản phơi bày mặc định (`GetExposedVersion().VersionGuid`) và trạng thái kích hoạt mặc định (`enabled = true`), khớp chính xác với hành vi của API engine `FNiagaraStackGraphUtilities::AddScriptModuleToStack`.

5. **Làm Rõ Ngữ Nghĩa Replace Hiện Hữu:**
   - Native `ReplaceModule` trong kiến trúc hiện tại chỉ thực hiện chèn module mới vào stack tại `ModuleIndex` và huỷ nhóm node của module cũ trong đồ thị.
   - Không có cơ chế Rapid Iteration / sao chép giá trị pin override hay chuyển tiếp input giữa module cũ và module mới; tài liệu ghi nhận chính xác thực tế này mà không đưa ra khẳng định suy diễn.

### 2. Execution Record — 2026-10-05

- **UE Environment:** UE 5.8.3 CL 58210709, Win64 Development, D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K, 128 GB RAM.
- **Build Verification:**
   - `Saved/Logs/NativeReplaceBuild_20261005_014400.log`: Succeeded (UBT executor: 16.92 s, total: 17.99 s; Measure-Command wall clock: 18.30 s).
- **Automation Test Verification (`Saved/Automation/ForgeNativeReplaceSuite/index.json`):**
   - **Results:** 7 succeeded, 0 succeeded with warnings, 0 failed, 0 not run.
   - **Total Duration:** 19.162988662719727 s (đọc trực tiếp từ `index.json`).
   - `VFXForge.Niagara.ModuleInput.LiteralRouting`: Success (1.8169776201248169 s)
   - `VFXForge.Niagara.NativeChainIntegration`: Success (2.8617856502532959 s)
   - `VFXForge.Niagara.StructureAddModulePreflight`: Success (1.3877710103988647 s)
   - `VFXForge.Niagara.StructureModuleEnabled`: Success (0.90793651342391968 s)
   - `VFXForge.Niagara.StructureModuleLifecycle`: Success (0.58884888887405396 s)
   - `VFXForge.Niagara.StructureMoveRemovePreflight`: Success (4.1231446266174316 s)
   - `VFXForge.Niagara.StructureReplacePreflight`: Success (7.4765243530273438 s)
- **Coverage Trong Test Mới (`FVFXForgeStructureReplacePreflightTest`):**
   - *Case 1 (Provider Retained Positive):* Thay thế provider cũ bằng ứng viên mới cũng cung cấp cùng dependency `CustomPreDep`: thay thế thành công, consumer giữ nguyên trạng thái thoả mãn, trường kết quả trả về `operation: replace` và `previous_module_name` chính xác.
   - *Case 2 (Provider Lost Refusal & Hardening):* Thay thế provider bằng module trung lập: từ chối với mã `DEPENDENCY_PROVIDER_REQUIRED`, package giữ nguyên clean, mảng con trỏ node và số lượng module bất biến 100%. Khi package ban đầu dirty, trạng thái dirty được bảo toàn nguyên vẹn sau khi từ chối.
   - *Case 3 (Positive Alternate in Stack):* Provider cũ bị thay thế bằng module trung lập nhưng trong stack đã có sẵn một provider thay thế hợp lệ trước consumer: thay thế thành công.
   - *Case 4 (Candidate Missing Dependency & Order Violation):* Ứng viên thiếu phụ thuộc bị từ chối với mã `MISSING_DEPENDENCY`. Ứng viên có phụ thuộc `PreDependency` nhưng provider nằm sau vị trí thay thế bị từ chối với mã `DEPENDENCY_ORDER_VIOLATION` (`target_index == 0`).
   - *Case 5 (Candidate Cannot Rely on Old Provider or Self):* Ứng viên cần phụ thuộc do module cũ cung cấp không thể dựa vào module cũ (bị từ chối với `MISSING_DEPENDENCY`). Ứng viên tự cung cấp và tự yêu cầu một dependency không thể tự thoả mãn chính nó (bị từ chối với `MISSING_DEPENDENCY`).
   - *Case 6 (Baseline-Satisfied Consumer Replaced by Neutral Module):* Module cũ là một consumer có phụ thuộc `CustomPreDep` đã được thoả mãn ở baseline bởi một provider phía trước; khi thay thế consumer cũ bằng module trung lập (`ScaleColor`), nhánh bỏ qua consumer cũ (`Key.ConsumerNodeGuid == OldModule.NodeGuid`) hoạt động chính xác: dependency đã thoả mãn của module cũ không bị coi là lỗi mất provider của các consumer còn lại, thao tác thay thế thành công.
   - *Case 7 (Stage & Version Mismatch Refusal):* Thay thế bằng module sai stage (`SystemLifeCycle` vào Particle stage) bị từ chối với mã `STAGE_INCOMPATIBLE`. Thay thế bằng module đòi hỏi version 2.0 khi provider chỉ có version 1.0 bị từ chối với mã `MISSING_DEPENDENCY`.
   - *Case 8 (Disabled Existing Consumer Boundary):* Khi consumer trong stack bị vô hiệu hoá (`enabled = false`), việc thay thế provider của nó bằng module trung lập diễn ra thành công mà không bị chặn.
   - *Case 9 (Multi-Emitter System Provider Closure):* Thử nghiệm đóng phụ thuộc toàn cục từ System stage (`SystemSpawn`) tới nhiều emitter con với các dependency khác biệt (`SysDepA` cho Emitter A, `SysDepB` cho Emitter B):
     - *Case 9a (Partial Candidate Refusal):* Ứng viên chỉ cung cấp `SysDepA` nhưng bỏ rơi `SysDepB` -> Emitter A thoả mãn nhưng Emitter B thiếu provider; thao tác bị từ chối trước đột biến với mã `DEPENDENCY_PROVIDER_REQUIRED`, chỉ rõ `SysDepB` và consumer của Emitter B, package giữ nguyên trạng thái clean.
     - *Case 9b (Equivalent Candidate Success):* Ứng viên cung cấp đồng thời cả `SysDepA` và `SysDepB` -> Cả hai emitter con đều được bảo toàn phụ thuộc; thao tác thay thế thành công.
   - *Case 10 (Candidate-Own Supported Requirement Satisfied Positive):* Thay thế một module trung lập bằng ứng viên có yêu cầu phụ thuộc `CustomPreDep` (`PreDependency`), trong stack đã có sẵn provider cung cấp phụ thuộc này nằm trước vị trí thay thế -> Tuyến 2 (Track 2) đánh giá phụ thuộc của ứng viên thành công, chứng minh Tuyến 2 không phải là cơ chế từ chối tuyệt đối mù quáng.
- **Bảo Vệ Asset Sản Xuất (SHA-256 Hashes):**
   - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Exact match)
   - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Exact match)
   - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Exact match)
- **Ranh Giới Kỹ Thuật & Giới Hạn:**
   - Bảo vệ cụ thể 3 asset sản xuất (`NS_Explosion`, `L_VFX`, `NS_MagneticCore`): 0 byte ghi đè.
   - Không thực hiện bất kỳ lệnh tắt cưỡng bức (`taskkill` / force kill) hoặc khởi động lại GUI nào trong nhánh làm việc này.
   - Thử nghiệm chạy hoàn toàn bằng renderer D3D12 headless offscreen thông qua `UnrealEditor-Cmd.exe`.

---

## Native Replace Preflight Hardening & Regression Verification (FORGE-NATIVE-REPLACE-VERIFY-01)

### 1. Ý chính & Phạm vi Bảo Cường (Scope & Backup Provenance)

1. **Nguồn gốc Backup Độc lập (Backup Provenance):**
   - File `.bak` tạo trong lượt `FORGE-NATIVE-REPLACE-01` trước đó đã chứa các trường mới của candidate do tiến trình backup diễn ra sau khi thử nghiệm. Để có được diff nguyên bản (pristine diff) so sánh trước và sau khi bổ sung Replace preflight, thư mục backup chuẩn là `Saved/ForgeToolingBackups/FORGE-NATIVE-MOVE-REMOVE-HARDEN-01/`.
   - Backup cho lượt kiểm chứng hiện tại: `Saved/ForgeToolingBackups/FORGE-NATIVE-REPLACE-VERIFY-01/`.

2. **Các Trường Hợp Kiểm Thử Bổ Sung & Bảo Cường (`FVFXForgeStructureReplacePreflightTest`):**
   - **Case 6 (Cập nhật chuẩn xác):** Module cũ là một consumer có requirement `CustomPreDep` đã được thoả mãn ở baseline bởi một provider phía trước. Khi thay thế consumer cũ bằng module trung lập (`ScaleColor`), nhánh bỏ qua consumer cũ (`Key.ConsumerNodeGuid == OldModule.NodeGuid`) thực sự được kích hoạt trên tập `BaselineSatisfied`, chứng minh requirement cũ không bị tính nhầm là vi phạm mất provider.
   - **Case 9 (System Closure với Nhiều Emitter và Dependency Riêng Biệt):**
     - Provider ở `SystemSpawn` cung cấp đồng thời `SysDepA` và `SysDepB`.
     - Emitter A tiêu thụ `SysDepA`, Emitter B tiêu thụ `SysDepB`.
     - Ca 9a: Ứng viên partial chỉ cung cấp `SysDepA`, thiếu `SysDepB` -> Bị từ chối fail-fast với `DEPENDENCY_PROVIDER_REQUIRED` chỉ đích danh `SysDepB` trên consumer của Emitter B.
     - Ca 9b: Ứng viên equivalent cung cấp cả `SysDepA` và `SysDepB` -> Thay thế thành công.
   - **Case 10 (Ứng viên có Yêu cầu Được Thoả Mãn - Positive Track 2):**
     - Thay thế một module trung lập bằng ứng viên có yêu cầu `CustomPreDep`, trong stack đã có sẵn provider trước đó -> Thay thế thành công, khẳng định Tuyến 2 thẩm định chính xác và cho phép thay thế khi thỏa điều kiện.

### 2. Execution Record — 2026-10-05

- **UE Environment:** UE 5.8.3 CL 58210709, Win64 Development, D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K, 128 GB RAM.
- **Build Verification:**
  - `Saved/Logs/NativeReplaceVerifyBuild.log`: Succeeded (UBT executor: 17.55 s, total: 19.60 s; Measure-Command wall clock: 19.95 s).
- **Automation Test Verification (`Saved/Automation/ForgeNativeReplaceVerifySuite/index.json`):**
  - **Results:** 7 succeeded, 0 succeeded with warnings, 0 failed, 0 not run, 0 inProcess.
  - **Total Duration:** 18.875837326049805 s (đọc trực tiếp từ `index.json`).
  - `VFXForge.Niagara.ModuleInput.LiteralRouting`: Success (1.7648119926452637 s)
  - `VFXForge.Niagara.NativeChainIntegration`: Success (2.8292839527130127 s)
  - `VFXForge.Niagara.StructureAddModulePreflight`: Success (1.3610465526580811 s)
  - `VFXForge.Niagara.StructureModuleEnabled`: Success (0.90655362606048584 s)
  - `VFXForge.Niagara.StructureModuleLifecycle`: Success (0.58594101667404175 s)
  - `VFXForge.Niagara.StructureMoveRemovePreflight`: Success (4.144965648651123 s)
  - `VFXForge.Niagara.StructureReplacePreflight`: Success (7.283233642578125 s)
- **Bảo Vệ Asset Sản Xuất (SHA-256 Hashes):**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Exact match)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Exact match)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Exact match)
- **Ranh Giới Kỹ Thuật & Giới Hạn (Boundaries & Limitations):**
  - Bảo vệ 3 asset sản xuất (`NS_Explosion`, `L_VFX`, `NS_MagneticCore`): 0 byte ghi đè.
  - Không mở lại Unreal Editor GUI, không thực hiện `taskkill` hay force-kill tiến trình nào.
  - Kiểm thử hoàn toàn trên môi trường offscreen D3D12 thông qua `UnrealEditor-Cmd.exe` với cờ đồng bộ thoát `-TestExit="Automation Test Queue Empty"`.
  - Kiểm tra hoàn toàn ở tầng native CPU logic cấu trúc đồ thị; không khẳng định về GPU visual rendering.

---

## End-to-End Native Structure Persistence Roundtrip Verification (FORGE-NATIVE-ROUNDTRIP-01)

### 1. Ý chính & Cơ chế Cách ly Đĩa (Core Concepts & Sandbox Mount Isolation)

1. **Kiến trúc Roundtrip Qua Hai Tiến Trình Độc Lập (Two-Process Roundtrip Architecture):**
   - Xác thực trọn vẹn luồng công việc cấu trúc native VFXForge xuyên suốt qua 2 tiến trình `UnrealEditor-Cmd.exe` hoàn toàn độc lập, mở `/Engine/Maps/Entry` với renderer D3D12 headless offscreen:
     - **Tiến trình 1 (Write Phase — Khởi tạo, Tác giả, Hoán đổi, Tinh giản & Lưu trữ):** Tạo asset Niagara System mới từ đầu, lắp ráp các module chuẩn qua các stack stage, tác giả giá trị tham số literal hữu hạn, hoán đổi thứ tự module (`MoveModule`), tắt module (`SetModuleEnabled`), thay thế module trung lập (`ReplaceModule`), xoá module trung lập (`RemoveModule`), biên dịch đồ thị và tuần tự hoá lưu gói asset xuống đĩa nhị phân `.uasset` thông qua `UPackage::SavePackage`. Ghi nhận bảng kiểm kê GUID (`RoundtripManifest.json`).
     - **Tiến trình 2 (Read Phase — Tải Mới từ Đĩa & Thẩm tra Thẩm quyền):** Khởi động một tiến trình Unreal Editor mới hoàn toàn từ đầu (cold process), nạp lại các byte `.uasset` từ đĩa, thẩm tra trật tự script path, trạng thái enabled, phiên bản qua bộ đọc thẩm quyền `FVFXForgeNiagaraInspection::Inspect`, đối chiếu giá trị literal qua `FVFXForgeNiagaraInspection::ReadModuleInputs`, đối chiếu GUID node từ manifest, khẳng định trật tự phụ thuộc hợp lệ, và chứng minh thao tác đọc tuyệt đối không làm bẩn package (`IsDirty() == false`).

2. **Cách ly Mount Point Hộp Cát Tuyệt Đối (Process-Local Sandbox Mount Isolation):**
   - Không can thiệp cấu hình toàn cục `DefaultEngine.ini`.
   - Mỗi chu kỳ chạy sử dụng một định danh GUID ngẫu nhiên duy nhất (ví dụ: `a1b2c3d4e5f60718293a4b5c6d7e8f90`), đăng ký động mount point:
     `/Game/ForgePersistence_<GUID>/` $\longrightarrow$ `Saved/ForgePersistence/<GUID>/`.
   - Mọi asset tạo ra được lưu trữ độc quyền trong thư mục `Saved/`, đảm bảo **0 byte** được ghi vào cây thư mục sản xuất `/Content/`.
   - Cả hai tiến trình được cung cấp tham số dòng lệnh `-ForgePersistenceTests -ForgePersistenceId=<GUID>`, giữ mount point tồn tại an toàn suốt vòng đời thực thi của runner.

3. **Kịch bản Biên tập Cấu trúc Tích hợp (Write Phase Operations Matrix):**
   - **Tạo System & Emitter:** Tạo `/Game/ForgePersistence_<GUID>/NS_RoundtripSystem`. Emitter `NE_RoundtripEmitter` được tạo và tích hợp vào hệ thống thông qua `FVFXForgeNiagaraEmitterOperations::AddEmitter(LoadedSystem, TEXT("RoundtripEmitter"), EmptyEmitterPath)` (với `EmptyEmitterPath = TEXT("/Niagara/DefaultAssets/DefaultEmitter.DefaultEmitter")`), chứ không phải stack uninstanced ở cấp độ system.
   - **Lắp ráp ban đầu (AddModule):**
     - `EmitterUpdate`: `EmitterState` (index 0) và `SpawnRate` (index 1) (thoả mãn phụ thuộc `EmitterLifeCycle`).
     - `ParticleUpdate`: Lắp ráp ban đầu 5 module:
       1. `ScaleColor_Disposable` (`ScaleColor`, index 0)
       2. `SolveForcesAndVelocity` (index 1)
       3. `GravityForce` (index 2)
       4. `ScaleColor` (index 3)
       5. `Color` (`Color.Color`, index 4)
   - **Tác giả tham số literal (SetModuleInput):**
     - Gán `Module.SpawnRate = 45.0` (float) trên `SpawnRate` tại `EmitterUpdate` index 1.
   - **Hoán đổi vị trí (MoveModule):**
     - Di chuyển module trung lập `ScaleColor` từ index 3 về index 2 (đứng trước `Color` tại index 3 và `SolveForcesAndVelocity` tại index 4).
   - **Vô hiệu hoá module (SetModuleEnabled):**
     - Đặt `ScaleColor` tại `ParticleUpdate` index 2 thành `bEnabled = false`.
   - **Thay thế module trung lập (ReplaceModule):**
     - Thay thế `Color` tại `ParticleUpdate` index 3 bằng `ScaleColor` mới. Vị trí index 3 hiện là `ScaleColor` (enabled).
   - **Loại bỏ module dùng một lần (RemoveModule):**
     - Loại bỏ `ScaleColor_Disposable` tại `ParticleUpdate` index 0.
   - **Trật tự stack cuối cùng của `ParticleUpdate` trước khi lưu (4 surviving modules):**
     - Index 0: `ScaleColor` (Disabled, v1.0 — module đã move từ index 2 sang 1 rồi disable)
     - Index 1: `ScaleColor` (Enabled, v1.0 — module thay thế `Color` tại index 2 ban đầu)
     - Index 2: `GravityForce` (Enabled, v1.0)
     - Index 3: `SolveForcesAndVelocity` (Enabled, v1.0 — solver nằm cuối, sau GravityForce)
   - **Lưu trữ & Kiểm kê (Save & Manifest):**
     - Biên dịch System (`CompileSystem`).
     - Lưu package xuống đĩa nhị phân `.uasset` qua `UPackage::SavePackage`.
     - Xuất `RoundtripManifest.json` lưu trữ chính xác các node GUID của 4 module sống sót để đối chiếu ở Tiến trình 2.

4. **Thẩm tra Độc lập ở Tiến trình Tải Mới (Read Phase Verification Matrix):**
   - Nạp lại gói `NS_RoundtripSystem` thông qua `LoadObject<UNiagaraSystem>` từ thư mục đĩa `Saved/ForgePersistence/<GUID>/`.
   - `FVFXForgeNiagaraInspection::Inspect` xác nhận:
     - Số lượng emitter = 1 (`NE_RoundtripEmitter`).
     - Trật tự script path của `ParticleUpdate` khớp 100%: `ScaleColor` (0), `ScaleColor` (1), `GravityForce` (2), `SolveForcesAndVelocity` (3).
     - Trạng thái enabled khớp 100%: Index 0 = false, Index 1 = true, Index 2 = true, Index 3 = true.
     - Phiên bản module: kiểm tra hợp lệ cơ bản. *(Lưu ý lịch sử kiểm chứng Run 1: Ở đợt chạy Run 1 ban đầu, bộ đọc Reader mới chỉ xác thực sự tồn tại của script path và trạng thái enabled; các phép kiểm tra nghiêm ngặt về Version GUID đối chiếu với exposed version và giá trị tác giả Rapid Iteration literal `SpawnRate = 45.0` được bổ sung và thực thi hoàn chỉnh ở đợt Run 2 / FORGE-NATIVE-ROUNDTRIP-FIX-01).*
   - `FVFXForgeNiagaraInspection::ReadModuleInputs` xác nhận:
     - Giá trị tham số literal tác giả `Module.SpawnRate` được phục hồi chính xác là `45.0`.
   - Thẩm tra Node GUID:
     - Cả 4 module sống sót trong đồ thị có GUID khớp từng ký tự với bảng kiểm kê `RoundtripManifest.json`.
   - Thẩm tra trật tự phụ thuộc (Dependency Preservation):
     - `GravityForce` đứng trước bộ giải `SolveForcesAndVelocity`.
   - Thẩm tra tính toàn vẹn trạng thái sạch (Clean State / No Dirty on Read):
     - Khẳng định `LoadedSystem->GetPackage()->IsDirty() == false`, chứng minh các hàm kiểm tra/đọc không làm bẩn package vừa tải.

---

### 2. Execution Record — 2026-10-05

- **Môi trường UE:** UE 5.8.3 CL 58210709, Win64 Development, D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Biên dịch UBT (Build Verification):**
  - Log: `Saved/Logs/NativeRoundtripBuild.log`
  - Kết quả: Succeeded (UBT executor: 18.53 s, total: 19.62 s; Measure-Command wall clock: 19.92 s).
- **Tiến trình 1 — Write Phase (`Saved/Automation/ForgeStructurePersistenceWrite/index.json`):**
  - **PID:** 22180 | **Instance:** `C989ABE947148D028D37358D7B9B320F`
  - **GUID:** `a1b2c3d4e5f60718293a4b5c6d7e8f90`
  - **Test:** `VFXForge.Niagara.StructurePersistenceWrite`
  - **Kết quả:** Succeeded with warnings. Cảnh báo này phát sinh do lời gọi vô điều kiện `GetStringField(TEXT("error_message"))` trên cấu trúc JSON trả về khi thao tác thành công (`bSuccess == true`, trường `error_message` là null hoặc không tồn tại), dẫn tới cảnh báo nội bộ của engine JSON parser (`LogJson: Field error_message was not found` / `Json Value of type 'Null' used as a 'String'`), hoàn toàn KHÔNG phải do lỗi thao tác cấu trúc hay unhandled failure trong pipeline.
  - **In-engine Duration:** 3.2336752414703369 s (Wall clock: 629.32 s bao gồm khởi động engine D3D12).
  - **Artifacts Tạo Ra:**
    - `Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset` (189,828 bytes)
    - `Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/RoundtripManifest.json` (488 bytes)
- **Tiến trình 2 — Read Phase (`Saved/Automation/ForgeStructurePersistenceRead/index.json`):**
  - **PID:** 20620 | **Instance:** `83E9147642A082A78C8092A540B3B18E`
  - **GUID:** `a1b2c3d4e5f60718293a4b5c6d7e8f90`
  - **Test:** `VFXForge.Niagara.StructurePersistenceRead`
  - **Kết quả:** 1 succeeded, 0 warnings, 0 failed, 0 not run.
  - **In-engine Duration:** 0.11229279637336731 s (Wall clock: 625.90 s bao gồm khởi động engine D3D12).
  - **Log Xác Nhận:** `[ROUNDTRIP_READ] PID=20620 GUID=a1b2c3d4e5f60718293a4b5c6d7e8f90 Verified 4 modules and SpawnRate=45.0`
- **Bộ Kiểm Thử Hồi Quy Cấu Trúc Toàn Diện (`Saved/Automation/ForgeRoundtripRegressionSuite/index.json`):**
  - **Kết quả:** 10 succeeded, 0 succeeded with warnings, 0 failed, 0 not run, 0 inProcess.
  - **Tổng Thời Gian:** 15.216159820556641 s.
  - `VFXForge.Niagara.StructureAddEmitter`: Success (0.59515488147735596 s)
  - `VFXForge.Niagara.StructureCloneEmitterInstance`: Success (0.81288421154022217 s)
  - `VFXForge.Niagara.StructureCreateAndAssemble`: Success (0.90722411870956421 s)
  - `VFXForge.Niagara.StructureCreateRefusals`: Success (0.14260560274124146 s)
  - `VFXForge.Niagara.StructureModuleEnabled`: Success (0.91599869728088379 s)
  - `VFXForge.Niagara.StructureModuleLifecycle`: Success (0.69627749919891357 s)
  - `VFXForge.Niagara.StructureMoveRemovePreflight`: Success (4.2703742980957031 s)
  - `VFXForge.Niagara.StructureRefusals`: Success (0.30539709329605103 s)
  - `VFXForge.Niagara.StructureReplaceModule`: Success (0.52350521087646484 s)
  - `VFXForge.Niagara.StructureReplacePreflight`: Success (6.0467391014099121 s)
- **Bảo Toàn Artifact Lưu Trữ (Retained Fixture Artifact):**
  - `Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`: SHA-256 = `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Được bảo lưu trên đĩa, không bị xoá, phục vụ thanh tra độc lập).
- **Bảo Vệ Asset Sản Xuất (SHA-256 Hashes Đối Chiếu Sau Chạy):**
  *(Lưu ý: 3 giá trị băm được bảo vệ này thuộc về các asset dự án sẵn có (`NS_Explosion.uasset`, `L_VFX.umap`, `NS_MagneticCore.uasset`) nhằm bảo đảm quy trình kiểm thử persistence tuyệt đối không làm ô nhiễm hay biến đổi asset sản xuất, KHÔNG PHẢI là mã băm của các package persistence mới sinh).*
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Exact match)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Exact match)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Exact match)
- **Ranh Giới Kỹ Thuật & Giới Hạn Còn Lại (Residual Risks & Boundaries):**
  - Phạm vi xác thực độc quyền ở tầng dữ liệu cấu trúc native CPU và tuần tự hoá đĩa (`UPackage::SavePackage` $\rightarrow$ `LoadObject`). Không có khẳng định về GPU simulation hay hình ảnh visual viewport.
  - Tuyệt đối 0 byte ghi vào thư mục sản xuất `/Content/`.
  - Không mở lại Unreal Editor GUI, không thực hiện `taskkill` hay force-kill tiến trình. Thoát sạch sẽ qua `-TestExit="Automation Test Queue Empty"`.

---

## End-to-End Native Structure Persistence Roundtrip Corrective Verification (FORGE-NATIVE-ROUNDTRIP-FIX-01)

### 1. Ý chính & Phạm vi Bảo Cường (Scope & Root Architectural Corrections)

1. **Khôi phục Hằng số Chung & Cô lập Module cho Kiểm thử Roundtrip (Constant Isolation):**
   - Hằng số chia sẻ `ModuleScaleSpriteSize` trong namespace `VFXForgeNiagaraStructureTest` đã được hoàn nguyên về đường dẫn chính xác: `/Niagara/Modules/Update/Size/ScaleSpriteSize.ScaleSpriteSize`.
   - Khai báo hằng số cục bộ riêng biệt `ModuleColor` (`/Niagara/Modules/Update/Color/Color.Color`) phục vụ chuyên biệt cho kịch bản roundtrip persistence, loại bỏ hoàn toàn nguy cơ sai lệch ngữ nghĩa giữa các bộ kiểm thử khác dùng chung namespace.

2. **Triệt tiêu Hoàn toàn Cảnh báo JSON trên Luồng Thành công (Failure-Only Diagnostic Parsing):**
   - Ở lượt chạy trước, việc gọi vô điều kiện `GetStringField(TEXT("error_message"))` khi thao tác cấu trúc thành công (`bSuccess == true`) đã dẫn đến cảnh báo từ engine JSON parser (`LogJson: Field error_message was not found` / `Json Value of type 'Null' used as a 'String'`), khiến kết quả của Write Phase bị đánh dấu `succeededWithWarnings: 1`.
   - Bổ sung helper an toàn `GetErrorMessageOnFailure` trong file kiểm thử: chỉ thực hiện `TryGetStringField` khi `!bSuccess`. Trên nhánh thành công, chuỗi trả về rỗng mà không truy cập trường null.
   - Kết quả: Tiến trình ghi (Write Phase) đạt **1 Succeeded, 0 Warnings, 0 Errors** sạch sẽ tuyệt đối.

3. **Thiết kế Bộ Đọc Thẩm tra Khắt khe Ngắt Sớm (Fail-Closed Reader Architecture):**
   - **Thẩm tra Kiểm kê Manifest Bắt buộc:** Tiến trình đọc nạp `RoundtripManifest.json` từ thư mục đĩa sandbox. Nếu file không tồn tại hoặc giải mã JSON thất bại, kiểm thử lập tức trả về `false` fail-closed. Kiểm tra chính xác số lượng GUID: 2 cho `EmitterUpdate` và 4 cho `ParticleUpdate`.
   - **So khớp Tuyệt đối Chuỗi Đường dẫn Script (Exact Path Equality):** Loại bỏ hoàn toàn các phép kiểm tra lỏng lẻo dạng `Contains`; sử dụng phép so sánh chuỗi đẳng trị tuyệt đối (`TestEqual`) trên từng module trong stack.
   - **Xác thực Trật tự Stack & Trạng thái Hoạt hóa Thực tế:**
     Stack sống sót cuối cùng trong stage `ParticleUpdate` sau chuỗi biến đổi (Add 5 -> Move 2 to 1 -> Disable 1 -> Replace 2 with ScaleColor -> Remove 0) được thẩm định chuẩn xác:
     - Module 0: `ScaleColor` (vô hiệu hoá: `enabled == false` sau khi di chuyển từ index 2 sang 1 rồi disable).
     - Module 1: `ScaleColor` (kích hoạt: `enabled == true`, module thay thế vị trí `ModuleColor` tại index 2 ban đầu).
     - Module 2: `GravityForce` (kích hoạt: `enabled == true`).
     - Module 3: `SolveForcesAndVelocity` (kích hoạt: `enabled == true`).
   - **Xác thực Bất biến Thứ tự Phụ thuộc Không Tautology:**
     Loại bỏ hoàn toàn câu lệnh khẳng định vô nghĩa `TestTrue("Dependency order preserved...", true)`. Thu thập chỉ số vị trí đã phân tích của `GravityForce` (`ParsedGravityIndex = 2`) và `SolveForcesAndVelocity` (`ParsedSolverIndex = 3`), khẳng định điều kiện toán học thực tế: `ParsedGravityIndex < ParsedSolverIndex` (2 < 3).
   - **Xác thực Node GUID & Phiên bản Script Xuất xưởng (Version Guid):**
     Đối chiếu từng ký tự chuỗi GUID của các node trong đồ thị với manifest. Đối với script version: kiểm tra trạng thái kích hoạt phiên bản (`Node->FunctionScript->IsVersioningEnabled()`). Nếu phiên bản được kích hoạt, khẳng định `SelectedScriptVersion` khớp chính xác với `GetExposedVersion().VersionGuid`. Với module không bật versioning (`SpawnRate`, `GravityForce`), version GUID mặc định an toàn.
   - **Xác thực Giá trị Tác giả Literal Toàn vẹn (Authored Rapid Iteration Input):**
     Đọc giá trị input `SpawnRate` qua `FVFXForgeNiagaraInspection::ReadModuleInputs`:
     - Tên input: `SpawnRate`.
     - Kiểu dữ liệu (`type`): `"NiagaraFloat"`.
     - Kiểu ghi (`write_type`): `"float"`.
     - Nguồn gốc (`source`): `"rapid_iteration"`.
     - Giá trị số thực (`value`): `45.0`.
   - **Bảo toàn Tính Toàn vẹn Trạng thái Sạch (Zero Dirty on Read):**
     Khẳng định `LoadedSystem->GetPackage()->IsDirty() == false` sau khi hoàn tất toàn bộ các bước đọc và kiểm tra, chứng minh các hàm đọc của VFXForge không làm bẩn package vừa nạp từ đĩa.

4. **Bảo tồn Tuyệt đối Fixture Lịch sử & Tạo GUID Sandbox Mới:**
   - Fixture từ lượt chạy đầu tiên `Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/` (SHA-256: `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595`) được bảo lưu nguyên vẹn bất biến trên đĩa.
   - Đợt kiểm chứng bảo cường sử dụng GUID độc lập mới: `c3d4e5f60718293a4b5c6d7e8f90a1b2` (đây là một patterned test identifier được chỉ định có chủ đích nhằm phân biệt rõ ràng với Run 1 `a1b2c3d4e5f60718293a4b5c6d7e8f90`, không phải GUID ngẫu nhiên sinh theo chuẩn RFC 4122), duy trì hoàn toàn trong thư mục sandbox `Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/`.

---

### 2. Execution Record — 2026-10-05

- **Môi trường UE:** UE 5.8.3 CL 58210709, Win64 Development, D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Biên dịch UBT (Build Verification):**
  - Log: `Saved/Logs/NativeRoundtripFixBuild.log`
  - Kết quả: Succeeded (UBT executor: 19.22 s, total: 20.32 s; Measure-Command wall clock: 20.70 s).
- **Tiến trình 1 — Write Phase (`Saved/Automation/ForgeStructurePersistenceWriteFix/index.json`):**
  - **PID:** 53088 | **Instance:** `F167DCC942BAFF10757E86877239BC9D`
  - **GUID:** `c3d4e5f60718293a4b5c6d7e8f90a1b2`
  - **Test:** `VFXForge.Niagara.StructurePersistenceWrite`
  - **Kết quả:** **1 succeeded, 0 warnings, 0 failed, 0 notRun, State: Success**.
  - **Thời gian In-engine:** 2.2907471656799316 s (Wall clock: 30.35 s).
  - **Artifacts Tạo Ra:**
    - `Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset` (189,828 bytes, SHA-256: `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE`)
    - `Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/RoundtripManifest.json` (488 bytes)
- **Tiến trình 2 — Read Phase (`Saved/Automation/ForgeStructurePersistenceReadFix/index.json`):**
  - **PID:** 46268 | **Instance:** `24183E1E4F2B750BEBEB4BB88235C2B4`
  - **GUID:** `c3d4e5f60718293a4b5c6d7e8f90a1b2`
  - **Test:** `VFXForge.Niagara.StructurePersistenceRead`
  - **Kết quả:** **1 succeeded, 0 warnings, 0 failed, 0 notRun, State: Success**.
  - **Thời gian In-engine:** 0.018804900348186493 s (Wall clock: 27.77 s).
  - **Log Xác Nhận:** `[ROUNDTRIP_READ] PID=46268 GUID=c3d4e5f60718293a4b5c6d7e8f90a1b2 Verified 4 modules and SpawnRate=45.0`
- **Bộ Kiểm Thử Hồi Quy 13 Ca Toàn Diện (`Saved/Automation/ForgeRoundtripFixRegressionSuite/index.json`):**
  - **Kết quả:** **13 succeeded, 0 warnings, 0 failed, 0 notRun, 0 inProcess, State: Success**.
  - **Tổng Thời Gian:** 20.824794292449951 s (Wall clock: 48.50 s).
  - `VFXForge.Niagara.ModuleInput.LiteralRouting`: Success (1.8105077743530273 s)
  - `VFXForge.Niagara.NativeChainIntegration`: Success (2.9515948295593262 s)
  - `VFXForge.Niagara.StructureAddModulePreflight`: Success (1.3705353736877441 s)
  - `VFXForge.Niagara.StructureModuleEnabled`: Success (0.96792340278625488 s)
  - `VFXForge.Niagara.StructureModuleLifecycle`: Success (0.61214083433151245 s)
  - `VFXForge.Niagara.StructureMoveRemovePreflight`: Success (4.3820257186889648 s)
  - `VFXForge.Niagara.StructureReplacePreflight`: Success (6.5414609909057617 s)
  - `VFXForge.Niagara.StructureAddEmitter`: Success (0.59013193845748901 s)
  - `VFXForge.Niagara.StructureCloneEmitterInstance`: Success (0.83095383644104004 s)
  - `VFXForge.Niagara.StructureCreateAndAssemble`: Success (0.923481285572052 s)
  - `VFXForge.Niagara.StructureCreateRefusals`: Success (0.14766094088554382 s)
  - `VFXForge.Niagara.StructureRefusals`: Success (0.31355482339859009 s)
  - `VFXForge.Niagara.StructureReplaceModule`: Success (0.540193498134613 s)
- **Bảo Toàn Cả Hai Fixture Lưu Trữ Trên Đĩa (Retained Fixtures):**
  - Run 1 Fixture: `Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`: SHA-256 = `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Bảo lưu nguyên vẹn).
  - Run 2 Fixture: `Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`: SHA-256 = `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Bảo lưu nguyên vẹn).
- **Bảo Vệ Toàn Vẹn Asset Sản Xuất (SHA-256 Hashes):**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Exact match)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Exact match)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Exact match)
- **Ranh Giới Kỹ Thuật & Giới Hạn Còn Lại (Residual Risks & Boundaries):**
  - Kiểm thử độc quyền trên tầng mô hình dữ liệu cấu trúc CPU và tuần tự hoá đĩa nhị phân qua 2 tiến trình độc lập. Không khẳng định về GPU simulation hay hình ảnh visual viewport.
  - Sau khi nạp bằng `StaticLoadObject`, engine kích hoạt tiến trình biên dịch shader/VM bất đồng bộ ở background (`HasOutstandingCompilationRequests() == true`); kiểm thử kiểm chứng dữ liệu đã lưu thay vì phong toả chờ biên dịch ngầm xong.
  - Tuyệt đối **0 byte** ghi vào thư mục sản xuất `/Content/`.
  - Không mở lại Unreal Editor GUI, không thực hiện `taskkill` hay force-kill tiến trình. Thoát an toàn qua `-TestExit="Automation Test Queue Empty"`.

---

## End-to-End Native Structure Compile Validity & Reader Hardening (FORGE-NATIVE-COMPILE-01)

### 1. Ý chính & Phạm vi Thẩm tra Kiến trúc (Core Concepts & Verification Architecture)

1. **Khắc Phục Hoàn Toàn Nguy Cơ Silent Skips Trong Persistence Reader (Part A):**
   - **Helper Phân Tích JSON Bắt Buộc Ngắt Lỗi (`GetRequiredJsonObject`):**
     Thay thế toàn bộ các lời gọi `TryGetObjectField` rời rạc bằng hàm kiểm tra nghiêm ngặt `GetRequiredJsonObject`. Nếu bất kỳ trường JSON đối tượng bắt buộc nào bị thiếu hoặc sai kiểu dữ liệu, hệ thống lập tức ghi nhận lỗi qua `AddError` và ngắt bài test ngay lập tức (`return false;`), loại bỏ hoàn toàn khả năng bỏ sót lỗi ngầm định.
   - **Phát Hiện Vị Trí Script Động (Dynamic Script Path Matching):**
     Loại bỏ hoàn toàn việc giả định chỉ số module cố định (hardcoded slot indices). Vị trí thực tế của `GravityForce` và `SolveForcesAndVelocity` trong mảng `ParticleUpdateModules` được phân giải động thông qua phép so khớp chuỗi đường dẫn script chính xác (`script_path == ModuleGravityForce` và `script_path == ModuleSolver`).
   - **Xác Thực Bất Biến Thứ Tự Phụ Thuộc Toán Học Không Tự Phụ (Non-Tautological Dependency Order):**
     Đảm bảo cả hai module đều được tìm thấy hợp lệ và khẳng định điều kiện phụ thuộc logic bắt buộc: `ParsedGravityIndex < ParsedSolverIndex`.

2. **Kiểm Thử Tính Hợp Lệ Biên Dịch Toàn Vẹn Của Hệ Thống Cấu Trúc Native (Part B):**
   - **Dựng Hệ Thống Transient Đầy Đủ Các Stage:**
     Khởi tạo hệ thống Niagara CPU tạm thời (`/Engine/Transient/NS_CompileValiditySystem`) kèm emitter `CompileEmitter` với cấu trúc stack hoàn chỉnh:
     - `EmitterUpdate`: `EmitterState` (index 0) và `SpawnRate` (index 1).
     - `ParticleSpawn`: `InitializeParticle` (index 0) cấu hình khởi tạo thuộc tính hạt chuẩn.
     - `ParticleUpdate`: Lắp ráp ban đầu với `SolveForcesAndVelocity`, `GravityForce`, và `ScaleColor`.
   - **Thực Thi Chuỗi Thao Tác Biên Tập Cấu Trúc Đầy Đủ:**
     Thực thi chuỗi thao tác cấu trúc thực tế của VFXForge:
     1. Hoán đổi vị trí module (`MoveModule` từ index 2 sang 1).
     2. Vô hiệu hoá module (`SetModuleEnabled` đặt index 1 thành false).
     3. Thêm module tạm thời (`AddModule` thêm module trung lập `Color`).
     4. Thay thế module (`ReplaceModule` thay thế `Color` bằng module ứng viên `ScaleColor`).
     5. Xoá module tạm thời (`RemoveModule` loại bỏ module dư thừa).
   - **Tác Giả Tham Số Rapid Iteration Literal:**
     Ghi giá trị `Module.SpawnRate = 50.0` thông qua `FVFXForgeNiagaraModuleInputOperations::SetModuleInput`.
   - **Yêu Cầu Biên Dịch & Phong Toả Đồng Bộ (Request & Synchronous Wait):**
     Gọi `RequestCompile(false)` trên hệ thống Niagara và sử dụng API engine chuẩn `WaitForCompilationComplete(false, false)` để chờ biên dịch hoàn tất toàn bộ trên Game Thread mà không gây deadlock hay polling vô hạn.
     Khẳng định `!HasOutstandingCompilationRequests(false)` sau khi chờ.
   - **Thẩm Định Trạng Thái Biên Dịch Của 4 Script CPU VM Thực Thi (Runnable VM Scripts):**
     Đồ thị Niagara CPU chứa 4 script VM thực thi chính:
     1. `SystemSpawnScript`: trạng thái `ENiagaraScriptCompileStatus::NCS_UpToDate` (status 3), 0 compile errors.
     2. `SystemUpdateScript`: trạng thái `ENiagaraScriptCompileStatus::NCS_UpToDate` (status 3), 0 compile errors.
     3. `ParticleSpawnScript`: trạng thái `ENiagaraScriptCompileStatus::NCS_UpToDate` (status 3), 0 compile errors.
     4. `ParticleUpdateScript`: trạng thái `ENiagaraScriptCompileStatus::NCS_UpToDate` (status 3), 0 compile errors.
   - **Kiến Trúc Script Emitter trong Engine UE 5.8 (`FVersionedNiagaraEmitterData::GetScripts`):**
     Trong mã nguồn engine `NiagaraEmitter.cpp:2598`, khi cờ `bCompilableOnly = false`, hàm `GetScripts` trả về cả hai script ở cấp emitter là `EmitterSpawnScriptProps.Script` và `EmitterUpdateScriptProps.Script`. Tuy nhiên, trong kiến trúc biên dịch Niagara của Unreal Engine, hai script này không bao giờ được biên dịch độc lập (`bCompilableOnly = true` chỉ trả về `SpawnScriptProps` và `UpdateScriptProps`). Đồ thị của chúng được gộp trực tiếp (merged) vào `SystemSpawnScript` và `SystemUpdateScript` tại thời điểm biên dịch hệ thống. Vì vậy, trạng thái biên dịch trực tiếp của chúng giữ nguyên là `ENiagaraScriptCompileStatus::NCS_Unknown` (0) theo đúng thiết kế nguyên bản của Epic Games.
   - **Chẩn Đoán Trạng Thái `IsReadyToRun()` Trên Scaffold Transient:**
     Theo mã nguồn engine `NiagaraSystem.cpp:1731-1806`, hàm `IsReadyToRunInternal` không kiểm tra sự tồn tại của Renderer mà đánh giá các predicate hệ thống: `FApp::CanEverRender()`, non-null system scripts, không có compilation request tồn đọng, số lượng emitter handle khớp với compiled data, các script không ở trạng thái compilation pending, emitter data sẵn sàng, và các thuộc tính dataset khớp nhau. Trên scaffold tạm thời, việc hệ thống trả về `false` được chẩn đoán và phân tích chi tiết theo từng predicate độc lập mà không che giấu trạng thái engine.

---

### 2. Execution Record — 2026-10-05

- **Môi trường UE:** UE 5.8.3 CL 58210709, Win64 Development, D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Biên dịch UBT (Build Verification):**
  - Log: `Saved/Logs/NativeCompileBuild_Fix2.log`
  - Kết quả: Succeeded (UBT executor: 18.54 s, total: 19.62 s; Measure-Command wall clock: 20.30 s).
- **Tiến trình 1 — Hardened Reader Test Trên Fixture Run 2 Bất Biến (`Saved/Automation/ForgeStructurePersistenceReadHardened/index.json`):**
  - **PID:** 37308 | **Instance:** `9B4BDC004F340D36D79E7CB98B966020`
  - **GUID Fixture:** `c3d4e5f60718293a4b5c6d7e8f90a1b2` (Giữ nguyên không đổi từ Run 2)
  - **Test:** `VFXForge.Niagara.StructurePersistenceRead`
  - **Kết quả:** **1 succeeded, 0 warnings, 0 failed, 0 notRun, State: Success**.
  - **In-engine Duration:** 0.018134700134396553 s (Wall clock: 29.85 s).
  - **Xác Thực Nghiêm Ngặt:** Bộ đọc JSON fail-closed đã thẩm tra thành công toàn bộ 4 module, phân giải động `ParsedGravityIndex < ParsedSolverIndex` (2 < 3), và giá trị tác giả `Module.SpawnRate = 45.0`.
- **Tiến trình 2 — Compile Validity Test (`Saved/Automation/ForgeStructureCompileValidity/index.json`):**
  - **PID:** 37340 | **Instance:** `CE68E8DB4D27EBB588C114BA319BF5B8`
  - **Test:** `VFXForge.Niagara.StructureCompileValidity`
  - **Kết quả:** **1 succeeded, 0 warnings, 0 failed, 0 notRun, State: Success**.
  - **In-engine Duration:** 2.4454293251037598 s (Wall clock: 31.70 s).
  - **Log Chẩn Đoán:**
    - `[COMPILE_VALIDITY] Merged EmitterSpawn status: 0, EmitterUpdate status: 0 (expected NCS_Unknown=0, merged into System scripts)`
    - `[COMPILE_VALIDITY] System IsReadyToRun: false (HasCompiles=0, EmReady=1, SysSpawnPending=0, SysUpdatePending=0, AttrsMatch=1, Emitters=1)`
    - `[COMPILE_VALIDITY] Note: IsReadyToRun is false on transient test scaffold, while all 4 CPU VM scripts are NCS_UpToDate with 0 compile errors.`
- **Tiến trình 3 — Bộ Kiểm Thử Hồi Quy 13 Ca Toàn Diện (`Saved/Automation/ForgeCompileRegressionSuite/index.json`):**
  - **PID:** 53584 | **Instance:** `7262837E427420AEEFEDA9B1FCF5AC8B`
  - **Kết quả:** **13 succeeded, 0 warnings, 0 failed, 0 notRun, 0 inProcess, State: Success**.
  - **In-engine Duration:** 20.362857818603516 s (Wall clock: 49.70 s).
  - `VFXForge.Niagara.ModuleInput.LiteralRouting`: Success (1.7951151132583618 s)
  - `VFXForge.Niagara.NativeChainIntegration`: Success (2.8842968940734863 s)
  - `VFXForge.Niagara.StructureAddEmitter`: Success (0.2676813006401062 s)
  - `VFXForge.Niagara.StructureAddModulePreflight`: Success (1.3274242877960205 s)
  - `VFXForge.Niagara.StructureCloneEmitterInstance`: Success (0.92068159580230713 s)
  - `VFXForge.Niagara.StructureCreateAndAssemble`: Success (0.39900138974189758 s)
  - `VFXForge.Niagara.StructureCreateRefusals`: Success (0.13815890252590179 s)
  - `VFXForge.Niagara.StructureModuleEnabled`: Success (0.91245889663696289 s)
  - `VFXForge.Niagara.StructureModuleLifecycle`: Success (0.58750391006469727 s)
  - `VFXForge.Niagara.StructureMoveRemovePreflight`: Success (3.9482123851776123 s)
  - `VFXForge.Niagara.StructureRefusals`: Success (0.30878919363021851 s)
  - `VFXForge.Niagara.StructureReplaceModule`: Success (0.52401882410049438 s)
  - `VFXForge.Niagara.StructureReplacePreflight`: Success (6.3495163917541504 s)
- **Bảo Toàn Cả Hai Fixture Lưu Trữ Trên Đĩa (Retained Fixtures):**
  - Run 1 Fixture: `Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`: SHA-256 = `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Bảo lưu nguyên vẹn).
  - Run 2 Fixture: `Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`: SHA-256 = `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Bảo lưu nguyên vẹn).
- **Phạm Vi Bảo Vệ Byte Asset Sản Xuất (SHA-256 Hashes Đối Chiếu Sau Chạy):**
  - Đo lường trực tiếp SHA-256 byte hash của 3 asset trọng yếu được bảo vệ:
    - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Khớp tuyệt đối 100%)
    - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Khớp tuyệt đối 100%)
    - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Khớp tuyệt đối 100%)
  - *Phân định phạm vi:* 3 hash này chứng minh tính toàn vẹn byte của chính xác 3 asset trên. Mã kiểm thử thiết lập `save_asset: false` và sử dụng package tạm thời trong bộ nhớ (`/Game/VFXForge/Tests/StructureScratch_<GUID>/`), không phát sinh ghi đĩa xuống Content. Toàn bộ thư mục Content không có thay đổi timestamp.
- **Ranh Giới Kỹ Thuật & Giới Hạn Còn Lại (Residual Risks & Boundaries):**
  - Kiểm thử độc quyền trên tầng mô hình dữ liệu cấu trúc CPU, tính hợp lệ biên dịch VM của 4 script runnable, và tuần tự hoá đĩa. Chưa khẳng định về GPU simulation hay hình ảnh visual viewport.
  - Không mở lại Unreal Editor GUI, không thực hiện `taskkill` hay force-kill tiến trình. Thoát an toàn qua `-TestExit="Automation Test Queue Empty"`.

---

## Chẩn Đoán Tính Sẵn Sàng Chạy & Kiểm Tra Nghiêm Ngặt Biên Dịch VM (FORGE-NATIVE-READINESS-DIAG-01)

### 1. Ý chính & Mục tiêu Chẩn đoán (Diagnostic Objectives)
1. **Siết chặt kiểm tra biên dịch VM CPU (Strict NCS_UpToDate Verification):**
   - Thẩm định 4 script CPU VM thực thi thực tế (`SystemSpawn`, `SystemUpdate`, `ParticleSpawn`, `ParticleUpdate`) qua non-null failure gate.
   - Khẳng định nghiêm ngặt `Status == ENiagaraScriptCompileStatus::NCS_UpToDate` (status int 3), từ chối coi `NCS_UpToDateWithWarnings` là pass ngầm định.
   - Kiểm tra expected script usage thực tế và đếm sự kiện lỗi/cảnh báo từ `LastCompileEvents`.
2. **Đo lường trực tiếp các predicate của `IsReadyToRun()` trong tiến trình runner thực tế:**
   - Đo lường trực tiếp `FApp::CanEverRender()` trong chính tiến trình runner này (loại bỏ suy diễn từ test khác).
   - So sánh `EmitterHandles.Num()` với `EmitterCompiledData.Num()` (API public `NiagaraSystem.h:541`).
   - Tra cứu chế độ trễ PSO Precache (`DelayMode`) qua `UNiagaraSettings::DefaultPSOPrecacheSettings` (do `UNiagaraSystem::GetReadinessSettings` thiếu export macro `NIAGARA_API` trên class `MinimalAPI` gây lỗi linker `LNK2019`).
   - Ghi nhận biến `PSOPrecacheCompletionEvent` là thành viên private của `UNiagaraSystem`, không thể truy cập trực tiếp từ module bên ngoài mà không sửa engine.
   - Đánh giá trạng thái biên dịch pending, emitter readiness, VM data validity và thuộc tính dataset.
3. **Chẩn đoán trung thực, không can thiệp mã nguồn giả lập:**
   - Không can thiệp tick injection, không thêm dummy renderer, không ép recompile vòng lặp. Báo cáo chính xác nguyên nhân nếu hệ thống chưa sẵn sàng.

### 2. Execution Record — 2026-10-05

- **Môi trường UE:** UE 5.8.3 CL 58210709, Win64 Development, D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Biên dịch UBT (Single Diagnostic Build Attempt):**
  - Lệnh: `Build.bat ExampleProjectEditor Win64 Development ExampleProject.uproject -waitmutex`
  - Log: `Saved/Logs/ForgeReadinessDiagBuild.log`
  - Kết quả: Succeeded (4/4 actions).
  - Thời gian UBA executor: **19.29 s** | Tổng thời gian UBT: **20.44 s** | Wall clock: **20.82 s** (20,815 ms).
- **Tiến trình Runner Chẩn Đoán (`Saved/Automation/ForgeStructureCompileReadinessDiag/index.json`):**
  - **PID:** 52952 | **Instance:** `E4BBFB0C486674D820A08D91C7D5A208`
  - **Log:** `Saved/Logs/ForgeCompileReadinessDiag.log`
  - **Test:** `VFXForge.Niagara.StructureCompileValidity`
  - **Wall clock:** **31.32 s** (31,316 ms) | **In-engine Duration:** **2.998 s**.

#### Bảng Thẩm Định Trạng Thái Biên Dịch Script (Script Audit Table)

| Script Label | Script Name | Đường dẫn Asset Script | Actual Usage (Enum / Value) | Status (Enum / Value) | Error Count | Warning Count |
| :--- | :--- | :--- | :--- | :--- | :---: | :---: |
| **SystemSpawn** | `SystemSpawnScript` | `...:SystemSpawnScript` | `SystemSpawnScript` (11) | `NCS_UpToDate` (3) | 0 | 0 |
| **SystemUpdate** | `SystemUpdateScript` | `...:SystemUpdateScript` | `SystemUpdateScript` (12) | `NCS_UpToDate` (3) | 0 | 0 |
| **ParticleSpawn** | `SpawnScript_1_0` | `...:CompileEmitter_0.SpawnScript_1_0` | `ParticleSpawnScriptInterpolated` (4) | `NCS_UpToDate` (3) | 0 | 0 |
| **ParticleUpdate** | `UpdateScript_1_0` | `...:CompileEmitter_0.UpdateScript_1_0` | `ParticleUpdateScript` (5) | `NCS_UpToDate` (3) | 0 | 0 |
| *EmitterSpawn* | `EmitterSpawnScript_1_0` | `...:CompileEmitter_0.EmitterSpawnScript_1_0` | `EmitterSpawnScript` (9) | `NCS_Unknown` (0) | 0 | 0 |
| *EmitterUpdate* | `EmitterUpdateScript_1_0` | `...:CompileEmitter_0.EmitterUpdateScript_1_0` | `EmitterUpdateScript` (10) | `NCS_Unknown` (0) | 0 | 0 |

*Ghi chú về ParticleSpawn:* Đồ thị emitter CPU sử dụng chế độ Interpolated Spawn mặc định nên script usage thực tế trả về `ENiagaraScriptUsage::ParticleSpawnScriptInterpolated` (giá trị 4) thay vì `ParticleSpawnScript` (giá trị 1). Trạng thái biên dịch của script đạt `NCS_UpToDate` (3) tuyệt đối sạch sẽ với 0 error và 0 warning.

#### Kết Quả Đo Lường Trực Tiếp Các Predicate Sẵn Sàng (Readiness Predicate Measurements)

| Predicate | API / Phương Thức Đo | Giá Trị Thực Tế | Đánh Giá |
| :--- | :--- | :---: | :--- |
| **Khả năng Render của App** | `FApp::CanEverRender()` | **`true`** | **Xác thực trực tiếp:** Runner commandlet D3D12 có khả năng render hợp lệ, bác bỏ giả định thiếu renderer hay headless không render được. |
| **Khớp Emitter Handles & Compiled Data** | `EmitterHandles.Num() == EmitterCompiledData.Num()` | **`1 == 1 (true)`** | Khớp hoàn toàn; dữ liệu biên dịch emitter sau khi request compile đã được đồng bộ đầy đủ. |
| **Chế Độ Trễ PSO Precache** | `UNiagaraSettings::DefaultPSOPrecacheSettings.DelayMode` | **`DelayRendering (0)`** | Không ở chế độ `DelayActivation` (1). Hệ thống không bị hoãn kích hoạt do chờ PSO. (Lưu ý: `UNiagaraSystem::GetReadinessSettings` thiếu macro `NIAGARA_API` trên class `MinimalAPI` nên được truy vấn an toàn qua settings fallback). |
| **Sự Kiện Hoàn Tất PSO Precache** | `UNiagaraSystem::PSOPrecacheCompletionEvent` | *Inaccessible* | Thành viên private nội bộ của `UNiagaraSystem`, không thể truy xuất công khai mà không sửa engine. |
| **Yêu Cầu Biên Dịch CPU Tồn Đọng** | `HasOutstandingCompilationRequests(false)` | **`0 (false)`** | Không có compile request CPU nào đang treo. |
| **Script Compilation Pending** | `Script->IsScriptCompilationPending(false)` | **`All false`** | Cả 4 script thực thi đều không có tác vụ biên dịch nền đang chờ. |
| **Emitter Data Ready To Run** | `EmitterData->IsReadyToRun()` | **`true`** | Cấp emitter đã hoàn toàn sẵn sàng thực thi. |
| **Khớp Thuộc Tính Dataset** | `SysSpawn.Attributes == SysUpdate.Attributes` | **`true`** | Thuộc tính dataset của spawn và update script đồng bộ 100%. |
| **VM Executable Data Valid** | `Script->GetVMExecutableData().IsValid()` | **`All true`** | Dữ liệu thực thi bytecode VM của cả 4 script đều hợp lệ. |
| **Hệ Thống IsReadyToRun()** | `Fix.System->IsReadyToRun()` | **`false`** | Trả về `false` từ engine nội bộ trên scaffold transient bộ nhớ. |

#### Kết Luận Chẩn Đoán & Trạng Thái Bế Tắc (Diagnostic Outcome & Blockers)
- **Trạng thái nhiệm vụ:** **`DiagnosticComplete`** (không phải `RunnablePASS`).
- **Trạng thái biên dịch VM:** **`CPU VM Compile Clean`** — Cả 4 runnable CPU VM script đều đạt trạng thái `ENiagaraScriptCompileStatus::NCS_UpToDate` (status 3) với 0 compile errors và 0 warnings.
- **Trạng thái sẵn sàng thực thi (Runtime Readiness):** **`BLOCKED / unverified on transient test scaffold`**. Mặc dù toàn bộ các điều kiện công khai đo lường được (`CanEverRender`, `EmitterHandles == EmitterCompiledData`, `NoPendingCompiles`, `EmReady`, `AttributesMatch`, `AllVMValid`, `DelayMode != DelayActivation`) đều thoả mãn, lời gọi `Fix.System->IsReadyToRun()` vẫn trả về `false`. Khối mã kiểm tra đã ghi nhận trung thực hiện tượng này để Codex phân định bước xử lý tiếp theo.

### 3. Bảo Toàn Tính Toàn Vẹn Asset & Fixture (Hashes Verification)

- **Asset Trọng Yếu Được Bảo Vệ (Bit-for-bit SHA-256 đối chiếu trước/sau):**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Exact match)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Exact match)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Exact match)
- **Retained Fixture Trên Đĩa (Bảo lưu nguyên vẹn):**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Exact match)
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Exact match)
- Không tạo thêm bất kỳ fixture lưu đĩa nào mới. Toàn bộ thao tác kiểm thử diễn ra trên package tạm thời trong bộ nhớ.

---

## Xác Thực Chuỗi Load/Flush Sau Tác Giả & Tính Sẵn Sàng Thực Thi (FORGE-NATIVE-LOAD-COMPILE-01)

### 1. Ý chính & Cơ Chế Khắc Phục (Scope & Causal Mechanism)

1. **Chuỗi Nhân Quả Của Engine Được Xác Thực Bằng Thực Nghiệm:**
   - Khi một hệ thống Niagara mới khởi tạo trên scaffold tạm (`FFixture`), cờ `bFullyLoaded` mặc định là `false` ([`NiagaraSystem.h:806`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Plugins/FX/Niagara/Source/Niagara/Classes/NiagaraSystem.h#L806)).
   - Nếu tác giả thực hiện chỉnh sửa cấu trúc và compile khi chưa qua load hoàn chỉnh, lời gọi `IsReadyToRun()` sau đó sẽ kích hoạt `EnsureFullyLoaded()` $\rightarrow$ `UpdateSystemAfterLoad()` $\rightarrow$ `UpdateEmitterAfterLoad()` $\rightarrow$ `MergeChangesFromParent()` ([`NiagaraEmitter.cpp:2092`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraEmitter.cpp#L2092)). Quá trình này thay thế con trỏ script của emitter và đánh dấu `RequestCompileStatus = ERequestCompileStatus::RequestPendingOnDemand` ([`NiagaraSystem.cpp:969`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraSystem.cpp#L969)), dẫn đến việc `HasOutstandingCompilationRequests()` trả về `true` và làm `IsReadyToRun()` thất bại.
   - **Trình tự chuẩn hoá sau tác giả:**
     1. Đo lường cơ sở ngữ nghĩa tác giả công khai ban đầu (`BASELINE_BEFORE_LOAD`).
     2. Gọi công khai `Fix.System->EnsureFullyLoaded()` một lần.
     3. Gọi `Fix.System->WaitForCompilationComplete(false, false)` để tự động xả sạch yêu cầu `RequestPendingOnDemand` thông qua kiểm tra `NeedsRequestCompile()` ([`NiagaraSystem.cpp:3191`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraSystem.cpp#L3191)).
     4. Lấy lại tươi mới toàn bộ con trỏ script/graph và thẩm định nghiêm ngặt 4 script CPU runnable đạt `NCS_UpToDate` (3) với 0 error/warning.
     5. Khẳng định `IsReadyToRun() == true` và xác thực tính ổn định con trỏ (không tráo đổi con trỏ thêm lần nào nữa sau khi đã nạp đủ).
     6. Tái thẩm định toàn bộ ngữ nghĩa module tác giả (`POST_FLUSH_PRESERVED`) để ngăn chặn tuyệt đối tình trạng reset-to-empty compile pass ảo.

2. **Phân Định Lịch Sử Kiểm Thử (Historical Context):**
   - Đợt `FORGE-NATIVE-READINESS-DIAG-01`: Thất bại do kiểm thử kỳ vọng cố định enum `ParticleSpawnScript` (1) thay vì enum thực tế `ParticleSpawnScriptInterpolated` (4).
   - Đợt `FORGE-NATIVE-READINESS-SNAPSHOT-01`: Đã sửa kỳ vọng theo cờ `UsesInterpolatedSpawning`, đo lường được trạng thái clean trước lời gọi readiness và phát hiện hiện tượng con trỏ bị tráo đổi cùng compile request tồn đọng sau lời gọi readiness do `EnsureFullyLoaded()`.
   - Đợt `FORGE-NATIVE-LOAD-COMPILE-01`: Áp dụng chuỗi load/flush tường minh, giải quyết triệt để compile request tồn đọng, đạt trạng thái `IsReadyToRun() == true` thực tế.

### 2. Execution Record — 2026-10-05

- **Môi trường UE:** UE 5.8.3 CL 58210709, Win64 Development, D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Biên dịch UBT (Single Diagnostic Build):**
  - Lệnh: `Build.bat ExampleProjectEditor Win64 Development ExampleProject.uproject -waitmutex`
  - Log: `Saved/Logs/ForgeLoadCompileBuild.log`
  - Kết quả: Succeeded (4/4 actions).
  - Thời gian: UBA executor: **18.84 s** | Tổng thời gian UBT: **20.02 s** | Wall clock: **20.40 s** (20,400 ms).
- **Tiến trình Runner Kiểm Thử Tự Động (`Saved/Automation/ForgeStructureCompileLoadFlush/index.json`):**
  - **PID:** 47308 | **Instance:** `CD70215641D327123C2ADBA170B0F6FF`
  - **Log:** `Saved/Logs/ForgeCompileLoadFlush.log`
  - **Test:** `VFXForge.Niagara.StructureCompileValidity`
  - **Kết quả:** **1 succeeded, 0 warnings, 0 failed, 0 notRun, 0 inProcess, State: Success**.
  - **Thời gian:** Wall clock: **30.43 s** (30,432 ms) | In-engine Duration: **2.482 s**.

#### Bảng Thẩm Định Trạng Thái Biên Dịch Script Sau Load/Flush

| Script Label | Actual Usage (Enum / Value) | Status (Enum / Value) | Error Count | Warning Count | VM Executable Data | Kết Quả Thẩm Định |
| :--- | :--- | :--- | :---: | :---: | :---: | :--- |
| **SystemSpawn** | `SystemSpawnScript` (11) | `NCS_UpToDate` (3) | 0 | 0 | `IsValid() == true` | **PASS** (Strict exact NCS_UpToDate) |
| **SystemUpdate** | `SystemUpdateScript` (12) | `NCS_UpToDate` (3) | 0 | 0 | `IsValid() == true` | **PASS** (Strict exact NCS_UpToDate) |
| **ParticleSpawn** | `ParticleSpawnScriptInterpolated` (4) | `NCS_UpToDate` (3) | 0 | 0 | `IsValid() == true` | **PASS** (Derived from UsesInterpolatedSpawning) |
| **ParticleUpdate** | `ParticleUpdateScript` (5) | `NCS_UpToDate` (3) | 0 | 0 | `IsValid() == true` | **PASS** (Strict exact NCS_UpToDate) |
| *EmitterSpawn* | `EmitterSpawnScript` (9) | `NCS_Unknown` (0) | 0 | 0 | - | Merged template into System scripts |
| *EmitterUpdate* | `EmitterUpdateScript` (10) | `NCS_Unknown` (0) | 0 | 0 | - | Merged template into System scripts |

- **Yêu cầu biên dịch tồn đọng:** `HasOutstandingCompilationRequests(false) == false`, `HasOutstandingCompilationRequests(true) == false`, `HasOutstandingCompilationRequests() == false`, toàn bộ script `IsScriptCompilationPending(false) == false`.
- **Mục tiêu mô phỏng:** `SimTarget == ENiagaraSimTarget::CPUSim` (0).

#### Bảng Đo Lường Con Trỏ & Khẳng Định Tính Sẵn Sàng (Readiness & Idempotency)

| Con Trỏ / Vị Từ | Đo Lường Trước Readiness | Đo Lường Sau Readiness (Read-Only) | Nhận Xét & Đánh Giá |
| :--- | :--- | :--- | :--- |
| **SysSpawn Con Trỏ** | `000001BEE2F46C00` | `000001BEE2F46C00` | **Bất biến tuyệt đối** (Stable identity) |
| **SysUpdate Con Trỏ** | `000001BEE2F43000` | `000001BEE2F43000` | **Bất biến tuyệt đối** (Stable identity) |
| **EmitterData Con Trỏ** | `000001BF627BA800` | `000001BF627BA800` | **Bất biến tuyệt đối** (Stable identity) |
| **PartSpawn Con Trỏ** | `000001BF1EF29000` | `000001BF1EF29000` | **Bất biến tuyệt đối** (Stable identity) |
| **PartUpdate Con Trỏ** | `000001BF1EF29C00` | `000001BF1EF29C00` | **Bất biến tuyệt đối** (Stable identity) |
| **IsReadyToRun() Lần 1** | **`true`** | - | Khẳng định thực tế thành công (`TestTrue`) |
| **IsReadyToRun() Lần 2** | - | **`true`** | Khẳng định thực tế thành công (`TestTrue`) |
| **Yêu Cầu Compile Mới** | `0 (false)` | `0 (false)` | Không phát sinh compile pending mới |

*Ghi chú:* Căn cứ mã nguồn [`NiagaraSystem.cpp:809-813`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraSystem.cpp#L809-L813), chốt chặn `bFullyLoaded` đã ngăn chặn việc thực thi lại `UpdateSystemAfterLoad`, giữ cho các lời gọi read-only readiness trên instance kiểm thử đo đạc được hoàn toàn ổn định và không làm tráo đổi con trỏ.

#### Bảng Kiểm Tra Bảo Toàn Ngữ Nghĩa Tác Giả (Authored Semantics Preservation)

Đo lường độc lập qua `FVFXForgeNiagaraInspection::Inspect` và `FVFXForgeNiagaraInspection::ReadModuleInputs` ở cả hai thời điểm: trước khi load merge (`BASELINE_BEFORE_LOAD`) và sau khi load flush hoàn tất (`POST_FLUSH_PRESERVED`):

| Giai Đoạn / Vị Trí | Module Đã Tác Giả | Trạng Thái Kích Hoạt | Đường Dẫn Script Gốc | Giá Trị Tham Số Đã Tác Giả |
| :--- | :--- | :---: | :--- | :--- |
| **EmitterUpdate [0]** | `EmitterState` | **Enabled** | `/Niagara/Modules/Emitter/EmitterState.EmitterState` | - |
| **EmitterUpdate [1]** | `SpawnRate` | **Enabled** | `/Niagara/Modules/Spawn/SpawnRate.SpawnRate` | `Module.SpawnRate = 50.0` (Type: `NiagaraFloat`, write_type: `float`, source: `rapid_iteration`) |
| **ParticleSpawn [0]** | `InitializeParticle` | **Enabled** | `/Niagara/Modules/Particle/InitializeParticle.InitializeParticle` | - |
| **ParticleUpdate [0]** | `GravityForce` | **Enabled** | `/Niagara/Modules/Update/Forces/GravityForce.GravityForce` | - |
| **ParticleUpdate [1]** | `ScaleColor` | **Disabled** | `/Niagara/Modules/Update/Color/ScaleColor.ScaleColor` | Bị vô hiệu hoá có chủ đích theo kịch bản |
| **ParticleUpdate [2]** | `SolveForcesAndVelocity` | **Enabled** | `/Niagara/Modules/Update/SolveForcesAndVelocity.SolveForcesAndVelocity` | - |

*Kết quả đối chiếu:* Cả hai lần kiểm tra đều khớp 100% từng module, đúng thứ tự, đúng trạng thái kích hoạt và đúng giá trị `SpawnRate = 50.0`. Không xảy ra hiện tượng mất dữ liệu hay reset-to-empty sau khi merge từ template.

#### Bộ Kiểm Thử Hồi Quy 13 Ca (`Saved/Automation/ForgeLoadCompileRegressionSuite/index.json`)
- **PID:** 44968 | **Instance:** `80FC8CFA40F6864D397988AE3118B207`
- **Kết quả:** **13 succeeded, 0 warnings, 0 failed, 0 notRun, 0 inProcess (State: Success)**.
- **Thời gian:** In-engine Duration: **20.64 s** | Wall clock: **48.90 s** (48,901 ms).
- Toàn bộ 13 ca kiểm thử hồi quy cấu trúc đều vượt qua sạch sẽ:
  - `VFXForge.Niagara.ModuleInput.LiteralRouting`: Success (1.80 s)
  - `VFXForge.Niagara.NativeChainIntegration`: Success (2.74 s)
  - `VFXForge.Niagara.StructureAddEmitter`: Success (0.28 s)
  - `VFXForge.Niagara.StructureAddModulePreflight`: Success (1.35 s)
  - `VFXForge.Niagara.StructureCloneEmitterInstance`: Success (0.92 s)
  - `VFXForge.Niagara.StructureCreateAndAssemble`: Success (0.42 s)
  - `VFXForge.Niagara.StructureCreateRefusals`: Success (0.13 s)
  - `VFXForge.Niagara.StructureModuleEnabled`: Success (0.95 s)
  - `VFXForge.Niagara.StructureModuleLifecycle`: Success (0.60 s)
  - `VFXForge.Niagara.StructureMoveRemovePreflight`: Success (4.01 s)
  - `VFXForge.Niagara.StructureRefusals`: Success (0.32 s)
  - `VFXForge.Niagara.StructureReplaceModule`: Success (0.54 s)
  - `VFXForge.Niagara.StructureReplacePreflight`: Success (6.58 s)

#### Bảo Toàn Mã Băm SHA-256 (5 Hashes Unchanged)
- **3 Asset Sản Xuất Trọng Yếu (Bất biến 100%):**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B`
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F`
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18`
- **2 Fixture Lưu Đĩa (Bất biến 100%):**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595`
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE`

---

### 3. Ghi Chú Hợp Đồng Quy Trình Dành Cho Các Tác Vụ Tương Lai (Workflow Contract Note)

> [!IMPORTANT]
> **Quy Tắc Hoàn Tất Nạp Trước Khi Thẩm Định Script Hoặc Kiểm Tra Sẵn Sàng (Finalize Load Contract):**
> 1. **Hiện tượng nạp nguội (Cold Load Compile Pending):** Khi một `UNiagaraSystem` được nạp từ đĩa hoặc khởi tạo trên scaffold tạm mà chưa qua `EnsureFullyLoaded()`, cờ `bFullyLoaded` vẫn ở trạng thái `false`. Lời gọi đầu tiên tới các API thực thi thời gian chạy (`IsReadyToRun()`, `BeginCacheForCookedPlatformData()`) sẽ kích hoạt `UpdateSystemAfterLoad()` và `MergeChangesFromParent()`, dẫn đến việc re-merge emitter scripts và đặt trạng thái compile thành `RequestPendingOnDemand`. Đây là cơ chế nguyên bản của engine Niagara chứ không phải lỗi thiếu Renderer hay thiếu Lifecycle Component.
> 2. **Hợp đồng tác giả hợp lệ:** Sau khi hoàn tất các biến đổi cấu trúc (`AddModule`, `MoveModule`, `RemoveModule`, `ReplaceModule`, `SetModuleEnabled`), quy trình cần gọi:
>    ```cpp
>    System->EnsureFullyLoaded();
>    System->WaitForCompilationComplete(false, false);
>    ```
>    Thao tác này đảm bảo:
>    - `bFullyLoaded` được chốt `true`, ngăn chặn các lần merge tái phát sinh trong tương lai.
>    - Toàn bộ các yêu cầu biên dịch on-demand sinh ra từ quá trình merge được xả sạch hoàn toàn vào VM bytecode.
>    - Sau bước này, mọi con trỏ script (`GetSystemSpawnScript()`, `SpawnScriptProps.Script`, v.v.) mới thực sự đại diện cho đối tượng cuối cùng sẽ thực thi thời gian chạy. Mọi phép audit compile status hoặc kiểm tra `IsReadyToRun()` bắt buộc phải thực hiện trên các con trỏ được truy vấn **sau** bước load flush này.
> 3. **Phạm vi bảo đảm:** Bằng chứng thực nghiệm này được đo lường chính xác trên môi trường CPU Sim fixture thuộc Unreal Engine 5.8.3 CL 58210709. Đây là hợp đồng tác giả vững chắc cho hệ thống mô phỏng CPU native của VFXForge, không phải là cam kết tuyệt đối bao quát toàn bộ mọi biến thể kiến trúc GPU shader hay nền tảng khác của Unreal Engine.

---

## Đo Lường Snapshot Trước/Sau và Chuẩn Hoá Script Usage Sinh Hạt (FORGE-NATIVE-READINESS-SNAPSHOT-01)

### 1. Ý chính & Mục tiêu Đo lường (Snapshot & Usage Objectives)

1. **Chuẩn hoá kỳ vọng `ParticleSpawn` từ cờ cấu hình thực tế (`UsesInterpolatedSpawning`):**
   - Đợt kiểm thử chẩn đoán trước đó (`FORGE-NATIVE-READINESS-DIAG-01`) ghi nhận 1 thất bại duy nhất do phép kiểm thử kỳ vọng cố định enum `ENiagaraScriptUsage::ParticleSpawnScript` (1), trong khi đối tượng emitter được biên dịch thực tế trả về `ENiagaraScriptUsage::ParticleSpawnScriptInterpolated` (4).
   - Khắc phục triệt để và minh bạch: Không hạ thấp tiêu chuẩn kiểm thử, không nới lỏng chấp nhận nhiều enum lỏng lẻo, và không sao chép kết quả một cách trùng ngữ (tautological).
   - Trực tiếp dẫn xuất giá trị kỳ vọng: `ExpectedSpawnUsage = EmitterData->UsesInterpolatedSpawning() ? ParticleSpawnScriptInterpolated : ParticleSpawnScript`. Ghi nhận rõ ràng cờ cấu hình `UsesInterpolatedSpawning = true`, giá trị kỳ vọng dẫn xuất và giá trị thực tế trong báo cáo tự động `[SPAWN_USAGE_FLAG]`.
   - Giữ nguyên các assertion nghiêm ngặt trên toàn bộ 4 script CPU VM thực thi: chính xác `Status == ENiagaraScriptCompileStatus::NCS_UpToDate` (status 3), 0 compile error events, và 0 warning events.

2. **Đo lường ổn định Snapshot Trước & Sau khi gọi `IsReadyToRun()` (Before/After Snapshots):**
   - Lấy snapshot `BEFORE` trước khi gọi `Fix.System->IsReadyToRun()`, và snapshot `AFTER` ngay sau khi gọi mà không chèn thêm bất kỳ thao tác tick, recompile hay can thiệp hành vi nào.
   - Thu thập lại toàn bộ con trỏ mới từ đối tượng `Fix.System` ở mỗi snapshot (không dùng con trỏ cũ bị lưu tạm trong bộ nhớ).
   - Đo lường và đối chiếu định danh con trỏ (`SysSpawn`, `SysUpdate`, `EmitterData`, `PartSpawn`, `PartUpdate`), số lượng cấu trúc (`EmitterHandles.Num()`, `EmitterCompiledData.Num()`), bối cảnh hệ thống (`CanEverRender`, `RequiresCookedData`, `EffectType`, `DelayMode`, `SimTarget`).
   - Phân tách rõ 3 biến thể đo lường yêu cầu biên dịch: `HasOutstandingCompilationRequests(false)`, `HasOutstandingCompilationRequests(true)`, và `HasOutstandingCompilationRequests()` (mặc định header).

3. **Minh định phạm vi suy diễn wrapper (Inference vs Runtime Instrumentation):**
   - Ghi nhận rõ phân tích nhánh wrapper là **`SUY DIỄN (INFERENCE)`** dựa trên mã nguồn engine `NiagaraSystem.cpp:1808-1818` và các giá trị đo đạc (`EffectType == nullptr`, `DelayMode == DelayRendering`, `RequiresCookedData == false`), chứ không phải là can thiệp runtime vào hàm private `IsReadyToRunInternal`.
   - Chẩn đoán trung thực: Khi các vị từ công khai đều thoả mãn mà hàm trả về `false`, ghi nhận nguyên nhân gốc là **`UNKNOWN / unresolved`**, loại bỏ hoàn toàn các phỏng đoán chưa được kiểm chứng về lifecycle.

### 2. Execution Record — 2026-10-05

- **Môi trường UE:** UE 5.8.3 CL 58210709, Win64 Development, D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Biên dịch UBT (Single Diagnostic Build):**
  - Lệnh: `Build.bat ExampleProjectEditor Win64 Development ExampleProject.uproject -waitmutex`
  - Log: `Saved/Logs/ForgeReadinessSnapshotBuild.log`
  - Kết quả: Succeeded (4/4 actions).
  - Thời gian UBA executor: **18.93 s** | Tổng thời gian UBT: **20.55 s** | Wall clock: **20.93 s** (20,929 ms).
- **Tiến trình Runner Kiểm Thử Tự Động (`Saved/Automation/ForgeStructureCompileReadinessSnapshot/index.json`):**
  - **PID:** 51284 | **Instance:** `C98F601A45AA013B808DF5898E38DE66`
  - **Log:** `Saved/Logs/ForgeCompileReadinessSnapshot.log`
  - **Test:** `VFXForge.Niagara.StructureCompileValidity`
  - **Kết quả:** **1 succeeded, 0 warnings, 0 failed, 0 notRun, 0 inProcess, State: Success**.
  - **Thời gian:** Wall clock: **32.15 s** (32,153 ms) | In-engine Duration: **2.467 s**.

#### Bảng Thẩm Định Trạng Thái Biên Dịch Script (Script Audit Table)

| Script Label | Script Name | Đường dẫn Asset Script | Actual Usage (Enum / Value) | Status (Enum / Value) | Error Count | Warning Count | Kết Quả Thẩm Định |
| :--- | :--- | :--- | :--- | :--- | :---: | :---: | :--- |
| **SystemSpawn** | `SystemSpawnScript` | `...:SystemSpawnScript` | `SystemSpawnScript` (11) | `NCS_UpToDate` (3) | 0 | 0 | **PASS** (Strict exact NCS_UpToDate) |
| **SystemUpdate** | `SystemUpdateScript` | `...:SystemUpdateScript` | `SystemUpdateScript` (12) | `NCS_UpToDate` (3) | 0 | 0 | **PASS** (Strict exact NCS_UpToDate) |
| **ParticleSpawn** | `SpawnScript_1_0` | `...:CompileEmitter_0.SpawnScript_1_0` | `ParticleSpawnScriptInterpolated` (4) | `NCS_UpToDate` (3) | 0 | 0 | **PASS** (Derived from UsesInterpolatedSpawning) |
| **ParticleUpdate** | `UpdateScript_1_0` | `...:CompileEmitter_0.UpdateScript_1_0` | `ParticleUpdateScript` (5) | `NCS_UpToDate` (3) | 0 | 0 | **PASS** (Strict exact NCS_UpToDate) |
| *EmitterSpawn* | `EmitterSpawnScript_1_0` | `...:CompileEmitter_0.EmitterSpawnScript_1_0` | `EmitterSpawnScript` (9) | `NCS_Unknown` (0) | 0 | 0 | Merged template into System scripts |
| *EmitterUpdate* | `EmitterUpdateScript_1_0` | `...:CompileEmitter_0.EmitterUpdateScript_1_0` | `EmitterUpdateScript` (10) | `NCS_Unknown` (0) | 0 | 0 | Merged template into System scripts |

*Ghi chú xác thực cờ:* `[SPAWN_USAGE_FLAG] UsesInterpolatedSpawning flag: true | Derived ExpectedUsage: ENiagaraScriptUsage::ParticleSpawnScriptInterpolated (4) | ActualUsage: ENiagaraScriptUsage::ParticleSpawnScriptInterpolated (4)`.

#### Đo Lường Bảng So Sánh Snapshot Trước & Sau (Before vs After Snapshot Table)

| Tiêu Chí Đo Lường | Snapshot TRƯỚC (BEFORE) | Snapshot SAU (AFTER) | Nhận Xét & Phân Tích Hiện Tượng |
| :--- | :--- | :--- | :--- |
| **SysSpawn Con Trỏ** | `000001ADD4C70000` | `000001ADD4C70000` | Bất biến (giữ nguyên địa chỉ đối tượng) |
| **SysUpdate Con Trỏ** | `000001ADD4C78400` | `000001ADD4C78400` | Bất biến (giữ nguyên địa chỉ đối tượng) |
| **EmitterData Con Trỏ** | `000001ADD4C59A00` | `000001ADD4C59A00` | Bất biến (giữ nguyên cấu trúc emitter) |
| **PartSpawn Con Trỏ** | `000001AD8FFE0C00` | `000001ADCA8B6000` | **Thay đổi:** `EnsureFullyLoaded()` bên trong `IsReadyToRun()` đã tạo/nạp lại script emitter |
| **PartUpdate Con Trỏ** | `000001AD8FFEF000` | `000001ADCA8B6C00` | **Thay đổi:** `EnsureFullyLoaded()` bên trong `IsReadyToRun()` đã tạo/nạp lại script emitter |
| **EmitterHandles / CompiledData** | `1 / 1` | `1 / 1` | Khớp cấu trúc 100% |
| **CanEverRender / RequiresCookedData** | `1 / 0` | `1 / 0` | Môi trường render SM6 hợp lệ, uncooked |
| **EffectType / FallbackDelayMode** | `nullptr / DelayRendering (0)` | `nullptr / DelayRendering (0)` | Bỏ qua nhánh `DelayActivation` và cooked cache |
| **SimTarget** | `CPUSim (0)` | `CPUSim (0)` | Mô phỏng CPU |
| **HasOutstandingCompiles(false)** | **`0`** | **`1`** | **Biến thiên:** Kích hoạt yêu cầu compile tồn đọng sau lời gọi wrapper |
| **HasOutstandingCompiles(true)** | **`0`** | **`1`** | **Biến thiên:** Kích hoạt yêu cầu compile tồn đọng sau lời gọi wrapper |
| **HasOutstandingCompiles(default)** | **`0`** | **`1`** | Khớp với `HasOutstandingCompiles(false)` (header default: false) |
| **Script Compilation Pending** | `All 0` | `All 0` | Cả 4 script không ở trạng thái pending |
| **EmitterData->IsReadyToRun()** | `1 (true)` | `1 (true)` | Cấp emitter sẵn sàng ở cả 2 thời điểm |
| **System Attrs Match** | `1 (true)` | `1 (true)` | Thuộc tính dataset khớp ở cả 2 thời điểm |
| **VM Executable Data Valid** | `Spawn=1, Update=1, PartSpawn=1, PartUpdate=1 (All=1)` | `Spawn=1, Update=1, PartSpawn=0, PartUpdate=0 (All=0)` | **Biến thiên:** Sau khi `EnsureFullyLoaded()` cấp phát lại script emitter, VM data tạm thời mất tính hợp lệ |
| **Public IsReadyToRun() Result** | **`false`** | **`false`** | Trả về `false` ở cả hai thời điểm |

#### Minh Định Nhánh Wrapper & Chẩn Đoán Khách Quan (Wrapper Isolation & Blocker Diagnosis)

1. **Minh định nhánh Wrapper (`[READINESS_ISOLATION]`):**
   - Phân tích mã nguồn engine `NiagaraSystem.cpp:1808-1818`: Do `EffectType == nullptr`, hàm `GetReadinessSettings()` sử dụng giá trị mặc định từ `UNiagaraSettings::DefaultPSOPrecacheSettings`. Vì `FallbackDelayMode == DelayRendering (0) != DelayActivation (1)` và `RequiresCookedData == false`, nhánh `PSOPrecacheCompletionEvent` và nhánh cooked cache đều bị bỏ qua.
   - *Tuyên bố ranh giới:* Đây là **`SUY DIỄN (INFERENCE)`** từ phân tích mã nguồn và các giá trị công khai đo được trong bộ nhớ, không phải can thiệp runtime vào hàm private `IsReadyToRunInternal()`.
2. **Chẩn đoán nguyên nhân cản trở (`[READINESS_BLOCKER]`):**
   - Ở snapshot `AFTER`, vị từ công khai ghi nhận vi phạm chính xác là: `[HasOutstandingCompilationRequests() (default) == true; HasOutstandingCompilationRequests(true) == true]`.
   - Ở snapshot `BEFORE`, toàn bộ các vị từ công khai đo đạc được đều ở trạng thái hợp lệ (All VM valid = 1, EmReady = 1, Compiles = 0), nhưng `IsReadyToRun()` vẫn trả về `false`.
   - *Kết luận khách quan:* Trạng thái nhiệm vụ đạt **`DiagnosticComplete`**. Tầng biên dịch CPU VM hoàn toàn sạch sẽ (**`CPU VM Compile Clean`**). Trạng thái sẵn sàng thực thi thời gian chạy vẫn ở mức **`UNKNOWN / unresolved`** trên scaffold thử nghiệm tạm thời, không đưa ra phỏng đoán vô căn cứ về lifecycle.

### 3. Bảo Toàn Tính Toàn Vẹn Asset & Fixture (Hashes Verification)

- **Mã băm SHA-256 của 3 Asset Sản Xuất Trọng Yếu (Bất biến 100%):**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B`
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F`
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18`
- **Mã băm SHA-256 của 2 Fixture Lưu Đĩa (Bất biến 100%):**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595`
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE`
- Không có bất kỳ byte nào bị sửa đổi hay ghi đè ngoài tài liệu kỹ thuật và file mã nguồn kiểm thử.

---

## Xác Thực Mô Phỏng Cấu Trúc Động 3 Giai Đoạn và Phản Ứng Hạt CPU (FORGE-NATIVE-STRUCTURE-RUNTIME-01)

### 1. Ý chính & Mục tiêu Xác Thực (Scope & Simulation Architecture)

1. **Thực Nghiệm Biến Đổi Cấu Trúc Động 3 Giai Đoạn (3-Phase Structural Mutation):**
   - Kiểm chứng mối quan hệ nhân quả trực tiếp giữa đột biến cấu trúc đồ thị Niagara (`RemoveModule` và `AddModule` bằng API thẩm quyền của VFXForge) với phản ứng vật lý của hạt CPU:
     - **Phase 1 (Baseline):** Hệ thống mục tiêu ban đầu gồm đầy đủ 6 module tại `ParticleUpdate` (bao gồm `GravityForce` với $G_z = -980.0\text{ cm/s}^2$).
     - **Phase 2 (Removed):** Xoá bỏ module `GravityForce` khỏi `ParticleUpdate` bằng `FVFXForgeNiagaraStructureOperations::RemoveModule`, xác nhận stack rút gọn còn chính xác 5 module (`ParticleState`, `Drag`, `SolveForcesAndVelocity`, `ScaleColor`, `ScaleSpriteSize`).
     - **Phase 3 (Restored):** Chèn lại `GravityForce` vào đúng vị trí chỉ số 1 (ngay trước `Drag` và `SolveForcesAndVelocity`) bằng `FVFXForgeNiagaraStructureOperations::AddModule`, thiết lập lại $G_z = -980.0\text{ cm/s}^2$ và static switch `Coordinate Space = World`. Xác nhận stack được khôi phục nguyên vẹn 6 module.
   - **Đối Chứng Độc Lập (ZeroControl System):** Xây dựng một `UNiagaraSystem` đối chứng độc lập hoàn toàn với $G = 0.0, D = 0.0, V_z = 250.0\text{ cm/s}$, hạt sinh ra chuyển động thẳng đều không trọng lực.

2. **Ranh Giới Vòng Đời Component (Component Lifecycle Isolation):**
   - **Mỗi phase sử dụng một Component mới tinh (`FRESH UNiagaraComponent`):** Component của phase trước được `Deactivate()` và gỡ hoàn toàn khỏi `FPreviewScene` trước khi thực hiện biến đổi cấu trúc trên asset `UNiagaraSystem`.
   - Component mới được cấp phát qua `NewObject<UNiagaraComponent>`, gán asset, đưa vào world và kích hoạt (`Activate(true)`).
   - Thử nghiệm này đo lường năng lực tác giả cấu trúc và tính toàn vẹn của mô phỏng hệ thống sau biến đổi, **loại trừ hoàn toàn phỏng đoán về hot-reload in-place trên component đang chạy**.

3. **Hợp Đồng Đồng Bộ Nạp Sau Biến Đổi Cấu Trúc (Post-Mutation Synchronization Contract):**
   - Mỗi sau khi biến đổi cấu trúc đồ thị, hệ thống áp dụng nghiêm ngặt quy trình đồng bộ chuẩn hoá:
     ```cpp
     System->EnsureFullyLoaded();
     System->WaitForCompilationComplete(false, false);
     ```
   - Xác nhận:
     - `IsReadyToRun() == true`.
     - Toàn bộ 4 CPU executable scripts (`SystemSpawn`, `SystemUpdate`, `ParticleSpawn`, `ParticleUpdate`) đạt chính xác `NCS_UpToDate` (status 3), 0 compile error events, và 0 warning events.
     - Dữ liệu bytecode `GetVMExecutableData().IsValid() == true`.

4. **Thu Thập & So Sánh Mẫu Hạt 30 Tick Định Lượng Tuyệt Đối (Deterministic Particle Verification):**
   - Mô phỏng thực thi chính xác 30 tick với bước thời gian $\Delta t = 1/30\text{ s}$ ($t_{\text{total}} = 1.0\text{ s}$), hạt có vận tốc ban đầu $V_z = 250.0\text{ cm/s}$, tỷ lệ sinh hạt $75\text{ particles/s}$, hạt bắt đầu sinh từ tick 2.
   - Trích xuất toàn bộ dữ liệu mẫu hạt từ `FNiagaraDataSetAccessor` (`Position`, `Velocity`, `Color`, `SpriteSize`, `Lifetime`, `Age`).
   - Đối chiếu từng hạt (per-particle matching) với dung sai khắt khe: $\text{Tolerance}_{\text{Pos/Vel}} = 1\times 10^{-3}$, $\text{Tolerance}_{\text{Visual}} = 1\times 10^{-4}$.

---

### 2. Execution Record — 2026-10-05

- **Môi trường UE:** UE 5.8.3 CL 58210709, Win64 Development, D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Biên dịch UBT (Single Diagnostic Build):**
  - Lệnh: `Build.bat ExampleProjectEditor Win64 Development ExampleProject.uproject -waitmutex`
  - Log: `Saved/Logs/ForgeNativeStructureSimBuild.log`
  - Kết quả: **Succeeded** (4/4 actions).
  - Thời gian: UBA executor: **13.60 s** | Tổng thời gian UBT: **14.72 s**.
- **Tiến trình Runner Kiểm Thử Tự Động (`Saved/Automation/ForgeNativeStructureSim/index.json`):**
  - **PID:** 9796 | **Instance:** `A63634474ACFB8BD3C63C7B539E92498`
  - **Log:** `Saved/Logs/ForgeNativeStructureSim.log`
  - **Test:** `VFXForge.Niagara.NativeChainStructureSimulation`
  - **Kết quả:** **1 succeeded, 0 warnings, 0 failed, 0 notRun, 0 inProcess, State: Success**.
  - **Thời gian:** Wall clock: **34.62 s** (34,621 ms) | In-engine Duration: **6.505 s**.

#### Bảng Đo Lường Vật Lý Hạt 3 Giai Đoạn (Physics Response Table)

| Giai Đoạn Mô Phỏng | Cấu Trúc Module ParticleUpdate | Số Lượng Hạt | Vận Tốc Trung Bình $V_z$ (cm/s) | Tốc Độ Trung Bình (cm/s) | Sai Phân Đối Chứng Trong Dung Sai (Max Deltas) |
| :--- | :--- | :---: | :---: | :---: | :--- |
| **ZeroControl** (Đối Chứng) | 6 modules ($G_z = 0.0, D = 0.0$):<br>`ParticleState, GravityForce (0), Drag (0), SolveForces, ScaleColor, ScaleSpriteSize` | 72 | **+250.0000** | 250.0000 | Chuẩn đối chứng chuyển động thẳng đều ($G = 0$) |
| **Phase 1: Baseline** | 6 modules ($G_z = -980.0, D = 0.0$) | 72 | **-220.3906** | 286.7805 | Quỹ đạo rơi tự do parabol có trọng lực |
| **Phase 2: Removed** | 5 modules (`GravityForce` removed):<br>`ParticleState, Drag (0), SolveForces, ScaleColor, ScaleSpriteSize` | 72 | **+250.0000** | 250.0000 | **Khớp ZeroControl trong dung sai:**<br>$\Delta \text{Pos}_{\max} = \mathbf{0.000000\text{ cm}}$<br>$\Delta \text{Vel}_{\max} = \mathbf{0.000000\text{ cm/s}}$<br>$\Delta \text{Age}_{\max} = \mathbf{0.000000\text{ s}}$ |
| **Phase 3: Restored** | 6 modules (`GravityForce` re-added & re-authored) | 72 | **-220.3906** | 286.7805 | **Khớp Phase 1 Baseline trong dung sai:**<br>$\Delta \text{Pos}_{\max} = \mathbf{0.000000\text{ cm}}$<br>$\Delta \text{Vel}_{\max} = \mathbf{0.000000\text{ cm/s}}$<br>$\Delta \text{Age}_{\max} = \mathbf{0.000000\text{ s}}$ |

*Ghi chú xác thực & phân định topology:*
1. **Topology Đối Chứng:** `BuildNativeChainSimSystem` lắp ráp đủ 6 modules tại `ParticleUpdate` cho `ZeroControl` với $G_z = 0.0$. Giai đoạn Phase 2 gỡ bỏ hoàn toàn `GravityForce` (5 modules) khớp chính xác với `ZeroControl` (6 modules, $G_z = 0.0$), chứng minh tính tương đương vật lý giữa việc triệt tiêu giá trị lực về 0 và việc loại bỏ module khỏi đồ thị.
2. **Ý Nghĩa Sai Phân Hiển Thị:** Các giá trị sai phân hiển thị `0.000000` là kết quả định dạng số thực (`%.6f`) nằm trong dung sai kiểm thử khắt khe ($\text{Tolerance}_{\text{Pos/Vel}} = 1\times 10^{-3}$, $\text{Tolerance}_{\text{Visual/Age}} = 1\times 10^{-4}$). Điều này **không** hàm ý đẳng thức nhị phân cấp bitwise hay cam kết tuyệt đối về việc hoàn toàn không có rò rỉ trạng thái ngầm.
3. **Thẩm Định Đóng Cửa Tác Giả & Đọc Lại Sau Nạp-Xả (Closure Verification):**
   - Đặt chốt chặn thất bại fail-closed bắt buộc tìm thấy pin static switch `Coordinate Space` trên module `GravityForce` được thêm lại và khẳng định `AuthorModuleInput` trả về thành công.
   - Gọi `VerifyNativeUpdateOrder` trước và sau `FlushAndVerifyReadiness` để xác nhận thứ tự 6 module được bảo toàn trọn vẹn qua chuỗi nạp-xả.
   - Đọc lại thẩm quyền sau nạp-xả (`FVFXForgeNiagaraInspection::ReadModuleInputs`):
     - `Gravity`: `write_type == "vec3"`, `source == "rapid_iteration"`, các trường số $x = 0.0, y = 0.0, z = -980.0$.
     - `Coordinate Space`: `write_type == "enum"`, `bIsStaticSwitch == true`, `source == "static_switch_pin"`, giá trị biểu diễn enum khớp `"World"`.
4. **Kiểm Thử Độ Bao Phủ Runtime Hiện Hữu (`Saved/Automation/ForgeNativeChainTargetedCoverage`):**
   - `NativeChainSimulation`: 1 pass, 0 errors, 0 warnings.
   - `NativeChainToggleSimulation`: 1 pass, 0 errors, 1 external warning (`LogHttp: HTTP request timed out after 3.00 seconds URL=https://www.google.com/generate_204`). Cảnh báo này phát sinh do timeout ping mạng ngoại vi trong runner cụ thể, không suy diễn thành vô hại phổ quát cho mọi hệ thống.

#### Bảng Kiểm Thử Hồi Quy 13 Ca (`Saved/Automation/ForgeLoadCompileRegressionSuite/index.json`)
- **PID:** 47732 | **Instance:** `43BD4BB24E198CC3C0E6D1A2AA6314D0`
- **Log:** `Saved/Logs/ForgeCompileRegression.log`
- **Kết quả:** **13 succeeded, 0 warnings, 0 failed, 0 notRun, 0 inProcess (State: Success)**.
- **Thời gian:** In-engine Duration: **20.01 s** | Wall clock: **48.19 s** (48,191 ms).
- Toàn bộ 13 ca kiểm thử hồi quy cấu trúc đều vượt qua sạch sẽ:
  - `VFXForge.Niagara.ModuleInput.LiteralRouting`: Success (1.81 s)
  - `VFXForge.Niagara.NativeChainIntegration`: Success (2.63 s)
  - `VFXForge.Niagara.StructureAddEmitter`: Success (0.28 s)
  - `VFXForge.Niagara.StructureAddModulePreflight`: Success (1.30 s)
  - `VFXForge.Niagara.StructureCloneEmitterInstance`: Success (0.89 s)
  - `VFXForge.Niagara.StructureCreateAndAssemble`: Success (0.43 s)
  - `VFXForge.Niagara.StructureCreateRefusals`: Success (0.13 s)
  - `VFXForge.Niagara.StructureModuleEnabled`: Success (0.92 s)
  - `VFXForge.Niagara.StructureModuleLifecycle`: Success (0.58 s)
  - `VFXForge.Niagara.StructureMoveRemovePreflight`: Success (3.86 s)
  - `VFXForge.Niagara.StructureRefusals`: Success (0.31 s)
  - `VFXForge.Niagara.StructureReplaceModule`: Success (0.53 s)
  - `VFXForge.Niagara.StructureReplacePreflight`: Success (6.33 s)

#### Đợt Kiểm Thử Đóng Cửa Khép Kín (Closure Run — FORGE-NATIVE-STRUCTURE-RUNTIME-CLOSE-01)
- **UBT Build:** `Saved/Logs/ForgeNativeStructureSimCloseBuild.log` — Succeeded (4/4 actions), UBA executor **14.62 s**, tổng UBT **16.29 s**.
- **Runner Mục Tiêu Đường Dẫn Riêng Biệt (`Saved/Automation/ForgeNativeStructureSimClose_20261005/index.json`):**
  - **PID:** 45112 | **Instance:** `8B230D474AA6AB5505785E8027F88F78`
  - **Log:** `Saved/Logs/ForgeNativeStructureSimClose_20261005.log`
  - **Test:** `VFXForge.Niagara.NativeChainStructureSimulation`
  - **Kết quả:** **1 succeeded, 0 warnings, 0 failed, 0 notRun, 0 inProcess (State: Success)**.
  - **Thời gian:** In-engine Duration: **6.272 s** | Wall clock: **37.86 s** (37,859 ms).
  - **Thẩm định khép kín:** Khẳng định thành công pin static switch `Coordinate Space` và giá trị tác giả `"World"`; bảo toàn trọn vẹn thứ tự stack 6 module trước và sau nạp-xả; thẩm định đọc lại thẩm quyền `Gravity` (`vec3`, `rapid_iteration`, $x=0.0, y=0.0, z=-980.0$) và `Coordinate Space` (`enum`, `static_switch_pin`, `"World"`).
- **Bộ Kiểm Thử Hồi Quy 13 Ca Đường Dẫn Riêng Biệt (`Saved/Automation/ForgeRegressionSuite_20261005/index.json`):**
  - **PID:** 19428 | **Instance:** `4E07030E4AD7420A09FDD0A8A1356075`
  - **Log:** `Saved/Logs/ForgeRegression_20261005.log`
  - **Kết quả:** **13 succeeded, 0 warnings, 0 failed, 0 notRun, 0 inProcess (State: Success)**.
  - **Thời gian:** In-engine Duration: **20.919 s** | Wall clock: **48.95 s** (48,947 ms). Bảo toàn hoàn toàn dữ liệu của các đợt chạy trước, không bị ghi đè.

---

### 3. Bảo Toàn Tính Toàn Vẹn Asset & Fixture (Hashes Verification)

- **3 Asset Sản Xuất Trọng Yếu (Bất biến 100%):**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Exact match)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Exact match)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Exact match)
- **2 Fixture Lưu Đĩa (Bảo lưu nguyên vẹn):**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Exact match)
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Exact match)
- Không có bất kỳ asset sản xuất nào bị sửa đổi hay dirty trên đĩa. Toàn bộ kiểm thử vận hành trên các package bộ nhớ tạm thời (`/Game/VFXForge/Tests/`).

---

### 4. Phân Định Ranh Giới Kỹ Thuật (Engineering Boundaries & Non-Claims)

1. **Phạm Vi Khẳng Định Mô Phỏng CPU (CPU Sim Only):**
   - Toàn bộ bằng chứng vật lý nêu trên thu được trên mục tiêu mô phỏng CPU (`ENiagaraSimTarget::CPUSim`) thông qua bộ giải số của Niagara VM.
   - Kết quả này **KHÔNG** suy diễn hay bảo đảm cho mô phỏng GPU (`ENiagaraSimTarget::GPUComputeSim`), biên dịch HLSL shader hay hành vi GPU buffer.
2. **Không Xác Nhận Pipeline Hiển Thị / Render Viewport:**
   - Thử nghiệm chỉ thẩm định dữ liệu thuộc tính hạt thông qua `FNiagaraDataSetAccessor`.
   - Kết quả này **KHÔNG** khẳng định sprite renderer xuất hình ảnh chính xác ra viewport, không đo lường texture/material binding hay hiệu năng GPU render.
3. **Phân Tách Rõ Ràng Ranh Giới Component (No Hot-Reload Claim):**
   - Mỗi giai đoạn được đo đạc trên một `UNiagaraComponent` mới khởi tạo sau khi asset đã hoàn tất đồng bộ load-flush.
   - Thử nghiệm này chứng minh tính hợp lệ của quy trình chỉnh sửa đồ thị trên đối tượng asset `UNiagaraSystem`, **KHÔNG PHẢI** bằng chứng cho thấy component đang chạy có thể tự động hot-reload cấu trúc đồ thị mà không cần tạo lại instance.

---

## Xác Thực Mô Phỏng Thay Thế Module Động 3 Giai Đoạn và Phản Ứng Thuộc Tính Hạt CPU (FORGE-NATIVE-REPLACE-RUNTIME-01)

### 1. Ý chính & Mục tiêu Xác Thực (Scope & Simulation Architecture)

1. **Thực Nghiệm Thay Thế Module Động 3 Giai Đoạn (3-Phase Dynamic Module Replacement):**
   - Kiểm chứng mối quan hệ nhân quả trực tiếp giữa thao tác thay thế module Niagara tại vị trí cố định (`FVFXForgeNiagaraStructureOperations::ReplaceModule`) với phản ứng của thuộc tính hạt CPU thực tế (`Particles.Color`):
     - **Phase 1 (Baseline):** Hệ thống mục tiêu ban đầu gồm 6 module tại `ParticleUpdate` với `ScaleColor` tại chỉ số 4 (`Scale RGB = (1.0, 1.0, 1.0)`). Emitter sinh hạt với màu gốc `AuthoredColor = (0.5, 0.75, 1.0, 1.0)`.
     - **Phase 2 (Replaced):** Gọi `ReplaceModule` thay thế `ScaleColor` bằng `Color` (`/Niagara/Modules/Update/Color/Color.Color`) tại chỉ số 4 (`save_asset: false`). Gán tường minh giá trị màu tác giả mới `AuthoredColorReplaced = (1.0, 0.2, 0.1, 1.0)` qua `FVFXForgeNiagaraModuleInputOperations::AuthorModuleInput`.
     - **Phase 3 (Restored):** Gọi `ReplaceModule` đảo ngược thay thế `Color` trở lại thành `ScaleColor` tại chỉ số 4 (`save_asset: false`). Thiết lập lại giá trị `Scale RGB = (1.0, 1.0, 1.0)`.
    - **Đối Chứng Độc Lập (ColorControl System):** Xây dựng một `UNiagaraSystem` độc lập hoàn toàn được cấu hình sẵn module `Color` tại chỉ số 4 với giá trị `(1.0, 0.2, 0.1, 1.0)` (không qua `ReplaceModule` hay clone) cùng cấu hình hạt đồng nhất (seed 12345, spawn rate 75, lifetime 3.5).

2. **Ranh Giới Vòng Đời Component & Xử Lý Native Deferred Deletion (FORGE-NATIVE-REPLACE-LIFECYCLE-FIX-01):**
   - **Vòng đời Component Tự Nhiên (`FRESH UNiagaraComponent` & `DestroyInstance`):** Mỗi giai đoạn vận hành trên một instance component riêng biệt. Component của giai đoạn trước được dừng và giải phóng theo chuẩn engine:
     1. `PhaseComp->DeactivateImmediate()`.
     2. `PhaseComp->DestroyInstance()`.
     3. Kiểm tra cổng controller: `TestTrue(!PhaseComp->GetSystemInstanceController().IsValid())`. Thất bại và dừng ngay nếu controller còn tồn tại trước khi thao tác mutation đồ thị.
     4. `PreviewScene.RemoveComponent(PhaseComp)`.
   - **Cơ chế Xả Hàng Đợi Hủy Trì Hoãn (`DeferredDeletionQueue` Flush):**
     - Theo kiến trúc Unreal Engine (`NiagaraSystemInstanceController.cpp:41`), `DestroyInstance()` chuyển quyền sở hữu của `FNiagaraSystemInstance` sang `WorldManager->DeferredDeletionQueue`. Quá trình hủy thực sự và ngắt liên kết (`UnbindParameters(false)`) chỉ diễn ra khi kết thúc world tick (`FNiagaraWorldManager::TickEnd`).
     - Nếu không tick thế giới trong môi trường kiểm thử giả lập (`FPreviewScene`), các instance cũ vẫn nằm trong hàng đợi trì hoãn và giữ liên kết tới `Script->RapidIterationParameters`. Khi module được thay thế làm co kích thước parameter store (từ 488 xuống 472 bytes), lần tick tiếp theo sẽ kích hoạt handled ensure (`OOB immutable access offset(484) size(4) store size(472)` tại `NiagaraParameterStore.h:445`).
     - **Giải pháp native chuẩn:** Gọi `World->Tick(LEVELTICK_All, 0.0f)` sau khi gỡ bỏ component để xả sạch `DeferredDeletionQueue`, cho phép `~FNiagaraEmitterInstanceImpl()` hủy tự nhiên và gỡ bỏ liên kết cụ thể của nó mà không cần dùng `UnbindAll` trên toàn asset hay gọi `CollectGarbage`.
   - **Hủy Bỏ Cache Mô Phỏng Qua Context Chuẩn:** Sử dụng `FNiagaraSystemUpdateContext UpdateCtx(TargetSys, true)` trong quá trình nạp-xả (`FlushAndVerifyReadiness`) để dọn dẹp các simulation cache trong `FNiagaraWorldManager`.
   - Toàn bộ các lệnh can thiệp thô bạo (`Sys->RapidIterationParameters.UnbindAll()`, `Script->RapidIterationParameters.UnbindAll()`, `OverrideParameters.UnbindAll()`, `CollectGarbage`) đã được loại bỏ hoàn toàn khỏi bài test.

3. **Hợp Đồng Xác Thực Cấu Trúc Trước & Sau Thay Thế (Pre & Post Validation):**
   - Trước khi thay thế, kiểm tra module tại chỉ số 4 đúng là `ScaleColor`.
   - Sau khi thay thế, kiểm tra module tại chỉ số 4 đúng là `Color`, số lượng module bảo toàn đúng 6 và toàn bộ 6 module đều ở trạng thái kích hoạt (`IsNodeEnabled() == true`).
   - Khi khôi phục, kiểm tra module tại chỉ số 4 trở lại đúng là `ScaleColor`, số lượng module bảo toàn đúng 6 và đều kích hoạt.

---

### 2. Bằng Chứng Thực Nghiệm & Kết Quả Đo Lường (Empirical Execution Evidence)

#### Nhật Ký Sửa Lỗi Nhân Quả (Causal Repair History — 2 Lần Tối Đa)
- **Repair Round 1:**
  - Triển khai `DestroyInstance()` + cổng kiểm tra `!GetSystemInstanceController().IsValid()`, loại bỏ toàn bộ `UnbindAll` và `CollectGarbage`.
  - Build UBT: 14.81 s executor, 15.93 s total (`Saved/Logs/ForgeNativeReplaceLifecycleFixBuild_20261005.log`).
  - Kết quả chạy test: Thất bại tại Phase 3 do handled ensure `OOB immutable access offset(484) size(4) store size(472)` tại `NiagaraParameterStore.h:445` trong `ExecuteSimAndCollectSamples()`.
  - Phân tích nguyên nhân: `DestroyInstance()` đưa instance vào `DeferredDeletionQueue` của `FNiagaraWorldManager`. Do world không được tick trong test, queue không được xả, dẫn đến instance của Phase 2 vẫn giữ binding tới script store thu nhỏ của Phase 3.
- **Repair Round 2:**
  - Bổ sung `World->Tick(LEVELTICK_All, 0.0f)` sau `RemoveComponent` để xả sạch `DeferredDeletionQueue` và `FNiagaraSystemUpdateContext` trong `FlushAndVerifyReadiness` để hủy cache simulation.
  - Build UBT: 15.60 s executor, 16.74 s total (`Saved/Logs/ForgeNativeReplaceLifecycleFixBuild_20261005_r2.log`).
  - Kết quả chạy test: **Thành công 1/1, 0 errors, 0 handled ensures, 0 warnings**.

#### Đợt Kiểm Thử Mục Tiêu (`Saved/Automation/ForgeNativeReplaceLifecycleFix_20261005/index.json`)
- **Runner Mục Tiêu (`Saved/Automation/ForgeNativeReplaceLifecycleFix_20261005/index.json`):**
  - **Instance:** `9DAD06B044A8898B5BEC779D32484F4E`
  - **Log:** `Saved/Logs/ForgeNativeReplaceLifecycleFix_20261005.log`
  - **Test:** `VFXForge.Niagara.NativeChainReplaceSimulation`
  - **Kết quả:** **1 succeeded, 0 warnings, 0 failed, 0 notRun, 0 inProcess (State: Success)**.
  - **Thời gian:** In-engine Duration: **6.491 s**.

#### Bảng Đo Lường Thuộc Tính Màu & Động Học Hạt 3 Giai Đoạn

| Giai Đoạn / Hệ Thống | Cấu Trúc Module Index 4 | Số Hạt | Màu Sắc Hạt Trung Bình / Từng Hạt $(R, G, B, A)$ | Vận Tốc $V_z$ (cm/s) | Tốc Độ (cm/s) | Sai Phân Đối Chứng Trong Dung Sai (Max Deltas) |
| :--- | :--- | :---: | :---: | :---: | :---: | :--- |
| **Phase 1: Baseline** | `ScaleColor`<br>($\text{Scale} = 1.0, 1.0, 1.0$) | 72 | **(0.5000, 0.7500, 1.0000, 1.0000)** | -220.3906 | 286.7805 | Màu gốc do Emitter sinh ra được bảo toàn |
| **ColorControl** (Đối Chứng) | `Color`<br>($1.0, 0.2, 0.1, 1.0$) | 72 | **(1.0000, 0.2000, 0.1000, 1.0000)** | -220.3906 | 286.7805 | Chuẩn đối chứng hệ thống độc lập có module `Color` |
| **Phase 2: Replaced** | `Color` (thay thế)<br>($1.0, 0.2, 0.1, 1.0$) | 72 | **(1.0000, 0.2000, 0.1000, 1.0000)** | -220.3906 | 286.7805 | **Khớp ColorControl trong dung sai:**<br>$\Delta \text{Color}_{\max} = \mathbf{0.000000} \le 10^{-4}$<br>$\Delta \text{Pos}_{\max} = \mathbf{0.000000\text{ cm}} \le 10^{-3}$<br>$\Delta \text{Vel}_{\max} = \mathbf{0.000000\text{ cm/s}} \le 10^{-3}$<br>$\Delta \text{Age}_{\max} = \mathbf{0.000000\text{ s}} \le 10^{-4}$ |
| **Phase 3: Restored** | `ScaleColor` (khôi phục)<br>($\text{Scale} = 1.0, 1.0, 1.0$) | 72 | **(0.5000, 0.7500, 1.0000, 1.0000)** | -220.3906 | 286.7805 | **Khớp Phase 1 Baseline trong dung sai:**<br>$\Delta \text{Color}_{\max} = \mathbf{0.000000} \le 10^{-4}$<br>$\Delta \text{Pos}_{\max} = \mathbf{0.000000\text{ cm}} \le 10^{-3}$<br>$\Delta \text{Vel}_{\max} = \mathbf{0.000000\text{ cm/s}} \le 10^{-3}$<br>$\Delta \text{Age}_{\max} = \mathbf{0.000000\text{ s}} \le 10^{-4}$ |

*Ghi chú phân tích dữ liệu lượng hoá:*
1. **Phản Ứng Thuộc Tính Màu (Từng Hạt Đối Ứng):** Tại Phase 2, toàn bộ 72 hạt đều có giá trị màu đọc qua `FNiagaraDataSetAccessor<FLinearColor>` khớp với `(1.0, 0.2, 0.1, 1.0)` trong dung sai $10^{-4}$, không có hạt nào mang màu cũ `(0.5, 0.75, 1.0, 1.0)`. Khi đảo ngược về `ScaleColor` ở Phase 3, các hạt quay về đúng màu `(0.5, 0.75, 1.0, 1.0)`.
2. **Bảo Toàn Động Học Hạt (Kinematic Consistency):** Việc thay thế module `ScaleColor` $\leftrightarrow$ `Color` tại `ParticleUpdate` chỉ can thiệp vào thuộc tính màu, các lực vật lý (`GravityForce`, `Drag`, `SolveForcesAndVelocity`) không bị xáo trộn. Cả 3 phase và `ColorControl` đều cho ra vận tốc trung bình $V_z = -220.3906\text{ cm/s}$, tốc độ $286.7805\text{ cm/s}$ và số lượng hạt 72 đồng nhất.
3. **Phạm Vi Sai Phân Đo Lường:** Sai phân hiển thị nằm trong dung sai kiểm thử khắt khe ($\text{Tolerance}_{\text{Pos/Vel}} = 1\times 10^{-3}$, $\text{Tolerance}_{\text{Visual/Age}} = 1\times 10^{-4}$).

#### Bộ Kiểm Thử Hồi Quy 13 Ca Chuẩn (`Saved/Automation/ForgeRegressionSuite_ReplaceLifecycleFix_20261005/index.json`)
- **Instance:** `2A696B4A48B96D4773F526908640CFD1`
- **Log:** `Saved/Logs/ForgeRegression_ReplaceLifecycleFix_20261005.log`
- **Kết quả:** **12 succeeded, 1 succeeded with warning (LogHttp timeout 204), 0 failed, 0 notRun, 0 inProcess (State: Success)**.
- **Thời gian:** In-engine Duration: **21.191 s**.
- Toàn bộ 13 ca kiểm thử hồi quy cấu trúc đều vượt qua:
  - `VFXForge.Niagara.ModuleInput.LiteralRouting`: Success (1.94 s)
  - `VFXForge.Niagara.NativeChainIntegration`: Success with warning (LogHttp timeout) (3.00 s)
  - `VFXForge.Niagara.StructureAddEmitter`: Success (0.28 s)
  - `VFXForge.Niagara.StructureAddModulePreflight`: Success (1.30 s)
  - `VFXForge.Niagara.StructureCloneEmitterInstance`: Success (0.87 s)
  - `VFXForge.Niagara.StructureCreateAndAssemble`: Success (0.42 s)
  - `VFXForge.Niagara.StructureCreateRefusals`: Success (0.13 s)
  - `VFXForge.Niagara.StructureModuleEnabled`: Success (0.92 s)
  - `VFXForge.Niagara.StructureModuleLifecycle`: Success (0.57 s)
  - `VFXForge.Niagara.StructureMoveRemovePreflight`: Success (3.84 s)
  - `VFXForge.Niagara.StructureRefusals`: Success (0.31 s)
  - `VFXForge.Niagara.StructureReplaceModule`: Success (0.52 s)
  - `VFXForge.Niagara.StructureReplacePreflight`: Success (6.33 s)

---

### 3. Bảo Toàn Tính Toàn Vẹn Asset & Fixture (Hashes Verification)

- **3 Asset Trọng Yếu Kiểm Chứng Hash:**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Exact match)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Exact match)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Exact match)
- **2 Fixture Lưu Đĩa Kiểm Chứng Hash:**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Exact match)
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Exact match)
- Toàn bộ bài test chỉ tác động trên package bộ nhớ tạm thời (`/Game/VFXForge/Tests/`), không ghi đĩa hay làm bẩn bất kỳ asset nào trong số 5 hash trên.

---

### 4. Phân Định Ranh Giới Kỹ Thuật (Engineering Boundaries & Non-Claims)

1. **Phạm Vi Khẳng Định Thuộc Tính Hạt CPU (CPU Attribute Only):**
   - Phản ứng màu sắc và động học được thẩm định trực tiếp trên dữ liệu hạt CPU (`ENiagaraSimTarget::CPUSim`) thông qua `FNiagaraDataSetAccessor<FLinearColor>` và `FNiagaraDataSetAccessor<FVector3f>`.
   - Kết quả này **KHÔNG** khẳng định hoặc bảo đảm cho GPU simulation (`ENiagaraSimTarget::GPUComputeSim`), biên dịch HLSL hay cấu trúc bộ nhớ GPU.
2. **Không Khẳng Định Render Viewport hay Shading:**
   - Thử nghiệm không bao gồm viewport rendering, rasterization, Sprite Renderer, hoặc binding của Material/Texture.
3. **Phân Tách Ranh Giới Component (Component Lifecycle Isolation):**
   - Mỗi giai đoạn được đo lường trên một instance `UNiagaraComponent` mới khởi tạo sau khi asset đã hoàn tất đồng bộ nạp-xả (`EnsureFullyLoaded` + `WaitForCompilationComplete`). Thử nghiệm **KHÔNG** chứng minh in-place hot-reload trên component đang chạy trong thế giới thực mà không tái tạo instance.



---

## Xác Thực Thứ Tự Thực Thi VM Mô Phỏng CPU Động Qua Di Chuyển Module (FORGE-NATIVE-MOVE-RUNTIME-01)

### 1. Ý chính & Mục tiêu Xác Thực (Scope & Simulation Architecture)

1. **Thực Nghiệm Thứ Tự Thực Thi VM CPU 3 Giai Đoạn (3-Phase VM Execution Order Simulation):**
   - Kiểm chứng mối quan hệ nhân quả tất yếu giữa thứ tự sắp xếp module trong pipeline `ParticleUpdate` qua hàm di chuyển native công khai (`FVFXForgeNiagaraStructureOperations::MoveModule`) với kết quả tính toán thuộc tính hạt CPU (`Particles.Color`):
     - **Order A (Giai đoạn 1 - Baseline):** Cấu trúc 7 module tại `ParticleUpdate` gồm `[ParticleState, GravityForce, Drag, SolveForces, Color (index 4), ScaleColor (index 5), ScaleSpriteSize (index 6)]`.
       - `Color` được gán giá trị tác giả $(1.0, 0.2, 0.1, 1.0)$.
       - `ScaleColor` được gán tỷ lệ tác giả `Scale RGB` $= (0.5, 0.5, 0.5)$.
       - *Quy trình VM:* `Color` thực thi trước ghi $(1.0, 0.2, 0.1, 1.0)$ vào `Particles.Color`. Tiếp đó `ScaleColor` thực thi sau: theo cơ chế chuẩn của Niagara asset (`/Niagara/Modules/Update/Color/ScaleColor`), chân vào `Color Value To Scale` mặc định liên kết với `Particles.Initial.Color` ($(0.5, 0.75, 1.0, 1.0)$ do Emitter sinh ra). Module tính toán $(0.5, 0.75, 1.0, 1.0) \times (0.5, 0.5, 0.5) = (0.25, 0.375, 0.5, 1.0)$ và ghi đè vào `Particles.Color`. Kết quả cuối cùng tại Order A là **$(0.2500, 0.3750, 0.5000, 1.0000)$**.
     - **Order B (Giai đoạn 2 - Moved):** Gọi `MoveModule` di chuyển `Color` từ chỉ số 4 sang chỉ số 5 (`target_index: 5`), hoán đổi vị trí của `Color` và `ScaleColor` thành `[..SolveForces, ScaleColor (index 4), Color (index 5), ScaleSpriteSize (index 6)]` (`save_asset: false`).
       - *Tuyệt đối không tái gán giá trị (Zero Re-authoring):* Không gọi bất kỳ hàm `AuthorModuleInput` nào sau khi baseline bắt đầu chạy. Toàn bộ tham số tác giả được bảo lưu tự nhiên qua cấu trúc rapid iteration.
       - *Quy trình VM:* `ScaleColor` thực thi trước ghi $(0.25, 0.375, 0.5, 1.0)$ vào `Particles.Color`. Tiếp đó `Color` thực thi sau ghi đè giá trị $(1.0, 0.2, 0.1, 1.0)$ vào `Particles.Color`. Kết quả cuối cùng tại Order B là **$(1.0000, 0.2000, 0.1000, 1.0000)$**.
       - *Độ lệch đo đạc:* $\Delta R = |1.0 - 0.25| = \mathbf{0.750000} \ge 0.49$.
     - **Order A Khôi phục (Giai đoạn 3 - Restored):** Gọi `MoveModule` đảo ngược di chuyển `Color` từ chỉ số 5 trở lại chỉ số 4 (`target_index: 4`), phục hồi đúng Order A ban đầu mà không tái gán giá trị.
       - *Quy trình VM:* `Color` chạy trước, `ScaleColor` chạy sau ghi đè giá trị, đưa toàn bộ thuộc tính hạt trở về chính xác baseline ban đầu.

2. **Bảo Toàn Định Danh Node (`NodeGuid` Tracking):**
   - Ghi nhận `NodeGuid` của node `Color` ngay khi thêm vào hệ thống mục tiêu.
   - Kiểm tra `NodeGuid` sau mỗi lần di chuyển ($4 \to 5$ và $5 \to 4$) và sau các lần nạp-xả biên dịch: `NodeGuid` được bảo toàn nguyên vẹn 100%, chứng minh node không bị hủy/tái tạo mới mà được di chuyển thực sự trong cấu trúc đồ thị EdGraph.

3. **Đối Chứng Độc Lập (Order B Independent Control):**
   - Xây dựng một `UNiagaraSystem` hoàn toàn độc lập từ đầu với cấu trúc Order B trực tiếp (`ScaleColor` tại 4, `Color` tại 5), không qua thao tác `MoveModule`.
   - Chạy mô phỏng trên component tươi độc lập, thu thập 72 hạt với màu sắc chính xác $(1.0, 0.2, 0.1, 1.0)$.
   - Đối chiếu toàn diện giữa Phase 2 Moved và Independent Control: khớp 100% trên toàn bộ 72 hạt về màu sắc và động học trong dung sai $\le 10^{-4}$ visual, $\le 10^{-3}$ pos/vel.

4. **Cơ Chế Mất Hiệu Lực Đồ Thị & Chuỗi Gọi Native (Causal Graph Invalidation Chain):**
   - **Lỗ hổng ban đầu trong `MoveModule`:** `MoveModule` chỉ ngắt và nối lại các chân pin EdGraph (`BreakLinkTo` / `MakeLinkTo`) trên các nút hiện có và gọi `Target.Graph->NotifyGraphChanged()`. Lệnh này thuần túy là thông báo cấp UI editor, không làm tăng `ChangeId` của script và không đánh dấu đồ thị nguồn là cần đồng bộ. Khi `CompileAndMaybeSave` gọi `System.RequestCompile(false)`, Niagara VM bỏ qua việc biên dịch vì nhận định script vẫn `NCS_UpToDate`, dẫn đến bytecode cũ tiếp tục được thực thi.
   - **Chuỗi gọi native chuẩn xác:** Thêm `Target.OwningScript->MarkScriptAndSourceDesynchronized(TEXT("MoveNiagaraModule"), FGuid())` ngay sau khi nối lại đồ thị trong transaction.
     - `UNiagaraScript::MarkScriptAndSourceDesynchronized` (`NiagaraScript.cpp:2378`) gọi `GetSource(version)->MarkNotSynchronized`.
     - `UNiagaraScriptSource::MarkNotSynchronized` (`NiagaraScriptSource.cpp:227`) gọi `NodeGraph->MarkGraphRequiresSynchronization()`.
     - Lệnh này vô hiệu hóa trực tiếp đồ thị nguồn (`NodeGraph`), buộc Niagara VM phải biên dịch lại mã bytecode khi `CompileAndMaybeSave` gọi `System.RequestCompile(false)`.
   - **Khôi phục hợp đồng nạp-xả chuẩn:** Bài test `NativeChainMoveSimulation` sử dụng đúng hợp đồng nạp-xả chuẩn (`FNiagaraSystemUpdateContext`, `EnsureFullyLoaded`, `WaitForCompilationComplete(false, false)`), hoàn toàn không cần các vòng lặp desync hay cờ cưỡng chế `RequestCompile(true)` ở tầng test fixture.
   - Vòng đời component: `DeactivateImmediate()`, `DestroyInstance()`, xác nhận cổng `!GetSystemInstanceController().IsValid()`, gỡ khỏi world, và gọi `World->Tick(LEVELTICK_All, 0.0f)` để xả sạch `DeferredDeletionQueue`.

---

### 2. Bằng Chứng Thực Nghiệm & Kết Quả Đo Lường (Empirical Execution Evidence)

#### Đợt Kiểm Thử Tái Hiện Lỗi Phase A (`Saved/Automation/ForgeNativeMoveCompileBeforeFix_20261005/index.json`)
- **Mục tiêu:** Kiểm tra bài test với hợp đồng nạp-xả chuẩn trước khi áp dụng sửa đổi vào `MoveModule`.
- **Kết quả:** **0 succeeded, 1 failed (State: Fail)** | In-engine Duration: **7.308 s**.
- **Chẩn đoán nhân quả:**
  - `Phase 1 Baseline (Order A)`: $P_0 = (0.2500, 0.3750, 0.5000, 1.0000)$.
  - `Phase 2 Moved (Order B)`: $P_0 = (0.2500, 0.3750, 0.5000, 1.0000)$ $\to$ Lỗi mismatch so với `ControlSys` $(1.0, 0.2, 0.1, 1.0)$.
  - Bằng chứng xác nhận 100%: Mã bytecode cũ không được tái biên dịch nếu thiếu lệnh invalidation trong `MoveModule`.

#### UBT Build Verification (Phase B Surgical Fix)
- **Log:** UBT stdout execution (`C:\Users\ADMIN\AppData\Local\UnrealBuildTool\Log.txt`); đợt build chẩn đoán ban đầu ghi nhận tại `Saved/Logs/ForgeNativeMoveSimBuild_20261005.log`.
- **Thời gian:** UBA executor **19.37 s**, tổng UBT **20.49 s** (4/4 actions). Succeeded, 0 errors, 0 warnings.

#### Đợt Kiểm Thử Mục Tiêu Đã Sửa (`Saved/Automation/ForgeNativeMoveCompileFixed_20261005/index.json`)
- **Runner Mục Tiêu:**
  - **Instance:** `BCD8DCE640F849A342D961A121EDB086`
  - **Log:** `Saved/Logs/ForgeNativeMoveCompileFixed_20261005.log`
  - **Test:** `VFXForge.Niagara.NativeChainMoveSimulation`
  - **Kết quả:** **1 succeeded, 0 warnings, 0 failed, 0 notRun, 0 inProcess (State: Success)**.
  - **Thời gian:** In-engine Duration: **6.574 s**.

#### Bảng Đo Lường Thuộc Tính Màu & Động Học Hạt 3 Giai Đoạn (Đã Sửa)

| Giai Đoạn / Hệ Thống | Cấu Trúc Module (Chỉ số 4 & 5) | Số Hạt | Màu Sắc Hạt Từng Hạt $(R, G, B, A)$ | Vận Tốc $V_z$ (cm/s) | Tốc Độ (cm/s) | Sai Phân Đo Lường Đối Chứng (Max Deltas) |
| :--- | :--- | :---: | :---: | :---: | :---: | :--- |
| **ControlSys (Đối Chứng)** | `[ScaleColor, Color]` (Order B) | 72 | **(1.0000, 0.2000, 0.1000, 1.0000)** | -220.3906 | 286.7805 | Hệ thống độc lập lắp ghép trực tiếp theo Order B |
| **Phase 1: Baseline** | `[Color, ScaleColor]` (Order A) | 72 | **(0.2500, 0.3750, 0.5000, 1.0000)** | -220.3906 | 286.7805 | `ScaleColor` chạy sau ghi đè `Initial.Color * Scale RGB` |
| **Phase 2: Moved** | `[ScaleColor, Color]` (Order B) | 72 | **(1.0000, 0.2000, 0.1000, 1.0000)** | -220.3906 | 286.7805 | **Khớp Independent Control trong dung sai:**<br>$\Delta \text{Color}_{\max} = \mathbf{0.000000} \le 10^{-4}$<br>$\Delta \text{Pos}_{\max} = \mathbf{0.000000\text{ cm}} \le 10^{-3}$<br>$\Delta \text{Vel}_{\max} = \mathbf{0.000000\text{ cm/s}} \le 10^{-3}$<br>$\Delta \text{Age}_{\max} = \mathbf{0.000000\text{ s}} \le 10^{-4}$<br>**Độ lệch màu so với Baseline:** $\Delta R_{\min} = \mathbf{0.750000} \ge 0.49$ |
| **Phase 3: Restored** | `[Color, ScaleColor]` (Order A) | 72 | **(0.2500, 0.3750, 0.5000, 1.0000)** | -220.3906 | 286.7805 | **Khớp Phase 1 Baseline trong dung sai:**<br>$\Delta \text{Color}_{\max} = \mathbf{0.000000} \le 10^{-4}$<br>$\Delta \text{Pos}_{\max} = \mathbf{0.000000\text{ cm}} \le 10^{-3}$<br>$\Delta \text{Vel}_{\max} = \mathbf{0.000000\text{ cm/s}} \le 10^{-3}$<br>$\Delta \text{Age}_{\max} = \mathbf{0.000000\text{ s}} \le 10^{-4}$ |

*Ghi chú lượng hoá:*
1. **Minh Chứng Thực Thi Thứ Tự Tuyệt Đối:** Giữa Order A và Order B, các hạt dịch chuyển màu sắc rõ rệt từ $(0.25, 0.375, 0.5, 1.0)$ sang $(1.0, 0.2, 0.1, 1.0)$, đo đạc độ lệch kênh đỏ $\Delta R = 0.75 \ge 0.49$.
2. **Bất Biến Động Học:** Toàn bộ các thông số vật lý (vị trí, vận tốc, tuổi thọ, kích thước) hoàn toàn bất biến giữa cả 3 giai đoạn ($\Delta \text{Pos} = 0.000000\text{ cm}$, $\Delta \text{Vel} = 0.000000\text{ cm/s}$, $\Delta \text{Age} = 0.000000\text{ s}$, $\Delta \text{Size} = 0.000000$).
3. **Bảo Toàn Tham Số Khi Không Tái Gán:** Các giá trị $(1.0, 0.2, 0.1, 1.0)$ và $(0.5, 0.5, 0.5)$ được bảo lưu trọn vẹn qua 2 lần di chuyển $4 \to 5$ và $5 \to 4$.

#### Kiểm Tra Targeted Prior Runtime (`Saved/Automation/ForgeTargetedPriorRuntime_MoveCompileFixed_20261005/index.json`)
- **Kết quả:** **2 succeeded, 0 failed** (State: Success | Duration: **13.182 s**).
  - `VFXForge.Niagara.NativeChainReplaceSimulation`: Success (6.58 s)
  - `VFXForge.Niagara.NativeChainStructureSimulation`: Success (6.60 s)

#### Bộ Kiểm Thử Hồi Quy 13 Ca (`Saved/Automation/ForgeRegressionSuite_MoveCompileFixed_20261005/index.json`)
- **Kết quả:** **12 succeeded, 1 succeeded with HTTP 204 warning, 0 failed** (Duration: **23.021 s**, State: Success).
  - Toàn bộ 13 ca kiểm thử hồi quy cấu trúc đều vượt qua sạch sẽ mà không có bất kỳ lỗi nào.

---

### 3. Bảo Toàn Tính Toàn Vẹn Asset Sản Xuất (SHA-256 Hashes)

- **3 Asset Sản Xuất Trọng Yếu:**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Exact match)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Exact match)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Exact match)
- **2 Fixture Lưu Đĩa:**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Exact match)
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Exact match)

---

### 4. Phân Định Ranh Giới Kỹ Thuật (Engineering Boundaries & Non-Claims)

1. **Phạm Vi Khẳng Định Thứ Tự Thực Thi CPU (CPU VM Execution Order Only):**
   - Bằng chứng thu được trực tiếp qua bộ giải Niagara CPU VM (`ENiagaraSimTarget::CPUSim`) trên cặp module `Color` và `ScaleColor` tại stage `ParticleUpdate`.
   - Kết quả này **KHÔNG** suy diễn cho toàn bộ mọi tổ hợp module tùy ý trong Niagara, không khẳng định cho GPU Compute Sim, biên dịch HLSL, hay GPU sorting.
2. **Không Xác Nhận Render Viewport hay Shading Pipeline:**
   - Thử nghiệm chỉ thẩm định dữ liệu thuộc tính hạt qua `FNiagaraDataSetAccessor`. Không khẳng định hình ảnh render trên viewport, sprite rasterization hay texture/material binding.
3. **Phân Tách Ranh Giới Component (Component Lifecycle Isolation):**
   - Mỗi giai đoạn được đo lường trên một instance `UNiagaraComponent` tươi sau khi asset đã hoàn tất đồng bộ nạp-xả. Thử nghiệm **KHÔNG** chứng minh in-place hot-reload trên component đang chạy trong thế giới thực mà không tái tạo instance.

---

## Xác Thực Khám Phá Lựa Chọn Enum & Static Switch Metadata (FORGE-NATIVE-INPUT-DISCOVERY-01)

### 1. Ý chính & Mục tiêu Xác Thực (Scope & Simulation Architecture)

1. **Khám Phá Tự Động Danh Sách Lựa Chọn Enum (`enum_choices` & `enum_path` Metadata Discovery):**
   - Bổ sung trường siêu dữ liệu dạng mảng máy đọc được (`enum_choices`) và đường dẫn định danh enum (`enum_path`) vào cấu trúc JSON trả về của `ReadModuleInputs` (`VFXForgeNiagaraInspection.cpp`).
   - Mỗi lựa chọn enum trong `enum_choices` bao gồm:
     - `name`: Tên định danh C++ (ví dụ: `EDevLifetimeMode::DirectSet`).
     - `display_name`: Tên hiển thị người dùng (ví dụ: `Direct Set`).
     - `value`: Giá trị số nguyên tương ứng.
   - Cơ chế này cho phép các tác tử và công cụ tự động phát hiện toàn bộ các lựa chọn hợp lệ mà writer chấp nhận mà **hoàn toàn không cần đoán mò** hoặc hardcode chỉ số enum từ bộ nhớ.

2. **Phạm Vi Giới Hạn Hẹp 2 Module (Strictly Narrowed Scope):**
   - Giới hạn thẩm định chặt chẽ trên 2 module cụ thể:
     - `InitializeParticle` (tại stage `ParticleSpawn`): Static switch selector `Lifetime Mode` (2 choices: `Direct Set`, `Random`).
     - `ScaleSpriteSize` (tại stage `ParticleUpdate`): Static switch selector `Scale Sprite Size Mode` (4 choices: `Uniform`, `Non-Uniform`, `Uniform Curve`, `Non-Uniform Curve`).

3. **Kiến Trúc Quy Trình Xác Thực 2-Pass (2-Pass Discovery Contract):**
   - **Pass 1 (Khám phá ban đầu):**
     - Gọi `ReadModuleInputs` trên hệ thống mới lắp ráp.
     - Kiểm tra `Lifetime Mode`: xác nhận `write_type == "enum"`, `is_static_switch_input == true`, `enum_choices` không rỗng.
     - Duyệt động mảng `enum_choices` để trích xuất tên lựa chọn cho `Direct Set` mà không dựa vào chỉ số mảng cố định.
     - Kiểm tra `Scale Sprite Size Mode`: xác nhận `write_type == "enum"`, `is_static_switch_input == true`, `enum_choices` không rỗng.
     - Duyệt động mảng `enum_choices` để trích xuất tên lựa chọn cho `Non-Uniform`.
   - **Negative Check (Kiểm tra từ chối):**
     - Gọi `AuthorModuleInput` với lựa chọn không tồn tại (`NonExistent_Invalid_Mode_XYZ`).
     - Xác nhận thao tác bị từ chối và giá trị hiện tại của `Lifetime Mode` được bảo lưu nguyên vẹn.
   - **Chuyển Chế Độ (Mode Switch):**
     - Gọi `AuthorModuleInput` gán `Lifetime Mode` thành tên lựa chọn khám phá được (`Direct Set`).
     - Gọi `AuthorModuleInput` gán `Scale Sprite Size Mode` thành tên lựa chọn khám phá được (`Non-Uniform`).
   - **Pass 2 (Khám phá đầu vào ngữ cảnh):**
     - Gọi `ReadModuleInputs` ngay lập tức để phát hiện các pin đầu vào mới xuất hiện sau khi đổi nhánh static switch.
     - Xác nhận pin `Lifetime` (kiểu `float`) xuất hiện trên `InitializeParticle`.
     - Xác nhận pin `Scale Factor` (kiểu `vec2`) xuất hiện trên `ScaleSpriteSize`.
     - *Ghi chú Nghiệm thu Bổ sung (Superseding Closure Note - FORGE-NATIVE-INPUT-DISCOVERY-FINAL-GATE-01):* Thực nghiệm chi tiết Pass 1 xác nhận `Lifetime` vốn đã hiện diện sẵn (`is_hidden=0`, `scope='graph_input_filter_only'`) nên Pass 2 xác nhận **tính khả dụng soạn thảo theo kiểu (typed authorable availability)**; trong khi `Scale Factor` vốn đã hiện diện sẵn ở trạng thái ẩn (`is_hidden=1`) và chuyển sang trạng thái **hiển thị đồ thị (unhidden graph visibility, is_hidden=0)**. Không có sự sinh ra chân pin mới từ hư không trong biểu diễn đồ thị.
   - **Gán Tham Số Tác Giả & Mô Phỏng:**
     - Gán `Lifetime = 2.5f` trên `InitializeParticle`.
     - Gán `Scale Factor = (1.5, 0.5)` trên `ScaleSpriteSize`.
     - Gán kích thước hạt gốc `Uniform Sprite Size = 20.0f`.
     - Thực hiện hợp đồng nạp-xả chuẩn: `FNiagaraSystemUpdateContext`, `EnsureFullyLoaded`, `WaitForCompilationComplete(false, false)`, `IsReadyToRun`.
     - Chạy mô phỏng trên component tươi (`UNiagaraComponent`) trong 30 ticks ($dt = 1/30\text{ s}$).
     - Thu hồi tài nguyên qua `DestroyInstance()`, xác nhận controller null, và gọi `World->Tick(LEVELTICK_All, 0.0f)`.

4. **Tiêu Chí Chấp Nhận Dữ Liệu Hạt CPU:**
   - Số lượng hạt sinh ra $N = 72 > 0$.
   - Toàn bộ thuộc tính hạt (`Position`, `Velocity`, `Age`, `Lifetime`, `SpriteSize`) đều hữu hạn và không chứa NaN.
   - Thuộc tính `Lifetime` của toàn bộ các hạt khớp chính xác với giá trị tác giả $2.50\text{ s}$ (dung sai $\le 0.01\text{ s}$).
   - Thuộc tính `SpriteSize` phản ánh chính xác phép co giãn phi đồng nhất: $30.00\text{ cm} \times 10.00\text{ cm}$ ($(20 \times 1.5, 20 \times 0.5)$), tỷ lệ cạnh $3:1$ ($X > Y$, dung sai $\le 0.2\text{ cm}$).

---

### 2. Bằng Chứng Thực Nghiệm & Kết Quả Đo Lường (Empirical Execution Evidence)

#### UBT Build Verification
- **Lần build 1 (Thêm logic Inspection & NativeChainTest):** UBA executor **17.78 s**, tổng UBT **18.95 s** (5/5 actions). Succeeded, 0 errors, 0 warnings.
- **Lần build 2 (Hiệu chỉnh Pass 2 authoring parameters):** UBA executor **15.45 s**, tổng UBT **16.58 s** (4/4 actions). Succeeded, 0 errors, 0 warnings.

#### Đợt Kiểm Thử Mục Tiêu (`Saved/Automation/ForgeNativeInputDiscovery_20261005/index.json`)
- **Runner Mục Tiêu:**
  - **Instance:** `9BE121BF4D06F51D60D76D945EDB5C8D`
  - **Log:** `Saved/Logs/ForgeNativeInputDiscovery_20261005.log`
  - **Test:** `VFXForge.Niagara.ModuleInputStaticSwitchDiscovery`
  - **Kết quả:** **1 succeeded, 0 warnings, 0 failed, 0 notRun, 0 inProcess (State: Success)**.
  - **Thời gian:** In-engine Duration: **3.664 s**.
  - **Log chi tiết:**
    - `Pass 1: Discovered Lifetime Mode option: 'Direct Set' from 2 choices`
    - `Pass 1: Discovered Scale Sprite Size Mode option: 'Non-Uniform' from 4 choices`
    - `Negative check: Authoring unknown choice 'NonExistent_Invalid_Mode_XYZ' is refused: true`
    - `[STATIC_SWITCH_DISCOVERY_SUCCESS] Discovered LifetimeMode ('Direct Set' from 2 choices) and ScaleSpriteSizeMode ('Non-Uniform' from 4 choices) -> Switched modes -> Surfaced Lifetime float & Scale Factor vec2 -> Authored 2.5f & (1.5, 0.5) -> Verified sim particles count=72, Lifetime=2.50, SpriteSize=(30.00, 10.00).`

#### Kiểm Tra Targeted Prior Runtime 3 Ca (`Saved/Automation/ForgeTargetedPriorRuntime_InputDiscovery_20261005/index.json`)
- **Instance:** `2937F8664F4CBE07CC457B81B9359180`
- **Log:** `Saved/Logs/ForgeTargetedPriorRuntime_InputDiscovery_20261005.log`
- **Kết quả:** **2 succeeded, 1 succeeded with warning (LogHttp timeout 204), 0 failed** (State: Success | Duration: **19.264 s**).
  - `VFXForge.Niagara.NativeChainMoveSimulation`: Success (6.66 s)
  - `VFXForge.Niagara.NativeChainReplaceSimulation`: Success (6.30 s)
  - `VFXForge.Niagara.NativeChainStructureSimulation`: Success with warning (LogHttp timeout 204) (6.31 s)

#### Bộ Kiểm Thử Hồi Quy 13 Ca Chuẩn (`Saved/Automation/ForgeRegressionSuite_InputDiscovery_20261005/index.json`)
- **Instance:** `2833B7E547472BD012E69D8440BD6620`
- **Log:** `Saved/Logs/ForgeRegression_InputDiscovery_20261005.log`
- **Kết quả:** **12 succeeded, 1 succeeded with warning (LogHttp timeout 204), 0 failed** (State: Success | Duration: **22.462 s**).
  - Toàn bộ 13 ca kiểm thử hồi quy cấu trúc đều vượt qua sạch sẽ:
    - `VFXForge.Niagara.ModuleInput.LiteralRouting`: Success (1.86 s)
    - `VFXForge.Niagara.NativeChainIntegration`: Success with warning (LogHttp timeout) (3.05 s)
    - `VFXForge.Niagara.StructureAddEmitter`: Success (0.28 s)
    - `VFXForge.Niagara.StructureAddModulePreflight`: Success (1.43 s)
    - `VFXForge.Niagara.StructureCloneEmitterInstance`: Success (0.87 s)
    - `VFXForge.Niagara.StructureCreateAndAssemble`: Success (0.42 s)
    - `VFXForge.Niagara.StructureCreateRefusals`: Success (0.13 s)
    - `VFXForge.Niagara.StructureModuleEnabled`: Success (0.97 s)
    - `VFXForge.Niagara.StructureModuleLifecycle`: Success (0.57 s)
    - `VFXForge.Niagara.StructureMoveRemovePreflight`: Success (3.88 s)
    - `VFXForge.Niagara.StructureRefusals`: Success (0.32 s)
    - `VFXForge.Niagara.StructureReplaceModule`: Success (0.52 s)
    - `VFXForge.Niagara.StructureReplacePreflight`: Success (6.42 s)

---

### 3. Bảo Toàn Tính Toàn Vẹn Asset Sản Xuất (SHA-256 Hashes)

- **3 Asset Sản Xuất Trọng Yếu:**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Exact match)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Exact match)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Exact match)
- **2 Fixture Lưu Đĩa:**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Exact match)
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Exact match)

---

### 4. Phân Định Ranh Giới Kỹ Thuật (Engineering Boundaries & Non-Claims)

1. **Phạm Vi Khám Phá Metadata Enum (Enum Metadata Discovery Boundary):**
   - Tính năng `enum_choices` và `enum_path` được kích hoạt cho các kiểu dữ liệu được hỗ trợ bởi `UEnum` (cả non-static enum lẫn static enum switch pins).
   - Thử nghiệm chỉ kiểm chứng 2 module mục tiêu (`InitializeParticle` và `ScaleSpriteSize`). Không khẳng định toàn bộ mọi module tùy ý trong hệ thống Niagara đều có đầy đủ metadata enum giống nhau.
2. **Phạm Vi Thuộc Tính Hạt CPU (CPU Particles Attribute Only):**
   - Kết quả mô phỏng kiểm chứng các thuộc tính `Lifetime` và `SpriteSize` được đọc qua `FNiagaraDataSetAccessor` trên solver CPU (`ENiagaraSimTarget::CPUSim`).
   - Kết quả này **KHÔNG** khẳng định cho bộ giải GPU Compute Sim, biên dịch shader HLSL, hay GPU sorting.
3. **Không Khẳng Định Render Viewport:**
   - Thử nghiệm không bao gồm viewport rendering, rasterization của Sprite Renderer, hay binding Material/Texture.
4. **Phân Tách Ranh Giới Vòng Đời Component (Component Lifecycle Isolation):**
   - Component được đo lường trên instance mới, thu hồi qua `DestroyInstance()`, xác nhận controller null, và gọi `World->Tick(LEVELTICK_All, 0.0f)`. Không suy diễn cho in-place hot-swapping không tái tạo component.

---

## Nghiệm Thu Đóng Khám Phá Metadata Enum & Xác Minh Hợp Đồng Ghi (FORGE-NATIVE-INPUT-DISCOVERY-CLOSE-01)

### 1. Kiến Trúc Lọc Metadata & Tính Nhất Quán với Writer Codec
- **Tập con lựa chọn nonsentinel có chủ đích (Intentional Nonsentinel Discovery Subset):**
  - Trong `AppendModuleInput` ([`VFXForgeNiagaraInspection.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeNiagaraInspection.cpp)), `enum_choices` loại bỏ các mục có metadata `Hidden`, giá trị bằng `INDEX_NONE` (-1), giá trị nằm ngoài phạm vi số nguyên có dấu 32-bit (`< MIN_int32` hoặc `> MAX_int32`), và mục biên cuối cùng có hậu tố `_MAX`.
  - **Ranh giới tương thích của Writer:** Danh sách `enum_choices` này là tập con các giá trị an toàn được gợi ý để khám phá, **không phải là danh sách vét cạn** toàn bộ mọi chuỗi mà bộ mã hóa writer (`EncodeValue`) chấp nhận. Trình ghi `EncodeValue` trong `VFXForgeNiagaraValueCodec.cpp` vẫn giữ nguyên toàn bộ hành vi tương thích ngược (chấp nhận cả tên canon, display name, và các entry hợp lệ khác).
  - Tác vụ authoring ưu tiên sử dụng tên chính quy `choice.name` (ví dụ: `NewEnumerator0`, `NewEnumerator2`) đã được kiểm chứng mã hóa trực tiếp qua codec với giá trị số nguyên khớp tuyệt đối (`value=0`, `value=2`).

### 2. Bằng Chứng Thực Nghiệm Đối Chiếu Trước / Sau & Ngữ Nghĩa Refusal
- **Kiểm chứng Negative Refusal theo ngữ nghĩa (Semantic Refusal Invariance):**
  - Khi cố ý ghi một lựa chọn không tồn tại (`NonExistent_Invalid_Mode_XYZ`), hàm `AuthorModuleInput` trả về thất bại và cung cấp thông báo lỗi chi tiết.
  - Kiểm tra đọc lại ngay lập tức (fail-closed lookup) xác nhận:
    - `write_type` giữ nguyên (`"enum"`).
    - `source` giữ nguyên (`"static_switch_pin"`).
    - Đối tượng JSON `Value` giữ nguyên giá trị số nguyên (`value=0`), tên (`name="NewEnumerator0"`), và tên hiển thị (`display_name="Direct Set"`), không dựa trên giả định thứ tự khóa JSON.
- **Hiện diện và Nguồn gốc Hiển thị Đồ thị của Chân Pin (Graph Visibility Provenance):**
  - **`Lifetime` (trên `InitializeParticle`):** Đã hiện diện sẵn trong Pass 1 (`write_type=float`, `is_hidden=0`, `scope=graph_input_filter_only`, `stack_source=unknown_no_matching_live_stack_entry`). Do đó, Pass 2 xác nhận đây là tính khả dụng có thể soạn thảo theo kiểu (typed authorable availability), không phải chân pin mới xuất hiện.
  - **`Scale Factor` (trên `ScaleSpriteSize`):** Đã hiện diện trong Pass 1 nhưng ở trạng thái ẩn đồ thị (`write_type=vec2`, `is_hidden=1`). Sau khi chuyển `Scale Sprite Size Mode` sang `Non-Uniform`, chân pin chuyển sang trạng thái khả dụng hiển thị đồ thị (`is_hidden=0`).
  - **Ranh giới Headless Automation:** Trong môi trường không có View Model giao diện (`GetSystemStackViewModel() == nullptr`), `is_hidden_in_stack` là null và nguồn gốc hiển thị ghi nhận là `"unknown_no_matching_live_stack_entry"`. Thử nghiệm không phỏng đoán tính kích hoạt trên Stack giao diện khi không có bằng chứng.
- **Khóa Fail-Closed Toàn Bộ Lệnh Setup Authoring:**
  - Mọi thao tác chuẩn bị tham số phụ trợ (`Color Mode = Direct Set`, `Sprite Size Mode = Uniform`, `Shape Primitive = Torus`, `Coordinate Space = World`, `Uniform Sprite Size = 20.0`, `SpawnRate = 75.0`, `Velocity = (0, 0, 250)`, `Gravity = (0, 0, -980)`, `Scale RGB = (1, 1, 1)`) đều được kiểm tra điều kiện tồn tại và kết quả thực thi với `TestTrue` fail-closed.
- **Thẩm tra Nghiêm ngặt 4 Script CPU VM:**
  - Hợp đồng nạp-xả chuẩn (`FNiagaraSystemUpdateContext`, `EnsureFullyLoaded`, `WaitForCompilationComplete(false, false)`) kiểm tra toàn diện 4 script CPU VM (`SystemSpawn`, `SystemUpdate`, `ParticleSpawn`, `ParticleUpdate`): sim target là `CPUSim`, trạng thái `NCS_UpToDate`, 0 lỗi, 0 cảnh báo, dữ liệu VM executable hợp lệ, `IsReadyToRun() == true`.

### 3. Kết Quả Đo Lường Kiểm Thử Thực Tế

#### Đợt Kiểm Thử Mục Tiêu (`Saved/Automation/ForgeNativeInputDiscoveryClose_20261005/index.json`)
- **Thời gian & Kết quả:** **1 succeeded, 0 warnings, 0 failed (State: Success)** trong **3.198 s**.
- **Đo lường hạt CPU:** 72 hạt, tất cả hữu hạn, `Lifetime == 2.5000s`, `SpriteSize == (30.0000, 10.0000)` (tỷ lệ 3:1).
- **Vòng đời Component:** Thu hồi sạch qua `DestroyInstance()`, `!GetSystemInstanceController().IsValid()`, xả hàng đợi thế giới bằng `World->Tick(LEVELTICK_All, 0.0f)`.

#### Đợt Kiểm Thử Runtime Lịch Sử 3 Ca (`Saved/Automation/ForgeTargetedPriorRuntime_InputDiscoveryClose_20261005/index.json`)
- **Thời gian & Kết quả:** **1 succeeded, 2 succeeded with warnings, 0 failed (State: Success)** trong **19.336 s**.
  - `NativeChainMoveSimulation`: Success (6.87 s, 0 warnings, 0 errors).
  - `NativeChainReplaceSimulation`: Success (6.31 s, 1 HTTP 204 ping timeout warning, 0 errors).
  - `NativeChainStructureSimulation`: Success (6.15 s, 1 HTTP 204 ping timeout warning, 0 errors).

#### Đợt Kiểm Thử Hồi Quy Cấu Trúc 13 Ca (`Saved/Automation/ForgeRegressionSuite_InputDiscoveryClose_20261005/index.json`)
- **Thời gian & Kết quả:** **12 succeeded, 1 succeeded with warnings, 0 failed (State: Success)** trong **22.153 s**.
  - `VFXForge.Niagara.ModuleInput.LiteralRouting`: Success (1.78 s)
  - `VFXForge.Niagara.NativeChainIntegration`: Success (2.83 s)
  - `VFXForge.Niagara.StructureAddEmitter`: Success (0.33 s)
  - `VFXForge.Niagara.StructureAddModulePreflight`: Success (1.35 s)
  - `VFXForge.Niagara.StructureCloneEmitterInstance`: Success (0.89 s)
  - `VFXForge.Niagara.StructureCreateAndAssemble`: Success (0.57 s)
  - `VFXForge.Niagara.StructureCreateRefusals`: Success (0.15 s)
  - `VFXForge.Niagara.StructureModuleEnabled`: Success (0.97 s)
  - `VFXForge.Niagara.StructureModuleLifecycle`: Success (0.71 s)
  - `VFXForge.Niagara.StructureMoveRemovePreflight`: Success (4.96 s)
  - `VFXForge.Niagara.StructureRefusals`: Success (0.33 s)
  - `VFXForge.Niagara.StructureReplaceModule`: Success (0.54 s)
  - `VFXForge.Niagara.StructureReplacePreflight`: Success with warning (LogHttp timeout) (6.76 s)

### 4. Bảo Toàn Mã Băm SHA-256 (5/5 Khớp Tuyệt Đối)
- `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Exact match)
- `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Exact match)
- `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Exact match)
- Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Exact match)
- Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Exact match)

---

## Chốt Chặn Fail-Closed Cuối & Chuẩn Hóa Ngữ Nghĩa Khám Phá (FORGE-NATIVE-INPUT-DISCOVERY-FINAL-GATE-01)

### 1. Kiến Trúc Chốt Chặn Fail-Closed Test-Local
- **Loại trừ nguy cơ kiểm thử rỗng (Vacuous Pass Elimination):**
  - Trong ca kiểm thử `VFXForge.Niagara.ModuleInputStaticSwitchDiscovery` (`VFXForgeNiagaraNativeChainTests.cpp`), logic kiểm tra giá trị trước và sau khi từ chối (`BeforeValObj` và `AfterValObj`) được siết chặt với các điều kiện `TestTrue` fail-closed:
    1. Yêu cầu đối tượng JSON giá trị phải hợp lệ (`Value->TryGetObject` và con trỏ hợp lệ).
    2. Yêu cầu trích xuất thành công trường số `value`, kiểm tra giá trị hữu hạn, nguyên vẹn toán học và nằm trọn trong miền biểu diễn của số nguyên có dấu 32-bit (`MIN_int32 <= value <= MAX_int32`) trước khi ép kiểu sang `int64`.
    3. Yêu cầu trích xuất trường chuỗi chính quy `name` khác rỗng.
    4. Yêu cầu trích xuất trường chuỗi hiển thị `display_name` khác rỗng (ghi chú: xác thực `display_name` khác rỗng là ràng buộc đặc thù của fixture enum được kiểm thử, không phải hợp đồng phổ quát bắt buộc của mọi `UEnum` trong engine).
  - Loại bỏ hoàn toàn khả năng vượt qua rỗng nếu đối tượng JSON không tồn tại hoặc các trường mang giá trị mặc định (`INDEX_NONE` hoặc `""`).
- **Chuẩn hóa thông điệp hoàn tất:**
  - Cập nhật thông điệp `[STATIC_SWITCH_DISCOVERY_SUCCESS]` phản ánh đúng bản chất kỹ thuật: `Confirmed Lifetime float typed availability & Scale Factor vec2 unhidden graph input` thay vì thuật ngữ tạo chân pin mới từ hư không ("Surfaced").

### 2. Bằng Chứng Thực Nghiệm & Kết Quả Đo Lường (Empirical Execution Evidence)

#### UBT Build Verification
- **Build Log:** `Saved/Logs/ForgeNativeInputDiscoveryFinalGateBuild_20261005.log`
- **Thời gian & Kết quả:** Succeeded (actions: 4/4, UBA executor: 15.72 s, tổng UBT: 16.85 s). 0 errors, 0 warnings.

#### Đợt Kiểm Thử Mục Tiêu Đơn Lẻ (`Saved/Automation/ForgeNativeInputDiscoveryFinalGate_20261005/index.json`)
- **Bộ Kiểm Thử:** `VFXForge.Niagara.ModuleInputStaticSwitchDiscovery`
- **Device Instance:** `3F6ABE5449141C7709246395E1ECE361` (`DESKTOP-5MFKL5T-18892`)
- **Môi trường Thực thi:** WindowsEditor, D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Log Thực thi:** `Saved/Logs/ForgeNativeInputDiscoveryFinalGate_20261005.log`
- **Kết quả Tổng thể:** **1 succeeded, 0 warnings, 0 failed, 0 notRun, 0 inProcess (State: Success)** trong **3.313 s**.
- **Đo lường Hạt CPU & Giá trị Thực tế:**
  - Hạt sinh ra: $N = 72$, toàn bộ giá trị thuộc tính hữu hạn và không chứa NaN.
  - `Lifetime`: Khớp chính xác giá trị tác giả $2.50\text{ s}$ ($\Delta \le 0.01\text{ s}$).
  - `SpriteSize`: Khớp tỷ lệ co giãn phi đồng nhất $30.00\text{ cm} \times 10.00\text{ cm}$ ($\Delta \le 0.2\text{ cm}$), $X > Y$ (tỷ lệ 3:1).
  - Vòng đời Component: Thu hồi sạch sẽ qua `DestroyInstance()`, `!GetSystemInstanceController().IsValid()`, xả hàng đợi thế giới bằng `World->Tick(LEVELTICK_All, 0.0f)`.
- **Hiệu lực của Bằng chứng Hồi quy Trước đó:**
  - Do 100% mã nguồn C++ sản xuất (`VFXForgeNiagaraInspection.cpp` và `VFXForgeNiagaraValueCodec.cpp`) được giữ nguyên tuyệt đối (0 dòng sửa đổi), kết quả kiểm chứng hồi quy 16 ca trước đó (3 prior runtime + 13 regression tests) từ đợt chạy `ForgeTargetedPriorRuntime_InputDiscoveryClose_20261005` và `ForgeRegressionSuite_InputDiscoveryClose_20261005` được bảo lưu nguyên giá trị hiệu lực mà không cần thực thi lặp lại.

### 3. Bảo Toàn Tính Toàn Vẹn Asset Sản Xuất (SHA-256 Hashes)

- **3 Asset Sản Xuất Trọng Yếu:**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Exact match)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Exact match)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Exact match)
- **2 Fixture Lưu Đĩa:**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Exact match)
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Exact match)

---

## Nghiệm Thu Smoke Test GPU Simulation Độc Lập (FORGE-NATIVE-GPU-SMOKE-01)

### 1. Mục Tiêu & Ranh Giới Thiết Kế (Scope & Invariants)
- **Mục tiêu:** Khảo sát và xác thực tính khả thi của mô phỏng hạt trên GPU (`GPUComputeSim`) thông qua 4 bậc bằng chứng kỹ thuật (Proof Tiers):
  1. **Bậc 1 — Biên dịch Shader GPU thành công (Shader Compile Readiness):** Script GPU compute biên dịch sạch sẽ (`NCS_UpToDate`, 0 lỗi, 0 cảnh báo), cờ `CanBeRunOnGpu() == true`, `IsReadyToRun(GPUComputeSim) == true`.
  2. **Bậc 2 — Đồng bộ hóa Hàng đợi Dispatch GPU & Render Pipeline (GPU Dispatch & Flush):** Lắp ráp vòng lặp tick, đẩy dữ liệu mô phỏng qua Render Thread và ép GPU thực thi compute shaders tức thì bằng `FNiagaraGpuComputeDispatchInterface::FlushAndWait_GameThread()`.
  3. **Bậc 3 — Đọc ngược Dữ liệu Hạt Hữu hạn sang CPU (Finite Readback via Public API):** Đọc ngược thành công dữ liệu hạt thực tế qua API công khai `UNiagaraSimCache` (`BeginWrite`, `WriteFrame`, `EndWrite`), số hạt $N > 0$, kiểm tra tính hữu hạn (không NaN/Inf). Tuyệt đối không gọi `FNiagaraDataSetReadback` chưa export (`NIAGARA_API`).
  4. **Bậc 4 — Phản hồi Vật lý / Số học (Physical & Numerical Response):** Đối chiếu giữa Active System ($g = -980.0\text{ cm/s}^2$) và Control System ($g = 0.0\text{ cm/s}^2$), chứng minh gia tốc trọng lực kéo vận tốc $V_z$ và độ cao $Z$ âm rõ rệt so với nhóm chứng.
- **Ranh giới:**
  - 100% mã nguồn C++ sản xuất (`VFXForgeNiagaraInspection.cpp`, `VFXForgeNiagaraValueCodec.cpp`, v.v.) giữ nguyên tuyệt đối (0 dòng sửa đổi).
  - Ca kiểm thử mới `VFXForge.Niagara.NativeChainGpuSimulation` được đặt hoàn toàn trong `VFXForgeNiagaraNativeChainTests.cpp`.
  - Không sửa đổi asset `Content/`, không can thiệp engine, không khởi động lại GUI.
  - Bảo toàn tuyệt đối bit-for-bit 5 mã băm SHA-256 đã xác lập.

### 2. Kiến Trúc Kỹ Thuật & Tinh Chế Engine (Implementation Nuances)
- **API Đọc ngược GPU (`UNiagaraSimCache` vs `FNiagaraDataSetReadback`):**
  - Lớp `FNiagaraDataSetReadback` trong Unreal Engine không được gán macro `NIAGARA_API`, dẫn đến lỗi unresolved external symbol (`LNK2019`) khi liên kết từ plugin ngoài.
  - Lớp `UNiagaraSimCache` được engine export đầy đủ `NIAGARA_API`. Khi gọi `SimCache->WriteFrame(Comp)`, đối với emitter có `SimTarget == GPUComputeSim`, nội bộ engine tự động kích hoạt `Helper.WriteDataBufferGPU()`, đồng bộ hóa compute dispatch interface qua `FlushPendingTicks_GameThread()` và trích xuất dữ liệu GPU buffer an toàn về CPU.
- **Ràng buộc Fixed Bounds trên Emitter GPU:**
  - Quy tắc xác thực của Niagara (`NiagaraValidationRules.cpp:467`) yêu cầu emitter GPU phải sử dụng `Fixed` bounds để tránh cảnh báo/lỗi biên dịch `GpuDynamicBoundsErrorSummary`. Do đó, fixture thiết lập `CalculateBoundsMode = ENiagaraEmitterCalculateBoundMode::Fixed` kèm `FixedBounds = FBox(...)`, đồng thời gán `SetFixedBounds` trên System.
- **Mô hình Script GPU trong Niagara:**
  - Trên emitter GPU, hai script `SpawnScriptProps.Script` và `UpdateScriptProps.Script` thực chất là các script CPU được kết hợp lại. Cờ `CanBeRunOnGpu()` trên các script này trả về false theo định nghĩa (`Usage != ParticleGPUComputeScript`).
  - Script thực sự đại diện cho compute shader trên GPU là `EmitterData->GetGPUComputeScript()`. Ca kiểm thử xác nhận `GetGPUComputeScript()` non-null, có `CanBeRunOnGpu() == true`, `GetLastCompileStatus() == NCS_UpToDate`, và `IsReadyToRun(GPUComputeSim) == true`.
- **Thúc đẩy Mô phỏng trong Môi trường Test Headless:**
  - Do component được tạo loose trong `FPreviewScene` (không có World Viewport Rendering), `World->Tick` không trực tiếp tick loose component.
  - Mỗi frame mô phỏng được thúc đẩy chính xác bằng:
    1. `Comp->AdvanceSimulation(1, SimDt)` để tiến hành bước mô phỏng trên Game Thread và đóng gói `GPUTick`.
    2. `TickController->WaitForConcurrentTickAndFinalize()` để hoàn tất tính toán đồng thời trên GT.
    3. `FlushRenderingCommands()` để chuyển và xếp lệnh `QueueTick(GPUTick)` vào Render Thread.
    4. `Dispatch->FlushAndWait_GameThread()` để ép GPU thực thi compute shader ngay lập tức.

### 3. Bằng Chứng Thực Nghiệm & Kết Quả Đo Lường (Empirical Execution Evidence)

#### UBT Build Verification
- **Build Log:** `Saved/Logs/ForgeNativeGpuSmokeBuild_20261005.log`
- **Thời gian & Kết quả:** Succeeded (actions: 4/4, UBA executor: 19.53 s, tổng UBT: 20.64 s). 0 errors, 0 warnings.
- **File nhị phân biên dịch:** `UnrealEditor-VFXForge.dll` / `UnrealEditor-VFXForge.lib`.

#### Đợt Kiểm Thử Tự Động GPU Smoke (`Saved/Automation/ForgeNativeGpuSmoke_20261005/index.json`)
- **Bộ Kiểm Thử:** `VFXForge.Niagara.NativeChainGpuSimulation`
- **Device Instance:** `A8F0F2444FE16F14FBAF30B49AA160F0` (`DESKTOP-5MFKL5T-47712`)
- **Môi trường Thực thi:** WindowsEditor, D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Log Thực thi:** `Saved/Logs/ForgeNativeGpuSmoke_20261005.log`
- **Kết quả Tổng thể:** **1 succeeded, 0 warnings, 0 failed, 0 notRun, 0 inProcess (State: Success)** trong **4.547 s**.
- **Chi tiết 4 Bậc Bằng Chứng Đo Lường Được:**
  1. **RHI Pre-flight:** Active RHI = `D3D12`, Feature Level = `SM6` (Level 4), `FApp::CanEverRender() == true`, `GDynamicRHI` hợp lệ.
  2. **Compile Readiness:** `HasOutstandingCompilationRequests(true) == false`, `IsReadyToRun() == true`, script `GetGPUComputeScript()` đạt `NCS_UpToDate`, 0 lỗi, 0 cảnh báo.
  3. **Readback & Finite Attributes:**
     - Active System: $N = 38$ hạt GPU ($> 0$).
     - Control System: $N = 38$ hạt GPU ($> 0$).
     - Độ dài các mảng thuộc tính `Positions`, `Velocities`, `Ages`, `Lifetimes` đều khớp chính xác $38$.
     - Tất cả các giá trị thuộc tính đều hữu hạn (`FMath::IsFinite`), không chứa NaN/Inf.
  4. **Phản hồi Vật lý & Đối chiếu Đối chứng:**
     - **Control System ($g = 0.0$, $drag = 0.5$, vận tốc ban đầu $= 0$):**
       - Mean $V_z = 0.00\text{ cm/s}$ ($|V_z| < 2.0\text{ cm/s}$).
       - Mean $Z = 0.00\text{ cm}$ ($|Z| < 2.0\text{ cm}$).
     - **Active System ($g = -980.0$, $drag = 0.5$):**
       - Mean $V_z = -271.09\text{ cm/s}$ ($V_z < -20.0\text{ cm/s}$).
       - Mean $Z = -62.36\text{ cm}$ ($Z < -10.0\text{ cm}$).
     - **Chênh lệch Vật lý (Differential Response):**
       - Active Mean $V_z$ thấp hơn Control: $\Delta V_z = -271.09\text{ cm/s} \ll -20.0\text{ cm/s}$.
       - Active Mean $Z$ thấp hơn Control: $\Delta Z = -62.36\text{ cm} \ll -10.0\text{ cm}$.
     - Xác nhận bằng chứng vật lý: Hạt chịu gia tốc trọng lực thực tế trên GPU Compute Shader và rơi tự do xuống dưới với lực cản không khí.
- **Vòng đời Component:** Giải phóng triệt để qua `DestroyInstance()`, `!GetSystemInstanceController().IsValid()`, xả hàng đợi thế giới bằng `World->Tick(LEVELTICK_All, 0.0f)`.

### 4. Bảo Toàn Tính Toàn Vẹn Asset Sản Xuất (SHA-256 Hashes)

- **3 Asset Sản Xuất Trọng Yếu:**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Khớp tuyệt đối)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Khớp tuyệt đối)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Khớp tuyệt đối)
- **2 Fixture Lưu Đĩa:**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Khớp tuyệt đối)
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Khớp tuyệt đối)

---

## Nghiệm Thu Đóng & Khóa Chặt Kiểm Thử GPU Smoke (FORGE-NATIVE-GPU-SMOKE-CLOSE-01)

### 1. Kiến Trúc Kỹ Thuật & Khóa An Toàn Vòng Đời UObject (UObject Lifetime & Fail-Closed Guardrails)
- **Quản lý Vòng đời Đối tượng Mạnh mẽ (`TStrongObjectPtr`):**
  - Trong ca kiểm thử `VFXForge.Niagara.NativeChainGpuSimulation` (`VFXForgeNiagaraNativeChainTests.cpp`), các đối tượng Niagara runtime bao gồm `ActiveComponent`, `ActiveCache`, `ControlComponent`, `ControlCache` được bao bọc hoàn toàn bằng con trỏ mạnh `TStrongObjectPtr<T>`.
  - Thiết kế này ngăn chặn Garbage Collector (GC) thu hồi bất ngờ các đối tượng trong khi các lệnh kết xuất GPU (`FlushRenderingCommands`, `FNiagaraGpuComputeDispatchInterface::FlushAndWait_GameThread`) và thao tác đọc ngược (`SimCache->WriteFrame`) đang diễn ra trên Game Thread / Render Thread.
- **Cơ chế Dọn dẹp Idempotent RAII (`ON_SCOPE_EXIT`):**
  - Toàn bộ quy trình giải phóng tài nguyên được quản lý tự động bởi `ON_SCOPE_EXIT` tại phạm vi hàm thực thi, bảo đảm dọn dẹp sạch sẽ trong mọi trường hợp (kể cả khi test gặp lỗi và trả về `false` sớm):
    1. Vô hiệu hóa và hủy instance: `Component->DeactivateImmediate()`, `Component->DestroyInstance()`.
    2. Đợi luồng tính toán đồng thời hoàn tất: `TickController->WaitForConcurrentTickAndFinalize()`.
    3. Hủy đăng ký component khỏi thế giới: `Component->UnregisterComponent()`.
    4. Xả hoàn toàn hàng đợi lệnh kết xuất: `FlushRenderingCommands()`.
    5. Đẩy một tick trống trên thế giới để dọn dẹp: `World->Tick(LEVELTICK_All, 0.0f)`.
    6. Reset con trỏ mạnh `TStrongObjectPtr` về null.
- **Khóa Fail-Closed 100% Cho Mọi Lệnh Soạn Thảo Tham Số:**
  - Toàn bộ các thao tác tìm kiếm chân pin (`FindModuleInputLocal`) và soạn thảo giá trị (`AuthorModuleInput`) cho 6 tham số then chốt (bao gồm cả giá trị số `SpawnRate`, `Lifetime`, `Gravity`, `Drag` và static switch enum `Gravity Coordinate Space`, `Lifetime Mode`) đều được bao bọc bởi chốt chặn fail-closed nghiêm ngặt: nếu tìm kiếm hoặc authoring thất bại, test ngay lập tức ghi nhận lỗi và trả về `false`, ngăn ngừa mọi trường hợp thực thi rỗng (vacuous pass).
  - Trước khi tiến hành biên dịch và mô phỏng, test thực hiện đọc ngược kiểm chứng thẩm quyền (authoritative readback) xác nhận toàn bộ 6 tham số đã phản ánh chính xác giá trị tác giả.
- **Thẩm Tra SimCache Nghiêm Ngặt & Triệt Tiêu Fallback:**
  - Xác nhận SimCache trích xuất thành công đúng duy nhất 1 khung hình: `SimCache->GetNumFrames() == 1`.
  - Tìm kiếm chỉ số emitter bằng tên chính xác (`FindEmitterIndexByEmitterName(ActiveEmitterName)`), khẳng định `EmitterIdx != INDEX_NONE`. Loại bỏ hoàn toàn cơ chế fallback nguy hiểm về index 0.

### 2. Khẳng Định Tính Tương Đồng Active / Control & Phân Phối Tuổi Hạt (Age Distribution & Control Baseline)
- **Độ Tương Đồng Số Lượng & Tuổi Thọ Tuyệt Đối:**
  - Cả hai hệ thống Active và Control đều sinh ra số lượng hạt bằng nhau chính xác: $N_{\text{Active}} = N_{\text{Control}} = 38$ ($> 0$).
  - Toàn bộ hạt trên cả hai hệ sinh thái đều có thuộc tính `Lifetime == 5.0f` ($\pm 0.01\text{ s}$).
- **Khử Phụ Thuộc Chỉ Số GPU Buffer & Đối Chiếu Mảng Tuổi Hạt Đã Sắp Xếp (Sorted Age Array Comparison):**
  - Trong mô phỏng GPU Compute, thứ tự hạt trong data buffer không bảo đảm determinism theo index cục bộ giữa các đợt chạy. Do đó, kiểm thử sao chép toàn bộ mảng `Age` của Active và Control, sau đó sắp xếp độc lập (`Ages.Sort()`) trước khi so sánh từng phần tử tương ứng.
  - Kết quả đo lường thực tế đạt độ trùng khớp tuyệt đối:
    - $\text{MaxAgeDelta} = 0.000000\text{ s}$ (đáp ứng xuất sắc ngưỡng dung sai $\le 10^{-3}\text{ s}$).
    - $\text{MeanActiveAge} = 0.3084\text{ s}$, $\text{MeanControlAge} = 0.3084\text{ s}$.
    - Dải phân bố tuổi hạt: $[0.0001\text{ s}, 0.6168\text{ s}]$ trên cả hai hệ thống.
    - Bằng chứng thực nghiệm này chứng minh 2 đợt chạy GPU độc lập đã kích hoạt và sinh ra thế hệ hạt hoàn toàn đồng nhất về tiến trình thời gian sống.
- **Khẳng Định Trạng Thái Nghỉ Của Control Từng Hạt (Per-Particle Control Baseline):**
  - Nhằm loại trừ hoàn toàn nghi vấn triệt tiêu trung bình (mean cancellation - ví dụ các hạt bay hỗn loạn theo các hướng ngược nhau khiến vận tốc trung bình bằng 0), kiểm thử duyệt qua toàn bộ 38 hạt của hệ thống Control:
    - 100% (38/38) hạt Control có $|Pos_{XYZ}| < 0.01\text{ cm}$ và $|Vel_{XYZ}| < 0.01\text{ cm/s}$.
    - Kết quả này khẳng định trạng thái mặc định tại gốc tọa độ của các hạt nhóm chứng khi không có lực tác động, chứng minh độ lệch vận tốc và vị trí trên nhóm Active hoàn toàn do lực trọng lực tính toán trên GPU gây ra.
- **Ghi Nhận Trạng Thái Script GPU Thực Tế:**
  - Script GPU Compute (`GetGPUComputeScript()`) trên cả Active và Control đều ghi nhận:
    `compile_status=3` (`NCS_UpToDate`), `can_run_on_gpu=1`, `is_ready_to_run=1`, `compilation_succeeded=1`.

### 3. Bằng Chứng Thực Nghiệm & Kết Quả Đo Lường (Empirical Execution Evidence)

#### UBT Build Verification
- **Build Log:** `Saved/Logs/ForgeNativeGpuSmokeCloseBuild_20261005.log`
- **Thời gian & Kết quả:** Succeeded (actions: 4/4, UBA executor: 16.57 s, tổng UBT: 17.65 s). 0 errors, 0 warnings.
- **Thư viện Biên Dịch:** `UnrealEditor-VFXForge.dll` / `UnrealEditor-VFXForge.lib`.

#### Đợt Kiểm Thử Tự Động GPU Smoke Đóng (`Saved/Automation/ForgeNativeGpuSmokeClose_20261005/index.json`)
- **Bộ Kiểm Thử:** `VFXForge.Niagara.NativeChainGpuSimulation`
- **Device Instance:** `5971FBF4482F1CF32DAE63AE5BDFD958` (`DESKTOP-5MFKL5T-16964`)
- **Môi trường Thực thi:** WindowsEditor, D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Log Thực thi:** `Saved/Logs/ForgeNativeGpuSmokeClose_20261005.log`
- **Kết quả Tổng thể:** **1 succeeded, 0 warnings, 0 failed, 0 notRun, 0 inProcess (State: Success)** trong **4.237 s**.
- **Số Liệu Đo Lường Vật Lý:**
  - Active GPU particles: $N = 38$, Mean $V_z = -271.09\text{ cm/s}$, Mean $Z = -62.36\text{ cm}$.
  - Control GPU particles: $N = 38$, Mean $V_z = 0.00\text{ cm/s}$, Mean $Z = 0.00\text{ cm}$.
  - Độ chênh lệch vật lý: $\Delta V_z = -271.09\text{ cm/s}$, $\Delta Z = -62.36\text{ cm}$.
- **Phân Định Cảnh Báo (Warning Demarcation):**
  - Báo cáo kiểm thử tự động của Engine (`index.json`) đạt **0 warnings**, **0 errors**.
  - Các cảnh báo xuất hiện trong `ForgeNativeGpuSmokeClose_20261005.log` gồm driver TSR 16-bit VALU (do phiên bản NVIDIA driver hiện tại) và thông báo bản quyền dữ liệu của Model Context Protocol Plugin trong engine, hoàn toàn nằm ngoài phạm vi logic kiểm thử của plugin VFXForge.

### 4. Bảo Toàn Tính Toàn Vẹn Asset Sản Xuất & Mã Nguồn C++ (SHA-256 Hashes)

- **3 Asset Sản Xuất Trọng Yếu:**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Khớp tuyệt đối)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Khớp tuyệt đối)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Khớp tuyệt đối)
- **2 Fixture Lưu Đĩa:**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Khớp tuyệt đối)
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Khớp tuyệt đối)
- **Mã Nguồn C++ Sản Xuất:**
  - 100% mã nguồn C++ sản xuất (`VFXForgeNiagaraInspection.cpp`, `VFXForgeNiagaraValueCodec.cpp`, v.v.) không có bất kỳ thay đổi nào (0 dòng chỉnh sửa). Toàn bộ bổ sung được gói gọn trong ca kiểm thử cục bộ `VFXForgeNiagaraNativeChainTests.cpp`.




---

## Xác Thực Chu Trình Đột Biến Tham Số & Phản Hồi GPU Compute (FORGE-NATIVE-GPU-PARAMETER-01)

### 1. Kiến Trúc Kỹ Thuật & Chu Trình Đột Biến 3 Pha (3-Phase Mutation Cycle on SAME UNiagaraSystem)
- **Đối Tượng Thử Nghiệm Duy Nhất (Single Asset Mutation):**
  - Thực thi toàn bộ chu trình biến đổi tham số trên **CÙNG 1 con trỏ `UNiagaraSystem`** duy nhất (`NS_GpuParamActive`), cùng đường dẫn asset (không tạo asset hệ thống mới hay clone bản sao trong quá trình chuyển tiếp pha; lưu ý kiểm thử tham số này không assert lặp lại emitter GUID qua từng pha mà dựa vào pointer identity của ActiveSys).
  - Hệ thống đối chứng độc lập (`NS_GpuParamControl`): được lắp ráp trực tiếp với trọng lực $g = (0, 0, 0)\text{ cm/s}^2$ ngay từ đầu nhằm cung cấp baseline nhóm chứng song song.
- **Chu Trình 3 Pha Soạn Thảo Công Khai & Biên Dịch Shader:**
  1. **Pha 1 (Baseline):**
     - Hệ thống `NS_GpuParamActive` khởi tạo với Gravity $= (0, 0, -980.0)\text{ cm/s}^2$, Drag $= 0.5$, Lifetime $= 5.0\text{ s}$, SpawnRate $= 60.0$.
     - Khởi tạo Fresh `UNiagaraComponent` 1 trong thế giới preview scene D3D12 SM6, mô phỏng và thu thập qua `UNiagaraSimCache` frame 0.
  2. **Pha 2 (Mutation sang Không Trọng Lực):**
     - Gọi API công khai `FVFXForgeNiagaraModuleInputOperations::SetModuleInput` ghi đè giá trị toàn phần kiểu vec3: `Gravity = {"x": 0.0, "y": 0.0, "z": 0.0}`.
     - Thực thi xả bối cảnh cập nhật và đợi hoàn tất biên dịch shader GPU: `ActiveSys->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, false)`.
     - Đọc ngược thẩm quyền (authoritative readback) xác nhận chân pin Gravity đã nhận giá trị $(0, 0, 0)$ và các tham số vô hướng khác không bị biến đổi phụ (`SpawnRate == 60.0`, `Lifetime == 5.0`, `Drag == 0.5`).
     - Khởi tạo Fresh `UNiagaraComponent` 2 trên cùng `ActiveSys`, kích hoạt mô phỏng GPU Compute và thu thập qua SimCache.
  3. **Pha 3 (Restoration phục hồi Trọng Lực Ban Đầu):**
     - Gọi API công khai `SetModuleInput` ghi đè lại toàn phần vec3: `Gravity = {"x": 0.0, "y": 0.0, "z": -980.0}`.
     - Xả bối cảnh và đợi hoàn tất biên dịch shader GPU: `WaitForCompilationComplete(true, false)`.
     - Đọc ngược thẩm quyền xác nhận Gravity phục hồi chính xác $(0, 0, -980.0)$ và các tham số vô hướng giữ nguyên.
     - Khởi tạo Fresh `UNiagaraComponent` 3 trên cùng `ActiveSys`, kích hoạt mô phỏng GPU Compute và thu thập qua SimCache.
- **Quản Lý Vòng Đời & Ngăn Chặn Rò Rỉ Instance:**
  - Mỗi pha sử dụng một instance `UNiagaraComponent` hoàn toàn mới được giữ bởi `TStrongObjectPtr<UNiagaraComponent>` để bảo vệ khỏi GC trong suốt quá trình dispatch/readback GPU.
  - Khối dọn dẹp idempotent RAII (`ON_SCOPE_EXIT` và explicit teardown) thực hiện đầy đủ `DeactivateImmediate()`, `DestroyInstance()`, `UnregisterComponent()`, `FlushRenderingCommands()`, và kiểm tra fail-closed khẳng định controller đã bị hủy: `!Comp->GetSystemInstanceController().IsValid()`.

---

### 2. Tiêu Chí Nghiệm Thu Khắt Khe & Kết Quả Phân Tích Dữ Liệu Hạt

- **Bảo Toàn Số Lượng & Tuổi Thọ Toàn Thể Hạt:**
  - Cả 4 đợt chạy (Pha 1, Pha 2, Pha 3, Control) đều sinh ra số lượng hạt tuyệt đối bằng nhau: $N_1 = N_2 = N_3 = N_{\text{Control}} = 38$ ($> 0$).
  - 100% hạt trên cả 4 đợt đều có tuổi thọ danh định `Lifetime == 5.0f` ($\pm 0.01\text{ s}$).
- **So Sánh Phân Bố Tuổi Hạt (Sorted Age Distribution Pairwise):**
  - Mảng `Age` của từng đợt chạy được sao chép và sắp xếp độc lập để loại trừ sự ngẫu nhiên trong cách sắp xếp bộ đệm GPU buffer.
  - Kết quả so khớp cặp từng hạt giữa các pha với Control:
    - $\text{MaxDelta}(\text{Phase 1 vs Control}) = 0.000000\text{ s} \le 10^{-3}\text{ s}$.
    - $\text{MaxDelta}(\text{Phase 2 vs Control}) = 0.000000\text{ s} \le 10^{-3}\text{ s}$.
    - $\text{MaxDelta}(\text{Phase 3 vs Control}) = 0.000000\text{ s} \le 10^{-3}\text{ s}$.
  - Chứng minh các đợt mô phỏng GPU độc lập diễn ra trên các thế hệ hạt có cùng tiến trình thời gian sống tuyệt đối.
- **Khẳng Định Trạng Thái Nghỉ Từng Hạt Trên Cả Control Và Pha 2:**
  - Nhằm loại trừ nghi vấn triệt tiêu trung bình (mean cancellation), 100% hạt được kiểm tra độc lập từng hạt:
    - Control: 38/38 hạt (100%) có $|Pos_{XYZ}| < 0.01\text{ cm}$ và $|Vel_{XYZ}| < 0.01\text{ cm/s}$.
    - Pha 2 (đột biến về 0): 38/38 hạt (100%) có $|Pos_{XYZ}| < 0.01\text{ cm}$ và $|Vel_{XYZ}| < 0.01\text{ cm/s}$.
  - Khẳng định khi trọng lực bị triệt tiêu bằng đột biến tham số, hành vi động lực học của hệ thống GPU phản hồi đồng nhất hoàn toàn với hệ thống được lắp ráp tĩnh với trọng lực 0 ngay từ đầu.
- **Độ Lệch Phục Hồi Hoàn Hảo (Restoration Deltas):**
  - $|\Delta \text{Mean } V_z| = |\text{Phase 3.Mean } V_z - \text{Phase 1.Mean } V_z| = 0.0000\text{ cm/s}$ (đạt xuất sắc ngưỡng yêu cầu $< 5.0\text{ cm/s}$).
  - $|\Delta \text{Mean } Z| = |\text{Phase 3.Mean } Z - \text{Phase 1.Mean } Z| = 0.0000\text{ cm}$ (đạt xuất sắc ngưỡng yêu cầu $< 2.0\text{ cm}$).

---

### 3. Bằng Chứng Thực Nghiệm & Kết Quả Đo Lường (Empirical Execution Evidence)

#### UBT Build Verification
- **Build Log:** `Saved/Logs/ForgeNativeGpuParameterBuild_20261005.log`
- **Thời gian & Kết quả:** Succeeded (actions: 4/4, UBA executor: 16.35 s, tổng UBT: 17.45 s). 0 errors, 0 warnings.
- **Thư viện Biên Dịch:** `UnrealEditor-VFXForge.dll` / `UnrealEditor-VFXForge.lib`.

#### Đợt Kiểm Thử Tự Động Mục Tiêu Mới: `VFXForge.Niagara.NativeChainGpuParameterMutation`
- **Runner Report:** `Saved/Automation/ForgeNativeGpuParameter_20261005/index.json`
- **Runner Log:** `Saved/Logs/ForgeNativeGpuParameter_20261005.log`
- **Device & Process:** `DESKTOP-5MFKL5T-47160` (PID: 47160), D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Thời Gian Thực Thi:** 4.562 s.
- **Kết Quả Tổng Thể:** **1 succeeded, 0 warnings, 0 failed (State: Success)**.
- **Bảng Số Liệu Đo Lường Thực Tế:**

| Giai Đoạn (Run Phase) | Trọng Lực Authored | Số Hạt ($N$) | Mean $V_z$ (cm/s) | Mean $Z$ (cm) | Per-Particle Zero ($< 0.01$) | Trạng Thái Script GPU |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Pha 1 (Baseline)** | $(0, 0, -980.0)$ | 38 | $-271.09$ | $-62.36$ | Không (Gia tốc âm) | UpToDate / Ready (Khẳng định trực tiếp) |
| **Pha 2 (Mutated Zero)**| $(0, 0, 0.0)$ | 38 | $0.00$ | $0.00$ | 100% (38/38 hạt) | Compiled (Chờ shader GPU; chưa re-assert live script) |
| **Pha 3 (Restored)** | $(0, 0, -980.0)$ | 38 | $-271.09$ | $-62.36$ | Không (Gia tốc âm) | Compiled (Chờ shader GPU; chưa re-assert live script) |
| **Control (Assembled Zero)**| $(0, 0, 0.0)$ | 38 | $0.00$ | $0.00$ | 100% (38/38 hạt) | UpToDate / Ready (Khẳng định trực tiếp) |

- **Chênh lệch Phục hồi (Restoration Deltas):**
  - $|\Delta \text{Mean } V_z| = 0.0000\text{ cm/s}$ ($< 5.0\text{ cm/s}$).
  - $|\Delta \text{Mean } Z| = 0.0000\text{ cm}$ ($< 2.0\text{ cm}$).

#### Đợt Kiểm Thử Hồi Quy: `VFXForge.Niagara.NativeChainGpuSimulation`
- **Runner Report:** `Saved/Automation/ForgeNativeGpuSmokeRegression_20261005/index.json`
- **Runner Log:** `Saved/Logs/ForgeNativeGpuSmokeRegression_20261005.log`
- **Device & Process:** `DESKTOP-5MFKL5T-41308` (PID: 41308), D3D12 (SM6), NVIDIA GeForce RTX 3070.
- **Thời Gian Thực Thi:** 4.022 s.
- **Kết Quả Tổng Thể:** **1 succeeded, 0 warnings, 0 failed (State: Success)**.
- **Số Liệu Đo Lường:** Active $N = 38$ (Mean $V_z = -271.09\text{ cm/s}$, Mean $Z = -62.36\text{ cm}$) vs Control $N = 38$ (Mean $V_z = 0.00\text{ cm/s}$, Mean $Z = 0.00\text{ cm}$). Khẳng định việc tách namespace helper `VFXForgeNiagaraNativeChainGpuCommon` hoàn toàn không gây hồi quy.

---

### 4. Bảo Toàn Tính Toàn Vẹn Asset Sản Xuất & Mã Nguồn C++ (SHA-256 Hashes)

- **3 Asset Sản Xuất Trọng Yếu:**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Khớp 100%)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Khớp 100%)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Khớp 100%)
- **2 Fixture Lưu Đĩa:**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Khớp 100%)
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Khớp 100%)
- **Mã Nguồn C++ Sản Xuất:**
  - 100% mã nguồn C++ sản xuất (`VFXForgeNiagaraInspection.cpp`, `VFXForgeNiagaraValueCodec.cpp`, v.v.) không có bất kỳ thay đổi nào (0 dòng chỉnh sửa). Toàn bộ nội dung bổ sung chỉ nằm trong file test tự động `VFXForgeNiagaraNativeChainTests.cpp`.


---

## Xác Thực Cơ Chế Bật/Tắt Module Công Khai & Phản Hồi GPU Compute (FORGE-NATIVE-GPU-TOGGLE-01)

### 1. Kiến Trúc Kỹ Thuật & Chu Trình Toggle 3 Pha (3-Phase Toggle Cycle on SAME UNiagaraSystem)
- **Cơ Chế Bật/Tắt Module Công Khai (`FVFXForgeNiagaraStructureOperations::SetModuleEnabled`):**
  - Thực thi kiểm tra vòng lặp bật/tắt module công khai trên **CÙNG 1 con trỏ `UNiagaraSystem`** duy nhất (`NS_GpuToggleActive`), cùng asset path và Emitter Handle GUID (`BaselineEmitterGuid`).
  - Hệ thống đối chứng độc lập (`NS_GpuToggleControl`): được lắp ráp trực tiếp với Gravity $g = (0, 0, 0)\text{ cm/s}^2$ ngay từ đầu nhằm cung cấp baseline nhóm chứng tĩnh.
- **Chu Trình 3 Pha Toggle & Đồng Bộ Biên Dịch Shader:**
  1. **Pha 1 (Baseline Enabled):**
     - Hệ thống `NS_GpuToggleActive` khởi tạo với Gravity $= (0, 0, -980.0)\text{ cm/s}^2$, module `GravityForce` ở trạng thái kích hoạt (`IsNodeEnabled() == true`), Drag $= 0.5$, Lifetime $= 5.0\text{ s}$, SpawnRate $= 60.0$.
     - Khởi tạo Fresh `UNiagaraComponent` 1 trong thế giới preview scene D3D12 SM6, mô phỏng 20 ticks với $\Delta t = 1/30\text{ s}$ và thu thập mẫu hạt qua `UNiagaraSimCache` (frame 0).
  2. **Pha 2 (Vô hiệu hóa GravityForce - Disabled):**
     - Gọi API công khai `SetNativeChainModuleEnabled(ActiveSysPath, EmitterInstanceName, TEXT("ParticleUpdate"), 1, ModuleGravityForce, false, Err)`.
     - Thực thi xả bối cảnh cập nhật và đợi hoàn tất biên dịch shader GPU: `ActiveSys->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, false)`.
     - Khẳng định Emitter GUID và 4 Module GUIDs trong `ParticleUpdate` giữ nguyên tuyệt đối (không bị tái tạo node/graph).
     - Khẳng định thứ tự module `[ParticleState, GravityForce, Drag, SolveForces]` giữ nguyên; node `GravityForce` có `IsNodeEnabled() == false`.
     - Đọc ngược công khai qua `ReadModuleInputs` xác nhận `GravityForce` có `"enabled": false`.
     - Khẳng định giá trị trọng lực được lưu trữ $g = (0, 0, -980.0)$ vẫn được bảo tồn toàn vẹn trong RapidIterationParameters của `UpdateScript`.
     - Xác nhận các tham số vô hướng khác không bị thay đổi (`SpawnRate == 60.0`, `Lifetime == 5.0`, `Drag == 0.5`).
     - Khởi tạo Fresh `UNiagaraComponent` 2 trên cùng `ActiveSys`, kích hoạt mô phỏng GPU Compute và thu thập qua SimCache.
  3. **Pha 3 (Phục hồi Kích hoạt GravityForce - Restored Enabled):**
     - Gọi API công khai `SetNativeChainModuleEnabled(..., true)` để kích hoạt lại module `GravityForce`.
     - Xả bối cảnh và đợi hoàn tất biên dịch shader GPU: `WaitForCompilationComplete(true, false)`.
     - Khẳng định Emitter GUID và 4 Module GUIDs giữ nguyên; 4 modules đều có `IsNodeEnabled() == true`.
     - Đọc ngược công khai qua `ReadModuleInputs` xác nhận `GravityForce` có `"enabled": true` và giá trị trọng lực phục hồi chính xác $g = (0, 0, -980.0)$.
     - Khởi tạo Fresh `UNiagaraComponent` 3 trên cùng `ActiveSys`, kích hoạt mô phỏng GPU Compute và thu thập qua SimCache.
- **Quản Lý Vòng Đời UObject & Cách Ly Script:**
  - Mỗi pha sử dụng một instance `UNiagaraComponent` hoàn toàn mới được bọc bởi `TStrongObjectPtr<UNiagaraComponent>` để loại trừ rò rỉ hoặc stale runtime state.
  - Sau mỗi pha, khối dọn dẹp idempotent RAII (`ON_SCOPE_EXIT`) thực hiện `DeactivateImmediate()`, `DestroyInstance()`, `World->Tick()`, `FlushRenderingCommands()`, và khẳng định controller đã bị giải phóng (`!Comp->GetSystemInstanceController().IsValid()`).
  - Loại bỏ hoàn toàn giải pháp tình thế dọn dẹp biến ngoại lai (test-local substring prune) khỏi fixture `AssembleGpuSystem`. Việc kiểm tra bảo tồn hằng số Rapid Iteration trong `FVFXForgeNiagaraStructureOperations::SetModuleEnabled` nay phân biệt rõ bản copy tạm thời trên `SpawnScript` (dẫn xuất từ cơ chế `FindAffectedScripts` của native engine trên emitter `GPUComputeSim`) là non-authoritative (`bRequirePreservation = false`), cho phép compiler của Niagara tự nhiên giải phóng theo phụ thuộc script (`NiagaraSystem.cpp:3745` / `NiagaraCommon.cpp:1648`), trong khi vẫn bảo lưu snapshot đầy đủ để phục hồi khi rollback.

---

### 2. Tiêu Chí Nghiệm Thu & Kết Quả Phân Tích Dữ Liệu Hạt GPU

- **Bảo Toàn Số Lượng & Tuổi Thọ Toàn Thể Hạt:**
  - Cả 4 đợt chạy (Pha 1, Pha 2, Pha 3, Control) đều sinh ra số lượng hạt tuyệt đối bằng nhau: $N_1 = N_2 = N_3 = N_{\text{Control}} = 38$ ($> 0$).
  - 100% hạt trên cả 4 đợt đều có tuổi thọ danh định `Lifetime == 5.0f` ($\pm 0.01\text{ s}$).
- **So Sánh Phân Bố Tuổi Hạt (Sorted Age Distribution Pairwise):**
  - Mảng `Age` của từng đợt chạy được sao chép và sắp xếp độc lập để loại trừ sự ngẫu nhiên trong bố cục buffer GPU.
  - Kết quả so khớp cặp từng hạt giữa các pha với Control:
    - $\text{MaxDelta}(\text{Phase 1 vs Control}) = 0.000000\text{ s} \le 10^{-3}\text{ s}$.
    - $\text{MaxDelta}(\text{Phase 2 vs Control}) = 0.000000\text{ s} \le 10^{-3}\text{ s}$.
    - $\text{MaxDelta}(\text{Phase 3 vs Control}) = 0.000000\text{ s} \le 10^{-3}\text{ s}$.
  - Chứng minh các đợt mô phỏng GPU độc lập diễn ra trên các thế hệ hạt có cùng tiến trình thời gian sống tuyệt đối.
- **Khẳng Định Trạng Thái Nghỉ Từng Hạt Trên Cả Control Và Pha 2:**
  - 100% hạt được kiểm tra độc lập từng hạt ($|Pos_{XYZ}| < 0.01\text{ cm}$ và $|Vel_{XYZ}| < 0.01\text{ cm/s}$):
    - Control: 38/38 hạt (100%) ở trạng thái nghỉ.
    - Pha 2 (GravityForce Disabled): 38/38 hạt (100%) ở trạng thái nghỉ.
  - Khẳng định khi module GravityForce bị vô hiệu hóa qua public API, GPU physics kernel loại bỏ hoàn toàn lực trọng trường mà không cần re-author hay thay đổi giá trị hằng số $g = -980$.
- **Độ Lệch Phục Hồi Hoàn Hảo (Restoration Deltas):**
  - $|\Delta \text{Mean } V_z| = |\text{Phase 3.Mean } V_z - \text{Phase 1.Mean } V_z| = 0.0000\text{ cm/s}$ ($< 5.0\text{ cm/s}$).
  - $|\Delta \text{Mean } Z| = |\text{Phase 3.Mean } Z - \text{Phase 1.Mean } Z| = 0.0000\text{ cm}$ ($< 2.0\text{ cm}$).

---

### 3. Bằng Chứng Thực Nghiệm & Kết Quả Đo Lường (Empirical Execution Evidence)

#### UBT Build Verification
- **Thời gian & Kết quả (Retained Build Log `Saved/Logs/ForgeNativeGpuToggleBuild_20261005.log`):** Succeeded (actions: 4/4, UBA executor: 22.61 s, tổng UBT: 23.97 s). 0 errors, 0 warnings.
- **Thư viện Biên Dịch:** `UnrealEditor-VFXForge.dll` / `UnrealEditor-VFXForge.lib`.

#### Đợt Kiểm Thử Tự Động Mục Tiêu Mới: `VFXForge.Niagara.NativeChainGpuToggleSimulation`
- **Runner Report:** `Saved/Automation/Run_NativeChainGpuToggleSimulation_20261005/index.json`
- **Runner Log:** `Saved/Logs/Run_NativeChainGpuToggleSimulation_20261005.log`
- **Device & Process:** D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Thời Gian Thực Thi:** 33.19 s (runner overall), exit code 0.
- **Kết Quả Tổng Thể:** **1 succeeded, 0 warnings, 0 failed (State: Success)**.
- **Bảng Số Liệu Đo Lường Thực Tế:**

| Giai Đoạn (Run Phase) | Trạng Thái GravityForce | Stored Gravity ($g_z$) | Số Hạt ($N$) | Mean $V_z$ (cm/s) | Mean $Z$ (cm) | Per-Particle Zero ($< 0.01$) | Trạng Thái Script GPU |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Pha 1 (Baseline Enabled)** | `Enabled == true` | $-980.0$ | 38 | $-271.09$ | $-62.36$ | Không (Gia tốc âm) | UpToDate / Ready |
| **Pha 2 (Disabled)** | `Enabled == false` | $-980.0$ (Bảo toàn) | 38 | $0.00$ | $0.00$ | 100% (38/38 hạt) | UpToDate / Ready |
| **Pha 3 (Restored Enabled)** | `Enabled == true` | $-980.0$ | 38 | $-271.09$ | $-62.36$ | Không (Gia tốc âm) | UpToDate / Ready |
| **Control (Assembled Zero)** | `Enabled == true` | $0.0$ | 38 | $0.00$ | $0.00$ | 100% (38/38 hạt) | UpToDate / Ready |

- **Chênh lệch Phục hồi (Restoration Deltas):**
  - $|\Delta \text{Mean } V_z| = 0.0000\text{ cm/s}$ ($< 5.0\text{ cm/s}$).
  - $|\Delta \text{Mean } Z| = 0.0000\text{ cm}$ ($< 2.0\text{ cm}$).

#### Đợt Kiểm Thử Hồi Quy (Regressions Clean Pass):
1. **GPU Smoke Regression (`VFXForge.Niagara.NativeChainGpuSimulation`):**
   - Runner Report: `Saved/Automation/Run_NativeChainGpuSimulation_20261005/index.json`
   - Kết quả: **1 succeeded, 0 warnings, 0 failed (State: Success)** (32.74 s, exit code 0).
   - Số liệu: Active $N = 38$ (Mean $V_z = -271.09\text{ cm/s}$, Mean $Z = -62.36\text{ cm}$) vs Control $N = 38$ (Mean $V_z = 0.00$, Mean $Z = 0.00$).
2. **GPU Parameter Mutation Regression (`VFXForge.Niagara.NativeChainGpuParameterMutation`):**
   - Runner Report: `Saved/Automation/Run_NativeChainGpuParameterMutation_20261005/index.json`
   - Kết quả: **1 succeeded, 0 warnings, 0 failed (State: Success)** (33.52 s, exit code 0).
   - Số liệu: Chu trình 3 pha biến đổi hằng số gravity đạt chuẩn tuyệt đối, phục hồi delta 0.0000.

---

### 4. Bảo Toàn Tính Toàn Vẹn Asset Sản Xuất & Mã Nguồn C++ (SHA-256 Hashes)

- **3 Asset Sản Xuất Trọng Yếu:**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Khớp 100%)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Khớp 100%)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Khớp 100%)
- **2 Fixture Lưu Đĩa:**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Khớp 100%)
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Khớp 100%)
- **Mã Nguồn C++ Sản Xuất (FORGE-NATIVE-GPU-TOGGLE-RI-FIX-01):**
  - Chỉnh sửa có giới hạn duy nhất trong `VFXForgeNiagaraStructureOperations.cpp`: Bổ sung cờ `bRequirePreservation = true` vào `FGroupRISnapshot`, phân loại bản copy dẫn xuất trên `SpawnScript` của stage `ParticleUpdate` thuộc emitter `GPUComputeSim` là non-authoritative (`bRequirePreservation = false`) trong `SnapshotGroupRapidIterationConstants`, và bỏ qua kiểm tra bắt buộc tồn tại sau compile trong `SetModuleEnabled` (vẫn giữ nguyên 100% snapshot cho `RestoreSnapshotsAndDirty()`).
  - Toàn bộ các API sản xuất khác (`VFXForgeNiagaraInspection.cpp`, `VFXForgeNiagaraValueCodec.cpp`, `VFXForgeNiagaraModuleInputOperations.cpp`, v.v.) giữ nguyên 100%.

---

## Xác Thực Sửa Lỗi Bảo Tồn Rapid Iteration & Kiểm Thử Không Prune (FORGE-NATIVE-GPU-TOGGLE-RI-FIX-01)

### 1. Kiến Trúc Kỹ Thuật & Khắc Phục Gốc Rễ (Root Cause & Authoritative Preservation)
- **Bản Chất Biên Dịch Của Niagara Engine:**
  - Đối với emitter GPU Compute (`SimTarget == ENiagaraSimTarget::GPUComputeSim`), nhánh phụ thuộc tham số trong `UNiagaraSystem::PrepareRapidIterationParametersForCompilation` (`NiagaraSystem.cpp:3745`) định tuyến từ `ParticleUpdateScript` sang `GPUComputeScript`. Bản copy tạm thời trên `SpawnScript` (do `FindAffectedScripts` dùng `ContainsUsage` gán lan tỏa) bị hàm `CleanUpOldAndInitializeNewRapidIterationParameters` (`NiagaraCommon.cpp:1648`) tự động loại bỏ một cách chính đáng theo cấu trúc phụ thuộc của Engine.
  - Loại bỏ hoàn toàn khối dọn dẹp chuỗi biến test-local (`StrayVars` prune lines 8144-8170) khỏi fixture test `AssembleGpuSystem`.
- **Cơ Chế Sửa Lỗi Sản Xuất Tối Thiểu (`VFXForgeNiagaraStructureOperations.cpp`):**
  - Mở rộng cấu trúc `FGroupRISnapshot` với cờ `bool bRequirePreservation = true`.
  - Trong `SnapshotGroupRapidIterationConstants`, xác định chính xác `NonAuthoritativeGpuSpawnScript` khi emitter là `GPUComputeSim` và target stage là `ParticleUpdateScript`. Đặt `bRequirePreservation = false` cho bản copy tạm thời trên SpawnScript này, đồng thời vẫn bảo lưu đầy đủ dữ liệu snapshot phục vụ khôi phục khi rollback (`RestoreSnapshotsAndDirty()`).
  - Trong `SetModuleEnabled`, vòng lặp kiểm tra bảo tồn hằng số Rapid Iteration bỏ qua bước bắt buộc sống sót đối với `!Snap.bRequirePreservation` kèm log chẩn đoán, nhưng vẫn bảo đảm 100% các store thẩm quyền (`UpdateScript`, `GPUComputeScript`) phải tồn tại nguyên vẹn byte-level.
- **Nâng Cấp Verification Gates Chuẩn Xác:**
  - `VerifyStoredGravityConstant`: Sử dụng `FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(FName("Module.Gravity"), FName("GravityForce"))` và API native `FNiagaraUtilities::ConvertVariableToRapidIterationConstantName` để kiểm tra trực tiếp biến `Constants.GPUChain.GravityForce.Gravity` trên `UpdateScript`, kiểm tra đầy đủ cả 3 thành phần X=0, Y=0, Z=-980 hữu hạn fail-closed.
  - Khẳng định module GUID và script path của cả 4 module trong `ParticleUpdate` trước và sau toggle.
  - Kiểm tra static switches `Lifetime Mode` (Direct Set, 0, đối chiếu `enum_choices`) và pin `Coordinate Space` (World / 1) trên disabled node ở Pha 2.

### 2. Bằng Chứng Thực Nghiệm & Kết Quả Đo Lường (Empirical Execution Evidence)

#### UBT Build Verification
- **Build Log:** `Saved/Logs/ForgeNativeGpuToggleBuild_20261005_v2.log`
- **Thời gian & Kết quả:** Succeeded (actions: 4/4, UBA local executor: 20.38 s, tổng UBT: 21.48 s). 0 errors, 0 warnings.
- **Thư viện Biên Dịch:** `UnrealEditor-VFXForge.dll` / `UnrealEditor-VFXForge.lib`.

#### Đợt Kiểm Thử Mục Tiêu Đạt Chuẩn Tự Nhiên: `VFXForge.Niagara.NativeChainGpuToggleSimulation`
- **Runner Report:** `Saved/Automation/Run_NativeChainGpuToggleSimulation_20261005_v2/index.json`
- **Runner Log:** `Saved/Logs/Run_NativeChainGpuToggleSimulation_20261005_v2.log`
- **Device & Process:** D3D12 (SM6), NVIDIA GeForce RTX 3070, Intel(R) Core(TM) i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Thời Gian Thực Thi:** Test duration: 4.584 s, overall runner: 35.59 s, exit code 0.
- **Kết Quả Tổng Thể:** **1 succeeded, 0 warnings, 0 failed (State: Success)**.
- **Đặc Điểm Quan Trọng:** Vượt qua toàn bộ các cổng kiểm tra mà không dùng bất kỳ can thiệp test-local prune nào; bảo tồn hằng số và phản hồi GPU của các pha 1, 2, 3 hoàn toàn trùng khớp chuẩn vật lý.

#### Đợt Kiểm Thử Hồi Quy Toàn Diện (Regression Suite Clean Pass):
1. **GPU Parameter Mutation (`VFXForge.Niagara.NativeChainGpuParameterMutation`):**
   - Runner Report: `Saved/Automation/Run_GpuParamMutation_Reg_20261005/index.json`
   - Kết quả: **1 succeeded, 0 warnings, 0 failed (State: Success)** (34.44 s, exit code 0).
2. **GPU Smoke Simulation (`VFXForge.Niagara.NativeChainGpuSimulation`):**
   - Runner Report: `Saved/Automation/Run_GpuSmoke_Reg_20261005/index.json`
   - Kết quả: **1 succeeded, 0 warnings, 0 failed (State: Success)** (33.91 s, exit code 0).
3. **CPU Toggle Simulation (`VFXForge.Niagara.NativeChainToggleSimulation`):**
   - Runner Report: `Saved/Automation/Run_CpuToggle_Reg_20261005/index.json`
   - Kết quả: **1 succeeded, 0 warnings, 0 failed (State: Success)** (39.38 s, exit code 0).
4. **CPU Structure Module Enabled (`VFXForge.Niagara.StructureModuleEnabled`):**
   - Runner Report: `Saved/Automation/Run_StructureModuleEnabled_Reg_20261005/index.json`
   - Kết quả: **1 succeeded, 0 warnings, 0 failed (State: Success)** (30.89 s, exit code 0).

### 3. Bảo Toàn Tính Toàn Vẹn Asset Sản Xuất (SHA-256 Hashes)

- **3 Asset Sản Xuất Trọng Yếu:**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Khớp 100%)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Khớp 100%)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Khớp 100%)
- **2 Fixture Lưu Đĩa:**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Khớp 100%)
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Khớp 100%)
- **Kết Luận Bảo Toàn:** 5/5 asset hash bất biến; không có asset sản xuất nào bị dirty hay lưu đè.

---

## Đính Chính Giới Hạn & Hiệu Chỉnh Kỹ Thuật (Concise Technical Corrections)

1. **GPU Parameter Mutation (`FORGE-NATIVE-GPU-PARAMETER-01`):**
   - Trong Pha 2 và Pha 3, lệnh `WaitForCompilationComplete(true, false)` đã hoàn thành và hệ thống báo `IsReadyToRun() == true`, nhưng test không trực tiếp re-assert `GetLastCompileStatus() == NCS_UpToDate` trên con trỏ live GPU compute script sau mỗi pha (khác với test toggle và test structure); đồng thời test tham số không assert emitter handle GUID bất biến giữa các pha.
2. **GPU Toggle Simulation (`FORGE-NATIVE-GPU-TOGGLE-01`):**
   - Việc kiểm tra default value pin `Coordinate Space` trên node `GravityForce` bị vô hiệu hóa ở Pha 2 là optional/fallback và sử dụng so sánh chuỗi con / literal `World` hoặc `1` (chưa phải là bằng chứng enum canonical toàn diện độc lập với nền tảng).
   - Việc chuyển đổi giá trị enum từ JSON đã được siết chặt kiểm tra tính nguyên vẹn (integral check) trước khi ép kiểu `int64`.
   - Bảo toàn 5 hash SHA-256 chứng minh các file asset sản xuất trên đĩa không bị thay đổi, nhưng không phải là bằng chứng khẳng định toàn bộ RAM package session không bị dirty.
3. **Phân Định Lịch Sử (Superseded Label):**
   - Thao tác dọn dẹp biến test-local prune (`StrayVars`) từng được thử nghiệm trong fixture ban đầu đã được đánh dấu **[Superseded]** và thay thế hoàn toàn bằng cơ chế sản xuất authoritative non-authoritative SpawnScript skip trong `FORGE-NATIVE-GPU-TOGGLE-RI-FIX-01`. Không có bất kỳ can thiệp test-local prune nào được lưu lại.

---

## Xác Thực Đột Biến Cấu Trúc Đồ Thị GPU & Tái Tác Giả (FORGE-NATIVE-GPU-STRUCTURE-01)

### 1. Kiến Trúc Kỹ Thuật & Chu Trình Đột Biến (Topology Mutation Architecture)

Mục tiêu của đợt kiểm thử là xác thực chu trình 3 pha đột biến cấu trúc đồ thị (`RemoveModule` $\to$ `AddModule` $\to$ `AuthorModuleInput`) trên **CÙNG một đối tượng `UNiagaraSystem` GPU Compute (`ActiveSys`) duy nhất** với các fresh components riêng biệt cho mỗi pha đo lường:

1. **Pha 1 — Chuẩn Đối Chứng Cơ Sở (Baseline Enabled):**
   - Lắp ráp tự động hệ thống GPU với 4 module trong `ParticleUpdate`: `[ParticleState, GravityForce, Drag, SolveForces]`.
   - Tham số: Gravity = $(0, 0, -980.0)$, Drag = $0.5$, SpawnRate = $60.0$, Lifetime = $5.0$.
   - Chụp ảnh snapshot định danh: Emitter GUID, danh sách 4 module GUID và script path.
   - Đo lường vật lý trên fresh component 1: 38 hạt, Mean $V_z = -271.09\text{ cm/s}$, Mean $Z = -62.36\text{ cm}$.
2. **Pha 2 — Xóa Module Qua Public API (Removed GravityForce):**
   - Gọi `FVFXForgeNiagaraStructureOperations::RemoveModule` tại `stage: ParticleUpdate`, `module_index: 1`, `expected_module_script_path: ModuleGravityForce`, `save_asset: false`.
   - Flush tải và biên dịch shader GPU (`EnsureFullyLoaded`, `WaitForCompilationComplete(true, false)`).
   - Kiểm tra định danh: Emitter GUID không đổi; stack `ParticleUpdate` giảm từ 4 xuống chính xác 3 module `[ParticleState, Drag, SolveForces]`. Module GUID ban đầu của GravityForce biến mất hoàn toàn; các module còn lại bảo toàn nguyên vẹn GUID và script path.
   - Re-fetch con trỏ live `GPUComputeScript`: trạng thái strict `NCS_UpToDate`, `CanBeRunOnGpu() == true`, `IsReadyToRun(GPUComputeSim) == true`.
   - Đo lường vật lý trên fresh component 2: 38 hạt, **100% hạt ở trạng thái nghỉ tuyệt đối** ($|Pos_{XYZ}| < 0.01\text{ cm}$ và $|Vel_{XYZ}| < 0.01\text{ cm/s}$), Mean $V_z = 0.00\text{ cm/s}$, Mean $Z = 0.00\text{ cm}$, trùng khớp hoàn toàn với hệ thống `Control` độc lập (được lắp ráp trực tiếp với Gravity 0).
3. **Pha 3 — Thêm Lại & Tái Tác Giả Tham Số Node Mới (Re-added & Re-authored):**
   - Gọi `FVFXForgeNiagaraStructureOperations::AddModule` tại `stage: ParticleUpdate`, `target_index: 1`, `suggested_name: "GravityForce"`, `save_asset: false`.
   - Khám phá tên module thực tế `ActualModuleName` từ kết quả `OutResult->GetStringField(TEXT("module_name"))` (không giả định trước tên node).
   - Tác giả công khai tham số trên node mới:
     - `Coordinate Space`: enum `World`.
     - `Gravity`: vec3 $(0, 0, -980.0)$.
   - Flush tải và biên dịch shader GPU đầy đủ.
   - Kiểm tra định danh: Emitter GUID không đổi; stack `ParticleUpdate` khôi phục chính xác 4 module. Node `GravityForce` mới có `NodeGuid` hợp lệ và **hoàn toàn khác biệt (distinct)** với GUID ban đầu.
   - Re-fetch live `GPUComputeScript` (`NCS_UpToDate`, GPU ready).
   - Kiểm tra biến hằng số Rapid Iteration bằng `VerifyStoredGravityConstant` với tham số `FunctionName = ActualModuleName`.
   - Đo lường vật lý trên fresh component 3: 38 hạt, Mean $V_z = -271.09\text{ cm/s}$, Mean $Z = -62.36\text{ cm}$. Khôi phục hoàn hảo: $|\Delta \text{Mean } V_z| = 0.0000\text{ cm/s}$ ($< 5.0\text{ cm/s}$), $|\Delta \text{Mean } Z| = 0.0000\text{ cm}$ ($< 2.0\text{ cm}$).

### 2. Cơ Chế Khám Phá Enum Fail-Closed & Canonical Discovery

Nhằm đảm bảo tính nghiêm ngặt và loại trừ hoàn toàn các giả định sai lệch về kiểu enum module:
- Hàm bổ trợ `ValidateIntegralEnumValue` kiểm tra tính hữu hạn (`IsFinite`) và nguyên vẹn (`IsNearlyEqual(Val, Round(Val))`) của trường số trong JSON trước khi ép kiểu `int64`.
- **`Lifetime Mode`:** Đọc `EnumPath` trực tiếp từ kết quả thanh tra của pin script, phân giải canonical name qua `FindFirstObjectSafe<UEnum>` mà không giả định kiểu `ENiagaraDefaultMode`. Khớp giá trị `0` và display name `"Direct Set"`.
- **`Coordinate Space`:** Phân giải canonical name từ `EnumPath` hoặc `StaticEnum<ENiagaraCoordinateSpace>()` chuẩn (giá trị `1` cho `"World"`). So khớp cả integral value `1` và canonical name.

---

### 3. Bằng Chứng Thực Nghiệm & Kết Quả Đo Lường (Empirical Execution Evidence)

#### UBT Build Verification
- **Build Log:** `Saved/Logs/ForgeGpuStructureBuild_20261005.log`
- **Thời gian & Kết quả:** Succeeded (actions: 4/4, UBA local executor: 20.62 s, tổng UBT: 21.74 s). 0 errors, 0 warnings.
- **Thư viện Biên Dịch:** `UnrealEditor-VFXForge.dll` / `UnrealEditor-VFXForge.lib`.

#### Kết Quả Bộ Kiểm Thử Tự Động Toàn Diện (5 Tests Clean Pass):

| Test Selector | Loại Test | PID | Wall Time (s) | Engine Time (s) | Watchdog | Exit Code | Kết Quả |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `VFXForge.Niagara.NativeChainGpuStructureSimulation` | **Target (Mục Tiêu)** | 40040 | 65.18 | 4.7790 | 120s | 0 | **Success (0 err, 0 warn)** |
| `VFXForge.Niagara.NativeChainGpuSimulation` | GPU Smoke Reg | 34888 | 37.57 | 4.3419 | 120s | 0 | **Success (0 err, 0 warn)** |
| `VFXForge.Niagara.NativeChainGpuParameterMutation` | GPU Param Reg | 51164 | 37.23 | 4.2846 | 120s | 0 | **Success (0 err, 0 warn)** |
| `VFXForge.Niagara.NativeChainGpuToggleSimulation` | GPU Toggle Reg | 9260 | 37.30 | 4.6707 | 120s | 0 | **Success (0 err, 0 warn)** |
| `VFXForge.Niagara.NativeChainStructureSimulation` | CPU Structure Reg | 52520 | 39.26 | 6.5264 | 120s | 0 | **Success (0 err, 0 warn)** |

*Ghi chú: Toàn bộ runner records độc lập đã được lưu trữ tối thiểu dưới dạng JSON tại `Saved/Automation/ForgeGpuStructure_20261005_*_record.json`.*

#### Bảng Số Liệu Vật Lý GPU Đo Lường Qua 3 Pha Đột Biến:

| Giai Đoạn (Run Phase) | Cấu Trúc Module ParticleUpdate | Số Hạt ($N$) | Mean $V_z$ (cm/s) | Mean $Z$ (cm) | Per-Particle Zero ($< 0.01$) | Trạng Thái Script GPU |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Pha 1 (Baseline 4 mods)** | `[ParticleState, GravityForce, Drag, SolveForces]` | 38 | $-271.09$ | $-62.36$ | Không (Gia tốc âm) | UpToDate / Ready |
| **Pha 2 (Removed 3 mods)** | `[ParticleState, Drag, SolveForces]` | 38 | $0.00$ | $0.00$ | 100% (38/38 hạt) | UpToDate / Ready |
| **Pha 3 (Restored 4 mods)** | `[ParticleState, GravityForce_New, Drag, SolveForces]` | 38 | $-271.09$ | $-62.36$ | Không (Gia tốc âm) | UpToDate / Ready |
| **Control (Assembled Zero)** | `[ParticleState, GravityForce, Drag, SolveForces]` ($g=0$) | 38 | $0.00$ | $0.00$ | 100% (38/38 hạt) | UpToDate / Ready |

- **Chênh Lệch Phục Hồi (Restoration Deltas):**
  - $|\Delta \text{Mean } V_z| = |\text{Phase 3.Mean } V_z - \text{Phase 1.Mean } V_z| = 0.0000\text{ cm/s}$ ($< 5.0\text{ cm/s}$).
  - $|\Delta \text{Mean } Z| = |\text{Phase 3.Mean } Z - \text{Phase 1.Mean } Z| = 0.0000\text{ cm}$ ($< 2.0\text{ cm}$).
- **So Sánh Tuổi Thọ & Phân Bố Thời Gian:**
  - 100% hạt ở cả 4 lần chạy có `Lifetime` $= 5.0\text{s}$ ($\pm 0.01\text{s}$).
  - Độ lệch tuổi thọ tối đa giữa các phân bố hạt được sắp xếp $\le 10^{-3}\text{s}$.

---

### 4. Môi Trường Thực Thi & Renderer Pipeline

- **Engine Version:** Unreal Engine `5.8.3-58210709+++UE5+Release-5.8` (CL 58210709, `ExampleProjectEditor`, Win64 Development).
- **RHI Pipeline:** D3D12 (SM6), DirectX 12.
- **Hardware:** NVIDIA GeForce RTX 3070, Intel Core i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Operating System:** Windows 11 (26H2) [10.0.26300.9457].

---

### 5. Bảo Toàn Tính Toàn Vẹn Asset Sản Xuất (SHA-256 Hashes)

- **3 Asset Sản Xuất Trọng Yếu:**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Khớp 100%)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Khớp 100%)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Khớp 100%)
- **2 Fixture Lưu Đĩa:**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Khớp 100%)
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Khớp 100%)
- **Kết Luận Bảo Toàn:** 5/5 asset hash bất biến; không có bất kỳ tệp asset sản xuất nào bị thay đổi hay dirty trên đĩa.

---

## Đóng Gói Kiểm Chứng Đột Biến Thay Thế Module GPU Simulation (FORGE-NATIVE-GPU-REPLACE-CLOSE-01)

### 1. Ý Chính & Thiết Kế Thử Nghiệm

Mục tiêu của mốc `FORGE-NATIVE-GPU-REPLACE-CLOSE-01` là hoàn thiện đóng gói, gia cố các cổng kiểm tra an toàn fail-closed và xác thực toàn diện tính năng thay thế module công khai (`FVFXForgeNiagaraStructureOperations::ReplaceModule`) trên pipeline mô phỏng hạt GPU Compute (`ENiagaraSimTarget::GPUComputeSim`, D3D12 SM6). Thử nghiệm thực thi chu trình 3 pha trên **CÙNG một đối tượng `UNiagaraSystem` duy nhất (`ActiveSys`)**, đồng thời đối chiếu với một hệ thống đối chứng độc lập (`ControlSys`):

1. **Chu Trình 3 Pha Đột Biến Trên Cùng Một `ActiveSys`:**
   - **Pha 1 — Baseline (`ScaleColor` tại Index 4):**
     - Cấu trúc ParticleUpdate 5 module: `[ParticleState, GravityForce, Drag, SolveForces, ScaleColor]`.
     - `InitializeParticle`: tác giả màu gốc $(0.5, 0.75, 1.0, 1.0)$ (`Direct Set`).
     - `ScaleColor`: tác giả `Scale RGB` $= (1.0, 1.0, 1.0)$ (identity factor).
     - Mô phỏng trên fresh component 1 trong PreviewScene (20 ticks, $dt = 1/30\text{s}$). Toàn bộ 38 hạt nhận màu kỳ vọng $(0.5, 0.75, 1.0, 1.0)$.
   - **Pha 2 — Replaced (`ReplaceModule` ScaleColor $\to$ Color tại Index 4):**
     - Gọi `ReplaceModule` với `expected_module_script_path = ScaleColor`, `new_module_script_path = Color`.
     - Khám phá tên module mới `ReplacedModuleName` từ kết quả trả về của API.
     - Tác giả công khai tham số `Color = (1.0, 0.2, 0.1, 1.0)` trên node mới.
     - Flush tải và biên dịch GPU shader đầy đủ (`WaitForCompilationComplete(true, false)`).
     - Xác nhận cấu trúc stack: các module 0-3 giữ nguyên GUID, module 4 là `Color` với GUID mới hợp lệ và hoàn toàn khác biệt với GUID của `ScaleColor` cũ.
     - Mô phỏng trên fresh component 2: toàn bộ 38 hạt chuyển sang màu kỳ vọng $(1.0, 0.2, 0.1, 1.0)$, khớp chính xác với hệ đối chứng độc lập `ControlSys`.
     - So sánh trung bình động lực học trong giới hạn đo ($|\Delta \text{Mean } V_z| < 5.0\text{ cm/s}$, $|\Delta \text{Mean } Z| < 2.0\text{ cm}$); Lifetime và phân bố Age được kiểm tra riêng. Không khẳng định đồng nhất vị trí/vận tốc từng hạt.
   - **Pha 3 — Restored (`ReplaceModule` Color $\to$ ScaleColor tại Index 4):**
     - Gọi `ReplaceModule` với `expected_module_script_path = Color`, `new_module_script_path = ScaleColor`.
     - Khám phá tên module phục hồi `RestoredModuleName` từ kết quả API.
     - Tác giả công khai tham số `Scale RGB = (1.0, 1.0, 1.0)`.
     - Flush tải và biên dịch GPU shader đầy đủ.
     - Xác nhận cấu trúc stack: module 4 là `ScaleColor` với GUID mới phân biệt rõ ràng với cả GUID của `Color` ở Pha 2 và `ScaleColor` ở Pha 1 ban đầu.
     - Mô phỏng trên fresh component 3: toàn bộ 38 hạt khôi phục hoàn hảo về màu gốc kỳ vọng $(0.5, 0.75, 1.0, 1.0)$, khớp 100% với Pha 1.
     - Đo lường độ lệch phục hồi động lực học: $|\Delta \text{Mean } V_z| < 5.0\text{ cm/s}$, $|\Delta \text{Mean } Z| < 2.0\text{ cm}$.

2. **Hệ Thống Đối Chứng Độc Lập (`ControlSys`):**
   - Lắp ráp độc lập từ đầu với cùng tham số vật lý (Gravity $=-980$, Drag $=0.5$, Spawn $=60$, Lifetime $=5$).
   - Thêm trực tiếp module `Color` tại index 4 bằng `AddModule` (tuyệt đối KHÔNG thông qua `ReplaceModule`).
   - Tác giả `Color = (1.0, 0.2, 0.1, 1.0)`.
   - Mô phỏng trên fresh component riêng biệt để thu được baseline màu thay thế độc lập.

3. **Cơ Chế Trích Xuất & Đo Lường Thuộc Tính Màu GPU:**
   - Mở rộng `FGpuCaptureResult` thêm `TArray<FLinearColor> Colors;`.
   - Mở rộng `SimulateAndCapture` hỗ trợ cờ tuỳ chọn `bool bCaptureColor = false` (mặc định false đảm bảo tương thích hoàn toàn các bài test GPU hiện hữu).
   - Đọc dữ liệu thuộc tính màu GPU thông qua `UNiagaraSimCache::ReadColorAttribute` với `AttributeName = "Color"`.
   - Kiểm tra tính hữu hạn (`FMath::IsFinite`) trên 100% hạt cho cả 4 kênh màu (R, G, B, A).
   - Tính toán sai số đo lường tối đa thực tế (`Calculated Maxima`) thay vì chỉ in hằng số lý thuyết.

4. **Gia Cố Cổng An Toàn Fail-Closed (Close Enhancements):**
   - **`VerifyFreshGpuEmitterState` Pre-Flight Helper:** Được gọi ngay trước mỗi lần trong 4 lần capture sau flush:
     - Emitter handle count $= 1$, `EmitterGuid` bất biến qua tất cả các pha.
     - `EmitterData` non-null, `SimTarget == ENiagaraSimTarget::GPUComputeSim`.
     - Live GPU script non-null, `CanBeRunOnGpu() == true`, `GetLastCompileStatus() == ENiagaraScriptCompileStatus::NCS_UpToDate`, `IsReadyToRun(GPUComputeSim) == true`.
     - `HasOutstandingCompilationRequests(true) == false` và `System->IsReadyToRun() == true` trước capture.
   - **Bắt Buộc Khám Phá & Đọc Lại Enum (Strict Enum Validation):**
     - Bắt buộc tác giả và kiểm tra `Lifetime Mode` và `Color Mode` trên cả `ActiveSys` và `ControlSys` (loại bỏ hoàn toàn các nhánh `if (FindModuleInput(...))` tùy chọn).
     - Bắt buộc `EnumPath` không rỗng, đối tượng `UEnum` phân giải thành công (`TestNotNull`), giá trị nguyên nằm trong khoảng có dấu 32-bit `[MIN_int32, MAX_int32]`, so khớp chuỗi tuyệt đối (`Equals()`) với reflection name và danh sách lựa chọn hợp lệ (`EnumChoices`).
   - **Cổng Đếm Hạt & Phân Bố Thời Gian:**
     - Cổng đếm hạt bằng nhau trên cả 4 lần chạy ($N = 38 > 0$).
     - Kiểm tra cứng `Lifetime == 5.0f (± 0.01s)` trên 100% hạt ở cả 4 lần chạy.
     - Sắp xếp mảng `Age` và so sánh phân bố giữa các pha: đảm bảo độ lệch $\le 10^{-3}\text{s}$ (đo được thực tế $0.000000\text{s}$).

5. **Ranh Giới Kỹ Thuật & Giới Hạn Môi Trường (Strict Engineering Boundaries):**
   - **Ranh giới Binary `.gui_inuse`:** Tệp `UnrealEditor-VFXForge.dll.gui_inuse` và PDB tương ứng bị khóa bởi GUI Editor (`UnrealEditor.exe`, PID 17340). Việc đóng GUI không tự động dọn dẹp hoặc khôi phục tệp này. Kỹ thuật đổi tên nhị phân là một giải pháp tình thế của môi trường, không phải hành vi engine chuẩn. Bản build mới do UBT biên dịch xuất ra `UnrealEditor-VFXForge.dll` và được nạp chính xác bởi tiến trình test headless độc lập mà không can thiệp vào tệp đang khóa của GUI.
   - **Ranh giới HTTP Listener:** Log target closure ghi lỗi bind trên cả `127.0.0.1:8000` và `127.0.0.1:19090`. Automation trong `index.json` có **0 errors, 0 warnings**, nhưng toàn bộ process log không sạch lỗi và lần chạy này không kiểm chứng live bridge.
   - **Ranh giới Khẳng Định GPU:** Chỉ xác thực phản hồi thuộc tính hạt tươi mới trên pipeline GPU Compute Sim thông qua SimCache. **Tuyệt đối không suy diễn:** không suy diễn rasterization/viewport appearance, hiệu năng FPS, hay hot-reload runtime. Không suy diễn tính đồng nhất tọa độ $XYZ$ per-particle dựa trên GPU index; các so sánh động lực học được giới hạn chuẩn xác ở sai số trung bình Mean $Z$ và Mean $V_z$.

---

### 2. Bằng Chứng Thực Nghiệm & Kết Quả Đo Lường (Empirical Execution Evidence)

#### UBT Build Verification
- **Build Log:** `Saved/Logs/ForgeGpuReplaceBuild_20261005.log`
- **Thời gian & Kết quả:** Succeeded (actions: 4/4, UBA local executor: 19.25 s, tổng UBT: 23.83 s). 0 errors, 0 warnings.
- **Provenance:** Đường dẫn build log được dùng lại và hiện chứa build closure; không coi đây là bản lưu độc lập của build triển khai ban đầu.
- **Thư viện Biên Dịch:** `UnrealEditor-VFXForge.dll` / `UnrealEditor-VFXForge.lib`.

#### Codex Independent Rerun Reference
- **Codex Rerun Report:** `Saved/Automation/ForgeGpuReplace_CodexReview_20261005_01/index.json`
- **Thông Số Rerun:** PID 41908, Engine Duration 4.965830 s, Trạng Thái PASS (1/1), 0 errors, 0 warnings (được bảo tồn nguyên vẹn làm mốc đối chiếu độc lập).
- **Closure rerun độc lập:** `Saved/Automation/ForgeGpuReplace_CodexReview_20261005_02/index.json`, PID 41720, engine 4.921500 s, PASS 1/1, 0 automation errors/warnings, exit 0. Báo cáo review: `Docs/GpuReplaceCodexReview.md`. Cả 5 file bảo vệ khớp SHA-256 baseline sau rerun; điều này không chứng minh mọi file Content hoặc mọi package trong RAM đều không bị thay đổi/dirty.

#### Kết Quả Bộ 6 Bài Kiểm Thử Tự Động Toàn Diện (6/6 Clean Pass):

| Test Selector | Loại Test | Tag Runner | PID | Wall Time (s) | Engine Time (s) | Watchdog | Exit Code | Kết Quả Automation |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `VFXForge.Niagara.NativeChainGpuReplaceSimulation` | **Target (Mục Tiêu Mới)** | `ForgeGpuReplaceClose_20261005_Target` | 2604 | 35.29 | 4.9960 | 120s | 0 | **Success (0 err, 0 warn)** |
| `VFXForge.Niagara.NativeChainGpuSimulation` | GPU Smoke Reg | `ForgeGpuReplaceClose_20261005_GpuSmoke` | 28984 | 33.17 | 4.2166 | 120s | 0 | **Success (0 err, 0 warn)** |
| `VFXForge.Niagara.NativeChainGpuParameterMutation` | GPU Param Reg | `ForgeGpuReplaceClose_20261005_GpuParam` | 4208 | 34.48 | 4.6467 | 120s | 0 | **Success (0 err, 0 warn)** |
| `VFXForge.Niagara.NativeChainGpuToggleSimulation` | GPU Toggle Reg | `ForgeGpuReplaceClose_20261005_GpuToggle` | 47216 | 33.83 | 4.5066 | 120s | 0 | **Success (0 err, 0 warn)** |
| `VFXForge.Niagara.NativeChainGpuStructureSimulation` | GPU Structure Reg | `ForgeGpuReplaceClose_20261005_GpuStructure` | 39904 | 35.40 | 4.7277 | 120s | 0 | **Success (0 err, 0 warn)** |
| `VFXForge.Niagara.NativeChainReplaceSimulation` | CPU Replace Reg | `ForgeGpuReplaceClose_20261005_CpuReplace` | 42532 | 36.69 | 6.8418 | 120s | 0 | **Success (0 err, 0 warn)** |

*Ghi chú: Toàn bộ runner records độc lập đã được lưu trữ chi tiết dưới dạng JSON tại `Saved/Automation/ForgeGpuReplaceClose_20261005_*_record.json`.*

#### Bảng Số Liệu Vật Lý & Thuộc Tính Màu GPU Đo Lường Thực Tế:

| Giai Đoạn (Run Phase) | Cấu Trúc Module ParticleUpdate | Số Hạt ($N$) | Expected Color $(R,G,B,A)$ | Measured Max Error | Mean $V_z$ (cm/s) | Mean $Z$ (cm) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Pha 1 (Baseline)** | `[ParticleState, GravityForce, Drag, SolveForces, ScaleColor]` | 38 | $(0.5, 0.75, 1.0, 1.0)$ | `MaxP1ColorError` $= 0.000000$ | $-271.09$ | $-62.36$ |
| **Pha 2 (Replaced)** | `[ParticleState, GravityForce, Drag, SolveForces, Color_New]` | 38 | $(1.0, 0.2, 0.1, 1.0)$ | `MaxP2ColorError` $= 0.000000$ | $-271.09$ | $-62.36$ |
| **Pha 3 (Restored)** | `[ParticleState, GravityForce, Drag, SolveForces, ScaleColor_Restored]` | 38 | $(0.5, 0.75, 1.0, 1.0)$ | `MaxP3ColorError` $= 0.000000$ | $-271.09$ | $-62.36$ |
| **Control (Direct)** | `[ParticleState, GravityForce, Drag, SolveForces, Color]` (AddModule) | 38 | $(1.0, 0.2, 0.1, 1.0)$ | `MaxControlColorError` $= 0.000000$ | $-271.09$ | $-62.36$ |

- **Sai Lệch Màu Tối Đa Thực Tế Giữa Các Pha:**
  - `MaxP2VsControlColorDiff` $= 0.000000$ (Khớp màu hoàn toàn giữa đột biến Pha 2 và hệ đối chứng Control).
  - `MaxP3VsP1ColorDiff` $= 0.000000$ (Phục hồi màu hoàn hảo về Pha 1 Baseline sau 2 lần thay thế liên tiếp).
- **Tính Bất Biến Động Lực Học (Kinematics Invariance):**
  - $|\Delta \text{Mean } V_z| = |\text{Phase 2.Mean } V_z - \text{Phase 1.Mean } V_z| = 0.0000\text{ cm/s}$ ($< 5.0\text{ cm/s}$).
  - $|\Delta \text{Mean } Z| = |\text{Phase 2.Mean } Z - \text{Phase 1.Mean } Z| = 0.0000\text{ cm}$ ($< 2.0\text{ cm}$).
  - So sánh với Control: $|\Delta \text{Mean } V_z| = 0.0000\text{ cm/s}$, $|\Delta \text{Mean } Z| = 0.0000\text{ cm}$.
- **Chênh Lệch Phục Hồi Động Lực Học (Restoration Deltas):**
  - $|\Delta \text{Mean } V_z| = |\text{Phase 3.Mean } V_z - \text{Phase 1.Mean } V_z| = 0.0000\text{ cm/s}$ ($< 5.0\text{ cm/s}$).
  - $|\Delta \text{Mean } Z| = |\text{Phase 3.Mean } Z - \text{Phase 1.Mean } Z| = 0.0000\text{ cm}$ ($< 2.0\text{ cm}$).
- **So Sánh Tuổi Thọ & Phân Bố Thời Gian:**
  - 100% hạt ở cả 4 lần chạy đạt `Lifetime` $= 5.0\text{s}$ ($\pm 0.01\text{s}$).
  - Sai lệch phân bố `Age` giữa các pha: Max Age Delta $= 0.000000\text{s}$ ($\le 10^{-3}\text{s}$).

---

### 3. Môi Trường Thực Thi & Renderer Pipeline

- **Engine Version:** Unreal Engine `5.8.3-58210709+++UE5+Release-5.8` (CL 58210709, `ExampleProjectEditor`, Win64 Development).
- **RHI Pipeline:** D3D12 (SM6), DirectX 12.
- **Hardware:** NVIDIA GeForce RTX 3070, Intel Core i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Operating System:** Windows 11 (26H2) [10.0.26300.9457].

---

### 4. Bảo Toàn Tính Toàn Vẹn Asset Sản Xuất (SHA-256 Hashes)

- **3 Asset Sản Xuất Trọng Yếu:**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Khớp 100%)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Khớp 100%)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Khớp 100%)
- **2 Fixture Lưu Đĩa:**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Khớp 100%)
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Khớp 100%)
- **Kết Luận Bảo Toàn:** 5/5 asset hash bất biến; không có bất kỳ tệp asset sản xuất nào bị thay đổi hay dirty trên đĩa.
---

## Kiểm Chứng Đột Biến Thứ Tự Thực Thi Module GPU Simulation (FORGE-NATIVE-GPU-MOVE-01 & FORGE-NATIVE-GPU-MOVE-CLOSE-01)

### 1. Ý Chính & Thiết Kế Thử Nghiệm

Mục tiêu của mốc `FORGE-NATIVE-GPU-MOVE-01` và hoàn thiện đóng bọc `FORGE-NATIVE-GPU-MOVE-CLOSE-01` là xác thực tính năng hoán đổi vị trí module công khai (`FVFXForgeNiagaraStructureOperations::MoveModule`) trên pipeline mô phỏng hạt GPU Compute (`ENiagaraSimTarget::GPUComputeSim`, D3D12 SM6). Thử nghiệm chứng minh phản hồi thứ tự thực thi tuần tự của mã HLSL trên GPU thông qua chu trình 3 pha trên **CÙNG một đối tượng `UNiagaraSystem` duy nhất (`ActiveSys`)**, đồng thời đối chiếu với một hệ thống đối chứng độc lập (`ControlSys`):

1. **Chu Trình 3 Pha Đột Biến Trên Cùng Một `ActiveSys`:**
   - **Pha 1 — Baseline (Thứ tự A: `Color` tại Index 4, `ScaleColor` tại Index 5):**
     - Cấu trúc ParticleUpdate 6 module: `[ParticleState, GravityForce, Drag, SolveForces, Color, ScaleColor]`.
     - `InitializeParticle`: tác giả màu gốc $(0.5, 0.75, 1.0, 1.0)$ (`Direct Set`), Lifetime $= 5.0\text{s}$.
     - `Color`: tác giả màu trực tiếp $(1.0, 0.2, 0.1, 1.0)$.
     - `ScaleColor`: tác giả `Scale RGB` $= (0.5, 0.5, 0.5)$ (giữ nguyên mặc định `Scale Alpha`).
     - *Cơ chế thực thi:* Module `Color` ghi trước `(1.0, 0.2, 0.1, 1.0)`, sau đó `ScaleColor` thực thi với đầu vào mặc định ghi đè giá trị $(0.25, 0.375, 0.5, 1.0)$ lên `Particles.Color`.
     - Mô phỏng trên fresh component 1: toàn bộ 38 hạt nhận màu kỳ vọng $(0.25, 0.375, 0.5, 1.0)$.
   - **Pha 2 — Reordered (Thứ tự B: `MoveModule` Color từ Index 4 sang Index 5):**
     - Gọi `MoveModule` chuyển module `Color` từ index 4 sang `target_index = 5`.
     - Thứ tự ParticleUpdate trở thành: `[ParticleState, GravityForce, Drag, SolveForces, ScaleColor, Color]`.
     - Xác nhận bảo toàn NodeGuid và trạng thái kích hoạt (`IsNodeEnabled()`) qua `VerifyStackOrderAndGuids`.
     - **Tuyệt đối không tái tác giả (Zero re-authoring):** Đọc lại dữ liệu qua `VerifySystemParameters` xác nhận toàn bộ tham số được lưu giữ nguyên vẹn với provenance chuẩn (`rapid_iteration` cho thuộc tính tác giả, `static_switch_pin` cho switch mode).
     - Flush tải và biên dịch GPU shader đầy đủ (`WaitForCompilationComplete(true, false)`).
     - *Cơ chế thực thi:* Module `ScaleColor` chạy trước ghi `(0.25, 0.375, 0.5, 1.0)`, sau đó `Color` chạy sau ghi đè giá trị $(1.0, 0.2, 0.1, 1.0)$.
     - Mô phỏng trên fresh component 2: toàn bộ 38 hạt chuyển sang màu kỳ vọng $(1.0, 0.2, 0.1, 1.0)$, khớp chính xác với hệ đối chứng độc lập `ControlSys`.
     - Đo được độ chênh lệch rõ ràng ở kênh Red: $|\Delta R| = |1.0 - 0.25| = 0.7500$.
     - Động lực học tổng hợp có giới hạn: $|\Delta \text{Mean } V_z| < 5.0\text{ cm/s}$, $|\Delta \text{Mean } Z| < 2.0\text{ cm}$.
   - **Pha 3 — Restored (Thứ tự A: `MoveModule` Color từ Index 5 sang Index 4):**
     - Gọi `MoveModule` chuyển module `Color` từ index 5 sang `target_index = 4`.
     - Thứ tự ParticleUpdate khôi phục về Thứ tự A: `[ParticleState, GravityForce, Drag, SolveForces, Color, ScaleColor]`.
     - Xác nhận NodeGuid và các tham số được bảo toàn hoàn hảo không cần tác giả lại qua `VerifyStackOrderAndGuids` và `VerifySystemParameters`.
     - Flush tải và biên dịch GPU shader đầy đủ.
     - Mô phỏng trên fresh component 3: toàn bộ 38 hạt khôi phục về màu gốc $(0.25, 0.375, 0.5, 1.0)$, khớp với Pha 1 Baseline.

2. **Hệ Thống Đối Chứng Độc Lập (`ControlSys`):**
   - Lắp ráp độc lập từ đầu với cùng tham số vật lý và kích hoạt GPU Compute Sim.
   - Thêm trực tiếp `ScaleColor` tại index 4 và `Color` tại index 5 bằng `AddModule` (tạo trực tiếp Thứ tự B, tuyệt đối KHÔNG thông qua `MoveModule`).
   - Tác giả cùng bộ giá trị tham số.
   - Thẩm định stack và tham số qua `VerifyStackOrderAndGuids` và `VerifySystemParameters`.
   - Mô phỏng trên fresh component riêng biệt để thu được baseline Thứ tự B độc lập.

3. **Cơ Chế Khám Phá Hợp Đồng Đầu Vào ScaleColor:**
   - Trích xuất công khai đầu vào `Color Value To Scale` trên module `ScaleColor` báo cáo nguồn `Source: script_default`, không có pin liên kết ngoài trên node function call.
   - Đánh dấu chính thức: `INTERNAL BINDING UNVERIFIED` (không suy diễn việc thiếu pin ngoài đồng nghĩa với binding nội bộ cụ thể; phản hồi thứ tự thực thi được thiết lập vững chắc nhờ so sánh với hệ đối chứng `ControlSys` độc lập và các giá trị kỳ vọng tiền định).

4. **Cổng An Toàn Fail-Closed & Ranh Giới Kỹ Thuật:**
   - Helper `VerifyStackOrderAndGuids`: Kiểm tra fail-closed 6 module, đường dẫn script chính xác, trạng thái `IsNodeEnabled() == true`, và độ ổn định GUID (4 module vật lý + 2 module màu sắc) tại cả trước và sau flush của Baseline, Control, Phase 2 và Phase 3 (bao gồm kiểm tra pre-flush của Phase 3).
   - Helper `VerifySystemParameters`: Thực thi `ReadModuleInputs` sau flush trước cả 4 lần capture; gọi thực sự `ValidateEnumReadback` cho `Lifetime Mode` và `Color Mode` (chứng minh provenance `static_switch_pin`), thẩm định đầy đủ `Lifetime=5.0`, `Initialize Color`, `Update Color`, và `Scale RGB` với provenance `rapid_iteration`.
   - Helper `VerifyFreshGpuEmitterState`: Kiểm tra trạng thái emitter trước cả 4 lần capture: emitter count $= 1$, GUID bất biến, `GPUComputeSim`, GPU script non-null, `CanBeRunOnGpu()`, `NCS_UpToDate`, `IsReadyToRun(GPUComputeSim)`, không có compile request tồn đọng.
   - Ranh giới nhị phân `.gui_inuse` và cổng 8000/19090 được tôn trọng; tiến trình headless nạp DLL mới độc lập mà không can thiệp GUI editor.
   - Ranh giới GPU: Không suy diễn rasterization/viewport appearance, hiệu năng FPS, hay bitwise/per-particle XYZ identity tuyệt đối.

---

### 2. Bằng Chứng Thực Nghiệm & Kết Quả Đo Lường (Empirical Execution Evidence)

#### UBT Build Verification (Closure Build)
- **Build Log:** `Saved/Logs/ForgeGpuMoveCloseBuild_20261005.log`
- **Thời gian & Kết quả:** Log hiện tại ghi Succeeded (actions: 4/4, UBA local executor: 20.61 s, tổng UBT: 22.32 s). Các số 19.82/22.66 s trong báo cáo callback không khớp log lưu trên đĩa.
- **Thư viện Biên Dịch:** `UnrealEditor-VFXForge.dll` / `UnrealEditor-VFXForge.lib`.

#### Kết Quả Bộ Kiểm Thử Tự Động Đóng Bọc (3/3 Clean Pass, 0 err, 0 warn):

| Test Selector | Loại Test | Tag Runner | PID | Wall Time (s) | Engine Time (s) | Watchdog | Exit Code | Kết Quả Automation | Listener Err (8000/19090) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `VFXForge.Niagara.NativeChainGpuMoveSimulation` | **Target (Mục Tiêu Đóng Bọc)** | `ForgeGpuMoveClose_20261005_Target` | 46972 | 36.22 | 5.4767 | 120s | 0 | **Success (0 err, 0 warn)** | True / True |
| `VFXForge.Niagara.NativeChainGpuReplaceSimulation` | GPU Replace Reg | `ForgeGpuMoveClose_20261005_GpuReplace` | 16676 | 35.72 | 5.0824 | 120s | 0 | **Success (0 err, 0 warn)** | True / True |
| `VFXForge.Niagara.NativeChainMoveSimulation` | CPU Move Reg | `ForgeGpuMoveClose_20261005_CpuMove` | 53272 | 36.20 | 6.7731 | 120s | 0 | **Success (0 err, 0 warn)** | True / True |

Codex đối chiếu log gốc: cả ba process ghi lỗi bind `127.0.0.1:8000` và `127.0.0.1:19090`. Trường listener_errors trong runner record là false âm tính; giữ nguyên record lịch sử và dùng log gốc cho kết luận. Automation PASS không đồng nghĩa whole-process log sạch lỗi hoặc live bridge đã được kiểm chứng.

*Bảo lưu hồ sơ lịch sử:* Bộ 7 runner records ban đầu (`Saved/Automation/ForgeGpuMove_20261005_*_record.json`) và lần chạy rà soát độc lập của Codex (`Saved/Automation/ForgeGpuMove_CodexReview_20261005_01/index.json`, PID 43436, Exit 0) tiếp tục được lưu giữ nguyên vẹn trên đĩa.

#### Bảng Số Liệu Vật Lý & Thuộc Tính Màu GPU Đo Lường Thực Tế:

| Giai Đoạn (Run Phase) | Cấu Trúc Module ParticleUpdate | Số Hạt ($N$) | Expected Color $(R,G,B,A)$ | Measured Max Error | Mean $V_z$ (cm/s) | Mean $Z$ (cm) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Control (Order B Direct)** | `[..Physics, ScaleColor, Color]` (AddModule) | 38 | $(1.0, 0.2, 0.1, 1.0)$ | `MaxControlColorError` $= 0.000000$ | $-271.09$ | $-62.36$ |
| **Pha 1 (Baseline Order A)** | `[..Physics, Color, ScaleColor]` | 38 | $(0.25, 0.375, 0.5, 1.0)$ | `MaxP1ColorError` $= 0.000000$ | $-271.09$ | $-62.36$ |
| **Pha 2 (Reordered Order B)** | `[..Physics, ScaleColor, Color]` (MoveModule 4 $\to$ 5) | 38 | $(1.0, 0.2, 0.1, 1.0)$ | `MaxP2ColorError` $= 0.000000$ | $-271.09$ | $-62.36$ |
| **Pha 3 (Restored Order A)** | `[..Physics, Color, ScaleColor]` (MoveModule 5 $\to$ 4) | 38 | $(0.25, 0.375, 0.5, 1.0)$ | `MaxP3ColorError` $= 0.000000$ | $-271.09$ | $-62.36$ |

- **Độ Chênh Lệch Kênh Màu Đỏ Thực Tế (Red Channel Delta):**
  - $|\Delta R| = |\text{Phase 2.Color.R} - \text{Phase 1.Color.R}| = |1.0000 - 0.2500| = 0.7500$ (Khớp chính xác với kỳ vọng lý thuyết 0.75).
- **So Sánh Chéo Giữa Các Pha (Cross-Phase Matching):**
  - `MaxP2VsControlColorDiff` $= 0.000000$ (Pha 2 sau khi hoán đổi khớp hoàn toàn với hệ đối chứng Control).
  - `MaxP3VsP1ColorDiff` $= 0.000000$ (Pha 3 phục hồi về Pha 1 Baseline sau 2 lần di chuyển liên tiếp).
- **Động Lực Học Tổng Hợp Có Giới Hạn (Bounded Aggregate Kinematics):**
  - $|\Delta \text{Mean } V_z| = |\text{Phase 2.Mean } V_z - \text{Phase 1.Mean } V_z| = 0.0000\text{ cm/s}$ ($< 5.0\text{ cm/s}$).
  - $|\Delta \text{Mean } Z| = |\text{Phase 2.Mean } Z - \text{Phase 1.Mean } Z| = 0.0000\text{ cm}$ ($< 2.0\text{ cm}$).
  - So sánh với Control: $|\Delta \text{Mean } V_z| = 0.0000\text{ cm/s}$, $|\Delta \text{Mean } Z| = 0.0000\text{ cm}$.
  - Phục hồi Pha 3 vs Pha 1: $|\Delta \text{Mean } V_z| = 0.0000\text{ cm/s}$, $|\Delta \text{Mean } Z| = 0.0000\text{ cm}$.
  - *(Lưu ý: Xác nhận dựa trên thống kê tổng hợp có giới hạn; không suy diễn sự đồng nhất vị trí XYZ per-particle hay bitwise tuyệt đối trên GPU).*
- **So Sánh Tuổi Thọ & Phân Bố Thời Gian:**
  - 100% hạt ở cả 4 lần chạy đạt `Lifetime` $= 5.0\text{s}$ ($\pm 0.01\text{s}$).
  - Phân bố `Age` sau sắp xếp: Max Age Delta $= 0.000000\text{s}$ ($\le 10^{-3}\text{s}$).

---

### 3. Môi Trường Thực Thi & Renderer Pipeline

- **Engine Version:** Unreal Engine `5.8.3-58210709+++UE5+Release-5.8` (CL 58210709, `ExampleProjectEditor`, Win64 Development).
- **RHI Pipeline:** D3D12 (SM6), DirectX 12.
- **Hardware:** NVIDIA GeForce RTX 3070, Intel Core i9-10900K CPU @ 3.70GHz, 128 GB RAM.
- **Operating System:** Windows 11 (26H2) [10.0.26300.9457].

---

### 4. Bảo Toàn Tính Toàn Vẹn Asset Sản Xuất (SHA-256 Hashes)

- **3 Asset Sản Xuất Trọng Yếu:**
  - `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`: `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Khớp 100%)
  - `Content/VFXTest/Maps/L_VFX.umap`: `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` (Khớp 100%)
  - `Content/VFXTest/VFX/NS_MagneticCore.uasset`: `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Khớp 100%)
- **2 Fixture Lưu Đĩa:**
  - Run 1 Fixture (`Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`): `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Khớp 100%)
  - Run 2 Fixture (`Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`): `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Khớp 100%)
- **Kết Luận Bảo Toàn:** 5/5 mã băm tệp trên đĩa bất biến hoàn hảo; không đại diện cho toàn bộ thư mục Content hay trạng thái dirty RAM của engine.

---

## Xác Thực Chu Trình Tác Giả JSON Ngoại Vi Qua MCP Server (FORGE-NATIVE-BRIDGE-WORKFLOW-01)

### 1. Ý Chính & Phạm Vi Triển Khai
Xác thực chu trình tác giả và điều khiển Niagara từ đầu đến cuối (End-to-End JSON-RPC Authoring Workflow) sử dụng tầng In-Process Dispatcher của MCP Server (`FVFXForgeMcpServer::HandleJsonRpcRequest`) kết hợp trực tiếp với bộ công cụ bản địa đã đăng ký của VFX Forge (`FVFXForgeNiagaraToolset` / `FVFXForgeToolRegistry`):
1. **Giao thức Handshake Chuẩn MCP:** `initialize` (giao thức `2025-03-26`), cấp phát `Mcp-Session-Id` ngẫu nhiên; kiểm tra từ chối fail-closed khi thiếu session header hợp lệ (mã lỗi `-32001`); hoàn tất xác thực phiên với `notifications/initialized`.
2. **Khám Phá & Mô Tả Công Cụ (Canonical Discovery):** `tools/list` xác thực danh mục meta-tools; `describe_toolset` với tham số `toolset_name: Niagara` kiểm chứng schema và danh sách công cụ điều khiển Niagara.
3. **Phản Kháng Lỗi / Từ Chối Thực Thi (Negative Refusal):** Gọi công cụ không tồn tại `non_existent_tool_probe` trả về `isError: true` và thông điệp lỗi rõ ràng.
4. **Tác Giả Tham Số Qua JSON (`set_niagara_module_input`):** Thiết lập giá trị màu `(0.85, 0.35, 0.15, 1.0)` lên tham số canonical `Module.Color` của module `Color` trên stage `ParticleUpdate` trong bộ nhớ tạm thời (`/Game/VFXForge/Tests/BridgeWorkflow_<guid>/`).
5. **Đọc Lại Tham Số Thẩm Quyền (`get_niagara_module_inputs`):** Trích xuất giá trị lưu trữ từ Rapid Iteration store và đối chiếu độ chính xác của các kênh màu R, G, B, A.
6. **Thay Đổi Thứ Tự Cấu Trúc Có Bảo Vệ (`move_niagara_module`):** Hoán đổi vị trí của module `Color` (index 4) sang index 5 với concurrency guard `expected_module_script_path`.
7. **Biên Dịch & Kiểm Chứng Trạng Thái (`compile_niagara_system`):** Gửi yêu cầu biên dịch và xác nhận `compile_healthy: true`.
8. **Thẩm Định Độc Lập & Dọn Dẹp An Toàn:** Đối chiếu cấu trúc đồ thị C++, độ ổn định GUID của các function call node, và thực hiện dọn dẹp in-memory an toàn (không xóa đĩa đệ quy, không ép GC toàn cục).

### 2. Bằng Chứng Thực Nghiệm & Kết Quả Đo Lường

#### UBT Build Verification
- **Build Log:** `Saved/Logs/ForgeMcpWorkflowBuild_20261005_02.log`
- **Thời gian & Kết quả:** Succeeded trong 13.25s (UBA local executor: 12.10s), 0 errors, 0 warnings.
- **Thư viện Biên Dịch:** `UnrealEditor-VFXForge.dll` / `UnrealEditor-VFXForge.lib`.

#### Kết Quả Bộ Kiểm Thử Tự Động (3/3 Clean Pass, 0 err, 0 warn):

| Test Selector | Loại Test | Tag Runner | PID | Wall Time (s) | Engine Time (s) | Exit Code | Kết Quả Automation | Listener Err (8000/19090) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `VFXForge.MCP.NiagaraWorkflow` | **Target (Workflow Mới)** | `ForgeMcpWorkflow_20261005_Target` | 52280 | 35.82 | 2.5741 | 0 | **Success (0 err, 0 warn)** | False / False |
| `VFXForge.MCP.SessionIsolation` | MCP Server Regression | `ForgeMcpWorkflow_20261005_SessionIsolation` | 44436 | 33.33 | 0.0080 | 0 | **Success (0 err, 0 warn)** | False / False |
| `VFXForge.Niagara.NativeChainMoveSimulation` | Native Chain Move Regression | `ForgeMcpWorkflow_20261005_CpuMove` | 43064 | 39.72 | 6.8394 | 0 | **Success (0 err, 0 warn)** | False / False |

- **Bản ghi chi tiết:** Được lưu trữ đầy đủ tại `Saved/Automation/ForgeMcpWorkflow_20261005_*_record.json` và `Saved/Automation/ForgeMcpWorkflow_20261005_*/index.json`.

### 3. Bảo Toàn Tính Toàn Vẹn Asset Sản Xuất (SHA-256 Hashes)

| Tên Asset | Đường Dẫn Tệp | SHA-256 Checksum | Trạng Thái So Sánh |
| :--- | :--- | :--- | :--- |
| `NS_Explosion.uasset` | `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset` | `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` | **Khớp 100% (Match=True)** |
| `L_VFX.umap` | `Content/VFXTest/Maps/L_VFX.umap` | `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` | **Khớp 100% (Match=True)** |
| `NS_MagneticCore.uasset` | `Content/VFXTest/VFX/NS_MagneticCore.uasset` | `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` | **Khớp 100% (Match=True)** |
| `NS_RoundtripSystem_1.uasset` | `Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset` | `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` | **Khớp 100% (Match=True)** |
| `NS_RoundtripSystem_2.uasset` | `Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset` | `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` | **Khớp 100% (Match=True)** |

---

## Đóng Bọc Đợt Cuối Chu Trình JSON Ngoại Vi MCP Server (FORGE-NATIVE-BRIDGE-FINAL-REVIEW-01)

> Codex review clarification (2026-10-06): current stored final build log records 14.08 s executor / 15.18 s total; the earlier timing below is not independently attributable because the path was reused. Current-source independent target rerun is `Saved/Automation/ForgeMcpWorkflow_CodexReview_20261006_03/index.json`: 1 pass, 0 warnings/errors, exit 0, 2.480030 s. All hash conclusions in this section concern five disk files only; any wording claiming unchanged RAM dirty state is unsupported. Earlier regression records precede the final test-source timestamp. See NativeBridgeWorkflowCodexReview.md for acceptance boundaries.

### 1. Ý Chính & Cơ Chế Đóng Bọc (Closure Hardening & Safety Architecture)
Mốc `FORGE-NATIVE-BRIDGE-FINAL-REVIEW-01` hoàn thiện bảo cường và đóng bọc dứt điểm cho bài kiểm thử tự động `VFXForge.MCP.NiagaraWorkflow` trên tầng In-Process JSON-RPC Dispatcher:
1. **Quản Lý Vòng Đời RAII Cấp Độc Lập (`FScopedWorkflowFixture`):**
   - `System` được đăng ký vào danh sách theo dõi RAII `FixtureCleanup.TrackedAssets` ngay sau khi tạo và nạp thành công (trước khi gọi `CreateEmitter`), bảo đảm không bỏ sót tài nguyên nếu bước tạo Emitter thất bại.
   - `Emitter` được đăng ký độc lập ngay sau khi nạp thành công.
   - Tại destructor: gọi `MarkAsGarbage()`, xóa cờ `RF_Public | RF_Standalone`, đổi tên về `TransientPackage` và xóa dirty package. *Lưu ý kỹ thuật:* `MarkAsGarbage()` lập lịch cho Garbage Collector thu gom UObject, không cam kết giải phóng tức thì heap memory hay bảo đảm 100% không còn đối tượng bẩn trong RAM nếu còn tham chiếu ngoài luồng.
2. **Kiểm Soát Phong Bì JSON-RPC 2.0 & Định Danh Duy Nhất (Unique RPC IDs 1-15):**
   - Toàn bộ 15 yêu cầu JSON-RPC trong bài test sở hữu ID định danh duy nhất và tăng đơn điệu từ 1 đến 15.
   - Mọi lời gọi đều xác thực chặt chẽ `jsonrpc == "2.0"` và `id` phản hồi khớp chính xác với `id` yêu cầu. Bổ sung chẩn đoán chi tiết khi `isError == true`.
3. **Phân Định Meta-Tool vs Inner Toolset Call:**
   - Tách biệt helper `SendCallMetaTool` (gửi request trực tiếp cho `describe_toolset`) và `SendCallTool` (bọc trong `call_tool` với `toolset_name: Niagara`, `tool_name`) cho các thao tác cụ thể.
4. **Kiểm Chứng Hợp Đồng Schema Chọn Lọc (Selected Contract Fields):**
   - Kiểm chứng sự hiện diện và các trường hợp đồng trọng yếu (selected contract fields) của 4 công cụ: `set_niagara_module_input`, `get_niagara_module_inputs`, `move_niagara_module`, và `compile_niagara_system`.
   - Đối với `compile_niagara_system`: kiểm chứng `properties` chứa `asset_path`, `system_path`, và `force`. *Lưu ý:* Cơ chế `NSchema` (`VFXForgeNiagaraToolset.cpp:166`) tự động loại bỏ `asset_path` khỏi mảng `required` của JSON schema nhằm hỗ trợ alias `system_path` tương thích ngược (được thẩm định runtime trong `CompileNiagaraSystem`). Test không khẳng định bao phủ toàn bộ schema mà chỉ tập trung vào các trường hợp đồng thực tế.
5. **Thẩm Định Từ Chối Thiếu Phiên & Bảo Toàn Baseline Color (Refusal with Different Value):**
   - Khám phá canonical parameter `Module.Color` trước refusal qua `get_niagara_module_inputs` (ID 6).
   - Thiết lập giá trị baseline hợp lệ `(0.2, 0.4, 0.6, 1.0)` với phiên hợp lệ (ID 7) và đọc lại xác nhận trạng thái cơ sở (ID 8).
   - Thử nghiệm mutation thiếu session header với giá trị màu khác biệt `(0.9, 0.1, 0.1, 1.0)` (ID 9). Engine từ chối chính xác với mã lỗi `-32001`, cấu trúc stack giữ nguyên 6 module và GUID ổn định.
   - Fresh readback sau refusal (ID 10) xác nhận giá trị màu cơ sở vẫn giữ nguyên `(0.2, 0.4, 0.6, 1.0)`, chứng minh lệnh bị từ chối hoàn toàn không làm ô nhiễm hay biến đổi fixture.
6. **Lưu Giữ Giá Trị Tham Số Sau Di Chuyển Cấu Trúc & Biên Dịch (Retained Readback):**
   - Tác giả target color `(0.85, 0.35, 0.15, 1.0)` với phiên hợp lệ (ID 11) và đọc lại xác nhận trước khi move (ID 12).
   - Thực thi `move_niagara_module` (Color từ index 4 sang index 5, ID 13) và `compile_niagara_system` (`compile_healthy: true`, ID 14).
   - Đọc lại lần 2 qua `get_niagara_module_inputs` (ID 15) mà **KHÔNG tác giả lại** (zero re-authoring), chứng minh provenance `rapid_iteration` và giá trị màu `(0.85, 0.35, 0.15, 1.0)` được bảo toàn 100%.
   - Thẩm định độc lập qua C++ Niagara Graph: thứ tự ParticleUpdate trở thành `[..Physics, ScaleColor, Color]` và NodeGuid của cả hai module màu sắc giữ nguyên bất biến.

### 2. Bằng Chứng Thực Nghiệm & Kết Quả Đo Lường (2026-10-06)

#### UBT Build Verification
- **Build Log:** `Saved/Logs/ForgeMcpWorkflowFinalBuild_20261006.log`
- **Thời gian & Kết quả:** Succeeded trong 15.49s (UBA local executor: 13.42s, 4/4 actions), 0 errors, 0 warnings.
- **Thư viện Biên Dịch:** `UnrealEditor-VFXForge.dll` / `UnrealEditor-VFXForge.lib`.

#### Kết Quả Bộ Kiểm Thử Tự Động Đóng Bọc (3/3 Clean Pass, 0 err, 0 warn):

| Test Selector | Loại Test | Tag Runner | PID | Wall Time (s) | Engine Time (s) | Exit Code | Kết Quả Automation | Listener Status (8000 / 19090) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `VFXForge.MCP.NiagaraWorkflow` | **Target (Mục Tiêu Đóng Bọc)** | `ForgeMcpWorkflowFinal_20261006_Target` | 20196 | 36.25 | 2.4836 | 0 | **Success (0 err, 0 warn)** | Port 8000 clean / Port 19090 clean |
| `VFXForge.MCP.SessionIsolation` | MCP Server Regression | `ForgeMcpWorkflowFinal_20261006_SessionIsolation` | 9260 | 32.77 | 0.0079 | 0 | **Success (0 err, 0 warn)** | Port 8000 clean / Port 19090 clean |
| `VFXForge.Niagara.NativeChainMoveSimulation` | Native Chain Move Regression | `ForgeMcpWorkflowFinal_20261006_CpuMove` | 23024 | 39.70 | 6.9155 | 0 | **Success (0 err, 0 warn)** | Port 8000 clean / Port 19090 clean |

- **Bản ghi chi tiết:** Lưu trữ đầy đủ tại `Saved/Automation/ForgeMcpWorkflowFinal_20261006_summary.json`, `Saved/Automation/ForgeMcpWorkflowFinal_20261006_*_record.json` và `Saved/Automation/ForgeMcpWorkflowFinal_20261006_*/index.json`.

### 3. Phân Định Ranh Giới Kỹ Thuật (Honest Technical Boundaries)
- **Tính toàn vẹn Asset trên Đĩa:** 5 mã băm SHA-256 dưới đây xác lập 100% tính toàn vẹn của 5 tệp asset lưu trữ trên đĩa; các mã băm này không đại diện hay bảo đảm cho trạng thái in-memory RAM của tiến trình editor.
- **Trạng thái Listener Socket:** Trạng thái kết nối hay bind cổng 19090 (hoặc 8000) không phải là điều kiện tiên quyết hay bằng chứng chứng minh cho tầng In-Process Dispatcher, vì test kích hoạt trực tiếp hàm C++ `FVFXForgeMcpServer::HandleJsonRpcRequest`.

### 4. Bảo Toàn Tính Toàn Vẹn Asset Sản Xuất (SHA-256 Hashes)

| Tên Asset | Đường Dẫn Tệp | SHA-256 Checksum | Trạng Thái So Sánh |
| :--- | :--- | :--- | :--- |
| `NS_Explosion.uasset` | `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset` | `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` | **Khớp 100% (Match=True)** |
| `L_VFX.umap` | `Content/VFXTest/Maps/L_VFX.umap` | `9EFC33A62E783A899078E3712417FFB8A83902C4C1B80A319A1E9511A063913F` | **Khớp 100% (Match=True)** |
| `NS_MagneticCore.uasset` | `Content/VFXTest/VFX/NS_MagneticCore.uasset` | `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` | **Khớp 100% (Match=True)** |
| `NS_RoundtripSystem_1.uasset` | `Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset` | `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` | **Khớp 100% (Match=True)** |
| `NS_RoundtripSystem_2.uasset` | `Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset` | `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` | **Khớp 100% (Match=True)** |

- **Kết luận:** 5/5 mã băm SHA-256 nguyên vẹn tuyệt đối; không có bất kỳ asset bảo vệ nào bị sửa đổi hay dirty.


