# Kiến Trúc Script và Luồng Dữ Liệu Parameter Map trong UE 5.8 (Script & Parameter Map Architecture)

## 1. Bản Chất của Parameter Map: Luồng Dữ Liệu Hợp Nhất

Trong kiến trúc Niagara của Unreal Engine, toàn bộ dữ liệu không được truyền bằng các biến toàn cục tự do mà được đóng gói trong một cấu trúc dữ liệu duy nhất gọi là **`NiagaraParameterMap`**.

```
[Khởi đầu Stage] ──► [Map Get] ──► [Khối Tính Toán Module] ──► [Map Set] ──► [Truyền sang Module kế tiếp]
```

- **Mô hình Dây chuyền (Pipeline Contract):**
  - Mỗi Module trên Stack nhận một `NiagaraParameterMap` đầu vào từ module phía trước.
  - Node **`Map Get`** trích xuất các biến cần thiết từ Map.
  - Sau khi tính toán toán học, node **`Map Set`** ghi đè hoặc bổ sung biến mới vào Map.
  - Bản Map đã cập nhật được chuyển tiếp cho Module tiếp theo bên dưới.
  - **Ý nghĩa:** Tránh hoàn toàn việc xung đột bộ nhớ (Race Condition) và cho phép biên dịch tối ưu hóa thành các thanh ghi (Registers) liên tục trên GPU.

---

## 2. Hệ Thống Phân Cấp Namespace (Namespace Hierarchy)

Niagara sử dụng tiền tố Namespace nghiêm ngặt để xác định phạm vi tồn tại, vòng đời và quyền truy cập của từng biến:

| Namespace | Tiền Tố | Vòng Đời & Quyền Hạn | Ví Dụ Điển Hình |
|---|---|---|---|
| **`Engine`** | `Engine.` | Dữ liệu do Unreal Engine cấp mỗi frame (Read-Only). | `Engine.DeltaTime`, `Engine.Owner.Position`, `Engine.Time` |
| **`System`** | `System.` | Tồn tại ở cấp độ System, dùng chung cho mọi Emitter. | `System.Age`, `System.CurrentExecutionTime` |
| **`Emitter`** | `Emitter.` | Tồn tại ở cấp độ Emitter, không chia sẻ cho emitter khác. | `Emitter.Age`, `Emitter.SpawnRate`, `Emitter.InstanceSeed` |
| **`Particles`**| `Particles.`| Dữ liệu RIÊNG BIỆT của từng hạt particle (Per-Particle Array). | `Particles.Position`, `Particles.Velocity`, `Particles.Color` |
| **`Module`** | `Module.` | Đầu vào (Inputs) của chính module đó trên Emitter Stack. | `Module.Stiffness`, `Module.Damping`, `Module.ShapeRadius` |
| **`User`** | `User.` | Biến phơi bày ra ngoài để Blueprint/Sequencer điều khiển. | `User.VFX_Color`, `User.SpawnCount`, `User.MeshAsset` |
| **`Transient`**| `Transient.`| Biến tạm trung gian trong 1 stage, bị hủy ngay sau khi stage kết thúc. | `Transient.TempVector`, `Transient.NormalizedDistance` |

---

## 3. Hệ Thống Kiểu Dữ Liệu và Quy Chuẩn LWC (Large World Coordinates)

Unreal Engine 5 sử dụng hệ tọa độ Large World Coordinates (LWC). Tuy nhiên, để tối ưu hóa hiệu năng tính toán song song trên CPU VectorVM và GPU Compute Shader mà không phải chịu chi phí tính toán số thực kép (Double Precision), Niagara áp dụng cơ chế chuyển đổi **World-to-Simulation Space** kết hợp hệ thống kiểu dữ liệu chuyên biệt:

### A. Định Nghĩa Kỹ Thuật của `FNiagaraPosition`
Trong mã nguồn C++ (`Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraTypes.h`):
```cpp
USTRUCT(meta = (DisplayName = "Position"))
struct FNiagaraPosition : public FVector3f
{
    GENERATED_USTRUCT_BODY()
    ...
};

template<> struct TNiagaraTypeHelper<FNiagaraPosition> { 
    typedef FVector3f TSimType; 
    typedef FVector   TLWCType; 
};
```
- **Bản chất bộ nhớ trong Simulation:** Thuộc tính `Position` trong Niagara hạt **không phải là `float64`**. Kiểu mô phỏng thực tế của nó (`TSimType`) là **`FVector3f`** (gồm 3 thành phần số thực 32-bit: $X, Y, Z$).
- **Giao diện ngoài GameThread (`TLWCType`):** Ở cấp độ Actor/Gameplay, tọa độ thế giới của Unreal Engine là `FVector` (64-bit double). Khi nạp vào Niagara, hệ thống thực hiện chuyển đổi không gian:
  $$\text{Position}_{\text{sim}} = \text{FVector3f}(\text{Position}_{\text{world}} - \text{Anchor}_{\text{system}})$$
  Trong đó $\text{Anchor}_{\text{system}}$ là tọa độ neo (System Instance Origin hoặc Tile Origin).
- **Cơ chế dịch chuyển ô tọa độ (`Tile Shift`):**  
  Khi hệ thống di chuyển qua các ô lưới không gian lớn (LWC Tiles), shader tính toán toàn cục `FNiagaraLWCTileShiftPositionsCS` (`NiagaraLWCHelper.usf`) sẽ được kích hoạt để cộng bù trừ `TileShift` (`FVector3f`) trực tiếp lên các bộ đệm `FloatBuffer` của hạt mà không cần tính lại toàn bộ simulation.

### B. Sự Khác Biệt Ngữ Nghĩa Giữa `Position` và `Vector`
Trong Niagara Graph và Parameter Map, dù cả hai đều lưu dưới dạng 3 số thực 32-bit, chúng đại diện cho hai khái niệm toán học tách biệt:
- **`Position` (`FNiagaraPosition` kế thừa `FVector3f`):**
  - Đại diện cho một điểm trong không gian tọa độ mô phỏng (Spatial Point).
  - Chịu ảnh hưởng của các phép biến đổi hệ quy chiếu, điểm neo và dịch chuyển Tile.
- **`Vector` (`FVector3f`):**
  - Đại diện cho hướng (Direction), vận tốc (Velocity) hoặc độ lệch tương đối (Displacement Offset).
  - Bất biến đối với phép tịnh tiến gốc tọa độ.
- **Quy tắc phối hợp đại số:**
  - Phép trừ giữa hai điểm không gian tạo thành một vector độ dời:
    $$\text{Position}_A - \text{Position}_B = \text{Vector}_{\text{offset}}$$
  - Phép cộng giữa một điểm không gian và một vector độ dời tạo thành một điểm không gian mới:
    $$\text{Position}_{\text{origin}} + \vec{V}_{\text{offset}} = \text{Position}_{\text{new}}$$
  - **Quy tắc kiểm tra biên dịch:** Phép cộng hai điểm không gian ($\text{Pos} + \text{Pos}$) bị Niagara Compiler từ chối vì không có ý nghĩa hình học giải tích.

### C. Các Kiểu Dữ Liệu Cốt Lõi Khác
- **`LinearColor` (RGBA float4):** Hỗ trợ giá trị HDR vượt ngưỡng $1.0$ để kích hoạt Bloom.
- **`Quat` (FQuat4f - Quaternion):** Đại diện cho góc xoay 3D hướng đối tượng (`Particles.MeshOrientation`), triệt tiêu hoàn toàn hiện tượng Gimbal Lock.
- **`Matrix` (FMatrix44f):** Ma trận chuyển đổi hệ quy chiếu 4x4.
- **`Bool` & `Enum`:** Dùng trong logic rẽ nhánh điều kiện (nội bộ chuyển đổi thành `int32`).

---

## 4. Công Tắc Tĩnh (Static Switches) vs Nhánh Động (Dynamic Branches)

Trong lập trình shader và Niagara GPU Compute, việc rẽ nhánh lệnh (If/Else) nếu làm sai sẽ làm giảm tốc độ thực thi song song (Warp Divergence). Niagara giải quyết điều này bằng **Static Switches**:

- **Bản chất của Static Switch:**
  - Không chạy kiểm tra điều kiện `if/else` ở thời gian chạy (Runtime).
  - Quyết định nhánh rẽ ngay trong quá trình biên dịch (**Compile Time**).
  - Trình biên dịch `FNiagaraCompiler` sẽ loại bỏ hoàn toàn các node không được chọn và chỉ sinh ra đoạn code HLSL phẳng (unrolled flat code) cho nhánh được kích hoạt.
- **Ứng dụng:**
  - Trong module `ShapeLocation`: Static Switch cho phép chọn giữa hình Cầu (Sphere), Hộp (Box), Trụ (Cylinder), hay Lưới (Mesh). Khi artist chọn Sphere, toàn bộ code tính toán Box hay Cylinder bị triệt tiêu khỏi shader, không tốn dù chỉ 1 chu kỳ GPU!
  - Trong module `Collision`: Static Switch chọn giữa CPU Line Trace vs GPU Scene Depth.

---

## 5. Parameter Bindings và Thuộc Tính Ẩn (Attribute Resolution)

- **Cơ chế Override Pin:**
  - Khi một module có Input Pin, artist có thể:
    1. Nhập một giá trị cố định (Local Value).
    2. Nối vào một Dynamic Input (ví dụ `Random Range Float`).
    3. **Liên kết thuộc tính (Link Parameter):** Trỏ thẳng vào một biến đang có trong Parameter Map (ví dụ map `Particles.Velocity` vào một module phân tích).
- **Quy tắc Namespace Resolution khi Module đọc biến:**
  - Nếu module đọc biến tên `MyVariable` mà không ghi rõ namespace:
    Engine sẽ tự động tìm kiếm theo thứ tự ưu tiên:
    1. `Module.MyVariable`
    2. `Particles.MyVariable`
    3. `Emitter.MyVariable`
    4. `System.MyVariable`
    5. `Engine.MyVariable`
    6. `User.MyVariable`
  - Để tránh đọc nhầm biến trùng tên ở scope khác, luôn chỉ định rõ namespace đầy đủ trong Custom HLSL và Scratch Pad.
