> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Báo Cáo Tổng Hợp Bằng Chứng Đối Chiếu Kỹ Thuật (Evidence Summary)

> **Phiên bản engine đối chiếu:** Unreal Engine `5.8.3-58210709+++UE5+Release-5.8`  
> **Dự án thực tế:** `D:\01_Work_Projects\ExampleProject`  
> **Thư mục tài liệu:** `D:\01_Work_Projects\ExampleProject\Plugins\VFXForge\Docs\NiagaraResearch58\`  
> **Phương pháp kiểm chứng:** Kiểm định đa chiều giữa Quét mã nguồn C++/HLSL bản địa của UE 5.8 và Kiểm tra trực tiếp (Live Inspection) qua máy chủ MCP VFX Forge.

---

## 1. Dấu Vết Môi Trường & Phiên Bản Engine (Live Environment Fingerprint)

| Thông số | Giá trị thực nghiệm ghi nhận | Nguồn kiểm chứng |
| :--- | :--- | :--- |
| **Engine Version** | `5.8.3-58210709+++UE5+Release-5.8` | Cây thư mục nguồn `C:\Program Files\Epic Games\UE_5.8` / UProject Association |
| **Session MCP** | `active_connected` (PID 46968, Port 19090) | `ExampleProject:46968:http://127.0.0.1:19090/mcp` |
| **VFX Forge Toolset** | `Niagara` (Live session verified) | `vfxforge:describe_toolset` |
| **Đường dẫn cài đặt Engine** | `C:\Program Files\Epic Games\UE_5.8\Engine\` | `Test-Path = True` đối chiếu trực tiếp |
| **Plugin Niagara Path** | `Engine/Plugins/FX/Niagara/` | `Test-Path = True` đối chiếu trực tiếp |

---

## 2. Bảng Đối Chiếu Khẳng Định Kiến Trúc Với Mã Nguồn C++ (C++ Source Cross-Reference)

Mọi khẳng định về cơ chế vận hành trong bộ tài liệu này đều được đối chiếu với mã nguồn C++ gốc của Epic Games với vị trí file, class/struct và dòng cụ thể:

| Khẳng định kỹ thuật trong tài liệu | File C++ đối chiếu | Lớp / Struct / Hàm mấu chốt & Số dòng |
| :--- | :--- | :--- |
| **Hệ thống tọa độ thế giới lớn (LWC)** | `Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraTypes.h` | `struct FNiagaraPosition : public FVector3f` (Line 80), `TSimType = FVector3f`, `TLWCType = FVector`, `FNiagaraLWCTileShiftPositionsCS` (`NiagaraLWCHelper.usf`) |
| **Kiến trúc Stateless Emitters trong UE 5.8** | `Engine/Plugins/FX/Niagara/Source/Niagara/Internal/Stateless/NiagaraStatelessEmitter.h`<br>`Engine/Plugins/FX/Niagara/Source/Niagara/Private/Stateless/NiagaraStatelessComputeManager.cpp` | `class UNiagaraStatelessEmitter : public UNiagaraEmitterBase` (Line 32), `FNiagaraStatelessComputeManager::BuildParticleData_RenderThread` (Line 189), `FComputeShaderUtils::Dispatch`, cấp phát output buffer `FNiagaraDataBuffer` |
| **Sprite Renderer Class** | `Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraSpriteRendererProperties.h` | `class UNiagaraSpriteRendererProperties : public UNiagaraRendererProperties` (Line 110) |
| **Ribbon Renderer Class** | `Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraRibbonRendererProperties.h` | `class UNiagaraRibbonRendererProperties : public UNiagaraRendererProperties` (Line 193) |
| **Mesh Renderer Class** | `Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraMeshRendererProperties.h` | `class UNiagaraMeshRendererProperties : public UNiagaraRendererProperties` (Line 126) |
| **Light Renderer Class** | `Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraLightRendererProperties.h` | `class UNiagaraLightRendererProperties : public UNiagaraRendererProperties` (Line 16) |
| **Component Renderer Class** | `Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraComponentRendererProperties.h` | `class UNiagaraComponentRendererProperties : public UNiagaraRendererProperties` (Line 49) |
| **Geometry Cache Renderer Class** | `Engine/Plugins/Runtime/GeometryCache/Source/GeometryCache/Classes/NiagaraGeometryCacheRendererProperties.h` | `class UNiagaraGeometryCacheRendererProperties : public UNiagaraRendererProperties` (Line 55) |
| **Decal Renderer Class** | `Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraDecalRendererProperties.h` | `class UNiagaraDecalRendererProperties : public UNiagaraRendererProperties` (Line 19) |
| **Volume Renderer Class** | `Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraVolumeRendererProperties.h` | `class UNiagaraVolumeRendererProperties : public UNiagaraRendererProperties` (Line 34) |
| **Data Channel Read Interface** | `Engine/Plugins/FX/Niagara/Source/Niagara/Internal/DataInterface/NiagaraDataInterfaceDataChannelRead.h` | `class UNiagaraDataInterfaceDataChannelRead : public UNiagaraDataInterfaceRWBase` (Line 64) |
| **Data Channel Write Interface** | `Engine/Plugins/FX/Niagara/Source/Niagara/Internal/DataInterface/NiagaraDataInterfaceDataChannelWrite.h` | `class UNiagaraDataInterfaceDataChannelWrite : public UNiagaraDataInterface` (Line 102) |
| **Render Target 2D Interface** | `Engine/Plugins/FX/Niagara/Source/Niagara/Classes/NiagaraDataInterfaceRenderTarget2D.h` | `class UNiagaraDataInterfaceRenderTarget2D : public UNiagaraDataInterfaceRWBase` (Line 78) |
| **Công cụ gỡ lỗi Debug HUD** | `Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraDebugHud.cpp` | `FNiagaraDebugHUDSettingsData Settings;` (Line 87), các lệnh console `fx.Niagara.Debug.Hud` |

---

## 3. Bằng Chứng Dữ Liệu Kiểm Kê Thực Tế (Empirical Inventory Counts)

Toàn bộ số liệu trong bản kiểm kê `Inventory.json` được trích xuất tự động từ hệ thống file asset của UE 5.8:

```text
- Tổng số Modules bản địa:           283 files uasset (phân loại trong 27 nhóm thư mục)
- Tổng số Dynamic Inputs:            303 files uasset
- Tổng số Native Functions:          250 files uasset
- Tổng số Data Interface Headers:    52 files .h (chuyên biệt cho CPU & GPU bridge)
- Tổng số Renderer Classes:          8 classes (Sprite, Ribbon, Mesh, Light, Component, Decal, Volume, GeometryCache)
- Tổng số Execution Script Stages:   6 stages chính thức
- Tổng số Plugins FX liên kết:       11 plugins (Niagara, NiagaraFluids, NiagaraSimCaching, ChaosFlesh, v.v.)
```

---

## 4. Dấu Vết Bóc Tách Đồ Thị Live Graph (Asset Graph Inspection Evidence)

### 4.1. Trạng Thái Phiên Làm Việc Hoạt Động (Active Session Verified)
- **Session ID:** `ExampleProject:46968:http://127.0.0.1:19090/mcp`
- **Engine Version:** `5.8.3-58210709+++UE5+Release-5.8` (PID 46968, GameThread: true)
- **Dự án mục tiêu:** `D:/01_Work_Projects/ExampleProject/`

### 4.2. Bằng Chứng Thực Nghiệm Module `SolveForcesAndVelocity` (Raw Dump Verified)
Đã gọi công cụ `inspect_niagara_script_graph` trong toolset `Niagara` đọc trực tiếp uasset `/Niagara/Modules/Solvers/SolveForcesAndVelocity`:
- **Đường dẫn uasset:** `Engine/Plugins/FX/Niagara/Content/Modules/Solvers/SolveForcesAndVelocity.uasset`
- **File lưu trữ dữ liệu thô (Raw Evidence):** `Evidence/Raw/SolveForcesAndVelocity_RawDump.json`
- **Chỉ số kiểm toán kỹ thuật:**
  - `node_count`: 188 nodes (100% đối chiếu)
  - `returned_node_count`: 188 nodes
  - `returned_pin_total`: 660 pins
  - `custom_hlsl_node_count`: 0 nodes (100% native nodes)
  - `nodes_truncated`: **`false`** (Không bị cắt cụt dữ liệu)
  - `graph_fingerprint_md5`: `ed0033205f0ef052f49892bd2e319cae`
- **6 Nhánh Rẽ Biên Dịch Tĩnh (Static Switches):**
  1. `Limit Acceleration` (`2F6117C941838BDA34B6FF929293560E`): Điều khiển qua `Module.Acceleration Limit`.
  2. `Clamp Velocity` (`7FD4C9204772553AFA2313BC6F3937D8`): Điều khiển qua `Module.Speed Limit`.
  3. `Write to Presolve Properties` (`6FDF2CFD4C90E748B6FAAABE459D46D0`): Lưu vết `Position`, `Velocity`, `PhysicsForce` trước giải tích.
  4. `Rotational Solver Is Enabled` (`CE392D3949C07A769144E9B26947458C`): Kích hoạt giải tích xoay 6-DOF (`Particles.RotationalVelocityEnabled || Module.Manually Enable Rotational Solver`).
  5. `Write to Intrinsic Properties` (`0ADA7F8B43CBBDF1A639B4BEFBDD1B62`): Mặc định ghi thẳng vào thuộc tính hạt nội tại.
  6. Output Map Selector (`9CB747094DF243B769AB3EADA8231A5F`): Định tuyến parameter map ra ngoài.

### 4.3. Bằng Chứng Dữ Liệu 7 Scripts Phụ Thuộc Khép Kín Cây Phân Cấp (Raw Dependency Dumps)
Đã thực hiện dump đầy đủ toàn bộ đồ thị không bị cắt cụt (`nodes_truncated: false`) và lưu vào `Evidence/Raw/`:
1. `Evidence/Raw/DragVelocity_RawDump.json` (`/Niagara/Functions/Drag/DragVelocity.DragVelocity`): 15 nodes, 39 pins, 0 custom HLSL, `called_scripts: []`. Đã đối chiếu logic 100% từng node và chân cắm.
2. `Evidence/Raw/DirectionAndLengthSafe_RawDump.json` (`/Niagara/Functions/DirectionAndLengthSafe.DirectionAndLengthSafe`): 13 nodes, **36 pins**, 0 custom HLSL, `called_scripts: []`.
3. `Evidence/Raw/ApplyRotationVector_RawDump.json` (`/Niagara/Modules/Solvers/ApplyRotationVector.ApplyRotationVector`): 17 nodes, 47 pins, 0 custom HLSL. Gọi 3 script con cấp 2.
4. `Evidence/Raw/MultiplyVectorWithQuaternion_RawDump.json` (`/Niagara/Functions/Rotation/MultiplyVectorWithQuaternion.MultiplyVectorWithQuaternion`): **22 nodes**, **72 pins**, 0 custom HLSL, `called_scripts: []`.
5. `Evidence/Raw/CentimeterMeterConversion_RawDump.json` (`/Niagara/Functions/Math/CentimeterMeterConversion.CentimeterMeterConversion`): 4 nodes, **11 pins**, 0 custom HLSL, `called_scripts: []`.
6. `Evidence/Raw/AxisAngleToQuaternion_RawDump.json` (`/Niagara/Functions/Rotation/AxisAngleToQuaternion.AxisAngleToQuaternion`): 11 nodes, 31 pins, 0 custom HLSL, `called_scripts: []`.
7. `Evidence/Raw/MultiplyQuaternion_RawDump.json` (`/Niagara/Functions/Rotation/MultiplyQuaternion.MultiplyQuaternion`): 4 nodes, 8 pins, **1 custom HLSL node** (Port từ UE4 C++ Math: `float4 SIGN_MASK*`), `called_scripts: []`.

### 4.4. Bằng Chứng Thực Nghiệm Module `Collision` (Raw Dump Verified)
Đã dump đồ thị uasset `/Niagara/Modules/Collision/Collision` qua live MCP session:
- **Đường dẫn uasset:** `Engine/Plugins/FX/Niagara/Content/Modules/Collision/Collision.uasset`
- **File lưu trữ dữ liệu thô (Raw Evidence):** `Evidence/Raw/Collision_RawDump.json`
- **Chỉ số kiểm toán kỹ thuật:**
  - `node_count`: 461 nodes
  - `returned_pin_total`: 1878 pins
  - `custom_hlsl_node_count`: 0 nodes
  - `nodes_truncated`: **`false`**
  - `graph_fingerprint_md5`: `dd29f76b0fb1eeb7697efe87a7bfea0b`
  - `static_switches_count`: 30 switches
  - `called_scripts`: 12 subroutines
- **7 Nhánh Rẽ Biên Dịch Tĩnh Trọng Tâm:**
  1. `SimulationTarget` (`579CC1FE490970471410459443C78FC7`): Phân tách luồng CPU Sim vs GPU Compute Sim.
  2. `CPU Collision Type` (`076054FA484A20C64B6FBDA3E1A3EAC2`): Ray Tracing vs Analytical Planes.
  3. `GPU Collision Type` (`40767D524662197EE543E39A5BE7FED0`): GPU Scene Depth vs Global Distance Fields (GDF).
  4. `Control Roll On Collision` (`FC4F127D451BA39CF31AA0B722A44F0D`): Kích hoạt tính toán mômen xoay lăn tiếp tuyến khi va chạm.
  5. `Age Colliding Particles` (`84E57E1041EA9E3519310F9C10F65EAD`): Điều chỉnh tuổi thọ hạt khi phát sinh va chạm.
  6. `KillOnCollision` (`2F4AD0B2403427B9BA12B48115274531`): Tiêu hủy hạt ngay khi va chạm hợp lệ.
  7. `Kill Offscreen Particles` (`63102EC548B7E9D11FF082A8C6520E8F`): Loại bỏ hạt văng ra ngoài khung nhìn camera (Scene Depth).

- **Thứ Tự Ngăn Xếp Solver – Collision (Xác minh từ Asset Metadata & C++):**  
  Trích xuất từ trường `Description` trong `Collision.uasset`:
  > *"Important usage notes: This module must be placed immediately before a Solve Forces and Velocity module.*  
  > *Simulation stage usage: A Solve Forces and Velocity module should be placed at the end of particle update... A Solve Forces and Velocity module should be placed immediately after this module. That module's 'Write to Intrinsic Properties' Bool should be driven by [Transient]CollisionValid."*

  Thứ tự ngăn xếp thực tế: Trong ngăn xếp chuẩn, `Collision` đặt **ngay trước** `SolveForcesAndVelocity` để đọc ngoại lực `Transient.PhysicsForce`, tính toán quỹ đạo kiểm tra va chạm, áp dụng phản xạ/ma sát, và triệt tiêu lực về 0 khi va chạm trước khi Solver tích phân bước cuối.

#### 4.5. Khép Kín Đệ Quy Phân Hệ Collision (Dynamic Recursive Closure: missing = 0)
- **Thu thập 3 Leaf Utilities & Duyệt Đệ Quy Tự Động (BFS Traversal):**
  - Đã thu thập 3 leaf utilities: `SelectV4Channel` (5 nodes, 17 pins), `TransformBase` (41 nodes, 121 pins), và `GetRandomInfo` (23 nodes, 75 pins).
  - Thuật toán BFS tự động quét toàn bộ `called_scripts` từ root `/Niagara/Modules/Collision/Collision.Collision` và so sánh với danh mục raw dump hiện có sau từng lượt:
    - **Tổng số script độc nhất trong cây Collision:** Đúng **27 scripts** (1 root + 26 subroutines).
    - **Số script đã đối chiếu và lưu raw dump:** **27 / 27 scripts**.
    - **Số script còn thiếu (missing count):** **`0`** (**`missing == 0`**, hoàn tất 100% khép kín đệ quy).

#### 4.6. Bằng Chứng Thực Nghiệm Module `KillParticles` (Raw Dump & Recursive Closure Verified)
Đã dump đồ thị uasset `/Niagara/Modules/Update/Lifetime/KillParticles` qua live MCP session:
- **Đường dẫn uasset:** `Engine/Plugins/FX/Niagara/Content/Modules/Update/Lifetime/KillParticles.uasset`
- **File lưu trữ dữ liệu thô (Raw Evidence):** `Evidence/Raw/KillParticles_RawDump.json`
- **Chỉ số kiểm toán kỹ thuật:**
  - `node_count`: 6 nodes (100% đối chiếu)
  - `returned_pin_total`: 19 pins
  - `custom_hlsl_node_count`: 0 nodes
  - `nodes_truncated`: **`false`**
  - `graph_fingerprint_md5`: `c79a7382700de9f18cf069eafec0dd1f`
  - `static_switches_count`: 0 switches
  - `called_scripts`: 0 subroutines (`called_scripts: []`, khép kín đệ quy tự thân **`missing == 0`**)
- **Cơ Chế Cập Nhật Cờ `DataInstance.Alive` & Engine Type Default:**
  - MapGet `4BE40DD142F1EA9A2E6A5A96B7D11D42` đọc đồng thời hai tham số: `Module.Kill Particles` và `DataInstance.Alive`.
  - Node If `52426E9941F2F0D1E5505B86F87F6840` nhận `Condition` từ `Module.Kill Particles`, và chân `bool if False` nhận từ `DataInstance.Alive` (bảo lưu sự sống nếu không kích hoạt tiêu hủy).
  - Chân `bool if True` của Node If là **chân cắm để trống (unlinked, `default_value: ""`)**, bộ biên dịch HLSL sinh type default `false` (`NiagaraHlslTranslator.cpp:10626-10638`).
  - MapSet `AAF4A4F34C72C0DBD9B765B862231DF0` ghi đè giá trị `DataInstance.Alive` mới ra Parameter Map và chuyển sang Output Module `B70EDAEE475EAECA72637F85602F3DCC`.
  - **Phân định rõ ràng:** Đồ thị chỉ thực hiện phép gán có điều kiện `DataInstance.Alive = Alive_prev && !KillParticles`. Bản thân đồ thị không chứa logic giải phóng VRAM. Mọi suy đoán về việc bộ điều phối SIMD Stream Compaction của GPU/CPU dồn mảng hạt hay thu dọn bộ đệm sau đó là cơ chế thuộc tầng runtime C++ chưa được đo kiểm qua telemetry trực tiếp (`runtime_verified = 0`).

#### 4.8. Bằng Chứng Thực Nghiệm Module `InitializeParticle V2` (Raw Dump & Recursive Closure Verified)
Đã dump đồ thị uasset `/Niagara/Modules/Spawn/Initialization/V2/InitializeParticle` qua live MCP session:
- **Đường dẫn uasset:** `Engine/Plugins/FX/Niagara/Content/Modules/Spawn/Initialization/V2/InitializeParticle.uasset`
- **File lưu trữ dữ liệu thô (Raw Evidence):** `Evidence/Raw/InitializeParticle_RawDump.json`
- **Chỉ số kiểm toán kỹ thuật:**
  - `node_count`: 178 nodes (100% đối chiếu)
  - `returned_pin_total`: 742 pins
  - `custom_hlsl_node_count`: 0 nodes
  - `nodes_truncated`: **`false`**
  - `graph_fingerprint_md5`: `8ece12b0735cdecf559395abe8c66aba`
  - `static_switches_count`: 22 switches
  - `map_sets_count`: 30 MapSet nodes
  - `called_scripts`: 7 direct subroutines + 1 indirect subroutine (`TransformBase`), duyệt đệ quy BFS chứng minh khép kín hoàn toàn (**`missing == 0`**).
- **Kiến Trúc Đường Ống Tuần Tự (Sequential Pipeline):**
  - Parameter Map đi vào từ `InputMap` (`2B45B5F2...`), tuần tự qua 6 trạm thiết lập thuộc tính có điều kiện: Point Core (`Position`, `Mass`, `Lifetime`), Color (Direct, Range, HSV), Sprite (`SpriteSize` 5 modes, `SpriteRotation` 3 modes, `UVScale`), Mesh (`Scale` 5 modes, `MeshIndex` với modulo mesh count), Ribbon (`Width`, `Twist`, `Facing`, `Distance`), và `MaterialRandom`.
  - Kết thúc tại `Output Module` (`B70EDAEE...`).

#### 4.10. Bằng Chứng Thực Nghiệm Module `ShapeLocation V2` (Raw Dump & Recursive Closure Verified)
Đã dump đồ thị uasset `/Niagara/Modules/Spawn/Location/V2/ShapeLocation` qua live MCP session:
- **Đường dẫn uasset:** `Engine/Plugins/FX/Niagara/Content/Modules/Spawn/Location/V2/ShapeLocation.uasset`
- **File lưu trữ dữ liệu thô (Raw Evidence):** `Evidence/Raw/ShapeLocation_RawDump.json`
- **Chỉ số kiểm toán kỹ thuật:**
  - `node_count`: 776 nodes (100% đối chiếu)
  - `returned_pin_total`: 3056 pins
  - `custom_hlsl_node_count`: 0 nodes
  - `nodes_truncated`: **`false`** (Dump hoàn chỉnh với `max_nodes: 2000`)
  - `graph_fingerprint_md5`: `4da0cde7734dbb18c9dadf352e19fe3d`
  - `static_switches_count`: 40+ static switches (điều khiển 6 hình khối cơ bản: Sphere, Cylinder, Box/Plane, Torus, Ring/Disc, Cone)
  - `map_sets_count`: 60 MapSet nodes
  - `called_scripts`: 18 direct subroutines + 5 indirect subroutines (`IsolateLongestVectorComponent`, `InvertQuaternion`, `MakeQuaternionFrom3BasisVectors`, `XYZRotationToQuaternion`, `MatrixToQuaternion`), duyệt đệ quy BFS chứng minh khép kín hoàn toàn (**`missing == 0`**).
- **Kiến Trúc Rẽ Nhánh Hình Khối (Shape Primitives Architecture):**
  - Parameter Map đi vào từ `InputMap` (`2B45B5F2...`), chia luồng song song tính toán 6 hình khối qua các Static Switch `Shape Primitive` (`EA6A5C00...`, `07CD9280...`, `9B2D6DFD...`, `6D09EC2D...`).
  - Hỗ trợ các chế độ chuyên sâu: Lấy mẫu bề mặt/thể tích (`Surface Only` `3A49537F...`), biên dạng xoay (`Enable Lathe Profile` `A3234A9A...`), đường xoắn nút tham số (`TorusKnot` `202A789D...` với vector Frenet), hình học lục giác đều (`Hexagon` `4C1D78CA...`), nón cầu vs nêm cầu (`Cone Mode` `1C33DAD6...`), và cân bằng diện tích nắp trụ (`EndcapLateralRatio`).
  - Cam kết vào `StackContext.Position` và `StackContext.Module.ShapePosition` qua MapSet `A18A413C...` và đưa Parameter Map thẳng vào Pin `OutputMap` của `Output Module` `B70EDAEE...` qua Switch `6D09EC2D...`.

#### 4.11. Bằng Chứng Thực Nghiệm Module `SpawnBurst_Instantaneous` (Raw Dump & Recursive Closure Verified)
Đã dump đồ thị uasset `/Niagara/Modules/Emitter/SpawnBurst_Instantaneous` qua live MCP session:
- **Đường dẫn uasset:** `Engine/Plugins/FX/Niagara/Content/Modules/Emitter/SpawnBurst_Instantaneous.uasset`
- **File lưu trữ dữ liệu thô (Raw Evidence):** `Evidence/Raw/SpawnBurst_Instantaneous_RawDump.json`
- **Chỉ số kiểm toán kỹ thuật:**
  - `node_count`: 37 nodes (100% đối chiếu)
  - `returned_pin_total`: 143 pins
  - `custom_hlsl_node_count`: 0 nodes
  - `nodes_truncated`: **`false`**
  - `graph_fingerprint_md5`: `c3960f5d92b8db2172881964a0262ce5`
  - `static_switches_count`: 2 switches (`Use Spawn Probability` `B3740DE4...`, `UseLoopCountLimit` `419F0E17...`)
  - `map_sets_count`: 2 MapSet nodes
  - `called_scripts`: 1 direct subroutine (`CalculateRandomRangeFloat`), duyệt đệ quy BFS chứng minh khép kín hoàn toàn (**`missing == 0`**).
- **Kiến Trúc Cửa Sổ Thời Gian (Time Window Test):**
  - Parameter Map đi vào từ `InputMap` (`2B45B5F2...`), đọc `Emitter.Age` và `Engine.DeltaTime`.
  - Tính cửa sổ thời gian qua chuỗi toán tử `Age - dt` (`EEEBEB1C...`), `SpawnTime - Age_prev` (`EE9BB749...`), và `SpawnTime - Age` (`C85EC1F3...`).
  - Kiểm tra điều kiện nổ hạt: $\text{Age} - \Delta t \le \text{SpawnTime} < \text{Age}$ qua `GreaterThanOrEqual` (`1172BBFA...`), `LessThan` (`0C4E6E69...`), kết hợp qua Logic AND (`C921DC2B...`).
  - Đóng gói cấu trúc `FNiagaraSpawnInfo` qua node Convert `Make Spawn Info` (`95417554...`) với `Interval Dt` để trống (unlinked, default 0.0) và `Interp Start Dt` nhận từ `SpawnStartDT`.
  - Cam kết `Emitter.Module.SpawnBurst` và `Output.Module.HasSpawnedThisFrame` qua MapSet `AAF4A4F3...` dẫn đến Output Module `B70EDAEE...:OutputMap`.

#### 4.12. Bằng Chứng Thực Nghiệm Module `SpawnRate` (Raw Dump & Recursive Closure Verified)
Đã dump đồ thị uasset `/Niagara/Modules/Emitter/SpawnRate` qua live MCP session:
- **Đường dẫn uasset:** `Engine/Plugins/FX/Niagara/Content/Modules/Emitter/SpawnRate.uasset`
- **File lưu trữ dữ liệu thô (Raw Evidence):** `Evidence/Raw/SpawnRate_RawDump.json`
- **Chỉ số kiểm toán kỹ thuật:**
  - `node_count`: 29 nodes (100% đối chiếu)
  - `returned_pin_total`: 119 pins
  - `custom_hlsl_node_count`: 0 nodes
  - `nodes_truncated`: **`false`**
  - `graph_fingerprint_md5`: `0aad4cfd19d13d590288410caba3e7d4`
  - `static_switches_count`: 1 switch (`Use Spawn Probability` `0F63CBA8...`)
  - `map_sets_count`: 2 MapSet nodes
  - `called_scripts`: 1 direct subroutine (`RandomRangeFloat`), duyệt đệ quy BFS chứng minh khép kín hoàn toàn (**`missing == 0`**).
- **Kiến Trúc Tích Phân & Bảo Lưu Phần Dư (Rate Integration & Remainder Carryover):**
  - Parameter Map đi vào từ `InputMap` (`2B45B5F2...`), tính `Scaled Spawn Rate` qua `Multiply` `D714375F...` (nhân với `ScalabilityScale` và `EmitterScale`).
  - Tính khoảng thời gian giữa các hạt $\text{IntervalDT} = 1.0 / \text{ScaledRate}$ qua `Reciprocal` `9B35095F...`.
  - Tính thời điểm nội suy hạt đầu tiên $\text{InterpStartDT} = \text{IntervalDT} \cdot (1.0 - \text{SpawnRemainder})$ qua `One Minus` `E58268E4...` và `Multiply` `444076C5...`.
  - Tích phân số lượng hạt $\text{Total} = \text{Rate} \cdot \Delta t + \text{Remainder}$ qua `MultiplyAdd` `0C7683B3...`.
  - Tách phần nguyên sinh hạt qua `Floor` `B34CC12D...` ($\lfloor \text{Total} \rfloor$), và tính phần dư thập phân qua `Subtract` `939959A4...` ($\text{Total} - \lfloor \text{Total} \rfloor$) lưu vào `Emitter.Module.SpawnRemainder` để chuyển tiếp sang frame kế tiếp.
  - Đóng gói `Make Spawn Info` (`8F9A7835...`), cam kết `Emitter.Module.SpawnOutputInfo` và `Output.Module.HasSpawnedThisFrame` qua MapSet `AAF4A4F3...` dẫn đến Output Module `B70EDAEE...:OutputMap`.

#### 4.13. Bằng Chứng Thực Nghiệm Module `GravityForce` (Raw Dump & Recursive Closure Verified)
Đã dump đồ thị uasset `/Niagara/Modules/Update/Forces/GravityForce` qua live MCP session:
- **Đường dẫn uasset:** `Engine/Plugins/FX/Niagara/Content/Modules/Update/Forces/GravityForce.uasset`
- **File lưu trữ dữ liệu thô (Raw Evidence):** `Evidence/Raw/GravityForce_RawDump.json`
- **Chỉ số kiểm toán kỹ thuật:**
  - `node_count`: 13 nodes (100% đối chiếu)
  - `returned_pin_total`: 50 pins
  - `custom_hlsl_node_count`: 0 nodes
  - `nodes_truncated`: **`false`**
  - `graph_fingerprint_md5`: `84aed70253070446ea209a2c2e9849f4`
  - `static_switches_count`: 4 switches (điều khiển không gian vector: `15835DB8...`, `623660BE...`, `AB5C8880...`, `03DAFB0F...`)
  - `map_sets_count`: 1 MapSet node (`AAF4A4F3...`)
  - `called_scripts`: 1 direct subroutine (`TransformVector`) $\to$ 1 indirect subroutine (`TransformBase`), duyệt đệ quy BFS chứng minh khép kín hoàn toàn (**`missing == 0`**).
- **Cơ Chế Chuyển Hóa Lực, Đơn Vị Vật Lý & Vai Trò Khối Lượng:**
  - MapGet `B47EA575...` đọc đồng thời hai tham số: `Module.Gravity` (literal default `'0.000,0.000,-980.000000'` cm/s²) và `Particles.Mass` (literal default `'1.000000'` kg).
  - Toán tử Multiply `7485DA0A...` nhân khối lượng hạt: $m \cdot \vec{g}$.
  - **Phân định đơn vị vật lý & công thức thực tế:** Do `Gravity` dùng $\text{cm/s}^2$ và `Mass` dùng $\text{kg}$, đại lượng $m \cdot \vec{g}$ mang đơn vị $\text{kg} \cdot \text{cm/s}^2$ ($= 10^{-2}\text{ N}$), không phải đơn vị Newton SI khi chưa có hệ số chuyển đổi $0.01$. Tại Solver cuối stack, gia tốc thực tế là $\vec{a}_{\text{gravity}} = \frac{m \cdot \vec{g}}{\max(m, 10^{-6})}$. Phân tích đại số trên đồ thị tĩnh (không suy rộng kết luận vật lý cho Mass âm): với $m \ge \epsilon = 10^{-6}\text{ kg}$ thì $\vec{a}_{\text{gravity}} = \vec{g}$; với $0 < m < \epsilon$ thì $\vec{a}_{\text{gravity}} = \left(\frac{m}{\epsilon}\right)\vec{g}$, không bằng $0$; với $m = 0$ thì $\vec{a}_{\text{gravity}} = \vec{0}$.
  - Cây Static Switch không gian tọa độ (`03DAFB0F...` phối hợp `623660BE...`, `AB5C8880...`, `15835DB8...`) định tuyến: nếu không gian khác Simulation Space thì biến đổi qua `NF Transform Vector` `21A1B375...` (Destination Space 'Simulation', Apply Scale 'false' đều là các chân unlinked literal defaults).
  - MapGet `1844B32A...` đọc lực tích lũy thượng nguồn `Transient.PhysicsForce` (default unlinked vector `'0,0,0'`).
  - Toán tử Add `46744E8C...` cộng dồn lực $\vec{F}_{\text{accum}} + \vec{F}_{\text{grav}}$.
  - MapSet `AAF4A4F3...` cam kết ghi `Transient.PhysicsForce` và chuyển tiếp sang Output Module `B70EDAEE...:OutputMap`.
  - **Phân định rõ ràng & thứ tự ngăn xếp:** Asset Script Usage là `Module` (`ENiagaraScriptUsage::Module`), được thiết kế đặt tại stage `Particle Update`. `GravityForce` KHÔNG cộng trực tiếp vào `Particles.Velocity` và KHÔNG ghi gia tốc vào hạt. Nếu đặt sau `SolveForcesAndVelocity`, trong cùng tick đó Solver đã tích phân và reset xong trước khi `GravityForce` cộng lực; việc lực có được bảo lưu sang tick sau hay không phụ thuộc vào vòng đời bộ đệm `Transient` giữa các frame ở runtime C++ (đồ thị tĩnh không chứng minh việc bảo lưu này).

#### 4.14. Bằng Chứng Thực Nghiệm Module `Drag` (20 Nodes, 60 Pins)
- **Object Path:** `/Niagara/Modules/Update/Forces/Drag.Drag`
- **Đường dẫn uasset:** `Engine/Plugins/FX/Niagara/Content/Modules/Update/Forces/Drag.uasset`
- **File lưu trữ dữ liệu thô (Raw Evidence):** `Evidence/Raw/Drag_RawDump.json`
- **Chỉ số kiểm toán kỹ thuật:**
  - `node_count`: 20 nodes (100% đối chiếu)
  - `returned_pin_total`: 60 pins
  - `custom_hlsl_node_count`: 0 nodes
  - `nodes_truncated`: **`false`**
  - `graph_fingerprint_md5`: `552b695d1367b922c787007e0b05eafb`
  - `static_switches_count`: 2 switches (`2CB7B95E...` Linear Drag, `D6FC1819...` Rotational Drag)
  - `map_sets_count`: 3 MapSet nodes (`AAF4A4F3...` Transient.PhysicsDrag, `E7E88162...` Transient.PhysicsRotationalDrag, `8B8972B0...` Transient.DragIgnoreMass)
  - `called_scripts`: 0 direct subroutines (tự thân khép kín 100%, **`missing == 0`**).
- **Cơ Chế Tích Lũy Hệ Số Lực Cản (Coefficient Accumulator) & Phân Định Với Solver:**
  - **Module `Drag` KHÔNG tự tính lực cản hay trừ vận tốc:** Đồ thị `Drag` không đọc `Particles.Velocity`, không đọc `Engine.DeltaTime`, không chia khối lượng, không trừ vận tốc và không sinh vector lực $\vec{F} = -C_d \vec{v}$. Chức năng duy nhất là tích lũy hệ số cản vào namespace `Transient`.
  - **Tích lũy Linear Drag:** MapGet `B47EA575...` đọc `Module.Drag` (literal default `'1.000000'`) và `Transient.PhysicsDrag` (literal default `'0.000000'`). Toán tử Add `6CDE3891...` cộng dồn $\text{PhysicsDrag}_{\text{accum}} = \text{PhysicsDrag}_{\text{prev}} + \text{Module.Drag}$. Static Switch `2CB7B95E...` rẽ nhánh (True: cộng dồn, False: giữ nguyên). MapSet `AAF4A4F3...` cam kết ghi `Transient.PhysicsDrag`.
  - **Tích lũy Rotational Drag:** MapGet `133AD5C7...` đọc `Module.Rotational Drag` (literal default `'1.000000'`). Toán tử Multiply `BD77F84C...` nhân khuếch đại $\times 100.0$ (theo Epic comment: *"Amplify this value to match the parameterization of linear drag"*). Toán tử Add `DE65D050...` cộng dồn với `Transient.PhysicsRotationalDrag` (literal default `'0.000000'`). Static Switch `D6FC1819...` rẽ nhánh. Toán tử Multiply `30203C1E...` nhân với hệ số hằng số quan sát được `0.010000` (ngoài comment *"cm"*, ý nghĩa đơn vị chưa được chứng minh do thiếu nguồn xác thực). Kết quả đại số của switch `D6FC1819`: nhánh True cho $D_{\text{out}} = D_{\text{module}} + 0.01 \cdot D_{\text{prev}}$, nhánh False cho $D_{\text{out}} = 0.01 \cdot D_{\text{prev}}$ (nhánh False chỉ giữ $D_{\text{prev}}$ trước phép nhân, không bảo toàn giá trị $D_{\text{prev}}$ ban đầu; đồ thị chỉ phản ánh cấu trúc nối dây thực tế, không suy đoán chủ ý thiết kế hay bug đã xác nhận khi chưa có bằng chứng). MapSet `E7E88162...` cam kết ghi `Transient.PhysicsRotationalDrag`.
  - **Điều khiển Ignore Mass:** MapGet `3B438B7D...` đọc `Module.Ignore Mass` (literal default `'true'`). MapSet `8B8972B0...` cam kết ghi `Transient.DragIgnoreMass` và chuyển tiếp sang Output Module `B70EDAEE...:OutputMap`.
  - **Phân rã vận tốc thực tế tại Solver:** Các hệ số cản được chuyển giao cho `SolveForcesAndVelocity` $\to$ subroutine `DragVelocity`: kẹp $\max(\text{Drag}, 0.0)$, phân nhánh theo `IgnoreMass` (nếu false: $\text{EffectiveDrag} = \text{Drag} / \max(m, 10^{-6})$), và phân rã sai khác vận tốc theo công thức Euler ẩn $\vec{V}_{\text{new}} = \frac{\vec{V} - \vec{V}_{\text{advection}}}{1.0 + \text{EffectiveDrag} \cdot \Delta t} + \vec{V}_{\text{advection}}$. Với $\vec{V}_{\text{advection}}$ cố định và $\text{EffectiveDrag} > 0$, $\vec{V} \to \vec{V}_{\text{advection}}$ (chỉ về $\vec{0}$ nếu $\vec{V}_{\text{advection}} = \vec{0}$). Giới hạn kết luận ổn định vào riêng bước damping tuyến tính với dữ liệu đầu vào hữu hạn, $\text{EffectiveDrag} \ge 0, \Delta t \ge 0$; không suy rộng thành toàn bộ simulation "không bao giờ nổ số học". Cuối frame Solver reset `Transient.PhysicsDrag = 0.0`.

#### 4.15. Bằng Chứng Thực Nghiệm Module `AddVelocity` (65 Nodes, 314 Pins)
- **Object Path:** `/Niagara/Modules/Spawn/Velocity/AddVelocity.AddVelocity`
- **Đường dẫn uasset:** `Engine/Plugins/FX/Niagara/Content/Modules/Spawn/Velocity/AddVelocity.uasset`
- **File lưu trữ dữ liệu thô (Raw Evidence):** `Evidence/Raw/AddVelocity_RawDump.json`
- **Chỉ số kiểm toán kỹ thuật:**
  - `node_count`: 65 nodes (100% đối chiếu)
  - `returned_pin_total`: 314 pins
  - `custom_hlsl_node_count`: 0 nodes
  - `nodes_truncated`: **`false`**
  - `pins_truncated`: **`false`**
  - `graph_fingerprint_md5`: `f63693455971ad60e61c0dd5b9e6fd0c`
  - `static_switches_count`: 2 switches (`976D1DDF...` pre-rotation multiplexer, `CBE89101...` post-rotation multiplexer)
  - `map_sets_count`: 6 MapSet nodes (`80F1DCF7...` Particles.Velocity, `A0DB3D34...` Linear TransformedVector, `05EFA7DC...` In Cone TransformedVector & Output.ConeAxis, `ABB4182E...` From Point TransformedVector, `61459B46...` Rotated TransformedVector, `0F127DB2...` LocalSpace TransformedVector)
  - `called_scripts`: 8 direct subroutines, duyệt đệ quy khép kín 20 subroutines phụ thuộc (trong đó có 3 subroutine mới: `CalculateRandomUnitVector`, `DistanceBasedFalloff`, `NormalizeDistanceRange`), **`missing == 0`**.
- **Cơ Chế Kỹ Thuật & Phân Phối Vận Tốc Tích Lũy:**
  - **Tính chất cộng dồn (Additive):** Toán tử Add `43503C5A...` cộng trực tiếp `Local.Module.TransformedVector` vào `Particles.Velocity` hiện hữu, bảo lưu trọn vẹn vận tốc upstream.
  - **Đơn vị & Độc lập bước thời gian:** Đơn vị $\text{cm/s}$, hoàn toàn không đọc `Engine.DeltaTime` (đây là xung vận tốc tức thời, không phải tích phân gia tốc) và không đọc `Particles.Mass`.
  - **Kiến trúc Dual Static Switch:** Switch 1 `976D1DDF...` gom nhánh `Linear` và `In Cone` đưa qua hàm xoay `Transform Stack Rotation 86E076D6`. Switch 2 `CBE89101...` gom vector đã xoay với nhánh ly tâm `From Point` (nhánh `From Point` đi tắt không qua xoay vì vector hướng tâm đã được tính trực tiếp từ vị trí hạt và tâm phát xạ trong Simulation Space).
  - **Fallback Vector chống chia cho 0:** Khi khoảng cách hạt tới tâm $d = 0$ trong chế độ `From Point`, Function Call `Calculate Random Unit Vector 0CF57344` cấp vector 3D ngẫu nhiên làm `Fallback Vector` vào `Distance Based Falloff FF2DFEE8`, loại bỏ triệt để lỗi chia cho 0 (`NaN`).

#### 4.16. Bằng Chứng Thực Nghiệm Module `CurlNoiseForce V2` (133 Nodes, 488 Pins)
- **Object Path:** `/Niagara/Modules/Update/Forces/V2/CurlNoiseForce.CurlNoiseForce`
- **Đường dẫn uasset:** `Engine/Plugins/FX/Niagara/Content/Modules/Update/Forces/V2/CurlNoiseForce.uasset`
- **File lưu trữ dữ liệu thô (Raw Evidence):** `Evidence/Raw/CurlNoiseForce_RawDump.json`
- **Chỉ số kiểm toán kỹ thuật:**
  - `node_count`: 133 nodes (100% đối chiếu)
  - `returned_pin_total`: 488 pins
  - `custom_hlsl_node_count`: 0 nodes
  - `nodes_truncated`: **`false`**
  - `pins_truncated`: **`false`**
  - `graph_fingerprint_md5`: `46e6faba627999dd9e5caeddd2131af9`
  - `static_switches_count`: 12 switches (Noise Quality `77826B2A...`, Mask Curl Noise `2AC197D5...`, Write to Intrinsic Parameters `BF48A876...`, Pan Noise `73FA9C69...`, Bias Noise `7E1BE113...`, Coordinate Space `6EFD74F1...`, Scale By Engine Owner `387C5AFB...`, v.v.)
  - `map_sets_count`: 10 MapSet nodes
  - `called_scripts`: 5 direct subroutines (`DirectionAndLengthSafe`, `PositionToVector`, `TransformPosition`, `TransformVector`, `ConeMask`), duyệt đệ quy khép kín 10 scripts trong cây closure (bổ sung 2 subroutine mới: `ConeMask` [33 nodes], `FindAngleBetweenVectors` [6 nodes]), **`missing == 0`**.
- **Cơ Chế Kỹ Thuật, Bản Chất Toán Học & Phân Kỳ Không Gian:**
  - **4 Chế Độ Chất Lượng Noise Quality:** Chế độ `Evaluated (Ultra)` gọi Data Interface `NiagaraDataInterfaceCurlNoise` hàm `SampleNoiseField` đánh giá giải tích ma trận đạo hàm Jacobi $J = \text{JacobianSimplex\_ALU}(\vec{x} + \vec{O})$ và trích xuất $\text{curl} = (J_{12}-J_{21}, J_{20}-J_{02}, J_{01}-J_{10})$. Ba chế độ `Baked` (`Low` $16^3$, `Medium` $32^3$, `High` $64^3$) tra cứu texture 3D rời rạc `TilingCurl` thông qua `NiagaraDataInterfaceVectorField` với tỷ lệ lưới nhân `125.000000` (Op Multiply `6A8294BD...`).
  - **Phân định tính chất Divergence-Free & Chuyển động hạt:** Trường curl lý thuyết là solenoidal $\nabla \cdot (\nabla \times \vec{\Psi}) \equiv 0$. Tuy nhiên trong đồ thị Niagara UE 5.8:
    1. Op Clamp `263DD74D...` kẹp phi tuyến tính độ dài $\le 1.0$ làm biến dạng gradient không gian tại các vùng $\lVert \vec{v} \rVert > 1.0$, có thể tạo ra divergence cục bộ.
    2. Mặt nạ nón `ConeMask` nhân theo không gian tạo ra gradient $\nabla f \neq 0$, có thể sinh ra phân kỳ cục bộ $\nabla \cdot (f\vec{v}) = \nabla f \cdot \vec{v}$ tại vùng biên chuyển tiếp nón (không bảo đảm luôn khác 0 trên toàn miền).
    3. Vector độ lệch `Bias Noise Field`: bias hằng số $\vec{B}$ có $\nabla \cdot \vec{B} \equiv 0$, do đó không tự phá vỡ tính solenoidal của trường lực.
    4. Sai số nội suy tam tuyến và lưới rời rạc trong các chế độ Baked sinh ra sai số phân kỳ số học.
    5. Phân biệt trường lực curl divergence-free với chuyển động hạt: trường lực không tự bảo đảm mật độ hạt được bảo toàn vì hạt có khối lượng, quán tính và chịu các lực/vận tốc khác.
  - **Chuỗi Biến Đổi Tọa Độ Lấy Mẫu & Tần Số:** Tần số không gian không nhân $0.001$ mà được chia qua Op Divide `CD40DE3F...` với chân B là unlinked literal default `'1000.000000'` ($\vec{x} = \vec{P} / 1000.0$).
  - **Quan Hệ Với Solver & Thứ Tự Ngăn Xếp:** Lực xoáy $\vec{F}_{\text{curl}}$ được nhân với `Noise Strength` và `Falloff`, sau đó qua Static Switch `BF48A876...` (Write to Intrinsic Parameters): nếu True, cộng dồn vào `Transient.PhysicsForce` qua Op Add `0EA35C81...` và ghi `Output.Module.CurlNoiseForce` qua MapSet `C4AD71C0...`; nếu False, chỉ ghi `Output.Module.CurlNoiseForce` qua MapSet `240D5749...`. Đồ thị không nhân `DeltaTime` và không chia `Mass`; Solver `SolveForcesAndVelocity` chịu trách nhiệm chia $\max(m, 10^{-6})$ và tích phân gia tốc sang vận tốc. Nếu đặt sau Solver trong cùng tick, Solver đã thực thi sẽ không tích phân lực thêm phía sau trong lượt đó; hành vi ở lượt kế tiếp phụ thuộc vào vòng đời của biến `Transient` trong C++ runtime và cần kiểm chứng runtime/telemetry thực tế.

### 4.17. Bằng Chứng Thực Nghiệm Module `ScaleColor` (Raw Dump Verified)
Đã dump đồ thị uasset `/Niagara/Modules/Update/Color/ScaleColor` qua live MCP session:
- **Đường dẫn uasset:** `Engine/Plugins/FX/Niagara/Content/Modules/Update/Color/ScaleColor.uasset`
- **File lưu trữ dữ liệu thô (Raw Evidence):** `Evidence/Raw/ScaleColor_RawDump.json`
- **Chỉ số kiểm toán kỹ thuật:**
  - `node_count`: 48 nodes (100% đối chiếu)
  - `returned_node_count`: 48 nodes
  - `returned_pin_total`: 170 pins
  - `custom_hlsl_node_count`: 0 nodes (100% native nodes)
  - `nodes_truncated`: **`false`**
  - `pins_truncated`: **`false`**
  - `graph_fingerprint_md5`: `5413688656d08f549f8eca97213d57d1`
  - `static_switches_count`: 5 switches (`Scale Mode 2DE5F5B9`, `ScaleRGB 4971F7FE`, `ScaleA 667275E0`, `ScaleRGBA EC9D4334`, `Script.Context 4DB36F1C`)
  - `called_scripts`: `[]` (missing == 0, native function call `Sample Color Curve 5A316010` gọi trực tiếp `NiagaraDataInterfaceColorCurve`).
- **Cơ Chế Kỹ Thuật, Bản Chất Toán Học & Sự Phân Định Render:**
  - **Cơ chế Base Color Fallback & Tích lũy qua Frame:** Cả 4 mode đều đọc `Module.Color Value To Scale` với default fallback là MapGet `Particles.Initial.Color` (literal default `1,1,1,1`). Đồ thị không đọc đè `Particles.Color` để tránh hiện tượng nhân lũy thừa cấp số nhân qua từng tick ($Color \times Scale^N$). Biến tạm `Transient.ParticleColorScaleFactor` (default `1,1,1,1`) tích lũy hệ số scale qua từng module trong cùng frame tick trước khi nhân với màu gốc ban đầu.
  - **4 Nhánh Rẽ của Static Switch `Scale Mode` (`2DE5F5B9`):**
    1. `Mode 0 (Separate RGB and Alpha)`: Switch `ScaleRGB 4971F7FE` và Switch `ScaleA 667275E0` điều khiển riêng RGB và Alpha, Convert `D468CDCE` ghép lại thành LinearColor, nhân với `Transient.ParticleColorScaleFactor` qua Op Multiply `DDD1CEEE`, rồi nhân với `Module.Color Value To Scale` qua Op Multiply `9AA78F5E`, cam kết vào MapSet `AAF4A4F3`.
    2. `Mode 1 (Scale RGBA Together)`: Vector 4 chiều `Module.Scale RGBA` nhân với scale factor qua Op Multiply `8C6D4A75`, nhân màu cơ sở qua Op Multiply `D0331CF1`, phân nhánh qua Static Switch `ScaleRGBA EC9D4334` (False nhánh reroute passthrough), cam kết vào MapSet `CA6330DA`.
    3. `Mode 2 (Linear Color Curve)`: Lấy mẫu Color Curve qua Function Call `Sample Color Curve 5A316010` tại chỉ số `Module.Curve Index` (được Static Switch `Script.Context 4DB36F1C` cấp fallback từ `NormalizedAge` của System, Emitter, hoặc Particle). Op Multiply `B104254A` nhân scale factor, Op Multiply `E7483FF5` tính màu hạt, cam kết vào MapSet `FD503E0C`.
    4. `Mode 3 (Linear Color)`: Đọc `Module.Color Scale`, nhân scale factor qua Op Multiply `834A60F0`, tính màu hạt qua Op Multiply `DD2EEB5E`, cam kết vào MapSet `5BEB2726`.
  - **Tính Chất Toán Học:** Toàn bộ 48 node **hoàn toàn không có node Clamp hoặc Saturate nào** (`Clamp/Saturate count = 0`). Các giá trị HDR ($RGB > 1.0$) và giá trị âm được bảo toàn qua phép nhân float IEEE 754.
  - **Phân Định Render:** `Particles.Color` thuần túy là vector số học 4 chiều trên buffer. Hiển thị thị giác thực tế phụ thuộc hoàn toàn vào Material Blend Mode (`Translucent`, `Additive`, `Masked`), Shading Model (`Unlit`, `Default Lit`), và Post Process Tonemapping / Bloom.

#### 4.18. Bằng Chứng Thực Nghiệm Module `ParticleState` (74 Nodes, 249 Pins)
- **Object Path:** `/Niagara/Modules/Update/Lifetime/ParticleState`
- **Đường dẫn uasset:** `Engine/Plugins/FX/Niagara/Content/Modules/Update/Lifetime/ParticleState.uasset`
- **File lưu trữ dữ liệu thô (Raw Evidence):** `Evidence/Raw/ParticleState_RawDump.json`
- **Chỉ số kiểm toán kỹ thuật:**
  - `node_count`: 74 nodes (100% đối chiếu)
  - `returned_node_count`: 74 nodes
  - `returned_pin_total`: 249 pins
  - `custom_hlsl_node_count`: 0 nodes (100% native nodes)
  - `nodes_truncated`: **`false`**
  - `pins_truncated`: **`false`**
  - `graph_fingerprint_md5`: `900461794374ff35e478b41526894252`
  - `static_switches_count`: 1 switch (`3367D99E4A5B389B3A9AF2807EAF8245` Kill Particles When Lifetime Has Elapsed)
  - `map_sets_count`: 5 MapSet nodes (`7E54F741`, `052DF361`, `5B2C22A5`, `5E62AF74`, `AAF4A4F3`)
  - `called_scripts`: `["/Niagara/Functions/Math/SaturateFloat.SaturateFloat"]` (duyệt đệ quy khép kín 100%, **`missing == 0`** qua `SaturateFloat_RawDump.json`).
- **Cơ Chế Kỹ Thuật, Bản Chất Toán Học & Phân Định Runtime:**
  - **Tích phân tuổi & Epsilon bảo vệ:** MapGet `C617508B` đọc `Engine.DeltaTime` và `Particles.Lifetime` (default literal float `0.000000` trên chân mang tên `"None"` do giới hạn AST serialization). MapGet `978E232B` nhận fallback, Op Add `35AD33A9` tính `UpdatedAge = Age + DeltaTime`. Op Max `2C49C012` kẹp `LifetimeSafe = Max(Lifetime, 0.000010)` bằng literal epsilon $10^{-5}$, triệt tiêu hoàn toàn lỗi chia cho 0.
  - **Nhận diện FirstFrame & Đa hợp Vòng lặp:** Khung hình đầu tiên phát hiện qua `NonUpdatedAge == 0.0` (Op Equal `19B1509A`). Trong chế độ vòng lặp (`Module.Loop Particles Lifetime`), Select `51642936` tái kích hoạt `FirstFrame = true` tại mỗi ranh giới chu kỳ `(UpdatedAge >= LifetimeSafe OR NonUpdatedAge == 0.0)`.
  - **Hai nhánh Static Switch `3367D99E`:**
    * **Nhánh True (Finite Lifetime):** Cấp miễn tử khung hình đầu tiên nếu `Lifetime > 1e-6` (`608B85FD` $\to$ `56F6E02A`), kết hợp điều kiện sống `UpdatedAge < LifetimeSafe` (`7B10A15F`), AND với `DataInstance.Alive` thượng lưu (`2DE85E59`), kẹp `NormalizedAge` qua `SaturateFloat` (`A4BB80C7`), cam kết vào MapSet `5E62AF74`.
    * **Nhánh False (Infinite / Looping):** Quấn tuổi theo chu kỳ bằng Op Modulo `216EAA41` qua If `EF6BCF02`, tính `NormalizedAge` raw qua Op Divide `D3826A30` (không saturate). Điều kiện tiêu hủy khi Emitter Deactivate: Op Subtract `96CD6946` trừ biên sai số literal `0.000100`, Op Greater Than `03C77A20` kiểm tra ngưỡng tuổi, kích hoạt If `1DE1679C` (chân `bool if True` có literal default unlinked `false` để tiêu hủy hạt; chân `bool if False` bảo toàn `DataInstance.Alive` thượng lưu).
  - **Ranh giới kỹ thuật cốt lõi:**
    1. Gán `DataInstance.Alive = false` là ghi cờ buffer; việc thu hồi bộ nhớ và dồn mảng hạt diễn ra ở tầng VectorVM / GPU Compute runtime.
    2. Khi `Lifetime <= 0`, quyền miễn tử FirstFrame bị tước (`Lifetime > 1e-6` false), hạt bị tiêu hủy ngay tại frame 0.
    3. Cả 2 nhánh đều bảo toàn `DataInstance.Alive` thượng lưu, không bao giờ hồi sinh hạt đã chết.
    4. Vắng mặt `ParticleState` không đồng nghĩa với hạt sống vĩnh viễn (các module khác hoặc emitter deactivation vẫn có thể kill hạt).

#### 4.19. Tổng Kết Kho Lưu Trữ Dữ Liệu Thô (68 Raw Dumps)
- **Cây Solver:** 8 scripts (1 root + 7 dependencies).
- **Cây Collision:** 27 scripts (1 root + 26 dependencies).
- **Cây KillParticles:** 1 script (1 root, 0 dependencies).
- **Cây InitializeParticle V2:** 9 scripts (1 root + 8 dependencies).
- **Cây ShapeLocation V2:** 24 scripts (1 root + 23 dependencies).
- **Cây SpawnBurst_Instantaneous:** 2 scripts (1 root + 1 dependency `CalculateRandomRangeFloat`).
- **Cây SpawnRate:** 2 scripts (1 root + 1 dependency `RandomRangeFloat`, và `GetRandomInfo`).
- **Cây GravityForce:** 3 scripts (1 root + 2 dependencies `TransformVector`, `TransformBase`).
- **Cây Drag:** 1 script (1 root, 0 dependencies).
- **Cây AddVelocity:** 21 scripts (1 root + 20 dependencies; bổ sung 3 subroutine mới: `CalculateRandomUnitVector`, `DistanceBasedFalloff`, `NormalizeDistanceRange`).
- **Cây CurlNoiseForce V2:** 10 scripts (1 root + 9 dependencies; bổ sung 2 subroutine mới: `ConeMask`, `FindAngleBetweenVectors`).
- **Cây ScaleColor:** 1 script (1 root, 0 dependencies, `called_scripts: []`).
- **Cây ParticleState:** 2 scripts (1 root + 1 dependency `SaturateFloat`, `missing == 0`).
- **Hợp của toàn bộ các cây:** Đúng **68 unique scripts** tương ứng **68 file raw dump** lưu tại `Evidence/Raw/` (100% `nodes_truncated: false`).

---

## 5. Khung Kiểm Toán Đa Tầng & Script Tự Động (Multi-Tier Verification Framework)

Để loại bỏ hoàn toàn phỏng đoán và đảm bảo khả năng kiểm toán lặp lại (reproducible auditing), toàn bộ số liệu và logic được kiểm định qua script tái sử dụng bản địa:  
**Script lưu trữ:** `Evidence/Scripts/audit_graph_semantics.py` (chạy qua whitelisted wrapper `python simple_mcp_test.py`).

| Tầng Kiểm Định (Verification Tier) | Phạm Vi Kiểm Toán (Audit Scope) | Chỉ Số Đạt Được | Trạng Thái |
| :--- | :--- | :--- | :--- |
| **Tier 1: Citation Identity Pass** | Kiểm tra sự tồn tại của GUID, Class, Title, và MD5 Graph Fingerprint đối chiếu với toàn bộ **68 file raw dumps**. | **345 / 345 Citations** | **PASS (100%)** |
| **Tier 2: Targeted Structural Assertions** | 220 targeted structural và negative mutation assertions: Kiểm tra chân cắm (pin links), phân biệt literal defaults với unlinked engine type defaults, toán tử số học, phân nhánh dữ liệu và độ nhạy lỗi đột biến ngắt link/đổi default (23 test suites). | **220 / 220 Assertions (23/23 Suites)** | **PASS (100%)** |
| **Tier 3: Runtime Verification** | Kiểm tra thực tế trên phiên PIE trực tiếp (telemetry profiling, buffer memory capture, dispatch timing). | **0 / 1 Tests** | **PENDING (Strictly 0)** |

### Chi Tiết 23 Bộ Kiểm Tra Cấu Trúc (23 Targeted Structural Assertion Suites):
1. **`mass_guard` (6 assertions):** Đảm bảo Pin B của Node `Max` (`14A4F9EF...`) mang giá trị literal `'0.000001'` ($\epsilon = 10^{-6}$), kết nối sang `Reciprocal` (`4BBE89B7...`), nhân với ngoại lực tạo gia tốc và tích phân vận tốc sơ khởi vào `AE3667BB...`.
2. **`drag_ignore_mass` (6 assertions):** Đảm bảo Node `Select` (`61E9E7FB...`) rẽ nhánh đúng theo cờ `IgnoreMass`, độ lớn cản được chặn dưới tại `0.0` qua `Max` (`0E08C2ED...`), mẫu số phân rã mang literal mặc định `'1.000000'` qua `Add` (`E6A67973...`), và vận tốc tương đối sau chia được bù hoàn lưu lượng dòng cuốn `AdvectionVelocity`.
3. **`position_update_from_final_velocity` (5 assertions):** Đảm bảo MapGet `9F3D60AD...` đọc vận tốc hạ lưu sau khi đã đi qua cả Speed Clamp và Acceleration Limit, tích phân vị trí $\vec{P}_{\text{prev}} + \vec{V}_{\text{final}} \cdot \Delta t$, và điều khiển ghi có điều kiện vào `Particles.Position` qua Node `If` (`F132BBAC...`).
4. **`force_and_drag_resets` (5 assertions):** Phân biệt rõ chân True của hai node `If` (`A4ABF20C...` cho tịnh tiến và `166F82B5...` cho xoay) là **chân cắm để trống (unlinked)** nhận Type Default kiểu dữ liệu của engine (`NiagaraNodeIf.cpp:228/234`, `NiagaraHlslTranslator.cpp:10626-10638`), chân False bảo lưu giá trị cũ; cờ `Transient.HasAppliedRotationalSolver` (`FAD57B5F...`) nhận trực tiếp giá trị boolean của tham số `Module.Write to Intrinsic Properties`.
5. **`static_switches` (6 assertions):** Đảm bảo 6 node Static Switch của Solver có chân cắm đầu vào và định tuyến chính xác, bao gồm kiểm tra cả 2 nhánh True và False của switch SS-05 (`CE392D39...`).
6. **`collision_detection` (4 assertions):** Xác nhận các lời gọi hàm phân hệ trong CQR: `ReflectVector` (`53311A27...`), `SceneDepthTest` (`652D542F...`), `NiagaraDistanceFieldCollisions` (`B01D4EF1...`), và `PlaneSphereCollisionDetection` (`EE6BE74D...`).
7. **`collision_restitution` (5 assertions - Siết Chặt Toán Tử & Chân Cắm):**
   - **CR-01 (Đã siết chặt):** Kiểm tra toán tử chính xác `Dot` (Class `NiagaraNodeOp`, Title `Dot` tại GUID `0D067391...`), Pin A nhận từ `Transient.CollisionNormal`, Pin B nhận từ `Local.Module.ModuleReflectedVelocity`, Result nối sang Pin B của Node Multiply `8276442B...`.
   - **CR-02:** Kiểm tra Multiply node `C00E64CB...` nhân $(1.0 - e)$.
   - **CR-03 (Đã siết chặt):** Kiểm tra toán tử chính xác `Subtract` (Class `NiagaraNodeOp`, Title `Subtract`, comment "compare velocity to acceleration" tại GUID `96B7FA81...`), Pin A nhận từ độ dịch chuyển dự kiến (`E45EF23A...`), Pin B nhận từ độ dịch chuyển do gia tốc ngoại lực (`BF42E9F7...`), Result nối sang Pin A của Less Than node `98176324...`.
   - **CR-04:** Kiểm tra Less Than node `98176324...` có literal threshold `'0.100000'` cm.
   - **CR-05:** Kiểm tra MapSet `EB8466FE...` lưu `Local.Module.ModuleRemoveRestitution`.
8. **`collision_friction` (5 assertions):** Xác nhận chuyển đổi cm/s sang m/s (`6A45C9F9...`), nhân đảo dấu pháp tuyến với literal `'-1.000000'` (`C32E4404...`), tính lực nén pháp tuyến Newtons qua Dot node (`C4097248...`), kẹp triệt tiêu trượt ngược (overshoot clamp) tại lực dừng tĩnh qua If node (`D1E11DF3...`), và chuyển đổi m/s về cm/s (`33C69A60...`).
9. **`collision_penetration_and_velocity_replacement` (4 assertions):** Phân biệt chân `physics force if True` của If node (`A628618D...`) là để trống (unlinked, engine type default 0), cam kết vận tốc thay thế vào MapSet `337EDC1A...`, ghi đè `Particles.Position` và `Particles.Velocity` tại MapSet kết thúc (`F9E7B866...`).
10. **`collision_counters_and_resting` (4 assertions):** Tăng biến đếm va chạm qua If node (`A12EB479...`) và Add node (`BC05D4C0...`), cam kết vào `Particles.Number Of Collisions` (`740513CE...`), cơ chế đóng băng hạt nghỉ qua If node (`5E7E4198...`) triệt tiêu rung giật (anti-jitter), và cam kết tích lũy `Particles.RestCounter`.
11. **`collision_rotational_roll` (4 assertions):** Tính mômen xoay lăn do ma sát qua If node (`60A1B23C...`), cam kết `Particles.RotationalVelocity` (`C148C312...`), cập nhật `Particles.MeshOrientation` (`CFFE1A0C...`), và điều chỉnh `Particles.Age` khi va chạm (`F3B0C967...`).
12. **`kill_particles_logic` (5 assertions):** Xác nhận MapGet `4BE40DD1...` đọc `Module.Kill Particles` và `DataInstance.Alive`, If node `52426E99...` nhận chân điều khiển `Condition` từ `Module.Kill Particles`, chân `bool if False` nhận `DataInstance.Alive`, chân `bool if True` là để trống (unlinked, engine type default `false`), và MapSet `AAF4A4F3...` cam kết ghi đè `DataInstance.Alive`.
13. **`initialize_particle_logic` (8 selective assertions):** Kiểm tra chọn lọc trên 7 nhóm nhánh trọng tâm (không phải kiểm toán toàn bộ 22 static switches) của `InitializeParticle V2`:
    - **IP-01:** Switch `Lifetime Mode` (`3C49C56B...`) định tuyến nhánh Direct Set (`FE50750C...`) và Random (`65A8F35A...`) vào Reroute `6CD14E44...`.
    - **IP-02:** MapSet `FE50750C...` cam kết `Particles.Lifetime` đọc trực tiếp từ MapGet `F4478583...` (`Module.Lifetime`).
    - **IP-03:** Switch `Color Mode` (`3167F58F...`) định tuyến 4 nhánh: Unset (`C7991C85...`), Direct Set (`92315715...`), Random Range (`7A8CFB3C...`), và Random HSV (`371D3438...`).
    - **IP-04:** Switch `Sprite Size Mode` (`25DDCF58...`) định tuyến 5 nhánh: Unset, Uniform (`4C8BFB66...`), Random Uniform (`008B5D06...`), Non-Uniform (`407D737A...`), Random Non-Uniform (`027C55E9...`).
    - **IP-05:** Switch `Mesh Scale Mode` (`DE4F6F5D...`) định tuyến 5 nhánh: Unset, Uniform (`942612F8...`), Random Uniform (`11661203...`), Non-Uniform (`818DCA1E...`), Random Non-Uniform (`1900756B...`).
    - **IP-06:** Switch `Mass Mode` (`B1439571...`) định tuyến 3 nhánh: Unset/1.0 (`738D4FC3...`), Direct Set (`F2E34503...`), Random (`6C585712...`).
    - **IP-07:** Switch `Position Mode` (`D64F2C34...`) định tuyến 3 nhánh: Unset (`A68C2978...`), Direct Set (`A5DC5D30...`), Simulation Position (`E174762F...`).
    - **IP-08:** Switch `Ribbon Facing Mode` (`0CA63FF4...`) định tuyến luồng Parameter Map cuối cùng thẳng vào Pin `OutputMap` của Output Module `B70EDAEE...`.
14. **`shape_location_logic` (11 tightened structural assertions):** Kiểm tra chính xác endpoint từng nhánh rẽ, truy ngược 2 pin vị trí downstream/upstream, và chứng minh chuỗi toán tử:
    - **SL-01 (Đã siết chặt endpoint):** Switch `Shape Primitive` (`6D09EC2D...`) rẽ 6 hình khối với endpoint đã xác thực dẫn vào Output Module `B70EDAEE...:OutputMap`.
    - **SL-02 (Đã siết chặt endpoint):** Switch `Sphere Distribution` (`CC4FA446...`) rẽ 3 nhánh phân bố Random (`B654CACD...`), Direct (`DB3617D6...`), Uniform (`39401D78...`).
    - **SL-03 (Đã siết chặt endpoint):** Switch `Box / Plane Mode` (`3F5C25C0...`) rẽ Box (`ACF758BB...`) và Plane (`B9DFD46F...`).
    - **SL-04 (Đã siết chặt endpoint):** Switch `Torus Mode` (`202A789D...`) rẽ Torus (`27ADA311...`) và TorusKnot (`98C4F6AA...`).
    - **SL-05 (Đã siết chặt endpoint):** Switch `Ring / Disc Mode` (`4C1D78CA...`) rẽ Circle (`FF88DF41...`) và Hexagon (`02D33455...`).
    - **SL-06 (Đã siết chặt endpoint):** Switch `Cone Mode` (`1C33DAD6...`) rẽ Spherical Cone (`098AFE7B...`) và Spherical Wedge (`EF6CF524...`).
    - **SL-07 (Đã siết chặt endpoint):** Switch `Transform Method` (`AF3292ED...`) rẽ Default (`887CEF72...`) và Custom Matrix (`99FA0FA6...`).
    - **SL-08 (Truy ngược 2 pin Position downstream):** MapSet `A18A413C...`: pin `StackContext.Module.ShapePosition` nhận từ Reroute `A6964CC1...` $\leftarrow$ MapGet `035E8138...:Local.Module.ShapePosition`; pin `StackContext.Position` nhận từ Switch `FB768576...` (`MaskSpawnGroup`) với nhánh False nhận từ Reroute `A6964CC1...` và nhánh True nhận từ Select `2E20CFB0...` lọc theo spawn mask.
    - **SL-09 (Tích phân vị trí gốc upstream):** MapSet `4C904BAE...` (Default Transform) nhận `Local.Module.ShapePosition` từ toán tử Add `24BE42BD...`: Pin A = `Module.Shape Origin`, Pin B = `Local.Module.ShapeVector` từ MapGet `3B3F7351...`.
    - **SL-10 (Chứng minh Sphere surface vs volume sampling qua toán tử):** Subroutine `CalculateRandomPointInConeSphereIntersection`: Node `Equal` `32CD67B4...` (Pin B literal default `'1.000000'`), Node `Pow` `10DB5935...` (Pin B literal default `'0.333333'`, tính $u^{1/3}$), Node `Select` `FD9B29E2...` chọn giữa Surface (1.0) và Volume ($u^{1/3}$).
    - **SL-11 (Chứng minh LocalSpace / OwnerScale transform qua toán tử):** Switch `267732EB...` (False pin unlinked literal default `(1,1,1)`), Switch `77E97E29...` (True pin unlinked literal default `(1,1,1)`, False pin nhận từ toán tử Reciprocal `70C15429...` $1/\text{OwnerScale}$), Switch `C2B75C3B...` (`Emitter.LocalSpace`) chọn giữa 2 switch trên và nối ra Pin C của toán tử Multiply `F74932EA...`.
    *(Lưu ý về phạm vi: Các hình khối Cylinder, Box/Plane, Torus, Ring/Disc, Cone được xác nhận ở mức cấu trúc kết nối switch và subroutine link, không suy diễn công thức giải tích ngoài các pin đã kiểm tra).*
15. **`spawn_burst_instantaneous_logic` (4 assertions):**
    - **SBI-01 (Time Window Test):** Kiểm tra chuỗi toán tử `Subtract` `EEEBEB1C...` ($\text{Age} - \Delta t$), `Subtract` `EE9BB749...` ($\text{SpawnTime} - \text{Age}_{\text{prev}}$), `Subtract` `C85EC1F3...` ($\text{SpawnTime} - \text{Age}$), `GreaterThanOrEqual` `1172BBFA...`, `LessThan` `0C4E6E69...`, và Logic `AND` `C921DC2B...` chứng minh công thức kích hoạt $\text{Age} - \Delta t \le \text{SpawnTime} < \text{Age}$. Cả hai ngưỡng $\ge 0$ và $< 0$ nhận literal default `'0.000000'` từ node Convert `Make float` `DF88F4C2...`.
    - **SBI-02 (Xác suất sinh hạt):** Switch `Use Spawn Probability` `B3740DE4...` rẽ nhánh False (kết quả Window AND `C921DC2B...`) và True (3-way AND `A59A7779...` kết hợp với toán tử `LessThanOrEqual` `5A3F0F41...` so sánh `CalculateRandomRangeFloat:RandomFloat <= Spawn Probability`).
    - **SBI-03 (Giới hạn vòng lặp Emitter):** Switch `UseLoopCountLimit` `419F0E17...` rẽ nhánh kiểm tra `LessThan` `764A1AFB...` (`Emitter.LoopCount < Loop Count Limit`) ghi cờ `Local.Module.SpawningIsValid` qua MapSet `7FB94157...`.
    - **SBI-04 (Đóng gói FNiagaraSpawnInfo):** Convert node `Make Spawn Info` `95417554...` nhận `Interp Start Dt` từ `SpawnStartDT`, `Interval Dt` để trống (unlinked, default 0.0), cam kết `Emitter.Module.SpawnBurst` và `Output.Module.HasSpawnedThisFrame` vào MapSet `AAF4A4F3...` dẫn đến Output Module `B70EDAEE...:OutputMap`.
16. **`spawn_rate_logic` (4 assertions):**
    - **SR-01 (Tốc độ và chu kỳ nhịp sinh):** Toán tử `Multiply` `D714375F...` tính $\text{ScaledRate} = \text{SpawnRate} \cdot \text{ScalabilityScale} \cdot \text{EmitterScale}$, và toán tử `Reciprocal` `9B35095F...` tính $\text{IntervalDT} = 1.0 / \text{ScaledRate}$.
    - **SR-02 (Thời điểm nội suy hạt đầu frame):** Toán tử `One Minus` `E58268E4...` và `Multiply` `444076C5...` tính $\text{InterpStartDT} = \text{IntervalDT} \cdot (1.0 - \text{SpawnRemainder})$.
    - **SR-03 (Tích phân số hạt & bảo lưu phần dư - Đã bổ sung Upstream Multiply):** Toán tử Multiply `8576858C48AF6B6EB03CA2926FD3CD92` (nhận `Local.Module.SpawnRate` từ MapGet `25537BBF...` và `float` từ If node `33299D1D...`) đưa vào Pin A của `MultiplyAdd` `0C7683B3...` tính $\text{Total} = \text{Rate} \cdot \Delta t + \text{Remainder}$, `Floor` `B34CC12D...` tách phần nguyên sinh hạt $\lfloor \text{Total} \rfloor$, và `Subtract` `939959A4...` tính phần dư $\text{Total} - \lfloor \text{Total} \rfloor$ lưu vào `Emitter.Module.SpawnRemainder` để chuyển tiếp sang frame kế tiếp.
    - **SR-04 (Lọc xác suất & đóng gói Spawn Info):** Switch `Use Spawn Probability` `0F63CBA8...` lọc hạt qua If node `19E2F382...` (so sánh `RandomRangeFloat <= Probability`), Convert node `Make Spawn Info` `8F9A7835...` đóng gói cấu trúc, MapSet `AAF4A4F3...` cam kết `Emitter.Module.SpawnOutputInfo` và `Output.Module.HasSpawnedThisFrame` (nhận từ `GreaterThan` `85C6B1B3...:Count > 0`) dẫn thẳng vào Pin `OutputMap` của Output Module `B70EDAEE...`.
17. **`mutation_and_negative_tests` (103 negative assertions: `NEG-01` đến `NEG-103`):** Kiểm định độ nhạy lỗi (Fault-Injection Sensitivity & Mutation Testing) nhằm chứng minh assertion không bị vượt qua vô căn cứ (vacuous pass). Khi cố tình ngắt link hoặc sửa đổi default value, assertion tương ứng bắt buộc phải FAIL ngay lập tức:
    - **NEG-01:** Ngắt link Max `9E9C3A75...` $\to$ `FC:Scale` trong SL-10 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-02:** Sửa literal default Pow B từ `'0.333333'` thành `'0.500000'` trong SL-10 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-03:** Sửa literal default Equal B từ `'1.000000'` thành `'0.000000'` trong SL-10 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-04:** Ngắt link `Age - dt` $\to$ Subtract `EE9BB749:B` trong SBI-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-05:** Sửa literal default Make float `DF88F4C2:Value` từ `'0.000000'` thành `'1.000000'` trong SBI-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-06:** Ngắt link LessThan $\to$ Logic AND `C921DC2B:B` trong SBI-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-07:** Ngắt link Reciprocal $\to$ MapSet `IntervalDT` trong SR-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-08:** Ngắt link ScalabilityScale $\to$ Multiply `D714375F` trong SR-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-09:** Ngắt link Remainder $\to$ One Minus `E58268E4` trong SR-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-10:** Ngắt link Multiply $\to$ MapSet `InterpStartDT` trong SR-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-11:** Ngắt link DeltaTime $\to$ MultiplyAdd `0C7683B3` trong SR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-12:** Ngắt link Floor $\to$ Subtract `939959A4` trong SR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-13:** Ngắt link Subtract $\to$ MapSet `SpawnRemainder` trong SR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-14:** Ngắt link `Local.Module.SpawnRate` $\to$ Multiply `8576858C:A` trong SR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-15:** Ngắt link If `33299D1D:float` $\to$ Multiply `8576858C:B` trong SR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-16:** Ngắt link Multiply `8576858C:Result` $\to$ MultiplyAdd `0C7683B3:A` trong SR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-17:** Đổi toán tử title của Multiply `8576858C` thành `Add` trong SR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-18:** Ngắt link Particles.Mass $\to$ Multiply `7485DA0A:B` trong GF-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-19:** Ngắt link Multiply `7485DA0A:Result` $\to$ InVector trong GF-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-20:** Đổi toán tử title của Add `46744E8C` thành `Multiply` trong GF-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-21:** Sửa literal default Module.Gravity từ `'0,0,-980'` thành `'0,0,0'` trong GF-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-22:** Ngắt link Multiply `7485DA0A:Result` $\to$ Switch `623660BE:Vector if true` trong GF-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-23:** Ngắt link NF Transform Vector `21A1B375:OutVector` $\to$ Switch `623660BE:Vector if false` trong GF-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-24:** Ngắt link NF Transform Vector `21A1B375:OutVector` $\to$ Switch `AB5C8880:Vector if true` trong GF-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-25:** Ngắt link Multiply `7485DA0A:Result` $\to$ Switch `AB5C8880:Vector if false` trong GF-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-26:** Ngắt link Switch `AB5C8880:Vector` $\to$ Switch `03DAFB0F:Vector if World` trong GF-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-27:** Ngắt link Switch `623660BE:Vector` $\to$ Switch `03DAFB0F:Vector if Local` trong GF-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-28:** Ngắt link NF Transform Vector `21A1B375:OutVector` $\to$ Switch `03DAFB0F:Vector if Simulation` trong GF-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-29:** Đột biến cắm link giả vào chân Destination Space của `21A1B375` trong GF-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-30:** Đột biến cắm link giả vào chân Apply Scale của `21A1B375` trong GF-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-31:** Sửa literal default Module.Drag từ `'1.000000'` thành `'0.000000'` trong DR-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-32:** Ngắt link Module.Drag $\to$ Add `6CDE3891:A` trong DR-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-33:** Ngắt link Add `6CDE3891:Result` $\to$ Switch `2CB7B95E:NiagaraFloat if true` trong DR-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-34:** Ngắt link Switch `2CB7B95E:NiagaraFloat` $\to$ MapSet `AAF4A4F3:Transient.PhysicsDrag` trong DR-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-35:** Sửa literal default Multiply `BD77F84C:B` từ `'100.000000'` thành `'1.000000'` trong DR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-36:** Sửa literal default Multiply `30203C1E:B` từ `'0.010000'` thành `'1.000000'` trong DR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-37:** Sửa literal default Module.Ignore Mass từ `'true'` thành `'false'` trong DR-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-38:** Ngắt link MapSet `8B8972B0:Dest` $\to$ Output Module `B70EDAEE:OutputMap` trong DR-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-39:** Đổi title Multiply `BD77F84C` thành `Subtract` trong DR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-40:** Đổi title Add `DE65D050` thành `Subtract` trong DR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-41:** Đổi title Multiply `30203C1E` thành `Subtract` trong DR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-42:** Ngắt link Switch `D6FC1819:NiagaraFloat if true` trong DR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-43:** Ngắt link Multiply `30203C1E:A` trong DR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-44:** Ngắt link Add `DE65D050:A` trong DR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-45:** Ngắt link Add `DE65D050:B` trong DR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-46:** Ngắt link MapSet `E7E88162:Transient.PhysicsRotationalDrag` trong DR-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-47:** Ngắt link Op Add `43503C5A:A` (Local.Module.TransformedVector) trong AV-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-48:** Ngắt link Op Add `43503C5A:B` (Particles.Velocity) trong AV-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-49:** Ngắt link MapSet `80F1DCF7:Dest` $\to$ Output Module `B70EDAEE:OutputMap` trong AV-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-50:** Đổi title Op Add `43503C5A` thành `Subtract` trong AV-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-51:** Sửa literal default MapGet `DFAF618B` Module.Velocity từ `'0,0,50'` thành `'0,0,0'` trong AV-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-52:** Sửa literal default MapGet `DFAF618B` Speed Scale từ `'1.000000'` thành `'0.000000'` trong AV-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-53:** Ngắt link Op Multiply `90C7E4EF:Result` $\to$ MapSet `A0DB3D34` trong AV-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-54:** Ngắt link Static Switch 1 `976D1DDF:NiagaraParameterMap if Linear` trong AV-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-55:** Ngắt link Static Switch 2 `CBE89101:NiagaraParameterMap if From Point` trong AV-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-56:** Sửa literal default Fallback của Direction and Length Safe `794F87DB` từ `(1,0,0)` thành `(0,1,0)` trong AV-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-57:** Ngắt link Direction and Length Safe `794F87DB:Direction` $\to$ Cone Sphere Intersection trong AV-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-58:** Sửa literal default Destination Space của Transform Vector `03CEE613` từ `'Simulation'` thành `'World'` trong AV-05 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-59:** Ngắt link Fallback Vector từ Random Unit Vector `0CF57344` sang Distance Based Falloff trong AV-05 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-60:** Sửa literal default Coordinate Space trong MapGet `FDA28B71` từ `'Local'` thành `'World'` trong AV-06 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-61:** Ngắt link TransformedVector từ Transform Stack Rotation `86E076D6` sang MapSet `61459B46` trong AV-06 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-62:** Ngắt link Op Multiply `A01667F2:A` (tốc độ từ Select `7F396A7D`) trong AV-05 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-63:** Ngắt link Select `32475C93:Selector` trong AV-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-64:** Ngắt link `Module.Rotation Coordinate Space` $\to$ Transform Stack Rotation `86E076D6` trong AV-06 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-65:** Ngắt link `Module.Rotation Quaternion` $\to$ Transform Stack Rotation `86E076D6` trong AV-06 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-66:** Ngắt link Op Add `0EA35C81:A` (Transient.PhysicsForce) trong CNF-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-67:** Ngắt link Op Add `0EA35C81:B` (CurlForce) trong CNF-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-68:** Đổi title Op Add `0EA35C81` thành `Subtract` trong CNF-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-69:** Đổi title Op Multiply `978EFE55` thành `Add` trong CNF-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-70:** Ngắt link Sample Noise Field `154945D5:NoiseField` trong CNF-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-71:** Sửa literal default Max của Clamp `263DD74D` từ `'1.000000'` thành `'2.000000'` trong CNF-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-72:** Ngắt link Op Divide `CD40DE3F:A` (Module.Noise Frequency) trong CNF-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-73:** Sửa literal default Op Divide `CD40DE3F:B` từ `'1000.000000'` thành `'500.000000'` trong CNF-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-74:** Ngắt link Static Switch `BF48A876:NiagaraParameterMap if true` trong CNF-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-75:** Ngắt link Op Multiply `978EFE55:B` (Noise Strength từ MapGet `E23620DB:Module.Noise Strength`) trong CNF-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-76:** Ngắt link Op Multiply `93AA99AC:A` (Direction từ Direction and Length Safe `5B114F72:Direction`) trong CNF-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-77:** Ngắt link Op Subtract `70D019D3:B` (Pan displacement từ Op Multiply `FB9451BF:Result`) trong CNF-05 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-78:** Ngắt link Sample Field `40A9C9DD:Sample Point` (từ Op Multiply `6A8294BD:Result`) trong CNF-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-79:** Ngắt link Sample Field `40A9C9DD:Vector Field` (từ MapGet `5F9523B7:Local.Module.VectorField`, nhận từ 3 nguồn Low/Medium/High `39963B80`/`0531B0DE`/`EEBCF244` qua MapSets `842BF739`/`DCB07C9F`/`C608473B` tới Static Switch `A6AC7441`) trong CNF-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-80:** Đổi title Op Multiply `9AA78F5E` thành `Subtract` trong SC-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-81:** Ngắt link Static Switch ScaleRGB `4971F7FE:Vector` trong SC-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-82:** Đổi title Op Multiply `8C6D4A75` thành `Add` trong SC-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-83:** Ngắt link Function Call Sample Color Curve `5A316010:Value` trong SC-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-84:** Ngắt link Static Switch Script.Context `4DB36F1C:NiagaraFloat` trong SC-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-85:** Đổi title Op Multiply `834A60F0` thành `Divide` trong SC-05 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-86:** Ngắt link MapSet `AAF4A4F3:Dest` sang Static Switch Scale Mode trong SC-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-87:** Ngắt link MapGet `Particles.Initial.Color` fallback sang MapGet `B47EA575` trong SC-06 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-88:** Ngắt link Convert `D468CDCE:Input2` (output Alpha từ Static Switch ScaleA `667275E0`) trong SC-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-89:** Ngắt link Op Multiply `9AA78F5E:B` (scale factor mới của Mode 0) trong SC-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-90:** Ngắt link Op Multiply `D0331CF1:B` (scale factor mới của Mode 1) trong SC-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-91:** Ngắt link Op Multiply `E7483FF5:B` (scale factor mới của Mode 2) trong SC-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-92:** Ngắt link Op Multiply `DD2EEB5E:B` (scale factor mới của Mode 3) trong SC-05 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-93:** Ngắt link Op Add `35AD33A9:A` (Age accumulation) trong PS-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-94:** Sửa literal default Op Max `2C49C012:B` từ `'0.000010'` thành `'0.000000'` trong PS-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-95:** Ngắt link Select `51642936:Selector` (Loop Particles Lifetime) trong PS-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-96:** Ngắt link Static Switch `3367D99E:NiagaraParameterMap if true` trong PS-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-97:** Đổi title Op Less Than `7B10A15F` thành `Greater Than` trong PS-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-98:** Sửa literal default Op Subtract `96CD6946:B` từ `'0.000100'` thành `'0.001000'` trong PS-05 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-99:** Ngắt link Op Less Than `7B10A15F:A` (UpdatedAge từ Reroute 679E86E6) trong PS-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-100:** Ngắt link Op Less Than `7B10A15F:B` (LifetimeSafe từ Reroute 65E8A156) trong PS-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-101:** Ngắt link Op Divide `E2D12CFA:B` (LifetimeSafe mẫu số từ Reroute 59807789) trong PS-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-102:** Ngắt link Op Divide `D3826A30:B` (LifetimeSafe mẫu số nhánh False từ Reroute 58CD6C32) trong PS-05 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-103:** Ngắt link If node `EF6BCF02:Condition` (Điều kiện quấn Modulo từ Logic AND 231F3A5B) trong PS-05 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-104:** Tắt cờ `system_fixed_bounds_enabled` của NS_Explosion trong NSE-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-105:** Vô hiệu hóa module `SpawnParticlesFromOtherEmitter` trong Emitter Streamers của NS_Explosion trong NSE-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-106:** Đổi emitter mode của `Decal_Light_Flash` từ Stateless sang Standard trong NSE-03 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-107:** Ngắt link tham số `User.Smoke Color` trong InitializeParticle của Emitter Explosion trong NSE-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-108:** Đổi sim target của Emitter Debris từ GPUComputeSim sang CPUSim trong NSE-05 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-109:** Ngắt thuộc tính `ComponentType` của CameraShakeSourceComponent trong Emitter NE_PostProcess trong NSE-06 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-110:** Đổi reader `EmitterName` trong SpawnParticlesFromOtherEmitter của Streamers sang `"OtherEmitter"` trong NSE-02 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-111:** Vô hiệu hóa module `SpawnRate` trong Emitter Explosion của NS_Explosion trong NSE-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-112:** Đổi thời gian cutoff của FloatFromCurve003 từ 0.25 sang 0.50 trong SpawnRate của Explosion trong NSE-04 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-113:** Vô hiệu hóa burst 1 (`SpawnBurst_Instantaneous001`) trong Emitter SparkDebris trong NSE-05 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-114:** Đổi `maxDistance` Low từ 15000 sang 1 cm trong NET_Gameplay_Burst trong NSE-01 $\to$ Phục hồi kết quả FAIL (PASS).
    - **NEG-115:** Đổi `spawnCountScale` Medium từ ~0.6 sang 0.5 trong NET_Gameplay_Burst trong NSE-01 $\to$ Phục hồi kết quả FAIL (PASS).
18. **`gravity_force_logic` (4 tightened structural assertions):**
    - **GF-01 (Đầu vào Gravity & Mass):** MapGet `B47EA575...` đọc `Module.Gravity` (literal default `'0.000,0.000,-980.000000'` cm/s²) và `Particles.Mass` (literal default `'1.000000'` kg), nối lần lượt vào Pin A và B của Multiply `7485DA0A...`.
    - **GF-02 (Tính lực vật chất m * g):** Toán tử Multiply `7485DA0A...` nhân khối lượng hạt $m \cdot \vec{g}$ ($\text{kg} \cdot \text{cm/s}^2$) và đưa kết quả vào Pin `InVector` của `NF Transform Vector` `21A1B375...`.
    - **GF-03 (Siết Chặt Mạng Static Switch Không Gian Tọa Độ):** Kiểm tra tường minh từng pin vào/ra của cả 4 static switches: `15835DB8...` (cấp Source Space từ 3 nhánh unlinked default), `21A1B375...` (Destination Space 'Simulation' và Apply Scale 'false' đều là unlinked literal defaults), `623660BE...` (True nhận vector gốc `7485DA0A:Result`, False nhận vector biến đổi `21A1B375:OutVector`), `AB5C8880...` (True nhận vector biến đổi `21A1B375:OutVector`, False nhận vector gốc `7485DA0A:Result`), và `03DAFB0F...` (Simulation nhận `21A1B375:OutVector`, World nhận `AB5C8880:Vector`, Local nhận `623660BE:Vector`), output nối thẳng sang Pin B của Add `46744E8C...`.
    - **GF-04 (Tích lũy & cam kết lực ngoại lực):** MapGet `1844B32A...` đọc `Transient.PhysicsForce` thượng nguồn (default unlinked `'0,0,0'`), Add `46744E8C...` cộng dồn lực $\vec{F}_{\text{accum}} + \vec{F}_{\text{grav}}$, MapSet `AAF4A4F3...` cam kết ghi `Transient.PhysicsForce`, và định tuyến chân Dest thẳng vào Pin `OutputMap` của Output Module `B70EDAEE...`.
19. **`drag_logic` (4 structural assertions):**
    - **DR-01 (Đầu vào Linear Drag & Literal Defaults):** MapGet `B47EA575...` đọc `Module.Drag` (unlinked literal default `'1.000000'`) và `Transient.PhysicsDrag` (unlinked literal default `'0.000000'`), nối lần lượt vào Pin A và Pin B của Add `6CDE3891...`, đồng thời `Transient.PhysicsDrag` nối sang chân False của Static Switch `2CB7B95E...`.
    - **DR-02 (Tích lũy & Rẽ nhánh Linear Drag):** Toán tử Add `6CDE3891...` cộng dồn hệ số cản tuyến tính, Static Switch `2CB7B95E...` (Use Linear Drag) rẽ nhánh True/False, MapSet `AAF4A4F3...` cam kết ghi `Transient.PhysicsDrag` và chuyển tiếp Parameter Map.
    - **DR-03 (Siết Chặt Chuỗi Khuếch Đại, Phân Nhánh & Quy Đổi Rotational Drag):** Kiểm tra nghiêm ngặt `class` và `title` của toàn bộ 6 nodes liên quan (`MapGet 133AD5C7`, `Multiply BD77F84C`, `Add DE65D050`, `Static Switch D6FC1819`, `Multiply 30203C1E`, `MapSet E7E88162`). Ràng buộc liên kết hai đầu (bidirectional links) kiểm tra chặt chẽ, kiểm định khuếch đại $\times 100.0$ và hằng số quan sát được $0.010000$, MapSet `E7E88162` cam kết ghi `Transient.PhysicsRotationalDrag`.
    - **DR-04 (Điều khiển Ignore Mass & Cam kết Output Module):** MapGet `3B438B7D...` đọc `Module.Ignore Mass` (unlinked literal default `'true'`), MapSet `8B8972B0...` cam kết ghi `Transient.DragIgnoreMass`, và định tuyến chân Dest thẳng vào Pin `OutputMap` của Output Module `B70EDAEE...`.
20. **`add_velocity_logic` (6 structural assertions: `AV-01` đến `AV-06`):**
    - **AV-01 (Cơ chế cộng vận tốc dồn tích lũy):** Op Add `43503C5A4CAA49F30B5E1B919BAF89C1` cộng `Local.Module.TransformedVector` trực tiếp vào `Particles.Velocity`, bảo lưu hoàn toàn giá trị upstream, cam kết vào MapSet `80F1DCF7:Particles.Velocity`, và chuyển tiếp Pin Dest vào Output Module `B70EDAEE:OutputMap` với truy vết hai chiều và unlinked zero defaults.
    - **AV-02 (Nhánh Linear Mode & Tỷ lệ tốc độ):** MapGet `DFAF618B...` đọc `Module.Velocity` (unlinked literal default `(0,0,50)` cm/s) và `Module.Velocity Speed Scale` (unlinked literal default `1.0`), nhân qua Op Multiply `90C7E4EF...`, cam kết vào MapSet `A0DB3D34:Local.Module.TransformedVector` và định tuyến vào Static Switch 1 `976D1DDF:NiagaraParameterMap if Linear`.
    - **AV-03 (Mạng lưới Dual Static Switch phân nhánh vận tốc):** Switch 1 `976D1DDF...` gom các nhánh tiền-xoay (Linear và In Cone), Switch 2 `CBE89101...` gom các nhánh hậu-xoay (Linear và In Cone qua MapSet `61459B46`) với nhánh hướng tâm `From Point` (qua MapSet `ABB4182E`) với ràng buộc liên kết hai đầu.
    - **AV-04 (Nhánh In Cone Mode & Chuẩn hóa an toàn):** Function Call `Direction and Length Safe 794F87DB` chuẩn hóa `Module.Cone Axis` (literal fallback `(1,0,0)`, threshold literal `1e-5`), cấp trục vào `Calculate Random Point in Cone Sphere Intersection E62A8E04` và MapSet `05EFA7DC:Output.Module.ConeAxis`, và Select `32475C93` xác minh liên kết hai đầu cả 3 pin đầu vào: `Selector` (Reroute `4360722B`), `Vector3f if True` (Multiply `F1B09EE5`), `Vector3f if False` (Reroute `993954E6`), cam kết TransformedVector.
    - **AV-05 (Nhánh From Point Mode, Offset, Falloff & Zero Fallback):** Function Call `Transform Vector 03CEE613` (Simulation, Apply Scale=false) và Op Add `574F29E5` tính `End Position`, Function Call `Calculate Random Unit Vector 0CF57344` cấp Fallback Vector 3D chống chia cho 0 cho `Distance Based Falloff FF2DFEE8`, truy ngược nguồn tốc độ từ Pin `A01667F2:A` qua Select `7F396A7D` (True từ range check `78BBAAA1`, False từ unscaled speed `191F94E4`), Op Multiply `A01667F2` nhân tốc độ suy giảm theo khoảng cách và cam kết vào MapSet `ABB4182E`.
    - **AV-06 (Tích hợp Transform Stack Rotation & Ánh xạ kiểu chân mặc định):** MapGet `FDA28B71...` đọc `Module.Rotation Coordinate Space` (unlinked literal default `'Local'` ánh xạ qua kiểu `ENiagaraCoordinateSpace`) và `Module.Rotation Quaternion` (unlinked literal default `'0,0,0,1'` ánh xạ qua kiểu `Quat4f`), Function Call `Transform Stack Rotation 86E076D6` xoay vector và cam kết vào MapSet `61459B46:Local.Module.TransformedVector` với truy vết liên kết hai đầu.
21. **`curl_noise_force_logic` (5 structural assertions: `CNF-01` đến `CNF-05`):**
    - **CNF-01 (Định danh node cốt lõi, Static Switches & Liên kết hai đầu Noise Strength):** Xác minh toàn diện `class` và `title` của Op Add `0EA35C81`, Op Multiply `978EFE55` (Noise Strength), Op Multiply `678BB379` (Falloff), Static Switch Mask Curl Noise `2AC197D5`, Static Switch Write to Intrinsic Parameters `BF48A876`, MapSet Intrinsic `C4AD71C0`, MapSet Non-Intrinsic `240D5749`, và kiểm tra liên kết hai đầu chặt chẽ giữa Op Multiply `978EFE55:B` $\leftrightarrow$ MapGet `E23620DB:Module.Noise Strength`.
    - **CNF-02 (Tích lũy Transient.PhysicsForce, Phân nhánh Intrinsic & Ràng buộc hai chiều):** MapGet `1D30DD50` đọc `Transient.PhysicsForce` (default unlinked `'0,0,0'`), Op Add `0EA35C81` cộng dồn lực xoáy với liên kết hai đầu, Static Switch `BF48A876` rẽ nhánh ghi vào `Transient.PhysicsForce` + `Output.Module.CurlNoiseForce` (MapSet `C4AD71C0`) khi True, hoặc chỉ ghi `Output.Module.CurlNoiseForce` (MapSet `240D5749`) khi False (bảo lưu `Transient.PhysicsForce` upstream), và chuyển tiếp Pin Dest vào Output Module `B70EDAEE:OutputMap`.
    - **CNF-03 (4 Cấp chất lượng Noise Quality, Kẹp độ lớn phi tuyến tính, Liên kết hai đầu Ultra Direction/Sample Point & Chuỗi nguồn chọn VectorField Low/Med/High):** Static Switch Quality `77826B2A` rẽ 4 nhánh: Evaluated Ultra (`154945D5:SampleNoiseField` gọi `NiagaraDataInterfaceCurlNoise`) và 3 nhánh Baked Low/Medium/High (`40A9C9DD:SampleField` gọi `NiagaraDataInterfaceVectorField` qua lưới nhân `125.0` của Op Multiply `6A8294BD`); trong Evaluated Ultra, Function Call `Direction and Length Safe 5B114F72` và Op Clamp `263DD74D` kẹp độ dài vector về tối đa literal default `'1.000000'`, Op Multiply `93AA99AC` tái tạo vector đã kẹp (xác thực liên kết hai đầu Pin A với `5B114F72:Direction`) và ghi vào MapSet `395582B6:Local.Module.Sampled Noise`. Chế độ Baked xác thực liên kết hai đầu `40A9C9DD:Sample Point` với Multiply `6A8294BD:Result`, và `40A9C9DD:Vector Field` với MapGet `5F9523B7:Local.Module.VectorField`, đồng thời truy vết toàn bộ chuỗi nguồn chọn Low/Med/High (`VectorField16 39963B80` $\to$ MapSet `842BF739`, `VectorField32 0531B0DE` $\to$ MapSet `DCB07C9F`, `VectorField64 EEBCF244` $\to$ MapSet `C608473B` qua Static Switch `A6AC7441`).
    - **CNF-04 (Chuỗi biến đổi tọa độ không gian & Tần số chia 1000):** Tần số `Module.Noise Frequency` được chia qua Op Divide `CD40DE3F` với chân B là unlinked literal default `'1000.000000'` (xác thực liên kết hai đầu), Static Switch `387C5AFB` (Scale by Owner Scale), Function Call `Transform Position 2E1A20EB`, và Static Switch `6EFD74F1` (Coordinate Space) gom nhánh biến đổi tọa độ Simulation/World/Local đưa vào Pin Position của các node lấy mẫu.
    - **CNF-05 (Pan Noise với liên kết hai đầu Pan Displacement, Bias Noise, Seeded Randomization & ConeMask):** Static Switch Pan Noise `73FA9C69` (trừ qua Op Subtract `70D019D3` với liên kết hai đầu Pin B từ Op Multiply `FB9451BF:Result` = `Module.Pan Noise Field` $\times$ `Local.Module.AgeAdvancement`), Op Seeded Float Random `39875789`, Static Switch Bias Noise `7E1BE113` (cộng qua Op Add `F866615E`), và Function Call `ConeMask 053D4CFC` tính toán độ suy giảm không gian và cam kết vào MapSet `DC8B6902:Local.Module.Falloff` với truy vết liên kết hai đầu.
22. **`scale_color_logic` (6 structural assertions: `SC-01` đến `SC-06`):**
    - **SC-01 (Định tuyến 4 nhánh Static Switch Scale Mode):** Static Switch `Scale Mode` `2DE5F5B9` phân 4 nhánh nối từ 4 MapSets tương ứng (`AAF4A4F3`, `CA6330DA`, `FD503E0C`, `5BEB2726`) tới Output Module `B70EDAEE:OutputMap`, tất cả đều cam kết ghi `Particles.Color` và `Transient.ParticleColorScaleFactor`.
    - **SC-02 (Nhánh Mode 0 - Separate RGB and Alpha với liên kết hai đầu):** Static Switch `ScaleRGB` `4971F7FE` (false def `1,1,1`), Static Switch `ScaleA` `667275E0` (false def `1.0`), Convert `D468CDCE` ghép LinearColor (xác thực liên kết hai đầu Pin `Input2` với output Alpha của `ScaleA`), Op Multiply `DDD1CEEE` nhân `Transient.ParticleColorScaleFactor`, Op Multiply `9AA78F5E` tính `Particles.Color = Module.Color Value To Scale * ScaleFactor` (xác thực liên kết hai đầu Pin B với `DDD1CEEE:Result`), cam kết vào MapSet `AAF4A4F3:Particles.Color` và `Transient.ParticleColorScaleFactor`.
    - **SC-03 (Nhánh Mode 1 - Scale RGBA Together, Liên kết hai đầu & Bypass False):** Op Multiply `8C6D4A75` (`Module.Scale RGBA * Transient.ParticleColorScaleFactor`), Op Multiply `D0331CF1` (`Module.Color Value To Scale * ScaleFactor`, xác thực liên kết hai đầu Pin B với `8C6D4A75:Result`), Static Switch `ScaleRGBA` `EC9D4334` kiểm tra đầy đủ cả 2 nhánh: nhánh True dẫn màu và scale factor mới; nhánh False bypass bảo lưu nguyên vẹn qua Reroute `E9B29DAC` $\to$ `LinearColor if false` và chuỗi Reroute `F5DB2E62` $\to$ `039C892C` $\to$ `TransientColor if false`, cam kết vào MapSet `CA6330DA`.
    - **SC-04 (Nhánh Mode 2 - Linear Color Curve với liên kết hai đầu):** Static Switch `Script.Context` `4DB36F1C` rẽ nhánh lấy `NormalizedAge` theo System/Emitter/Particle cấp vào default của `Module.Curve Index`, Function Call `Sample Color Curve` `5A316010` (trên native Data Interface `NiagaraDataInterfaceColorCurve`), Op Multiply `B104254A` nhân scale factor, Op Multiply `E7483FF5` tính màu hạt (xác thực liên kết hai đầu Pin B với `B104254A:Result`), cam kết vào MapSet `FD503E0C`.
    - **SC-05 (Nhánh Mode 3 - Linear Color với liên kết hai đầu):** Op Multiply `834A60F0` (`Transient.ParticleColorScaleFactor * Module.Color Scale`), Op Multiply `DD2EEB5E` (`Module.Color Value To Scale * ScaleFactor`, xác thực liên kết hai đầu Pin B với `834A60F0:Result`), cam kết vào MapSet `5BEB2726`.
    - **SC-06 (Base Color Fallback, Giới Hạn Default MapGet & Ranh Giới Kỹ Thuật Số Học/C++):** Cả 4 chế độ đều đọc `Module.Color Value To Scale` có default fallback nối từ MapGet `Particles.Initial.Color` (literal default `1,1,1,1`), `Transient.ParticleColorScaleFactor` default `1,1,1,1`, và root graph chứa đúng 0 node Clamp hoặc Saturate. Xác định các giới hạn kiểm chứng nghiêm ngặt: (1) Giới hạn AST serialization: Các chân default trên MapGet mang tên `"None"` và thiếu mapping `PinOutputToPinDefaultPersistentId` nên không suy diễn gán cứng 1:1 sang tên biến trong dump thô; (2) Đối chiếu C++ `NiagaraDataInterfaceColorCurve.cpp:236-256`: Hàm lấy mẫu LUT `SampleCurveInternal<true>` kẹp tọa độ lấy mẫu `RemappedX = FMath::Clamp(NormalizeTime(X) * LUTNumSamplesMinusOne, 0.0f, LUTNumSamplesMinusOne)`, trong khi nhánh direct curve evaluation `SampleCurveInternal<false>` gọi trực tiếp `Red/Green/Blue/AlphaCurve.Eval(X)`. Không kết luận mọi chế độ đều clamp; nhánh Eval phụ thuộc vào cấu hình ngoại suy (extrapolation: Constant, Linear, Cycle, Oscillate) của `FRichCurve`; (3) Vòng đời `Transient`: Chỉ được chứng minh tích lũy trong cùng 1 frame tick giữa các module trên stack, không suy diễn qua nhiều tick khi thiếu runtime telemetry; (4) Quy luật dấu số học: Giá trị âm không luôn cho kết quả âm, dấu phụ thuộc tích chẵn lẻ của các thừa số âm ($(-a) \times (-b) = +ab$).
23. **`particle_state_logic` (6 structural assertions: `PS-01` đến `PS-06`):**
    - **PS-01 (Tích phân tuổi & Epsilon bảo vệ chia 1e-5):** MapGet `C617508B` đọc `Engine.DeltaTime` và `Particles.Lifetime` (default literal float `0.000000`), MapGet `978E232B` nhận fallback, Op Add `35AD33A9` tính `UpdatedAge = Age + DeltaTime`, và Op Max `2C49C012` kẹp `Lifetime` với literal default unlinked `0.000010` ($\epsilon = 10^{-5}$ guard), cam kết vào MapSet `7E54F741` với truy vết liên kết hai đầu.
    - **PS-02 (Nhận diện FirstFrame & Đa hợp vòng lặp):** Op Equal `19B1509A` phát hiện frame khởi tạo (`NonUpdatedAge == 0.0`) cam kết vào MapSet `052DF361`, và Select `51642936` đa hợp cờ `FirstFrame` theo `Module.Loop Particles Lifetime` (True nhận `(UpdatedAge >= LifetimeSafe OR NonUpdatedAge == 0.0)`, False nhận `NonUpdatedAge == 0.0`), cam kết vào MapSet `5B2C22A5:Transient.FirstFrame` với truy vết liên kết hai đầu.
    - **PS-03 (Định tuyến Static Switch Kill Particles & Compiler Tags):** Static Switch `3367D99E` phân 2 nhánh nối từ MapSet `5E62AF74` (True: literal `bIsInfinitelyLived=false`, `bCanDieWhenEmitterDeactivates=true`) và MapSet `AAF4A4F3` (False: literal `bIsInfinitelyLived=true`), định tuyến qua Output Compiler Tag `08A1E769` vào Output Module `B70EDAEE:OutputMap` với truy vết liên kết hai đầu.
    - **PS-04 (Nhánh True Finite Lifetime, Miễn tử FirstFrame & Kẹp SaturateFloat):** Op Greater Than `608B85FD` (`Lifetime > 1e-6`) AND với `Transient.FirstFrame` (`56F6E02A`) cấp quyền miễn tử, OR với Op Less Than `7B10A15F` (`UpdatedAge < LifetimeSafe`, xác thực liên kết hai đầu Pin A từ `679E86E6` $\leftarrow$ `C5BBFA6D:UpdatedAge`, Pin B từ `65E8A156` $\leftarrow$ `C5BBFA6D:LifetimeSafe`), AND với `DataInstance.Alive` thượng lưu (`2DE85E59`), và `NormalizedAge` tính qua Op Divide `E2D12CFA` (xác thực liên kết hai đầu Pin B từ `59807789` $\leftarrow$ `65E8A156:LifetimeSafe`) rồi kẹp chặt vào $[0, 1]$ qua Function Call `Saturate Float A4BB80C7` với truy vết liên kết hai đầu.
    - **PS-05 (Nhánh False Infinite/Looping, Modulo & Ngưỡng hủy khi Emitter Deactivate):** Op Modulo `216EAA41` quấn tuổi `UpdatedAge % LifetimeSafe` qua If `EF6BCF02` (xác thực liên kết hai đầu Pin Condition từ Op Logic AND `231F3A5B`), Op Subtract `96CD6946` trừ biên sai số literal `0.000100`, Op Greater Than `03C77A20` và Logic AND `F450A572` kích hoạt If `1DE1679C` (chân `bool if True` có default literal unlinked `false` để tiêu hủy hạt; chân `bool if False` bảo toàn `DataInstance.Alive` thượng lưu), và Op Divide `D3826A30` tính `NormalizedAge` thô không kẹp (xác thực liên kết hai đầu Pin B từ `58CD6C32` $\leftarrow$ `5A9D85C2` $\leftarrow$ `B47EA575:LifetimeSafe`) với truy vết liên kết hai đầu.
    - **PS-06 (Giới hạn tuần tự hóa AST, Bảo toàn Alive thượng lưu & Bất đối xứng kẹp tuổi):** Chân default MapGet mang tên `"None"` với default `0.000000` (giới hạn AST), `DataInstance.Alive` thượng lưu được bảo toàn bất biến trên cả 2 nhánh (True qua `2DE85E59`, False qua `1DE1679C`, không bao giờ hồi sinh hạt đã chết), và tính bất đối xứng trong kẹp tuổi (True kẹp qua SaturateFloat, False chia trực tiếp không kẹp).
24. **`ns_explosion_system_architecture` (6 structural assertions: `NSE-01` đến `NSE-06`):**
    - **NSE-01 (System Architecture, Fixed Bounds & Scalability Bitmask):** Bật cờ `system_fixed_bounds_enabled = True` với kích thước cố định `[-750, -750, -100]` đến `[750, 750, 750]`, Effect Type `NET_Gameplay_Burst` với tần số cập nhật `SpawnOnly`, phản ứng cull `DeactivateImmediate`, giải mã đầy đủ `qualityLevelMask` từ source UE 5.8 (Low -31: 15000 cm / 0.3x, Med -30: 20000 cm / ~0.6x, High -28: 30000 cm / 0.8x, Epic -24: 50000 cm / 1.0x, Cine -16: unculled), chính xác 8 Emitters enabled, 3 User Parameters (`User.Decal Material`, `User.Dirt Color`, `User.Smoke Color`), và SystemState cấu hình vòng đời `Loop Duration = 10s`, `Loop Behavior = Once`.
    - **NSE-02 (Ghép Nối Leader-Follower Ribbon Liên Emitter):** Emitter 0 `Streamers_Source` chạy trên CPUSim với Sprite Renderer bị vô hiệu hóa (`enabled = false`) đóng vai trò hạt dẫn đường vô hình; Emitter 1 `Streamers` chạy trên CPUSim với `NiagaraRibbonRendererProperties` kích hoạt, gọi module `SpawnParticlesFromOtherEmitter` trong EmitterUpdate với Attribute Reader trỏ chính xác đến `Streamers_Source`, và `SampleParticlesFromOtherEmitter` trong ParticleSpawn lấy mẫu tọa độ/vận tốc từ Emitter 0.
    - **NSE-03 (Kiến Trúc Stateless Tri-Renderer Flash):** Emitter 2 `Decal_Light_Flash` chạy ở chế độ Stateless Emitter kích hoạt đồng thời cả 3 renderers: `NiagaraDecalRendererProperties`, `NiagaraLightRendererProperties`, và `NiagaraSpriteRendererProperties`; giai đoạn StatelessSimulate gọi module `Light Attributes` với liên kết tham số `Radius` $\to$ `System.LightRadius`.
    - **NSE-04 (Đồng Bộ Khối Lửa Explosion & Bụi Đất GroundDust):** Emitter 3 `Explosion` (CPUSim) và Emitter 7 `GroundDust` (GPUComputeSim) dùng chung flipbook vật liệu `MI_ExplosionRoil_8x8.MI_ExplosionRoil_8x8` với renderer enabled; Explosion thực thi cơ chế spawn kép (Burst qua native dynamic input `RandomRangeInt` + Rate qua `FloatFromCurve003` điều khiển bởi `Emitter.LoopedAge` suy giảm về 0 tại cutoff $t = 0.25\text{s}$) và InitializeParticle liên kết `Module.Color` với tham số người dùng `User.Smoke Color`.
    - **NSE-05 (Phân Nhánh Hiển Thị Debris & Burst Kép SparkDebris):** Emitter 4 `Debris` (GPUComputeSim) điều khiển đồng thời Mesh và Sprite Renderer phân tách bằng `PartitionParticles` và assignment node `SetVariables_BAA67E73` gán `Module.Particles.VisibilityTag` qua dynamic input `MakeCustomIntFromBool` (Mesh Renderer `RendererVisibility = 1`, Sprite Renderer `RendererVisibility = 0`, cùng bind `Particles.VisibilityTag`); Emitter 5 `SparkDebris` (GPUComputeSim) thực thi 2 đợt burst enabled (Burst 0 qua `RandomRangeInt`, Burst 1 gán `Module.Spawn Count = 1000` cho Spawn Group 1).
    - **NSE-06 (Component Renderers Vật Lý & Liên Kết User.Dirt Color):** Emitter 6 `NE_PostProcess` (CPUSim) khởi tạo đúng 2 `NiagaraComponentRendererProperties` (`PostProcessComponent` và `CameraShakeSourceComponent` với `ComponentCountLimit = 1` liên kết template `CS_Explosion_01`); Emitter Debris liên kết `Module.Color` với tham số người dùng `User.Dirt Color`.
25. **`ndc_footsteps_architecture` (6 dedicated architectural invariants: `NDC-01` đến `NDC-06`):**
    - **NDC-01 (Channel Identity & Schema Contract):** Kênh `NDC_Footsteps` thuộc class `NiagaraDataChannel_GameplayBurst`, khai báo đủ 8 biến payload (`Position`, `Normal`, `SurfaceType`, `Distance`, `Facing`, `FootstepType`, `Velocity`, `Color`), bật `bKeepPreviousFrameData = True`, và trỏ `DefaultSystemToSpawn` về `/Game/NiagaraExamples/FX_NDC/NS_NDC_Footsteps`.
    - **NDC-02 (Producer Calling Contract & Override Fallback):** Node `Write To Niagara Data Channel` trong `AN_Footstep.NDCSystem` bật cả `bVisibleToNiagaraCPU = true` và `bVisibleToNiagaraGPU = true`, bind kênh `NDC_Footsteps`; node `Make (NDCAccess Context Gameplay Burst) Instance` cấu hình `bOverrideSystemToSpawn = true` kết hợp link động biến `SystemToSpawn`.
    - **NDC-03 (Producer Coordinate Space Contract):** Producer link 5 chân tọa độ thế giới (`Position`, `Normal`, `Facing`, `Velocity`, `FootstepType`) và giữ 3 chân default unlinked (`SurfaceType`, `Distance`, `Color` default đen `0,0,0,1`).
    - **NDC-04 (Consumer Binding & 1-Frame Latency Contract):** Module `SetVariables` trong `SystemUpdate` của `NS_NDC_Footsteps` bind `System.NDCRead` trỏ vào `NDC_Footsteps` qua class `NiagaraDataInterfaceDataChannelRead`, bật `bAutoLinkToSpawningNDC = True`, và cấu hình `bReadCurrentFrame = False` (độ trễ 1 frame tách biệt giữa tick ghi và tick đọc).
    - **NDC-05 (Renderer Boundaries & Culling Invariants):** Emitter `Decal` bắt buộc chạy trên `CPUSim` (`NiagaraDecalRendererProperties` với `SourceMode = Particles`), hai Emitter `Smoke` và `Debris` chạy trên `GPUComputeSim`; `Debris` cấu hình `NiagaraMeshRendererProperties` với 3 static meshes rubble.
    - **NDC-06 (Lifecycle Management & Pooling Invariant):** Module `CompleteIfUnused` trong `SystemUpdate` cấu hình thời gian chờ `UnusedTimeTillInactive = 3.0s` sau khi `NumParticles == 0` trước khi chuyển sang Inactive và giải phóng về object pool.
    - **Negative Controls (`NEG-NDC-01` đến `NEG-NDC-06`):** Kiểm chứng đột biến bộ nhớ 6 lỗi cấu hình (xóa Position, mutate bOverrideSystemToSpawn sang false, ngắt link Position pin, mutate bReadCurrentFrame sang True, mutate Decal sang GPUComputeSim, đổi timeout sang 10s) $\to$ Toàn bộ 6 bài negative controls đều kích hoạt FAIL tương ứng như thiết kế (100% PASS).
26. **`simulation_stages_and_grid2d_lifecycle` (4 stage configuration invariants: `STAGE-01` đến `STAGE-04`):**
    - **STAGE-01 (GPU Target & Single Emitter):** System `RenderTargetTexturePainter` có đúng 1 Emitter `PaintGrid` chạy trên `GPUComputeSim` và `enabled = True`.
    - **STAGE-02 (4 Stages Enabled & Sequential Order):** Emitter cấu hình đúng 4 simulation stages tuần tự: `PaintToGrid` $\to$ `BlurGrid` $\to$ `AdvectGrid` $\to$ `RenderGridToRenderTarget`, tất cả đều `enabled = True`.
    - **STAGE-03 (DataInterface Iteration & Bindings):** Cả 4 stages đều có `IterationSource = DataInterface`; 3 stage đầu liên kết tham số `Emitter.Grid2D Collection`, stage cuối liên kết `Emitter.Render Target 2D`.
    - **STAGE-04 (Multi-Pass Iterations & ExecuteBehavior):** Mảng số lần lặp tương ứng là `[1, 4, 1, 1]` (`BlurGrid` lặp 4 multi-pass dispatches), và toàn bộ 4 stages đều có `ExecuteBehavior = Always`.
    - **Negative Controls (`NEG-STAGE-01` đến `NEG-STAGE-04`):** Đột biến bộ nhớ CPUSim, đảo thứ tự stage, đổi binding sai mục tiêu, và giảm `BlurGrid.NumIterations` từ 4 về 1 $\to$ Toàn bộ 4 negative controls đều bắt đúng lỗi (100% PASS).
    - **Evidence Raw Dumps Lưu Trữ Tại `Evidence/Raw/`:**
      * [`BlurGridValues_GraphInspection.json`](Raw/BlurGridValues_GraphInspection.json) (40.8 KB, 16 nodes, 53 pins, Custom HLSL 4-corner tap).
      * [`AdvectGrid_GraphInspection.json`](Raw/AdvectGrid_GraphInspection.json) (110.1 KB, 45 nodes, 153 pins, Semi-Lagrangian Advection).
      * [`InitializeGridToRenderTargetSize_GraphInspection.json`](Raw/InitializeGridToRenderTargetSize_GraphInspection.json) (15.9 KB, 6 nodes, 21 pins).
      * [`RenderGrid_GraphInspection.json`](Raw/RenderGrid_GraphInspection.json) (24.1 KB, 11 nodes, 29 pins, `Set Render Target Value`).
      * [`EmitterSpawn_GraphInspection.json`](Raw/EmitterSpawn_GraphInspection.json) (129.8 KB, node index 29 `NumAttributes = 4`).
27. **`scalability_invariants` (4 invariants: `SCAL-01` đến `SCAL-04`):**
    - **SCAL-01 (Định danh Effect Type, Tần số cập nhật & Phản ứng Cull):** `NET_Gameplay_Burst` cấu hình `UpdateFrequency = SpawnOnly`, `CullReaction = DeactivateImmediate`, `allow_culling_for_local_players = True`, và `SignificanceHandler = UNiagaraSignificanceHandlerAge`.
    - **SCAL-02 (Thang đo Distance Culling qua 5 mức chất lượng):** `NET_Gameplay_Burst.system_scalability` cấu hình chính xác 5 mức chất lượng theo qualityLevelMask: Low (-31) `maxDistance = 15000 cm` (150m), Medium (-30) `maxDistance = 20000 cm` (200m), High (-28) `maxDistance = 30000 cm` (300m), Epic (-24) `maxDistance = 50000 cm` (500m), Cine (-16) `bCullByDistance = False` (không giới hạn khoảng cách).
    - **SCAL-03 (Thang đo Spawn Count Scaling của Emitters):** `NET_Gameplay_Burst.emitter_scalability` cấu hình 3 mức scale số lượng hạt: Low = 0.30 (30%), Medium = 0.60 (60%), High = 0.80 (80%), tất cả đều bật `bScaleSpawnCount = True`.
    - **SCAL-04 (Tích hợp System & Yêu Cầu Fixed Bounds):** System `NS_Explosion` liên kết trực tiếp tới `NET_Gameplay_Burst`, bật `system_fixed_bounds_enabled = True` với kích thước `Min=(X=-750, Y=-750, Z=-100)`, `Max=(X=750, Y=750, Z=750)` thỏa mãn điều kiện bắt buộc của `NiagaraWorldManager.cpp:2163-2166` để cho phép View Frustum Pre-Culling.
    - **Negative Controls (`NEG-SCAL-01` đến `NEG-SCAL-04`):** Đột biến bộ nhớ `Continuous`, đổi Low `maxDistance = 50000`, đổi Low `spawnCountScale = 1.0`, và tắt `system_fixed_bounds_enabled` $\to$ Toàn bộ 4 negative controls đều bắt đúng lỗi (100% PASS).
    - **Evidence Raw Dumps Lưu Trữ Tại `Evidence/Raw/`:**
      * [`NET_Gameplay_Burst_Inspection.json`](Raw/NET_Gameplay_Burst_Inspection.json) (8.8 KB, trích xuất cấu hình đầy đủ của `NET_Gameplay_Burst`).
      * [`NS_Explosion_SystemInspection.json`](Raw/NS_Explosion_SystemInspection.json) (455.5 KB, trích xuất toàn diện của `NS_Explosion`).

28. **`stateless_invariants` (4 invariants: `STATELESS-01` đến `STATELESS-04`):**
    - **STATELESS-01 (Định danh Emitter, Class, Template & FeatureMask):** Emitter `Decal_Light_Flash` chạy ở chế độ `Stateless`, kế thừa `NiagaraStatelessEmitter`, trỏ tới template `/Script/Niagara.Default__NiagaraStatelessEmitterDefault`, và sở hữu `FeatureMask = 3` (bật cả `ExecuteCPU` và `ExecuteGPU`).
    - **STATELESS-02 (Timing giải tích 3 tầng & Single Burst Spawn):** Cấu hình `LoopBehavior = Once`, `LoopDuration = 7.0s`, `ParticleLifetime = 10.0s`, cơ chế sinh hạt `Burst` với số lượng hạt `SpawnCount = 1` tại thời điểm $t = 0.0\text{s}$.
    - **STATELESS-03 (Bộ ba Renderer đồng vị trí & SimTarget=CPUSim):** Kích hoạt đồng thời 3 renderers: `NiagaraDecalRendererProperties`, `NiagaraLightRendererProperties`, và `NiagaraSpriteRendererProperties`. Đạt `SimTarget = CPUSim` do `LightRenderer` bắt buộc chạy trên CPU.
    - **STATELESS-04 (25 Modules Template, 6 Modules Enabled & Compiled Dataset):** Khai báo đủ 25 stateless modules trong template, chính xác 6 enabled modules (`Initialize Particle`, `Solve Forces And Velocity`, `Decal Attributes`, `Dynamic Material Parameters`, `Light Attributes`, `Scale Sprite Size`) và 5 biến hạt đã biên dịch trong dataset (`Position`, `DecalOrientation`, `DecalSize`, `DecalFade`, `UniqueID`).
    - **Negative Controls (`NEG-STATELESS-01` đến `NEG-STATELESS-04`):** Đột biến bộ nhớ mode Standard, đổi LoopDuration sang 1s, gỡ bỏ Decal Renderer, và xóa biến DecalFade $\to$ Toàn bộ 4 negative controls đều bắt đúng lỗi (100% PASS).
    - **Evidence Raw Dumps Lưu Trữ Tại `Evidence/Raw/`:**
      * [`NS_Explosion_Decal_Light_Flash_Inspection.json`](Raw/NS_Explosion_Decal_Light_Flash_Inspection.json) (17.3 KB, trích xuất cấu hình emitter stateless).
      * [`NiagaraStateless_Explosion_Modules.json`](Raw/NiagaraStateless_Explosion_Modules.json) (24.7 KB, trích xuất 25 module và compiled dataset).
29. **`parameter_architecture_invariants` (4 invariants: `PARAM-01` đến `PARAM-04`):**
    - **PARAM-01 (Định danh NPC, Namespace, Liên kết Source MPC & Bộ đệm Serialized 32 Bytes):** Xác minh `NPC_NiagaraExamples` thuộc class `NiagaraParameterCollection`, namespace `NPC_NiagaraExamples`, liên kết một chiều tới `MPC_NiagaraExamples` qua `SourceMaterialCollection`, chứa đúng 6 tham số với kích thước bộ đệm `ParameterData` serialized chính xác 32 bytes.
    - **PARAM-02 (Bao đóng phụ thuộc Package của NPC trên 15 Systems):** Xác minh `NPC_NiagaraExamples` có quan hệ phụ thuộc package (package dependency closure) từ Asset Registry tới đúng 15 Niagara Systems trong dự án (bao gồm `NS_Explosion`, `NS_Dirt_Explosion`, `NS_Fire`, `NS_NDC_Footsteps_Fire`, `NS_Chimney_Smoke`); không suy diễn cả 15 systems đều đọc mọi tham số gió.
    - **PARAM-03 (Schema dự án NPD CoreParameters với 17 biến chuẩn hóa):** Xác minh asset `CoreParameters` thuộc class `NiagaraParameterDefinitions` (module `NiagaraEditor`), khai báo đúng 17 biến `ScriptVariables` chuẩn hóa bao gồm các biến hạt cốt lõi (`Particles.Position`, `Particles.Color`, `Particles.Velocity`, `Particles.NormalizedAge`).
    - **PARAM-04 (Giao diện User Parameters per-instance của NS_Explosion):** Xác minh `NS_Explosion` phơi bày đúng 3 User Parameters: `User.Decal Material`, `User.Dirt Color`, và `User.Smoke Color` qua store `FNiagaraUserRedirectionParameterStore`.
    - **Negative Controls (`NEG-PARAM-01` đến `NEG-PARAM-04`):** Đột biến bộ nhớ Namespace thành `Mutated_Namespace`, giảm `total_matches` từ 15 về 5, xóa biến `Particles.Position`, và xóa biến `User.Dirt Color` $\to$ Toàn bộ 4 negative controls đều bắt đúng lỗi (100% PASS).
    - **Evidence Raw Dumps Lưu Trữ Tại `Evidence/Raw/`:**
      * [`NPC_NiagaraExamples_Inspection.json`](Raw/NPC_NiagaraExamples_Inspection.json) (4.3 KB).
      * [`NPC_NiagaraExamples_Referencers.json`](Raw/NPC_NiagaraExamples_Referencers.json) (2.1 KB).
      * [`CoreParameters_NPD_Inspection.json`](Raw/CoreParameters_NPD_Inspection.json) (10.9 KB).
      * [`NS_Explosion_UserParameters.json`](Raw/NS_Explosion_UserParameters.json) (1.2 KB).

> **Kiểm Thử Hồi Quy Đột Biến Bộ Nhớ Động (Dynamic Automated In-Memory Regression Test):**  
> Mỗi lần chạy script audit (`simple_mcp_test.py`), hệ thống tự động thực thi chu trình kiểm thử:
> 1. **Baseline Test:** Xác nhận động: 14 explained, 0 unverified toàn Inventory, 0 unverified trong các tài liệu đang audit, `audit_verdict = CITATION_AND_STRUCTURAL_ASSERTIONS_VERIFIED`.
> 2. **Fault Injection Test (SpawnRate):** Cố tình ngắt Pin A của Multiply `8576858C` trong bản sao bộ nhớ của `SpawnRate` $\to$ Xác nhận assertion `SR-03` lập tức FAIL, `audit_verdict = AUDIT_FAILED`.
> 3. **Fault Injection Test (NS_Explosion):** Cố tình đổi `maxDistance` của NET_Gameplay_Burst thành 1 cm trong bản sao bộ nhớ $\to$ Xác nhận assertion `NSE-01` lập tức FAIL, `audit_verdict = AUDIT_FAILED`.
> 4. **NDC Architectural Invariants & Negative Controls:** 6/6 Invariants PASS + 6/6 Negative Controls PASS.
> 5. **Simulation Stage Invariants & Negative Controls:** 4/4 Invariants PASS + 4/4 Negative Controls PASS.
> 6. **Scalability Invariants & Negative Controls:** 4/4 Invariants PASS + 4/4 Negative Controls PASS.
> 7. **Stateless Architectural Invariants & Negative Controls:** 4/4 Invariants PASS + 4/4 Negative Controls PASS.
> 8. **Parameter Architecture Invariants & Negative Controls:** 4/4 Invariants PASS + 4/4 Negative Controls PASS.
> Quá trình fault injection tuyệt đối chỉ diễn ra trong bộ nhớ RAM, không can thiệp hay sửa đổi raw dumps trên đĩa hoặc asset Unreal Engine.

> **Đánh giá phạm vi Unverified Modules & Đối chiếu bằng chứng:** Toàn bộ 358/358 Citations PASS, 241/241 Targeted Structural Assertions PASS trên 24 suites, 6/6 Dedicated NDC Invariants PASS + 6/6 NDC Negative Controls PASS, 4/4 Stage Invariants PASS + 4/4 Stage Negative Controls PASS, 4/4 Scalability Invariants PASS + 4/4 Scalability Negative Controls PASS, 4/4 Stateless Invariants PASS + 4/4 Stateless Negative Controls PASS, và 4/4 Parameter Architecture Invariants PASS + 4/4 Parameter Negative Controls PASS. Toàn bộ 22/22 Negative Controls khép kín 100%. Báo cáo lưu trữ tại [`Evidence/CitationValidation.json`](CitationValidation.json).

---

## 6. Giới Hạn Kiểm Tra & Điểm Cần Lưu Ý Khi Tự Động Hóa (Audit Disclaimers)

1. **Chế độ Read-Only:** Tuân thủ tuyệt đối quy tắc làm việc, nghiên cứu này không thực hiện compile lại, save đè hay thay đổi bất kỳ file asset nào của dự án hoặc engine.
2. **Không dùng bài viết làm bằng chứng:** Mọi bằng chứng kỹ thuật bắt buộc phải trích xuất từ file nguồn C++ (`file:line:symbol`), mã lệnh USF/HLSL hoặc file dump JSON thô từ phiên live MCP, không dùng bài viết giải thích làm bằng chứng cho chính nó.
3. **Khả năng hiển thị GPU Readback:** Việc bật `EnableGpuParticleReadback=1` chỉ dùng cho mục đích chẩn đoán lỗi trong môi trường Editor/Test, không phản ánh hiệu năng FPS của bản build thương mại đã tối ưu.
4. **Phiên bản C++:** Các đường dẫn header và class name được đối chiếu trực tiếp trên cây thư mục nguồn UE 5.8.3 chính thức.

### 6. Source-Only Architectural Modules (Batch 03)
- Các tài liệu 06_NiagaraScriptingAndExtensibility.md, 07_NiagaraSimCacheArchitecture.md, 08_NiagaraNeighborGrid3D.md và PriorityModulesAndDataInterfaces.md được xây dựng thuần túy từ mã nguồn C++ (CL58210709).
- Không có đối chiếu Live Asset (do không tìm thấy sample trong NiagaraExamples với các truy vấn đã thực hiện). Trạng thái giữ nguyên runtime_verified=0.

### Batch 03 — kiểm tra bàn giao (04/10/2026)
- Ba chương mới vẫn là **WIP / source-only**. Không dùng các test của bộ tài liệu cũ để chứng minh toàn bộ diễn giải mới.
- Codex đối chiếu các điểm rủi ro chính với source UE 5.8.3: usage mask, Position/LWC, Scratch Pad output/export, force trước solver, SimCache completion/RT2D readback, NeighborGrid capacity/index/clear và 6 đường dẫn module trên đĩa.
- Đính chính cuối: `BeginWrite` reset, nối dùng `BeginAppend`; solver chuyển force thành acceleration; reader phải kiểm tra index/snapshot; không quy GenerateLocationEvent thành death/collision event khi chưa inspect graph.
- Kiểm tra độc lập đã chạy: `run_parameter_architecture_invariants()` — 4 configuration checks và 4 negative controls PASS. Không chạy lại hoặc xác nhận độc lập toàn bộ baseline 358 citations/241 assertions trong lượt bàn giao này.
- Chưa compile recipes, chưa kiểm chứng runtime/visual/performance. Inventory 24 mục là danh sách ưu tiên, không phải chứng nhận coverage toàn Niagara. Nhãn inherited `explained`/`inspected` cần tra evidence cũ theo từng mục trước khi dùng làm bằng chứng.
