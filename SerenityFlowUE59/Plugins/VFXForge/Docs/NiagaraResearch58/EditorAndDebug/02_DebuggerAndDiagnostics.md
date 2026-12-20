# Chẩn Đoán & Gỡ Lỗi Hệ Thống Niagara (Niagara Debugger & Diagnostics)

> **Phiên bản engine đối chiếu:** Unreal Engine `5.8.3`  
> **Source code đối chiếu:**  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraDebugHud.cpp`  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraDebuggerClient.cpp`  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraDebuggerCommon.h`  
> - `Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Private/Widgets/SNiagaraDebugger.cpp`  

---

## 1. Ý Nghĩa & Vai Trò Trong Quy Trình Sản Xuất

Trong các dự án game quy mô lớn, lỗi hiệu ứng hạt thường không hiển thị dưới dạng crash code rõ ràng mà biểu hiện qua các triệu chứng ngầm:
- **Hiện tượng visual bị rách/biến mất đột ngột:** Do Bounds tính sai bị Frustum Culling loại bỏ hoặc giá trị số học bị `NaN`/`Inf`.
- **Drop FPS không rõ nguyên nhân:** Do số lượng hạt GPU bùng nổ, CPU VM quá tải vòng lặp tick, hoặc rò rỉ bộ nhớ (leak instances).
- **Hành vi bất đồng bộ CPU-GPU:** Thuộc tính particle đọc trên GPU không khớp với logic GameThread.

Bộ công cụ chẩn đoán của Niagara trong UE 5.8 chia làm 3 lớp chính:
1. **Niagara Debug HUD (In-World Screen & World Overlays):** Hiển thị trực tiếp thông số simulation, bounding box, và giá trị từng biến particle ngay trong viewport game/editor mà không cần dừng simulation.
2. **Niagara Debugger Standalone Tab (`SNiagaraDebugger`):** Công cụ phân tích chi tiết instance hierarchy, capture buffer snapshot, so sánh trạng thái giữa các frame.
3. **Validation & Crash Prevention Pipeline:** Tự động bắt lỗi bộ nhớ, kiểm tra buffer CPU/GPU và cảnh báo trước khi dữ liệu độc hại (`NaN`) lan truyền vào Shader Core.

---

## 2. Niagara Debug HUD: Kiến Trúc & Cú Pháp Lệnh

Hệ thống Debug HUD trong UE 5.8 được quản lý bởi struct `FNiagaraDebugHUDSettingsData` và thực thi qua bộ lệnh console `fx.Niagara.Debug.Hud` hoặc lệnh tắt rút gọn `NiagaraDebugHud`.

### 2.1. Cú pháp kích hoạt cơ bản
```text
# Bật/tắt toàn bộ giao diện Debug HUD
fx.Niagara.Debug.Hud Enabled=1

# Lệnh rút gọn (Toggle nhanh chế độ Overview)
NiagaraDebugHud
```

### 2.2. Nhóm lệnh Overview & Lọc Dữ Liệu (Filtering)
Khi có hàng trăm Niagara System đang chạy trên scene, nếu không lọc dữ liệu thì HUD sẽ làm tràn màn hình. Các lệnh lọc sau đây giúp cô lập chính xác đối tượng:

| Lệnh Console | Kiểu dữ liệu | Chức năng chi tiết |
| :--- | :--- | :--- |
| `fx.Niagara.Debug.Hud OverviewEnabled=1` | Bool | Bật bảng thống kê tổng quan (Instance count, memory, sim time). |
| `fx.Niagara.Debug.Hud OverviewMode=0` | Enum | Chế độ hiển thị: `0 = Overview`, `1 = Scalability`, `2 = Performance`. |
| `fx.Niagara.Debug.Hud FiltersEnabled=1` | Bool | Bật hệ thống lọc theo từ khóa. |
| `fx.Niagara.Debug.Hud SystemFilter=NS_Explosion` | String | Chỉ hiển thị các System có tên chứa chuỗi chỉ định. |
| `fx.Niagara.Debug.Hud EmitterFilter=Debris` | String | Lọc theo tên Emitter cụ thể trong System. |
| `fx.Niagara.Debug.Hud ActorFilter=BP_Player` | String | Lọc theo Actor sở hữu Niagara Component. |
| `fx.Niagara.Debug.Hud ComponentFilter=NiagaraComp` | String | Lọc theo tên Component. |

### 2.3. Nhóm lệnh Giám Sát Thuộc Tính Particle (In-World Inspection)
Cho phép vẽ trực tiếp giá trị của các biến particle (`Position`, `Velocity`, `Color`, custom scratch variables) ngay tại vị trí thế giới của từng hạt:

```text
# Kích hoạt GPU readback để HUD đọc được thuộc tính hạt GPU Sim
fx.Niagara.Debug.Hud EnableGpuParticleReadback=1

# Bật hiển thị thuộc tính particle
fx.Niagara.Debug.Hud ShowParticleVariables=1

# Chỉ định danh sách biến cần in ra (phân cách bằng dấu phẩy)
fx.Niagara.Debug.Hud ParticleVariables=Particles.Position,Particles.Age,Particles.NormalizedAge,Particles.Velocity

# Giới hạn số lượng hạt tối đa được vẽ text (tránh tụt khung hình do render text)
fx.Niagara.Debug.Hud MaxParticlesToDisplay=64
```

> [!WARNING]
> Cờ `EnableGpuParticleReadback=1` sẽ ép GPU copy buffer particle ngược về CPU memory (Staging Buffer Readback) với độ trễ 1-2 frames. **Tuyệt đối không bật cờ này trên bản build release của game** vì sẽ gây ra GPU pipeline stall nghiêm trọng.

### 2.4. Nhóm lệnh Giám Sát Bounding Box (Bounds Debugging)
Lỗi biến mất hạt khi xoay góc camera (camera frustum culling) thường do Bounds không bao quát được toàn bộ quỹ đạo bay của hạt.
```text
# Bật vẽ bounding box cho các Niagara Component trong tầm nhìn
fx.Niagara.Debug.Hud DrawBoundsEnabled=1

# Hiển thị dạng khung dây (Wireframe) để nhìn xuyên thấu
fx.Niagara.Debug.Hud DrawBoundsWireframe=1

# Điều chỉnh độ trong suốt của khối Bounds (0.0 đến 1.0)
fx.Niagara.Debug.Hud DrawBoundsAlpha=0.3
```

---

## 3. Cơ Chế Kiểm Tra Toàn Vẹn Bộ Đệm (Buffer Validation)

Trong file `NiagaraDebugHud.cpp`, Epic Games tích hợp cơ chế tự động quét buffer CPU/GPU để bắt các lỗi toán học:
```text
# Kích hoạt bộ quét validation
fx.Niagara.Debug.Hud ValidationEnabled=1

# Quét buffer mô phỏng của System (System Simulation Data Buffers)
fx.Niagara.Debug.Hud ValidateSystemSimulationDataBuffers=1

# Quét buffer thuộc tính của Hạt (Particle Data Buffers)
fx.Niagara.Debug.Hud ValidateParticleDataBuffers=1

# Ghi lỗi ra file log Output Log khi phát hiện dữ liệu hỏng
fx.Niagara.Debug.Hud ValidationLogErrors=1

# Giới hạn số lượng thuộc tính hiển thị khi bị lỗi
fx.Niagara.Debug.Hud ValidationAttributeDisplayTruncate=10
```

### Các lỗi được Validation Engine phát hiện tự động:
1. **Lỗi `NaN` (Not a Number):** Phát sinh khi chia cho `0.0`, lấy $\sqrt{x}$ với $x < 0$, hoặc hàm `Normalize(Vector(0,0,0))`.
2. **Lỗi `±Inf` (Infinity):** Tràn số thực khi giá trị tích lũy gia tốc hoặc lực quá lớn mà không có Drag hoặc Clamping.
3. **Uninitialized Attributes:** Thuộc tính được đọc trong `Particle Update` hoặc `Renderer` nhưng chưa bao giờ được gán trong `Particle Spawn`.

---

## 4. Bảng Chẩn Đoán Niagara Debugger Trong Unreal Editor

Bên cạnh HUD trên màn hình, Unreal Engine 5.8 cung cấp giao diện đồ họa **Niagara Debugger** (mở qua menu `Tools` $\to$ `Debug` $\to$ `Niagara Debugger` hoặc tab tích hợp trong Niagara Editor):

```mermaid
graph TD
    A["Niagara Debugger Session"] --> B["Outliner Tree View"]
    A --> C["Playback & Timeline Control"]
    A --> D["Data Capture & Inspection"]
    
    B --> B1["All Active Worlds (PIE / Standalone / Editor)"]
    B --> B2["Hierarchical View: Actor -> NiagaraComponent -> SystemInstance"]
    
    C --> C1["Global Loop Time Override"]
    C --> C2["Pause / Step Single Frame (Tick by Tick)"]
    C --> C3["Playback Rate (0.1x Slow Motion to 2.0x Fast)"]
    
    D --> D1["Capture 1 Frame Snapshot"]
    D --> D2["Spreadsheet View: Sort by Particle ID / Age"]
    D --> D3["Export CSV / Dump Buffer"]
```

### 4.1. Điều khiển tốc độ mô phỏng toàn cầu (Global Playback Control)
Khi một hiệu ứng nổ diễn ra quá nhanh trong 0.2 giây, ta không thể nhìn thấy hạt nào sinh ra lỗi. Debugger cho phép can thiệp thời gian:
- **Tua chậm thời gian:** `fx.Niagara.Debug.PlaybackRate 0.1` (Chạy ở tốc độ 10% bình thường).
- **Đóng băng khung hình:** `fx.Niagara.Debug.PlaybackMode 1` (Tạm dừng toàn bộ Niagara System trong World).
- **Lặp lại vòng đời:** `fx.Niagara.Debug.GlobalLoopTime 2.0` (Ép tất cả các effect tự động reset chu kỳ mỗi 2 giây để quan sát liên tục).

### 4.2. Capture Snapshot & Spreadsheet Data Inspection
1. Mở tab **Niagara Debugger**.
2. Chọn System cần kiểm tra trong cây Outliner.
3. Nhấn **Capture**: Niagara sẽ đóng băng trạng thái buffer tại frame hiện tại và nạp toàn bộ thuộc tính của hàng ngàn hạt vào bảng tính (Spreadsheet).
4. **Bộ lọc Spreadsheet:**
   - Sắp xếp hạt theo `Particles.Age` từ cao xuống thấp để tìm hạt già nhất không chịu chết (rò rỉ `Lifetime`).
   - Sắp xếp theo `Particles.Position.Z` để kiểm tra va chạm mặt đất.
   - Kiểm tra `Particles.UniqueID` để xác nhận Determinism.

---

## 5. Quy Trình Cô Lập & Gỡ Lỗi 4 Tình Huống Kinh Điển (Production Debugging Workflow)

### Tình huống 1: Hạt biến mất khi lia camera lệch khỏi tâm hiệu ứng
- **Triệu chứng:** Khi nhìn thẳng vào tâm thì thấy khói lửa, nhưng khi lia camera cho tâm ra sát mép màn hình thì toàn bộ hiệu ứng biến mất.
- **Nguyên nhân:** System dùng chế độ `Fixed Bounds` quá nhỏ, hoặc `Dynamic Bounds` không cập nhật kịp với các hạt có vận tốc cao bay ra xa.
- **Cách gỡ lỗi:**
  1. Gõ lệnh `fx.Niagara.Debug.Hud Enabled=1 DrawBoundsEnabled=1 DrawBoundsWireframe=1`.
  2. Quan sát hộp màu xanh/vàng bao quanh hiệu ứng.
  3. Lia camera: Nếu hộp Bounds nằm ngoài góc nhìn (Frustum), engine sẽ lập tức culling toàn bộ emitter.
  4. Khắc phục: Mở System Settings $\to$ Chuyển sang `Fixed Bounds` và mở rộng kích thước bao trùm toàn bộ tầm bay xa nhất của hạt.

### Tình huống 2: GPU Sim sinh ra đốm đen hoặc đốm sáng trắng cực đại (Fireflies)
- **Triệu chứng:** Xuất hiện các pixel chớp nháy màu trắng cực sáng hoặc pixel đen ngòm làm hỏng Bloom / Post Process.
- **Nguyên nhân:** Giá trị màu sắc `Particles.Color` chứa `NaN` hoặc vận tốc vô cực khiến Vector hướng bị biến dạng.
- **Cách gỡ lỗi:**
  1. Gõ `fx.Niagara.Debug.Hud Enabled=1 ValidationEnabled=1 ValidationLogErrors=1`.
  2. Mở cửa sổ `Output Log`, lọc theo kênh `LogNiagara`.
  3. Engine sẽ in ra chính xác Emitter nào và dòng lệnh nào sinh ra thuộc tính không hợp lệ.
  4. Thường gặp nhất: Module `Normalize Vector` nhận vector đầu vào `(0,0,0)` mà không tích chọn `Safe Normalize`.

### Tình huống 3: Số lượng hạt vượt tầm kiểm soát làm đứng hình máy tính
- **Triệu chứng:** Game bị khựng khi bắn súng liên thanh hoặc nổ dồn dập.
- **Cách gỡ lỗi:**
  1. Gõ `NiagaraDebugHud` để mở bảng tổng quan.
  2. Quan sát cột `Particle Count` và `Instance Count`.
  3. Nếu `Particle Count` tăng liên tục không giảm dù ngừng bắn $\to$ Emitter bị lỗi không có `KillParticles` hoặc `Lifetime` bị vô hạn.
  4. Dùng lệnh `fx.Niagara.Debug.Hud ShowRegisteredComponents=1` để xem có bao nhiêu Actor chưa được hủy bộ nhớ (Component Leak).

### Tình huống 4: Component Renderer không sinh ra PostProcess hoặc Camera Shake
- **Triệu chứng:** Hạt nổ nhưng màn hình không rung hoặc không đổi màu.
- **Cách gỡ lỗi:**
  1. Kiểm tra cờ `PARTICLES.ComponentsEnabled`: Nếu không được gán `true` trong Particle Spawn, Component Pool sẽ không kích hoạt.
  2. Kiểm tra `Component Count Limit`: Mặc định bằng 1. Nếu Emitter sinh 2 hạt cùng lúc, hạt thứ 2 sẽ bị từ chối tạo Component.
  3. Mở `Output Log` kiểm tra cảnh báo `CVarNiagaraComponentRenderComponentCountWarning`.

---

## 6. Liên Kết Kiến Thúc
- Kiến trúc Bounds và Scalability: [[01_SystemAndEmitterArchitecture.md]]
- Kiểm tra kiểu dữ liệu và LWC: [[02_ScriptAndParameterMapArchitecture.md]]
- Quản lý Component Renderer Pooling: [[04_LightAndComponentRenderers.md]]
- Bảng tra cứu toàn bộ biến dòng lệnh CVar: [[02_ConsoleVariablesCheatSheet.md]]
