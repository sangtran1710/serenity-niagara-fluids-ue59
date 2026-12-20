# Tổng Quan Hệ Thống Renderer trong Niagara UE 5.8 (Renderers Overview)

## 1. Cơ Chế Hoạt Động của Niagara Renderers

Trong Unreal Engine, một Emitter có thể chạy mô phỏng vật lý mà không vẽ gì cả (ví dụ Emitter chỉ sinh Event hoặc tính toán dữ liệu), hoặc gắn một hay nhiều Renderer cùng lúc để hiển thị hạt ra màn hình.

- **Kế thừa C++ Cốt lõi:**
  Mọi Renderer trong Niagara đều kế thừa từ lớp trừu tượng `UNiagaraRendererProperties` (được định nghĩa trong `NiagaraRendererProperties.h`).
- **Giao Tiếp Render Scene Proxy:**
  Ở mỗi frame, sau khi Particle Update hoàn thành trên CPU hoặc GPU, đối tượng `FNiagaraRenderer` tương ứng sẽ:
  1. Trích xuất các mảng thuộc tính SoA cần thiết (`Position`, `Color`, `Size`, `Rotation`).
  2. Tạo hoặc cập nhật `FNiagaraSceneProxy` trên Render Thread.
  3. Đẩy lệnh vẽ (Draw Call) vào đường ống Rasterizer của Unreal Engine.

---

## 2. Bảng Phân Loại 8 Loại Renderer Bản Địa trong UE 5.8

| Tên Renderer | Lớp C++ Định Nghĩa | Hỗ Trợ CPUSim | Hỗ Trợ GPUSim | Dạng Hình Học Xuất Ra |
|---|---|---|---|---|
| **Sprite Renderer** | `UNiagaraSpriteRendererProperties` | Có | Có | Quad 2D quay mặt về camera (2 tam giác / 4 đỉnh). |
| **Ribbon Renderer** | `UNiagaraRibbonRendererProperties` | Có | Có | Dải ruy-băng đa giác liên tục kết nối chuỗi các hạt. |
| **Mesh Renderer** | `UNiagaraMeshRendererProperties` | Có | Có | Instanced Static Mesh 3D hoàn chỉnh. |
| **Light Renderer** | `UNiagaraLightRendererProperties` | Có | Có | Nguồn sáng Point Light áp trực tiếp lên Deferred Shading G-Buffer. |
| **Component Renderer** | `UNiagaraComponentRendererProperties`| **Chỉ CPU** | **Không** | Sinh ra một `UActorComponent` thực trên Game Thread. |
| **Decal Renderer** | `UNiagaraDecalRendererProperties` | Có | Có | Khối hộp chiếu Decal (Decal Projection Box) lên bề mặt level. |
| **Geometry Cache Renderer** | `UNiagaraGeometryCacheRendererProperties` | Có | Có | Chuỗi diễn hoạt biến dạng đa giác Alembic Cache. |
| **Volume Renderer** | `UNiagaraVolumeRendererProperties` | Không | **Chỉ GPU** | Khối thể tích 3D tích hợp trực tiếp vào Heterogeneous Volume Pass. |

---

## 3. Quản Lý Thứ Tự Vẽ và Lỗi Sorting (Sorting & Blending Contract)

Khi vẽ hạt bán trong suốt (Translucent Particles), lỗi phổ biến nhất là **Sorting Bug** (hạt ở xa vẽ đè lên hạt ở gần, hoặc các hạt chớp giật qua lại khi camera xoay):

- **Sort Mode trong Renderer Properties:**
  1. **`Sort Mode = View Distance` (Theo khoảng cách):**
     - Sắp xếp hạt từ xa nhất đến gần nhất trước khi vẽ.
     - *Chi phí:* Tốn thời gian CPU Render Thread (với CPUSim) hoặc tốn pass Bitonic Sort trên GPU (với GPUSim).
  2. **`Sort Mode = Custom Ascending / Descending`:**
     - Sắp xếp theo một biến tùy chỉnh (ví dụ `Particles.NormalizedAge` để hạt mới luôn đè lên hạt cũ).
  3. **`Sort Mode = None` (Không sắp xếp):**
     - Vẽ hạt theo đúng thứ tự chỉ số trong bộ nhớ (Index Order).
     - **Khuyên dùng tối đa cho vật liệu Additive:** Với vật liệu phát quang cộng dồn màu ($A + B = B + A$), phép cộng giao hoán không phụ thuộc thứ tự trước sau! Đặt `Sort Mode = None` giúp tiết kiệm $100\%$ chi phí sorting.
- **Giải Pháp Triệt Tiêu Sorting:**
  Chuyển đổi vật liệu từ `Translucent` sang **`Masked` kết hợp `Dithered Temporal AA`** để đưa hạt vào Early-Z Opaque Pass.
