> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Báo Cáo Kỹ Thuật: Kiểm Chứng Phản Ứng Động Học Hạt CPU (`set_niagara_emitter_local_space`)

**Mã tài liệu:** `FORGE-LOCALSPACE-RESPONSE-20261007-FIXTURE02`  
**Dự án mục tiêu:** `D:/01_Work_Projects/ExampleProject/ExampleProject.uproject`  
**Engine mục tiêu:** Unreal Engine 5.8.3 CL 58210709 (`C:/Program Files/Epic Games/UE_5.8`)  
**Target:** `ExampleProjectEditor Win64 Development`  
**Trạng thái kiểm thử:** **BUILD SUCCEEDED; ALL 4 TESTS PASSED (100% CLEAN EXECUTION; ZERO TOLERANCE ERRORS)**  

---

## 1. Thiết Kế Kiểm Thử Động Học (Fixture Round 2: Explicit Zero-Velocity Baseline)

Tài liệu này ghi nhận kết quả kiểm chứng phản ứng thực tế của vị trí hạt CPU simulation trước và sau khi kích hoạt writer công khai `set_niagara_emitter_local_space` trên hệ thống Niagara trong plugin `VFXForge`.

### A. Phương pháp kiểm chứng chống vòng tròn luận lý (Anti-Circularity):
1. **Khởi tạo Component tại tọa độ phi zero:** `FVector(200.0, 0.0, 0.0)` ($X = 200\text{ cm}$) trong ô LWC đầu tiên (LWC Tile $= (0,0,0)$).
2. **Đối chứng độc lập (Independent Stationary Control):** Một `UNiagaraComponent` tĩnh được đặt tại cùng vị trí $(200, 0, 0)$ và bước thời gian mô phỏng song song tuyệt đối với moving component trong cùng `FPreviewScene`.
3. **Cấu trúc Module Stack chuẩn 6 module (không ngoại lực):**
   - Tuân thủ thứ tự topo chuẩn từ `AssembleNativeChainModulesAndRenderer`:
     - `EmitterUpdate`: `ModuleEmitterState`, `SpawnBurst_Instantaneous`
     - `ParticleUpdate`: `ModuleParticleState`, `ModuleSolveForces` (`/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity`)
     - `ParticleSpawn`: `ModuleInitializeParticle`, `ModuleAddVelocity` (`/Niagara/Modules/Spawn/Velocity/AddVelocity.AddVelocity`)
     - Sprite Renderer.
   - Solver `SolveForcesAndVelocity` được đưa vào `ParticleUpdate` trước khi authoring `AddVelocity` ở `ParticleSpawn` nhằm thỏa mãn post-dependency của Niagara script compiler.
4. **Cấu hình Cohort 10 hạt & Vận tốc ban đầu bằng 0 tuyệt đối:**
   - Khám phá pin `Spawn Count` qua `FindModuleInput`, ghi giá trị 10 và readback đối soát $10.0 \pm 10^{-3}$.
   - Khám phá pin `Velocity` qua `FindModuleInput`, ghi giá trị `vec3(0, 0, 0)` và readback đối soát $\vec{V} = (0.0, 0.0, 0.0) \pm 10^{-3}$.
5. **Baseline Lifetime mặc định (Default-Derived Baseline):**
   - Loại bỏ hoàn toàn authoring enum `Lifetime Mode`.
   - Thẩm định trực tiếp giá trị lifetime từ dataset của toàn bộ 10 hạt đảm bảo vượt thời lượng toàn bài test ($\text{Lifetime} > 2.5 \cdot dt$).
6. **Dịch chuyển Moving Component & Dung sai toán học định trước:**
   - Dịch chuyển tức thời $+100\text{ cm}$ sang $X = 300\text{ cm}$ qua `SetWorldLocation(..., ETeleportType::TeleportPhysics)`. Control component giữ nguyên ở $X = 200\text{ cm}$.
   - Bước mô phỏng ngắn (1 tick, $dt = 1/30\text{ s}$).
   - Dung sai quy hoạch cố định: $10^{-3}\text{ cm}$ ($0.01\text{ mm}$) cho vị trí, $10^{-4}\text{ s}$ cho tuổi hạt. Không nới lỏng dung sai theo giá trị quan sát.
7. **Vòng đời Dọn Dẹp Chuẩn (Native Teardown Lifecycle Protocol):**
   - Thực thi trên mọi nhánh thoát (kể cả khi test thất bại/thoát sớm):
     `Comp->DeactivateImmediate(); Comp->DestroyInstance(); TestFalse(TEXT("..."), Comp->GetSystemInstanceController().IsValid()); PreviewScene.RemoveComponent(Comp); World->Tick(LEVELTICK_All, 0.0f);`
   - Loại bỏ hoàn toàn lệnh gọi `CollectGarbage(RF_NoFlags)` trong bài test mới để tránh can thiệp GC toàn cục.
8. **Cổng kiểm soát Fail-Closed (Fail-Closed Reader Gates):**
   - Bắt buộc đủ 8 reader hợp lệ (`Position`, `Velocity`, `Age`, `Lifetime` cho cả Moving và Control) và số lượng hạt đúng bằng 10 trước khi truy xuất dữ liệu buffer.

---

## 2. Ghi Nhận Lịch Sử Khắc Phục (Round 1 Failure vs Round 2 Resolution)

- **Thất bại ở Round 1:** Cổng reader fail-closed phát hiện `PreVelReaderMoving.IsValid() == false` do fixture tinh gọn 4 module không chứa `AddVelocity` hay `SolveForcesAndVelocity`.
- **Phân biệt thực tế dữ liệu vs giả thuyết biên dịch:**
  - *Thực tế đo đạc (Fact):* Trong vòng 1, biến `Velocity` không tồn tại trong dataset layout (`FNiagaraDataSet`) của emitter.
  - *Nguyên tắc kiểm chứng:* Sự vắng mặt của biến `Velocity` **không đồng nghĩa** với việc chứng minh được hạt có vận tốc bằng không trong một fixture động lực học hoàn chỉnh.
  - *Giải pháp Round 2:* Thiết lập tường minh `AddVelocity` với `vec3(0,0,0)` cùng `SolveForcesAndVelocity` tạo điều kiện lưu trữ thuộc tính `Velocity` trong bộ nhớ native, đồng thời đo đạc trực tiếp $\lVert\vec{V}\rVert < 10^{-4}\text{ cm/s}$ trên cả 10 hạt.

---

## 3. Bảng Số Liệu Đo Đạc Thực Tế Trên 3 Chu Kỳ Asset (False $\to$ True $\to$ False)

| Thông Số / Đo Đạc | Phase 1: Baseline WorldSpace (`local_space=false`) | Phase 2: LocalSpace Active (`local_space=true`) | Phase 3: Restored WorldSpace (`local_space=false`) | Ngưỡng Cho Phép / Tiêu Chuẩn |
| :--- | :---: | :---: | :---: | :---: |
| **Số lượng hạt (Moving / Control)** | 10 / 10 | 10 / 10 | 10 / 10 | Strictly 10 (Zero Churn) |
| **Tuổi hạt trước dịch chuyển (Pre-Age)** | $[0.0333..0.0333]\text{ s}$ | $[0.0333..0.0333]\text{ s}$ | $[0.0333..0.0333]\text{ s}$ | $dt = 1/30\text{ s}$ |
| **Tuổi hạt sau dịch chuyển (Post-Age)** | $[0.0667..0.0667]\text{ s}$ | $[0.0667..0.0667]\text{ s}$ | $[0.0667..0.0667]\text{ s}$ | $2 \cdot dt = 2/30\text{ s}$ |
| **Sai số tiến tuổi ($\lvert\Delta\text{Age} - dt\rvert$)** | **$0.000000\text{ s}$** | **$0.000000\text{ s}$** | **$0.000000\text{ s}$** | $< 10^{-4}\text{ s}$ |
| **Lệch tuổi so với Control** | **$0.000000\text{ s}$** | **$0.000000\text{ s}$** | **$0.000000\text{ s}$** | $< 10^{-4}\text{ s}$ |
| **Vận tốc cực đại ($\lVert\vec{V}\rVert_{\max}$)** | **$0.000000\text{ cm/s}$** | **$0.000000\text{ cm/s}$** | **$0.000000\text{ cm/s}$** | $< 10^{-4}\text{ cm/s}$ |
| **Raw Buffer Moving X** | $[200.0000..200.0000]\text{ cm}$ | $[0.0000..0.0000]\text{ cm}$ | $[200.0000..200.0000]\text{ cm}$ | $200.0\text{ cm}$ (WS) / $0.0\text{ cm}$ (LS) |
| **Derived World Delta X (Moving vs Control)** | **$0.0000\text{ cm}$** | **$+100.0000\text{ cm}$** | **$0.0000\text{ cm}$** | $0.0\text{ cm}$ (WS) / $+100.0\text{ cm}$ (LS) |
| **Component-Local Relative X** | $-100.0000\text{ cm}$ | $0.0000\text{ cm}$ | $-100.0000\text{ cm}$ | $-100.0\text{ cm}$ (WS) / $0.0\text{ cm}$ (LS) |
| **Sai số vị trí cực đại ($\text{MaxPosTolErr}$)** | **$0.000000\text{ cm}$** | **$0.000000\text{ cm}$** | **$0.000000\text{ cm}$** | $< 10^{-3}\text{ cm}$ ($0.01\text{ mm}$) |

*Ghi chú: Toàn bộ tọa độ thế giới được tính toán tường minh (derived) từ raw buffer và component transform trong ô LWC Tile 0 (`SystemInstance->GetLWCTile() == (0,0,0)`).*

---

## 4. Bằng Chứng Thực Thi Automation Test Commandlet

Biên dịch UBT thành công (Log: `Saved/Logs/ForgeLocalSpaceClosureBuild2_20261007_20261007_092248.log`, ExitCode: 0, thời lượng 21.53s).  
Chạy trên `UnrealEditor-Cmd.exe` độc lập (`-d3d12 -RenderOffScreen /Engine/Maps/Entry -TestExit="Automation Test Queue Empty"`):

| Bài Kiểm Thử | Selector | Loại | Exit Code | State | Duration | Succeeded | Failed | Errors | Warnings |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **LocalSpaceResponse** | `VFXForge.Niagara.EmitterLocalSpaceResponse` | **Target** | `0` | **Success** | `3.30 s` | 1 | 0 | 0 | 0 |
| **LocalSpaceExecution** | `VFXForge.Niagara.EmitterLocalSpaceExecution` | Regression | `0` | **Success** | `2.39 s` | 1 | 0 | 0 | 0 |
| **LocalSpaceRefusal** | `VFXForge.Niagara.EmitterLocalSpaceRefusal` | Regression | `0` | **Success** | `0.007 s` | 1 | 0 | 0 | 2* |
| **NativeChainIntegration** | `VFXForge.Niagara.NativeChainIntegration` | Regression | `0` | **Success** | `3.35 s` | 1 | 0 | 0 | 0 |

*\*2 cảnh báo trong LocalSpaceRefusal là log UObject dự kiến khi truy vấn các asset không tồn tại (`LogUObjectGlobals: Failed to find object 'NiagaraSystem /Game/VFXForge/Tests/DoesNotExist.DoesNotExist'` và `DoesNotExistAlias`).*

### Tệp Báo Cáo JSON & Log:
- **LocalSpaceResponse:**
  - Báo cáo: [`Saved/Automation/Reports/LocalSpaceResponse_20261007_20261007_092317/index.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/Reports/LocalSpaceResponse_20261007_20261007_092317/index.json)
  - Log: [`Saved/Logs/LocalSpaceResponse_20261007_20261007_092317.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/LocalSpaceResponse_20261007_20261007_092317.log)
- **LocalSpaceExecution:**
  - Báo cáo: [`Saved/Automation/Reports/RegLocalSpaceExecution_20261007_20261007_092410/index.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/Reports/RegLocalSpaceExecution_20261007_20261007_092410/index.json)
  - Log: [`Saved/Logs/RegLocalSpaceExecution_20261007_20261007_092410.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/RegLocalSpaceExecution_20261007_20261007_092410.log)
- **LocalSpaceRefusal:**
  - Báo cáo: [`Saved/Automation/Reports/RegLocalSpaceRefusal_20261007_20261007_092458/index.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/Reports/RegLocalSpaceRefusal_20261007_20261007_092458/index.json)
  - Log: [`Saved/Logs/RegLocalSpaceRefusal_20261007_20261007_092458.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/RegLocalSpaceRefusal_20261007_20261007_092458.log)
- **NativeChainIntegration:**
  - Báo cáo: [`Saved/Automation/Reports/RegNativeChainIntegration_20261007_20261007_092543/index.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/Reports/RegNativeChainIntegration_20261007_20261007_092543/index.json)
  - Log: [`Saved/Logs/RegNativeChainIntegration_20261007_20261007_092543.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/RegNativeChainIntegration_20261007_20261007_092543.log)

---

## 5. Thẩm Định Bảo Toàn Asset (Post-Audit Hashes & Content Count)

Quá trình kiểm thử không thực hiện ghi hoặc làm thay đổi bất kỳ asset nào trong dự án:

| Asset / Tài Nguyên | Đường Dẫn | SHA-256 Hash Kỳ Vọng / Hiện Tại | Trạng Thái |
| :--- | :--- | :--- | :---: |
| `NS_Explosion.uasset` | `Content/NiagaraExamples/FX_Explosions/` | `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` | KHỚP 100% |
| `L_VFX.umap` | `Content/VFXTest/Maps/` | `FA8F087CE68FB817E397D082EA59E1F9EE25173EEAB438EAA6178F29CBD93B07` | KHỚP 100% (Baseline) |
| `NS_MagneticCore.uasset` | `Content/VFXTest/VFX/` | `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` | KHỚP 100% |
| `NS_RoundtripSystem.uasset` | `Saved/ForgePersistence/a1b2c3d4.../` | `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` | KHỚP 100% |
| `NS_RoundtripSystem.uasset` | `Saved/ForgePersistence/c3d4e5f6.../` | `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` | KHỚP 100% |
| **Tổng số tệp Content** | `Content/` | **4667 files** | KHÔNG ĐỔI |

---

## 6. Phạm Vi Bao Phủ Còn Lại (Remaining Coverage & Scope Boundaries)

- **GPU Simulation:** Bài test hiện tại chỉ kiểm chứng hạt CPU. Niagara GPU compute buffer sử dụng kiến trúc readback và transform riêng biệt; chưa khẳng định tính tương đương cho GPU emitters.
- **Raster / Render Bounds:** Chưa kiểm chứng sự biến đổi của Renderer Bounding Box trong viewport khi emitter chuyển đổi local space.
- **LWC Tile > 0:** Mọi đo đạc hiện nằm trọn trong ô LWC Tile 0 ($X = 200 \to 300\text{ cm}$). Các tọa độ cực lớn vượt ngưỡng LWC tile offset chưa được bao phủ trong fixture này.
- **Dynamic Hot-Swap:** Thử nghiệm chỉ bao phủ trường hợp khởi tạo component mới sau khi compile asset (fresh component per asset state), không khẳng định an toàn khi chuyển đổi cờ `bLocalSpace` trực tiếp trên component đang chạy trong runtime game.

---

## 7. Liên Kết Tài Liệu
- Snapshot trước sửa đổi Round 2: [`Saved/ForgeCoordination/LocalSpaceResponseFixtureRepair2_20261007/VFXForgeNiagaraNativeChainTests.cpp`](file:///D:/01_Work_Projects/ExampleProject/Saved/ForgeCoordination/LocalSpaceResponseFixtureRepair2_20261007/VFXForgeNiagaraNativeChainTests.cpp)
- Tài liệu kiểm chứng tác vụ writer: [`Plugins/VFXForge/Docs/NiagaraLocalSpaceVerification.md`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraLocalSpaceVerification.md)
- Báo cáo kiểm chứng giao tiếp HTTP Bridge & Negative Probes: [`Plugins/VFXForge/Docs/NiagaraLocalSpaceHttpVerification.md`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraLocalSpaceHttpVerification.md)

