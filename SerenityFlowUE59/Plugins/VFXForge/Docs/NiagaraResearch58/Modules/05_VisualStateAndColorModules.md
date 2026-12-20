# Bóc Tách Chi Tiết Nhóm Module Trạng Thái và Màu Sắc (Visual State & Color Modules)

Tài liệu này phân tích chi tiết các module kiểm soát vòng đời, hiển thị màu sắc, kích thước và giao tiếp shader trong Niagara UE 5.8.

---

## 1. Module `Particle State`

- **Object Path:** `/Niagara/Modules/Update/Lifetime/ParticleState`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Update/Lifetime/ParticleState.uasset`
- **Script Usage:** `Module` (Thường được đặt ở vị trí ĐẦU TIÊN trong `Particle Update`).
- **Trạng thái nghiên cứu:** `explained` (Đã đối chiếu thực nghiệm toàn bộ đồ thị qua live MCP session: 74 nodes, 249 pins, MD5: `900461794374ff35e478b41526894252`, `nodes_truncated: false`, `pins_truncated: false`, `called_scripts: ["/Niagara/Functions/Math/SaturateFloat.SaturateFloat"]`, khép kín đệ quy phụ thuộc `missing == 0`). 6 targeted structural assertions trong Suite 23 PASS (PS-01 đến PS-06) cùng 11 negative mutation tests (NEG-93 đến NEG-103) trong Suite 17 và 36 trích dẫn node thực nghiệm.

### A. Tích Phân Tuổi Thọ, Giá Trị Mặc Định & Epsilon Bảo Vệ Chia

1. **Chuỗi tiếp nhận DeltaTime và Lifetime:**
   - MapGet `C617508B49FCA320AD45F783050A31D0` đọc `Engine.DeltaTime` và `Particles.Lifetime` từ hệ thống, với các chân input default mang tên `"None"` (giới hạn tuần tự hóa AST) có giá trị literal float `0.000000`.
   - MapGet `978E232B4C3AB7D6986D5FA48D72386A` tiếp nhận fallback từ `C617508B` vào `Module.DeltaTime` và `Module.Lifetime`, đồng thời đọc `Particles.Age` (default `0.000`).
2. **Tích phân tuổi (`Age`):**
   - Op Add `35AD33A94BDA85CF6A58F7AB93EAA8D5`: Thực hiện phép cộng số học IEEE 754:
     $$\text{Local.Module.UpdatedAge} = \text{Particles.Age} + \text{Module.DeltaTime}$$
   - MapSet `7E54F7414492DBA3E649DAA0BCB3A8E2` lưu trữ cả hai trạng thái: `Local.Module.NonUpdatedAge` (tuổi trước khi cộng) và `Local.Module.UpdatedAge` (tuổi sau khi cộng).
3. **Epsilon bảo vệ chia không (`LifetimeSafe`):**
   - Op Max `2C49C012476247C6B0072892256AA081`: Chân A nhận `Module.Lifetime`, chân B unlinked có giá trị literal default `0.000010` ($\epsilon = 10^{-5}$):
     $$\text{Local.Module.LifetimeSafe} = \max(\text{Module.Lifetime},\, 10^{-5})$$
   - Giá trị `LifetimeSafe` này triệt tiêu hoàn toàn lỗi chia cho 0 hoặc lỗi phép chia số học khi tính `NormalizedAge` và phép toán Modulo ở các nhánh hạ lưu.

### B. Nhận Diện Khung Hình Đầu Tiên (`FirstFrame`) & Tái Kích Hoạt Trong Vòng Lặp

1. **Khung hình khởi tạo ban đầu:**
   - MapGet `A492EB2D4F920F18F2E0F988FBF9C4A8` đọc `Local.Module.NonUpdatedAge`.
   - Op Equal `19B1509A4662E4080DC180AC7EF7AAF5`: So sánh `NonUpdatedAge == 0.0`. Nếu đúng, hạt đang ở khung hình đầu tiên kể từ khi sinh ra.
   - MapSet `052DF36144727F34A569CEAD408A84C8`: Ghi nhận cờ khởi tạo vào `Transient.FirstFrame` và `Output.Module.FirstFrame`.
2. **Đa hợp tái kích hoạt trong chế độ vòng lặp (`Loop Particles Lifetime`):**
   - MapGet `BBDBCB40472F4F994B3EDFBF64D70CCC` đọc `UpdatedAge`, `LifetimeSafe`, `NonUpdatedAge` và cờ boolean `Module.Loop Particles Lifetime`.
   - Op Greater Than Or Equal `CAED8D7E4C0DA0CD505F2BB6289540C0`: Kiểm tra $\text{UpdatedAge} \ge \text{LifetimeSafe}$ (chạm ngưỡng hết vòng đời của một chu kỳ lặp).
   - Op Equal `79408E6E4374EE98163892B75CB9E8B5`: Kiểm tra $\text{NonUpdatedAge} == 0.0$.
   - Op Logic OR `D44ED69A491EFA38CA1F9387FC466CD3`: Tính điều kiện:
     $$(\text{UpdatedAge} \ge \text{LifetimeSafe}) \lor (\text{NonUpdatedAge} == 0.0)$$
   - Node Select `5164293645CBC54BDB30E2A15658F842`:
     * Chân Selector nối với `Module.Loop Particles Lifetime`.
     * Nếu `True`: Xuất kết quả của node OR `D44ED69A` (cờ `FirstFrame` được bật lại ở mỗi ranh giới chu kỳ lặp).
     * Nếu `False`: Xuất kết quả của node Equal `79408E6E` (chỉ bật ở frame 0 duy nhất).
   - MapSet `5B2C22A5430A91992F6FBBB418789A4E` ghi đè giá trị chọn lọc này vào `Transient.FirstFrame` và `Output.Module.FirstFrame`.

### C. Hai Nhánh Static Switch `Kill Particles When Lifetime Has Elapsed` (`3367D99E`)

Đồ thị phân nhánh qua Static Switch `3367D99E4A5B389B3A9AF2807EAF8245`, xuất ra `Output Compiler Tag` (`08A1E769`) rồi kết nối vào `Output Module` (`B70EDAEE`):

#### 1. Nhánh True: Hạt Có Vòng Đời Hữu Hạn (`MapSet 5E62AF744B714A90C212B98C53FE3C56`)
- **Điều kiện miễn tử khung hình đầu tiên (FirstFrame Immunity):**
  * Op Greater Than `608B85FD4A557FC1A95873B535B6BB06`: Kiểm tra `Lifetime > 0.000001` (ngưỡng dương tối thiểu $10^{-6}$).
  * Op Logic AND `56F6E02A4D0C8AFF04CE8B9A2696708E`: Kết hợp `Transient.FirstFrame AND (Lifetime > 1e-6)`. Nếu hạt đang ở frame đầu tiên và có thời gian sống hợp lệ, hạt được đảm bảo sống sót tối thiểu 1 tick ngay cả khi $\Delta t > \text{Lifetime}$.
- **Điều kiện sống theo tuổi thọ:**
  * Op Less Than `7B10A15F480BAA3490B00DB12150B918`: Kiểm tra $\text{UpdatedAge} < \text{LifetimeSafe}$.
- **Tổng hợp điều kiện sống sót:**
  * Op Logic OR `2D70A09E42FE45CDB4BE079EED28CC85`: Ghép `[FirstFrame AND (Lifetime > 1e-6)] OR (UpdatedAge < LifetimeSafe)`.
  * Op Logic AND `2DE85E594CA6BC74EAE1629606308AE8`: Kết hợp với `DataInstance.Alive` truyền từ thượng lưu (qua reroute `2967EB0A`):
    $$\text{DataInstance.Alive}_{\text{new}} = \text{DataInstance.Alive}_{\text{upstream}} \land \Big( [\text{FirstFrame} \land (\text{Lifetime} > 10^{-6})] \lor (\text{UpdatedAge} < \text{LifetimeSafe}) \Big)$$
- **Tính toán `NormalizedAge` có kẹp:**
  * Op Divide `E2D12CFA4C080ECBC9469AAD2D28F165`: Tính $\text{Age} / \text{LifetimeSafe}$.
  * Function Call `Saturate Float` (`A4BB80C74F8B67B88DA144BD9D530B4A`): Gọi hàm thư viện `/Niagara/Functions/Math/SaturateFloat`, kẹp chặt giá trị vào đoạn $[0.0, 1.0]$.
  * Ghi ra `Particles.NormalizedAge` trong MapSet `5E62AF74`.
- **Compiler Tags:** Thiết lập literal `bIsInfinitelyLived = false`, `bCanDieWhenEmitterDeactivates = true`.

#### 2. Nhánh False: Hạt Sống Vĩnh Viễn / Vòng Lặp (`MapSet AAF4A4F34C72C0DBD9B765B862231DF0`)
- **Quấn tuổi theo chu kỳ (Modulo Loop):**
  * Op Modulo `216EAA4147B717C1FB5B1E831A3945B0`: Tính $\text{UpdatedAge} \pmod{\text{LifetimeSafe}}$.
  * Node If `EF6BCF024D958D150A58779BA9F33767`: Dựa trên cờ `Module.Loop Particles Lifetime`, nếu `True` lấy giá trị Modulo, nếu `False` giữ nguyên `UpdatedAge` không quấn.
  * Giá trị này được ghi vào `Particles.Age` của MapSet `AAF4A4F3`.
- **Tính toán `NormalizedAge` không kẹp:**
  * Op Divide `D3826A30458D1693C7A933B9BABECB81`: Tính trực tiếp $\text{Age} / \text{LifetimeSafe}$ và nối thẳng vào MapSet `AAF4A4F3:Particles.NormalizedAge` mà **không** đi qua node Saturate hay Clamp nào. Trong chế độ không loop, `NormalizedAge` có thể vượt quá $1.0$.
- **Cơ chế tiêu hủy khi Emitter Deactivate:**
  * MapGet `B0E1B9DA4955D0481374D18A6D4D4AAB` đọc `Module.Let Infinitely Lived Particles Die When Emitter Deactivates`, `Emitter.ExecutionState`, và `System.ExecutionState`.
  * Op Subtract `96CD6946488D60400324B5908350A3C1`: Tính $\text{LifetimeSafe} - 0.000100$ (trừ bớt biên sai số $10^{-4}$).
  * Op Greater Than `03C77A204F7BF3197A983390A8521911`: Kiểm tra $\text{Age} > \text{LifetimeSafe} - 0.000100$.
  * Op Logic AND `0166AEC4` và `F450A572`: Nếu Emitter/System đã ngừng kích hoạt (ExecutionState $\neq$ Active), người dùng bật cờ cho phép hạt chết, VÀ hạt đã đạt ngưỡng hết chu kỳ hiện tại:
  * Node If `1DE1679C45236603C32FC082B84D8EBE`:
    - Chân `bool if True`: Unlinked với literal default `false` (ghi `DataInstance.Alive = false` để tiêu hủy hạt).
    - Chân `bool if False`: Nhận liên kết trực tiếp từ `DataInstance.Alive` thượng lưu (qua reroute `C046F171`).
  * Ghi vào `DataInstance.Alive` của MapSet `AAF4A4F3`.
- **Compiler Tags:** Thiết lập literal `bIsInfinitelyLived = true`, `bCanDieWhenEmitterDeactivates` lấy theo tham số module.

### D. Ranh Giới Kỹ Thuật & Giới Hạn Kiến Trúc

1. **Phân biệt cờ `DataInstance.Alive = false` với việc giải phóng bộ nhớ hạt tại runtime:**
   - Việc gán `DataInstance.Alive = false` trong đồ thị module chỉ đơn thuần là ghi giá trị boolean `false` vào kênh dữ liệu của instance hạt trên Particle Data Buffer.
   - Hành vi loại bỏ thực tế (particle destruction), hoán đổi dồn mảng hạt (array compaction / swap-with-last) và cập nhật số lượng hạt còn sống (`ActiveParticlesCount`) diễn ra ở tầng thực thi VectorVM / GPU Compute của Niagara runtime sau khi toàn bộ giai đoạn mô phỏng kết thúc, chứ không giải phóng bộ nhớ ngay lập tức tại thời điểm node thực thi.
2. **Xử lý `Lifetime <= 0` trong nhánh hữu hạn (Kill=true):**
   - Khi `Lifetime <= 0`, Op Max `2C49C012` kẹp giá trị về $\text{LifetimeSafe} = 0.000010$ ($10^{-5}$).
   - Phép so sánh `Lifetime > 0.000001` (`608B85FD`) trả về `false`, tước bỏ hoàn toàn quyền miễn tử FirstFrame (`56F6E02A = false`).
   - Tuy nhiên, điều kiện sống sót vẫn phụ thuộc vào:
     $$\text{DataInstance.Alive}_{\text{new}} = \text{DataInstance.Alive}_{\text{upstream}} \land (\text{UpdatedAge} < \text{LifetimeSafe})$$
     với $\text{UpdatedAge} = \text{Particles.Age} + \text{Module.DeltaTime}$.
   - **Ví dụ minh họa:** Nếu $\text{Age} = 0$, $\text{Module.DeltaTime} = 0$, $\text{Lifetime} = 0$, thì $\text{UpdatedAge} = 0 < 10^{-5}$ vẫn **ĐÚNG**, do đó hạt chưa bị tiêu hủy ngay tại tick đầu tiên nếu `DataInstance.Alive` thượng lưu là `true`.
   - **Lưu ý về DeltaTime:** Không được mặc định $\Delta t$ luôn $\ge 10^{-5}$; $\text{Module.DeltaTime}$ có thể bằng $0$ hoặc bị override bởi logic thượng lưu, substepping hoặc tạm dừng mô phỏng. Khi $\text{UpdatedAge} \ge 10^{-5}$ (thường xảy ra ở frame kế tiếp hoặc khi $\Delta t$ thực tế $\ge 10^{-5}$), điều kiện $\text{UpdatedAge} < \text{LifetimeSafe}$ mới trở thành `false` và tiêu hủy hạt.
   - **Phạm vi áp dụng:** Cơ chế này chỉ tồn tại trong nhánh tiêu hủy hữu hạn (`Kill Particles When Lifetime Has Elapsed = true`). Trong nhánh không tiêu hủy (`Kill=false`), biến `Lifetime` không kiểm soát việc hạt chết mà hạt chỉ chết khi Emitter/System deactive và vượt qua ngưỡng $\text{LifetimeSafe} - 10^{-4}$.
3. **Bảo toàn bất biến `DataInstance.Alive` thượng lưu (Không hồi sinh hạt):**
   - Ở nhánh True, điều kiện sống sót được AND logic với `DataInstance.Alive` thượng lưu qua node `2DE85E59`.
   - Ở nhánh False, chân `bool if False` của node If `1DE1679C` nhận trực tiếp `DataInstance.Alive` thượng lưu.
   - Do đó, nếu một hạt đã bị đánh dấu `Alive = false` từ trước (ví dụ bởi module `KillParticles` hoặc sự kiện va chạm đặt phía trước `ParticleState`), `ParticleState` **không bao giờ** hồi sinh lại hạt đó.
4. **Vắng mặt module `ParticleState` không đồng nghĩa với hạt sống vĩnh viễn:**
   - Việc không đặt `ParticleState` trong `Particle Update` chỉ khiến `Age` không được tự động tăng và cơ chế kiểm tra `Age >= Lifetime` của module này không chạy.
   - Hạt vẫn có thể bị tiêu hủy bình thường bởi các module khác như `KillParticles`, `Collision` (khi bật Kill on Collision), Event Handlers nhận sự kiện Death, Custom Scratch Pad, hoặc khi Emitter bị hủy/reset hoàn toàn.

### E. Lỗi Thường Gặp và Cách Debug
- **Triệu chứng 1: Nhầm lẫn về hành vi lặp (Loop) giữa hai nhánh Kill:**
  * *Nguyên nhân:* Hiểu nhầm rằng bật `Loop Particles Lifetime = true` trong nhánh hữu hạn (`Kill = true`) sẽ tự động modulo quấn lại `Particles.Age`. Thực nghiệm đồ thị chứng minh:
    - Logic Modulo (`216EAA41`) và node If chọn Age quấn (`EF6BCF02`) **chỉ kết nối độc quyền vào MapSet AAF4A4F3 của nhánh False (`Kill = false`)**.
    - Ở nhánh True (`Kill = true`), MapSet `5E62AF74` nhận trực tiếp `Local.Module.UpdatedAge` (qua reroute `E61295AE` $\leftarrow$ `679E86E6`), hoàn toàn không có phép modulo. Bật `Loop Particles Lifetime` ở nhánh True chỉ tác động lên node Select `51642936` để tái kích hoạt `Transient.FirstFrame` khi $\text{UpdatedAge} \ge \text{LifetimeSafe}$.
    - Do `Particles.Age` ở nhánh True tăng đơn điệu không quấn, `Particles.NormalizedAge` đi qua `SaturateFloat` (`A4BB80C7`) sẽ bão hòa ở $1.0$ chứ không nhảy giật về $0$.
  * *Cách debug / xử lý:* Nếu muốn hạt quấn tuổi tuần hoàn và đặt lại chu kỳ `NormalizedAge` từ $0 \to 1$, phải tắt `Kill Particles When Lifetime Has Elapsed` (chuyển sang nhánh False) và bật `Loop Particles Lifetime = true`.
- **Triệu chứng 2: Hạt có `Lifetime <= 0` bị tiêu hủy:**
  * *Nguyên nhân:* Khi `Lifetime <= 0` ở nhánh `Kill = true`, phép so sánh `Lifetime > 1e-6` trả về `false`, tước quyền miễn tử FirstFrame. Khi đó, thời điểm hạt chết phụ thuộc hoàn toàn vào điều kiện $\text{UpdatedAge} < 10^{-5}$. Trong điều kiện thông thường ($\Delta t \ge 10^{-5}$ s), $\text{UpdatedAge} \ge 10^{-5}$ ngay ở frame đầu tiên khiến hạt bị gán `Alive = false` lập tức. Nếu $\Delta t = 0$ hoặc bị override nhỏ hơn $10^{-5}$, hạt sẽ tồn tại tạm thời cho đến khi tích lũy tuổi $\ge 10^{-5}$.
  * *Cách debug / xử lý:* Kiểm tra module khởi tạo tuổi thọ ở Particle Spawn (ví dụ `InitializeParticle`), bảo đảm `Lifetime` luôn là số thực dương lớn hơn độ dài bước tích phân $\Delta t$.
- **Triệu chứng 3: Hạt sống mãi không chịu biến mất dù emitter đã tắt:**
  * *Nguyên nhân:* Tắt `Kill Particles When Lifetime Has Elapsed` (chuyển sang nhánh Infinite) nhưng không bật `Let Infinitely Lived Particles Die When Emitter Deactivates`.
  * *Cách debug / xử lý:* Bật cờ `Let Infinitely Lived Particles Die When Emitter Deactivates` trên module `ParticleState`.

### F. Ví Dụ Production
Trong hệ thống Particle Update chuẩn của Niagara:
1. Đặt `ParticleState` ở dòng đầu tiên của `Particle Update` để cập nhật `Age` và `NormalizedAge` trước khi các module phụ thuộc thời gian khác (như `Color`, `Scale Sprite Size`, `Curl Noise Force`, `Drag`) thực thi.
2. Các module phía sau (ví dụ `ScaleColor`) đọc `Particles.NormalizedAge` đã được kẹp chính xác $[0.0, 1.0]$ để nội suy dải màu phai dần (fade out) mượt mà về cuối đời của hạt.

---

## 2. Module `Scale Color`

- **Object Path:** `/Niagara/Modules/Update/Color/ScaleColor`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Update/Color/ScaleColor.uasset`
- **Script Usage:** `Module` (Hỗ trợ gọi trong Particle Update và Particle Spawn; thực nghiệm đồ thị chứng minh các MapSet ghi trực tiếp vào thuộc tính cấp hạt `Particles.Color`).
- **Trạng thái nghiên cứu:** `explained` (Đã đối chiếu thực nghiệm toàn bộ đồ thị qua live MCP session: 48 nodes, 170 pins, MD5: `5413688656d08f549f8eca97213d57d1`, `nodes_truncated: false`, `pins_truncated: false`, `called_scripts: []`). 6 targeted structural assertions trong Suite 22 PASS (SC-01 đến SC-06) cùng 13 negative mutation tests (NEG-80 đến NEG-92) trong Suite 17.

### A. Cơ Chế Base Color Fallback, Biến Tạm Transient & Giới Hạn Vòng Đời
- **Không đọc đè `Particles.Color` làm màu cơ sở:** Module **không** đọc `Particles.Color` rồi nhân đè liên tục qua từng frame (`Color = Color * Scale`). Nếu làm như vậy trong Particle Update, màu của hạt sẽ bị nhân lũy thừa cấp số nhân qua từng tick ($Color \times Scale^N$), khiến màu biến mất về 0 hoặc phát nổ số học chỉ sau vài frame.
- **Cơ chế Base Color Fallback:** Cả 4 chế độ đều đọc biến module `Module.Color Value To Scale`. Chân cắm default input của biến này được nối từ các node MapGet đọc `Particles.Initial.Color` (`CB74FABB`, `5E95D684`, `9673E50C`, `52014933`), với giá trị literal mặc định cuối cùng là `(R=1.000000, G=1.000000, B=1.000000, A=1.000000)`.
- **Giới hạn ánh xạ pin mặc định trong AST:** Các chân cắm default của MapGet mang tên pin `'None'` mà không có bảng ánh xạ C++ `PinOutputToPinDefaultPersistentId` được serialize trong raw dump JSON (đây là giới hạn tuần tự hóa đã ghi nhận tương tự AddVelocity). Các chân này nhận fallback từ `Particles.Initial.Color` với giá trị literal default dự phòng `(1,1,1,1)`.
- **Tích lũy hệ số bằng `Transient.ParticleColorScaleFactor`:** Đồ thị đọc biến tạm `Transient.ParticleColorScaleFactor` (LinearColor, default literal `(1,1,1,1)`). Hệ số scale của module hiện tại được nhân dồn vào `Transient.ParticleColorScaleFactor`, sau đó mới nhân với `Module.Color Value To Scale` để cho ra giá trị ghi vào `Particles.Color`. Cơ chế này cho phép nhiều module `ScaleColor` xếp chồng (stacking) trong cùng một frame tick: module sau đọc `Transient.ParticleColorScaleFactor` đã được cập nhật bởi module trước để nhân tiếp.
- **Giới hạn kết luận vòng đời Transient:** Đồ thị tĩnh của module chỉ thể hiện việc đọc và ghi `Transient.ParticleColorScaleFactor` trong một lượt thực thi của module. Đồ thị tĩnh **không** chứng minh vòng đời của biến `Transient` qua nhiều frame tick (việc biến có tồn tại hay bị reset qua các tick kế tiếp phụ thuộc vào cơ chế quản lý lifecycle của Transient trong C++ runtime của Niagara và cần kiểm chứng runtime/telemetry thực tế).

### B. Bốn Chế Độ Trong Static Switch `Scale Mode` (`2DE5F5B94703B4C57239F9818E767235`)
Đồ thị phân nhánh qua Static Switch `Scale Mode` (node `2DE5F5B9`), kết nối đầu ra trực tiếp tới `Output Module` (`B70EDAEE475EAECA72637F85602F3DCC:OutputMap`):

1. **Mode 0: Separate RGB and Alpha (`MapSet AAF4A4F34C72C0DBD9B765B862231DF0`):**
   - Tách riêng điều khiển kênh màu RGB và độ mờ Alpha:
     * Static Switch `ScaleRGB` (`4971F7FE4E5B76CC83CD199B61ED2B65`): Nhánh True đọc `Module.Scale RGB` (`Vector3f`), nhánh False dùng default literal `1.0, 1.0, 1.0`.
     * Static Switch `ScaleA` (`667275E0446FE20DD02986A18F8A2EC4`): Nhánh True đọc `Module.Scale Alpha` (`NiagaraFloat`), nhánh False dùng default literal `1.0`.
   - Node Convert `D468CDCE4D980FD73F9C3989672F2FE0`: Ghép `Vector3f` (RGB từ `Input0`) và `NiagaraFloat` (Alpha từ `Input2`, liên kết hai đầu với ScaleA) thành `LinearColor` (`Output0`).
   - Op Multiply `DDD1CEEE4B253AD58E88B49EB404AFF2`: Nhân `Transient.ParticleColorScaleFactor` với vector scale vừa ghép, ghi vào `Transient.ParticleColorScaleFactor` của MapSet `AAF4A4F3`.
   - Op Multiply `9AA78F5E4BA5CF8322368281C61F3B78`: Chân B nhận hệ số scale mới với liên kết hai đầu từ `DDD1CEEE:Result`, nhân `Module.Color Value To Scale` với hệ số này, ghi vào `Particles.Color` của MapSet `AAF4A4F3`.

2. **Mode 1: Scale RGBA Together (`MapSet CA6330DA4674C5081C10F6B0CA027568`):**
   - Đọc một vector 4 chiều duy nhất `Module.Scale RGBA` (`Vector4f`, default literal `1.0, 1.0, 1.0, 1.0`).
   - Static Switch `ScaleRGBA` (`EC9D433441B262B8A2FD1485ECEA25F3`):
     * **Nhánh True:**
       - Op Multiply `8C6D4A75481437CD92D488952D7F3E53`: `NewScaleFactor = Module.Scale RGBA * Transient.ParticleColorScaleFactor`, cấp vào `TransientColor if true`.
       - Op Multiply `D0331CF1481A968345F377BB689A37DE`: Chân B nhận liên kết hai đầu từ `8C6D4A75:Result`, tính `NewColor = Module.Color Value To Scale * NewScaleFactor`, cấp vào `LinearColor if true`.
     * **Nhánh False (Bypass Passthrough):** Đi qua các Reroute nodes được xác thực đầy đủ hai đầu: Reroute `E9B29DAC` dẫn `Module.Color Value To Scale` vào `LinearColor if false`; chuỗi Reroute `F5DB2E62` $\to$ `039C892C` dẫn `Transient.ParticleColorScaleFactor` vào `TransientColor if false`, giữ nguyên màu cơ sở và scale factor ban đầu mà không thực hiện phép nhân.
   - Ghi ra MapSet `CA6330DA`: cập nhật `Particles.Color` và `Transient.ParticleColorScaleFactor` với xác thực liên kết hai chiều.

3. **Mode 2: Linear Color Curve (`MapSet FD503E0C431C7E29B1C0B3843B710C90`):**
   - Đọc đối tượng đường cong màu `Module.Linear Color Curve` (Data Interface `NiagaraDataInterfaceColorCurve`, default unlinked input node `8FA4AD1B4F310454C707918473862509`).
   - Static Switch `Script.Context` (`4DB36F1C4E91ABAE00FE678DA0A5642B`) quyết định nguồn chỉ số lấy mẫu thời gian `Module.Curve Index`:
     * `Particle`: đọc `Particles.NormalizedAge` (MapGet `9CDC86254559185C68D57EA84471EC0B`).
     * `Emitter`: đọc `Emitter.NormalizedLoopAge` (MapGet `0F6AC3614459E00463F0A49267AD3B78`).
     * `System`: đọc `System.NormalizedLoopAge` (MapGet `4B66884B431E262CB902D4A649FCC023`).
   - Function Call `Sample Color Curve` (`5A31601044D81812884FBC8AF64F5CBB`): Lấy mẫu trên Data Interface ColorCurve tại vị trí `Curve Index`, trả về `LinearColor`.
   - Op Multiply `B104254A401D24C3AE11368C7000B207`: `NewScaleFactor = CurveSample * Transient.ParticleColorScaleFactor`.
   - Op Multiply `E7483FF54536754B2842B0931DD15A36`: Chân B nhận liên kết hai đầu từ `B104254A:Result`, tính `NewColor = Module.Color Value To Scale * NewScaleFactor`.
   - Ghi ra MapSet `FD503E0C`: cập nhật `Particles.Color` và `Transient.ParticleColorScaleFactor` với xác thực liên kết hai chiều.

4. **Mode 3: Linear Color (`MapSet 5BEB27264BBC5249E62E83AA929CA7C2`):**
   - Đọc trực tiếp biến màu `Module.Color Scale` (`LinearColor`, default literal `(R=1, G=1, B=1, A=1)`).
   - Op Multiply `834A60F0434D39298038DDAB6874B399`: `NewScaleFactor = Transient.ParticleColorScaleFactor * Module.Color Scale`.
   - Op Multiply `DD2EEB5E401F003BCE0B5BA7B496918A`: Chân B nhận liên kết hai đầu từ `834A60F0:Result`, tính `NewColor = Module.Color Value To Scale * NewScaleFactor`.
   - Ghi ra MapSet `5BEB2726`: cập nhật `Particles.Color` và `Transient.ParticleColorScaleFactor` với xác thực liên kết hai chiều.

### C. Tính Chất Toán Học & Giới Hạn Kiểm Chứng Thực Tế
- **Không có Clamp / Saturate trong root graph:** Đồ thị gốc hoàn toàn không chứa bất kỳ node Clamp hay Saturate nào (`Clamp/Saturate node count = 0`).
- **Giới hạn kiểm chứng Native ColorCurve:** Việc không có Clamp/Saturate trong root graph chỉ áp dụng cho các phép toán Multiply số học trong đồ thị module. Đối chiếu mã nguồn C++ của Data Interface `UNiagaraDataInterfaceColorCurve` (`NiagaraDataInterfaceColorCurve.cpp:236-256`):
  * **Nhánh LUT (`SampleCurveInternal<true>`):** Kẹp tọa độ lấy mẫu:
    $$\text{RemappedX} = \text{FMath::Clamp}(\text{NormalizeTime}(X) \times \text{LUTNumSamplesMinusOne},\, 0.0\text{f},\, \text{LUTNumSamplesMinusOne})$$
    Tọa độ bảng tra bị kẹp chặt trong `[0.0, LUTNumSamplesMinusOne]`.
  * **Nhánh Direct Curve Evaluation (`SampleCurveInternal<false>`):** Gọi trực tiếp hàm đánh giá đa thức đường cong:
    $$\text{FLinearColor}(\text{RedCurve.Eval}(X),\, \text{GreenCurve.Eval}(X),\, \text{BlueCurve.Eval}(X),\, \text{AlphaCurve.Eval}(X))$$
  * **Ranh giới kết luận:** Tuyệt đối không kết luận mọi chế độ đều clamp. Nhánh `Eval(X)` không bị kẹp mà phụ thuộc hoàn toàn vào cấu hình ngoại suy (extrapolation: Constant, Linear, Cycle, Oscillate) của `FRichCurve`. Chỉ có nhánh bảng tra LUT (`bUseLUT = true`) mới kẹp tọa độ lấy mẫu.
- **Bảo toàn dải động cao (HDR):** Các kênh màu $R, G, B > 1.0$ được truyền trực tiếp qua các phép nhân IEEE 754 float mà không bị cắt tỉa (unclamped). Đây là cơ chế nền tảng cho phép artist scale màu Emissive phát sáng rực rỡ để kích hoạt Bloom trên Post Process.
- **Quy luật về giá trị âm:** Giá trị âm trong input không đồng nghĩa với việc kết quả `Particles.Color` luôn mang dấu âm. Dấu của kết quả số học phụ thuộc vào tích của các thừa số tham gia phép nhân float: nếu cả màu cơ sở và hệ số scale đều âm, tích của chúng sẽ là một số dương ($(-a) \times (-b) = +ab$). Tương tự, nếu nhân thêm một hệ số âm nữa từ module ScaleColor tiếp theo, dấu sẽ đảo ngược tiếp. Do đó, dấu của `Particles.Color` phụ thuộc hoàn toàn vào tích chẵn/lẻ của các thừa số âm tham gia chuỗi nhân.

### D. Phân Định Rõ Ràng Giữa Thuộc Tính Mô Phỏng và Kết Quả Render
- **Bản chất thuộc tính hạt:** `Particles.Color` thuần túy là một vector số học 4 chiều (`FLinearColor` gồm 4 số thực 32-bit: R, G, B, A) được lưu trên Particle Data Buffer. Đồ thị Niagara chỉ tính toán và ghi giá trị số học vào buffer này.
- **Sự phụ thuộc vào Material Shader:** Hình ảnh hiển thị trực quan cuối cùng trên màn hình phụ thuộc hoàn toàn vào cấu hình của Material liên kết với Renderer:
  * **Material Blend Mode:**
    - `Translucent`: Thường nội suy màu theo Alpha: $Color_{\text{out}} = Color_{\text{particle}} \times \text{Alpha} + Color_{\text{scene}} \times (1 - \text{Alpha})$.
    - `Additive`: Bỏ qua hoặc cộng dồn trực tiếp năng lượng phát sáng: $Color_{\text{out}} = Color_{\text{particle}} + Color_{\text{scene}}$. Trong chế độ Additive, kênh Alpha có thể không có tác dụng làm trong suốt trừ khi Material nhân $RGB \times Alpha$ trước khi xuất Emissive.
    - `Masked` / `Opaque`: Phụ thuộc vào ngưỡng Clip Value hoặc bỏ qua Alpha hoàn toàn.
  * **Shading Model:** `Unlit` đưa trực tiếp vào Emissive Color; `Default Lit` bị ảnh hưởng bởi ánh sáng môi trường, normal map và shadow.
  * **Tonemapper & Exposure:** Quyết định mức độ nén dải sáng HDR của các giá trị RGB lớn hơn 1.0 khi xuất ra màn hình SDR/HDR.
- **Cảnh báo:** Tuyệt đối không suy diễn cảm quan thị giác (như "hạt chắc chắn mờ dần" hay "hạt phát sáng") chỉ dựa vào đồ thị Niagara mà không đối chiếu Material Shading Model và Blend Mode.

### E. Gotchas, Lỗi Thường Gặp và Cách Debug
- **Triệu chứng 1: ScaleColor không có tác dụng khi đổi màu hạt ở module trước đó:**
  * *Nguyên nhân:* Module trước đó ghi đè trực tiếp vào `Particles.Color` nhưng không cập nhật `Particles.Initial.Color`. `ScaleColor` đọc `Module.Color Value To Scale` (mặc định lấy `Particles.Initial.Color`), do đó sẽ scale trên màu gốc ban đầu chứ không scale trên màu do module trước gán đè.
  * *Cách debug / xử lý:* Gán biến `Module.Color Value To Scale` của module `ScaleColor` trỏ tới `Particles.Color` nếu muốn scale tiếp trên màu hiện tại, hoặc bảo đảm module khởi tạo màu ghi đúng vào `Particles.Initial.Color`.
- **Triệu chứng 2: Đặt ScaleColor trong Emitter Update hoặc System Update không đổi màu:**
  * *Nguyên nhân:* Mặc dù có switch `Script.Context` hỗ trợ lấy `Emitter.NormalizedLoopAge` và `System.NormalizedLoopAge`, cả 4 nhánh MapSet đều ghi kết quả vào thuộc tính mảng hạt `Particles.Color`. Ở cấp Emitter/System không tồn tại Particle Data Instance để nhận giá trị này.
  * *Cách xử lý:* Chỉ sử dụng `ScaleColor` trong Particle Spawn hoặc Particle Update stage.
- **Triệu chứng 3: Nhầm lẫn về hành vi kẹp (Clamp) và ngoại suy (Extrapolation) của ColorCurve:**
  * *Nguyên nhân:* Cho rằng đường cong màu luôn kẹp hoặc luôn ngoại suy tự do ngoài dải $[0, 1]$. Thực tế phụ thuộc cờ cấu hình `bUseLUT`: ở chế độ LUT (`SampleCurveInternal<true>`), tọa độ lấy mẫu bị kẹp chặt vào phạm vi bảng tra `[0.0, LUTNumSamplesMinusOne]`; ở chế độ Direct Eval (`SampleCurveInternal<false>`), giá trị xuất ra phụ thuộc thiết lập `PreExtrapolation` và `PostExtrapolation` của `FRichCurve` (Linear, Constant, Cycle, Oscillate).
  * *Cách xử lý:* Nếu cần ngoại suy tự do theo thời gian hoặc index vượt quá $[0, 1]$, kiểm tra cấu hình `bUseLUT` của Data Interface và các thiết lập extrapolation của các đường cong kênh RGB/A trong Curve Editor.

---

## 3. Module `Scale Sprite Size`

- **Object Path:** `/Niagara/Modules/Update/Scale/ScaleSpriteSize`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Update/Scale/ScaleSpriteSize.uasset`
- **Script Usage:** `ParticleUpdateScript`
- **Trạng thái nghiên cứu:** `graph_unverified` (Asset uasset đã được xác thực tồn tại trên đĩa qua Test-Path; đồ thị đang chờ phiên UE để dump raw graph).

### A. Chức Năng
Điều khiển sự bung nở hoặc co rút của hạt theo thời gian.
$$\text{Particles.SpriteSize}_{\text{new}} = \text{Particles.SpriteSize}_{\text{initial}} \times \text{ScaleCurve}(\text{NormalizedAge})$$
- Rất phổ biến cho khói và vụ nổ: Lúc mới nổ kích thước nhỏ đặc quánh ($Scale = 0.2$), sau 0.5s bung to gấp 5 lần ($Scale = 1.0$) và loãng dần ra khi tản mát.

---

## 4. Module `Sprite Facing and Alignment`

- **Object Path:** `/Niagara/Modules/Update/Orientation/SpriteFacingAndAlignment`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Update/Orientation/SpriteFacingAndAlignment.uasset`
- **Script Usage:** `ParticleUpdateScript`
- **Trạng thái nghiên cứu:** `graph_unverified` (Asset uasset đã được xác thực tồn tại trên đĩa qua Test-Path; các nhánh căn chỉnh là suy diễn lý thuyết, đang chờ phiên UE để dump raw graph).

### A. Chức Năng và Các Chế Độ Quay Mặt
Quyết định cách mặt phẳng Sprite 2D xoay hướng về camera hoặc bám theo chuyển động:
1. **`Face Camera` (Mặc định):** Mặt hạt luôn vuông góc 100% với hướng nhìn của Camera (Billboard truyền thống).
2. **`Velocity Aligned` (Bám theo Vận tốc):**
   - Hạt tự động xoay và kéo dài trục Y theo vector vận tốc $\vec{V}$ của nó:
     $$\text{AlignmentVector} = \text{normalize}(\text{Particles.Velocity})$$
   - Chiều dài hạt có thể tỉ lệ thuận với độ lớn tốc độ $\lVert \vec{V} \rVert$ (Velocity Stretch).
   - Thích hợp cho: Tia lửa bắn ra (Sparks), giọt mưa rơi, tia máu văng.
3. **`Custom Facing Vector`:** Mặt hạt khóa cứng theo một hướng vector tùy biến trong không gian.

---

## 5. Module `Dynamic Material Parameters`

- **Object Path:** `/Niagara/Modules/Update/Material/DynamicMaterialParameters`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Update/Material/DynamicMaterialParameters.uasset`
- **Script Usage:** `ParticleUpdateScript`
- **Trạng thái nghiên cứu:** `graph_unverified` (Asset uasset đã được xác thực tồn tại trên đĩa qua Test-Path; mapping 4 vector DynamicParameter đang chờ phiên UE để dump raw graph).

### A. Giao Tiếp Dữ Liệu Thời Gian Thực Giữa Niagara và Material
`Dynamic Material Parameters` là "cây cầu" truyền dữ liệu mạnh mẽ nhất giữa CPU/GPU Simulation và Pixel Shader của Material:
- Cung cấp tới 4 vector 4 chiều độc lập:
  - `Param0` (X, Y, Z, W)
  - `Param1` (X, Y, Z, W)
  - `Param2` (X, Y, Z, W)
  - `Param3` (X, Y, Z, W)
- **Trong Material Editor:** Artist dùng node **`DynamicParameter`** để bắt đúng 4 kênh này.
- **Ứng dụng thực tế AAA:**
  - Kênh `Param0.X`: Truyền độ giãn hạt `Particles.Stretch` để Material tự làm hiệu ứng tách màu quang sai (Spectral Fringe) hoặc đổi độ sáng Emissive.
  - Kênh `Param0.Y`: Truyền chỉ số hòa tan `DissolveAmount` để Material làm hiệu ứng hạt cháy xém tan biến theo texture noise.
  - Kênh `Param0.Z`: Truyền góc xoay UV hoặc chỉ số lật trang SubUV.
