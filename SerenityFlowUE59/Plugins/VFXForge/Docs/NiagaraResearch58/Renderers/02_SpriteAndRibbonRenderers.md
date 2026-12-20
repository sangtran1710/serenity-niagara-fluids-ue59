# Bóc Tách Chi Tiết Sprite và Ribbon Renderer (Sprite & Ribbon Renderers)

Tài liệu này phân tích chi tiết hai Renderer cơ bản và phổ biến nhất trong sản xuất VFX thời gian thực.

---

## 1. `Sprite Renderer` (`UNiagaraSpriteRendererProperties`)

### A. Bản Chất Hình Học và Cơ Chế Render
- Mỗi hạt particle được đại diện bởi một tứ giác phẳng (Quad gồm 2 tam giác, 4 đỉnh).
- Trên GPU, Sprite Renderer không lưu trữ 4 đỉnh rời rạc cho mỗi hạt trong VRAM. Thay vào đó, nó sử dụng **Hardware Instancing**: Một Quad đơn vị duy nhất được lưu trong Vertex Buffer, và Vertex Shader sẽ mở rộng quad này dựa trên `Particles.Position`, `Particles.SpriteSize` và `Particles.SpriteRotation`.

### B. Các Chế Độ Quay Mặt (Facing & Alignment)

| Chế Độ Facing | Hành Vi Quang Học | Ứng Dụng Thực Tế |
|---|---|---|
| **`Face Camera`** | Mặt Quad luôn quay vuông góc với mặt phẳng màn hình camera. | Khói, lửa, bụi, ma pháp thông thường. |
| **`Face Camera Distance Blend`** | Chuyển dần góc quay khi hạt tiến sát gần camera để tránh cắt xuyên mặt phẳng gần (Near Clip Plane). | Hiệu ứng mưa hoặc tro bụi bay sát mắt người chơi. |
| **`Custom Facing Vector`** | Quay mặt theo một vector hướng cố định (ví dụ luôn nằm ngửa mặt lên trời `(0, 0, 1)`). | Vòng tròn ma pháp dưới đất, sóng chấn động phẳng. |
| **`Velocity Aligned`** | Kéo giãn trục dọc của Quad bám theo hướng di chuyển của hạt. | Tia lửa hàn, giọt máu bắn, vệt laser. |

### C. Tối Ưu Hóa Bằng `Particle Cutout` (Chống Overdraw)
- Diện tích vùng trong suốt (Alpha = 0) ở 4 góc của Quad hình chữ nhật khi xếp chồng nhiều lớp hạt bán trong suốt sẽ làm gia tăng số lần thực thi Pixel Shader trên cùng một pixel màn hình (Translucent Overdraw).
- **Giải Pháp Bounding Cutout:**
  - Trong Sprite Renderer, kích hoạt **`Bounding Geometry`** (chế độ đa giác bao quanh viền alpha, ví dụ `8-Vertex Hull`).
  - Đa giác hình học được sinh ra sẽ ôm sát lấy đường viền alpha của texture thay vì bao trùm toàn bộ hình chữ nhật 4 góc, giúp loại bỏ phần lớn diện tích rasterization của các pixel hoàn toàn trong suốt.

---

## 2. `Ribbon Renderer` (`UNiagaraRibbonRendererProperties`)

### A. Bản Chất Hình Học
Khác với Sprite là các Quad rời rạc, Ribbon Renderer liên kết một chuỗi các hạt liên tiếp nhau thành một **dải đa giác liên tục dạng dải băng uốn lượn (Continuous Mesh Strip)**.

### B. Yêu Cầu Dữ Liệu Sống Còn: `RibbonID` và Thứ Tự Hạt
- Để Ribbon không bị nối chéo hỗn loạn giữa các hạt khác nhau trong cùng một Emitter, bắt buộc phải có thuộc tính:
  - **`Particles.RibbonID` (FNiagaraID):** Định danh duy nhất cho từng sợi dải băng. Mọi hạt có cùng `RibbonID` sẽ được nối với nhau thành một sợi duy nhất.
  - **`Particles.RibbonLinkOrder` (Float):** Thứ tự liên kết hạt từ đầu dải đến đuôi dải (thường map vào `Particles.NormalizedAge` hoặc một biến đếm tăng dần).

### C. Phân Bố Tọa Độ Texture UV (UV Generation Modes)
Ribbon Renderer hỗ trợ 3 chế độ trải UV dọc theo chiều dài dải băng:
1. **`Normalized Age` (0.0 ở đầu dải $\to$ 1.0 ở đuôi dải):** Texture kéo giãn đều trên toàn bộ dải băng bất kể dải dài hay ngắn.
2. **`Distance Based` (Dựa trên chiều dài thực tế tính bằng cm):**
   - Đặt `UV Tiling = 500 cm`. Cứ mỗi $5m$ chiều dài dải băng, texture sẽ lặp lại đúng 1 lần.
   - Khi kiếm chém nhanh dải băng dài ra, texture tự động lặp thêm mà không bị méo mó tỉ lệ (Texture Stretching).
3. **`Tessellation Step` (Độ Mịn Đa Giác):**
   - Cho phép nội suy đường cong Hermite Spline giữa các hạt. Dù chỉ có 5 hạt trong simulation, Ribbon Renderer vẫn có thể sinh thêm các đỉnh trung gian để tạo ra dải kiếm chém cong tròn mượt mà không bị gấp khúc thô kệch.
