> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Kiến Trúc Hệ Thống Tham Số Dùng Chung Trong UE 5.8: Niagara Parameter Definitions (NPD), Parameter Collections (NPC) & User Parameters

> **Tài liệu Kỹ thuật Phân tích Kiến trúc Niagara UE 5.8 (Architectural Synthesis)**  
> **Dự án kiểm chứng:** `ExampleProject` | **Unreal Engine:** `5.8.3`  
> **Đối tượng đối chiếu:** `NPC_NiagaraExamples`, `MPC_NiagaraExamples`, `CoreParameters`, `NS_Explosion`  
> **Ranh giới thẩm định:** `runtime_verified = 0`, `visually_reviewed = 0` (Phân tích mã nguồn C++ và cấu hình asset tĩnh)

---

## 1. Tổng Quan: Phân Định Rạch Ròi Bốn Trụ Cột Tham Số

Trong kiến trúc Niagara của Unreal Engine 5.8, hệ thống tham số không phải là một khối đơn lẻ mà được cấu thành từ **bốn trụ cột độc lập** với phạm vi (scope), vòng đời (lifecycle), và ranh giới thực thi hoàn toàn tách biệt:

```mermaid
graph TD
    subgraph EditorTime["1. Editor & Design Time (Project-Level Schema)"]
        NPD["Niagara Parameter Definitions (NPD)<br/>UNiagaraParameterDefinitions<br/>(NiagaraEditor Module)<br/>Catalog chuẩn hóa tên, kiểu, default, metadata<br/>Không tồn tại ở Runtime / Cooked"]
    end

    subgraph SharedRuntime["2. Shared Global Runtime Bus (World-Level Scope)"]
        NPC["Niagara Parameter Collection (NPC)<br/>UNiagaraParameterCollection<br/>Asset định nghĩa namespace & kiểu biến"]
        MPC["Material Parameter Collection (MPC)<br/>UMaterialParameterCollection<br/>Owner độc quyền của các biến liên kết"]
        NPCI["Niagara Parameter Collection Instance (NPCI)<br/>UNiagaraParameterCollectionInstance<br/>Duplicate theo World & FNiagaraParameterStore<br/>Nhận cập nhật từ Source MPC"]
        NPC -->|StaticDuplicateObject theo World| NPCI
        MPC -.->|Luồng một chiều MPC-driven| NPCI
    end

    subgraph InstanceRuntime["3. Per-Instance Exposed Parameters (Actor-Level Scope)"]
        NC["UNiagaraComponent (Placed in Level / Spawned)"]
        UP["User Parameters (User.XYZ)<br/>FNiagaraUserRedirectionParameterStore<br/>Override độc lập trên từng instance"]
        NC --> UP
    end

    subgraph ExecutionStack["4. Simulation Execution Namespace (Particle / Emitter / System Scope)"]
        PM["Niagara Parameter Map (ParameterMapGet / Set)"]
        SYS["System.XYZ: Chia sẻ giữa các Emitters"]
        EMI["Emitter.XYZ: Cục bộ trong 1 Emitter"]
        PART["Particles.XYZ: Mảng SoA (FloatBuffer / HalfBuffer)"]
        TRAN["Transient.XYZ: Biến cào tạm thời (Scratchpad)"]
        
        PM --> SYS
        PM --> EMI
        PM --> PART
        PM --> TRAN
    end

    NPD -.->|Propagate Schema / Renames| PM
    NPCI ==>|NPC.Namespace.Var| PM
    UP ==>|User.Var| PM
```

---

## 2. Bóc Tách Bản Chất Kỹ Thuật Từng Trụ Cột (Source-Backed Mechanics)

### 2.1. Niagara Parameter Definitions (NPD) – Thư Viện Chuẩn Hóa Schema Cấp Dự Án
- **Tập tin nguồn C++:** `NiagaraParameterDefinitions.h:51-113` & `NiagaraParameterDefinitions.cpp` (Nằm trong module **`NiagaraEditor`**).
- **Lớp đại diện:** `UNiagaraParameterDefinitions` kế thừa từ `UObject`.
- **Cơ chế lưu trữ:**
  * Thuộc tính `ScriptVariables`: Mảng `TArray<TObjectPtr<UNiagaraScriptVariable>> ScriptVariables` quản lý từng tham số chuẩn hóa.
  * Mỗi `UNiagaraScriptVariable` đóng gói:
    - `Variable`: Tên biến (`FNiagaraVariable::Name`) và kiểu dữ liệu (`TypeDefHandle`).
    - `DefaultMode`: Chế độ mặc định `ENiagaraDefaultMode` (`Value` hoặc `Binding`).
    - `DefaultBinding`: Liên kết mặc định `FNiagaraScriptVariableBinding` (ví dụ `Particles.Position` bind về `Engine.Emitter.SimulationPosition`).
    - `Metadata`: `FNiagaraVariableMetaData` chứa mô tả tiếng Anh chuẩn, đơn vị hiển thị (`DisplayUnit`), mã băm duy nhất `VariableGuid`, điều kiện ẩn/hiện (`EditCondition`).
- **Cơ chế đồng bộ hóa (Propagation & Synchronization):**
  * Danh sách đăng ký: `TArray<TObjectPtr<UNiagaraParameterDefinitions>> ExternalParameterDefinitionsSubscriptions`.
  * Hàm `INiagaraParameterDefinitionsSubscriber::SynchronizeWithParameterDefinitions()`: Khi một Technical Artist đổi tên (`OnParameterRenamed`), đổi kiểu dữ liệu (`TypeDefHandle`), hoặc thay đổi metadata trong file NPD, Editor chỉ duyệt và cập nhật những biến script được đánh dấu đăng ký tường minh (`bSubscribedToParameterDefinitions == true`) trên các Systems, Emitters và Scripts có trong danh sách subscriptions.
  * **Rào chắn phạm vi:** NPD không tự ý quét hay ghi đè toàn bộ project một cách bừa bãi. Ngoài ra, trong kiến trúc hiện tại, không có bằng chứng mã nguồn hay cấu hình asset cho thấy asset NPC (`UNiagaraParameterCollection`) có cơ chế tự động subscribe hoặc đồng bộ trực tiếp từ NPD.
- **Ranh giới then chốt (Epistemic Boundary):**
  * NPD là **công cụ thuần Editor (Editor-only design-time catalog)** thuộc module `NiagaraEditor`.
  * Nó hoàn toàn **không lưu trữ giá trị runtime** và **không được đóng gói vào Cooked Build**.
  * Vai trò duy nhất của NPD là bảo đảm tính nhất quán về quy ước đặt tên (Naming Convention) và định dạng dữ liệu trong các dự án quy mô lớn có hàng trăm VFX Artist cùng làm việc, với điều kiện các asset chủ động đăng ký subscription.

---

### 2.2. Niagara Parameter Collection (NPC) & Instance (NPCI) – Xe Buýt Dữ Liệu Toàn Cục
- **Tập tin nguồn C++:** `NiagaraParameterCollection.h:18-250` & `NiagaraParameterCollection.cpp:20-360` (Nằm trong module **`Niagara`** runtime).
- **Cặp lớp kiến trúc:**
  1. `UNiagaraParameterCollection` (Asset Data):
     - `Namespace`: Tên không gian định danh (ví dụ `NPC_NiagaraExamples`).
     - `Parameters`: Mảng `TArray<FNiagaraVariable>` định nghĩa danh sách các biến được phơi bày.
     - `SourceMaterialCollection`: Con trỏ `TObjectPtr<UMaterialParameterCollection>` liên kết sang Material System.
     - `DefaultInstance`: Instance mặc định `UNiagaraParameterCollectionInstance`.
     - `CompileId`: Mã định danh biên dịch `FGuid`.
  2. `UNiagaraParameterCollectionInstance` (Runtime Data Container):
     - `Collection`: Trỏ ngược về asset cha `UNiagaraParameterCollection`.
     - `ParameterStorage`: Bộ chứa byte phẳng **`FNiagaraParameterStore`** lưu trữ dữ liệu thực tế tại runtime.
- **Cơ chế quản lý Instance theo World (Ownership & World Lifecycle):**
  * Căn cứ `NiagaraWorldManager.cpp:676-699` (`FNiagaraWorldManager::GetParameterCollection`), engine quản lý các instance NPCI theo từng `UWorld`. Khi một World yêu cầu NPC, nếu chưa có trong map `ParameterCollections`, engine tạo instance bằng cách **duplicate từ `DefaultInstance` của asset sang World** (`StaticDuplicateObject(DefaultInstance, World)`).
  * Trong môi trường Editor (`#if WITH_EDITOR`), engine thực hiện liên kết store: `DefaultInstance->GetParameterStore().Bind(&(*OverrideInst)->GetParameterStore())`. Do đó, giá trị mặc định được chỉnh sửa trên UI Editor sẽ phản ánh trực tiếp sang World instance; **không có sự cách ly tuyệt đối trong Editor**.
  * Hàm `Bind(UWorld* World)` (`NiagaraParameterCollection.cpp:121-153`) **không tạo instance**, mà chỉ cấu hình instance hiện có: tìm `UMaterialParameterCollectionInstance`, đăng ký các lambda delegates (`OnScalarParameterUpdated`, `OnVectorParameterUpdated`), và khởi tạo giá trị ban đầu qua `BuildCollectionValues()` cùng `RefreshSourceParameters()`.
  * Ranh giới kiểm chứng: NPC không tự động đồng bộ qua mạng (không có built-in replication); việc replication (nếu có) hoàn toàn do tầng gameplay quản lý hoặc qua replication của MPC. Không suy diễn độ trễ khung hình cố định khi chưa có trace GPU.
- **Luồng dữ liệu một chiều từ Source MPC (MPC-Driven Flow):**
  * Cơ chế đồng bộ giữa Material Parameter Collection và Niagara Parameter Collection là **luồng một chiều (Source MPC $\to$ NPCI)**.
  * Khi `Bind(UWorld*)` được gọi, NPCI gắn lambda callback vào delegates `OnScalarParameterUpdated` và `OnVectorParameterUpdated` của MPC Instance. Khi MPC thay đổi giá trị, lambda ghi nhận tên tham số vào tập hợp `DirtyScalarParameters` hoặc `DirtyVectorParameters` (được bảo vệ bởi `DirtyParameterLock`).
  * Trong hàm `UNiagaraParameterCollectionInstance::Tick(UWorld* World)` (`NiagaraParameterCollection.cpp:283-318`), nếu phát hiện có dirty parameters, engine thực thi `RefreshSourceParameters()` để đọc giá trị mới nhất từ MPC Instance ghi vào `ParameterStorage`, sau đó gọi `ParameterStorage.Tick()` để đẩy các thay đổi sang các parameter store của hệ thống/emitter đã liên kết (`BoundStores`).
- **Ngăn chặn xung đột tham số (`CheckConflictWithSourceMpc`) & Hướng dẫn API:**
  * Căn cứ `NiagaraParameterCollection.cpp:523-547` và các hàm setter (`555-625`), mọi setter runtime trên NPCI (`SetBoolParameter`, `SetFloatParameter`, `SetVectorParameter`, `SetColorParameter`) đều gọi hàm kiểm tra xung đột `CheckConflictWithSourceMpc`.
  * Nếu một tham số tồn tại trong `SourceCollection` (`SourceCollection->GetParameterId(Param.GetName()).IsValid()`), engine lập tức ghi log warning (`LogNiagara, Warning: Failed to set parameter... This parameter is driven by the source MPC`) và **bỏ qua hoàn toàn lệnh gán (return ngay lập tức)**, không ghi đè vào `ParameterStorage`.
  * **Quy chuẩn Owner & Lựa chọn API (Owner/API Guidance):**
    - Với các tham số liên kết từ MPC: **Source MPC là Single Source of Truth / Owner duy nhất**. Code gameplay hoặc Blueprint **bắt buộc phải gọi API của MPC** (`SetScalarParameterValue`, `SetVectorParameterValue` trên `UMaterialParameterCollectionInstance`), tuyệt đối không gọi NPCI setter.
    - Với các tham số thuần Niagara (không có trong Source MPC): Gameplay có thể điều khiển trực tiếp thông qua API của NPCI hoặc `UNiagaraFunctionLibrary::SetNiagaraVariable...`.
- **Phân định kiểu dữ liệu Vector (Vector3 vs FLinearColor):**
  * Trong MPC, toàn bộ vector parameters bản chất được lưu và biểu diễn dưới dạng `FLinearColor` (4 floats: R, G, B, A).
  * Trong Niagara NPC, tham số hướng gió hoặc vector có thể được định nghĩa là `FVector3f` (3 floats: X, Y, Z). Khi đồng bộ, delegate MPC truyền `FLinearColor` và engine gán giá trị tương ứng vào `FNiagaraVariable`. Technical Artist cần phân biệt rõ số lượng kênh giữa hai hệ thống để tránh hiểu nhầm về alpha/kênh thứ 4.

---

### 2.3. User Parameters – Tham Số Cấp Instance Trên Actor
- **Tập tin nguồn C++:** `NiagaraUserRedirectionParameterStore.h:14-60` & `NiagaraParameterStore.h:160-240`.
- **Lớp đại diện:** `FNiagaraUserRedirectionParameterStore` kế thừa từ `FNiagaraParameterStore`.
- **Cơ chế hoạt động:**
  * Mỗi `UNiagaraComponent` sở hữu một `FNiagaraUserRedirectionParameterStore OverrideParameters`.
  * Tất cả các tham số User đều mang tiền tố bắt buộc: **`User.`** (ví dụ `User.Decal Material`, `User.Dirt Color`).
  * Khi System Script thực thi lệnh đọc `User.XYZ`, store này sẽ kiểm tra xem component cụ thể có ghi đè giá trị hay không:
    - Nếu có override trên Component: Trả về giá trị ghi đè cục bộ.
    - Nếu không override: Trả về giá trị mặc định được lưu trên asset `UNiagaraSystem` gốc.
- **Ý nghĩa thực chiến:** Cho phép Level Designer đặt 50 vụ nổ hoặc 50 ngọn đuốc trong map và đổi màu sắc/kích thước/vật liệu của từng ngọn đuốc thông qua Details Panel hoặc Blueprint mà không cần nhân bản thành 50 asset Niagara System khác nhau.

---

### 2.4. Bản Chất Bộ Nhớ: `FNiagaraParameterStore`
Toàn bộ tham số trong NPCI, System Instance và Component User Parameters đều dựa trên một cấu trúc bộ nhớ chung hiệu năng cao là **`FNiagaraParameterStore`**:
- **Cơ chế lưu trữ & Truy xuất dữ liệu:**
  * **Tra cứu tham số (Lookup):** Thực hiện bằng `FNiagaraVariable` (gồm tên `FName` và kiểu `FNiagaraTypeDefinition`) thông qua hàm tìm kiếm chỉ mục `FNiagaraParameterStore::FindParameterOffset`.
  * **Liên kết và sao chép dữ liệu (Binding & Fast Offset Copy):** Khi các parameter stores đã được liên kết (`Bind`), engine duy trì mảng `SortedParameterOffsets` (`TArray<FNiagaraVariableWithOffset>`). Trong các chu kỳ cập nhật (`Tick()`) hoặc đồng bộ dữ liệu giữa các store đã bind, engine sao chép trực tiếp theo mảng byte offsets đã xác định trước mà không phải tra cứu lại tên biến.
  * `ParameterData`: Mảng byte phẳng liên tục **`TArray<uint8> ParameterData`** chứa dữ liệu thô của các kiểu dữ liệu giá trị (value types).
  * `DataInterfaces`: Mảng con trỏ `UNiagaraDataInterface*` (nếu tham số là giao diện dữ liệu).
  * `UObjects`: Mảng con trỏ `UObject*` (nếu tham số là Material, StaticMesh, v.v.).
- **Ranh giới kích thước bộ nhớ & Hiệu năng:**
  * Kích thước **32 bytes** là độ dài serialized của mảng `ParameterData` quan sát trực tiếp trên `DefaultInstance` của asset mẫu `NPC_NiagaraExamples` (chứa 6 tham số: 1 `FVector3f` 12 bytes + 5 `float` 4 bytes).
  * Tránh suy diễn hiệu năng: Không khẳng định "đúng một lệnh copy DMA" hay "one uniform-buffer copy" khi chưa có GPU capture/trace xác nhận hành vi cụ thể của Render Hardware Interface (RHI) trong engine. Dữ liệu bộ nhớ phẳng mang lại lợi thế về tính liên tục của cache và đơn giản hóa thao tác copy tuần tự.

---

## 3. Khai Thác Bằng Chứng Thực Tế Trong Dự Án (Sample Inspection Evidence)

### 3.1. Case Study 1: Asset `NPC_NiagaraExamples` & Liên Kết `MPC_NiagaraExamples`
Từ bản trích xuất trực tiếp `Evidence/Raw/NPC_NiagaraExamples_Inspection.json` và `NPC_NiagaraExamples_Referencers.json`:

```mermaid
graph LR
    subgraph MPC_Asset["MPC: /Game/NiagaraExamples/MPC_NiagaraExamples"]
        MPC_Wind["Scalar: WindStrength<br/>Vector: WindDirection"]
    end

    subgraph NPC_Asset["NPC: /Game/NiagaraExamples/NPC_NiagaraExamples"]
        NPC_Head["Class: NiagaraParameterCollection<br/>Namespace: NPC_NiagaraExamples<br/>SourceMaterialCollection: MPC_NiagaraExamples<br/>Buffer Size: 32 Bytes"]
        P0["Offset 0 (12B): WindDirection (Vector)"]
        P1["Offset 12 (4B): WindStrength (Float)"]
        P2["Offset 16 (4B): WindTurbulenceScale (Float)"]
        P3["Offset 20 (4B): WindTurbulenceFrequency (Float)"]
        P4["Offset 24 (4B): EmissiveAutoExposureCompensationMix (Float)"]
        P5["Offset 28 (4B): EmissiveExposureCompensation (EV/Stops) (Float)"]
    end

    subgraph ReferencingSystems["15 Niagara Systems Phụ Thuộc Package (Package Dependencies)"]
        S1["NS_Explosion & Small/Medium"]
        S2["NS_Dirt_Explosion & Small/Medium"]
        S3["NS_Fire & NS_Footstep_Fire"]
        S4["NS_NDC_Footsteps_Fire & Impacts"]
        S5["NS_Chimney_Smoke & Smoke_Plume"]
        S6["NS_Spark_Burst & Continuous"]
        S7["NS_Impact_Concrete"]
    end

    MPC_Asset -->|Tick Sync| NPC_Head
    NPC_Head --> P0
    NPC_Head --> P1
    NPC_Head --> P2
    NPC_Head --> P3
    NPC_Head --> P4
    NPC_Head --> P5

    NPC_Head -.->|Asset Registry Package Dependencies| ReferencingSystems
```

#### Phân Tích Cấu Trúc Bộ Nhớ Thực Tế Của `NPC_NiagaraExamples`:
- Căn cứ `NPC_NiagaraExamples_Inspection.json:84-87`, mảng `ParameterStorage.ParameterData` có độ dài đúng **32 bytes**:
  1. `NPC.NPC_NiagaraExamples.WindDirection`: Offset = 0, TypeIndex = 104 (`FVector3f`), kích thước = 12 bytes ($3 \times 4$).
  2. `NPC.NPC_NiagaraExamples.WindStrength`: Offset = 12, TypeIndex = 99 (`float`), kích thước = 4 bytes.
  3. `NPC.NPC_NiagaraExamples.WindTurbulenceScale`: Offset = 16, TypeIndex = 99 (`float`), kích thước = 4 bytes.
  4. `NPC.NPC_NiagaraExamples.WindTurbulenceFrequency`: Offset = 20, TypeIndex = 99 (`float`), kích thước = 4 bytes.
  5. `NPC.NPC_NiagaraExamples.EmissiveAutoExposureCompensationMix`: Offset = 24, TypeIndex = 99 (`float`), kích thước = 4 bytes.
  6. `NPC.NPC_NiagaraExamples.EmissiveExposureCompensation (EV/Stops)`: Offset = 28, TypeIndex = 99 (`float`), kích thước = 4 bytes.
- **Giá trị khởi tạo thô (Raw Byte Data):**
  `ParameterData = (0,0,128,191, 0,0,128,191, 0,0,0,0, 0,0,72,66, 0,0,128,62, 0,0,128,63, 0,0,0,0, 0,0,0,0)`:
  - 12 byte đầu (Offset 0-11): Hai giá trị `-1.0f` (`0xBF800000 = (0,0,128,191)`) và một giá trị `0.0f`, tương ứng vector hướng gió mặc định $(-1.0, -1.0, 0.0)$.
  - 4 byte tiếp theo (Offset 12-15): `0x42480000 = (0,0,72,66)` giải mã thành số thực `50.0f` (WindStrength = 50).
- **Mạng lưới phụ thuộc Package (Asset Package Dependencies):**
  Bản trích xuất `NPC_NiagaraExamples_Referencers.json` chỉ ra đúng **15 Niagara Systems** trong dự án có quan hệ phụ thuộc package (Asset Registry package dependencies) tới `NPC_NiagaraExamples`. Cần phân biệt rõ: Quan hệ phụ thuộc package ở tầng Asset Registry chỉ chứng minh các system asset này tham chiếu tới package chứa NPC, không đồng nghĩa cả 15 systems đều đọc mọi tham số gió; một số system có thể chỉ sử dụng các biến bù phơi sáng (`EmissiveExposureCompensation`) hoặc tham chiếu gián tiếp qua graph module mà không tiêu thụ toàn bộ 6 tham số.

---

### 3.2. Case Study 2: Thư Viện Chuẩn Hóa `CoreParameters` (NPD)
Từ bản trích xuất trực tiếp `Evidence/Raw/CoreParameters_NPD_Inspection.json`:
- **Đường dẫn asset:** `/Niagara/ParameterDefinitions/CoreParameters.CoreParameters`.
- **Số lượng biến chuẩn hóa:** Đúng **17 tham số hạt cốt lõi** (`ScriptVariables element_count = 17`):
  1. `Particles.Position`: TypeIndex 107 (`FNiagaraPosition`). Cấu hình `DefaultMode = Binding`, `DefaultBinding = Engine.Emitter.SimulationPosition`. Có mô tả LWC chuẩn hóa và mã GUID cố định `FFB6DEA2420ADD65594830ACD999C7C0`.
  2. `Particles.Color`: TypeIndex 106 (`LinearColor`). Giá trị mặc định RGBA trắng `(1, 1, 1, 1)`.
  3. `Particles.Velocity`: TypeIndex 104 (`FVector3f`). Giá trị mặc định `(0, 0, 0)`.
  4. `Particles.VisibilityTag`: TypeIndex 101 (`int32`). Giá trị mặc định 0.
  5. `Particles.NormalizedAge`: TypeIndex 99 (`float`). Giá trị mặc định 0.0.
  6. `Particles.MaterialRandom`: TypeIndex 99 (`float`). Điều khiển node Particle Random trong Material Editor.
  7. `Particles.CameraOffset`: TypeIndex 99 (`float`). Offset hạt theo hướng camera.
  8. `Particles.ComponentsEnabled`: TypeIndex 102 (`bool`). Kiểm soát bật/tắt Component Renderer theo từng hạt.
  9. `Particles.DynamicMaterialParameter3`: TypeIndex 105 (`FVector4f`).
- **Các thư viện NPD đồng cấp trong Engine:**
  Ngoài `CoreParameters`, thư mục `/Niagara/ParameterDefinitions/` còn cung cấp các schema chuẩn cho từng renderer:
  * `SpriteRenderer.SpriteRenderer` (chứa `Particles.SpriteSize`, `Particles.SpriteRotation`, `Particles.SubImageIndex`).
  * `DecalRenderer.DecalRenderer` (chứa `Particles.DecalOrientation`, `Particles.DecalSize`, `Particles.DecalFade`).
  * `LightRenderer.LightRenderer` (chứa `Particles.LightRadius`, `Particles.LightExponent`).
  * `MeshRenderer.MeshRenderer` & `RibbonRenderer.RibbonRenderer`.

---

### 3.3. Case Study 3: Giao Diện Tham Số `User Parameters` Trong `NS_Explosion`
Từ bản trích xuất trực tiếp `Evidence/Raw/NS_Explosion_UserParameters.json`:
- **Đường dẫn asset:** `/Game/NiagaraExamples/FX_Explosions/NS_Explosion.NS_Explosion`.
- **Tổng số tham số phơi bày:** Đúng **3 User Parameters**:
  1. `User.Decal Material`: Kiểu `MaterialInterface` (Asset Pointer trỏ tới vật liệu vết nổ trên sàn).
  2. `User.Dirt Color`: Kiểu `LinearColor`, giá trị mặc định RGBA `(0.7, 0.7, 0.7, 1.0)`.
  3. `User.Smoke Color`: Kiểu `LinearColor`, giá trị mặc định RGBA `(0.5, 0.5, 0.5, 0.7)`.
- **Đường truyền dữ liệu nội bộ:**
  Trong Emitter Stack của `NS_Explosion`:
  * Emitter `Ground_Decal` (hoặc Stateless `Decal_Light_Flash`) đọc trực tiếp `User.Decal Material` để gán vào Decal Renderer.
  * Emitter `Dirt_Shockwave` đọc `User.Dirt Color` nhân với đường cong màu để ra màu đất tung tóe.
  * Emitter `Smoke_Plume` đọc `User.Smoke Color` để điều khiển độ đậm nhạt của làn khói bốc lên.

---

## 4. Ma Trận So Sánh & Hướng Dẫn Lựa Chọn Cho Technical Artist

| Tiêu Chí So Sánh | Niagara Parameter Definitions (NPD) | Niagara Parameter Collection (NPC) | User Parameters (`User.`) | System / Emitter / Particles Attributes |
| :--- | :--- | :--- | :--- | :--- |
| **Bản chất kiến trúc** | Thư viện Catalog Schema chuẩn hóa | Xe buýt dữ liệu toàn cục chia sẻ | Tham số phơi bày cấp Actor Instance | Dữ liệu nội bộ trong vòng đời mô phỏng |
| **Module sở hữu** | `NiagaraEditor` (Editor-Only) | `Niagara` (Runtime) | `Niagara` (Runtime) | `Niagara` (Runtime VectorVM / GPU) |
| **Phạm vi tác động** | Toàn bộ dự án (Project-wide) | Toàn thế giới / Level (World-wide) | Từng Component riêng lẻ (Per-Actor) | Cục bộ trong System / Emitter / Particle |
| **Thời điểm tồn tại** | Chỉ trong Unreal Editor | Runtime (Gắn theo `UWorld`) | Runtime (Gắn theo Component) | Runtime (Tick mô phỏng) |
| **Có trong Cooked Build?**| **KHÔNG** (Bị loại bỏ khi cook) | **CÓ** | **CÓ** | **CÓ** |
| **Cách thức cập nhật** | Tự động đồng bộ các biến đã subscribe khi sửa file NPD | Luồng một chiều từ Source MPC (Tick) hoặc Blueprint / C++ API (với tham số không do MPC điều khiển) | Blueprint / Sequencer / Details Panel | Module Math / Solver / Map Set |
| **Chi phí hiệu năng** | 0% tại Runtime | Thấp (sao chép mảng phẳng theo byte offset giữa các bound stores) | Thấp (Tra cứu theo Offset) | Tối ưu hóa mảng phẳng SIMD / SoA |
| **Sử dụng khi nào?** | Muốn chuẩn hóa tên gọi, kiểu dữ liệu và mô tả cho toàn bộ team VFX | Muốn điều khiển gió, thời tiết, ánh sáng cho **nhiều FX cùng lúc** | Muốn Level Designer tùy chỉnh màu sắc, vật liệu của **1 FX cụ thể** | Tính toán chuyển động, lực, vận tốc, vòng đời của hạt |

---

## 5. Quy Trình Thực Chiến Chuẩn (Best Practice Workflows)

### Quy Trình 1: Thiết Lập Hệ Thống Gió Môi Trường Toàn Game Bằng NPC & MPC
1. **Bước 1 (Material):** Tạo asset `MPC_Environment` chứa Vector Parameter `WindDirection` và Scalar Parameter `WindStrength`.
2. **Bước 2 (Niagara Collection):** Tạo asset `NPC_Environment`. Trong mục `SourceMaterialCollection`, trỏ tới `MPC_Environment`.
3. **Bước 3 (Thêm tham số):** Nhấn nút *Add Parameter*, chọn đọc từ MPC hoặc định nghĩa thêm các tham số turbulence bổ trợ (`WindTurbulenceScale`).
4. **Bước 4 (Tiêu thụ trong FX):** Trong bất kỳ Niagara Emitter nào (khói, bụi, cỏ), mở Module `Add Velocity` hoặc `Curl Noise Force`, gõ `NPC.NPC_Environment.WindDirection` vào pin Input.
5. **Bước 5 (Gameplay Control):** Lập trình viên Gameplay bắt buộc gọi API của MPC (`SetVectorParameterValue` / `SetScalarParameterValue` trên `MPC_Environment` hoặc instance của nó). Do cơ chế `CheckConflictWithSourceMpc`, setter trên NPCI sẽ bị bỏ qua. Cả Shaders môi trường và toàn bộ Niagara VFX liên kết trong thế giới sẽ tự động nhận giá trị đồng bộ qua delegate và `Tick(World)`.

### Quy Trình 2: Chuẩn Hóa Tham Số Custom Trong Studio Bằng NPD
1. **Vấn đề thường gặp:** Artist A đặt tên thuộc tính hạt là `Particles.CustomAlpha`, Artist B đặt là `Particles.AlphaVal`, Artist C đặt là `Particles.Opacity`. Khi tái sử dụng Module hoặc Scratch Pad chung, hệ thống bị lỗi unlinked pins.
2. **Giải pháp:**
   - Tech Artist tạo file `NPD_StudioCommonParameters` trong thư mục dùng chung của studio.
   - Định nghĩa chính xác thuộc tính `Particles.DissolveAmount` kiểu Float, gán min=0, max=1, ghi chú rõ ràng.
   - Trong System của Artist, khi thêm parameter mới, chọn từ danh sách *Subscribe to Parameter Definitions*.
   - Mọi thay đổi về sau (như đổi tên hay gán ràng buộc) sẽ được engine tự động cập nhật xuyên suốt các asset có đăng ký subscription tường minh.

---

## 6. Bảng Phân Tách 4 Tầng Ranh Giới Cơ Chế (Epistemic Boundaries)

1. **Source-Backed Mechanics (Đã đối chiếu mã nguồn C++):**
   - NPD là lớp `UNiagaraParameterDefinitions` nằm trong module `NiagaraEditor`, sử dụng `SynchronizeWithSubscribedParameterDefinitions` để duyệt và cập nhật những biến script có `bSubscribedToParameterDefinitions == true` trên các asset đã đăng ký; không tự ý đổi toàn project và không có bằng chứng NPC subscribe NPD; hoàn toàn không tồn tại trong runtime cooked build (`NiagaraParameterDefinitions.h:51-113`).
   - Quản lý NPC instance theo World: `FNiagaraWorldManager::GetParameterCollection` tạo duplicate từ `DefaultInstance` sang từng `UWorld` (`StaticDuplicateObject`); hàm `Bind(UWorld*)` không tạo instance mà chỉ cấu hình instance và đăng ký delegates (`NiagaraWorldManager.cpp:676-699`, `NiagaraParameterCollection.cpp:121-153`).
   - Trong `#if WITH_EDITOR`, default-store liên kết trực tiếp với world instance store (`DefaultInstance->GetParameterStore().Bind(...)`), không có sự cách ly tuyệt đối giữa Editor asset và World instance.
   - Luồng đồng bộ MPC $\to$ NPCI là luồng một chiều (MPC-driven). Mọi setter trên NPCI đối với tham số do Source MPC điều khiển đều bị `CheckConflictWithSourceMpc` bỏ qua kèm warning log (`NiagaraParameterCollection.cpp:523-625`). Source MPC là owner duy nhất của dữ liệu liên kết.
   - `FNiagaraParameterStore` phân biệt rõ hai cơ chế: tra cứu theo tên/kiểu (`FNiagaraParameterStore::FindParameterOffset`) và sao chép nhanh theo mảng byte offsets `SortedParameterOffsets` (`NiagaraParameterStore.h:160-240`).
   - `FNiagaraUserRedirectionParameterStore` chuyển hướng các tham số có tiền tố `User.` để hỗ trợ override trên `UNiagaraComponent` (`NiagaraUserRedirectionParameterStore.h:14-60`).
2. **Sample Configuration Evidence (Đối chiếu asset thực tế trong project):**
   - `NPC_NiagaraExamples` liên kết tới `MPC_NiagaraExamples`, chứa 6 tham số với kích thước buffer serialized đúng 32 bytes (`NPC_NiagaraExamples_Inspection.json`).
   - Đúng 15 Niagara Systems trong thư mục `/Game/NiagaraExamples` có quan hệ phụ thuộc package (package dependencies) tới `NPC_NiagaraExamples` từ Asset Registry (`NPC_NiagaraExamples_Referencers.json`).
   - `CoreParameters` chứa 17 tham số hạt chuẩn hóa kế thừa từ `NiagaraScriptVariable` (`CoreParameters_NPD_Inspection.json`).
   - `NS_Explosion` phơi bày đúng 3 User Parameters: `User.Decal Material`, `User.Dirt Color`, và `User.Smoke Color` (`NS_Explosion_UserParameters.json`).
3. **Inferred Architectural Mechanics (Suy luận kỹ thuật hợp lý):**
   - Cơ chế MPC-driven một chiều tập trung quyền sở hữu dữ liệu vào Material System, loại bỏ nguy cơ xung đột ghi đè dữ liệu giữa hai hệ thống và giảm logic điều phối trung gian trên GameThread.
   - Cấu trúc bộ nhớ phẳng `ParameterData` tối ưu hóa tính liên tục vùng nhớ (cache locality) cho các phép sao chép theo mảng offset đã sắp xếp.
4. **Unverified Runtime Telemetry & Gaps (`runtime_verified = 0`, `[Unresolved]`):**
   - `[Unresolved]` Chưa đo đạc độ trễ khung hình chính xác (Frame-to-frame Latency) giữa thời điểm Gameplay gọi `SetScalarParameterValue` trên MPC và thời điểm shader của GPU Niagara System nhận được giá trị mới (phụ thuộc vào thứ tự Tick của MPC, NPCI so với Render Thread submission).
   - `[Unresolved]` Chưa kiểm chứng hành vi khi hai World độc lập (ví dụ Primary Game World vs UI Scene Capture World) cùng tham chiếu asset NPC.

---

## 7. Liên Kết Kiến Thức
- Kiến trúc System & Emitter: [[01_SystemAndEmitterArchitecture.md]]
- Kiến trúc Script & Parameter Map: [[02_ScriptAndParameterMapArchitecture.md]]
- Kiến trúc Pipeline Biên Dịch: [[03_CompilerAndRuntimeExecutionPipeline.md]]
- Tối ưu hóa hiệu năng & Scalability: [[Performance/01_PerformanceOptimizationAndScalability.md]]
