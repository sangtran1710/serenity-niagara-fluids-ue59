> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Vòng Đời Dữ Liệu Grid2D Collection & RenderTarget2D trong UE 5.8 (Data Lifecycle Deep Dive)

Tài liệu này cung cấp hướng dẫn kiến trúc và thực chiến cho Technical Artist về vòng đời đọc/ghi dữ liệu của **Grid2D Collection** kết hợp với **RenderTarget2D** trong Niagara UE 5.8. Phân tích dựa trên việc đối chiếu mã nguồn C++ Engine kết hợp với bằng chứng kiểm tra tĩnh thực nghiệm (AST graph inspection, serialized dumps) từ mẫu đại diện chính thức:
- **Sample System:** `/Niagara/DefaultAssets/Templates/BehaviorExamples/RenderTargetTexturePainter.uasset`
- **Emitter đại diện:** `PaintGrid` (`GPUComputeSim`)
- **Raw Evidence:**
  - System Inspection: [`Evidence/Raw/RenderTargetTexturePainter_SystemInspection.json`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/Raw/RenderTargetTexturePainter_SystemInspection.json)
  - Graph AST Scripts: [`InitializeGridToRenderTargetSize_GraphInspection.json`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/Raw/InitializeGridToRenderTargetSize_GraphInspection.json), [`BlurGridValues_GraphInspection.json`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/Raw/BlurGridValues_GraphInspection.json), [`AdvectGrid_GraphInspection.json`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/Raw/AdvectGrid_GraphInspection.json), [`RenderGrid_GraphInspection.json`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/Raw/RenderGrid_GraphInspection.json).
- **Mã nguồn Engine UE 5.8:**
  - `NiagaraDataInterfaceGrid2DCollection.h`, `NiagaraDataInterfaceGrid2DCollection.cpp`
  - `NiagaraDataInterfaceRenderTarget2D.h`, `NiagaraDataInterfaceRenderTarget2D.cpp`
  - `NiagaraGpuComputeDispatch.cpp`

---

## 1. Sơ Đồ Tổng Thể Vòng Đời Dữ Liệu (Lifecycle Diagram)

Biểu đồ dưới đây mô tả luồng điều phối từ CPU GameThread qua RenderThread RDG (Render Dependency Graph) đến các Compute Shaders trên GPU:

```mermaid
sequenceDiagram
    autonumber
    participant GT as GameThread (UNiagaraComponent)
    participant RT_Proxy as RenderThread Proxy (FGrid2DCollectionRWInstanceData_RT)
    participant RDG as Render Graph Builder (FRDGBuilder)
    participant GPU_CS as GPU Compute Shader (Simulation Stages)
    participant TargetRT as Texture Render Target 2D
    participant Renderer as SceneRenderer (Sprite Quad)

    Note over GT,RT_Proxy: GIAI ĐOẠN 1: KHỞI TẠO & ĐIỀU PHỐI (EmitterSpawn / EmitterUpdate)
    GT->>GT: EmitterSpawn: InitializeGridToRenderTargetSize
    GT->>RT_Proxy: Truyền kích thước NumCells (512x512) & cấu hình thuộc tính (RGBA 4 channels)

    Note over RT_Proxy,GPU_CS: GIAI ĐOẠN 2: THỰC THI SIMULATION STAGES (Per-Stage CPU Recording & GPU Dispatch)
    rect rgb(240, 245, 255)
        Note over RT_Proxy,RDG: Stage 0: PaintToGrid (Chưa xác minh output-only; RequiresBuffering=false nếu IsInputStage=false)
        RT_Proxy->>RT_Proxy: PreStage: BeginSimulate -> Chọn Buffer đầu tiên thỏa mãn: Buffer != CurrentData || !RequiresBuffering
        RT_Proxy->>RDG: Ghi nhận Compute Dispatch vào Render Graph
        RT_Proxy->>GPU_CS: Dispatch Compute Shader -> RenderCircleToGrid
        GPU_CS-->>RT_Proxy: Ghi giá trị vòng tròn vào DestinationData
        RT_Proxy->>RT_Proxy: PostStage: EndSimulate (CPU Bookkeeping) -> Hoán đổi CurrentData = DestinationData
    end

    rect rgb(255, 245, 240)
        loop 4 Vòng Lặp (Multi-Pass Ping-Pong Buffering)
            Note over RT_Proxy,RDG: Stage 1: BlurGrid (Input & Output Stage, RequiresBuffering=True)
            RT_Proxy->>RT_Proxy: PreStage: BeginSimulate -> Bắt buộc chọn Buffer khác CurrentData (Buffer A <-> Buffer B)
            RT_Proxy->>RDG: Chèn RDG Resource Transition Barrier (UAV Write -> SRV Read giữa các dispatches)
            RT_Proxy->>GPU_CS: Dispatch Compute Shader -> BlurGridValues (4-corner tap)
            GPU_CS-->>RT_Proxy: Đọc CurrentData (SRV), Ghi mờ vào DestinationData (UAV)
            RT_Proxy->>RT_Proxy: PostStage: EndSimulate (CPU Bookkeeping) -> Hoán đổi CurrentData = DestinationData
        end
    end

    rect rgb(245, 255, 245)
        Note over RT_Proxy,RDG: Stage 2: AdvectGrid (Input & Output Stage, RequiresBuffering=True)
        RT_Proxy->>RT_Proxy: PreStage: BeginSimulate -> Buffer swap tránh intra-dispatch read/write hazard
        RT_Proxy->>RDG: Chèn RDG Transition Barrier giữa dispatches
        RT_Proxy->>GPU_CS: Dispatch Compute Shader -> Semi-Lagrangian Advection
        GPU_CS-->>RT_Proxy: Lấy mẫu bilinear tại tọa độ lùi -> Ghi vào DestinationData
        RT_Proxy->>RT_Proxy: PostStage: EndSimulate (CPU Bookkeeping) -> Cập nhật CurrentData
    end

    Note over GPU_CS,TargetRT: GIAI ĐOẠN 3: XUẤT DỮ LIỆU SANG RENDER TARGET (Stage 3: RenderGridToRenderTarget)
    rect rgb(255, 255, 240)
        Note over GPU_CS,TargetRT: [ĐƯỜNG MẪU SỬ DỤNG]: Ghi trực tiếp qua RenderTarget2D DI
        RT_Proxy->>GPU_CS: Dispatch CS với IterationSource=DataInterface (RenderTarget2D)
        GPU_CS->>RT_Proxy: SamplePreviousGridVector4Value (Đọc CurrentData của Grid2D)
        GPU_CS->>TargetRT: SetRenderTargetValue (Ghi trực tiếp pixel texture 512x512)
    end

    Note over TargetRT,Renderer: GIAI ĐOẠN 4: KẾT XUẤT HÌNH ẢNH (Render Frame)
    TargetRT-->>Renderer: [UNRESOLVED] Gán Texture Render Target vào MID Parameter của Material (Chưa serialize qua reflection)
    Renderer->>Renderer: Vẽ 1 Sprite Quad (SourceMode=Emitter) hiển thị lên Viewport
```

---

### 2. Khởi Tạo Grid2D & RenderTarget2D

### 2.1. Cấu Hình Kích Thước & Thuộc Tính (AST & Serialized Evidence)
Dữ liệu trích xuất từ [`RenderTargetTexturePainter_SystemInspection.json`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/Raw/RenderTargetTexturePainter_SystemInspection.json), [`InitializeGridToRenderTargetSize_GraphInspection.json`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/Raw/InitializeGridToRenderTargetSize_GraphInspection.json), và snapshot [`EmitterSpawn_GraphInspection.json`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/Raw/EmitterSpawn_GraphInspection.json) (node `NiagaraNodeInput_9`, index 29):

| Thông Số (Parameter) | Giá Trị Cấu Hình | Ý Nghĩa Kỹ Thuật | Phân Loại |
|---|---|---|---|
| **RenderTarget Size** | `X = 512, Y = 512` | Kích thước pixel vật lý của Texture Render Target 2D. | [Observed] |
| **Grid2D NumCells** | `X = 512, Y = 512` | Số lượng ô lưới tính toán không gian. Được gán tự động tại `EmitterSpawn` qua module `InitializeGridToRenderTargetSize`. | [Observed] |
| **Grid2D Serialized Attributes** | `NumAttributes = 4` | Thuộc tính serialized trong snapshot CDO của `Emitter.Grid2D Collection` (node index 29). | [Observed] |
| **Grid2D Named Attributes** | `RGBA` (`Vector4f`) | 1 named attribute kiểu vector 4 chiều chứa 4 channels (R, G, B, A). | [Observed] |
| **RenderTarget Format** | `OverrideRenderTargetFormat = RTF_R8`, `bOverrideFormat = false` | Cờ override format tắt; texture sử dụng cấu hình mặc định engine. | [Observed] |
| **Engine Default Formats** | `RTF_RGBA16f` (RT), `HalfFloat` (Grid) | Khai báo mặc định trong `NiagaraSettings.h`. | [Source-Backed] |
| **Quyền sở hữu GT/RT** | `UNiagaraDataInterfaceGrid2DCollection` (GT) $\to$ `FGrid2DCollectionRWInstanceData_RenderThread` (RT) | GameThread nắm giữ cấu hình CDO; RenderThread cấp phát và sở hữu vùng nhớ GPU buffers thực tế. | [Source-Backed] |

### 2.2. Bốn Tầng Phân Tách Format & Layout Của Grid2D
Để tránh nhầm lẫn giữa cấu hình serialized và bộ nhớ GPU thực tế, cần phân biệt rạch ròi 4 tầng dữ liệu:
1. **Thuộc Tính Serialized Trong Asset / CDO:**
   - Trong snapshot `EmitterSpawn_GraphInspection.json` (node index 29 `NiagaraNodeInput_9`):
     * `NumAttributes = 4` (thuộc tính serialized CDO ban đầu, đại diện cho unnamed attributes legacy).
     * `NumCellsX = 3`, `NumCellsY = 3`, `NumCellsMaxAxis = 3`
     * `OverrideBufferFormat = Float` (value = 0)
     * `bOverrideFormat = false`
     * `ClearBeforeNonIterationStage = true`
   - Đây là các giá trị serialized mặc định của class/template trước khi chạy module `InitializeGridToRenderTargetSize`.
2. **Named Attributes & Số Kênh (Channels):**
   - Emitter khai báo named attribute `RGBA` (Vector4f / LinearColor) đại diện cho 4 kênh màu và năng lượng.
3. **Tổng Số Scalar Slices Sau `FindAttributes` C++:**
   - Căn cứ mã nguồn C++ `NiagaraDataInterfaceGrid2DCollection.cpp:1951-1963` (`InitPerInstanceData`):
     ```cpp
     int32 NumAttribChannelsFound = 0;
     int32 NumNamedAttribChannelsFound = 0;
     FindAttributes(InstanceData->Vars, InstanceData->Offsets, NumNamedAttribChannelsFound);

     // Ensure we never allocate 0 attributes as that would fail to create the texture
     NumAttribChannelsFound = FMath::Max(NumAttributes + NumNamedAttribChannelsFound, 1);
     InstanceData->NumAttributes = NumAttribChannelsFound;
     ```
   - **Ranh giới mấu chốt:** Serialized `NumAttributes = 4` **không đồng nghĩa** tổng runtime chỉ có đúng 4 slices! C++ engine cộng `NumAttributes` với `NumNamedAttribChannelsFound` (tìm thấy từ compiled script calls).
   - Nếu chưa trích xuất được compiled attribute metadata thực tế của instance tại runtime, tổng số slices thực tế trên GPU ghi nhận là **`[UNRESOLVED]`**.
   - **Công thức tham số hóa tổng quát:**
     $$\text{TotalSlices} = \max(\text{NumAttributes} + \text{NumNamedAttribChannelsFound}, 1)$$
     $$\text{Footprint}_{\text{Grid}} = \text{NumCells.X} \times \text{NumCells.Y} \times \text{TotalSlices} \times \text{BytesPerSlice} \times \text{NumBuffers}$$
4. **Format Hiệu Lực (Effective Format):**
   - Đối chiếu `NiagaraSettings.h:35-45`:
     * `DefaultRenderTargetFormat = ETextureRenderTargetFormat::RTF_RGBA16f`
     * `DefaultGridFormat = ENiagaraGpuBufferFormat::HalfFloat`
   - Căn cứ `InitPerInstanceData` và `WriteSampleHLSL`, do `bOverrideFormat = false`, engine sử dụng các format mặc định này để khởi tạo thông số buffer.
   - **Ranh giới:** Format thực tế cấp phát trên GPU (`FRDGTextureRef` hoặc `IPooledRenderTarget`) phụ thuộc vào RHI capability và platform runtime. Tuyệt đối không suy diễn format runtime từ default declaration; không gọi Grid là texture RGBA32F khi chưa có bằng chứng GPU telemetry.

---

## 3. Luồng Điều Phối Chi Tiết: Game Thread $\to$ PreStage $\to$ Compute $\to$ PostStage $\to$ PostSimulate

*Source đối chiếu: `NiagaraDataInterfaceGrid2DCollection.cpp:2683-2775`, `NiagaraGpuComputeDispatch.cpp:903-950`*

### 3.1. `PreStage`: Quyết Định Buffering và In-Place Write
Trước khi GPU thực thi mỗi Simulation Stage, RenderThread gọi `FNiagaraDataInterfaceProxyGrid2DCollectionProxy::PreStage(Context)`:

```cpp
void FNiagaraDataInterfaceProxyGrid2DCollectionProxy::PreStage(const FNDIGpuComputePreStageContext& Context)
{
    if (Context.IsOutputStage())
    {
        FGrid2DCollectionRWInstanceData_RenderThread* ProxyData = SystemInstancesToProxyData_RT.Find(Context.GetSystemInstanceID());
        FRDGBuilder& GraphBuilder = Context.GetGraphBuilder();
        ProxyData->BeginSimulate(GraphBuilder, Context.IsInputStage());
...
```

Hàm `BeginSimulate` nhận tham số sống còn: **`RequiresBuffering = Context.IsInputStage()`**:

```cpp
for (const auto& Buffer : Buffers)
{
    if (Buffer.Get() != CurrentData || !RequiresBuffering)
    {
        DestinationData = Buffer.Get();
        break;
    }
}
```

1. **Điều Kiện Khi `RequiresBuffering == false` (`Context.IsInputStage() == false`):**
   - Biểu thức `!RequiresBuffering` luôn bằng `true`, do đó vòng lặp chọn ngay **buffer đầu tiên** trong mảng `Buffers` (`Buffers[0]`).
   - **Lưu ý cốt lõi:** Điều này **không bảo đảm `DestinationData == CurrentData`**! Nếu trước đó đã tồn tại nhiều buffer trong mảng và `CurrentData` đang là `Buffers[1]`, thì `DestinationData` sẽ là `Buffers[0]` (khác `CurrentData`). `RequiresBuffering = false` chỉ cho phép tái sử dụng buffer hiện có đầu tiên mà không ép buộc phải chọn buffer khác `CurrentData`.
   - **Ranh giới kiểm chứng của `PaintToGrid`:** Hiện tại chưa có AST dump hoặc metadata chứng minh module `RenderCircleToGrid` hoàn toàn không đọc `Grid2D Collection` $\to$ Chưa thể khẳng định chắc chắn `PaintToGrid` là output-only. Ghi nhận là **[Inferred / Chưa xác minh]**.
2. **Điều Kiện Khi `RequiresBuffering == true` (Ping-Pong Swap, `Context.IsInputStage() == true`):**
   - Áp dụng khi Stage vừa đọc vừa ghi vào cùng Grid2D Collection (ví dụ Stage 1: `BlurGrid`, Stage 2: `AdvectGrid`).
   - Bắt buộc tìm hoặc cấp phát một buffer thỏa mãn: `Buffer.Get() != CurrentData`.
   - Kết quả: `DestinationData` trỏ vào buffer đối ứng (Buffer B khi Current là Buffer A, và ngược lại).

### 3.2. Đọc và Ghi Trong Shader (Compute Shader Execution)
Trong quá trình Dispatch:
- Các hàm HLSL sinh mã từ Data Interface:
  - `Grid2DCollection.SampleGridVector4Value<Attribute=RGBA>(Unit, Output)`: Lấy mẫu bilinear từ `CurrentData` (đóng vai trò SRV - Shader Resource View).
  - `Grid2DCollection.SetVector4Value<Attribute=RGBA>(IndexX, IndexY, Value)`: Ghi giá trị vào `DestinationData` (đóng vai trò UAV - Unordered Access View).

### 3.3. `PostStage` & Lập Lịch GPU (CPU Bookkeeping vs GPU Dispatch)
Sau khi Dispatch hoàn tất, hàm `PostStage` gọi `EndSimulate()`:

```cpp
void FGrid2DCollectionRWInstanceData_RenderThread::EndSimulate()
{
    CurrentData = DestinationData;
    DestinationData = nullptr;
}
```

1. **Phân Biệt 3 Giai Đoạn Điều Phối & Thực Thi (Scheduling Pipeline):**
   - **RDG Recording Phase (CPU RenderThread):** Các hàm `PreStage`, `PostStage`, `EndSimulate` thực thi trên CPU khi ghi nhận các compute passes và resource transitions vào `FRDGBuilder`. Việc hoán đổi con trỏ `CurrentData = DestinationData` chỉ là CPU bookkeeping để gán đúng SRV/UAV cho pass kế tiếp trong record phase, **không đồng nghĩa GPU đã hoàn tất hay đang chạy**.
   - **Command Submission Phase (RHI / Driver):** Render Graph biên dịch và gửi (submit) command lists sang hardware command queues của GPU driver.
   - **GPU Execution & Completion Phase (Phần Cứng GPU):** GPU phần cứng thực thi compute dispatches, quản lý wave scheduling, flush caches và hoàn tất ghi tài nguyên. Không nhầm lẫn CPU recording với thời điểm GPU hoàn tất.
2. **Phân Biệt Ranh Giới Đồng Bộ (Inter-Dispatch vs Intra-Dispatch):**
   - **Resource Dependency giữa các Dispatches (Inter-Dispatch):** Giữa hai dispatches khác nhau (ví dụ giữa Stage 0 và Stage 1, hoặc giữa các vòng lặp của `BlurGrid`), RDG chèn Resource Transition Barriers (UAV Write $\to$ SRV Read) đảm bảo flush cache VRAM giữa các dispatches.
   - **Race Condition giữa các GPU Threads trong cùng một Dispatch (Intra-Dispatch):**
     * RDG Transition Barrier hoàn toàn không có tác dụng trong nội bộ 1 dispatch.
     * Workgroup Barrier (`GroupMemoryBarrierWithGroupSync`): Chỉ có phạm vi đồng bộ trong nội bộ 1 threadgroup cục bộ (ví dụ 64 hoặc 128 threads), hoàn toàn không thể đồng bộ trên toàn bộ lưới $512 \times 512$ threads của GPU.
     * Phép toán Atomic (`InterlockedAdd`, v.v.): Chỉ hỗ trợ các phép toán số học vô hướng cơ bản; **không thể tự thay thế thuật toán Ping-Pong Double-Buffering** vốn cần đọc mẫu láng giềng đa điểm (như 4-corner tap trong blur hoặc bilinear tap trong advection) mà không bị ghi đè dữ liệu đang đọc!

### 3.4. Tính Bền Vững Của Dữ Liệu (Data Persistence Qua Iterations & Ticks)
- **Qua từng Iteration (trong cùng frame):** Dữ liệu được bảo toàn nhờ cập nhật con trỏ `CurrentData = DestinationData` ở CPU bookkeeping cuối mỗi iteration. Vòng lặp $i+1$ luôn đọc kết quả của vòng lặp $i$.
- **Qua từng Simulation Tick (giữa các frame):**
  - Con trỏ `CurrentData` được lưu giữ qua các khung hình, NHƯNG tính bền vững thực tế phụ thuộc chặt chẽ vào:
    1. Cờ `ClearBeforeNonIterationStage` (được cấu hình `true` trong snapshot EmitterSpawn của mẫu).
    2. Reset khi emitter reset hoặc resize (`ResetData`).
    3. Logic ghi đè của shader trong từng stage (ví dụ có hòa trộn decay hay vẽ đè toàn bộ).
  - Do đó, **không mặc định sample tự động tạo feedback trails kéo dài** nếu shader hoặc system có cơ chế clear/ghi đè qua các frame.

---

## 4. Bóc Tách Rạch Ròi Hai Đường Xuất Dữ Liệu Ra Render Target

Trong kiến trúc của Niagara UE 5.8, có hai phương thức xuất dữ liệu từ `Grid2D Collection` sang `Texture Render Target 2D`. Cần phân biệt rõ ràng:

| Tiêu Chí So Sánh | Đường 1: Ghi Trực Tiếp Qua Stage (ĐƯỜNG MẪU DÙNG) | Đường 2: Copy Tự Động Qua `RenderTargetToCopyTo` |
|---|---|---|
| **Cơ chế thực thi** | Chạy một Simulation Stage riêng biệt (`RenderGridToRenderTarget`) với `IterationSource = DataInterface` (`RenderTarget2D`). | Tận dụng hàm `PostSimulate` trong C++ Engine gọi lệnh sao chép texture cấp thấp (`CurrentData->CopyToTexture`). |
| **Bằng chứng trong Sample** | **Được xác nhận 100% trong AST đồ thị:** Stage 3 gọi module `RenderGrid`, bên trong dùng node `Set Render Target Value`. | **Không dùng trong sample:** Thuộc tính `RenderTargetUserParameter` của `Grid2D Collection` để trống (`None`), con trỏ `RenderTargetToCopyTo` là `nullptr`. |
| **Độ linh hoạt nghệ thuật** | **Rất cao:** Cho phép chuyển hệ màu, chỉnh độ sáng, remap curve, nghịch đảo kênh, hoặc transform UV ngay trong shader trước khi xuất ra Texture. | **Cố định:** Chỉ sao chép pixel-to-pixel thuần túy, yêu cầu độ phân giải và format giữa Grid và RT phải khớp nhau. |
| **Chi phí GPU** | Tốn thêm 1 GPU Compute Dispatch riêng biệt. | Không tốn compute dispatch, chỉ tốn chi phí Copy Pass của GPU RHI/RDG. |

> [!IMPORTANT]
> Mẫu `RenderTargetTexturePainter` sử dụng **Đường 1** (ghi trực tiếp bằng Stage `RenderGridToRenderTarget`). Không suy đoán mẫu dùng Đường 2 chỉ vì mã nguồn C++ có hỗ trợ hàm `CopyToTexture`.

---

## 5. Đường Dẫn Texture Từ Render Target Tới Material & Renderer

Dữ liệu kết xuất từ Render Target được chuyển tới Material theo cơ chế:
1. **Texture Render Target 2D:** Sau khi Stage 3 hoàn tất, đối tượng `UTextureRenderTarget2D` chứa dữ liệu đồ họa hoàn chỉnh ở độ phân giải $512 \times 512$.
2. **Sprite Renderer (`SourceMode = Emitter`):**
   - Emitter chỉ vẽ đúng 1 quad duy nhất (`NumInstances = 1` căn cứ `NiagaraRendererSprites.cpp:1047`).
   - Material gán vào Renderer là `/Niagara/DefaultAssets/DefaultTextureSpriteMaterial`.
3. **Trạng Thái Binding Cụ Thể:** [Unresolved]
   - Về mặt lý thuyết mã nguồn C++ (`NiagaraSpriteRendererProperties.h:365`), struct `FNiagaraRendererMaterialParameters MaterialParameters` tạo ra `MaterialInstanceDynamic` (MID) để gán texture từ Niagara Parameter vào Texture Sampler của Material.
   - Tuy nhiên, trong dữ liệu phản chiếu tĩnh hiện tại của tool extractor, chi tiết các pins của trường `MaterialParameters` chưa được serialize chi tiết $\to$ Ghi nhận **`unresolved`** do giới hạn công cụ, không cố suy diễn tên tham số material.

---

## 6. Gotchas Thực Chiến Cho Technical Artist

1. **Bẫy Kéo Vệt Biên UV (Boundary Smear Artifacts):**
   - **Hiện tượng:** Viền ngoài cùng của Render Target xuất hiện các vệt màu bị kéo dài hoặc dính chặt vào cạnh.
   - **Nguyên nhân:** Hàm `SampleGridVector4Value` mặc định sử dụng chế độ Clamping ở biên $[0, 1]$. Khi vector tải vận (Advection) đẩy tọa độ lùi vượt ra ngoài phạm vi ô lưới, shader lấy giá trị của cell sát mép ngoài cùng.
   - **Cách xử lý:** Trong Scratch Pad hoặc module Advection, luôn chèn hàm triệt tiêu vận tốc ở biên (Boundary Damping) hoặc ép giá trị về 0 khi UV tiệm cận 0.0 hoặc 1.0.
2. **Bẫy Lệch Tỉ Lệ Khi Resize Render Target (Resolution Mismatch):**
   - **Hiện tượng:** Hiệu ứng vẽ bị co cụm ở góc 1/4 hoặc bị phóng đại vỡ hạt.
   - **Nguyên nhân:** Thay đổi kích thước Render Target trong Parameters nhưng quên cập nhật lại module `InitializeGridToRenderTargetSize` ở `EmitterSpawn`, dẫn đến `NumCells` của Grid2D và Size của Render Target bị lệch nhau.
3. **Bẫy Đảo Trật Tự Simulation Stages (Execution Ordering Hazard):**
   - **Hiện tượng:** Texture hiển thị vệt tròn chưa làm mờ hoặc bị nhấp nháy đen từng khung hình.
   - **Nguyên nhân:** Đặt Stage xuất `RenderGridToRenderTarget` trước Stage `BlurGrid` hoặc `AdvectGrid`. Render Target sẽ chỉ nhận được dữ liệu thô chưa qua bộ lọc làm mờ.
4. **Bẫy Nghẽn Băng Thông Bộ Nhớ GPU (Bandwidth & Memory Traffic):**
   - **Hiện tượng:** Tụt khung hình nghiêm trọng trên các GPU tầm trung/di động khi tăng độ phân giải Grid hoặc số lượng Iterations.
   - **Phân biệt ba khái niệm bộ nhớ (Tránh nhầm lẫn):**
     1. *Memory Footprint (Vùng nhớ tĩnh trên VRAM):*
        - Căn cứ công thức C++: $\text{TotalSlices} = \max(\text{NumAttributes} + \text{NumNamedAttribChannelsFound}, 1)$.
        - Vì compiled attribute metadata chưa được inspect ở runtime, tổng số slices thực tế của instance là `[UNRESOLVED]`.
        - **Không xem 6 MB là footprint thực tế của sample.** Ví dụ: nếu $\text{TotalSlices} = 4$ và dùng `HalfFloat` (2 bytes/component), 1 buffer Grid $512 \times 512$ chiếm $2\text{ MB}$; 2 buffers chiếm $4\text{ MB}$; RenderTarget $512 \times 512$ `RTF_RGBA16f` (8 bytes/pixel) chiếm $2\text{ MB}$. Tổng $6\text{ MB}$ chỉ là ví dụ tham số hóa nếu số slices đúng bằng 4.
     2. *Logical Read/Write Traffic (Lưu lượng lý thuyết thuật toán):* Khối lượng dữ liệu đọc/ghi danh định tính theo số cells $\times$ bytes $\times$ số lần tap/pass.
     3. *DRAM Traffic Thực Tế (Băng thông phần cứng đo bằng GPU Hardware Counters):*
        - Tách biệt rõ giữa **GPU Timing / Timestamp** (thời gian chạy dispatch) với **DRAM Traffic** (lưu lượng byte vật lý qua bus VRAM).
        - Nhờ L1/L2 Texture Cache và TMUs tối ưu hóa việc lấy mẫu song tuyến, DRAM traffic thực tế thường nhỏ hơn nhiều so với logical traffic; hoặc có thể lớn hơn nếu cache thrashing.
        - **Không mặc định Unreal Insights hay RenderDoc đo được DRAM bandwidth:** Insights và RenderDoc chủ yếu đo GPU timestamp và event markers; đo DRAM hardware bandwidth đòi hỏi GPU performance counters chuyên dụng (NVIDIA Nsight / AMD RGP).
   - **Thời gian thực thi GPU (GPU Frame Time):** Phụ thuộc vào nhiều yếu tố (compute bound, bandwidth bound, wave occupancy, stalls) và **không nhất thiết có quan hệ tuyến tính** với số iteration.
   - **Cách tối ưu:** Giữ Grid2D ở độ phân giải vừa phải ($256 \times 256$ hoặc $512 \times 512$), tận dụng cơ chế lọc song tuyến (Bilinear Filtering) để nội suy độ mịn trên texture hiển thị thay vì tăng số lượng ô lưới quá mức.

---

## 7. Kế Hoạch Smoke Tests Runtime Đề Xuất (Chưa Thực Thi)

Khi có điều kiện thực nghiệm runtime trên phiên Editor trong tương lai:
1. **Smoke Test 1 (Kiểm Chứng Đường Xuất Texture):**
   - Thử vô hiệu hóa Stage 3 (`RenderGridToRenderTarget`) trong khi vẫn giữ nguyên Grid2D chạy $\to$ Xác nhận Render Target không còn nhận được dữ liệu mới (chứng minh sample phụ thuộc hoàn toàn vào Đường 1, không tự copy qua Đường 2).
2. **Smoke Test 2 (Đo Lường Độ Phân Giải Khác Biệt):**
   - Đặt `RenderTarget.Size` thành $1024 \times 1024$ nhưng cố tình giữ `Grid2D.NumCells` ở $256 \times 256$ $\to$ Kiểm tra chất lượng làm mờ và tính chính xác của hàm `ExecToUnit` trong `RenderGrid`.
3. **Smoke Test 3 (Đo Lường GPU Frame Time & Phân Tích Băng Thông Theo Vòng Lặp):**
   - Sử dụng GPU Profiler / Timer Queries đo biến thiên GPU Frame Time khi quét `NumIterations` từ 1 đến 8 trên `BlurGrid`.
   - Đối với DRAM Bandwidth, sử dụng GPU Hardware Counters chuyên dụng (Nsight Graphics / AMD RGP) để bắt hardware counters VRAM throughput thay vì suy đoán từ GPU time.

---

## 8. Trạng Thái Quản Lý, Đồng Bộ Kiểm Thử & Gaps

- **Trạng thái xác minh:** Giữ nguyên `runtime_verified = 0`, `visually_reviewed = 0`. Toàn bộ asset gốc trên đĩa được giữ nguyên Read-Only 100%.
- **Bảo toàn kiểm thử hồi quy:**
  - File kiểm tra [`simple_mcp_test.py`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/Scripts/simple_mcp_test.py) duy trì thành công $100\%$ các bài kiểm tra:
    - 358 Citations PASS.
    - 241 Targeted Structural Assertions PASS trên 24 suites.
    - 6 Dedicated NDC Invariants + 6 Negative Controls PASS.
    - 4 Dedicated Stage Configuration Invariants (`STAGE-01` .. `STAGE-04`) + 4 Negative Controls PASS.
- **Bằng chứng Raw Dumps lưu trữ tại `Evidence/Raw/`:**
  - `BlurGridValues_GraphInspection.json` (40.8 KB)
  - `AdvectGrid_GraphInspection.json` (110.1 KB)
  - `InitializeGridToRenderTargetSize_GraphInspection.json` (15.9 KB)
  - `RenderGrid_GraphInspection.json` (24.1 KB)
  - `EmitterSpawn_GraphInspection.json` (129.8 KB)
- **Gaps ghi nhận:**
  - Chi tiết thuộc tính `MaterialParameters` kết nối Texture vào MID của Sprite Renderer chưa serialize được qua reflection $\to$ Unresolved.
  - Telemetry đo băng thông GPU thực tế và format runtime chính xác: Unresolved (cần runtime capture).

