# Bóc Tách Chi Tiết Data Interface Lấy Mẫu Hình Học (Geometry Sampling Interfaces)

Tài liệu này phân tích chi tiết cơ chế lấy mẫu hình học từ **Skeletal Mesh** (nhân vật có xương) và **Static Mesh** (vật thể tĩnh) trong Niagara UE 5.8.

---

## 1. `Skeletal Mesh Data Interface` (`UNiagaraDataInterfaceSkeletalMesh`)

### A. Chức Năng Cốt Lõi
Cho phép hạt Niagara sinh ra hoặc bám dính trên các bộ phận của nhân vật hoạt ảnh (Skeletal Mesh), ví dụ: hiệu ứng người bốc cháy, kiếm phát sáng bám theo lưỡi kiếm, vết thương rỉ máu theo chuyển động của nhân vật.

### B. Các Chế Độ Lấy Mẫu (Sampling Modes)

| Chế Độ Lấy Mẫu | Vị Trí Hạt Sinh Ra | Chi Phí Tính Toán | Ứng Dụng Thực Tế |
|---|---|---|---|
| **`Bones / Sockets`** | Tọa độ chính xác của các khớp xương hoặc Socket chỉ định. | Rất nhẹ (Chỉ đọc Transform ma trận xương). | Quả cầu lửa tụ trên bàn tay nhân vật, mắt phát sáng. |
| **`Surface Triangles`** | Phân bố ngẫu nhiên trên toàn bộ diện tích bề mặt da/quần áo. | Trung bình (Lấy mẫu theo diện tích tam giác). | Toàn thân nhân vật bị đóng băng hoặc bốc cháy. |
| **`Vertices`** | Tọa độ các đỉnh đỉnh hình học của mesh. | Nhẹ $\to$ Trung bình. | Nhân vật tan biến thành các hạt nano theo đỉnh lưới. |

### C. Kỹ Thuật Đọc Vận Tốc Biến Dạng (Skinning Velocity)
- NDI Skeletal Mesh có thể xuất ra vận tốc tức thời tại điểm bề mặt:
  $$\vec{V}_{\text{surface}} = \frac{\text{Pos}_{\text{current\_frame}} - \text{Pos}_{\text{previous\_frame}}}{\Delta t}$$
- Bằng cách gán `Particles.Velocity = SurfaceVelocity`, khi nhân vật vung tay chém kiếm, các hạt tia lửa sẽ tự động văng ra theo lực quán tính của cánh tay một cách hoàn toàn tự nhiên!

### D. Yêu Cầu Cấu Hình Trên Asset Skeletal Mesh
- Để GPU Compute Sim có thể lấy mẫu bề mặt của Skeletal Mesh, trong asset Skeletal Mesh (Editor), bắt buộc phải tick chọn:
  **`Allow CPU Access = true`** (nếu chạy CPU) hoặc kích hoạt **`Skin Cache`** trong Project Settings (nếu chạy GPU Compute).

---

## 2. `Static Mesh Data Interface` (`UNiagaraDataInterfaceStaticMesh`)

### A. Chức Năng Cốt Lõi
Cho phép hạt Niagara tương tác với các mô hình 3D tĩnh. Hỗ trợ lấy mẫu vị trí bề mặt, màu đỉnh (Vertex Color), vector pháp tuyến (Normals), và tọa độ texture UV của mesh.

### B. Truy Vấn Trường Khoảng Cách Có Dấu (Mesh Distance Fields)
- Khi tính năng `Generate Mesh Distance Fields` được bật trong project, NDI Static Mesh cho phép hạt truy vấn:
  1. Khoảng cách ngắn nhất từ hạt tới bề mặt mesh gần nhất ($d$).
  2. Vector gradient hướng ra khỏi bề mặt ($\nabla d$).
- **Ứng dụng:** Hạt tự động "trườn" bám dọc theo thân vỏ máy bay hoặc tránh né không đâm xuyên vào chướng ngại vật phức tạp.
