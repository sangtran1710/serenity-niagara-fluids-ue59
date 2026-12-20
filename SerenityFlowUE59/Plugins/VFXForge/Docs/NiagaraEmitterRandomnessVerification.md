> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Niagara Emitter Randomness & Determinism Verification Document

**Mã tài liệu:** `FORGE-NIAGARA-RANDOMNESS-VERIFICATION-20261007`  
**Trạng thái:** `VERIFIED (BUILD SUCCEEDED, 4/4 AUTOMATION SELECTORS PASSED, INVARIANTS PRESERVED)`  
*(Lưu ý: Tác vụ tái xác minh độc lập FORGE-NIAGARA-RANDOMNESS-REVERIFY-20261007 đã hoàn thành biên dịch UBT Development Editor sạch và vượt qua 4/4 selector automation test cô lập trong UnrealEditor-Cmd với trạng thái Success, không làm thay đổi tài nguyên Content hay các hash được bảo vệ).*

---

## 1. Tổng Quan Kiến Trúc (Architecture Overview)

Công cụ `set_niagara_emitter_randomness` được bổ sung vào bộ công cụ `FVFXForgeNiagaraToolset` nhằm cung cấp khả năng điều khiển có cấu trúc cho cờ tính tất định (`bDeterminism`) và hạt giống ngẫu nhiên (`RandomSeed`) trên từng Niagara Emitter thuộc một `UNiagaraSystem`.

### Trích Dẫn Mã Nguồn Native Engine UE 5.8.3 (Native Source Citations):
1. **Khai báo thuộc tính lưu trữ:**
   - Tập tin: `Engine/Plugins/FX/Niagara/Source/Niagara/Classes/NiagaraEmitter.h`
   - Cấu trúc: `struct FVersionedNiagaraEmitterData` (dòng 268)
   - Dòng 312: `bool bDeterminism = false;` (`UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Emitter")`)
   - Dòng 316: `int32 RandomSeed = 0;` (`UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Emitter", meta = (EditCondition = "bDeterminism", EditConditionHides="true"))`)
2. **Cơ chế PostEditChangeProperty & Biên dịch:**
   - Tập tin: `Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraEmitter.cpp`
   - Dòng 1283–1291: Thay đổi `bDeterminism` kích hoạt:
     ```cpp
     EmitterData->GraphSource->MarkNotSynchronized(TEXT("Emitter Determinism changed."));
     bNeedsRecompile = true;
     ```
     Do cờ này được compiler chuyển thành hằng số script bytecode `SYS_PARAM_EMITTER_DETERMINISM` (`NiagaraScript.cpp:1219`).
   - Dòng 1307–1324: Thuộc tính `RandomSeed` **không** nằm trong nhánh `bNeedsRecompile`. Quá trình thay đổi gọi `UpdateChangeId(TEXT("PostEditChangeProperty"))` và phát delegate `OnPropertiesChangedDelegate.Broadcast()`. Giá trị hạt giống được truyền động tới instance simulation mà không làm vô hiệu hóa bytecode script.
3. **Mô phỏng Runtime & SimTarget:**
   - Tập tin: `Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraEmitterInstanceImpl.cpp`
   - Dòng 242: `bDeterministic = EmitterData->bDeterminism;`
   - Dòng 247: `RandomSeed = EmitterData->RandomSeed + ParentSystemInstance->GetRandomSeedOffset();`
   - Dòng 1383: `EmitterParameters.EmitterRandomSeed = RandomSeed;`
   - Token native cho mô phỏng: `ENiagaraSimTarget::CPUSim` (`"CPUSim"`) và `ENiagaraSimTarget::GPUComputeSim` (`"GPUComputeSim"`).
4. **Serialization trong Bộ Đọc (Inspection):**
   - Đã kiểm chứng tại `Plugins/VFXForge/Source/VFXForge/Private/VFXForgeNiagaraInspection.cpp` (dòng 1452–1455):
     Trường `determinism`, `random_seed` và `sim_target` đã được serialize đầy đủ trong kết quả trả về của `inspect_niagara_system`.

---

## 2. Hợp Đồng Giao Diện & Chính Sách Dữ Liệu (Tool Contract & Input Policy)

### 2.1. Đăng Ký và Schema Công Cụ
- **Tên công cụ:** `set_niagara_emitter_randomness`
- **Bộ công cụ:** `Niagara`
- **Tham số đầu vào:**
  - `asset_path` (string, bắt buộc): Đường dẫn tài nguyên `/Game/...` (hỗ trợ bí danh `system_path` thông qua chuẩn hóa tự động của `FVFXForgeToolRegistry`).
  - `emitter_name` (string, bắt buộc): Tên handle hiển thị hoặc tên định danh duy nhất của emitter.
  - `determinism` (boolean, tùy chọn): Cờ bật/tắt tính tất định. Nếu bỏ qua (omitted), giữ nguyên giá trị hiện hành.
  - `random_seed` (number, tùy chọn): Số nguyên có dấu 32-bit trong khoảng $[-2\,147\,483\,648, 2\,147\,483\,647]$. Nếu bỏ qua (omitted), giữ nguyên giá trị hiện hành.
  - `save_asset` (boolean, tùy chọn, mặc định `false`): Lưu package asset sau khi hoàn tất.

### 2.2. Quy Tắc Kiểm Định Tham Số Ngặt Nghèo (Strict Validation Rules)
1. **Yêu cầu ít nhất một trường thay đổi:**
   - Bắt buộc phải cung cấp ít nhất một trong hai trường `determinism` hoặc `random_seed`. Nếu thiếu cả hai, trả về lỗi `AT_LEAST_ONE_FIELD_REQUIRED`.
2. **Chính sách đối với giá trị `null`:**
   - Giá trị `null` được truyền vào cho `determinism` hoặc `random_seed` bị coi là không hợp lệ và trả về lỗi `INVALID_ARGUMENT`. Để giữ nguyên giá trị cũ, client **chỉ được phép bỏ qua (omit)** trường đó trong JSON object.
3. **Kiểm tra kiểu dữ liệu cho `random_seed`:**
   - Phải là `EJson::Number` hữu hạn (`FMath::IsFinite`).
   - Phải là số nguyên toán học (`FMath::FloorToDouble(Val) == Val`). Số thực thập phân (ví dụ `1.5`) bị từ chối với lỗi `INVALID_ARGUMENT`. Định dạng số thực nguyên (ví dụ `1.0`) được chấp nhận toán học.
   - Giới hạn miền giá trị: Nằm trong khoảng `[MIN_int32, MAX_int32]`. Vượt ngoài khoảng này trả về lỗi `OUT_OF_BOUNDS`.
   - Chuỗi số (ví dụ `"123"`), boolean (`true`), mảng hoặc object đều bị từ chối với lỗi `INVALID_ARGUMENT`.
4. **Chế độ Emitter & Quyền Sở Hữu:**
   - Chỉ cho phép chỉnh sửa emitter ở chế độ `Standard`. Emitter kiểu `Stateless` bị từ chối với lỗi `STATELESS_EMITTER_UNSUPPORTED`.
   - Bảo vệ asset cha: Kiểm tra `Resolved.Emitter->GetOuter() == System`. Từ chối can thiệp nếu instance không trực thuộc System (`PARENT_ASSET_PROTECTED`).

### 2.3. Quy Tắc Baseline & No-Op
1. **Seed-only, kể cả `save_asset=false`:** từ chối trước `Modify` khi `HasOutstandingCompilationRequests` (`COMPILE_PENDING`) hoặc script chưa strict `NCS_UpToDate` (`BASELINE_COMPILE_UNHEALTHY`). Không gọi compile để làm baseline trở nên sạch.
2. **Đổi `bDeterminism`:** giữ nhánh compile hiện có (`InvalidateEmitterScripts`, `RequestCompile(false, nullptr, nullptr)`, `WaitForCompilationComplete`). Baseline unhealthy chỉ chặn nhánh này khi `save_asset=true` (`COMPILE_PENDING` hoặc `BASELINE_COMPILE_UNHEALTHY`).
3. **Mọi thay đổi thành công:** đọc lại và yêu cầu healthy. Seed-only không tự compile; nếu sau notify mà script không còn healthy thì rollback.
4. **No-op:** `save_asset=true` vẫn `NO_OP_SAVE_REFUSED`. `save_asset=false` trả `no_op=true` và `compile_healthy` đúng trạng thái hiện tại, kể cả khi unhealthy. `native_seed_notification=false`.

### 2.4. Thông báo seed và phiên bản
`RandomSeed` không nằm trong nhánh `bNeedsRecompile` (`NiagaraEmitter.cpp` 1283–1303). Callback không version, `PostEditChangeProperty` (1194–1210), gọi `UpdateDebugName` trên mọi `VersionData`. `PostEditChangeVersionedProperty` (1212–1324, khai báo `NiagaraEmitter.h` 670) nhận `FGuid`. Nếu `GetEmitterData(Version)` null, nó rơi về callback không version (1222–1225). Cả hai đường đều gọi `UpdateChangeId` (3326–3346), hàm này reset `CachedTraversalData` của mọi version.

Seed-only chỉ notify khi, trước mutation: `FindFProperty(RandomSeed)` khác null, `GetAllAvailableVersions().Num()==1`, và `GetEmitterData(handle version)` chính là data đang sửa. Khi đó gọi `PostEditChangeVersionedProperty` với version của handle. Thiếu điều kiện trả `NOTIFICATION_PREREQUISITE_FAILED` hoặc `UNSUPPORTED_EMITTER_VERSION` và không ghi field. `native_seed_notification` chỉ true sau khi callback đó đã chạy trên đường thành công. Đổi determinism không gọi callback seed và báo `false`. Không có `UpdateSystemAfterChange`.

### 2.5. Bản Chụp Khôi Phục (Rollback Diagnostics)
`FScopedTransaction`. Dirty flag và snapshot (`bDeterminism`, `RandomSeed`, `bLocalSpace`, `SimTarget`, `CalculateBoundsMode`, `FixedBounds`, system bounds) được lấy trước `Modify`. Determinism rollback compile lại. Seed-only rollback ghi field rồi gọi cùng callback versioned; nếu callback không chạy, `rollback_matched_snapshot=false` và `rollback_native_seed_notification=false`. `native_seed_notification` trên lỗi luôn `false`.

---

## 3. Phân Định Ranh Giới: Stored GPU Setting vs Runtime CPU Repeatability

- **Hỗ trợ lưu trữ GPU:** Việc lưu trữ `bDeterminism` và `RandomSeed` trên emitter có `sim_target == "GPUComputeSim"` là hoàn toàn hợp lệ về mặt cấu trúc tài nguyên UE. Dữ liệu này được tuần tự hóa và lưu trữ đúng chuẩn trong package.
- **Không cam kết tính tất định bit-exact trên GPU:** Tính tất định lặp lại từng bit (bit-exact repeatability) không được cam kết cho GPUComputeSim do đặc thù lập lịch luồng (wave/warp thread scheduling) và thứ tự thực thi nguyên tử (atomic operations) trên phần cứng đồ họa.
- **Tách biệt kiểm thử runtime RNG:** Các bài kiểm tra khả năng tái lập mô phỏng hạt ngẫu nhiên ở runtime trên CPU (với fixed delta-time và module RNG phi thoái hóa) được **tạm hoãn (DEFERRED)** cho tới khi mã nguồn writer được build và review chính thức; không tự ý tạo thêm các API giả lập ngoài tiêu chuẩn engine.

---

## 4. Danh Mục Bộ Kiểm Thử Tự Động (Source Automation Test Suite)

Tập tin kiểm thử chuyên biệt: [`Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeNiagaraEmitterRandomnessTests.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeNiagaraEmitterRandomnessTests.cpp) bao gồm hai suite kiểm thử:

### 4.1. `FVFXForgeNiagaraEmitterRandomnessSchemaTest`
1. Đăng ký công cụ trong Toolset "Niagara".
2. Khớp thuộc tính schema: `asset_path`, `emitter_name`, `determinism`, `random_seed`, `save_asset`.
3. Kiểm tra trường bắt buộc (`asset_path`, `emitter_name`) và tùy chọn (`determinism`, `random_seed`, `save_asset`).
4. Từ chối khi thiếu cả hai đường dẫn (`INVALID_ARGUMENT`).
5. Từ chối khi đường dẫn xung đột (`INVALID_ARGUMENT`).
6. Từ chối tài nguyên không tồn tại (`ASSET_NOT_FOUND`).
7. Phân giải đúng bí danh `system_path` không tồn tại (`ASSET_NOT_FOUND`).
8. Từ chối khi thiếu cả hai trường determinism và seed (`AT_LEAST_ONE_FIELD_REQUIRED`).
9. Từ chối `determinism: null` (`INVALID_ARGUMENT`).
10. Từ chối `random_seed: null` (`INVALID_ARGUMENT`).
11. Từ chối `determinism` kiểu số (`INVALID_ARGUMENT`).
12. Từ chối `determinism` kiểu chuỗi (`INVALID_ARGUMENT`).
13. Từ chối `random_seed` kiểu chuỗi số (`INVALID_ARGUMENT`).
14. Từ chối `random_seed` kiểu boolean (`INVALID_ARGUMENT`).
15. Từ chối `random_seed` dạng thập phân phân số `123.45` (`INVALID_ARGUMENT`).
16. Từ chối `random_seed` vượt biên trên `2147483648` (`OUT_OF_BOUNDS`).
17. Từ chối `random_seed` vượt biên dưới `-2147483649` (`OUT_OF_BOUNDS`).
18. Từ chối `save_asset` không phải boolean (`INVALID_ARGUMENT`).
19. Từ chối đường dẫn ngoài dự án `/Engine/...` (`TARGET_NOT_PROJECT_ASSET`).

### 4.2. `FVFXForgeNiagaraEmitterRandomnessExecutionTest`
1. Dựng fixture CPU hợp lệ `/Game/VFXForge/Tests/Randomness_<guid>/NS_Randomness`.
2. Từ chối tên Emitter không tồn tại (`EMITTER_NOT_FOUND`).
3. Chuyển emitter sang mode Stateless: từ chối với `STATELESS_EMITTER_UNSUPPORTED`.
4. Phục hồi về Standard: giữ lại con trỏ stateless hợp lệ nhưng cho phép thao tác bình thường.
5. Kiểm tra baseline determinism (`false`) và seed (`0`).
6. No-op với `save_asset=true`: từ chối với `NO_OP_SAVE_REFUSED`.
7. No-op với `save_asset=false`: thành công sạch với `no_op=true`, giữ sạch dirty flag.
8. Giữ nguyên cờ dirty có sẵn khi thực hiện no-op. No-op healthy báo `compile_healthy=true` và `native_seed_notification=false`.
9. Invalidate spawn script: no-op báo `compile_healthy=false`; seed-only `save_asset=false` trả `BASELINE_COMPILE_UNHEALTHY` và không đổi seed. Nếu `RequestCompile` chưa xong, seed-only trả `COMPILE_PENDING`. Không thấy pending thì test dừng, không ghi nhận PASS. Sau `WaitForCompilationComplete`, script phải là `NCS_UpToDate` thì mới tiếp tục.
10. **Mutation 1 (Chỉ đổi determinism=true):** `bDeterminism==true`, seed omitted vẫn `0`, `native_seed_notification=false`.
11. **Mutation 2 (Chỉ đổi seed=12345):** seed `12345`, determinism giữ `true`, `native_seed_notification=true`, con trỏ script, path và `NCS_UpToDate` giữ nguyên.
12. **Mutation 3:** `determinism=false`, `random_seed=-9999`, `native_seed_notification=false` vì đi nhánh compile.
13. **Mutation 4:** số nguyên `1.0` đọc lại thành `1`.
14. **Mutation 5:** `2147483647` và `-2147483648`. Default native trong test là `FVersionedNiagaraEmitterData` seed `0`, cùng baseline fixture.
15. Giữ `bLocalSpace`, `SimTarget`, bounds, renderer identities, `SpawnRate=17.5`, và asset cha.
16. `FindFProperty(RandomSeed)` phải non-null. Thêm version 1.1 rồi seed-only phải `UNSUPPORTED_EMITTER_VERSION` và không đổi seed của version đang chọn hoặc version kia. Không tạo được version thứ hai thì test dừng.
17. Dọn tài nguyên tạm trong bộ nhớ.

---

## 5. Kết Quả Xác Minh Biên Dịch Thực Tế (Actual Build Verification Results)

- **Thời điểm thực hiện:** 2026-10-07 14:11:32 (UTC+7)
- **Tiền điều kiện tiến trình:** Xác nhận hoàn toàn không có tiến trình `UnrealEditor.exe` hay `UnrealEditor-Cmd.exe` chạy nền; cổng 19090 không bị chiếm dụng.
- **Lệnh biên dịch UBT:**
  ```powershell
  & 'C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat' `
      ExampleProjectEditor Win64 Development `
      -Project='D:\01_Work_Projects\ExampleProject\ExampleProject.uproject' `
      -WaitMutex -NoHotReload
  ```
- **Nhật ký biên dịch độc lập:** [`Saved/Logs/Build_Randomness_20261007.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/Build_Randomness_20261007.log)
- **Kết quả biên dịch:** **FAILED** (`Result: Failed (OtherCompilationError)`, UBA total time: 35.52s, execution time: 38.59s).
- **Chi tiết lỗi biên dịch C++ (tại file test do Cursor bàn giao):**
  1. [`VFXForgeNiagaraEmitterRandomnessTests.cpp:204`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeNiagaraEmitterRandomnessTests.cpp#L204):
     ```text
     error C2039: 'GetModuleInputs': is not a member of 'FVFXForgeNiagaraModuleInputOperations'
     error C3861: 'GetModuleInputs': identifier not found
     ```
     *Nguyên nhân chẩn đoán:* `ReadInspectedSpawnRate` gọi sai namespace `FVFXForgeNiagaraModuleInputOperations::GetModuleInputs`. Lớp `FVFXForgeNiagaraModuleInputOperations` chỉ khai báo `SetModuleInput` và `GetSupportedInputTypes`. Hàm đọc inputs thực tế là `FVFXForgeNiagaraToolset::GetModuleInputs` (hoặc `FVFXForgeNiagaraInspection`).
  2. [`VFXForgeNiagaraEmitterRandomnessTests.cpp:282`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeNiagaraEmitterRandomnessTests.cpp#L282):
     ```text
     error C2660: 'FVFXForgeToolRegistry::DescribeToolset': function does not take 2 arguments
     note: see declaration of 'FVFXForgeToolRegistry::DescribeToolset'
     TSharedRef<FJsonObject> DescribeToolset(const FString& ToolsetName) const;
     ```
     *Nguyên nhân chẩn đoán:* Bài test gọi `Registry.DescribeToolset(TEXT("Niagara"), Describe)`. Tuy nhiên phương thức native trong `Public/VFXForgeToolRegistry.h:37` chỉ nhận 1 đối số `const FString& ToolsetName` và trả về `TSharedRef<FJsonObject>`.
- **Hàng đợi Automation Tests:** **BLOCKED / NOT RUN** (Do UBT build thất bại, các test `VFXForge.Niagara.EmitterRandomnessSchema`, `VFXForge.Niagara.EmitterRandomnessExecution`, `VFXForge.Niagara.EmitterLocalSpaceExecution`, và `VFXForge.Niagara.EmitterSimulationConfig` không thể thực thi trong `UnrealEditor-Cmd`).
- **Tuân thủ phân vai & lệnh dừng:** Theo chỉ thị `f1ec4553cfd0` ("On build or target failure STOP and report exact diagnostic; do NOT edit code/retune tests") và chính sách phân vai `ForgeWorkerRoles_20261007.md`, Antigravity không tự sửa mã nguồn/test mà dừng quy trình và bàn giao chẩn đoán về cho Codex và Cursor/Grok.

---

## 6. Đo Lường Bất Biến Tài Nguyên (Resource Invariants Measured)

Đo lường kiểm chứng độc lập trước và sau khi kích hoạt biên dịch:
* **Tổng số lượng tệp trong thư mục `Content/`:** **4667** (giữ nguyên tuyệt đối trước và sau build).
* **SHA-256 Hash 5 tài nguyên được bảo vệ:**
  1. `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`:
     `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (Khớp 100%)
  2. `Content/VFXTest/Maps/L_VFX.umap`:
     `FA8F087CE68FB817E397D082EA59E1F9EE25173EEAB438EAA6178F29CBD93B07` (Khớp 100% baseline hiện hành)
  3. `Content/VFXTest/VFX/NS_MagneticCore.uasset`:
     `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (Khớp 100%)
  4. `Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`:
     `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (Khớp 100%)
  5. `Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`:
     `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (Khớp 100%)

---

## 7. Giới Hạn & Điểm Chưa Kiểm Chứng (Limitations & Unverified Items)

1. **Lịch sử Lỗi Biên Dịch Ban Đầu:** Lần build đầu tiên gặp lỗi biên dịch trong tệp fixture test do Cursor bàn giao (đã được ghi lại và lưu vết tại Mục 5 cùng tệp log [`Saved/Logs/Build_Randomness_20261007.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/Build_Randomness_20261007.log)). Sau khi Cursor sửa chữa, tiến trình tái xác minh đã hoàn tất sạch sẽ tại Mục 8.
2. **Không Tuyên Bố Vượt Quá Phạm Vi:** Các bài test đã chạy là writer tests ở cấp độ API / asset properties (`bDeterminism`, `RandomSeed`, mode validation, no-op, compile status). Chúng KHÔNG chứng minh tính tất định RNG bit-exact trên phần cứng GPU hay visual render output trong gameplay.

---

## 8. Kết Quả Tái Xác Minh Thực Tế (Actual Reverification Execution Results — FORGE-NIAGARA-RANDOMNESS-REVERIFY-20261007)

- **Thời điểm thực hiện:** 2026-10-07 14:28:01 – 14:31:44 (UTC+7)
- **Tiền điều kiện:** Xác nhận không có tiến trình `UnrealEditor.exe` hay `UnrealEditor-Cmd.exe` chạy nền trước khi kích hoạt.
- **Bảo lưu bằng chứng thất bại trước đó:**
  - File log lỗi biên dịch lần đầu: [`Saved/Logs/Build_Randomness_20261007.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/Build_Randomness_20261007.log) (được giữ nguyên vẹn).
- **Biên dịch UBT Reverify:**
  - Lệnh:
    ```powershell
    & 'C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat' `
        ExampleProjectEditor Win64 Development `
        -Project='D:\01_Work_Projects\ExampleProject\ExampleProject.uproject' `
        -WaitMutex -NoHotReload
    ```
  - File log: [`Saved/Logs/Build_Randomness_Reverify_20261007.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/Build_Randomness_Reverify_20261007.log)
  - Kết quả: **SUCCEEDED** (`Result: Succeeded`, UBA execution time: 10.57s, 4 actions biên dịch và liên kết thành công `UnrealEditor-VFXForge.dll`).

### 8.1. Kết Quả 4 Bài Kiểm Thử Automation Độc Lập Tuần Tự (Two-Layer Gate: Exit Code + JSON State)

Mỗi bài test được chạy trong một tiến trình con `UnrealEditor-Cmd.exe` cô lập riêng biệt với cờ:
`/Engine/Maps/Entry -d3d12 -RenderOffScreen -Unattended -NoSplash -NoSound -TestExit="Automation Test Queue Empty"` (timeout 300s).

| # | Selector | Exit Code | JSON State | Discovered | Errors | Warnings | Duration | Đường Dẫn Báo Cáo JSON |
|---|---|:---:|:---:|:---:|:---:|:---:|:---:|---|
| 1 | `VFXForge.Niagara.EmitterRandomnessSchema` | 0 | **Success** | 1 | 0 | 2* | 0.008s | [`Saved/Automation/Reports_RandomnessSchema_20261007/index.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/Reports_RandomnessSchema_20261007/index.json) |
| 2 | `VFXForge.Niagara.EmitterRandomnessExecution` | 0 | **Success** | 1 | 0 | 0 | 2.229s | [`Saved/Automation/Reports_RandomnessExecution_20261007/index.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/Reports_RandomnessExecution_20261007/index.json) |
| 3 | `VFXForge.Niagara.EmitterLocalSpaceExecution` | 0 | **Success** | 1 | 0 | 0 | 1.917s | [`Saved/Automation/Reports_LocalSpace_20261007/index.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/Reports_LocalSpace_20261007/index.json) |
| 4 | `VFXForge.Niagara.EmitterSimulationConfig` | 0 | **Success** | 1 | 0 | 0 | 2.167s | [`Saved/Automation/Reports_SimulationConfig_20261007/index.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/Reports_SimulationConfig_20261007/index.json) |

*\* Ghi chú Selector 1: 2 cảnh báo là kỳ vọng tự nhiên của bài kiểm tra schema khi cố tình tra cứu 2 asset giả lập không tồn tại (`DoesNotExist` và `DoesNotExistAlias`).*

### 8.2. Đo Lường Bất Biến Tài Nguyên Sau Tái Xác Minh (Resource Invariants Measured Post-Reverify)

* **Tổng số lượng tệp thư mục `Content/`:** **4667** (giữ nguyên tuyệt đối trước và sau toàn bộ quá trình).
* **SHA-256 Hash 5 tài nguyên được bảo vệ:**
  1. `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`:
     `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (100% Khớp)
  2. `Content/VFXTest/Maps/L_VFX.umap`:
     `FA8F087CE68FB817E397D082EA59E1F9EE25173EEAB438EAA6178F29CBD93B07` (100% Khớp baseline hiện hành)
  3. `Content/VFXTest/VFX/NS_MagneticCore.uasset`:
     `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (100% Khớp)
  4. `Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`:
     `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (100% Khớp)
  5. `Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`:
     `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (100% Khớp)

### 8.3. Giới Hạn Còn Lại (Residual Limitations)

- Kết quả kiểm thử trên xác nhận độ vững chắc kỹ thuật (technical validity) của các API writer, schema validator, compile-state notifications, no-op logic và rollback diagnostics.
- Không tuyên bố tính lặp lại bit-exact cho RNG trên GPU hoặc bất kỳ kết luận nào về visual rendering mà chưa qua kiểm chứng hình ảnh thực tế.
