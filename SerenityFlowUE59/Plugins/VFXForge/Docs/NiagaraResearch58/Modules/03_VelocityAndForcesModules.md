# Bóc Tách Chi Tiết Nhóm Module Vận Tốc và Lực (Velocity & Forces Modules)

> **Phiên bản engine đối chiếu:** Unreal Engine `5.8.3`  
> **Source code đối chiếu:**  
> - `Engine/Plugins/FX/Niagara/Content/Modules/Spawn/Velocity/AddVelocity.uasset`  
> - `Engine/Plugins/FX/Niagara/Content/Modules/Update/Forces/GravityForce.uasset`  
> - `Engine/Plugins/FX/Niagara/Content/Modules/Update/Forces/Drag.uasset`  
> - `Engine/Plugins/FX/Niagara/Content/Modules/Update/Forces/V2/CurlNoiseForce.uasset`  
> - `Engine/Plugins/FX/Niagara/Content/Modules/Update/Forces/PointAttraction.uasset`  

---

## 1. Module `Add Velocity`

- **Object Path:** `/Niagara/Modules/Spawn/Velocity/AddVelocity.AddVelocity`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Spawn/Velocity/AddVelocity.uasset`
- **Asset Script Usage:** `Module` (`ENiagaraScriptUsage::Module` trong uasset metadata)
- **Target Simulation Stages:** `Particle Spawn` (chủ đạo để gán vận tốc ban đầu) hoặc `Particle Update` (khi cần xung lực tức thời theo sự kiện).
- **Trạng thái nghiên cứu:** `explained` (Khép kín 100% đồ thị qua Live MCP session, `missing == 0` qua 21 scripts trong cây đệ quy).
- **Bằng chứng thực nghiệm (Raw Dump):** [`Evidence/Raw/AddVelocity_RawDump.json`](../Evidence/Raw/AddVelocity_RawDump.json) (65 nodes, 314 pins, MD5: `f63693455971ad60e61c0dd5b9e6fd0c`, `nodes_truncated: false`, 6 structural assertions PASS trong Suite 20 `add_velocity_logic`, 19 mutation assertions PASS trong Suite 17 `mutation_and_negative_tests`).
- **Subroutines phụ thuộc:** 20 scripts phụ thuộc trực tiếp và gián tiếp (bao gồm 3 subroutine mới: [`CalculateRandomUnitVector`](../Evidence/Raw/CalculateRandomUnitVector_RawDump.json) [38 nodes], [`DistanceBasedFalloff`](../Evidence/Raw/DistanceBasedFalloff_RawDump.json) [16 nodes], [`NormalizeDistanceRange`](../Evidence/Raw/NormalizeDistanceRange_RawDump.json) [14 nodes]), 100% `nodes_truncated: false`, `missing == 0`.

### A. Chân Cắm Vào/Ra & Tham Số Mặc Định (AV-01, AV-02, AV-04, AV-05, AV-06)
1. **MapGet `5A9C28F64737776A446D0AAF97108BFA` (Giai đoạn cộng vận tốc cuối):**
   - `Local.Module.TransformedVector` (`Vector3f`): Vector vận tốc thành phần đã qua chuyển đổi tọa độ và tỷ lệ tốc độ (mặc định `'0.000,0.000,0.000'`).
   - `Particles.Velocity` (`Vector3f`): Đọc vận tốc hiện hữu từ upstream.
2. **MapGet `DFAF618B40F590610C424AAE56B207DC` (Nhánh Linear Mode):**
   - `Module.Velocity` (`Vector3f`): Vector vận tốc tuyến tính, unlinked literal default `'0.000,0.000,50.000'` $\text{cm/s}$ (mặc định bay lên dọc trục Z với tốc độ 50 cm/s).
   - `Module.Velocity Speed Scale` (`NiagaraFloat`): Hệ số nhân tốc độ tuyến tính, unlinked literal default `'1.000000'`.
3. **MapGet `C52402254ADA782FEAF6EAB14849EB52` (Nhánh In Cone Mode):**
   - `Module.Cone Axis` (`Vector3f`): Trục định hướng nón phát xạ.
   - `Module.Cone Angle` (`NiagaraFloat`): Góc mở của nón, literal default `'45.000000'` (độ).
   - `Module.Velocity Speed Scale` (`NiagaraFloat`): Hệ số nhân tốc độ nón, literal default `'0.700000'`.
   - `Module.Cone Distribution` (`NiagaraFloat`): Chế độ phân bố bề mặt/thể tích nón.
4. **MapGet `0F0CAACD43603D12CE50BCB6A05EBC9D` (Nhánh From Point Mode):**
   - `Module.Velocity Origin` (`Vector3f`): Vị trí tâm phát xạ ly tâm.
   - `Module.Origin Offset` (`Vector3f`): Độ dời tâm cục bộ.
5. **MapGet `FDA28B714799B5051FCE8CAE392B2323` (Nhánh Transform Stack Rotation):**
   - `Module.Rotation Coordinate Space` (`ENiagaraCoordinateSpace`): Không gian tham chiếu xoay, unlinked literal default `'Local'`.
   - `Module.Rotation Quaternion` (`Quat4f`): Quaternion xoay, unlinked literal default `'0.000,0.000,0.000,1.000'`.
   - *Giới hạn cấu trúc của raw dump:* Trong C++ engine (`NiagaraNodeParameterMapGet.cpp`), việc map giữa output pin và default pin được thực hiện qua cấu trúc nội bộ `TMap<FGuid, FGuid> PinOutputToPinDefaultPersistentId`. Dump JSON của MCP không serialize map này. Do đó, việc xác thực default pin trong audit đồ thị tĩnh được thực hiện bằng cách đối chiếu hướng (`direction == 'input'`), kiểu dữ liệu khớp chính xác (`niagara_type`), trạng thái không nối dây (`len(links) == 0`), và giá trị literal default.

### B. Cơ Chế Cộng Vận Tốc Tích Lũy (Additive Accumulation) & Đơn Vị Đo (AV-01)
- **Toán tử Add `43503C5A4CAA49F30B5E1B919BAF89C1`:**
  - Pin A: Nhận `Local.Module.TransformedVector` (từ MapGet `5A9C28F6`).
  - Pin B: Nhận `Particles.Velocity` (từ MapGet `5A9C28F6`).
  - Result: $\vec{V}_{\text{final}} = \vec{V}_{\text{prev}} + \vec{V}_{\text{transformed}}$.
- **Bản chất kỹ thuật quan trọng:**
  - **Module có tính chất CỘNG DỒN (ADDITIVE):** Module không bao giờ ghi đè triệt tiêu vận tốc upstream. Nếu trước `AddVelocity` hạt đã nhận vận tốc từ các module khác (ví dụ `InheritVelocity`, module vận tốc phụ, hoặc tích phân từ Solver ở tick trước), `AddVelocity` bảo lưu hoàn toàn và cộng dồn vector mới.
  - **Đơn vị đo:** $\text{cm/s}$ trong không gian mô phỏng (`Simulation Space`).
  - **Hoàn toàn KHÔNG tự nhân `Engine.DeltaTime`:** Khác với các Force module (như `GravityForce` hay `PointAttraction` chỉ ghi lực $\vec{F}$ vào `Transient.PhysicsForce` rồi để Solver tích phân $\vec{a} \cdot \Delta t$), `AddVelocity` cộng trực tiếp vector gia lượng $\Delta \vec{v}$ vào vận tốc hiện tại ($\vec{v}_{\text{new}} = \vec{v}_{\text{old}} + \Delta \vec{v}$) ở mỗi lần module được thực thi.
    - Khi đặt trong `Particle Spawn`, đây là xung vận tốc ban đầu tức thời hợp lệ (instantaneous initial impulse).
    - Khi chạy lặp liên tục trong `Particle Update`, việc cộng trực tiếp $\Delta \vec{v}$ mỗi tick mà **không tự nhân `DeltaTime`** sẽ khiến tổng biến thiên vận tốc theo thời gian là $\sum \Delta \vec{v} = \Delta \vec{v} \cdot \text{FPS}$, dẫn đến **sự phụ thuộc vào tốc độ khung hình (framerate dependent)**.
  - **Hoàn toàn KHÔNG đọc `Particles.Mass`:** Vận tốc tăng thêm độc lập với khối lượng hạt (không áp dụng định luật $F = m \cdot a$ chia cho khối lượng).

### C. Kiến Trúc Dual Static Switch & 3 Chế Độ Vận Tốc (AV-02, AV-03, AV-04, AV-05, AV-06)
Module sử dụng cấu trúc **2 tầng Static Switch (Velocity Mode)** độc lập để tối ưu hóa quá trình biên dịch phẳng (flattened graph compilation):

1. **Static Switch 1 (`976D1DDF470D30C9732113B11D481CF9` - Pre-Rotation Switch):**
   - Gom 2 nhánh tính toán vận tốc cơ sở là `Linear` và `In Cone`:
     - Nhánh `Linear` (AV-02): Nhận từ MapSet `A0DB3D34` sau khi Multiply `90C7E4EF` nhân `Module.Velocity` $\times$ `Speed Scale`.
     - Nhánh `In Cone` (AV-04): Nhận từ MapSet `05EFA7DC` sau khi Function Call `Direction and Length Safe 794F87DB` chuẩn hóa `Cone Axis` (fallback literal `(1,0,0)`, threshold literal `1e-5`), `Calculate Random Point in Cone Sphere Intersection E62A8E04` lấy mẫu điểm, và Select `32475C93` chọn vector theo distribution.
   - Đầu ra của Switch 1 được chuyển thẳng vào Function Call `Transform Stack Rotation 86E076D6` (AV-06) để xoay vector theo hướng Emitter/Owner và cam kết vào MapSet `61459B46`.
2. **Static Switch 2 (`CBE891014B83DC448ED78A838EEE37B3` - Post-Rotation Switch):**
   - Gom kết quả giữa vector đã qua xoay và vector hướng tâm:
     - Nhánh `Linear` & `In Cone`: Nhận vector đã xoay từ MapSet `61459B46`.
     - Nhánh `From Point` (AV-05): Nhận vector hướng tâm từ MapSet `ABB4182E`.
   - *Cơ sở kiến trúc:* Chế độ `From Point` bỏ qua bước `Transform Stack Rotation` vì vector hướng tâm được tính trực tiếp từ vị trí của hạt và tâm phát xạ trong Simulation Space ($\vec{P}_{\text{particle}} - \vec{P}_{\text{origin}}$), nên đã phản ánh đúng hướng 3D trong không gian mô phỏng, không cần xoay thêm theo hệ tọa độ của Emitter.
3. **Chi tiết Nhánh `From Point` (AV-05):**
   - Function Call `Transform Vector 03CEE613`: Biến đổi `Origin Offset` sang `Simulation Space` với `Apply Scale = false`.
   - Add `574F29E5`: Cộng `Velocity Origin + Transformed Offset` để xác định tâm phát xạ `End Position`.
   - Function Call `Calculate Random Unit Vector 0CF57344`: Sinh vector đơn vị ngẫu nhiên 3D cung cấp vào chân `Fallback Vector` của `Distance Based Falloff FF2DFEE8`.
   - Function Call `Distance Based Falloff FF2DFEE8`: Tính khoảng cách và trả về vector hướng chuẩn hóa `Normalized Vector Between Positions`. Tỷ lệ tốc độ suy giảm được nội suy qua:
     $$\text{Speed} = \text{Lerp}(\text{FarSpeed}, \text{NearSpeed}, d_{\text{norm}}^{\max(\text{Exponent}, 10^{-5})})$$
   - Multiply `A01667F2`: Nhân vector hướng với tốc độ tính được và cam kết vào MapSet `ABB4182E:Local.Module.TransformedVector`.

### D. Failure Modes & Bẫy Kỹ Thuật (Failure Modes & Gotchas)
- **Hạt nằm chính xác tại tâm phát xạ trong From Point:** Nếu hạt sinh ra tại đúng tọa độ của tâm ($d = 0$), hàm `Distance Based Falloff` không thể chuẩn hóa $\vec{\Delta} / 0$. Thay vì sinh lỗi chia cho 0 (`NaN`) hoặc đứng yên, Function Call `Calculate Random Unit Vector 0CF57344` cấp sẵn `Fallback Vector` ngẫu nhiên 3D, giúp hạt tức thời văng ra theo một hướng ngẫu nhiên đồng đều.
- **Trục nón bằng Vector 0 trong In Cone:** `Direction and Length Safe 794F87DB` có literal fallback `(1.0, 0.0, 0.0)` và ngưỡng bảo vệ $10^{-5}$ (`0.000010`). Nếu người dùng vô tình truyền trục `(0, 0, 0)`, module tự động phục hồi trục bay theo chiều dương trục X thay vì nổ `NaN`.
- **Phụ thuộc Framerate khi đặt lặp trong Particle Update:** Do `AddVelocity` cộng $\Delta \vec{v}$ trực tiếp mỗi lần thực thi mà **không tự nhân `DeltaTime`**, module không bảo đảm tính độc lập với frame rate khi chạy liên tục trong `Particle Update`. Nếu đặt module trong stage này mà không nhân thủ công với `DeltaTime` hoặc không giới hạn kích hoạt (như Event Handler, DoOnce, hay điều kiện logic), hệ thống hạt sẽ bị ảnh hưởng nặng nề bởi biến động FPS (ở 120 FPS hạt sẽ nhận gia lượng vận tốc mỗi giây cao gấp đôi so với khi ở 60 FPS).

---

## 2. Module `Gravity Force`

- **Object Path:** `/Niagara/Modules/Update/Forces/GravityForce.GravityForce`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Update/Forces/GravityForce.uasset`
- **Asset Script Usage:** `Module` (`ENiagaraScriptUsage::Module` trong uasset metadata)
- **Target Simulation Stage:** `Particle Update` (Thiết kế thực thi trong vòng lặp cập nhật hạt)
- **Trạng thái nghiên cứu:** `explained` (Khép kín 100% đồ thị qua Live MCP session, `missing == 0` qua 3 scripts).
- **Bằng chứng thực nghiệm (Raw Dump):** [`Evidence/Raw/GravityForce_RawDump.json`](../Evidence/Raw/GravityForce_RawDump.json) (13 nodes, 50 pins, MD5: `84aed70253070446ea209a2c2e9849f4`, `nodes_truncated: false`, 4 structural assertions PASS trong Suite 18).
- **Subroutines phụ thuộc:** Gọi [`TransformVector`](../Evidence/Raw/TransformVector_RawDump.json) (14 nodes), tiếp tục gọi [`TransformBase`](../Evidence/Raw/TransformBase_RawDump.json) (41 nodes, leaf), khép kín đệ quy không thiếu phụ thuộc (`missing == 0`).

### A. Chân Cắm Vào/Ra & Tham Số Mặc Định (GF-01)
1. **MapGet `B47EA575449F2A202ABE6A81F7C87E33`:**
   - `Module.Gravity` (`Vector3f`): Nhận giá trị mặc định literal `'0.000,0.000,-980.000000'` $\text{cm/s}^2$ (tương ứng gia tốc trọng trường chuẩn $g = 9.8\text{ m/s}^2$ theo hệ trục Unreal Z-up).
   - `Particles.Mass` (`NiagaraFloat`): Nhận giá trị mặc định literal `'1.000000'` $\text{kg}$.
2. **MapGet `1844B32A425C9E31B966F79110A7DA9C`:**
   - `Transient.PhysicsForce` (`Vector3f`): Đọc lực tích lũy từ các module đi trước trong Particle Update (mặc định `'0.000,0.000,0.000'`).

### B. Cơ Chế Chuyển Hóa Lực, Đơn Vị Vật Lý & Vai Trò Khối Lượng (GF-02)
- **Toán tử Multiply `7485DA0A4E0E0553ED93218675A98709`:**
  - Pin A: Nhận `Module.Gravity` (gia tốc $\vec{g}$, đơn vị $\text{cm/s}^2$).
  - Pin B: Nhận `Particles.Mass` (khối lượng $m$, đơn vị $\text{kg}$).
  - Result: $\vec{F}_{\text{grav}} = m \cdot \vec{g}$.
- **Phân định đơn vị vật lý:**
  - Đơn vị SI chuẩn của lực là Newton ($1\text{ N} = 1\text{ kg} \cdot \text{m/s}^2 = 100\text{ kg} \cdot \text{cm/s}^2$).
  - Do `Gravity` dùng $\text{cm/s}^2$ và `Mass` dùng $\text{kg}$, đại lượng $m \cdot \vec{g}$ trong đồ thị mang đơn vị $\text{kg} \cdot \text{cm/s}^2$ ($= 10^{-2}\text{ N}$). Nó **không phải là đơn vị Newton SI** khi chưa có bước chuyển đổi đơn vị tỉ lệ $0.01$.
- **Phân biệt bản chất:**
  - `GravityForce` **không cộng trực tiếp vào `Particles.Velocity`** (khác với `AddVelocity`).
  - `GravityForce` **không ghi trực tiếp gia tốc vào hạt** (khác với các module gán gia tốc trực tiếp).
  - `GravityForce` nhân $m$ để chuyển đổi vector gia tốc thành lực vật chất rồi cộng dồn vào `Transient.PhysicsForce`.
- **Mối quan hệ với `SolveForcesAndVelocity`:**
  - Tại Solver ở cuối stack, tổng lực được chia lại cho $\max(m, \epsilon)$ với rào chắn $\epsilon = 10^{-6}$ đã xác thực trong suite `mass_guard`:
    $$\vec{a}_{\text{gravity}} = \frac{m \cdot \vec{g}}{\max(m, 10^{-6})}$$
  - Phân tích đại số trên đồ thị tĩnh (không suy rộng kết luận vật lý cho Mass âm):
    - Với $m \ge \epsilon$: $\vec{a}_{\text{gravity}} = \vec{g}$.
    - Với $0 < m < \epsilon$: $\vec{a}_{\text{gravity}} = \left(\frac{m}{\epsilon}\right) \vec{g}$, không bằng $0$ (suy giảm tỉ lệ tuyến tính với khối lượng).
    - Với $m = 0$: $\vec{a}_{\text{gravity}} = \frac{0 \cdot \vec{g}}{\epsilon} = \vec{0}\text{ cm/s}^2$ (hạt hoàn toàn không nhận gia tốc rơi).
  - Khi có thêm lực cản (như `Drag`), việc quy đổi về lực cho phép hợp lực cân bằng chính xác với các thành phần ngoại lực khác trên cùng hệ đơn vị.

### C. Mạng Lưới Phân Nhánh Không Gian Tọa Độ (Coordinate Space Switches - GF-03)
Vector lực $\vec{F}_{\text{grav}}$ được định vị không gian qua chuỗi static switch trước khi áp dụng:
1. **Switch chọn nguồn Source Space (`15835DB849579127AF4C1F933378C08D`):**
   - Phân nhánh enum `ENiagaraCoordinateSpace`: các pin input `Simulation`, `World`, `Local` đều không nối dây (unlinked), mang literal default tương ứng để cấp giá trị vào Pin `Source Space` của `NF Transform Vector`.
2. **Function Call `NF Transform Vector` (`21A1B3754B095CF1844CBE8C43951B22`):**
   - `InVector`: Nhận từ Multiply `7485DA0A`.
   - `Source Space`: Nhận từ switch `15835DB8`.
   - `Destination Space`: Chân unlinked mang literal default `'Simulation'`.
   - `Apply Scale`: Chân unlinked mang literal default `'false'` (tránh làm biến dạng độ lớn lực trọng trường khi Owner bị scale).
   - `OutVector`: Cung cấp vector đã chuyển đổi tới các nhánh tiêu thụ.
3. **Mạng switch LocalSpace & Coordinate Space (`623660BE`, `AB5C8880`, `03DAFB0F`):**
   - **Switch `623660BE` (Emitter.LocalSpace cho Coordinate Space = Local):**
     - Nhánh True (`Emitter.LocalSpace == true`): Lấy thẳng vector gốc từ `7485DA0A:Result` (vì không gian mô phỏng đã là Local, không cần biến đổi).
     - Nhánh False (`Emitter.LocalSpace == false`): Lấy vector đã chuyển đổi từ `21A1B375:OutVector` (chuyển từ Local sang World simulation).
     - Output nối vào pin `Vector if Local` của switch `03DAFB0F`.
   - **Switch `AB5C8880` (Emitter.LocalSpace cho Coordinate Space = World):**
     - Nhánh True (`Emitter.LocalSpace == true`): Lấy vector đã chuyển đổi từ `21A1B375:OutVector` (chuyển từ World sang Local simulation).
     - Nhánh False (`Emitter.LocalSpace == false`): Lấy thẳng vector gốc từ `7485DA0A:Result` (vì không gian mô phỏng đã là World, không cần biến đổi).
     - Output nối vào pin `Vector if World` của switch `03DAFB0F`.
   - **Switch `03DAFB0F` (Coordinate Space Enum Router):**
     - Nhánh `Vector if Simulation`: Lấy từ `21A1B375:OutVector` (chuyển đổi Simulation $\to$ Simulation passthrough).
     - Nhánh `Vector if World`: Lấy từ switch `AB5C8880:Vector`.
     - Nhánh `Vector if Local`: Lấy từ switch `623660BE:Vector`.
     - Output `Vector` nối thẳng vào Pin B của toán tử Add `46744E8C`.

### D. Tích Lũy Lực & Cam Kết Đầu Ra (Force Accumulation & Commit - GF-04)
1. **Toán tử Add `46744E8C4B3F4EA4A9E38CBD94DC7657`:**
   - Pin A: Nhận `Transient.PhysicsForce` từ MapGet `1844B32A`.
   - Pin B: Nhận vector lực trọng trường đã quy đổi từ Switch `03DAFB0F`.
   - Result: $\vec{F}_{\text{new}} = \vec{F}_{\text{prev}} + \vec{F}_{\text{grav}}$.
2. **MapSet `AAF4A4F34C72C0DBD9B765B862231DF0`:**
   - Cam kết ghi đè vào `Transient.PhysicsForce`.
   - Pin `Dest` chuyển tiếp toàn bộ Parameter Map vào `Output Module B70EDAEE...:OutputMap`.

### E. Thứ Tự Ngăn Xếp & Bẫy Kỹ Thuật (Stack Sequence & Gotchas)
- **Thứ tự thực thi ngăn xếp (Stack Placement Order):**
  - Quy ước thiết kế chuẩn: `GravityForce` đặt **trước** `SolveForcesAndVelocity` trong Particle Update. Khi đó trong cùng tick mô phỏng, Solver đọc `Transient.PhysicsForce` đã tích lũy đầy đủ để tích phân vận tốc ($\vec{V}_{t+1} = \vec{V}_t + \vec{a} \cdot \Delta t$), rồi kích hoạt Linear Reset đưa `Transient.PhysicsForce` về `(0,0,0)` (nếu bật `Write to Intrinsic Properties`).
  - Nếu đặt `GravityForce` **sau** Solver: Trong tick đó, Solver đã chạy xong trước khi `GravityForce` cộng lực, làm lực này bỏ lỡ bước tích phân của tick hiện tại. Việc lực này có được bảo lưu sang tick kế tiếp hay không phụ thuộc vào vòng đời bộ đệm `Transient` giữa các frame ở tầng runtime C++ (đồ thị tĩnh không chứng minh việc bảo lưu này). Do đó, đặt sau Solver phá vỡ tính nhất quán nội khung hình (intra-frame consistency).
- **Hạt có Mass = 0 hoặc nằm trong dải cận epsilon:** Nếu $m = 0$, lực trọng trường bằng $\vec{0}$ nên $\vec{a}_{\text{gravity}} = \vec{0}$. Nếu $0 < m < \epsilon = 10^{-6}\text{ kg}$, hạt nhận gia tốc $\vec{a}_{\text{gravity}} = \left(\frac{m}{\epsilon}\right)\vec{g} \neq \vec{0}$ (suy giảm tỉ lệ tuyến tính với khối lượng). Chỉ khi $m \ge \epsilon$ hạt mới nhận đủ gia tốc chuẩn $\vec{g}$. (Đồ thị không suy rộng kết luận vật lý cho Mass âm).
- **Bảo toàn độ lớn lực khi scale:** Các pin `Apply Scale` trong chuỗi biến đổi tọa độ là unlinked mang mặc định `false`, ngăn ngừa lực trọng trường bị nhân tỉ lệ phi vật lý khi Actor/Component bị scale trong level.

---

## 3. Module `Drag` (Bộ Tích Lũy Hệ Số Cản Khí Động Học & Xoay)

- **Object Path:** `/Niagara/Modules/Update/Forces/Drag.Drag`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Update/Forces/Drag.uasset`
- **Asset Script Usage:** `Module` (`ENiagaraScriptUsage::Module` trong uasset metadata)
- **Target Simulation Stage:** `Particle Update` (Thiết kế thực thi trong vòng lặp cập nhật hạt)
- **Trạng thái nghiên cứu:** `explained` (Khép kín 100% đồ thị qua Live MCP session, `missing == 0` tự thân).
- **Bằng chứng thực nghiệm (Raw Dump):** [`Evidence/Raw/Drag_RawDump.json`](../Evidence/Raw/Drag_RawDump.json) (20 nodes, 60 pins, MD5: `552b695d1367b922c787007e0b05eafb`, `nodes_truncated: false`, 4 structural assertions PASS trong Suite 19).
- **Subroutines phụ thuộc:** `called_scripts: []` (Module khép kín tự thân, không gọi hàm con).

### A. Phân Định Kiến Trúc: Bộ Tích Lũy Hệ Số vs Bộ Tích Phân Solver
Phân tích đồ thị uasset `Drag.Drag` chứng minh bản chất kỹ thuật:
- **Module `Drag` KHÔNG tự tính lực cản:** Đồ thị `Drag` **không** chứa công thức tính lực $\vec{F}_{\text{drag}} = -C_d \vec{v}$, **không** đọc vận tốc hạt `Particles.Velocity`, **không** đọc biến bước thời gian `Engine.DeltaTime`, và **không** chia cho `Particles.Mass`.
- **Vai trò thực tế là Bộ Tích Lũy Hệ Số (Coefficient Accumulator):** Module chỉ đọc các tham số cản được cấu hình trong `Module` namespace, cộng dồn vào các biến tạm thuộc namespace `Transient` (`Transient.PhysicsDrag`, `Transient.PhysicsRotationalDrag`), và chuyển tiếp cờ `Transient.DragIgnoreMass`.
- **Bước áp dụng lực cản thực tế thuộc về Solver:** Việc phân rã vận tốc thực tế diễn ra ở cuối stack trong module `SolveForcesAndVelocity` (thông qua subroutine [`DragVelocity`](../Evidence/Raw/DragVelocity_RawDump.json) đã được xác thực trong Suite 2 `drag_ignore_mass`).

### B. Luồng Tích Lũy Hệ Số Cản Tuyến Tính (Linear Drag - DR-01, DR-02)
1. **MapGet `B47EA575449F2A202ABE6A81F7C87E33`:**
   - `Module.Drag` (`NiagaraFloat`): Nhận giá trị mặc định literal `'1.000000'` (chân input unlinked). Output nối vào Pin A của toán tử Add `6CDE3891`.
   - `Transient.PhysicsDrag` (`NiagaraFloat`): Đọc hệ số cản tuyến tính đã tích lũy từ các module đi trước (chân input unlinked literal default `'0.000000'`). Output nối đồng thời vào Pin B của Add `6CDE3891` và chân `NiagaraFloat if false` của Static Switch `2CB7B95E`.
2. **Toán tử Add `6CDE38914FAE9F3B1B92D88DA78669E9`:**
   - Thực hiện phép cộng dồn hệ số: $\text{PhysicsDrag}_{\text{accum}} = \text{PhysicsDrag}_{\text{prev}} + \text{Module.Drag}$.
   - Result nối vào chân `NiagaraFloat if true` của Static Switch `2CB7B95E`.
3. **Static Switch `2CB7B95E484CB8CE9A0D26A27DE3EA26` (Title: "Static Switch (Use Linear Drag)"):**
   - Nhánh `True`: Chọn kết quả cộng dồn từ Add `6CDE3891`.
   - Nhánh `False`: Giữ nguyên hệ số `Transient.PhysicsDrag` đọc từ MapGet `B47EA575` (không cộng thêm cản tuyến tính của module này).
   - Output `NiagaraFloat`: Nối vào Pin `Transient.PhysicsDrag` của MapSet `AAF4A4F3`.
4. **MapSet `AAF4A4F34C72C0DBD9B765B862231DF0`:**
   - Cam kết ghi đè giá trị mới vào `Transient.PhysicsDrag`.
   - Pin `Dest` chuyển tiếp Parameter Map qua Reroute `83C985B3` sang luồng Rotational Drag.

### C. Luồng Tích Lũy Hệ Số Cản Xoay (Rotational Drag - DR-03)
Xử lý cản xoay có cơ chế khuếch đại và quy đổi tỉ lệ đơn vị đặc thù:
1. **MapGet `133AD5C74FBFC07AAE963EBF5A2842B1`:**
   - `Module.Rotational Drag` (`NiagaraFloat`): Literal default `'1.000000'` (unlinked). Nối vào Pin A của Multiply `BD77F84C`.
   - `Transient.PhysicsRotationalDrag` (`NiagaraFloat`): Literal default `'0.000000'` (unlinked). Nối vào Pin B của Add `DE65D050` và chân False của Static Switch `D6FC1819`.
2. **Toán tử Multiply `BD77F84C42CFE1BB40243F8C44E83B0A` (Khuếch đại tham số):**
   - Comment của Epic trên node: *"Amplify this value to match the parameterization of linear drag"*.
   - Pin A nhận `Module.Rotational Drag`, Pin B nhận literal default `'100.000000'` (unlinked).
   - Result: $100.0 \cdot \text{RotationalDrag}$, đưa vào Pin A của Add `DE65D050`.
3. **Toán tử Add `DE65D0504391ECAC601A12804D2BDB37`:**
   - Cộng dồn hệ số khuếch đại với cản xoay thượng nguồn: $(100.0 \cdot \text{RotationalDrag}) + \text{PhysicsRotationalDrag}_{\text{prev}}$.
   - Result nối vào chân `NiagaraFloat if true` của Static Switch `D6FC1819`.
4. **Static Switch `D6FC18194C364F6BDF079D94880379D4` (Title: "Static Switch (Use Rotational Drag)"):**
   - Nhánh `True`: Chọn kết quả từ Add `DE65D050`.
   - Nhánh `False`: Giữ nguyên `Transient.PhysicsRotationalDrag` từ MapGet `133AD5C7`.
   - Output `NiagaraFloat` nối vào Pin A của Multiply `30203C1E`.
5. **Toán tử Multiply `30203C1E465995F941D4CEAD285F120A` (Hệ số hằng số 0.01):**
   - Comment của Epic trên node: *"cm"*.
   - Pin A nhận output từ switch `D6FC1819`, Pin B nhận literal default `'0.010000'` (unlinked).
   - Result: Nhân với hệ số hằng số quan sát được là $0.01$. Ngoài comment *"cm"*, không có nguồn tài liệu hoặc mã C++ nào xác nhận việc nhân $0.01$ mang ý nghĩa chuyển đổi đơn vị cụ thể (đánh dấu ý nghĩa đơn vị chưa được chứng minh nếu thiếu nguồn xác thực).
   - Nối vào Pin `Transient.PhysicsRotationalDrag` của MapSet `E7E88162`.
6. **MapSet `E7E8816241342C1B1947C9B9DA51B8CD`:**
   - Cam kết ghi đè vào `Transient.PhysicsRotationalDrag`.
   - Pin `Dest` chuyển tiếp Parameter Map qua Reroute `FCB7CBCA` sang luồng Ignore Mass.

### D. Luồng Điều Khiển Bỏ Qua Khối Lượng (Ignore Mass - DR-04)
1. **MapGet `3B438B7D4CD58E671C24868AE0290DC8`:**
   - `Module.Ignore Mass` (`NiagaraBool`): Nhận literal default `'true'` (unlinked).
   - Output nối thẳng sang Pin `Transient.DragIgnoreMass` của MapSet `8B8972B0`.
2. **MapSet `8B8972B044A979C7ED7C539886EE26F9`:**
   - Cam kết ghi đè cờ boolean vào `Transient.DragIgnoreMass`.
   - Pin `Dest` nối thẳng vào `Output Module B70EDAEE475EAECA72637F85602F3DCC:OutputMap`.

### E. Cơ Chế Phân Rã Vận Tốc Thực Tế Trong Solver (`DragVelocity`)
Tại `SolveForcesAndVelocity` ở cuối stack hạt, các tham số mà module `Drag` ghi vào `Transient` được giải mã và áp dụng qua subroutine `DragVelocity`:
1. **Lọc chặn dưới (Zero Guard):**
   - Node `Max(In_Drag, 0.0)` (`0E08C2ED`) triệt tiêu mọi hệ số cản âm, ngăn ngừa tình trạng cản âm làm tăng tốc hạt gây nổ mô phỏng.
2. **Ảnh hưởng của Khối lượng (`Particles.Mass` & `IgnoreMass`):**
   - Node `Select` (`61E9E7FB`) rẽ nhánh theo cờ `In_IgnoreMass` (`Transient.DragIgnoreMass`):
     - Nếu `IgnoreMass == true` (mặc định): $\text{EffectiveDrag} = \text{Drag}$ (lực cản tỉ lệ với gia tốc, mọi hạt giảm tốc như nhau không phụ thuộc nặng nhẹ).
     - Nếu `IgnoreMass == false`: $\text{EffectiveDrag} = \frac{\text{Drag}}{\max(\text{Mass}, 10^{-6})}$ (lực cản tỉ lệ với xung lượng; hạt càng nhẹ thì giảm tốc càng nhanh).
3. **Công thức tích phân Euler Ẩn (Implicit Euler Decay) trong bước damping:**
   - Thay vì dùng Explicit Euler $(\vec{V}_{t+1} = \vec{V}_t(1 - \gamma \Delta t))$ dễ làm đổi chiều vận tốc khi $\gamma \Delta t > 1$, Solver xây dựng mẫu số phân rã:
     $$\text{Denominator} = 1.0 + \text{EffectiveDrag} \cdot \Delta t$$
     (Node Add `E6A67973` cộng literal `'1.000000'` với tích số $\text{Drag} \cdot \Delta t$).
   - Vận tốc tương đối với dòng cuốn (Advection):
     $$\vec{V}_{\text{rel}} = \vec{V} - \vec{V}_{\text{advection}}$$
   - Phân rã sai khác vận tốc:
     $$\vec{V}_{\text{decayed}} = \frac{\vec{V}_{\text{rel}}}{\text{Denominator}} + \vec{V}_{\text{advection}}$$
   - **Động học suy giảm:** `DragVelocity` suy giảm sai khác $\vec{V} - \vec{V}_{\text{advection}}$. Với $\vec{V}_{\text{advection}}$ cố định và hệ số cản dương, $\vec{V}$ tiệm cận dần về $\vec{V}_{\text{advection}}$; chỉ tiệm cận về $\vec{0}$ nếu $\vec{V}_{\text{advection}} = \vec{0}$.
   - **Phạm vi ổn định số học:** Với dữ liệu đầu vào hữu hạn, $\text{EffectiveDrag} \ge 0$ và $\Delta t \ge 0$, ta có $\text{Denominator} \ge 1.0$, nên hệ số damping $\frac{1}{\text{Denominator}} \in (0, 1]$. Kết luận ổn định vô điều kiện này được giới hạn chặt chẽ vào riêng bước damping tuyến tính của phép chia này (không đảo dấu $\vec{V}_{\text{rel}}$); không suy rộng thành toàn bộ simulation “không bao giờ nổ số học” vì các ngoại lực khác, va chạm hoặc nguồn advection vẫn có thể sinh số học không ổn định ở các bước khác.
4. **Vòng đời tham số & Reset:**
   - Sau khi `SolveForcesAndVelocity` hoàn thành tính toán, nếu `Module.Write to Intrinsic Properties == true`, Solver kích hoạt Node If `A4ABF20C` (chân unlinked mang type default 0) và MapSet `49028129` reset `Transient.PhysicsDrag = 0.0` và `Transient.PhysicsRotationalDrag = 0.0`, dọn dẹp sạch bộ đệm cho frame tiếp theo.

### F. Failure Modes & Gotchas Trong Production
- **Nhầm lẫn giữa `Drag` và Lực Ngoại Lực:** Người dùng thường lầm tưởng `Drag` sinh ra một vector lực $\vec{F} = -C_d \vec{v}$ được cộng vào `Transient.PhysicsForce`. Thực tế `Drag` ghi vào `Transient.PhysicsDrag` để Solver thực hiện phép chia phân rã vận tốc. Do đó, không thể dùng các module đọc lực (như `LimitForce`) để kẹp độ lớn lực cản của `Drag`.
- **Thứ tự đặt sau Solver:** Tương tự `GravityForce`, nếu đặt `Drag` sau `SolveForcesAndVelocity`, hệ số cản cộng dồn sẽ bỏ lỡ bước tích phân phân rã của tick hiện tại.
- **Kết quả cuối của nhánh Static Switch cản xoay (`D6FC1819` kết hợp Multiply `30203C1E`):**
  - Khi `Use Rotational Drag == true`:
    $$D_{\text{out}} = (100.0 \cdot D_{\text{module}} + D_{\text{prev}}) \cdot 0.01 = D_{\text{module}} + 0.01 \cdot D_{\text{prev}}$$
  - Khi `Use Rotational Drag == false`:
    $$D_{\text{out}} = D_{\text{prev}} \cdot 0.01 = 0.01 \cdot D_{\text{prev}}$$
  - Nhánh False chỉ giữ nguyên $D_{\text{prev}}$ trước phép nhân Multiply `30203C1E`, do đó giá trị cuối cùng được cam kết vào `Transient.PhysicsRotationalDrag` ở MapSet `E7E88162` là $0.01 \cdot D_{\text{prev}}$, **không bảo toàn giá trị $D_{\text{prev}}$ ban đầu**.
  - Không gọi đây là chủ ý thiết kế hoặc bug đã xác nhận khi chưa có bằng chứng bổ sung từ tài liệu Epic Games hoặc mã C++; đồ thị chỉ phản ánh đúng cấu trúc toán tử được nối dây thực tế.

---

## 4. Module `Curl Noise Force V2`

- **Object Path:** `/Niagara/Modules/Update/Forces/V2/CurlNoiseForce.CurlNoiseForce`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Update/Forces/V2/CurlNoiseForce.uasset`
- **Asset Script Usage:** `Module` (`ENiagaraScriptUsage::Module` trong uasset metadata)
- **Target Simulation Stage:** `Particle Update` (Thiết kế thực thi trong vòng lặp cập nhật hạt)
- **Trạng thái nghiên cứu:** `explained` (Khép kín 100% đồ thị qua Live MCP session, `missing == 0` qua 10 scripts trong cây đệ quy).
- **Bằng chứng thực nghiệm (Raw Dump):** [`Evidence/Raw/CurlNoiseForce_RawDump.json`](../Evidence/Raw/CurlNoiseForce_RawDump.json) (133 nodes, 488 pins, MD5: `46e6faba627999dd9e5caeddd2131af9`, `nodes_truncated: false`, 5 structural assertions PASS trong Suite 21 `curl_noise_force_logic`, 13 mutation assertions PASS trong Suite 17 `mutation_and_negative_tests` [NEG-67..NEG-79]).
- **Subroutines phụ thuộc:** 5 scripts phụ thuộc trực tiếp ([`DirectionAndLengthSafe`](../Evidence/Raw/DirectionAndLengthSafe_RawDump.json) [13 nodes], [`PositionToVector`](../Evidence/Raw/PositionToVector_RawDump.json) [11 nodes], [`TransformPosition`](../Evidence/Raw/TransformPosition_RawDump.json) [14 nodes], [`TransformVector`](../Evidence/Raw/TransformVector_RawDump.json) [14 nodes], [`ConeMask`](../Evidence/Raw/ConeMask_RawDump.json) [33 nodes]) và các script con gián tiếp ([`FindAngleBetweenVectors`](../Evidence/Raw/FindAngleBetweenVectors_RawDump.json) [6 nodes], [`RemapRange`](../Evidence/Raw/RemapRange_RawDump.json) [12 nodes], [`TransformBase`](../Evidence/Raw/TransformBase_RawDump.json) [41 nodes], [`SelectV4Channel`](../Evidence/Raw/SelectV4Channel_RawDump.json) [5 nodes]), tổng cộng 10 dumps khép kín đệ quy, 100% `nodes_truncated: false`, `missing == 0`.

### A. Chân Cắm Vào/Ra & Tham Số Mặc Định (CNF-01, CNF-02, CNF-04)
1. **MapGet `A7E735534ACFDDBDB65ADD8F21CA4154` (Lấy mẫu tọa độ không gian):**
   - `Module.Sample Position` (`NiagaraPosition`): Tọa độ không gian làm gốc lấy mẫu noise, unlinked literal default `'0.000,0.000,0.000'`.
   - `Engine.Owner.Scale` (`Vector3f`): Tỷ lệ thu phóng của Actor/Component sở hữu Emitter.
2. **MapGet `38CE9231487C301888E421B3A72200AB` (Tần số & Tiến trình thời gian):**
   - `Module.Noise Frequency` (`NiagaraFloat`): Tần số không gian của cuộn xoáy, unlinked literal default `'50.000000'`.
   - `Emitter.Age` (`NiagaraFloat`): Tuổi của Emitter (dùng cho trôi dạt pan noise).
   - `Engine.Time` (`NiagaraFloat`): Thời gian toàn cục của Engine.
3. **MapGet `81880DBE4E2C693107B7EAA3126A9CF3` (Khởi tạo ngẫu nhiên hóa):**
   - `Module.Random Seed` (`NiagaraInt32`): Seed ngẫu nhiên tĩnh của module, unlinked literal default `'11'`.
   - `Module.Randomization Vector` (`Vector3f`): Vector hệ số phân tán tọa độ, unlinked literal default `'0.650,0.125,0.370'`.
4. **MapGet `E23620DB4FA926D81107EE96B0730AFD` (Cường độ & Suy giảm):**
   - `Module.Noise Strength` (`NiagaraFloat`): Độ lớn lực xoáy, unlinked literal default `'10.000000'`.
   - `Local.Module.Sampled Noise` (`Vector3f`): Vector noise đã lấy mẫu từ nhánh chất lượng.
   - `Local.Module.Falloff` (`NiagaraFloat`): Hệ số mặt nạ suy giảm từ `ConeMask` (hoặc 1.0 khi không dùng mặt nạ).
5. **MapGet `1D30DD504D33962F7A0B619CC03B07A3` (Lực ngoại lực hiện hữu):**
   - `Transient.PhysicsForce` (`Vector3f`): Đọc tổng lực tích lũy từ các module đi trước trong Particle Update (mặc định `'0.000,0.000,0.000'`).
6. **MapGet `5CA3CEEA4633B08701E2BF890A272312` (Mặt nạ hình nón):**
   - `Module.Curl Noise Cone Mask Angle` (`NiagaraFloat`): Góc nón, default `'45.000000'` (độ).
   - `Module.Curl Noise Cone Mask Falloff Angle` (`NiagaraFloat`): Góc chuyển tiếp suy giảm mềm, default `'45.000000'` (độ).
   - `Module.Curl Noise Cone Mask Axis` (`Vector3f`): Trục định hướng nón, default `'0.000,0.000,0.000'`.
7. **MapGet `9B2C748942259CEFAE7D739E2809D9FE` (Độ lệch trường lực):**
   - `Module.Bias Noise Field` (`Vector3f`): Vector độ lệch hướng trường xoáy, default `'0.000,0.000,0.000'`.

### B. Bản Chất Toán Học: Phân Biệt Curl Xoay & Noise Vector Thông Thường
1. **Toán học trường xoay:**
   Curl Noise được sinh từ tích xoay (Rotational Curl) của một trường thế vector 3D $\vec{\Psi}(\vec{x}) = (\psi_x, \psi_y, \psi_z)$:
   $$\vec{F}_{\text{curl}} = \nabla \times \vec{\Psi} = \begin{pmatrix} \frac{\partial \psi_z}{\partial y} - \frac{\partial \psi_y}{\partial z} \\ \frac{\partial \psi_x}{\partial z} - \frac{\partial \psi_z}{\partial x} \\ \frac{\partial \psi_y}{\partial x} - \frac{\partial \psi_x}{\partial y} \end{pmatrix}$$
2. **Khác biệt cốt lõi với Noise Vector thông thường (Perlin/Simplex Vector):**
   - Nếu lấy 3 hàm noise ngẫu nhiên độc lập gán cho $(v_x, v_y, v_z)$, trường vector sinh ra nói chung sẽ có độ phân kỳ khác 0 ($\nabla \cdot \vec{v} \neq 0$), tạo ra các điểm tụ (sinks) và nguồn đẩy (sources).
   - Khi áp dụng toán tử Curl ($\nabla \times$), theo định lý vi phân vector:
     $$\nabla \cdot (\nabla \times \vec{\Psi}) \equiv 0 \quad \forall \vec{\Psi} \in C^2$$
     Độ phân kỳ của trường lực triệt tiêu hoàn toàn (trường solenoidal / divergence-free).
3. **Phân biệt trường lực Curl divergence-free với chuyển động hạt:**
   - Trường lực $\vec{F}_{\text{curl}}$ có $\nabla \cdot \vec{F}_{\text{curl}} = 0$ **không tự bảo đảm mật độ hạt được bảo toàn trong không gian**.
   - Hạt trong mô phỏng Niagara có khối lượng $m$, gia tốc $\vec{a} = \vec{F}/m$, và vận tốc $\vec{v}(t)$ được tích phân qua thời gian kèm quán tính. Các hạt mang quán tính có thể cắt qua các đường dòng (streamlines), chịu thêm lực cản (Drag), trọng lực, va chạm hoặc vận tốc ban đầu, do đó tập hợp hạt vẫn có thể co cụm hoặc phân tán cục bộ chứ không hành xử như các phần tử thể tích của một chất lưu không nén được thuần túy.
4. **Giới hạn thực tế: Các yếu tố ảnh hưởng đến tính Divergence-Free trong Niagara:**
   - **Vector Bias hằng số (Bias Noise Field):** Một vector bias hằng số $\vec{B}$ thỏa mãn $\nabla \cdot \vec{B} \equiv 0$. Do đó, việc cộng một bias hằng số vào trường curl:
     $$\nabla \cdot (\vec{F}_{\text{curl}} + \vec{B}) = \nabla \cdot \vec{F}_{\text{curl}} + \nabla \cdot \vec{B} = 0 + 0 = 0$$
     Điều này **không tự phá vỡ tính solenoidal** của trường lực; nó chỉ tịnh tiến toàn bộ trường vector theo hướng bias.
   - **Kẹp độ lớn phi tuyến tính (Magnitude Clamping):** Trong nhánh `Evaluated (Ultra)`, vector curl sau khi sinh ra được đưa qua `Direction and Length Safe 001` (`5B114F72`) và Op Clamp `263DD74D` với $\text{Max} = 1.0$, sau đó nhân lại hướng: $\vec{v}_{\text{clamped}} = \frac{\vec{v}}{\lVert\vec{v}\rVert} \min(\lVert\vec{v}\rVert, 1.0)$. Phép kẹp phi tuyến tính này làm biến dạng gradient không gian tại các vùng vượt ngưỡng kẹp, do đó **có thể tạo ra divergence cục bộ** (tuy nhiên tại các vùng $\lVert\vec{v}\rVert \le 1.0$ nơi hàm đồng nhất, divergence vẫn bằng 0; tức không bảo đảm luôn khác 0 ở mọi vị trí).
   - **Áp dụng Mặt nạ không gian (Cone Mask / Falloff):** Khi nhân vector xoáy với hàm suy giảm không gian $f(\vec{x})$ (`Falloff` từ `ConeMask`):
     $$\nabla \cdot (f \vec{v}) = f (\nabla \cdot \vec{v}) + \nabla f \cdot \vec{v} = \nabla f \cdot \vec{v}$$
     Tại những vùng chuyển tiếp có gradient không gian ($\nabla f \neq 0$), tích vô hướng $\nabla f \cdot \vec{v}$ **có thể tạo ra divergence cục bộ** (trong khi tại các vùng $f = 1$ phẳng hoặc $f = 0$ phẳng thì $\nabla f = 0$, divergence vẫn bằng 0; không bảo đảm luôn khác 0 trên toàn miền).
   - **Xấp xỉ lưới rời rạc (Grid Discretization) trong các chế độ Baked:** Các chế độ `Low`, `Medium`, `High` đọc từ texture 3D tĩnh rời rạc ($16^3, 32^3, 64^3$). Phép nội suy tam tuyến (trilinear interpolation) và độ phân giải lưới hữu hạn chỉ xấp xỉ trường xoay, sinh ra sai số phân kỳ số học (numerical divergence error).

### C. Cơ Chế 4 Cấp Chất Lượng: Baked LUT vs Evaluated Ultra (CNF-03)
Module phân nhánh thông qua `Static Switch (Noise Quality / Cost)` (`77826B2A`):
1. **Các chế độ Baked LUT (`Low`, `Medium`, `High`):**
   - `Baked (Low)`: Gán `VectorField16` (uasset `TilingCurl16`, lưới $16 \times 16 \times 16$) vào `Local.Module.VectorField`.
   - `Baked (Medium)`: Gán `VectorField32` (uasset `TilingCurl32`, lưới $32 \times 32 \times 32$) vào `Local.Module.VectorField`.
   - `Baked (High)`: Gán `VectorField64` (uasset `TilingCurl64`, lưới $64 \times 64 \times 64$) vào `Local.Module.VectorField`.
   - Điểm lấy mẫu `Sample Point` được nhân với hệ số lưới tĩnh `125.000000` (Op Multiply `6A8294BD`) để co giãn không gian tương thích với kích thước thể tích nướng sẵn.
   - Lấy mẫu qua Function Call `Sample Field` (`40A9C9DD`) của `NiagaraDataInterfaceVectorField`. Chi phí tính toán cực thấp (chỉ đọc texture 3D), phù hợp số lượng hạt rất lớn trên GPU/CPU.
2. **Chế độ Giải Tích `Evaluated (Ultra)`:**
   - Không dùng `VectorField` nướng sẵn. Sử dụng Data Interface `NiagaraDataInterfaceCurlNoise` (`19F57A08`) gọi native function `SampleNoiseField` (`154945D5`).
   - **Thuật toán C++ & HLSL đối chiếu trực tiếp (`NiagaraDataInterfaceCurlNoise.cpp`):**
     Hàm tính toán ma trận Jacobi của Simplex Noise 3D:
     ```cpp
     float3x4 J = JacobianSimplex_ALU(In_XYZ + OffsetFromSeed, false, 1.0);
     Out_Value = float3(J[1][2] - J[2][1], J[2][0] - J[0][2], J[0][1] - J[1][0]);
     ```
     Đạo hàm riêng giải tích được tính trực tiếp từ các đa thức bậc mượt của Simplex Noise ALU, không dùng sai phân hữu hạn.
   - **Xử lý an toàn & Kẹp độ lớn:**
     Vector `Out_Value` đi qua `Direction and Length Safe 001` (`5B114F72`) với fallback `(0, 0, 1)`, threshold `1e-5`, lấy ra `Direction` và `Length`. Pin `Length` đi vào Op Clamp `263DD74D` với `Max = 1.000000`, sau đó nhân lại với `Direction` tại Op Multiply `93AA99AC`, cam kết vào `Local.Module.Sampled Noise` ở MapSet `395582B6`.

### D. Chuỗi Biến Đổi Không Gian & Tần Số (CNF-04, CNF-05)
1. **Biến đổi tọa độ lấy mẫu:**
   - `Module.Sample Position` đi vào `Transform Position 001` (`2E1A20EB`). Chân `Destination Space` nhận giá trị từ `Static Switch (Coordinate Space)` (`6EFD74F1`: `Simulation`, `World`, `Local`).
   - Tọa độ sau biến đổi đi qua `Position to Vector` (`3A54D9D3`) chuyển sang `Vector3f`.
   - `Static Switch (Scale Curl Lookup By Engine Owner Scale)` (`387C5AFB`): Nếu bật, nhân vector vị trí với `Engine.Owner.Scale`.
   - Kết quả cam kết vào `Local.Module.SamplePosition` (MapSet `1A8FE857`).
2. **Tỷ lệ tần số (Frequency Scaling):**
   - `Module.Noise Frequency` (MapGet `38CE9231`) đi vào Op Divide `CD40DE3F` với pin B nhận unlinked literal default `1000.000000`.
   - Tần số hiệu dụng:
     $$\text{Freq}_{\text{scaled}} = \frac{\text{Noise Frequency}}{1000.0}$$
   - Cam kết vào `Local.Module.NoiseFrequencyScaled` (MapSet `06F49594`).
3. **Pan Noise & Randomization Offset:**
   - `Static Switch (Pan Noise)` (`73FA9C69` và `3C6C1C1F`): Khi bật, lấy tọa độ không gian trừ đi tích `Pan Noise Field * AgeAdvancement` (Op Subtract `70D019D3`). `AgeAdvancement` chọn giữa `Emitter.Age` và `Engine.Time`.
   - `Static Switch (Randomize Noise Sample)` (`6C501947`): Dùng `Particles.UniqueID` làm seed phụ vào Op Seeded Float Random `39875789`, nhân `Module.Randomization Vector` để dịch chuyển ngẫu nhiên tọa độ lấy mẫu cho từng hạt, tránh hiện tượng các hạt sinh cùng vị trí bị cuốn theo một đường xoáy giống hệt nhau.
4. **Mặt nạ hình nón (Cone Mask Subroutine):**
   - Khi bật `Static Switch (Mask Curl Noise)` (`422551B7`), gọi subroutine `ConeMask` (`053D4CFC`).
   - Tính góc giữa trục nón và hướng vị trí hạt bằng hàm `FindAngleBetweenVectors`.
   - Tính hệ số mặt nạ mượt thông qua hàm con `RemapRange` nội suy từ `Cone Angle` tới `Cone Angle + Falloff Angle`.
   - Kết quả cam kết vào `Local.Module.Falloff` (MapSet `DC8B6902`). Khi tắt, `Falloff` nhận giá trị mặc định `1.000000` (MapSet `5CB36A72`).

### E. Quy Tắc Ghi Lực, Đơn Vị & Quan Hệ Với Solver (CNF-01, CNF-02)
1. **Công thức tính lực cuối cùng:**
   - Lực xoáy tức thời của module:
     $$\vec{F}_{\text{curl}} = \text{Falloff} \cdot (\vec{v}_{\text{sampled}} \cdot \text{Noise Strength})$$
     (Thực hiện qua Op Multiply `978EFE55` nhân với `Noise Strength`, và Op Multiply `678BB379` nhân với `Falloff`).
2. **Nhánh rẽ `Static Switch (Write to Intrinsic Parameters)` (`BF48A876`):**
   - **Khi True:**
     - Lực $\vec{F}_{\text{curl}}$ đi vào Op Add `0EA35C8141D68C703416D588319A63A4`:
       $$\vec{F}_{\text{transient\_new}} = \vec{F}_{\text{transient\_prev}} + \vec{F}_{\text{curl}}$$
     - Cam kết vào `Transient.PhysicsForce` và `Output.Module.CurlNoiseForce` tại MapSet `C4AD71C047466EE58B15B5B604141A66`.
   - **Khi False:**
     - Chỉ cam kết vào `Output.Module.CurlNoiseForce` tại MapSet `240D5749412E66B54A02E7AFBA619967`.
     - `Transient.PhysicsForce` hoàn toàn không bị thay đổi. Tùy chọn này dùng khi người dùng muốn đọc vector lực curl để tự xử lý qua các module script tùy biến khác mà không muốn Solver can thiệp trực tiếp.
3. **Đơn vị đo & Ảnh hưởng của Khối Lượng (Mass) & Thời Gian (DeltaTime):**
   - **Đơn vị:** $\vec{F}_{\text{curl}}$ là LỰC ($\text{kg} \cdot \text{cm/s}^2$ hoặc đơn vị lực quy ước của engine).
   - **Mass:** `CurlNoiseForce` **hoàn toàn KHÔNG nhân hoặc chia với `Particles.Mass`**. Khi được ghi vào `Transient.PhysicsForce`, bước tích phân trong `SolveForcesAndVelocity` sẽ chia lực này cho $\max(m, \epsilon)$:
     $$\vec{a}_{\text{curl}} = \frac{\vec{F}_{\text{curl}}}{\max(m, \epsilon)}$$
     Do đó, hạt có khối lượng lớn hơn sẽ có gia tốc xoáy nhỏ hơn tỉ lệ nghịch với khối lượng.
   - **DeltaTime:** `CurlNoiseForce` **không tự nhân với `DeltaTime`**. Việc tích phân theo thời gian ($\Delta \vec{v} = \vec{a} \cdot \Delta t$) được thực hiện tập trung và đồng bộ trong `SolveForcesAndVelocity`.

### F. Failure Modes & Gotchas Trong Production
- **Hiểu nhầm `Noise Strength` là Gia Tốc hay Vận Tốc:** `Noise Strength` tạo ra Lực ($\vec{F}$). Nếu hạt có `Mass = 100`, gia tốc xoáy thực tế chỉ bằng $1/100$ so với hạt có `Mass = 1`. Khi muốn mọi hạt xoáy như nhau bất kể khối lượng, cần đặt `Mass = 1.0` hoặc bù trừ khối lượng vào `Noise Strength`.
- **Ảnh hưởng của Mặt nạ (Cone Mask) và Kẹp độ lớn:** Việc áp dụng `Cone Mask` tạo ra ranh giới chuyển tiếp gradient ($\nabla f \neq 0$), có thể sinh ra divergence cục bộ khiến hạt có xu hướng dồn ứ hoặc rẽ nhánh ở biên suy giảm của nón. Lưu ý rằng bias hằng số $\vec{B}$ có $\nabla \cdot \vec{B} \equiv 0$ nên không tự sinh divergence, nhưng dịch chuyển hướng trôi chung.
- **Hiện tượng lặp mẫu hình học khi dùng Baked Low/Medium:** Các chế độ Baked đọc từ texture $16^3$ hoặc $32^3$ lặp tuần hoàn (`TilingCurl`). Khi kích thước không gian mô phỏng lớn hoặc hạt di chuyển xa, mắt người sẽ dễ dàng nhận thấy hoa văn xoáy bị lặp lại theo chu kỳ không gian. Khi cần chuyển động xoáy tự nhiên không chu kỳ trên quy mô lớn, chế độ `Evaluated (Ultra)` là bắt buộc.
- **Thứ tự thực thi sau Solver:** Nếu đặt `CurlNoiseForce` sau `SolveForcesAndVelocity` trong cụm Particle Update, Solver đã chạy trong tick đó sẽ không tích phân lực được thêm phía sau trong cùng một lượt. Hành vi ở lượt tiếp theo (liệu lực có được giữ hay bị reset/xóa) phụ thuộc vào vòng đời của biến `Transient` trong C++ runtime và cần bằng chứng runtime/telemetry thực tế để kết luận.

---

## 5. Module `Point Attraction Force`

- **Object Path:** `/Niagara/Modules/Update/Forces/PointAttraction`
- **Asset File:** `Content/Modules/Update/Forces/PointAttraction.uasset`
- **Script Usage:** `ParticleUpdateScript`
- **Trạng thái nghiên cứu:** `explained`

### A. Phương Trình Trường Hút Về Điểm
1. Vector khoảng cách: $\vec{D} = \text{AttractorPosition} - \text{Particles.Position}$.
2. Khoảng cách vô hướng: $r = \lVert \vec{D} \rVert$.
3. Vector lực định hướng:
   $$\vec{F}_{\text{attract}} = \text{Strength} \cdot \text{SafeNormalize}(\vec{D}) \cdot f(r)$$
   Trong đó $f(r)$ là hàm suy giảm:
   - `Linear`: $f(r) = \text{Saturate}\left(1.0 - \frac{r}{R_{\text{max}}}\right)$.
   - `Inverse Squared`: $f(r) = \frac{1}{\max(r^2, \epsilon)}$ (kèm rào chắn $\epsilon$ tránh chia cho 0 khi hạt chạm tâm).

---

## 6. Liên Kết Kiến Thức
- Bộ giải tích phân Euler: [[04_SolversAndCollisionModules.md]]
- Lập trình vi phân trong Scratch Pad: [[02_MathematicalKinematicsInScratchPad.md]]
- Bảng kiểm kê tài sản: [[Inventory.json]]
