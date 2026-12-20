# Bóc Tách Chi Tiết Mesh và Geometry Cache Renderer (Mesh & Geometry Cache Renderers)

Tài liệu này phân tích chi tiết hai Renderer hình học 3D trong Niagara UE 5.8: từ các khối lưới tĩnh nhân bản hàng loạt đến các chuỗi biến dạng polygon phức tạp.

---

## 1. `Mesh Renderer` (`UNiagaraMeshRendererProperties`)

### A. Bản Chất Kỹ Thuật và Cơ Chế Instancing
- Thay vì vẽ mặt phẳng 2D, mỗi hạt particle đóng vai trò là một thể hiện (Instance) của một **Static Mesh 3D**.
- **GPU Instancing Siêu Tốc:** Toàn bộ dữ liệu vị trí, góc xoay (Quaternion), kích thước (Scale 3 trục) và màu sắc của hàng ngàn hạt được gom vào một `Instance Data Buffer`. GPU chỉ tốn đúng **1 Draw Call duy nhất** để vẽ toàn bộ các hạt mesh đó ra màn hình.

### B. Các Thuộc Tính Cốt Lõi Được Liên Kết

| Thuộc Tính Niagara | Kiểu Dữ Liệu | Tác Động Lên Static Mesh |
|---|---|---|
| `Particles.Position` | `Position` | Tọa độ gốc Pivot của Mesh trong thế giới. |
| `Particles.MeshOrientation`| `Quat` (Quaternion) | Hướng xoay 3D chính xác, không bị lỗi Gimbal Lock. |
| `Particles.Scale` | `Vector` (float3) | Co giãn độc lập theo 3 trục $X, Y, Z$. |
| `Particles.Color` | `LinearColor` | Truyền vào kênh `Vertex Color` của Material. |
| `Particles.NormalizedAge` | `Float` | Dùng để chọn LOD hoặc điều khiển hoạt ảnh SubUV 3D. |

### C. Kỹ Thuật SubUV Trên Mesh Renderer
- Mesh Renderer hỗ trợ tính năng **Mesh SubUV** độc đáo: Sử dụng một bộ atlas texture và biến đổi tọa độ texture trên các mặt của Static Mesh đồng bộ theo thời gian.
- **Lưu ý kỹ thuật:** Khác với Sprite Renderer tự động cắt frame UV, Mesh Renderer yêu cầu Material phải sử dụng node **`Particle SubUV Properties`** để lấy `TextureCoordinate0`, `TextureCoordinate1` và hệ số `Blend` rồi lerp giữa 2 frame liên tiếp.

---

## 2. `Geometry Cache Renderer` (`UNiagaraGeometryCacheRendererProperties`)

### A. Bản Chất Kỹ Thuật
- Cho phép hạt particle phát lại một đoạn mô phỏng biến dạng hình học đa giác phức tạp (Alembic File / Geometry Cache) được xuất từ các phần mềm mô phỏng điện ảnh (Houdini Pyro/Vellum/RBD, Maya, Blender).
- Khác với Static Mesh chỉ biến đổi vị trí tịnh tiến và xoay góc cứng nhắc, Geometry Cache cho phép từng đỉnh vertex của hạt co giãn, uốn lượn hoặc vỡ vụn theo từng frame.

### B. So Sánh Toàn Diện: Geometry Cache Renderer vs Vertex Animation Textures (VAT)

Trong sản xuất game thực tế, Technical Artist luôn phải cân nhắc giữa hai giải pháp này:

| Tiêu Chí So Sánh | Geometry Cache Renderer | Vertex Animation Textures (VAT) |
|---|---|---|
| **Định dạng dữ liệu** | File `.abc` (Alembic) import dạng Geometry Cache | Texture 2D chứa vị trí/pháp tuyến + Static Mesh |
| **Đường ống Shader** | Render qua `Geometry Cache Scene Proxy` | `Mesh Renderer` thông thường chạy World Position Offset |
| **Biến đổi Topology** | **Hỗ trợ** (Số lượng đỉnh có thể thay đổi per-frame) | **Không hỗ trợ** (Bắt buộc số đỉnh cố định) |
| **Băng thông & Bộ nhớ** | Rất nặng (Streaming lượng lớn dữ liệu cache mỗi frame) | Cực nhẹ (Chỉ tốn $1 - 2$ texture 2D nén) |
| **Quy mô số lượng hạt** | Giới hạn nhỏ ($< 20 - 50$ hạt hero) | Không giới hạn ($10,000+$ hạt bay mượt mà) |
| **Khuyên dùng** | Cinematic, Cutscene, quái vật khổng lồ nứt vỡ | Hiệu ứng gameplay, phép thuật in-game, đạn pháo |
