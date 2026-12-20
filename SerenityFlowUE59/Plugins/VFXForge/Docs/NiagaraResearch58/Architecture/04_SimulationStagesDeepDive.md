> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Bóc Tách Chuyên Sâu Kiến Trúc Simulation Stages trong UE 5.8 (Simulation Stages Deep Dive)

Tài liệu này bóc tách và tổng hợp kiến trúc **Simulation Stages** trong Niagara UE 5.8 dựa trên bằng chứng kiểm tra tĩnh thực nghiệm (reflection serialization, live system inspection qua MCP session) từ mẫu đại diện chính thức của Engine:
- **Sample Asset:** `/Niagara/DefaultAssets/Templates/BehaviorExamples/RenderTargetTexturePainter.uasset` (`UNiagaraSystem`)
- **Emitter đại diện:** `PaintGrid` (`GPUComputeSim`)
- **Các mẫu khảo sát mở rộng:** `/Game/NiagaraExamples/Utilities/SpriteGeneration/SmokePuffLight/NS_SmokePuffLight.uasset` (18 simulation stages cho 3D Gas Simulation) và `NS_ExplosionRoil.uasset`.
- **Engine Source UE 5.8:** `NiagaraSimulationStageBase.h`, `NiagaraCore.h`, `NiagaraScriptBase.h`, `NiagaraHlslTranslator.h`, `NiagaraHlslTranslator.cpp`, `NiagaraStackSimulationStageGroup.cpp`, `NiagaraGpuComputeDispatch.cpp`, `NiagaraDataInterfaceGrid2DCollection.h`, `NiagaraDataInterfaceGrid2DCollection.cpp`.

---

## 1. Sơ Đồ Execution Pipeline & Data Flow

### 1.1. Vị Trí Simulation Stages Trong GPU Execution Pipeline & Runtime Scheduling
*Source đối chiếu: `NiagaraHlslTranslator.cpp:1942-1965`, `NiagaraGpuComputeDispatch.cpp:903-950`*

Cần phân biệt rõ giữa **Simulation Tick** và **Frame Hiển Thị (Render Frame)**:
- **Simulation Tick:** Diễn ra trên GameThread (tính delta time, chuẩn bị dynamic parameters) và RenderThread (enqueue các GPU Compute Dispatches). Một Emitter có thể chạy nhiều simulation ticks trong một frame hiển thị (sub-stepping) hoặc bị cull độc lập với frame rate hiển thị của Viewport.
- **Frame Hiển Thị (Render Frame):** Giai đoạn SceneRenderer thực thi các pass rasterization (G-Buffer, Translucency, Post-Processing) và Present lên màn hình.

Trong một Simulation Tick của GPU Emitter:
1. `EmitterSpawn` / `EmitterUpdate` chuẩn bị constants và kích thước tài nguyên.
2. `ParticleSpawn` / `ParticleUpdate` (nếu có module và có hạt active).
3. **Simulation Stages (0..N-1):** Được điều phối tuần tự sau Particle Update. Tại runtime (`NiagaraGpuComputeDispatch.cpp`), mỗi stage và mỗi vòng lặp `IterationIndex` (từ $0$ đến $\text{NumIterations}-1$) tạo ra một `FNiagaraGpuDispatchGroup` với `FNiagaraSimStageData` riêng biệt trên Command Queue GPU.
4. **Renderer:** Đọc buffer kết quả (hạt hoặc Texture) để kết xuất quad / mesh lên màn hình trong render pass tương ứng. Stage `RenderGridToRenderTarget` là stage cuối cùng trong cấu hình Emitter của sample, không mặc định là thời điểm kết thúc khung hình hiển thị.

```mermaid
flowchart TD
    subgraph CPU_Thread ["GameThread Simulation Tick"]
        A["Emitter Spawn / Update Script"] --> B["Compute Particle Counts & Dynamic Constants"]
    end

    subgraph GPU_Pipeline ["GPU Compute Pipeline (Niagara GpuComputeDispatch)"]
        B --> C["Stage: Particle Spawn (Nếu có hạt mới)"]
        C --> D["Stage: Particle Update (Nếu có hạt active)"]
        
        subgraph SimStages ["Simulation Stages (Thực thi tuần tự 0..N-1)"]
            direction TB
            E1["Simulation Stage 0: PaintToGrid (1 Dispatch)"]
            E2["Simulation Stage 1: BlurGrid (4 Iterations = 4 Dispatches)"]
            E3["Simulation Stage 2: AdvectGrid (1 Dispatch)"]
            E4["Simulation Stage 3: RenderGridToRenderTarget (Stage cuối của sample)"]
            
            E1 -->|GPU Resource Barrier / Buffer Sync| E2
            E2 -->|GPU Resource Barrier / Buffer Sync| E3
            E3 -->|GPU Resource Barrier / Buffer Sync| E4
        end
        
        D --> E1
        E4 --> F["Renderer: NiagaraSpriteRenderer (SourceMode = Emitter)"]
    end
```

### 1.2. Sơ Đồ Luồng Dữ Liệu Của Mẫu `RenderTargetTexturePainter`

Emitter mẫu `PaintGrid` cấu hình stack `ParticleSpawn` và `ParticleUpdate` rỗng. Toàn bộ tính toán được thực hiện trực tiếp trên các ô lưới 2D (`Grid2D Collection`) với kích thước $512 \times 512$ và xuất kết quả ra Texture (`RenderTarget2D` $512 \times 512$):

```mermaid
sequenceDiagram
    autonumber
    participant Emitter as Emitter Lifecycle (GPUComputeSim)
    participant Grid as Data Interface: Grid2D Collection (512x512)
    participant RT as Data Interface: Render Target 2D (512x512)
    participant Renderer as Sprite Renderer (SourceMode: Emitter)

    Note over Emitter,Grid: EmitterSpawn: InitializeGridToRenderTargetSize (gán 512x512)
    Emitter->>Grid: Stage 0 [PaintToGrid]: RenderCircleToGrid (Vẽ vòng tròn vào ô lưới)
    Note over Grid: Chọn buffer đầu tiên (Buffer != CurrentData || !RequiresBuffering)
    loop 4 Iterations (Ping-Pong Swap)
        Emitter->>Grid: Stage 1 [BlurGrid]: BlurGridValues (Diagonal 4-corner box filter, mở rộng bán kính)
    end
    Note over Grid: Buffer A <-> Buffer B hoán đổi an toàn tránh race condition
    Emitter->>Grid: Stage 2 [AdvectGrid]: AdvectGrid (1st-order Semi-Lagrangian Advection)
    Emitter->>RT: Stage 3 [RenderGridToRenderTarget]: RenderGrid (Đọc ô lưới -> Ghi pixel Texture)
    RT-->>Renderer: [UNRESOLVED] Gán Texture Render Target vào MID Parameter của Material (Chưa serialize qua reflection)
```

---

## 2. Bảng Giải Thích Cấu Hình Mẫu Đại Diện (`RenderTargetTexturePainter`)

Dữ liệu trích xuất thực nghiệm từ [`RenderTargetTexturePainter_SystemInspection.json`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/Raw/RenderTargetTexturePainter_SystemInspection.json):

| Thuộc Tính (Property) | Giá Trị Thực Tế | Ý Nghĩa Kỹ Thuật | Phân Loại |
|---|---|---|---|
| **Emitter Name** | `PaintGrid` | Tên Emitter duy nhất trong System. | [Observed] |
| **Sim Target** | `GPUComputeSim` | Bắt buộc cho Emitter có Simulation Stage; CPU không được hỗ trợ. | [Source-Backed] |
| **Particle Stack** | Rỗng (`ParticleSpawn`, `ParticleUpdate` không có module) | Cấu hình chủ đích không dùng logic hạt; đây là quan sát cấu hình, không phải phép đo telemetry runtime count. | [Observed] |
| **System Fixed Bounds** | `system_fixed_bounds_enabled = false` | System không bật Fixed Bounds. | [Observed] |
| **Calculate Bounds Mode** | `Dynamic` | Emitter dùng chế độ bounds Dynamic, không bật Fixed Bounds. Nguồn bounds thực tế tại runtime ghi nhận **unresolved**. | [Observed] |
| **Stage 0: Name** | `PaintToGrid` | Khởi tạo / vẽ hình vector vào trường ô lưới. | [Observed] |
| **Stage 0: IterationSource** | `DataInterface` | Lặp qua các ô cell của `Emitter.Grid2D Collection`. | [Observed] |
| **Stage 0: NumIterations** | 1 | Chạy 1 vòng lặp per-frame. | [Observed] |
| **Stage 0: Module** | `RenderCircleToGrid` | Vẽ vòng tròn năng lượng vào tọa độ ô lưới. | [Observed] |
| **Stage 1: Name** | `BlurGrid` | Làm mờ trường giá trị ô lưới theo ma trận láng giềng. | [Observed] |
| **Stage 1: IterationSource** | `DataInterface` | Lặp qua các ô cell của `Emitter.Grid2D Collection`. | [Observed] |
| **Stage 1: NumIterations** | **4** | **Multi-Pass Iteration**: Lặp 4 lần tuần tự trong cùng 1 frame để mở rộng vùng nhòe. | [Observed] |
| **Stage 1: Module** | `BlurGridValues` | Diagonal 4-corner tap (Offsets $\pm 0.5$, lấy mẫu bilinear `SampleGridVector4Value`). | [Observed] |
| **Stage 2: Name** | `AdvectGrid` | Tải vận (advection) chất lỏng theo trường vận tốc. | [Observed] |
| **Stage 2: IterationSource** | `DataInterface` | Lặp qua các ô cell của `Emitter.Grid2D Collection`. | [Observed] |
| **Stage 2: NumIterations** | 1 | Chạy 1 bước advection mỗi khung hình. | [Observed] |
| **Stage 2: Module** | `AdvectGrid` | Semi-Lagrangian Advection: Euler backtracking UV theo Curl Noise + Vector hướng tâm. | [Observed] |
| **Stage 3: Name** | `RenderGridToRenderTarget` | Xuất dữ liệu từ ô lưới tính toán sang Texture hiển thị. | [Observed] |
| **Stage 3: IterationSource** | `DataInterface` | Lặp qua các pixel của `Emitter.Render Target 2D`. | [Observed] |
| **Stage 3: NumIterations** | 1 | Chạy 1 lần ở stage cuối của Emitter mẫu (không mặc định là cuối frame). | [Observed] |
| **Stage 3: Module** | `RenderGrid` | Đọc giá trị ô lưới và ghi vào Render Target Texture. | [Observed] |
| **Renderer** | `NiagaraSpriteRendererProperties` | `SourceMode = Emitter`, render 1 quad duy nhất hiển thị texture từ Render Target. | [Observed] |

---

## 3. Khi Nào Dùng Simulation Stage vs Khi Nào Particle Update Đủ?

| Tiêu Chí So Sánh | Particle Update Truyền Thống | Simulation Stage |
|---|---|---|
| **Số lần thực thi per-frame** | Phụ thuộc culling, scalability và sub-stepping (mặc định 1 lần khi active). | **$1$ hoặc $N$ lần** (`NumIterations \ge 1`), chạy multi-pass dispatches độc lập. |
| **Đối tượng lặp (Iteration)** | Chỉ lặp trên **tập hạt active** (`NumParticles`). | Hạt (`Particles`), Ô lưới (`Grid2D/3D`), Texture (`RenderTarget`), hoặc chỉ số tự do (`DirectSet`). |
| **Truy cập láng giềng (Spatial/Neighbor)** | Rất khó; hạt không thể đọc thuộc tính cập nhật của hạt khác trong cùng frame mà không bị race condition. | **Rất mạnh**: Hỗ trợ đọc cell lân cận (Neighbor grid, Convolution Stencil, Blur, Pressure Solve). |
| **Cơ chế Buffer** | Double-buffer mặc định của particle dataset (Read Current $\to$ Write Destination). | **Ping-Pong Buffer** giữa các iterations đối với Data Interface RW (hoặc in-place khi chỉ ghi) theo implementation Grid2D đã kiểm tra. |
| **Yêu cầu phần cứng / SimTarget** | Chạy tốt trên cả `CPUSim` và `GPUComputeSim`. | **Chỉ hỗ trợ `GPUComputeSim`**. Cấm hoàn toàn trên CPU. |
| **Lập lịch Dispatch** | 1 Compute Dispatch thông thường cho Update (nếu active). | Điều phối theo từng stage và từng iteration (`FNiagaraGpuDispatchGroup`). |
| **Trường hợp sử dụng điển hình** | Khói bụi cơ bản, tia lửa, đạn bay, point-sprite thông thường. | Mô phỏng chất lỏng (Fluid/Gas Grid 2D/3D), phản ứng boids láng giềng, vẽ render target tương tác thời gian thực. |

---

## 4. Bóc Tách Chi Tiết 5 Trục Kỹ Thuật

### Trục 1: Vị Trí Trong Execution Pipeline & Giới Hạn Stage trong UE 5.8
*Source đối chiếu: `NiagaraHlslTranslator.h:84-85`, `NiagaraHlslTranslator.cpp:1942-1965`, `NiagaraGpuComputeDispatch.cpp:903-950`*

1. **Thứ tự thực thi và Runtime Dispatch:**
   - Trong HLSL Translator, các stage sinh code tuần tự theo `ENiagaraCodeChunkMode::SimulationStageBody` từ Stage 0 đến $N-1$ sau Particle Update.
   - Tại runtime GPU dispatcher (`NiagaraGpuComputeDispatch.cpp`), mỗi stage và mỗi vòng lặp `IterationIndex` được enqueue thành một `FNiagaraGpuDispatchGroup` với metadata `FNiagaraSimStageData` xác định `Source` và `Destination` buffer dựa trên `bWritesParticles` và `bPartialParticleUpdate`.
2. **Số lượng Stage tối đa (C++ Source UE 5.8):** [Source-Backed]
   - Căn cứ `NiagaraHlslTranslator.h:85`:
     ```cpp
     SimulationStageBody,
     SimulationStageBodyMax = SimulationStageBody + 100,
     ```
   - Căn cứ `NiagaraHlslTranslator.cpp:1948-1953`:
     ```cpp
     SimStage.ChunkModeIndex = (ENiagaraCodeChunkMode)(((int32)ENiagaraCodeChunkMode::SimulationStageBody) + (TranslationStageIndex - 2));
     if (SimStage.ChunkModeIndex >= ENiagaraCodeChunkMode::SimulationStageBodyMax)
     {
         Error(FText::Format(LOCTEXT("TooManySimulationStages", "Cannot support more than %d simulation stages when adding %d!"),
             FText::AsNumber((int32)ENiagaraCodeChunkMode::SimulationStageBodyMax - (int32)ENiagaraCodeChunkMode::SimulationStageBody), ...));
     }
     ```
   - **Giới hạn 100 là giới hạn vùng mã enum (code chunk mode index) của translator đã đối chiếu trong UE 5.8**, không khẳng định khả năng runtime phổ quát trên mọi kiến trúc GPU hay phần cứng khác nhau.

---

### Trục 2: Ba Nguồn Lặp (`ENiagaraIterationSource`)
*Source đối chiếu: `NiagaraCore.h:27-36`*

```cpp
enum class ENiagaraIterationSource : uint8
{
    /** Iterate over all active particles. */
    Particles = 0,
    /** Iterate over all elements in the data interface. */
    DataInterface,
    /** Iterate over a user provided number of elements. */
    DirectSet,
};
```

1. **`Particles` (0):** Luồng GPU dispatch theo số hạt active (`NumParticles`). Có thể kết hợp lọc trạng thái qua `bParticleIterationStateEnabled` (`Particles.StateIndex`).
2. **`DataInterface` (1):** Luồng GPU dispatch theo kích thước phần tử của Data Interface liên kết (ví dụ $512 \times 512$ threads cho Grid2D). Hoàn toàn độc lập với particle count.
3. **`DirectSet` (2):** Luồng GPU dispatch theo kích thước tùy biến (`ElementCountX/Y/Z`) do người dùng chỉ định.

---

### Trục 3: Cơ Chế Buffering Của Grid2D Collection trong UE 5.8
*Source đối chiếu: `NiagaraDataInterfaceGrid2DCollection.h:84-95`, `NiagaraDataInterfaceGrid2DCollection.cpp:2683-2775`*

Cơ chế quản lý bộ đệm của `FGrid2DCollectionRWInstanceData_RenderThread` diễn ra như sau:
1. **`PreStage(Context)` & `BeginSimulate(GraphBuilder, RequiresBuffering)`:**
   - Khi stage là Output Stage (`Context.IsOutputStage() == true`), hàm `PreStage` gọi:
     ```cpp
     ProxyData->BeginSimulate(GraphBuilder, Context.IsInputStage());
     ```
   - `RequiresBuffering = Context.IsInputStage()`:
     - **Trường hợp Buffered Write (Ping-Pong Swap, `Context.IsInputStage() == true`):** Stage vừa đọc vừa ghi vào cùng Grid2D Collection (ví dụ `BlurGrid`, `AdvectGrid`), `RequiresBuffering = true`. `BeginSimulate` bắt buộc tìm/cấp phát một buffer khác với buffer hiện tại (`Buffer.Get() != CurrentData`), gán `DestinationData` riêng biệt để ngăn chặn xung đột đọc-ghi giữa các GPU threads.
     - **Trường hợp `RequiresBuffering == false` (`Context.IsInputStage() == false`):** Điều kiện `Buffer.Get() != CurrentData || !RequiresBuffering` trong C++ engine cho phép chọn ngay buffer đầu tiên trong mảng `Buffers` (`Buffers[0]`). **Điều này không bảo đảm `DestinationData == CurrentData`** nếu trước đó đã tồn tại nhiều buffer và `Buffers[0] != CurrentData`. Nó chỉ cho phép tái sử dụng buffer hiện có mà không ép buộc phải chọn buffer khác `CurrentData`.
     - *Lưu ý:* Trạng thái Output-only của `PaintToGrid` chưa được chứng minh bằng AST của `RenderCircleToGrid` $\to$ [Inferred / Chưa xác minh].
2. **`PostStage(Context)` & `EndSimulate()` (CPU Bookkeeping vs GPU Dispatch):**
   - Cuối mỗi stage xuất, `PostStage` gọi `ProxyData->EndSimulate()`, thực hiện cập nhật con trỏ trên CPU:
     ```cpp
     CurrentData = DestinationData;
     DestinationData = nullptr;
     ```
   - Đây là thao tác bookkeeping trên RenderThread CPU khi ghi lệnh vào RDG, **không đồng nghĩa GPU đã hoàn tất compute dispatch**. Barrier của RDG chỉ giải quyết resource dependency giữa các dispatches; race condition giữa các GPU threads trong cùng 1 dispatch (intra-dispatch) bắt buộc phải giải quyết bằng Double-Buffering (Ping-Pong buffers).
3. **`PostSimulate(Context)`:**
   - Nếu có yêu cầu sao chép ra Render Target (`RenderTargetToCopyTo != nullptr`), hàm sao chép `CurrentData->CopyToTexture(...)` sang Render Target Texture.
4. **Phân định ranh giới:**
   - Đây là cơ chế riêng của `NiagaraDataInterfaceGrid2DCollection`, không thể khái quát thành quy tắc chung cho mọi RW Data Interface.
   - Thuộc tính `bDisablePartialParticleUpdate` thuộc về quản lý dataset hạt particle trong `NiagaraGpuComputeDispatch.cpp:940`, hoàn toàn không liên quan và không phải bằng chứng cho cơ chế buffering của Grid2D.

---

### Trục 4: Thuật Toán Bên Trong Mẫu (`BlurGridValues` & `AdvectGrid`)
*Source đối chiếu: Graph AST từ `inspect_niagara_script_graph`*

1. **`BlurGridValues` (Stage 1):** [Observed & Source-Backed]
   - Sử dụng Custom HLSL node với **4-corner diagonal stencil** (mẫu lấy mẫu 4 góc đường chéo):
     ```hlsl
     float2 Offsets = float2(0.5, -0.5);
     StageIterations += 1;
     CornerTap = dxdy * StageIterations;
     Taps[0] = CornerTap * Offsets.yy; // (-0.5, -0.5)
     Taps[1] = CornerTap * Offsets.xy; // (+0.5, -0.5)
     Taps[2] = CornerTap * Offsets.yx; // (-0.5, +0.5)
     Taps[3] = CornerTap * Offsets.xx; // (+0.5, +0.5)
     // Lấy mẫu song tuyến (bilinear) trên Grid2D tại 4 góc:
     Grid2DCollection.SampleGridVector4Value<Attribute=RGBA>(Unit + Taps[0], Outputs[0]);
     ...
     OutputBlurGrid = (Outputs[0] + Outputs[1] + Outputs[2] + Outputs[3]) / 4.0;
     ```
   - Với mỗi vòng lặp của `NumIterations = 4`, khoảng cách `CornerTap` mở rộng ra ngoài theo `StageIterations`, tạo hiệu ứng làm mờ đa lớp (multi-pass box filter blur).
2. **`AdvectGrid` (Stage 2):** [Observed & Source-Backed]
   - Thực thi thuật toán **Semi-Lagrangian Advection bậc 1**:
     - Quy đổi chỉ số luồng sang tọa độ UV `Unit` $[0, 1] \times [0, 1]$.
     - Tính vector vận tốc tải vận bằng cách hòa trộn giữa trường `Curl Noise` (`NiagaraDataInterfaceCurlNoise`) và vector hướng tâm.
     - Truy ngược tọa độ theo thời gian (Euler backtracking): $\text{BacktrackedUV} = \text{GridUV} - \text{AdvectionAmount}$.
     - Lấy mẫu song tuyến giá trị trường ô lưới tại tọa độ lùi qua `SampleGridVector4Value` và ghi lại vào `AdvectedGrid`.
3. **Độ Phân Giải Grid2D & RenderTarget:** [Observed]
   - Serialize AST của `NiagaraDataInterfaceRenderTarget2D` ghi nhận thuộc tính `Size = (X: 512, Y: 512)`.
   - Tại `EmitterSpawn`, module `InitializeGridToRenderTargetSize` đọc kích thước này và truyền vào `Grid2DCollection.SetNumCells(512, 512)`. Cả hai đều được thiết lập chuẩn xác ở độ phân giải $512 \times 512$.
4. **Đường Dẫn Texture Tới Material:** [Unresolved]
   - Sprite Renderer sử dụng `/Niagara/DefaultAssets/DefaultTextureSpriteMaterial`. Mã C++ `NiagaraSpriteRendererProperties.h:365` hỗ trợ `MaterialParameters` để tạo `MaterialInstanceDynamic` gắn texture từ biến Niagara. Tuy nhiên trong raw dump hiện tại, trường này chưa được serialize chi tiết $\to$ Ghi nhận **unresolved** do giới hạn extractor.

---

### Trục 5: Ranh Giới CPU/GPU, Bounds & Failure Modes

1. **Lệnh cấm CPU tuyệt đối trong UE 5.8:** [Source-Backed]
   - `NiagaraStackSimulationStageGroup.cpp:144-145`: *"Simulation stages are not supported on CPU, please change the emitter to GPU"*.
2. **Bounds của Emitter Không Dùng Hạt:** [Observed & Unresolved]
   - Trong raw dump của mẫu: `system_fixed_bounds_enabled = false` và `calculate_bounds_mode = "Dynamic"`.
   - Bác bỏ kết luận phỏng đoán trước đây rằng *"zero-particle emitter bắt buộc Fixed Bounds"*.
   - Với `SourceMode = Emitter`, Sprite Renderer kết xuất 1 quad duy nhất. Cách thức dynamic bounds được cập nhật ở runtime trên GPUComputeSim khi không có hạt vật lý chưa thể xác minh bằng static analysis $\to$ Ghi nhận **unresolved**.
3. **Gotchas & Phương Pháp Debug:**
   - *Lỗi phụ thuộc trật tự:* Đặt stage Render trước stage Blur/Advect sẽ làm Render Target hiển thị dữ liệu chưa qua xử lý hoặc trễ frame.
   - *Bùng nổ chi phí GPU:* Mỗi iteration là một GPU Compute Dispatch độc lập kèm GPU memory barrier. Đặt `NumIterations` lớn trên ô lưới độ phân giải cao sẽ gây nghẽn hàng đợi lệnh GPU.
   - *Công cụ Debug:* Sử dụng GPU Profiler trong Editor, Unreal Insights, hoặc RenderDoc để chụp capture từng dispatch shader. (CVar `fx.Niagara.Debug.ShowSimStages` không tồn tại trong source UE 5.8).

---

## 5. Bốn Invariant Cấu Hình Kiểm Thử (`STAGE-01` đến `STAGE-04`)

Bốn kiểm tra invariant cấu hình đã được tích hợp vào `Evidence/Scripts/simple_mcp_test.py` nhằm bảo vệ tính toàn vẹn của mẫu đại diện:
> [!NOTE]
> Đây là các **kiểm tra cấu hình tĩnh (Configuration Checks)** dựa trên raw dump, không chứng minh thuật toán, dispatch count thực tế, hình ảnh visual hay hiệu năng runtime.

| Mã Kiểm Tra | Nội Dung Kiểm Tra | Kết Quả Baseline | Kiểm Thử Âm Tính (Fault Injection) |
|---|---|---|---|
| **STAGE-01** | `sim_target == 'GPUComputeSim'` và duy nhất 1 Emitter. | **PASS** | Đổi sang `CPUSim` $\to$ **FAIL** (`NEG-STAGE-01`). |
| **STAGE-02** | 4 Simulation Stages enabled, đúng thứ tự: `PaintToGrid` $\to$ `BlurGrid` $\to$ `AdvectGrid` $\to$ `RenderGridToRenderTarget`. | **PASS** | Đảo thứ tự `BlurGrid` và `RenderGrid` $\to$ **FAIL** (`NEG-STAGE-02`). |
| **STAGE-03** | Cả 4 stages dùng `IterationSource = DataInterface`, 3 stage đầu liên kết `Emitter.Grid2D Collection`, stage cuối liên kết `Emitter.Render Target 2D`. | **PASS** | Đổi stage 3 trỏ về `Grid2D` $\to$ **FAIL** (`NEG-STAGE-03`). |
| **STAGE-04** | `NumIterations` đúng chuỗi `[1, 4, 1, 1]`, `ExecuteBehavior` đều là `Always`. | **PASS** | Đổi `BlurGrid.NumIterations` từ 4 về 1 $\to$ **FAIL** (`NEG-STAGE-04`). |

---

## 6. Kế Hoạch Smoke Tests Runtime Đề Xuất (Chưa Thực Thi)

1. **Test 1 (Đo Lường Telemetry GPU Dispatches):**
   - Dùng Unreal Insights (GPU Track) để quan sát số lượng Compute Dispatches thực tế phát sinh bởi Emitter `PaintGrid`.
2. **Test 2 (Kiểm Chứng Multi-Pass Blur):**
   - Thay đổi `BlurGrid.NumIterations` giữa các giá trị 1, 2, 4 trên runtime PIE và chụp ảnh buffer Render Target để đo lường độ phân tán gradient nhòe.
3. **Test 3 (Đo Đạc Dynamic Bounds Runtime):**
   - Dùng `show Bounds` trong viewport để kiểm tra hộp bao thực tế của Emitter khi chạy với `calculate_bounds_mode = "Dynamic"` và không có particle spawn.

---

## 7. Danh Mục Graph Dumps Bổ Sung Trong Evidence/Raw

Toàn bộ AST đồ thị của 4 scripts quyết định hành vi mẫu đã được trích xuất và lưu trữ nguyên vẹn:

| Tên Script | Object Path Trong Asset | Nodes / Pins | Custom HLSL | Truncated | File Lưu Trữ |
|---|---|---|---|---|---|
| **`BlurGridValues`** | `.../RenderTargetTexturePainter:BlurGridValues` | 16 nodes / 53 pins | 1 node (4-corner tap) | `False` | [`BlurGridValues_GraphInspection.json`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/Raw/BlurGridValues_GraphInspection.json) (40.8 KB) |
| **`AdvectGrid`** | `.../RenderTargetTexturePainter:AdvectGrid` | 45 nodes / 153 pins | 0 | `False` | [`AdvectGrid_GraphInspection.json`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/Raw/AdvectGrid_GraphInspection.json) (110.1 KB) |
| **`InitializeGridToRenderTargetSize`** | `.../RenderTargetTexturePainter:InitializeGridToRenderTargetSize` | 6 nodes / 21 pins | 0 | `False` | [`InitializeGridToRenderTargetSize_GraphInspection.json`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/Raw/InitializeGridToRenderTargetSize_GraphInspection.json) (15.9 KB) |
| **`RenderGrid`** | `.../RenderTargetTexturePainter:RenderGrid` | 11 nodes / 29 pins | 0 | `False` | [`RenderGrid_GraphInspection.json`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/Raw/RenderGrid_GraphInspection.json) (24.1 KB) |

---

## 8. Trạng Thái Quản Lý, Gaps & Đề Xuất Tiếp Theo

- **Trạng thái xác minh:** Giữ nguyên `runtime_verified = 0`, `visually_reviewed = 0`. Toàn bộ asset trên đĩa được giữ nguyên Read-Only 100%.
- **Gaps đã làm rõ:**
  - Nguồn dynamic bounds thực tế trên GPUComputeSim khi không có particle: Unresolved.
  - Chi tiết binding của MID material parameter trên Sprite Renderer: Unresolved do giới hạn extractor.
- **Đề xuất chủ đề tiếp theo:**
  - **Grid2D Collection + RenderTarget Read/Write Lifecycle:** Tiếp tục đào sâu vòng đời đọc/ghi dữ liệu giữa CPU GameThread, RenderThread RDG và GPU Shaders trên chính mẫu `RenderTargetTexturePainter` để tái sử dụng toàn bộ bằng chứng và raw dump đã trích xuất.
  - **Chưa mở rộng sang 18-stage Navier-Stokes 3D Gas Simulation** của `NS_SmokePuffLight`.
