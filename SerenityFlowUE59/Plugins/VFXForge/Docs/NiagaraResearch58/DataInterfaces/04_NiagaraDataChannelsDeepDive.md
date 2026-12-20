> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Bóc Tách Chuyên Sâu Kiến Trúc Niagara Data Channels trong UE 5.8 (Niagara Data Channels Deep Dive)

Tài liệu này phân tích và tổng hợp kiến trúc **Niagara Data Channels (NDC)** dựa trên bằng chứng kiểm tra tĩnh thực nghiệm (AST graph inspection, reflection serialization, và đối chiếu mã nguồn C++ Engine UE 5.8) từ các asset thực tế trong dự án `ExampleProject`:
- **Channel Asset:** `/Game/NiagaraExamples/FX_NDC/NDC_Footsteps.uasset` (`UNiagaraDataChannel_GameplayBurst`)
- **Producer Asset:** `/Game/NiagaraExamples/FX_Footstep/AN_Footstep.uasset` (`UAnimNotify`)
- **Consumer Asset:** `/Game/NiagaraExamples/FX_NDC/NS_NDC_Footsteps.uasset` (`UNiagaraSystem`)
- **Engine Source:** `NiagaraDataChannel_Map.cpp`, `NiagaraDataChannel.h`, `NiagaraDataInterfaceDataChannelRead.h`, `NiagaraDecalRendererProperties.h`

---

## 1. Sơ Đồ Data Flow Tổng Thể (End-to-End Data Pipeline)

```mermaid
sequenceDiagram
    autonumber
    actor Anim as Animation Sequence / Montage
    participant AN as AN_Footstep (UAnimNotify)
    participant BP as NDCSystem (Blueprint Graph)
    participant NDC as NDC_Footsteps (GameplayBurst Channel)
    participant NS as NS_NDC_Footsteps (Pooled System Instance)
    participant Decal as Emitter: Decal (CPUSim)
    participant Smoke as Emitter: Smoke (GPUComputeSim)
    participant Debris as Emitter: Debris (GPUComputeSim)

    Anim->>AN: Kích hoạt Notify khi chân tiếp đất
    AN->>BP: Received_Notify -> Use NDC == true -> Gọi NDCSystem()
    BP->>BP: LineTraceByChannel từ socket chân (foot_l / foot_r)
    Note over BP: Thu thập va chạm: Hit Location, Hit Normal, Character Velocity, Foot Index
    BP->>BP: Tra cứu Phys Mat Systems -> Gán biến Niagara System (Fallback: NS_NDC_Footsteps)
    BP->>BP: Make (NDCAccess Context Gameplay Burst) Instance (bOverrideSystemToSpawn = true)
    BP->>NDC: Write To Niagara Data Channel (Ghi 8 trường Payload)
    Note over NDC: Phân phối vào ô lưới không gian (Cấu hình mẫu CellSize = 2500x2500x2500 cm)<br/>Buffer lưu giữ qua Tick Group (bKeepPreviousFrameData = true)
    NDC->>NS: Cấp phát / kích hoạt pooled instance theo ô lưới (GetSystemToSpawn)
    Note over NS: Đọc buffer khung hình trước (bReadCurrentFrame = false -> trễ 1 frame)<br/>CompleteIfUnused giám sát (NumParticles == 0 trong 3.0s -> Complete -> ReleaseToPool)
    
    par Đọc và sinh hạt song song trên các Emitter
        NS->>Decal: SpawnConditional (SurfaceType == 1) -> Sinh 1 Decal particle (CPUSim)
        Decal->>Decal: Normal (Facing) + Facing (Alignment)<br/>Dynamic Input: RightFoot flip size X/Y -> M_Footprint_Decal
    and
        NS->>Smoke: SpawnDirect (Min=1, Max=2) -> Sinh 1-2 Sprite particles (GPUComputeSim)
        Smoke->>Smoke: AddVelocity(Normal) + AddVelocity(Velocity) -> MI_SmokePuffLight_8x8
    and
        NS->>Debris: SpawnConditional (Min=50, Max=70) -> Sinh 50-70 Mesh particles (GPUComputeSim)
        Debris->>Debris: ShapeLocation(NDC Spawn Index / Count)<br/>RendererVisibilityTag = Particles.VisibilityTag (Cull filter, không chọn mesh)
    end
```

---

## 2. Bóc Tách Chi Tiết 5 Trục Kiến Trúc Cốt Lõi

Mọi kết luận kỹ thuật được phân loại minh bạch theo 4 cấp độ:
- **[Observed]:** Trích xuất trực tiếp từ AST, node pins, links hoặc serialized reflection của asset.
- **[Source-Backed]:** Đối chiếu trực tiếp với mã nguồn C++ của Unreal Engine 5.8.
- **[Inferred]:** Suy luận kỹ thuật logic từ thiết kế đường ống dữ liệu.
- **[Unresolved]:** Giới hạn chưa serialize hoặc chưa kiểm chứng qua runtime profiler.

---

### Trục 1: Hợp Đồng Gói Tin (Payload Contract) & Đối Chiếu Producer Thực Tế
*Asset: `NDC_Footsteps` (`NiagaraDataChannel_GameplayBurst`) & `AN_Footstep.NDCSystem`*

Bảng đối chiếu toàn diện giữa **Schema khai báo trên Kênh** và **Giá trị thực tế do Producer ghi**:

| Trường (Field) | Kiểu Dữ Liệu | Đơn Vị & Không Gian | Nguồn Ghi Thực Tế (Producer Source) | Consumer Tiêu Thụ | Tình Trạng Hợp Đồng |
|---|---|---|---|---|---|
| `Position` | `Position` | $cm$, **World Space** | `Get Hit Location.Hit Location` từ Line Trace [Observed] | `InitializeParticle.Position` trên cả 3 emitters [Observed] | **Hợp lệ & Hoàn chỉnh** |
| `Normal` | `Vector` | Vector đơn vị, **World Space** | `Get Hit Normal.Hit Normal` từ Line Trace [Observed] | `Decal_Attributes.Decal Facing`, `Smoke.AddVelocity` [Observed] | **Hợp lệ & Hoàn chỉnh** |
| `Facing` | `Vector` | Vector đơn vị, **World Space** | `Get Foot Direction.Foot Direction` từ Socket Rotation [Observed] | `Decal_Attributes.Decal Alignment` [Observed] | **Hợp lệ & Hoàn chỉnh** |
| `Velocity` | `Vector` | $cm/s$, **World Space** | `Get Character Velocity.Character Velocity` [Observed] | `Smoke.AddVelocity001`, `Debris.AddVelocity001` [Observed] | **Hợp lệ & Hoàn chỉnh** |
| `FootstepType` | `Int32` | Index (`0 = Chân trái, 1 = Chân phải`) | Tra cứu Map `Foot Index[Foot]` [Observed] | Dynamic Input `RightFoot` (`FootstepType == 0`) [Observed] | **Hợp lệ & Hoàn chỉnh** |
| `SurfaceType` | `Int32` | Định danh bề mặt | **CHƯA NỐI (Unlinked)** trên pin Write [Observed] | `SpawnConditional` (lọc $=1$) và `Debris.VisibilityTag` | **[Unresolved Bất Đồng]:** Producer không truyền `SurfaceType`; pin nhận default 0. Cần lưu ý khi debug nếu emitter yêu cầu giá trị khác 0. |
| `Distance` | `Float` | $cm$ | **CHƯA NỐI (Unlinked)** trên pin Write [Observed] | `Particles.Distance` [Observed] | **[Unresolved Bỏ Ngỏ]:** Schema có biến khoảng cách camera nhưng producer mẫu không tính toán. |
| `Color` | `LinearColor` | RGBA Normalized | **CHƯA NỐI (Unlinked)**, nhận literal pin default `(0,0,0,1)` [Observed] | `Decal_Attributes.Color Value To Scale` [Observed] | **[Unresolved Mặc Định]:** Nhận màu đen mặc định từ pin thay vì truyền màu vật lý. |

---

### Trục 2: Cơ Chế Quyết Định System Của Kênh (Override vs Default Fallback)
*Source đối chiếu: `NiagaraDataChannel_Map.cpp: UNiagaraDataChannelHandler_MapBase::GetSystemToSpawn`*

1. **Nguyên lý C++ trong Engine:** [Source-Backed]
   ```cpp
   UObject* UNiagaraDataChannelHandler_MapBase::GetSystemToSpawn(FNDCAccessContextInst& AccessContext) const
   {
       const FNDCAccessContext_MapBase& TypedContext = AccessContext.GetChecked<FNDCAccessContext_MapBase>();
       if (TypedContext.bOverrideSystemToSpawn)
       {
           return TypedContext.SystemToSpawn;
       }
       return DefaultSystemToSpawn;
   }
   ```
2. **Đường fallback thực tế trong `AN_Footstep.NDCSystem` mẫu:** [Observed]
   - Node `Make (NDCAccess Context Gameplay Burst) Instance` cấu hình cứng literal pin `bOverrideSystemToSpawn = true`.
   - Chân `SystemToSpawn` nối với biến Blueprint `Niagara System`.
   - Khi `Hit Phys Mat` tìm thấy trong Map `Phys Mat Systems`, biến `Niagara System` được gán System đặc thù (ví dụ bùn, nước).
   - Khi **KHÔNG tìm thấy** (`Branch.else`), nhánh rẽ bỏ qua việc gán, và biến `Niagara System` giữ giá trị hiện thời đang lưu trong biến đó (nếu trước đó chưa bị ghi đè thì mang giá trị default Blueprint `/Game/NiagaraExamples/FX_NDC/NS_NDC_Footsteps`; không mặc định biến được tự động reset về CDO mỗi lần Notify kích hoạt nếu chưa có bằng chứng runtime).
   - **Kết luận:** Do `bOverrideSystemToSpawn = true`, hàm C++ luôn trả về `TypedContext.SystemToSpawn` (lớp fallback đã được giải quyết ở cấp Blueprint). Nếu một Producer khác muốn để chính Channel Asset tự quyết định fallback qua thuộc tính `NDC_Footsteps.DefaultSystemToSpawn`, Producer đó **bắt buộc phải đặt `bOverrideSystemToSpawn = false`**.

---

### Trục 3: Cơ Chế Thời Gian (Timing, Latency & Tick Groups)
*Source đối chiếu: `NiagaraDataChannel.h`, `NiagaraDataInterfaceDataChannelRead.h`*

1. **Phân biệt `FinalWriteTickGroup` và `bEnforceTickGroupReadWriteOrder`:**
   - Trong `NDC_Footsteps`: `FinalWriteTickGroup = TG_EndPhysics`, nhưng `bEnforceTickGroupReadWriteOrder = false` [Observed].
   - Căn cứ mã nguồn C++ (`NiagaraDataChannel.h:60`): `FinalWriteTickGroup` chỉ có hiệu lực cưỡng chế trật tự khi cờ `bEnforceTickGroupReadWriteOrder = true` [Source-Backed]. Khi cờ này là `false`, engine không khóa cứng việc ghi phải kết thúc tại `TG_EndPhysics`.
2. **Cơ chế đọc khung hình trước (`bReadCurrentFrame = false`) & Độ trễ (Latency):**
   - Căn cứ mã nguồn C++ (`NiagaraDataInterfaceDataChannelRead.h:55-63`):
     > *"Reading the previous frame allows us to avoid this tick order dependency... However it does introduce a 1 frame delay in the data being read and so can cause latency/lag."*
   - Với `bReadCurrentFrame = false` và `bKeepPreviousFrameData = true`: Consumer đọc toàn bộ dữ liệu đã tích lũy từ **khung hình trước đó**, triệt tiêu nguy cơ đọc thiếu do lệch thứ tự tick giữa Actor và Niagara Component.
   - **Ranh giới thực tế:** Việc đọc dữ liệu khung hình trước tạo ra độ trễ 1 frame **ở tầng đọc dữ liệu (data reading layer)** trong pipeline. Độ trễ hiển thị thực tế trên màn hình (rendered visual latency) phụ thuộc vào scheduling, frame pacing và render pipeline, cần bằng chứng đo lường thực nghiệm (runtime evidence) để kết luận chính xác; không suy đoán rằng mọi hạt CPU/GPU luôn xuất hiện tức thời trong cùng một khung hình với sự kiện va chạm.

---

### Trục 4: Quản Lý Vòng Đời Thực Tế (`CompleteIfUnused` & NDC Map Entry Cleanup)
*Source đối chiếu: `CompleteIfUnused` Script Graph & `NiagaraDataChannel_Map.cpp`*

1. **Logic quyết định bên trong Scratch Module `CompleteIfUnused`:** [Observed]
   - Kiểm tra `Engine.System.NumParticles == 0`.
   - Nếu `NumParticles > 0`: Biến đếm thời gian `System.Module.UnusedTime` bị **reset về 0** liên tục mỗi tick.
   - Khi `NumParticles == 0`: Bắt đầu tích lũy `UnusedTime += Engine.DeltaTime`.
   - Khi `UnusedTime >= Module.UnusedTimeTillInactive` ($3.0\text{s}$): Kích hoạt node `System Change State` với `NewState = Complete` và `NewStateSource = InternalCompletion`.
2. **Thời gian sống thực tế (Actual Lifetime):**
   - Thời gian tồn tại của System **KHÔNG PHẢI là hằng số cố định đúng 3 giây sau bước chân cuối cùng**.
   - Con số $8.0\text{s}$ ($5.0\text{s}$ Decal Lifetime $+ 3.0\text{s}$ đếm ngược) chỉ là **ví dụ minh họa** trong kịch bản Decal hạt thực sự spawn và sống trọn vẹn 5 giây mà không có điều kiện nào khác (như spawn thêm hạt mới, module kill hạt sớm, hay emitter khác có lifetime dài hơn) kéo dài hoặc rút ngắn thời gian này.
3. **Cơ chế Thu Hồi (Release to Pool vs Destroy) & Dọn Dẹp Map Entry:** [Source-Backed]
   - Trong `NiagaraDataChannel_Map.cpp`, các component được quản lý với `EPSCPoolMethod::ManualRelease`.
   - Khi một System hoàn tất (`Comp->IsComplete() == true`), Map Handler gọi `Comp->ReleaseToPool()`, đưa Component trở lại Niagara Component Pool để tái sử dụng thay vì tiêu hủy (Destroy) Actor/Component ngay lập tức khỏi bộ nhớ.
   - `FreeUnusedTime` (điều khiển qua CVar `fx.Niagara.DataChannels.NDCMapBase.FreeUnusedTime`, mặc định $60.0\text{s}$, `EntryPoolUnusedCleanTime`): Đây là thời gian kiểm tra dọn dẹp các **NDC map entries** trong `UNiagaraDataChannelHandler_MapBase`, **KHÔNG PHẢI NiagaraComponent pool**. Việc thu hồi và xóa dọn map entry phụ thuộc vào chu kỳ tick dọn dẹp của handler chứ không bảo đảm cleanup đúng một thời điểm tuyệt đối.
   - **Ranh giới:** Tính chất "leak-free" chỉ là thiết kế lý thuyết; không khẳng định hệ thống hoàn toàn leak-free ngoài thực tế khi chưa có bài đo runtime telemetry.

---

### Trục 5: Ranh Giới Renderer (Renderer Boundaries & Mesh Bindings)

1. **Ranh giới Decal Renderer (`CPUSim` vs `GPUComputeSim`):**
   - Emitter mẫu `Decal` cấu hình: `SimTarget = CPUSim`, `SourceMode = Particles` [Observed].
   - Căn cứ mã nguồn C++ (`NiagaraDecalRendererProperties.h:35`):
     ```cpp
     virtual bool IsSimTargetSupported(ENiagaraSimTarget InSimTarget) const override
     {
         return InSimTarget == ENiagaraSimTarget::CPUSim || SourceMode == ENiagaraRendererSourceDataMode::Emitter;
     }
     ```
   - **Quy tắc kỹ thuật:** Decal Renderer chỉ hỗ trợ `GPUComputeSim` trong trường hợp duy nhất là `SourceMode == Emitter` (1 decal đơn lẻ cho cả Emitter). Khi render theo từng hạt (`SourceMode == Particles`), Decal **bắt buộc 100% phải chạy trên `CPUSim`**.
2. **Ranh giới Debris Mesh Renderer:** [Observed]
   - Emitter `Debris` chứa 3 Static Meshes trong mảng `Meshes` của `NiagaraMeshRendererProperties`.
   - Đối chiếu bindings thực tế từ reflection:
     - `RendererVisibilityTagBinding` liên kết với `Particles.VisibilityTag` (với `RendererVisibility = 1`).
     - `MeshIndexBinding` liên kết với `Particles.MeshIndex`.
   - **Đính chính kỹ thuật:** `RendererVisibilityTagBinding` so khớp `Particles.VisibilityTag` với `RendererVisibility = 1` để lọc hiển thị **cho từng particle** (particle nào có `Particles.VisibilityTag == 1` thì được renderer này vẽ, particle có tag khác 1 sẽ bị lọc bỏ khỏi renderer này). Cơ chế này **KHÔNG bật/tắt toàn bộ renderer instance** và **KHÔNG chọn 1 trong 3 mesh** trong mảng Meshes. Thuộc tính chọn mesh `Particles.MeshIndex` không được gán trong bất kỳ module nào của `Debris`, do đó việc phân bổ 3 mesh phụ thuộc vào thiết lập mặc định của renderer chứ không do NDC điều khiển.

---

## 3. Hướng Dẫn Áp Dụng Pattern Bằng Native Nodes

Quy trình 3 bước chuẩn hóa để tái sử dụng kiến trúc này:

1. **Khởi tạo Channel Asset (`NiagaraDataChannelAsset`):**
   - Class: `NiagaraDataChannel_GameplayBurst`.
   - Cấu hình ô lưới: `CellSize = (2500, 2500, 2500)` (đây là **thông số mẫu phù hợp với bán kính di chuyển nhân vật**, có thể điều chỉnh từ 1500-4000 cm tùy quy mô game).
   - Thiết lập `bKeepPreviousFrameData = true`.
2. **Thiết lập Producer (Blueprint Gameplay):**
   - Tại điểm va chạm: Gọi `Make (NDCAccess Context Gameplay Burst) Instance`.
   - *Lưu ý fallback:* Đặt `bOverrideSystemToSpawn = false` nếu muốn dùng System mặc định của Channel, hoặc `true` nếu muốn truyền System cụ thể theo bề mặt.
   - Gọi `Write To Niagara Data Channel`: Bật cả `bVisibleToNiagaraCPU = true` và `bVisibleToNiagaraGPU = true`.
3. **Thiết lập Consumer (Niagara System):**
   - Trong `SystemUpdate`: Gán `System.NDCRead` với `Channel`, bật `bAutoLinkToSpawningNDC = true`. Thêm `CompleteIfUnused` với `UnusedTimeTillInactive = 3.0s`.
   - Trong các Emitters: Emitter Decal per-particle bắt buộc đặt `CPUSim`. Emitter Sprite/Mesh đặt `GPUComputeSim`. Dùng `SpawnConditional` hoặc `SpawnDirect` đọc từ `System.NDCRead`.

---

## 4. Các Bẫy Kỹ Thuật (Gotchas) Có Dẫn Chứng Nguồn C++

- **Gotcha 1: Quên bật `bKeepPreviousFrameData` khi đọc khung hình trước (`bReadCurrentFrame = false`)**
  - **Triệu chứng:** Gameplay ghi dữ liệu thành công nhưng không thấy hạt nào xuất hiện.
  - **Nguyên nhân:** Buffer khung hình trước bị xóa trắng khi bước sang khung hình mới (`NiagaraDataChannel.cpp`).
- **Gotcha 2: Đặt `GPUComputeSim` cho Emitter Decal có `SourceMode = Particles`**
  - **Triệu chứng:** Emitter không compile hoặc Decal không hiển thị.
  - **Nguyên nhân:** Căn cứ `NiagaraDecalRendererProperties.h:35`, Decal per-particle không hỗ trợ GPU.
- **Gotcha 3: Bỏ sót `CompleteIfUnused` gây phình to Component Pool**
  - **Triệu chứng:** Memory tăng dần sau thời gian dài chơi game do các pooled component không bao giờ được release về trạng thái rảnh (`NiagaraDataChannel_Map.cpp`).

---

## 5. Kế Hoạch Smoke Tests Runtime (Dẫn Chứng Console Commands Thực Tế)

Căn cứ mã nguồn C++ (`NiagaraDataChannelDebugUtilities.cpp`, `NiagaraDataChannelData.cpp`), các lệnh console chuẩn xác của engine gồm:
1. **`fx.Niagara.DataChannels.LogWritesToOutputLog 1` (hoặc 2):** In chi tiết toàn bộ các thao tác ghi dữ liệu từ Blueprint Producer ra Output Log.
2. **`fx.Niagara.DataChannels.WarnOnLateWrites 1`:** Cảnh báo nếu Gameplay ghi dữ liệu muộn hơn Tick Group cho phép.
3. **`fx.Niagara.DataChannels.FrameDataToCapture 10`:** Ghi lại dữ liệu của 10 khung hình để kiểm tra buffer.
4. **`fx.Niagara.DataChannels.NDCMapBase.FreeUnusedTime 10`:** Giảm thời gian giải phóng pool xuống 10 giây để kiểm tra cơ chế giải phóng bộ nhớ.
