# Bóc Tách Chi Tiết Bộ Giải Vật Lý và Va Chạm (Solvers & Collision Modules)

> **Phiên bản engine đối chiếu:** Unreal Engine `5.8.3`  
> **Source code đối chiếu:**  
> - `Engine/Plugins/FX/Niagara/Content/Modules/Solvers/SolveForcesAndVelocity.uasset`  
> - `Engine/Plugins/FX/Niagara/Content/Modules/Collision/Collision.uasset`  
> - `Engine/Plugins/FX/Niagara/Content/Modules/Update/Lifetime/KillParticles.uasset`  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Classes/NiagaraDataInterfaceCollisionQuery.h`  

---

## 1. Module `Solve Forces and Velocity`

- **Object Path:** `/Niagara/Modules/Solvers/SolveForcesAndVelocity`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Solvers/SolveForcesAndVelocity.uasset`
- **Script Usage:** `ParticleUpdateScript`
- **Trạng thái nghiên cứu:** `explained` (Đã dump và kiểm tra 100% đồ thị qua live MCP session: 188 nodes, 660 pins, 0 custom HLSL, `nodes_truncated: false`, 5 subroutines).
- **Bằng chứng kiểm tra thực nghiệm (Raw Dump):** `Evidence/Raw/SolveForcesAndVelocity_RawDump.json` (MD5 Fingerprint: `ed0033205f0ef052f49892bd2e319cae`).

### A. Các Script Con Phụ Thuộc (Called Subroutine Dependencies)
Đồ thị `SolveForcesAndVelocity` khép kín toàn bộ cây phụ thuộc 2 cấp (8 scripts tổng cộng, 100% đã thu thập raw dump JSON không bị truncate):

#### 1. Cấp 1 (Called Directly by SolveForcesAndVelocity):
1. `/Niagara/Functions/Drag/DragVelocity.DragVelocity`:
   - Phân loại: Function script bản địa.
   - Thống kê: 15 nodes, 39 pins, 0 custom HLSL, `nodes_truncated: false`.
   - Fingerprint MD5: `5348b12c5b9868f73772d6a519f500f7`.
   - Script con phụ thuộc: 0 (Leaf function).
   - Trạng thái: **Đã đối chiếu logic 100% từng node và chân cắm**.
2. `/Niagara/Functions/DirectionAndLengthSafe.DirectionAndLengthSafe`:
   - Phân loại: Function script bản địa.
   - Thống kê: 13 nodes, **36 pins** (đối chiếu chính xác từ raw JSON), 0 custom HLSL, `nodes_truncated: false`.
   - Fingerprint MD5: `3649a4aa4ef68a8eb109f5a220ab54a9`.
   - Script con phụ thuộc: 0 (Leaf function).
   - Trạng thái: **Đã thu thập raw dump đầy đủ**.
3. `/Niagara/Modules/Solvers/ApplyRotationVector.ApplyRotationVector`:
   - Phân loại: Module/Function solver quay.
   - Thống kê: 17 nodes, 47 pins, 0 custom HLSL, `nodes_truncated: false`.
   - Fingerprint MD5: `0362ec3a207c09f4241c739a9718c459`.
   - Script con phụ thuộc: Gọi 3 script con cấp 2.
   - Trạng thái: **Đã thu thập raw dump đầy đủ**.
4. `/Niagara/Functions/Rotation/MultiplyVectorWithQuaternion.MultiplyVectorWithQuaternion`:
   - Phân loại: Function script bản địa.
   - Thống kê: **22 nodes**, **72 pins** (đã đối chiếu chính xác theo raw dump, không phải 25/59), 0 custom HLSL, `nodes_truncated: false`.
   - Fingerprint MD5: `e598ab69ea76060aeb5c53ee1624624d`.
   - Script con phụ thuộc: 0 (Leaf function).
   - Trạng thái: **Đã thu thập raw dump đầy đủ**.
5. `/Niagara/Functions/Math/CentimeterMeterConversion.CentimeterMeterConversion`:
   - Phân loại: Function script bản địa.
   - Thống kê: 4 nodes, **11 pins** (đối chiếu chính xác từ raw JSON, không phải 10), 0 custom HLSL, `nodes_truncated: false`.
   - Fingerprint MD5: `8ca1f32a492d0358368dabd1e9197737`.
   - Script con phụ thuộc: 0 (Leaf function).
   - Trạng thái: **Đã thu thập raw dump đầy đủ**.

#### 2. Cấp 2 (Called by ApplyRotationVector - Đã khép kín hoàn toàn):
- `DirectionAndLengthSafe.DirectionAndLengthSafe`: Dùng chung với Cấp 1 (13 nodes, 36 pins, MD5: `3649a4aa4ef68a8eb109f5a220ab54a9`).
- `/Niagara/Functions/Rotation/AxisAngleToQuaternion.AxisAngleToQuaternion`:
  - Phân loại: Function script bản địa.
  - Thống kê: 11 nodes, 31 pins, 0 custom HLSL, `nodes_truncated: false`.
  - Fingerprint MD5: `59f2e1c38aac828f6b24b60efe62f2b4`.
  - Script con phụ thuộc: 0 (Leaf function).
  - Trạng thái: **Đã thu thập raw dump đầy đủ**.
- `/Niagara/Functions/Rotation/MultiplyQuaternion.MultiplyQuaternion`:
  - Phân loại: Function script bản địa.
  - Thống kê: 4 nodes, 8 pins, **1 Custom HLSL node** (Port từ UE4 C++ Math codebase: `float4 SIGN_MASK*`), `nodes_truncated: false`.
  - Fingerprint MD5: `12181dc7442367ea3efe5b48dbc89408`.
  - Script con phụ thuộc: 0 (Leaf function).
  - Trạng thái: **Đã thu thập raw dump đầy đủ**.

> **Phân định phạm vi xác thực:**  
> - **Graph thu thập đầy đủ (Raw Graph Dumps Collected & Verified):** 100% 8/8 scripts trong toàn bộ cây phân cấp của bộ giải đã được trích xuất raw dump JSON hoàn chỉnh, không có node/pin nào bị cắt xén.  
> - **Logic đã đối chiếu đầy đủ (Fully Cross-Referenced Logic):** Đã phân tích cặn kẽ từng node GUID, pin I/O, điều kiện rẽ nhánh và rào chắn số học cho root module `SolveForcesAndVelocity` và dependency cốt lõi `DragVelocity`.


### B. Bảng Chân Cắm & Biến Parameter Map Thực Tế (Audited Pin Map)

| Tên Thuộc Tính | Hướng | Namespace / Phạm Vi | Kiểu Dữ Liệu | Mặc Định | Chức Năng Đối Chiếu Từ Graph |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `PhysicsForce` | Input | `Transient.PhysicsForce` | `Vector3f` | `(0, 0, 0)` | Lực tịnh tiến tích lũy từ các module phía trước ($\text{g} \cdot \text{cm/s}^2$). |
| `PhysicsDrag` | Input | `Transient.PhysicsDrag` | `Float` | `0.0` | Hệ số cản tuyến tính tích lũy từ module `Drag`. |
| `Mass` | Input | `Particles.Mass` / `Module.Mass` | `Float` | `1.0` | Khối lượng hạt (rào chắn $\epsilon = 10^{-6}$). |
| `DeltaTime` | Input | `Engine.DeltaTime` | `Float` | Delta frame | Bước thời gian mô phỏng. |
| `AdvectionVelocity`| Input | `Transient.AdvectionVelocity`| `Vector3f` | `(0, 0, 0)` | Vận tốc dòng chảy môi trường để tính lực cản tương đối. |
| `DragLocalOffset` | Input | `Transient.DragLocalOffset` | `Vector3f` | `(0, 0, 0)` | Điểm đặt lực cản lệch tâm tạo mô-men xoay hạt. |
| `RotationalForce` | Input | `Transient.PhysicsRotationalForce` | `Vector3f`| `(0, 0, 0)`| Mô-men lực quay (Torque) tích lũy. |
| `RotationalDrag` | Input | `Transient.PhysicsRotationalDrag` | `Float` | `0.0` | Hệ số cản quay tích lũy. |
| `RotationalInertia`| Input | `Particles.RotationalInertia` | `Float` | `1.0` | Quán tính quay của hạt. |
| `MeshOrientation` | Input | `Particles.MeshOrientation` | `Quat4f` | Identity | Quaternion hướng xoay hiện tại của mesh. |
| `Position` | Output | `Particles.Position` | `NiagaraPosition` | Cập nhật | Tọa độ không gian mô phỏng sau tích phân Symplectic. |
| `Velocity` | Output | `Particles.Velocity` | `Vector3f` | Cập nhật | Vận tốc tịnh tiến mới sau lực và lực cản. |
| `DistanceTraveled`| Output | `Particles.DistanceTraveled` | `Float` | Cộng dồn | Tổng quãng đường hạt đã bay qua ($\text{cm}$). |
| `MeshOrientation` | Output | `Particles.MeshOrientation` | `Quat4f` | Cập nhật | Hướng xoay mới sau tích phân vận tốc góc. |
| `RotationalVelocity`| Output | `Particles.RotationalVelocity` | `Vector3f` | Cập nhật | Vận tốc góc mới ($\text{rad/s}$). |
| `Presolve Variables`| Output | `Particles.Presolve.*` | Nhiều kiểu | Lưu vết | Lưu `Position`, `Velocity`, `PhysicsForce` trước giải để phục vụ va chạm. |

### C. 6 Nhánh Rẽ Biên Dịch Tĩnh Thực Tế (Audited Static Switches & Link Topology)
Đồ thị chứa chính xác 6 node Static Switch, đã được kiểm chứng toàn bộ pin, default value và luồng định tuyến dữ liệu:

1. **`Limit Acceleration` (GUID: `2F6117C941838BDA34B6FF929293560E`, Class: `NiagaraNodeStaticSwitch`):**
   - **Mục đích:** Khống chế bước nhảy gia tốc tối đa $\lVert (\vec{V}_{\text{new}} - \vec{V}_{\text{old}}) / \Delta t \rVert \le \text{AccelerationLimit}$.
   - **Pin đầu vào:**
     - `NiagaraParameterMap if true`: Nối từ `4F60CFCF43EE260482E10E95BD4EA334 (Map Set):Dest` (nhánh tính toán gia tốc bị giới hạn và cộng bù $\Delta \vec{V}_{\text{clamped}}$ vào vận tốc).
     - `NiagaraParameterMap if false`: Nối từ `4D1992F84E4549D0037C6FA4C204B0B3 (Map Set):Dest` (nhánh bỏ qua giới hạn gia tốc, truyền thẳng vận tốc hiện tại).
   - **Pin đầu ra:**
     - `NiagaraParameterMap`: Nối ra `B1970809 (Reroute Node):InputPin` $\to$ `49EDEB51 (Reroute Node)` để cấp thẳng vào MapGet `9F3D60AD459CB20AFC65618719FE70B0` của bước Tích Phân Vị Trí.

2. **`Clamp Velocity` (GUID: `7FD4C9204772553AFA2313BC6F3937D8`, Class: `NiagaraNodeStaticSwitch`):**
   - **Mục đích:** Kẹp độ lớn vận tốc hạt trong ngưỡng `[SpeedLimitMin, SpeedLimitMax]`.
   - **Pin đầu vào:**
     - `Velocity if true`: Nối từ `9141CDC842C75C12D29241B97CBA0BBB (Multiply):Result` (vận tốc đã nhân lại hướng chuẩn hóa từ `DirectionAndLengthSafe` với độ lớn sau khi Clamp).
     - `Velocity if false`: Nối từ `64D8DF4546A9F7E8F6C66799F49C72BC (Reroute Node):OutputPin` (vận tốc gốc chưa kẹp độ lớn).
   - **Pin đầu ra:**
     - `Velocity`: Nối vào `F5BD01F64B2897ED5F2CAEA37368D9A3 (Map Set):Output.Module.Velocity`.

3. **`Write to Presolve Properties` (GUID: `6FDF2CFD4C90E748B6FAAABE459D46D0`, Class: `NiagaraNodeStaticSwitch`):**
   - **Mục đích:** Ghi nhận snapshot `Particles.Presolve.Position`, `Particles.Presolve.Velocity`, `Particles.Presolve.PhysicsForce` trước khi tích phân. Trình biên dịch sẽ tự động cull nếu không có module va chạm nào phía sau yêu cầu.
   - **Pin đầu vào:**
     - `NiagaraParameterMap if true`: Nối từ `63FAFED6... (Map Set):Dest`.
     - `NiagaraParameterMap if false`: Nối từ `44843654... (Reroute Node):OutputPin`.
   - **Pin đầu ra:**
     - `NiagaraParameterMap`: Nối ra `678D78CC (Reroute Node):InputPin`.

4. **`Write to Intrinsic Properties` (GUID: `0ADA7F8B43CBBDF1A639B4BEFBDD1B62`, Class: `NiagaraNodeStaticSwitch`):**
   - **Mục đích:** Điều khiển việc xuất trực tiếp kết quả vào thuộc tính gốc của particle (`Particles.Position`, `Particles.Velocity`) hay chỉ lưu tạm trong namespace Module.
   - **Pin đầu vào:**
     - `NiagaraParameterMap if true`: Nối từ `CE392D3949C07A769144E9B26947458C (Static Switch Rotational):NiagaraParameterMap`.
     - `NiagaraParameterMap if false`: Nối từ `3041E0D1 (Reroute Node):OutputPin`.
     - `Selector`: Giá trị mặc định literal `'true'`.
   - **Pin đầu ra:**
     - `NiagaraParameterMap`: Nối trực tiếp vào `B70EDAEE (Output Module):OutputMap` (điểm kết thúc của đồ thị Module).

5. **`Rotational Solver Is Enabled` (GUID: `CE392D3949C07A769144E9B26947458C`, Class: `NiagaraNodeStaticSwitch`):**
   - **Mục đích:** Nhánh rẽ tĩnh kiểm soát luồng ParameterMap của giải tích xoay 6-DOF.
   - **Kiểm tra cả 2 nhánh (Targeted Branch Verification):**
     - `NiagaraParameterMap if true`: Nhận từ `B6A8D16C4DF2D08B334183AD4B826939 (Reroute Node):OutputPin`.
     - `NiagaraParameterMap if false`: Cũng nhận từ `B6A8D16C4DF2D08B334183AD4B826939 (Reroute Node):OutputPin`.
     - *Lý do kỹ thuật:* Trong đồ thị `SolveForcesAndVelocity`, toàn bộ pipeline tính toán xoay (từ mô-men cản lệch tâm đến Quaternion) và các MapSet reset xoay đều đặt upstream của Reroute Node `B6A8D16C`. Hai nhánh của switch `CE392D39` cùng hội tụ ParameterMap stream tại đây trước khi chuyển sang Switch ghi nội tại.
   - **Pin đầu ra:**
     - `NiagaraParameterMap`: Nối trực tiếp vào chân `NiagaraParameterMap if true` của Switch `0ADA7F8B43CBBDF1A639B4BEFBDD1B62`.

6. **Output Map Selector (GUID: `9CB747094DF243B769AB3EADA8231A5F`, Class: `NiagaraNodeStaticSwitch`):**
   - **Mục đích:** Điều phối luồng ParameterMap giữa các giai đoạn xử lý trung gian.
   - **Pin đầu vào:**
     - `NiagaraParameterMap if true`: Nối từ `DDA72C2C (Map Set):Dest`.
     - `NiagaraParameterMap if false`: Nối từ `8D7C5C00 (Reroute Node):OutputPin`.
   - **Pin đầu ra:**
     - `NiagaraParameterMap`: Nối vào `DC3BB2D7 (Reroute Node):InputPin`.

---

### D. Luồng Tính Toán & Kiểm Chứng Cấu Trúc Đồ Thị (28 Targeted Structural Assertions)

> **Phân Biệt Cấp Độ Kiểm Chứng (Verification Levels):**
> 1. **Tier 1 - Citation Identity Pass (60/60 PASS):** Đảm bảo 100% GUID, Class, Title và MD5 Fingerprint của đồ thị tồn tại và khớp chính xác với snapshot raw dump trong `Evidence/Raw/`.
> 2. **Tier 2 - Targeted Structural Assertions (28 targeted structural assertions across 5 suites, 100% PASS):** Kiểm chứng toàn diện quan hệ chân cắm (pin-to-pin links), giá trị mặc định (phân biệt literal default với unlinked engine type defaults), toán tử số học và phân nhánh dữ liệu thực tế.
> 3. **Tier 3 - Runtime Verification (0/1 - PENDING_RUNTIME_TESTS):** Trạng thái runtime thực tế được **giữ nguyên ở mức 0**, tuyệt đối không nâng hạng cho đến khi hoàn thành bài test thực nghiệm trên phiên PIE trực tiếp (telemetry profiling).

#### 1. Rào Chắn Khối Lượng & Gia Tốc Lực (Mass Zero-Guard & Force-to-Acceleration Chain)
- **Chuỗi kiểm chứng ngữ nghĩa (Semantic Link Chain):**
  1. MapGet (GUID: `13AD1BD5...`): Đọc `Local.Module.Mass` và `Local.Module.PhysicsForce`.
  2. Node `Max` (GUID: `14A4F9EF4FFD65FEB13B158D0F04E1AB`, Class: `NiagaraNodeOp`):
     - Pin `A` (Input): Nhận `Local.Module.Mass` từ MapGet.
     - Pin `B` (Input): Không nối dây, mang giá trị mặc định literal `'0.000001'` ($\epsilon = 10^{-6}$ được ghi rõ trong metadata JSON, triệt tiêu hoàn toàn lỗi chia cho 0).
     - Pin `Result` (Output): Nối sang Pin `A` của Node `Reciprocal`.
       $$\text{SafeMass} = \max(\text{Local.Module.Mass}, 10^{-6})$$
  3. Node `Reciprocal` (GUID: `4BBE89B74FACBFEB4BB24AB442F634C9`, Class: `NiagaraNodeOp`):
     - Pin `A` (Input): Nhận kết quả từ Pin `Result` của `Max`.
     - Pin `Result` (Output): Nối đồng thời sang Pin `A` của Node `Multiply` (`027607EF...`) và lưu vào `Local.Module.InverseMass` trên MapSet `13ACD658...`.
       $$\text{InverseMass} = \frac{1.0}{\text{SafeMass}}$$
  4. Node `Multiply` (GUID: `027607EF490DAA02F1DCB4BCD6B73CA9`, Class: `NiagaraNodeOp`):
     - Pin `A` (Input): Nhận `InverseMass` từ `Reciprocal`.
     - Pin `B` (Input): Nhận `Local.Module.PhysicsForce` từ MapGet `13AD1BD5...`.
     - Pin `Result` (Output): Tính gia tốc ngoại lực $\vec{A}_{\text{force}}$ và ghi vào `Local.Module.PhysicsForce` trên MapSet `13ACD658...`.
       $$\vec{A}_{\text{force}} = \text{Transient.PhysicsForce} \times \text{InverseMass}$$
  5. Node `MultiplyAdd` (GUID: `B49443D44EDD0931608D8DA013599DB3`, Class: `NiagaraNodeOp`):
     - Pin `A` (Input): Nhận gia tốc $\vec{A}_{\text{force}}$ từ MapGet `E121685C:Local.Module.PhysicsForce`.
     - Pin `B` (Input): Nhận bước thời gian từ MapGet `E121685C:Local.Module.DeltaTime`.
     - Pin `C` (Input): Nhận vận tốc ban đầu từ MapGet `E121685C:Output.Module.Velocity`.
     - Pin `Result` (Output): Xuất vận tốc tức thời sau lực vào MapSet `AE3667BB4F6B816341E75F9D077FF90D:Output.Module.Velocity`.
       $$\vec{V}_{\text{force}} = \vec{V}_{\text{old}} + \vec{A}_{\text{force}} \cdot \Delta t$$

#### 2. Giải Tích Lực Cản Nhúng Sẵn (Embedded Drag Integration via `DragVelocity`)
- Solver gọi subroutine `DragVelocity` qua Function Call node `Drag` (GUID: `0690C93E434DFF4D84E5E3AB6FFCFD17`, Class: `NiagaraNodeFunctionCall`):
  - Nhận tham số từ MapGet (GUID: `C2CA3EDD4CE0F6F55D70FE9783D9957A`):
    - `Velocity`: $\vec{V}_{\text{force}}$ (đọc từ `Output.Module.Velocity` do MapSet `AE3667BB...` vừa cập nhật).
    - `AdvectionVelocity`: `Local.Module.AdvectionVelocity`.
    - `Drag`: `Local.Module.PhysicsDrag`.
    - `InverseMass`: `Local.Module.InverseMass`.
    - `IgnoreMass`: `Local.Module.DragIgnoreMass`.
    - `DeltaTime`: `Local.Module.DeltaTime`.
  - Kết quả đầu ra từ Pin `Output` nối đồng thời vào:
    - MapSet `8902643F48D48A829320AAA8A29F5FD7:Output.Module.Velocity` (cập nhật vận tốc sau cản).
    - Node `Subtract` (GUID: `AAF6558E40A31AA00D49D78D6D3E121E:A`) để tính delta vận tốc cản cho bộ giải xoay 6-DOF:
      $$\text{Local.Module.DragVelocity} = \vec{V}_{\text{drag}} - \vec{V}_{\text{force}}$$

#### 3. Khống Chế Tốc Độ & Gia Tốc (Velocity & Acceleration Clamping)
- **Thứ tự thực thi trong Parameter Map:**
  1. Vận tốc sau cản đi qua Static Switch `Clamp Velocity` (`7FD4C920...`) $\to$ ghi vào MapSet `F5BD01F6...:Output.Module.Velocity`.
  2. Luồng Parameter Map tiếp tục đi qua Static Switch `Limit Acceleration` (`2F6117C9...`) để kiểm soát gia tốc biến thiên $\Delta \vec{V} / \Delta t \le \text{AccelerationLimit}$.
  3. Kết quả đi ra Reroute Node `B1970809` $\to$ Reroute Node `49EDEB51`.

#### 4. Tích Phân Vị Trí Từ Vận Tốc Cuối Cùng (Position Update from Final Post-Clamping Velocity)
- **Bằng chứng độc lập về thứ tự tích phân:** Đồ thị chứng minh bước tích phân vị trí **hoàn toàn không** lấy vận tốc thô ban đầu hay vận tốc trung gian sau lực/cản, mà đọc trực tiếp từ Parameter Map sau khi đã đi qua cả Speed Clamp và Acceleration Limit:
  1. MapGet (GUID: `9F3D60AD459CB20AFC65618719FE70B0`):
     - Pin `Source`: Nhận từ Reroute Node `49EDEB51` (đặt hạ lưu của Static Switch `2F6117C9`).
     - Pin `Output.Module.Velocity`: Xuất vận tốc cuối cùng $\vec{V}_{\text{final}}$ sang Pin `A` của Node `Multiply` (`9A6C7937...`).
     - Pin `Local.Module.DeltaTime`: Xuất bước thời gian sang Pin `B` của Node `Multiply` (`9A6C7937...`).
     - Pin `Output.Module.Position`: Xuất vị trí hiện tại sang Pin `B` của Node `Add` (`4187262F...`).
  2. Node `Multiply` (GUID: `9A6C79374D16D6FFDBCDD79E28076A9C`, Class: `NiagaraNodeOp`):
     $$\Delta \vec{P} = \vec{V}_{\text{final}} \cdot \Delta t$$
  3. Node `Add` (GUID: `4187262F48483CA21CF95F9DC5AB96EC`, Class: `NiagaraNodeOp`):
     $$\vec{P}_{\text{new}} = \vec{P}_{\text{prev}} + \Delta \vec{P}$$
  4. MapSet (GUID: `FDC50C1D4A5EBD5A63D38A9B8F931DD4`): Ghi `Output.Module.Position`.
  5. Node `If` (GUID: `F132BBAC4B8C20FF4A07498D97CA4014`, Class: `NiagaraNodeIf`):
     - Pin `Condition`: Nhận `Module.Write to Intrinsic Properties` từ MapGet `94DF1568...`.
     - Pin `Position if True`: Nhận `Output.Module.Position` (vị trí mới vừa tích phân).
     - Pin `Position if False`: Nhận `Particles.Position` (vị trí cũ, bảo toàn nguyên vẹn nếu không ghi thuộc tính nội tại).
     - Pin `Velocity if True`: Nhận `Output.Module.Velocity` ($\vec{V}_{\text{final}}$).
     - Pin `Velocity if False`: Nhận `Particles.Velocity` (vận tốc cũ).
  6. MapSet (GUID: `EBDB44C14A0B77450AEBB883DD24C714`): Ghi nhận chính thức vào `Particles.Position` và `Particles.Velocity`.

#### 5. Tích Lũy Quãng Đường Di Chuyển (Distance Traveled)
- Subroutine Function Call `Direction and Length Safe 001` (GUID: `8E89CCE143DEBF5C7C2DBDA2A58A812F`): Đo độ dài bước dịch chuyển $\lVert \Delta \vec{P} \rVert$.
- Node `Add` (GUID: `52A94C0848C740F98ED30BB62751E257`, Class: `NiagaraNodeOp`):
  $$\text{Particles.DistanceTraveled}_{t+1} = \text{Particles.DistanceTraveled}_t + \lVert \Delta \vec{P} \rVert$$
- MapSet (GUID: `F76C12EC43569EC3A4F15590D67E7349`): Ghi `Particles.DistanceTraveled`.

#### 6. Bộ Giải Xoay 6-DOF (Rotational Sub-Solver)
- Kích hoạt qua Static Switch `Rotational Solver Is Enabled` (GUID: `CE392D3949C07A769144E9B26947458C`).
- Chuyển offset cản từ Local sang Simulation Space: Function Call `Multiply Vector with Quaternion` (GUID: `C45BFFCE4566273D82F153B57B20EF7C`).
- Tính mô-men cản xoay: Node `Cross` (GUID: `E8B14D70442E5B5F7B741EA42D2ED003`):
  $$\vec{\tau}_{\text{drag}} = \vec{r}_{\text{world}} \times (\text{Local.Module.DragVelocity} \times \text{Mass})$$
- Tích phân Quaternion xoay: Function Call `Apply Rotation Vector` (GUID: `376A6A6A41AFE5A5332DC0806BC3283A`).

#### 7. Dọn Dẹp Biến Tạm Cuối Lượt (Force & Drag Resets: Unlinked vs Literal Defaults)
- **Phân biệt Unlinked Pins với Literal Zero Defaults:**
  1. **Reset Ngoại Lực & Cản Tịnh Tiến (Linear Force & Drag Reset):**
     - Node `If` (GUID: `A4ABF20C4C13B8C0A5C9ABA9F1120008`, Class: `NiagaraNodeIf`):
       - Pin `Condition`: Nhận `Module.Write to Intrinsic Properties` từ MapGet `93D67B62...`.
       - Pin `ForceVector if True` & `Drag if True`: **Chân cắm để trống (Unlinked)** (`links: []`, `default_value: ""`). Chúng **không phải** chuỗi literal `"0.0"` lưu trong file JSON.
       - *Bằng chứng cơ chế Engine Default:*
         - `Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Private/NiagaraNodeIf.cpp:228, 234`: Hàm `UNiagaraNode::SetPinDefaultToTypeDefaultIfUnset` gán giá trị mặc định kiểu dữ liệu cho các pin này.
         - `Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Private/NiagaraHlslTranslator.cpp:10626-10638`: Trong `CompileInputPin`, khi chân cắm không nối dây (`LinkedPin == nullptr`), translator gọi `GraphBridge::GetPinVariable(Pin, true)` và `GetConstant(PinVar)`. Kiểu `Vector3f` và `NiagaraFloat` được phát sinh hằng số kiểu mặc định `float3(0,0,0)` và `0.0f` trong shader HLSL biên dịch.
       - Pin `ForceVector if False`: Nối từ MapGet `93D67B62:Transient.PhysicsForce` (bảo lưu giá trị cũ nếu không ghi nội tại).
       - Pin `Drag if False`: Nối từ MapGet `93D67B62:Transient.PhysicsDrag` (bảo lưu giá trị cũ).
     - MapSet (GUID: `4902812940E2584F0BDE75AA1467269C`): Ghi nhận giá trị reset từ Node `If` vào `Transient.PhysicsForce` và `Transient.PhysicsDrag`.
  2. **Reset Ngoại Lực Xoay & Cản Xoay (Rotational Force & Drag Reset):**
     - Node `If` (GUID: `166F82B54B3E349A6177CEAFAAFC1A53`, Class: `NiagaraNodeIf`):
       - Các chân `if True` tương tự là **unlinked pins** nhận Engine Type Default (vector không và float 0), chân `if False` nhận `Transient.PhysicsRotationalForce` và `Transient.PhysicsRotationalDrag`.
     - MapSet (GUID: `59ED6F5D443F2367DBC3D594C4DBD54E`): Ghi nhận giá trị reset vào `Transient.PhysicsRotationalForce` và `Transient.PhysicsRotationalDrag`.
  3. **Cờ Đánh Dấu Solver Xoay (`Transient.HasAppliedRotationalSolver`):**
     - MapSet (GUID: `FAD57B5F48C3746AA5B26181809710B9`):
       - Pin `Transient.HasAppliedRotationalSolver` **nhận trực tiếp giá trị boolean của tham số `Module.Write to Intrinsic Properties`** từ MapGet `5BF2CF8D41B830723BAC79BAFD8EC378`.
       - *Bản chất kỹ thuật:* Biến này **không bị gán cứng literal `true`**, mà phản ánh trực tiếp trạng thái của `Write to Intrinsic Properties`. Nếu ghi nội tại được kích hoạt (mặc định = true), cờ này mang giá trị true; nếu tắt, mang giá trị false.

---

---

#### Phân Tích Toán Học: Symplectic vs Stability & Giới Hạn Timestep
- **Phân biệt tính Symplectic với Tính Ổn Định (Stability):**
  - **Tính Symplectic:** Ma trận chuyển trạng thái bước tích phân $M$ luôn có $\det(M) = 1$ với mọi $\Delta t$, bảo toàn 2-form vi phân $\mathrm{d}x \wedge \mathrm{d}v$ trong không gian pha (bảo toàn diện tích pha). Tuy nhiên, **tính symplectic không đồng nghĩa với ổn định số học**.
  - **Tính Ổn Định:** Quỹ đạo chỉ bị chặn khi các trị riêng của $M$ là cặp số phức liên hợp nằm trên đường tròn đơn vị ($|\lambda| = 1$). Semi-Implicit Euler **không bảo toàn năng lượng thực $H$**, mà chỉ dao động quanh Hamiltonian bóng $\tilde{H} = H + \mathcal{O}(\Delta t)$ khi hệ thống nằm trong vùng ổn định.
- **Phạm vi áp dụng (Con lắc điều hòa tuyến tính $F = -kx$):**
  - Phân tích ổn định qua tần số dao động riêng $\omega = \sqrt{k/m}$ chỉ có giá trị cho **hệ tuyến tính**.
  - Với lực phi tuyến tính (như lực hút điểm $1/r^2$ khi $r \to 0$), hằng số Lipschitz cục bộ bùng nổ, bộ giải mất hoàn toàn bảo đảm ổn định và bắt buộc phải dùng rào chắn (Clamping/Damping/Sub-stepping).
- **Trường hợp tới hạn và phân kỳ ($\omega \Delta t$):**
  - **$\omega \Delta t < 2$:** Nghiệm phức $|\lambda| = 1$, dao động ổn định trên elip pha.
  - **Trường hợp tới hạn $\omega \Delta t = 2$:** Đa thức đặc trưng $\lambda^2 + 2\lambda + 1 = 0$ có nghiệm kép $\lambda = -1$. Khối Jordan xuất hiện số hạng tăng tuyến tính theo số bước ($n(-1)^n$), gây **mất ổn định cộng hưởng (Secular Growth)**.
  - **$\omega \Delta t > 2$:** Xuất hiện nghiệm thực $|\lambda| > 1$, simulation **nổ số học theo hàm mũ (Numerical Explosion)** chỉ sau vài frame.

---

### E. Bóc Tách Chi Tiết Subroutine `DragVelocity` (15 Nodes, Fully Cross-Referenced)

- **Object Path:** `/Niagara/Functions/Drag/DragVelocity.DragVelocity`
- **Bằng chứng kiểm tra thực nghiệm (Raw Dump):** `Evidence/Raw/DragVelocity_RawDump.json` (MD5: `5348b12c5b9868f73772d6a519f500f7`).
- **Thống kê:** 15 nodes, 39 pins, 0 custom HLSL, 0 subroutine con (`called_scripts: []`), `nodes_truncated: false`.

#### 1. 6 Chân Cắm Đầu Vào (Input Nodes):
| Tên Chân Cắm | Node GUID | Kiểu Dữ Liệu | Chức Năng Kỹ Thuật |
| :--- | :--- | :--- | :--- |
| `Velocity` | `F187DD5049B84E68F67670A5DD64A73C` | `Vector3f` | Vận tốc hiện tại trước khi cản ($\vec{V}$). |
| `AdvectionVelocity` | `13368B154AF547B41465DC965EEE21CA` | `Vector3f` | Vận tốc môi trường/dòng cuốn ($\vec{V}_{\text{adv}}$). |
| `Drag` | `150F758A416BAAD2636698A48DA01C17` | `NiagaraFloat` | Hệ số cản tuyến tính. |
| `InverseMass` | `D7419421408028105CFB57B1D8476118` | `NiagaraFloat` | Nghịch đảo khối lượng ($1/m$). |
| `IgnoreMass` | `9354669F448330DCF16EEE8428BE5D54` | `NiagaraBool` | Cờ bỏ qua khối lượng khi tính cản. |
| `DeltaTime` | `189FB59A40B12CC8DCA073B7C7B59614` | `NiagaraFloat` | Bước thời gian mô phỏng. |

#### 2. Luồng Xử Lý Từng Node & Rào Chắn Số Học (Node-by-Node Trace):
1. **Tính vận tốc tương đối với dòng cuốn:**  
   Node `Subtract` (GUID: `B18381274655CF4BA0D778A0B56BBBE3`):  
   $$\vec{V}_{\text{rel}} = \vec{V} - \vec{V}_{\text{adv}}$$  
   *(Comment bubble trên graph: "relative velocity to the advection")*.
2. **Tính hệ số cản có trọng số khối lượng:**  
   Node `Multiply` (GUID: `D4020DA344B72C0748A94CA2A008F7FF`):  
   $$\text{DragWithMass} = \text{Drag} \times \text{InverseMass}$$
3. **Rẽ nhánh theo cờ `IgnoreMass`:**  
   Node `Select` (GUID: `61E9E7FB44E6E2A3B1D019910E62E898`):  
   $$\text{SelectedDrag} = \begin{cases} \text{Drag} & \text{nếu } \text{IgnoreMass} == \text{true} \\ \text{DragWithMass} & \text{nếu } \text{IgnoreMass} == \text{false} \end{cases}$$
4. **Rào chắn chống đảo nghịch gia tốc cản (Max Clamp $\ge 0.0$):**  
   Node `Max` (GUID: `0E08C2ED4225625995B1B093DF9F7CA4`):  
   $$\text{EffectiveDrag} = \max(\text{SelectedDrag}, 0.0)$$  
   > [!IMPORTANT]
   > **Ý nghĩa số học của Node Max:** Nếu người dùng nhập hệ số cản âm ($\text{Drag} < 0$), công thức phân rã bán ẩn thông thường sẽ có mẫu số $< 1.0$ hoặc thậm chí triệt tiêu về $0$, biến lực cản thành lực gia tốc đẩy hạt văng ra xa với vận tốc phân kỳ. Node `Max` triệt tiêu hoàn toàn khả năng này bằng cách chặn dưới tại $0.0$.
5. **Tính lượng suy giảm phân rã trong bước thời gian:**  
   Node `Multiply` (GUID: `787B07BC4639D17490A18781E6196AA4`):  
   $$\text{DecayRate} = \text{EffectiveDrag} \times \Delta t$$
6. **Xây dựng mẫu số phân rã bán ẩn (Unconditionally Stable Denominator):**  
   Node `Add` (GUID: `E6A679734E8453E8F5F76980C6097956`, Pin B literal = `1.000000`):  
   $$\text{Denominator} = 1.0 + \text{DecayRate}$$  
   Vì $\text{EffectiveDrag} \ge 0$ và $\Delta t > 0$, $\text{Denominator} \ge 1.0$ luôn luôn được đảm bảo, mẫu số không bao giờ bằng 0.
7. **Phân rã vận tốc tương đối:**  
   Node `Divide` (GUID: `89CCB607454B9C26EA10BBB1EEB9EDA9`):  
   $$\vec{V}_{\text{decayed}} = \frac{\vec{V}_{\text{rel}}}{\text{Denominator}}$$  
   *(Comment bubble trên graph: "Scale relative velocity")*.
8. **Tái lập vận tốc tổng trong không gian mô phỏng:**  
   Node `Add` (GUID: `DE7B3B00476DFC525283C38F0F17C754`):  
   $$\vec{V}_{\text{out}} = \vec{V}_{\text{decayed}} + \vec{V}_{\text{adv}}$$
9. **Xuất kết quả:**  
   Node `Output Function` (GUID: `B70EDAEE475EAECA72637F85602F3DCC`, Pin: `Output`).

---

### F. Thứ Tự Ngăn Xếp & Tương Quan Với Collision (Stack Order & Collision Interaction)

- **Vị trí đối với các module lực (Đã đối chiếu 100%):**  
  Mọi module sinh lực (`GravityForce`, `PointAttraction`, `CurlNoiseForce`) bắt buộc phải đặt phía trên `Solve Forces and Velocity`. Nguyên nhân đã được xác nhận qua graph: `SolveForcesAndVelocity` đọc `Transient.PhysicsForce` rồi reset biến này về 0 ngay cuối lượt thực thi (Node `Map Set` GUID: `4902812940E2584F0BDE75AA1467269C`). Nếu đặt module lực bên dưới Solver, lực đó sẽ bị tồn đọng và trễ sang frame tiếp theo.
- **Xác minh thứ tự thực thi Solver – Collision (Bằng chứng chính thức từ Asset Metadata & C++):**  
  Trích xuất trực tiếp từ trường `Description` trong file asset gốc của Epic (`Engine/Plugins/FX/Niagara/Content/Modules/Collision/Collision.uasset`):
  > *"Important usage notes: This module must be placed immediately before a Solve Forces and Velocity module.*  
  > *Simulation stage usage: A Solve Forces and Velocity module should be placed at the end of particle update. This module can be placed in a simulation stage. The simulation stage should operate on particles and perform 1 iteration. A Solve Forces and Velocity module should be placed immediately after this module. That module's 'Write to Intrinsic Properties' Bool should be driven by [Transient]CollisionValid."*

  **Phân tích hai chế độ ngăn xếp thực tế (Stack Ordering Modes):**
  1. **Ngăn xếp đơn lẻ chuẩn (Single-Stage Particle Update):**  
     `Forces` $\to$ `Collision` $\to$ `SolveForcesAndVelocity`.  
     *Cơ chế:* Các module lực tính toán và dồn lực vào `Transient.PhysicsForce`. `Collision` đặt ngay trước Solver, đọc vận tốc hạt và `Transient.PhysicsForce` để ước lượng quỹ đạo chuyển dịch (đối chiếu độ dịch chuyển dự kiến với độ dịch chuyển do gia tốc ngoại lực qua Subtract node `96B7FA81...`). Khi va chạm xảy ra, `Collision` can thiệp đẩy hạt ra khỏi bề mặt, áp dụng xung phản xạ/ma sát, và **triệt tiêu `Transient.PhysicsForce` về 0** (Node If `A628618D...` với chân True để trống unlinked). Ngay sau đó, `SolveForcesAndVelocity` thực thi để tích phân các hạt tự do (hoặc tiếp nhận vận tốc đã thay thế) và ghi vào thuộc tính nội tại của hạt.
  2. **Ngăn xếp đa giai đoạn mô phỏng (Multi-Pass Simulation Stage):**  
     `ParticleUpdate: [Forces -> SolveForcesAndVelocity (Write Presolve = True)]` $\to$ `SimulationStage: [Collision -> SolveForcesAndVelocity (Write Intrinsic driven by CollisionValid)]`.  
     *Cơ chế:* Solver chạy cuối Particle Update để xuất snapshot `Particles.Presolve.PhysicsForce` và `Particles.Presolve.Velocity`. Trong simulation stage độc lập (1 iteration), `Collision` sử dụng dữ liệu presolve này để giải bài toán tiếp xúc, và một Solver thứ hai đặt ngay hạ lưu sẽ ghi nhận kết quả cuối cùng.

---

## 2. Module `Collision`

- **Object Path:** `/Niagara/Modules/Collision/Collision`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Collision/Collision.uasset`
- **Script Usage:** `ParticleUpdateScript`
- **Trạng thái nghiên cứu:** `explained` (Đã hoàn tất khép kín đệ quy 100% cây phân cấp phụ thuộc với `missing = 0`, đối chiếu toàn bộ 461 nodes của root và 26 subroutines; 54/54 targeted structural assertions PASS; giữ `runtime_verified = 0`).
- **Bằng chứng kiểm tra thực nghiệm (Raw Dumps):**
  - Đồ thị chính: `Evidence/Raw/Collision_RawDump.json` (MD5: `dd29f76b0fb1eeb7697efe87a7bfea0b`), 461 nodes, 1878 pins, 0 custom HLSL node, 30 static switches, 12 direct called scripts (`nodes_truncated: false`).
  - Subroutine cốt lõi cấp 1: `Evidence/Raw/CollisionQueryAndResponse_RawDump.json` (MD5: `f8bcb69b499318ba28b462cd39e17c2c`), 351 nodes, 1395 pins, 0 custom HLSL node, 14 static switches, 20 function calls.
  - Subroutines cấp 2 của CQR đã thu thập từ trước:
    1. `Evidence/Raw/SceneDepthTest_RawDump.json` (MD5: `8d8a106eaedef4c82bbafe6f563f307f`): 74 nodes, 205 pins.
    2. `Evidence/Raw/NiagaraDistanceFieldCollisions_RawDump.json` (MD5: `6d4400be75e5037cc6ab805c1c1fb9d0`): 24 nodes, 62 pins.
    3. `Evidence/Raw/PlaneSphereCollisionDetection_RawDump.json` (MD5: `3c24cafab82d611628c722cd354c719d`): 83 nodes, 234 pins.
    4. `Evidence/Raw/RandomizeCollisionNormals_RawDump.json` (MD5: `1edf8f7c9fbb85223736fba46980b522`): 24 nodes, 83 pins.
    5. `Evidence/Raw/ReflectVector_RawDump.json` (MD5: `3d964d2b5e6aafd5701f5786ead01c26`): 7 nodes, 18 pins.
- **Khép Kín Đệ Quy Phụ Thuộc Tự Động (Recursive Traversal: missing = 0):**
  - **Duyệt đệ quy theo tầng (BFS Traversal):** Sau khi thu thập 11 scripts thiếu ở đợt 1, thuật toán quét đệ quy tiếp tục phát hiện và thu thập 3 leaf utilities cấp 3: `SelectV4Channel`, `TransformBase`, `GetRandomInfo`.
  - **Kiểm tra phép hiệu sau từng đợt:**
    - Tổng số scripts độc nhất trong cây phân cấp của `Collision`: **27 scripts** (1 root + 26 subroutines).
    - Số script đã thu thập raw dump: **27 / 27 scripts**.
    - Số script thiếu (missing count): **`0`** (**`missing == 0`**).
  - **Danh mục 14 Raw Dumps bổ sung (11 đợt 1 + 3 đợt 2, 100% `nodes_truncated: false`):**
    1. `CalculateMeshRadius_RawDump.json`: 13 nodes, 42 pins, MD5 `9a790f798572a596c00d0db33bb8c610`.
    2. `CalculateRadiusFromSpriteSize_RawDump.json`: 10 nodes, 30 pins, MD5 `75de2b2f895aade18a3a47f3c6bac63d`.
    3. `DoOnce_fn_RawDump.json`: 19 nodes, 53 pins, MD5 `40b3759439eeaaa668096860076ddec1`.
    4. `PositionToVector_RawDump.json`: 11 nodes, 30 pins, MD5 `a7659ecbfe65dfcd573b11d5fcf469a2`.
    5. `TransformPosition_RawDump.json`: 14 nodes, 34 pins, MD5 `78bbcdbbaf0bdf43c7269836486400ec`.
    6. `TransformVector_RawDump.json`: 14 nodes, 34 pins, MD5 `3aad08a1e495a30a029b3644976a3ba3`.
    7. `ProjectVectorOnPlane_RawDump.json`: 10 nodes, 28 pins, MD5 `a34f78e1b6838681c433e4baff114c17`.
    8. `RandomRangeFloat_RawDump.json`: 17 nodes, 46 pins, MD5 `e9eb4d64169ea52ec9e724c30859c442`.
    9. `ExtractBasisVectorsFromQuaternion_RawDump.json`: 10 nodes, 34 pins, MD5 `39b221e7ad69bd69a5d31a0dcfab2bde`.
    10. `FindQuatBetween_RawDump.json`: 4 nodes, 8 pins, MD5 `642c477d59ca72e73152eca5b58ea9f4`.
    11. `CalculateA_VolumeTexturesDistanceFieldGradient_RawDump.json`: 57 nodes, 220 pins, MD5 `e6c830b1ffa55ce066b0b5939be08292`.
    12. `SelectV4Channel_RawDump.json`: 5 nodes, 17 pins, MD5 `5816999a0715cb9e0d16a8d672ea4e6d`.
    13. `TransformBase_RawDump.json`: 41 nodes, 121 pins, MD5 `0c3a88a4e8d3fe7fb2e26090ee5300ad`.
    14. `GetRandomInfo_RawDump.json`: 23 nodes, 75 pins, MD5 `79fb89617d98ae5280b5fe687ef0dd5b`.
  > Tổng số raw dump trên toàn hệ thống hiện là **29 dumps** (Solver: 8, Collision: 27, Shared: 6). Toàn bộ cây Collision đã khép kín 100%. Trạng thái `runtime_verified` được giữ nghiêm ngặt ở mức `0`.

---

### A. Chân Cắm Vào/Ra & Tham Số Cốt Lõi (Input/Output Parameters)

| Tên Pin | Kiểu | Mặc Định | Chức Năng |
| :--- | :--- | :--- | :--- |
| `Restitution` | `Float` | `0.5` | Hệ số phục hồi độ nảy $e \in [0.0, 1.0]$. |
| `Friction` | `Float` | `0.1` | Hệ số ma sát tiếp xúc $\mu \in [0.0, 1.0]$. |
| `Particle Radius` | `Float` | `10.0` | Bán kính hình cầu bao quanh hạt để kiểm tra va chạm ($\text{cm}$). |
| `Resting Threshold` | `Float` | `20.0` | Ngưỡng vận tốc ngắt nảy; dưới ngưỡng này hạt kích hoạt cơ chế dừng nghỉ (`RestCounter`). |
| `Collision Mode` | `Enum (Static Switch)` | `Scene Depth` | Phương pháp truy vấn va chạm (Scene Depth, Distance Field, Ray Tracing, Analytical Planes). |
| `Control Roll On Collision` | `Bool (Static Switch)` | `false` | Tính toán mô-men xoay lăn hạt trên bề mặt tiếp xúc khi va chạm. |
| `Age Colliding Particles` | `Bool (Static Switch)` | `false` | Cho phép cộng dồn tuổi (`Particles.Age`) nhanh hơn khi hạt va chạm. |

---

### B. Kiến Trúc 6 Giai Đoạn Tính Toán (6-Phase Computational Pipeline)

```mermaid
flowchart TD
    A["Phase 1: Collision Query & Detection<br/>(CPU Trace / GPU Scene Depth / Distance Field / Analytical Plane)"] --> B["Phase 2: Contact Kinematics & Restitution<br/>(ReflectVector & Restitution Removal Threshold)"]
    B --> C["Phase 3: Tangential Friction & Dynamic Deceleration<br/>(Normal Impulse in Newtons & Friction Stopping Clamp)"]
    C --> D["Phase 4: Penetration Resolution & Force Reset<br/>(Position Correction & PhysicsForce Zeroing)"]
    D --> E["Phase 5: Resting State & Jitter Elimination<br/>(RestCounter Accumulation & Velocity Zeroing)"]
    E --> F["Phase 6: Angular Roll Impulse & State Updates<br/>(Roll Cross Product & Collision Counter Increment)"]
```

#### Giai đoạn 1: Truy vấn va chạm & phát hiện tiếp xúc (Collision Query & Detection)
Module hỗ trợ 4 phương thức truy vấn chính qua Static Switch `GPUCollisionMethod` (GUID: `45C963904DB72DFD67352CA4CAA4C366`) và `CPUCollisionMethod` (GUID: `19DCA9924680CF6EA9BE1F8D91ACF93F`):
1. **CPU Ray Traced:** Gọi hàm nội bộ `Perform Collision Query Async CPU` (GUID: `2AD1AAAE48065877341D679A8ABBA7EF`) truy vấn `UNiagaraDataInterfaceCollisionQuery` của Chaos Physics. Cho phép lấy Physical Material và hỗ trợ va chạm 360 độ độc lập với camera.
2. **GPU Scene Depth Buffer:** Gọi subroutine `SceneDepthTest` (GUID: `652D542F4D686C91759083903EF0015B`, 74 nodes). Chiếu vị trí hạt lên Camera Screen Space, so sánh với Depth Buffer.
   - Hạt bị che khuất (occluded) được quản lý bởi switch `Module.KillOccludedParticles` hoặc cho phép sống qua `Module.AllowOffscreenDepthBufferParticlesToLive`.
3. **GPU Distance Field Collisions:** Gọi subroutine `NiagaraDistanceFieldCollisions 001` (GUID: `B01D4EF14170B9B7B6994FB7E17CD91C`, 24 nodes). Lấy mẫu Global Signed Distance Field (GlobalSDF) và tính gradient pháp tuyến bề mặt qua `CalculateA_VolumeTexturesDistanceFieldGradient` (GUID: `D5C04F184C1BE30AF42A3D9848C884FB`).
4. **Analytical Planes:** Gọi subroutine `PlaneSphereCollisionDetection` (GUID: `EE6BE74D42EB1AB6AA26ACA0AFDD35BB`, 83 nodes). Tính toán giao điểm hình học giải tích giữa mặt cầu bán kính $R$ và mặt phẳng $(\vec{P}_{\text{plane}}, \hat{N}_{\text{plane}})$, trích xuất chính xác `Time Elapsed To Collision` và `Remaining Time Post Collision`.

#### Giai đoạn 2: Động học tiếp xúc & Phục hồi độ nảy (Restitution Kinematics)
1. **Phản xạ vận tốc lý tưởng:**  
   Gọi subroutine `ReflectVector` (GUID: `53311A27446A0319E551BC9383325987`), thực hiện công thức phản xạ hình học:
   $$\vec{v}_{\text{refl}} = \vec{v} - 2(\vec{v} \cdot \hat{N})\hat{N}$$
   Ghi kết quả vào biến cục bộ `Local.Module.ModuleReflectedVelocity` tại MapSet GUID: `8484BE244D4C3CEB7A7D13947C18C300`.
2. **Áp dụng hệ số nảy $e$ (Restitution Scaling):**  
   Đồ thị trích xuất thành phần vận tốc phản xạ theo phương pháp tuyến:
   - Node Dot (GUID: `0D0673914E37FBCAE5C7FB8500ECF77F`, Class: `NiagaraNodeOp`, Title: `Dot`):
     - Pin `A`: Nhận từ `Transient.CollisionNormal` (MapGet `8332E2DC...`).
     - Pin `B`: Nhận từ `Local.Module.ModuleReflectedVelocity` (MapGet `8332E2DC...`).
     - Pin `Result`: $v_{n,\text{refl}} = \hat{N} \cdot \vec{v}_{\text{refl}}$, nối sang Pin `B` của Node Multiply `8276442B4FA88EEFA806ECA0DC68481B`.
   - Node One Minus GUID: `3C9768D746AC33F84E15AD9F22821E17`: $1.0 - e$ (với $e$ lấy từ `Transient.CollisionRestitution`).
   - Node Multiply GUID: `C00E64CB4D3D2D0EA6933DB51F939312`: $\vec{v}_{\text{damp}} = (\hat{N} \cdot v_{n,\text{refl}}) \cdot (1.0 - e)$.
   - Node Subtract GUID: `977F94ED48DC2E72A3310293A121F390`: $\vec{v}_{\text{res}} = (\vec{v}_{\text{refl}} + \vec{v}_{\text{friction}}) - \vec{v}_{\text{damp}}$.
3. **Cơ chế ngắt nảy do trọng lực (Restitution Removal Condition):**  
   Epic thiết kế cơ chế đặc thù loại bỏ độ nảy vi phân khi hạt trượt trên sàn:
   - Node Dot (GUID: `E45EF23A44262F681DE3A9B57AD19982`): Tính độ dịch chuyển vào bề mặt $(-\hat{N} \cdot \Delta \vec{x})$ từ `Local.Module.ModuleAttemptedMovementThisUpdate`.
   - Node Dot (GUID: `BF42E9F74338D10E6A0C1E8A40A6935B`): Tính độ dịch chuyển thuần túy do gia tốc ngoại lực $(-\hat{N} \cdot (\Delta t^2 \cdot \vec{a}))$.
   - Node Subtract (GUID: `96B7FA814B910032CFE290B3309763AD`, Class: `NiagaraNodeOp`, Title: `Subtract`, Comment: "compare velocity to acceleration"):
     - Pin `A`: Nhận từ Node Dot `E45EF23A...` (dịch chuyển dự kiến).
     - Pin `B`: Nhận từ Node Dot `BF42E9F7...` (dịch chuyển do ngoại lực gia tốc).
     - Pin `Result`: $\text{Diff} = (-\hat{N} \cdot \Delta \vec{x}) - (-\hat{N} \cdot (\Delta t^2 \cdot \vec{a}))$, nối thẳng sang Pin `A` của Node Less Than `98176324...`.
   - Node Less Than (GUID: `9817632444624E7558FD12AD901B35CD`, Pin B literal `0.100000` $\text{cm}$): Nếu chênh lệch nhỏ hơn $0.1\,\text{cm}$, kết luận gia tốc đâm vào bề mặt thuần túy do lực không đổi (như Gravity). Khi đó gán `Local.Module.ModuleRemoveRestitution = true` (MapSet GUID: `EB8466FE4F9A337247902AB080F6BD6F`), ép hệ số nảy về 0 và chuyển sang ma sát tĩnh/động.

#### Giai đoạn 3: Ma sát tiếp tuyến & Khống chế giật lùi (Tangential Friction & Clamping)
1. **Tính xung lực pháp tuyến theo Newton:**  
   - Node Function Call `Centimeter Meter Conversion 001` (GUID: `6A45C9F946785070F03DEB9BE257BD0C`): Đổi `Transient.CollisionVelocity` từ $\text{cm/s}$ sang $\text{m/s}$.
   - Nhân với khối lượng hạt $m$ (`Transient.Collision_ParticleMassReplacement`) và hằng số `-1.0` (Node Multiply GUID: `682BDD104ED311C4A40FD78066F236FB`).
   - Tích vô hướng với pháp tuyến $\hat{N}$ (Node Dot GUID: `C4097248467FAEABC014D1BC75C892B6`):
     $$F_N = - (m \cdot \vec{v}_{\text{m/s}}) \cdot \hat{N}$$
     Lưu vào `Local.Module.ModuleNormalForceInNewtons` (MapSet GUID: `172CFF504B56671575B004A27CEBB868`).
2. **Khống chế hiện tượng trượt quá đà (Overshoot Prevention):**  
   Nếu lực ma sát tác dụng quá lớn, nó có thể làm hạt đảo ngược hướng chuyển động tiếp tuyến trong 1 frame duy nhất:
   - Node Dot GUID: `2F3C8BFE451A241A8D03209EDD39F0D3` kiểm tra tích vô hướng giữa hướng vận tốc tiếp tuyến ban đầu và vận tốc sau khi trừ ma sát.
   - Node Less Than Or Equal GUID: `D79D83F640696A7B4FA31AAB1F29A359`: Nếu $\hat{t}_{\text{init}} \cdot \hat{t}_{\text{new}} \le 0$ (dấu hiệu đảo hướng):
     - Node If GUID: `D1E11DF34140D5CC734887972C6EBFF6` kích hoạt nhánh True: Thay vì dùng $\mu F_N$, module ép lực ma sát bằng chính xác xung lực hãm dừng hoàn toàn:
       $$\vec{F}_{\text{stop}} = - m \cdot \frac{\vec{v}_t}{\Delta t}$$
     - Nhờ đó, hạt dừng hẳn trên phương tiếp tuyến thay vì bị rung giật ngược chiều.
   - Chuyển đổi gia tốc ma sát ngược về $\text{cm/s}$ qua `Centimeter Meter Conversion 004` (GUID: `33C69A60493E04F29DB50ABD6538CCD5`) và lưu vào `Local.Module.ModuleFrictionForceVelocityVector` (MapSet GUID: `1027DFC6412B7C37B41A04AB63E98F2E`).

#### Giai đoạn 4: Cập nhật vị trí xuyên thấu & Reset lực (Penetration & Force Zeroing)
1. **Triệt tiêu lực ngoại lai khi va chạm:**  
   Node If GUID: `A628618D418BBC048AB37AA3CFC7EA4E` kiểm tra điều kiện va chạm hợp lệ (`Transient.CollisionValid` AND $\vec{v} \cdot \hat{N} < 0$):
   - Khi va chạm xảy ra: `Velocity` được gán bằng `Local.Module.ModuleReflectedVelocityWithFrictionApplied`. Đồng thời chân `physics force if True` không nối dây (nhận giá trị Type Default `float3(0, 0, 0)`), triệt tiêu hoàn toàn lực tác động trong frame tiếp xúc.
   - Khi không va chạm: Bảo toàn nguyên vẹn `Transient.Collision_ParticleVelocityReplacement` và `Transient.PhysicsForce`.
   - Kết quả ghi vào Parameter Map tại MapSet GUID: `337EDC1A45FE676ED25C69BFD48ECD86`.
2. **Cập nhật tọa độ hạt chống xuyên thấu:**  
   Node If GUID: `A74333EF4439B0C592B0B1A85B66E212` chọn vị trí tiếp xúc `Transient.CollisionParticleWorldPosition` (đẩy hạt ra khỏi bề mặt vật cản) ghi vào `Transient.Collision_ParticlePositionReplacement` (MapSet GUID: `D141A84E4A35C5C4F69292A20924F722`).
3. **Ghi đè vào biến chính thức của hạt:**  
   Trong đồ thị cha `Collision`, MapSet GUID: `F9E7B86644037E3B7C250C85B9E9E1F2` chính thức ghi đè:
   $$\text{Particles.Position} = \text{Transient.Collision_ParticlePositionReplacement}$$
   $$\text{Particles.Velocity} = \text{Transient.Collision_ParticleVelocityReplacement}$$

#### Giai đoạn 5: Cơ chế dừng nghỉ & Chống rung lắc (Resting State & Anti-Jitter)
Khi vận tốc hạt giảm xuống dưới `Resting Threshold` (Mặc định `20.0` $\text{cm/s}$):
1. **Tích lũy RestCounter:**  
   Node Op Add GUID: `489D6F8E4475F1C01254EA8E766BA354` cộng dồn bước đếm và lưu vào `Particles.RestCounter` tại MapSet GUID: `F9E7B86644037E3B7C250C85B9E9E1F2`.
2. **Khóa trạng thái dừng (Rest Lock):**  
   Node Logic OR GUID: `0F228569416A3F7AC2A77B8591403B6C` kiểm tra ngưỡng tick nghỉ hoặc biến cờ `Module.ManuallyEnterRest`. Nếu thỏa mãn, đặt `Transient.CollisionIsResting = true`.
3. **Đóng băng vận tốc:**  
   Node If GUID: `5E7E4198461CE667C8DFDFB1B5DB62B4` ("Pause the particle if it's resting") ngắt toàn bộ vận tốc tích phân, giữ hạt nằm im hoàn toàn trên bề mặt mà không tiêu tốn thêm tài nguyên xử lý phản xạ.

#### Giai đoạn 6: Tính toán lăn tự nhiên & Đếm số lần nảy (Roll & Counters)
1. **Đếm số lần va chạm:**  
   Node If GUID: `A12EB47945A00F3A010C22B7143A9837` kiểm tra nếu `CollisionValid == true`, kích hoạt Node Add GUID: `BC05D4C047A0300A9D5DC79A16155237` cộng thêm `1` vào `Particles.Number Of Collisions` tại MapSet GUID: `740513CE4D4EB8D33691599359336AC9`.
2. **Mô-men xoay lăn hạt (`Control Roll On Collision`):**  
   Khi bật Static Switch GUID: `FC4F127D451BA39CF31AA0B722A44F0D`, đồ thị tính toán vận tốc góc lăn từ tích có hướng giữa pháp tuyến tiếp xúc và vận tốc tiếp tuyến chia cho bán kính hạt:
   $$\vec{\omega}_{\text{roll}} = \frac{\hat{N} \times \vec{v}_t}{R}$$
   Node If GUID: `60A1B23C42FCC7A5EA751B8EA198A2E5` cập nhật giá trị này vào `Particles.RotationalVelocity` tại MapSet GUID: `C148C312408A13D45F6DABAAE469E5F6`.
3. **Định hướng Mesh theo mặt tiếp xúc:**  
   Node If GUID: `CD54012B4B0E277001D02EBC9CAD757D` cập nhật `Particles.MeshOrientation` tại MapSet GUID: `CFFE1A0C4F771A4571C52396AC326717`.
4. **Cộng dồn tuổi hạt (`Age Colliding Particles`):**  
   Node If GUID: `10D3A9794B303D00CE7F0283DF04BA9D` cập nhật `Particles.Age` tại MapSet GUID: `F3B0C967461F20FAD51384AF167E7D39`.

---

### C. Ma Trận Static Switches Cốt Lõi (Core Static Switches Matrix)

| Script | Switch GUID | Tên Tham Số Switch | Các Nhánh / Lựa Chọn | Chức Năng Kỹ Thuật |
| :--- | :--- | :--- | :--- | :--- |
| `Collision` | `579CC1FE490970471410459443C78FC7` | `Emitter.SimulationTarget` | `CPUSim` / `GPUCompute Sim` | Tách luồng biên dịch cho CPU và GPU emitter. |
| `Collision` | `076054FA484A20C64B6FBDA3E1A3EAC2` | `CPU Collision Type` | `Ray Traced` / `Analytical Planes` | Chọn cơ chế dò vật lý trên CPU. |
| `Collision` | `40767D524662197EE543E39A5BE7FED0` | `GPU Collision Type` | `Depth Buffer` / `Distance Fields` / `Ray Traced` / `Analytical Planes` | Chọn cơ chế lấy mẫu va chạm trên GPU. |
| `Collision` | `FC4F127D451BA39CF31AA0B722A44F0D` | `Control Roll On Collision` | `true` / `false` | Bật/tắt tính năng tính mô-men xoay lăn hạt. |
| `Collision` | `84E57E1041EA9E3519310F9C10F65EAD` | `Age Colliding Particles` | `true` / `false` | Cho phép tăng tuổi hạt khi va chạm. |
| `Collision` | `2F4AD0B2403427B9BA12B48115274531` | `KillOnCollision` | `true` / `false` | Tiêu hủy hạt ngay lập tức tại thời điểm va chạm. |
| `Collision` | `63102EC548B7E9D11FF082A8C6520E8F` | `Kill Offscreen Particles` | `true` / `false` | Tiêu hủy hạt rơi ra ngoài khung nhìn của Scene Depth. |
| `CQR` | `45C963904DB72DFD67352CA4CAA4C366` | `GPUCollisionMethod` | 4 phương thức GPU | Điều phối đồ thị con xử lý va chạm GPU tương ứng. |
| `CQR` | `9006E09E484F8217ACE6A38F73DC8B9F` | `UseSimpleFriction` | `true` / `false` | Chuyển đổi giữa ma sát đơn giản và hệ thống ma sát tĩnh/động kết hợp. |
| `CQR` | `FEF159B54E52A167C2584686BB9C6C2C` | `TraceAlongTheForceVector` | `true` / `false` | Bắn tia thăm dò theo hướng véc-tơ lực thay vì chỉ theo vận tốc. |

---

### D. Numerical Edge Cases & Hiện Tượng Xuyên Thấu (Tunnelling & Sub-stepping)

- **Hiện tượng Tunnelling:**  
  Xảy ra khi hạt có vận tốc cực lớn: $\lVert \vec{V} \rVert \cdot \Delta t > \text{Bề dày vật cản}$. Hạt sẽ bước qua chướng ngại vật trong đúng 1 frame duy nhất mà không ghi nhận bất kỳ giao điểm nào trên Screen Depth hay Collision Query.
- **Biện pháp xử lý production:**  
  1. **Sub-stepping:** Tăng số bước chia nhỏ (`Sub-Steps`) trong Emitter Properties để giảm $\Delta t$.
  2. **Swept Tracing trên CPU:** Dùng `Ray Traced` collision trên CPU Emitter để tạo khối bao quét qua toàn bộ quãng đường hạt di chuyển trong frame.
  3. **Analytical Collision Planes:** Với các bề mặt phẳng cố định (như mặt đất, sàn dung nham), sử dụng tùy chọn `Analytical Planes` để tính nghiệm giải tích thời gian chạm mặt phẳng (`Time Elapsed To Collision`), loại bỏ hoàn toàn nguy cơ xuyên thủng.

---

## 3. Module `Kill Particles`

- **Object Path:** `/Niagara/Modules/Update/Lifetime/KillParticles`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Update/Lifetime/KillParticles.uasset`
- **Script Usage:** `ParticleUpdateScript`
- **Trạng thái nghiên cứu:** `explained` (Đã đối chiếu thực nghiệm toàn bộ đồ thị 6 nodes, 19 pins qua active MCP session; khép kín 100% không phụ thuộc subroutines ngoài; 5 targeted structural assertions PASS; giữ `runtime_verified = 0`).
- **Bằng chứng kiểm tra thực nghiệm (Raw Dump):**
  - File dữ liệu thô: `Evidence/Raw/KillParticles_RawDump.json`
  - Chỉ số kiểm toán: `node_count`: 6 nodes, `returned_pin_total`: 19 pins, `custom_hlsl_node_count`: 0, `nodes_truncated`: **`false`**, `called_scripts`: `[]`.
  - Dấu vân tay đồ thị: MD5 `c79a7382700de9f18cf069eafec0dd1f`.

---

### A. Cấu Trúc Đồ Thị & Bóc Tách Chân Cắm (Graph & Pin Linkage Breakdown)

Đồ thị gồm chính xác 6 nodes liên kết theo luồng tham số chuẩn (Parameter Map Flow):

```mermaid
flowchart LR
    InputMap["InputMap\n2B45B5F2"] --> Reroute["Reroute Node\n74350C1A"]
    Reroute --> MapGet["Map Get\n4BE40DD1\n(Module.Kill Particles,\nDataInstance.Alive)"]
    Reroute --> MapSet["Map Set\nAAF4A4F3"]
    MapGet -->|"Condition"| IfNode["Node If\n52426E99"]
    MapGet -->|"bool if False"| IfNode
    Unlinked["Unlinked (Engine Type Default = false)"] -.->|"bool if True"| IfNode
    IfNode -->|"bool (result)"| MapSet
    MapSet -->|"OutputMap"| OutputModule["Output Module\nB70EDAEE"]
```

1. **Node `InputMap` (GUID: `2B45B5F243A8A69A63BBD0B999312CF7`, Class: `NiagaraNodeInput`):**
   - Pin `Input`: Xuất Parameter Map từ đầu ngăn xếp sang Reroute Node.
2. **Node `Reroute` (GUID: `74350C1A415C50191CF7C19F0794B469`, Class: `NiagaraNodeReroute`):**
   - Tách nhánh luồng Parameter Map thành 2 đường: một đường vào MapGet đọc tham số, một đường vào MapSet làm thân chứa dữ liệu ghi đè.
3. **Node `Map Get` (GUID: `4BE40DD142F1EA9A2E6A5A96B7D11D42`, Class: `NiagaraNodeParameterMapGet`):**
   - Pin `Module.Kill Particles`: Đọc tham số boolean điều khiển kích hoạt tiêu hủy (mặc định = `false`).
   - Pin `DataInstance.Alive`: Đọc thuộc tính sống hiện tại của hạt từ cấu trúc dữ liệu thể hiện.
4. **Node `If` (GUID: `52426E9941F2F0D1E5505B86F87F6840`, Class: `NiagaraNodeIf`):**
   - Pin `Condition`: Nhận từ `Module.Kill Particles`.
   - Pin `bool if True`: **Chân cắm để trống (Unlinked pin)** (`links: []`, `default_value: ""`).  
     *Cơ chế Engine Default:* Tương tự như cơ chế reset lực trong Solver và Collision, translator HLSL (`NiagaraHlslTranslator.cpp:10626-10638`) tự động phát sinh hằng số kiểu mặc định `false` cho pin boolean chưa nối dây. Khi `Condition == true`, giá trị xuất ra là `false`.
   - Pin `bool if False`: Nhận từ `DataInstance.Alive` (Pin của MapGet). Nếu `Condition == false`, hạt bảo toàn nguyên vẹn trạng thái sống trước đó.
   - Pin `bool` (Output Result): Xuất kết quả cờ sống mới.
5. **Node `Map Set` (GUID: `AAF4A4F34C72C0DBD9B765B862231DF0`, Class: `NiagaraNodeParameterMapSet`):**
   - Pin `DataInstance.Alive`: Nhận kết quả từ Node `If` để cập nhật lại thuộc tính sống của hạt vào Parameter Map.
   - Pin `Dest`: Định tuyến Parameter Map đã cập nhật sang Output Module.
6. **Node `Output Module` (GUID: `B70EDAEE475EAECA72637F85602F3DCC`, Class: `NiagaraNodeOutput`):**
   - Tiếp nhận luồng Parameter Map cuối cùng từ MapSet, hoàn tất vòng đời tính toán của module.

---

### B. Bản Chất Toán Học & Cơ Chế Cập Nhật Cờ `DataInstance.Alive`

*   **Công thức Logic Boolean (Đã xác minh cấu trúc đồ thị 100%):**
    $$\text{DataInstance.Alive}_{\text{new}} = \begin{cases} \text{false} & \text{khi } \text{Module.Kill Particles} == \text{true} \\ \text{DataInstance.Alive}_{\text{prev}} & \text{khi } \text{Module.Kill Particles} == \text{false} \end{cases}$$
    Hay biểu diễn đại số mệnh đề:
    $$\text{DataInstance.Alive}_{\text{new}} = \text{DataInstance.Alive}_{\text{prev}} \land \neg(\text{Module.Kill Particles})$$

*   **Phân định ranh giới giữa Cơ Chế Đồ Thị và Diễn Giải Runtime:**
    1. **Phạm vi đã chứng minh từ đồ thị (Graph Proven):**
       - Đồ thị `KillParticles` thuần túy thực hiện đọc `DataInstance.Alive` và ghi đè giá trị mới qua Node `If` (`52426E9941F2F0D1E5505B86F87F6840`) và MapSet (`AAF4A4F34C72C0DBD9B765B862231DF0`).
       - Trong bản thân đồ thị không tồn tại bất kỳ node giải phóng bộ nhớ hay câu lệnh trực tiếp nào thu hồi tài nguyên VRAM.
    2. **Diễn giải tầng Runtime Engine (Chưa chứng minh qua telemetry - `runtime_verified = 0`):**
       - Việc cờ `DataInstance.Alive == false` sau đó được bộ điều phối C++ (`FNiagaraDataBuffer`) hoặc shader GPU xử lý ra sao (ví dụ: SIMD Stream Compaction để dồn mảng hạt sống, bỏ qua hạt chết khi Render Dispatch, hoặc thời điểm thực tế giải phóng/tái cấp phát bộ nhớ buffer) là hành vi thuộc tầng Runtime Engine.
       - Hành vi này **chưa được đo đạc hay kiểm chứng bằng telemetry readback** trong phạm vi kiểm toán đồ thị uasset hiện tại. Do đó, cấm đồng nhất việc gán `Alive = false` trong graph với việc lập tức "giải phóng VRAM".

---

### C. Tình Huống Kỹ Thuật Production & Vị Trí Ngăn Xếp

1. **Khống chế Bounding Box / Kill Volume:** Tiêu hủy hạt rơi xuống dưới đáy vực hoặc sàn chơi (`Position.z < MinimumZ`).
2. **Khống chế Số Lần Nảy (Max Bounces):** Kết hợp với `Collision`: khi `Particles.Number Of Collisions >= MaxBounces` thì kích hoạt `KillParticles`.
3. **Tiêu hủy khi tàng hình (Zero Alpha Optimization):** Khi màu Alpha của hạt đã suy giảm về $\le 0.001$ qua module `ScaleColor` hoặc `Color`, kích hoạt `KillParticles` ngay lập tức để tiết kiệm chi phí tích phân trong Solver và loại bỏ hoàn toàn overdraw.
4. **Vị trí ngăn xếp tối ưu:** Nên đặt `KillParticles` **trước** `SolveForcesAndVelocity` trong Particle Update nếu muốn tránh tính toán lực và tích phân vô ích cho những hạt sắp chết trong frame đó.

---

## 4. Liên Kết Kiến Thức
- Nhóm module lực: [[03_VelocityAndForcesModules.md]]
- Giao tiếp truy vấn va chạm C++: [[02_GeometrySamplingInterfaces.md]]
- Bảng kiểm kê tài sản: [[Inventory.json]]
