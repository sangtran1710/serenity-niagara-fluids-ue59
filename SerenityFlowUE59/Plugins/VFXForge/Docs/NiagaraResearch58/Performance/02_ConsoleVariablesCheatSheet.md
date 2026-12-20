# Sổ Tay Tra Cứu Biến Dòng Lệnh CVar Cho Niagara (Console Variables Cheat Sheet)

> **Phiên bản engine đối chiếu:** Unreal Engine `5.8.3`  
> **Source code đối chiếu:**  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Private/Niagara.cpp`  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraComponent.cpp`  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraDebugHud.cpp`  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraComponentPool.cpp`  

---

## 1. Giới Thiệu

Trong môi trường sản xuất game (Production), các biến dòng lệnh Console Variables (CVars) là công cụ cứu nguy tối thượng của Technical Artist để:
1. **Cô lập nguyên nhân gây sụt giảm khung hình:** Tắt tạm thời từng phân hệ (GPU Sim, CPU VM, Collision, Rendering) để xác định điểm nghẽn.
2. **Khắc phục sự cố khẩn cấp trên live build:** Cấm các hiệu ứng đang bị lỗi crash mà không cần đóng gói lại toàn bộ game (`SetSystemDenyList`).
3. **Giám sát thời gian thực:** Đọc trực tiếp số lượng hạt, bộ nhớ VRAM, thời gian GameThread/RenderThread/GPU.

---

## 2. Bảng Lệnh Thống Kê & Hiệu Năng (Statistics & Profiling)

| Lệnh Console | Ý nghĩa & Mục đích sử dụng | Giá trị đọc quan trọng |
| :--- | :--- | :--- |
| `stat Niagara` | Bảng thống kê chi tiết nhất về Niagara trên màn hình. | - **GameThread Time (ms):** Thời gian CPU tính toán.<br>- **RenderThread Time (ms):** Thời gian gửi lệnh vẽ.<br>- **Total Particles:** Tổng số lượng hạt đang sống.<br>- **Active Systems:** Số lượng instance đang chạy. |
| `stat NiagaraOverview` | Phiên bản tóm tắt gọn gàng, phù hợp khi quay clip gameplay hoặc test trên màn hình nhỏ. | Số lượng System, Emitter và thời gian thực thi trung bình. |
| `stat NiagaraAdvanced` | Thống kê nâng cao về quản lý bộ nhớ và bộ đệm. | - **VRAM Allocated:** Dung lượng bộ đệm hạt GPU.<br>- **VectorVM Executions:** Số lần gọi máy ảo CPU.<br>- **Data Interface Buffers:** Bộ nhớ cấp cho NDI. |
| `stat NiagaraGPU` | Giám sát riêng đường ống tính toán GPU Compute Shader. | - **Compute Shader Time (ms)**.<br>- **GPU Dispatch Count:** Số lượng Compute Pass trong frame.<br>- **Buffer Upload/Download Time**. |
| `stat GPU` | Thống kê chung của bộ dựng hình GPU (bao gồm cả Translucency). | Kiểm tra xem mục `Translucency` có vượt ngưỡng cho phép (> 2.0 ms) hay không. |

---

## 3. Bảng Lệnh Giao Diện Chẩn Đoán (Niagara Debug HUD)

| Lệnh Console | Tham số mẫu | Chức năng chi tiết |
| :--- | :--- | :--- |
| `NiagaraDebugHud` | *(Không tham số)* | Bật/tắt nhanh giao diện tổng quan Debug HUD. |
| `fx.Niagara.Debug.Hud` | `Enabled=1` | Kích hoạt toàn bộ hệ thống Debug HUD. |
| `fx.Niagara.Debug.Hud` | `OverviewEnabled=1 OverviewMode=1` | Hiển thị bảng tổng quan ở chế độ Scalability (`0=Tổng quan, 1=Scalability, 2=Hiệu năng`). |
| `fx.Niagara.Debug.Hud` | `FiltersEnabled=1 SystemFilter=Explosion` | Chỉ hiển thị các System có chứa tên "Explosion". |
| `fx.Niagara.Debug.Hud` | `DrawBoundsEnabled=1 DrawBoundsWireframe=1` | Vẽ khung dây Bounding Box trực quan cho mọi hiệu ứng trong scene. |
| `fx.Niagara.Debug.Hud` | `ValidationEnabled=1 ValidationLogErrors=1` | Bật bộ quét tự động bắt giá trị lỗi `NaN`, vô cực (`Inf`) hoặc chia cho 0. |
| `fx.Niagara.Debug.Hud` | `EnableGpuParticleReadback=1 ShowParticleVariables=1 ParticleVariables=Particles.Position,Particles.Velocity` | Đọc ngược dữ liệu hạt GPU về CPU và in giá trị vị trí, vận tốc lên màn hình. |
| `fx.Niagara.Debug.Hud` | `MaxParticlesToDisplay=32` | Giới hạn tối đa 32 hạt được vẽ text để tránh làm sụt khung hình khi debug. |

---

## 4. Bộ Lệnh Kiểm Soát Tính Năng & Cô Lập Điểm Nghẽn (Feature Toggles)

Dùng các lệnh này trong lúc game đang chạy để tắt/bật từng tính năng, quan sát FPS để biết chính xác bộ phận nào đang ngốn hiệu năng:

| Lệnh CVar | Mặc định | Chức năng kiểm tra | Cách sử dụng để chẩn đoán |
| :--- | :--- | :--- | :--- |
| `fx.NiagaraAllowComputeShaders` | `1` | Cho phép hoặc cấm toàn bộ GPU Compute Shaders của Niagara. | Đặt thành `0`. Nếu FPS tăng vọt $\to$ **GPU Compute Sim đang bị quá tải** (quá nhiều hạt GPU, Curl Noise nặng, hoặc quá nhiều bước Dispatch). |
| `fx.NiagaraAllowGPUParticles` | `1` | Cho phép hoặc cấm hạt GPU Sim. | Đặt thành `0` để ép engine bỏ qua hoàn toàn các Emitter GPU. |
| `fx.NiagaraComponentsEnabled` | `1` | Bật/tắt toàn bộ hoạt động của tất cả các `UNiagaraComponent`. | Đặt thành `0`. Nếu CPU GameThread giảm mạnh thời gian $\to$ **Điểm nghẽn nằm ở logic Niagara trên CPU**. |
| `fx.NiagaraGPUCulling` | `1` | Bật/tắt tính năng culling hạt trên GPU. | Đặt thành `0` để kiểm tra sự chênh lệch hiệu năng khi có và không có GPU Culling. |
| `fx.Niagara.Collision.CPUEnabled` | `1` | Bật/tắt tính năng tính va chạm vật lý hạt trên CPU. | Đặt thành `0`. Nếu CPU mượt hơn rõ rệt $\to$ **Module Collision Raycast CPU đang gọi quá nhiều đường line trace**. |
| `fx.Niagara.ParallelGDME` | `1` | Xử lý dữ liệu chuyển động (Motion Engine) song song trên đa luồng CPU. | Đặt thành `0` để tắt chạy song song khi cần gỡ lỗi xung đột đa luồng (Race Condition). |

---

## 5. Quản Lý Hồ Chứa Đối Tượng & Phát Hiện Rò Rỉ Bộ Nhớ (Component Pool & Leak Detector)

| Lệnh Console | Mặc định | Chức năng & Khuyến nghị cấu hình |
| :--- | :--- | :--- |
| `FX.NiagaraComponentPool.Enable` | `1` | Bật tính năng tái sử dụng (Pooling) Niagara Component. **Bắt buộc bật trong game phát hành**. |
| `FX.NiagaraComponentPool.KillUnusedTime` | `10.0` | Thời gian (giây) giữ lại một Component rảnh rỗi trong hồ chứa trước khi giải phóng bộ nhớ. Giảm xuống `5.0` trên thiết bị ít RAM. |
| `FX.NiagaraComponentPool.CleanTime` | `30.0` | Chu kỳ (giây) dọn dẹp các hồ chứa Component không còn sử dụng. |
| `FX.DumpNCPoolInfo` | *(Lệnh)* | In ra cửa sổ Output Log thống kê chi tiết toàn bộ các hồ chứa Component hiện tại (số lượng đang dùng, số lượng đang rảnh rỗi). |
| `fx.Niagara.LeakDetector.Enabled` | `0` | Bật bộ giám sát rò rỉ bộ nhớ Niagara. Cực kỳ hữu ích trong các đợt chạy Automation Test qua đêm. |
| `fx.Niagara.LeakDetector.GrowthCountThreshold` | `100` | Ngưỡng số lượng System tăng trưởng liên tục không giảm để kích hoạt cảnh báo rò rỉ. |
| `fx.Niagara.LeakDetector.ReportActiveLeaks` | `1` | Báo cáo danh sách các System đang bị rò rỉ ra màn hình hoặc log. |

---

## 6. Lệnh Khẩn Cấp & Danh Sách Cấm Khởi Chạy (Emergency Deny Lists)

Khi phát hiện một hiệu ứng bị lỗi nặng gây crash game hoặc làm sụt FPS về 1-2 FPS trên bản build đang trình diễn (Showcase/Demo):

```text
# Tiêu diệt toàn bộ các hiệu ứng Niagara hiện đang tồn tại trên bản đồ
fx.Niagara.Debug.KillSpawned

# Đưa một System cụ thể vào danh sách cấm (Không cho phép spawn nữa)
fx.Niagara.SetSystemDenyList NS_BrokenExplosion

# Đưa một Emitter cụ thể vào danh sách cấm (Chỉ chặn emitter gây lỗi trong System)
fx.Niagara.SetEmitterDenyList HeavySmokeEmitter

# Cấm tất cả các GPU Emitter có chứa từ khóa chỉ định
fx.Niagara.SetGpuEmitterDenyList *HighDensity*
```

---

## 7. Cấu Hình Biên Dịch & Khởi Tạo (Compilation & DDC)

| Lệnh CVar | Mặc định | Chức năng |
| :--- | :--- | :--- |
| `fx.Niagara.ForceWaitForCompilationOnActivate` | `0` | Khi đặt bằng `1`, engine sẽ ép đứng hình (block thread) chờ biên dịch shader xong rồi mới spawn hiệu ứng. **Hữu ích khi chụp hình/quay phim cinematic để không bị mất hạt ở frame đầu tiên**. |
| `fx.Niagara.CompileDumpTimings` | `0` | Đặt bằng `1` để in thời gian biên dịch của từng Script/Module ra Output Log nhằm tìm kiếm các Graph quá nặng. |
| `fx.Niagara.CompileValidateMode` | `1` | Chế độ kiểm tra tính hợp lệ khi biên dịch (`0=Tắt, 1=Cảnh báo, 2=Báo lỗi nghiêm trọng`). |

---

## 8. Liên Kết Kiến Thúc
- Tối ưu hóa khả năng mở rộng: [[01_PerformanceOptimizationAndScalability.md]]
- Công cụ chẩn đoán Debug HUD: [[02_DebuggerAndDiagnostics.md]]
- Quy trình biên dịch và Shader: [[03_CompilerAndRuntimeExecutionPipeline.md]]
