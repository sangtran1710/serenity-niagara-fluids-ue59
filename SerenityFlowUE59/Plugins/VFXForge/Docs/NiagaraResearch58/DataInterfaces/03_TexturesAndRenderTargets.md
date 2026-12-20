# Bóc Tách Chi Tiết Data Interface Texture và Render Target (Textures & Render Targets)

Tài liệu này phân tích chi tiết các cơ chế đọc và ghi dữ liệu texture 2D và thể tích 3D trong Niagara UE 5.8.

---

## 1. `Texture 2D Data Interface` (`UNiagaraDataInterfaceTexture`)

### A. Chức Năng
Cho phép đọc giá trị màu sắc RGBA tại một tọa độ UV cụ thể từ một texture 2D tĩnh hoặc dynamic texture.

### B. Ứng Dụng Thực Tế
- **Mặt Bằng Chiếu Sáng (Lightmask / Heightmap Spawning):** Hạt chỉ sinh ra tại những vùng màu trắng trên texture mặt bằng và không sinh tại vùng màu đen.
- **Tái Tạo Hình Ảnh Bằng Hạt (Image-to-Particles):** Sinh hạt theo lưới $512 \times 512$, mỗi hạt lấy màu tương ứng của pixel trên ảnh để tạo thành bức tranh hạt 3D tan biến.

---

## 2. `Render Target 2D Data Interface` (`UNiagaraDataInterfaceRenderTarget2D`)

### A. Bản Chất Kỹ Thuật (Quyền Ghi Trên GPU)
- Khác với `Texture 2D` chỉ đọc (Read-Only), `RenderTarget2D` cung cấp khả năng **Ghi dữ liệu trực tiếp từ GPU Compute Shader** (`UAV - Unordered Access View`).
- Cho phép hàng ngàn hạt đồng thời ghi nhận tác động của mình lên một bộ đệm texture 2D.

### B. Kiến Trúc Tương Tác Bùn Tuyết (Interactive Deformation Pipeline)
1. **Emitter chạy trên GPUComputeSim:**
   - Khi hạt chân nhân vật chạm đất, hàm `SetRenderTargetValue` ghi một vết chấm tròn màu trắng bán kính $R$ vào Render Target tại tọa độ UV tiếp xúc.
2. **Simulation Stage làm mờ (Decay Pass):**
   - Một GPU Simulation Stage lặp lại mỗi frame nhân giá trị Render Target với hệ số $0.98$ để vết lún mờ dần và phẳng lại sau vài giây.
3. **Landscape Material đọc kết quả:**
   - Texture Parameter nhận Render Target này và dịch chuyển đỉnh địa hình xuống dưới bằng World Position Offset.

---

## 3. `Sparse Volume Texture Data Interface` (`UNiagaraDataInterfaceSparseVolumeTexture`)

### A. Bản Chất Thể Tích Lưới Thưa (3D Sparse Voxel Grid)
- Cung cấp giao diện đọc trực tiếp cấu trúc voxel 3D từ asset `USparseVolumeTexture` (SVT).
- Cho phép hạt truy vấn mật độ khói (`Density`), nhiệt độ lửa (`Temperature`) và trường vận tốc (`Velocity`) tại bất kỳ tọa độ $(X, Y, Z)$ nào trong không gian 3D.

### B. Ứng Dụng Hướng Dẫn Chuyển Động (Advection Driving)
- Bằng cách đọc vector `Velocity` từ file mô phỏng VDB của đám cháy, các hạt tàn tro và tia lửa (Sparks) trong Niagara sẽ tự động bị cuốn xoáy chính xác theo luồng khí nóng bốc lên của ngọn lửa mà không cần tự tính toán lại phương trình chất lưu phức tạp.
