# Bóc Tách Chi Tiết Light và Component Renderer (Light & Component Renderers)

Tài liệu này phân tích chi tiết hai Renderer nâng cao mang tính năng tích hợp trực tiếp vào hệ thống chiếu sáng và vòng đời UActorComponent của Unreal Engine.

---

## 1. `Light Renderer` (`UNiagaraLightRendererProperties`)

### A. Cơ Chế Kết Xuất Deferred Tiled Lighting
- Thay vì cấp phát các thực thể đèn rời rạc trên CPU, `Light Renderer` giao tiếp trực tiếp với đường ống chiếu sáng hoãn lại (Deferred Lighting) của Unreal Engine.
- Tại bước kết xuất ánh sáng, GPU gom các hạt mang Light Renderer thành một danh sách nguồn sáng Point Light dạng dữ liệu thô (Light Buffer) và thực hiện tính toán hắt sáng lên G-Buffer một cách tập trung.

### B. Các Thuộc Tính Cốt Lõi Được Liên Kết
- **`Radius Binding`:** Liên kết với bán kính tỏa sáng của đèn (cm). Thường map vào `Particles.SpriteSize.x` hoặc một float riêng biệt `Particles.LightRadius`.
- **`Color Binding`:** Liên kết với màu sắc và cường độ sáng. Hỗ trợ giá trị HDR cao (ví dụ Color nhân hệ số $10.0$ để tạo chớp sáng bừng).
- **`Specular Scale`:** Điều chỉnh độ phản chiếu bóng loáng trên các bề mặt xung quanh (giảm về $0.2 - 0.5$ để tránh các đốm trắng chói mắt trên kim loại).

### C. Giới Hạn Cốt Lõi và Cảnh Báo Sống Còn
- **Tuyệt đối KHÔNG hỗ trợ Đổ bóng động (No Dynamic Shadows):** Hạt có Light Renderer không thể tự sinh Shadow Map vì việc tính toán đổ bóng cho hàng chục ngọn lửa sẽ làm GPU cạn kiệt bộ nhớ ngay lập tức.
- **Giới hạn số lượng:** Nên kiểm soát số lượng hạt phát sáng dưới $50 - 100$ hạt trong cùng một khung hình.

---

## 2. `Component Renderer` (`UNiagaraComponentRendererProperties`)

### A. Bản Chất: Giao Cắt Giữa Niagara và Game Thread
Khác với tất cả các Renderer khác chỉ đẩy dữ liệu cho GPU vẽ, `Component Renderer` là công cụ duy nhất cho phép hạt Niagara sinh ra (spawn) và quản lý vòng đời của một **`UActorComponent`** thật sự trên CPU Game Thread.

### B. Các Loại Component Thường Dùng Trong Production
Trong bảng Details của Component Renderer, artist có thể chọn bất kỳ class nào kế thừa từ `USceneComponent`:
1. **`PostProcessComponent`:**
   - Mở ra toàn bộ bảng cài đặt `PostProcessVolume` (Bloom, Exposure, Chromatic Aberration, Color Grading).
   - Cho phép đóng gói hiệu ứng hậu kỳ quang sai bám theo vị trí vụ nổ mà không cần tạo thêm Blueprint Actor ngoài level.
2. **`CameraShakeSourceComponent`:**
   - Kích hoạt rung lắc màn hình vật lý cho người chơi khi đứng gần tâm vụ nổ hoặc cú dộng đất.
3. **`AudioComponent`:**
   - Phát âm thanh 3D spatialized bám sát từng hạt pháo hoa bay lượn.
4. **`DecalComponent`:**
   - Gắn decal bám dính vào địa hình khi hạt va chạm.

### C. Quy Tắc Sinh Tử và Kỷ Luật Pooling (UE 5.7+ Contract)
Như chính dòng cảnh báo màu vàng của Epic Games trong `NS_Explosion`:
> *"With great power comes great responsibility. The component renderer is still a very experimental feature that offers great flexibility, but is not optimized for performance or safety."*

1. **Chỉ Chạy Trên CPUSim:** Bắt buộc đặt `Sim Target = CPUSim`.
2. **Khóa Cứng Số Lượng = 1:** Bắt buộc đặt `Component Count Limit = 1` và `Spawn Burst Instantaneous = 1`. Tuyệt đối không đưa vào emitter nhiều hạt!
3. **Chống Rò Rỉ Bằng `Enabled Binding`:**
   - Bắt buộc bind biến `PARTICLES.ComponentsEnabled` vào cờ bật/tắt của Component.
   - Khi hạt hết thời gian sống, Niagara sẽ tự động tắt component và đưa nó về **Component Pool** để tái sử dụng, triệt tiêu hoàn toàn lỗi rò rỉ bộ nhớ hoặc kẹt hiệu ứng hậu kỳ ám màu scene vĩnh viễn.
