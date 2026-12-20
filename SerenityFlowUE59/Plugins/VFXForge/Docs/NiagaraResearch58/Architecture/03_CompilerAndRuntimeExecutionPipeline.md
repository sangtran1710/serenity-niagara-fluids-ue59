# Đường Ống Biên Dịch và Thực Thi Runtime trong Niagara UE 5.8 (Compiler & Runtime Execution Pipeline)

## 1. Toàn Cảnh Đường Ống Biên Dịch (Compilation Pipeline)

Trong Unreal Engine 5.8, quy trình biến đổi từ đồ thị node trong Editor thành mã máy thực thi diễn ra qua 4 giai đoạn độc lập:

```
[Niagara Node Graph]
         │
         ▼ (1. Graph Translation: FNiagaraCompiler)
[Biểu diễn Trung gian AST (Abstract Syntax Tree)]
         │
         ├──► (2A. Nhánh CPU: FNiagaraVMExecutableData)
         │       └──► Sinh mã Bytecode nhị phân cho Niagara VectorVM (CPU)
         │
         └──► (2B. Nhánh GPU: FNiagaraHlslTranslator)
                 └──► Sinh mã Compute Shader HLSL (NiagaraEmitterInstanceShader.usf)
                         │
                         ▼ (3. DirectX Shader Compiler - DXC SM6)
                 [Mã Nhị phân GPU DXIL / SPIR-V]
```

- **`FNiagaraCompiler` (`NiagaraCompiler.cpp`):**
  - Chịu trách nhiệm duyệt đồ thị node từ các chân Output ngược trở về Input (Reverse Dependency Traversal).
  - Phân tích tĩnh: Xác định các biến đọc/ghi, giải quyết các Static Switches, phát hiện vòng lặp vô hạn (Cycle Detection) và loại bỏ dead-code.
- **`FNiagaraHlslTranslator` (`NiagaraHlslTranslator.cpp`):**
  - Với các Emitter đặt ở `GPUComputeSim`, bộ dịch mã này sẽ "phẳng hóa" toàn bộ Parameter Map và chuỗi module thành một hàm HLSL duy nhất `Simulate()`.
  - Kết hợp với file template gốc `NiagaraEmitterInstanceShader.usf` để tạo ra shader tính toán hoàn chỉnh.

---

## 2. Thực Thi Trên CPU: Niagara VectorVM (CPU Execution Model)

Khi Emitter đặt ở `CPUSim`, mã không được dịch thẳng ra x86/x64 assembly nguyên bản mà chạy trên một máy ảo vector hiệu năng cao gọi là **VectorVM**:

- **Bản chất của VectorVM:**
  - Là máy ảo hướng thanh ghi (Register-based Virtual Machine) được Epic Games tối ưu hóa cực sâu bằng tập lệnh SIMD (SSE, AVX-2, AVX-512, ARM Neon).
  - Thay vì xử lý từng particle một cách tuần tự (Scalar processing), VectorVM gom các hạt thành từng khối (Batches, thường là $64$ hoặc $128$ hạt mỗi cụm) và thực thi đồng thời 1 chỉ thị trên toàn bộ cụm hạt đó.
- **Phân luồng Task Graph (Async Worker Threads):**
  - Quá trình chạy VectorVM không nhất thiết phải khóa cứng trên Game Thread.
  - Khi cờ `r.VFX.Niagara.AllowAsyncWork = 1` được kích hoạt, Engine tự động đẩy tác vụ tính toán hạt sang các luồng phụ của CPU (Worker Threads trong Unreal Task Graph), giải phóng Game Thread để xử lý AI, Animation và Gameplay logic.

---

## 3. Thực Thi Trên GPU: Compute Shader Dispatch (GPU Execution Model)

Khi Emitter đặt ở `GPUComputeSim`, quá trình mô phỏng đạt hiệu năng xử lý song song tối đa:

- **Mô hình Khối Tính Toán (Thread Groups & Waves):**
  - Shader được dispatch dưới dạng các Thread Group kích thước $64$ threads (trên AMD Wave64) hoặc $32$ threads (trên NVIDIA Warp32).
  - Mỗi thread chịu trách nhiệm tính toán chính xác cho đúng 1 particle.
- **Tách Biệt Đồng Bộ CPU-GPU (No CPU Readback in Sim Loop):**
  - Hạt sinh ra trên GPU, tính toán vận tốc và vị trí trên GPU, và buffer vị trí đó được nạp thẳng sang Vertex/Pixel Shader của Renderer trên GPU để vẽ lên màn hình.
  - Dữ liệu không quay ngược về RAM của CPU trong vòng lặp dựng hình chính, giúp giảm thiểu chi phí chuyển đổi bộ nhớ qua bus PCIe.

---

## 4. Cấu Trúc Bộ Nhớ Dữ Liệu: SoA vs AoS (Memory Layout)

Đây là điểm khác biệt cốt lõi giữa hệ thống Cascade cũ và Niagara hiện đại:

- **Cascade Cũ (Array of Structures - AoS):**
  - Lưu mỗi hạt như một struct lớn: `struct Particle { Position, Velocity, Color, Size, Age }`.
  - Mảng dữ liệu: `[Particle_0, Particle_1, Particle_2, ...]`.
  - *Nhược điểm:* Khi một module chỉ muốn cập nhật `Position`, CPU/GPU vẫn phải kéo toàn bộ struct (gồm cả Color, Size) vào Cache Line, gây phân mảnh và giảm hiệu quả nạp cache.
- **Niagara Hiện Đại (Structure of Arrays - SoA):**
  - Tách riêng từng thuộc tính thành một mảng độc lập liên tục trong bộ nhớ:
    - Mảng `Positions`: `[Pos_0, Pos_1, Pos_2, ...]` (Lưu liên tục trong bộ đệm).
    - Mảng `Velocities`: `[Vel_0, Vel_1, Vel_2, ...]`.
    - Mảng `Colors`: `[Color_0, Color_1, Color_2, ...]`.
  - *Ưu điểm:* Khi module `AddVelocity` chạy, GPU chỉ nạp đúng mảng `Positions` và `Velocities` vào bộ nhớ đệm L1/L2, giúp tăng hiệu quả truy xuất tuần tự (Coalesced Memory Access) và giảm tiêu hao băng thông bộ đệm.

---

## 5. Luồng Truyền Dữ Liệu: GameThread $\to$ RenderThread $\to$ GPU

Quy trình đồng bộ dữ liệu giữa các thread trong 1 frame:

```
[Game Thread (Tick)]
   │  - Tính toán vị trí Actor, đọc User Parameters
   │  - Gói dữ liệu vào FNiagaraSystemInstance
   │
   ▼ (Enqueue Render Command)
[Render Thread]
   │  - FNiagaraRenderer tạo Scene Proxy
   │  - Chuẩn bị Resource Table, Binding Descriptor Sets
   │
   ▼ (RHI Command List Dispatch)
[GPU Compute Pass]
   │  - Chạy NiagaraComputeShader.usf (Cập nhật vị trí SoA buffers)
   │
   ▼
[GPU Rasterization Pass]
   │  - G-Buffer Base Pass / Translucency Pass
   │  - Renderer đọc SoA buffers vẽ Quad/Mesh ra màn hình
```

- **Kỷ luật Thread-Safety:**
  - Game Thread không bao giờ ghi trực tiếp vào buffer của GPU. Mọi thay đổi từ Blueprint (ví dụ `SetVariableFloat`) được lưu vào một hàng đợi lệnh (Render Command Queue) và gửi sang Render Thread ở cuối frame để cập nhật đồng bộ, ngăn chặn hoàn toàn lỗi xé hình hoặc crash bộ nhớ (Race Condition).
