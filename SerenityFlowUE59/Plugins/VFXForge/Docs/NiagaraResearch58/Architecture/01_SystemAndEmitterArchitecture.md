# Kiến Trúc System và Emitter trong Niagara UE 5.8 (System & Emitter Architecture)

## 1. Mối Quan Hệ Sở Hữu và Cấu Trúc Handle (Ownership & Handles)

Trong Unreal Engine 5.8, cấu trúc Niagara được tổ chức theo mô hình cây sở hữu nghiêm ngặt:

```
[UNiagaraSystem Asset]
   ├── System Spawn Script (Chạy 1 lần khi kích hoạt System)
   ├── System Update Script (Chạy mỗi tick cấp độ System)
   ├── User Parameters (Biến phơi bày cho Level Designer / Blueprint)
   └── Emitter Handles Array (Danh sách các Emitter thành phần)
         ├── Emitter Handle 01 (Instance: NE_Core)
         ├── Emitter Handle 02 (Instance: NE_Debris)
         └── Emitter Handle 03 (Instance: NE_PostProcess)
```

- **UNiagaraSystem:** Là asset vùng chứa cao nhất (Container Asset). System quản lý vòng đời chung, cấp phát tài nguyên đồ họa (Render Scene Proxy), quản lý biến `User.` và điều phối giao tiếp giữa các Emitter.
- **Emitter Handle (`FNiagaraEmitterHandle`):** Một System không chứa trực tiếp dữ liệu Emitter thô mà giữ một mảng các `Emitter Handles`. Mỗi handle gán một định danh duy nhất (`HandleId` kiểu GUID), tên hiển thị (`Name`), cờ bật/tắt (`bEnabled`), và một con trỏ tham chiếu đến `UNiagaraEmitter`.
- **Emitter Instance vs Source Emitter:**
  - **Source Emitter:** Asset `UNiagaraEmitter` độc lập nằm trong Content Browser đóng vai trò là "khuôn mẫu" (Template).
  - **Emitter Instance:** Khi đưa Emitter vào System, một bản sao instance được tạo ra. Instance có thể kế thừa (Parent Inheritance) hoặc ngắt kết nối (Standalone) để tự do ghi đè thông số mà không làm hỏng source asset gốc.

---

## 2. Kế Thừa Emitter và Phiên Bản Hóa (Inheritance & Versioning)

- **Cơ chế Kế thừa (Emitter Parent-Child):**
  - Khi một Emitter trong System kế thừa từ Emitter gốc ngoài Content Browser, mọi module bị khóa sẽ nhận cập nhật tự động khi Emitter gốc thay đổi.
  - Các module có biểu tượng móc xích màu cam biểu thị giá trị đã bị override cục bộ trong System.
- **Hệ thống Phiên bản (Asset Versioning):**
  - Trong UE 5.8, các module và emitter hỗ trợ versioning chính thức (ví dụ: `InitializeParticle V2`, `ShapeLocation V2`, `CurlNoiseForce V2`).
  - Khi Epic Games nâng cấp thuật toán, module cũ không bị ghi đè gây gãy effect cũ của project, mà sinh ra một phiên bản V2/V3 mới kèm script chuyển đổi (Upgrade Python Script).

---

## 3. Trật Tự Thực Thi (Execution Order)

Trong một frame tick của Unreal Engine, trật tự thực thi diễn ra theo đúng thứ tự logic từ ngoài vào trong:

1. **`System Spawn Script`:** Khởi tạo các thông số toàn cục của System (chỉ chạy ở frame đầu tiên khi System kích hoạt).
2. **`System Update Script`:** Cập nhật các biến toàn cục phụ thuộc thời gian (`System.Age`, `System.CurrentExecutionTime`).
3. **`Emitter Spawn Script`:** Khởi tạo từng Emitter (chạy khi Emitter được reset hoặc loop lại).
4. **`Emitter Update Script`:** Tính toán số lượng hạt cần sinh trong frame (`SpawnBurstInstantaneous`, `SpawnRate`), cập nhật trạng thái Emitter.
5. **`Particle Spawn Script`:** Khởi tạo dữ liệu cho các hạt MỚI sinh trong frame (Vị trí ban đầu, Vận tốc, Kích thước, Màu sắc).
6. **`Particle Update Script`:** Cập nhật vị trí, vận tốc, lực cản và trạng thái sống cho TOÀN BỘ các hạt đang còn sống.
7. **`Simulation Stages (Nếu có)`:** Chạy các pass tính toán lặp bổ sung trên GPU (Grid 2D/3D hoặc lặp dữ liệu hạt).
8. **`Renderers`:** Đọc buffer kết quả sau Particle Update và gửi lệnh vẽ sang Render Thread / GPU Rasterizer.

---

## 4. Khác Biệt Sống Còn: CPUSim vs GPUComputeSim

Việc lựa chọn `Sim Target` trong Emitter Properties là quyết định kiến trúc quan trọng nhất của VFX Artist:

| Tiêu Chí | `CPUSim` (CPU Simulation) | `GPUComputeSim` (GPU Compute Simulation) |
|---|---|---|
| **Bộ xử lý thực thi** | CPU Game Thread (thông qua Niagara VM Bytecode) | GPU Compute Shader (DX12 SM6 / Vulkan Compute) |
| **Số lượng hạt tối đa** | Nhỏ ($1 - 2,000$ hạt). Vượt quá sẽ làm tụt FPS CPU. | Cực lớn ($10,000 - 1,000,000+$ hạt) mượt mà. |
| **Component Renderer** | **Hỗ trợ 100%** (Spawn `PostProcessComponent`, `CameraShake`). | **Tuyệt đối cấm** (GPU không thể cấp phát UObject CPU). |
| **Truy cập Gameplay** | Tương tác trực tiếp với Blueprint, Event Triggers, C++. | Tách biệt khỏi Game Thread, chỉ giao tiếp qua Buffer/NDC. |
| **Tính toán Bounds** | Có thể tính Bounds động chính xác theo từng hạt. | **Bắt buộc dùng Fixed Bounds** để tránh camera culling. |
| **Chi phí bộ nhớ** | RAM hệ thống (System Memory). | VRAM card đồ họa (GPU Structured Buffers). |

---

## 5. Hệ Tọa Độ: Local Space vs World Space vs Simulation Space

Trong Niagara, việc quản lý không gian tính toán quyết định tính ổn định của hiệu ứng khi đối tượng di chuyển:

1. **`bLocalSpace = true` (Local Space):**
   - Tọa độ gốc $(0,0,0)$ luôn nằm tại tâm của NiagaraComponent / Actor.
   - Khi nhân vật xoay người hoặc xe chạy với tốc độ cao, toàn bộ các hạt và lực xoáy chuyển động theo xe mà không bị dạt về phía sau.
   - Thích hợp cho: Lõi năng lượng từ tính (`NS_MagneticCore`), hiệu ứng vầng hào quang bám quanh người, khiên chắn năng lượng.
2. **`bLocalSpace = false` (World Space):**
   - Tọa độ của hạt là tọa độ thế giới thực.
   - Khi xe chạy, khói xả từ ống bô sẽ bị bỏ lại phía sau tạo thành vệt dài trong không gian thế giới.
   - Thích hợp cho: Vệt khói tên lửa (Missile Trail), tia lửa nảy trên mặt đất, bụi bước chân.
3. **`Simulation Space` Transformation:**
   - Khi tính toán toán học (ví dụ Vector Dot Product hoặc phép xoay elip), **luôn thực hiện trong Local Space** để tránh phụ thuộc vào vị trí level, sau đó mới transform sang World Space ở bước cuối nếu cần.

---

## 6. Vòng Đời, Spawning và Tính Tất Định (Lifecycles & Determinism)

- **Vòng đời Hạt (`Particle.Age` vs `Particle.Lifetime`):**
  - Hạt sinh ra có `Age = 0.0`. Mỗi frame, `Age += DeltaTime`.
  - Thuộc tính chuẩn hóa quan trọng nhất:
    $$\text{NormalizedAge} = \frac{\text{Age}}{\text{Lifetime}} \quad (0.0 \to 1.0)$$
  - Khi $\text{Age} \ge \text{Lifetime}$, cờ `Particles.Alive = false` được kích hoạt và hạt bị tiêu hủy (recycled).
- **Tính Tất định (Determinism):**
  - Mặc định `Determinism = false`, Niagara dùng bộ sinh số ngẫu nhiên thời gian thực (Fast Random) tối ưu hiệu năng.
  - Khi bật `Determinism = true` và cấp `Random Seed` cố định, mỗi lần effect kích hoạt sẽ sinh ra các hạt ở vị trí và chuyển động giống hệt nhau 100%. Bắt buộc dùng cho Cinematic, Movie Render Queue (MRQ) và các replay gameplay.

---

## 7. Quản Lý Bounds và Scalability

- **Nguy cơ Culling trên GPU Emitter:**
  - GPU Emitter không đọc ngược vị trí hạt về CPU để tính kích thước hộp bao (Bounding Box) vì chi phí GPU-to-CPU readback rất đắt.
  - Do đó, nếu để `Calculate Bounds Mode = Dynamic`, Camera của người chơi chỉ cần nhìn lệch khỏi tâm Actor một chút là toàn bộ hàng chục ngàn hạt GPU sẽ bị biến mất đột ngột (Culling Pop).
  - **Quy tắc sống còn:** Mọi GPU Emitter **bắt buộc phải đặt `Calculate Bounds Mode = Fixed`** và nhập kích thước hộp bao đủ rộng bao trọn biên độ bay xa nhất của hạt (ví dụ $\text{Min} = -500, \text{Max} = 500$).
- **Gắn kết với Effect Types:**
  - Toàn bộ System nên được gán một `EffectType` chung để quản lý Scalability tập trung: tự động giảm số lượng hạt khi camera ở xa, hoặc culling hoàn toàn các layer chi tiết nhỏ trên các dòng máy cấu hình yếu.
