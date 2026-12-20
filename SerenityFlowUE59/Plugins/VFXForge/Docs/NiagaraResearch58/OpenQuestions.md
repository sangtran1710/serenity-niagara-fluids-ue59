# Các Câu Hỏi Mở & Điểm Cần Kiểm Chứng Thêm (Open Questions & Technical Gaps)

> **Cập nhật kiểm toán:** 2026-10-02T08:18:00+07:00  
> **Nguyên tắc:** Ghi nhận trung thực các câu hỏi kỹ thuật chuyên sâu, những cơ chế chưa có công cụ inspect tự động trong MCP, hoặc các giả thuyết cần kiểm chứng bổ sung trên bản build runtime.

---

## 1. Cơ Chế Bộ Dịch Mã & Tối Ưu Hóa Bytecode (Compiler & Bytecode Optimization)
- **Câu hỏi:** Trong UE 5.8, trình biên dịch `FNiagaraCompiler` có tự động loại bỏ các phép toán dead-code (Dead Code Elimination) giữa các module liên tiếp nếu biến ghi ra không bao giờ được Renderer hay Module sau đó đọc hay không?
- **Hiện trạng:** Đã quan sát thấy cờ tối ưu hóa trong `FNiagaraHlslTranslator`, nhưng mức độ gộp lệnh (instruction bundling) trên CPU VM bytecode cần kiểm chứng thêm qua disassembly của script bytecode.
- **Phương án kiểm chứng:** So sánh dung lượng byte của `UNiagaraScript::ByteCode` khi bật/tắt các pin không dùng.

---

## 2. Đo Kiểm Hiệu Năng Thực Tế Giữa Stateless Emitter và Stateful Emitter (Stateless Benchmark Gap)
- **Câu hỏi:** Trong `FNiagaraStatelessComputeManager`, việc đánh giá giải tích $P(t) = P_0 + V_0 t + \frac{1}{2} A t^2$ và ghi vào output buffer (`Common_FloatOutputBuffer`) mang lại chênh lệch thời gian GPU Compute cụ thể là bao nhiêu so với dispatch Stateful ping-pong truyền thống ở các mốc $10,000$, $100,000$ và $1,000,000$ hạt?
- **Hiện trạng:** Đã làm rõ kiến trúc mã nguồn C++ (`NiagaraStatelessComputeManager.cpp`: có cấp phát `FNiagaraDataBuffer`, có `FComputeShaderUtils::Dispatch`), nhưng **chưa có số liệu benchmark GPU profile truy xuất được** (vì vậy tài liệu không đưa ra bất kỳ con số tỷ lệ phần trăm nào).
- **Phương án kiểm chứng:** Thiết lập test map độc lập trong Unreal Insights / RenderDoc đo đạc GPU pass `NiagaraStatelessGPUSimulation` đối đầu với `FNiagaraGPUInstanceDispatch`.

---

## 3. Khả Năng Đồng Bộ Của Niagara Data Channels (NDC) Trong Mô Môi Trường Dedicated Server
- **Câu hỏi:** Dữ liệu đẩy vào `UNiagaraDataChannelAsset` qua `WriteToNiagaraDataChannel` trên Server có tự động replicate sang các Client từ xa hay yêu cầu Client tự sinh hiệu ứng cục bộ?
- **Hiện trạng:** Trong các file header `NiagaraDataChannel_Global.h`, có các cờ Replication mode. Tuy nhiên trong bộ mẫu `NS_NDC_Footsteps`, logic chạy cục bộ hoàn toàn trên máy khách qua Animation Notify.
- **Phương án kiểm chứng:** Kiểm tra các hàm replication trong `NiagaraDataChannelHandler.cpp`.

---

## 4. [ĐÃ GIẢI ĐÁP] Ranh Giới Giữa LWC (Large World Coordinates) và Simulation Precision
- **Kết quả điều tra C++:**
  - `struct FNiagaraPosition : public FVector3f` (`Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraTypes.h:80`).
  - Trong simulation (CPU VectorVM và GPU Compute), `Position` được lưu dưới dạng **`FVector3f` (32-bit float vector)**, không phải `float64`.
  - Tọa độ thế giới ngoài GameThread là `FVector` (64-bit double). Khi vào Niagara, hệ thống chuyển sang tọa độ tương đối qua điểm neo `Anchor`:
    $$\text{Position}_{\text{sim}} = \text{FVector3f}(\text{Position}_{\text{world}} - \text{Anchor}_{\text{system}})$$
  - Khi hệ thống di chuyển qua các LWC tile lớn, compute shader `FNiagaraLWCTileShiftPositionsCS` (`NiagaraLWCHelper.usf`) thực hiện phép cộng bù trừ `TileShift` trực tiếp vào `FloatBuffer`.

---

## 5. Trạng Thái Kết Nối Live MCP Session & Kế Hoạch Bóc Tách Đồ Thị
- **Hiện trạng:** Unreal Editor hiện đang đóng, máy chủ VFX Forge MCP báo `sessions: []`.
- **Hạn chế:** Toàn bộ 13 Native Modules và 3 Project Assets đang ở trạng thái `graph_unverified`. Các lệnh `inspect_niagara_system` và `inspect_niagara_script_graph` đang bị **BLOCKED** do chưa có active session.
- **Kế hoạch thực thi khi session mở:**
  1. Bắt đầu đúng **MỘT** module: `SolveForcesAndVelocity` (`/Niagara/Modules/Solvers/SolveForcesAndVelocity`).
  2. Xuất dữ liệu raw dump ra file: `Evidence/Raw/SolveForcesAndVelocity_RawDump.json`.
  3. Kiểm tra hiện tượng truncation, đếm tổng số node/pin/link.
  4. Đối chiếu từng công thức toán học, rào chắn zero-mass, reset biến `PhysicsForce`/`PhysicsAcceleration`, và trật tự giải tích với đồ thị thực tế trước khi chuyển module sang trạng thái `inspected` hoặc `explained`.
