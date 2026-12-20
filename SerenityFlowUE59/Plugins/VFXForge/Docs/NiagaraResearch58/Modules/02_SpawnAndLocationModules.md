# Bóc Tách Chi Tiết Nhóm Module Khởi Tạo và Vị Trí (Spawn & Location Modules)

> **Phiên bản engine đối chiếu:** Unreal Engine `5.8.3`  
> **Source code đối chiếu:**  
> - `Engine/Plugins/FX/Niagara/Content/Modules/Spawn/Initialization/V2/InitializeParticle.uasset`  
> - `Engine/Plugins/FX/Niagara/Content/Modules/Spawn/Location/V2/ShapeLocation.uasset`  
> - `Engine/Plugins/FX/Niagara/Content/Modules/Emitter/SpawnBurst_Instantaneous.uasset`  
> - `Engine/Plugins/FX/Niagara/Content/Modules/Emitter/SpawnRate.uasset`  

---

## 1. Module `Initialize Particle V2`

- **Object Path:** `/Niagara/Modules/Spawn/Initialization/V2/InitializeParticle`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Spawn/Initialization/V2/InitializeParticle.uasset`
- **Script Usage:** `ParticleSpawnScriptInterpolated` (Thực thi một lần duy nhất tại thời điểm hạt được cấp phát sinh ra).
- **Trạng thái nghiên cứu:** `explained` (Đã đối chiếu thực nghiệm toàn bộ đồ thị 178 nodes, 742 pins qua active MCP session; khép kín đệ quy 100% qua 8 subroutines với `missing == 0`; 8 targeted structural assertions trong Suite 13 PASS; giữ `runtime_verified = 0`).
- **Bằng chứng kiểm tra thực nghiệm (Raw Dump):**
  - File dữ liệu thô: `Evidence/Raw/InitializeParticle_RawDump.json`
  - Chỉ số kiểm toán: `node_count`: 178 nodes, `returned_pin_total`: 742 pins, `custom_hlsl_node_count`: 0, `nodes_truncated`: **`false`**.
  - Dấu vân tay đồ thị: MD5 `8ece12b0735cdecf559395abe8c66aba`.
  - Phụ thuộc đệ quy: Gọi 7 subroutines trực tiếp và 1 subroutine gián tiếp cấp 2 (`TransformBase` qua `TransformVector`), tổng cộng 8 subroutines khép kín 100% (`missing == 0`).

---

### A. Chức Năng & Kiến Trúc Luồng Tham Số (Parameter Map Pipeline)

`Initialize Particle V2` là module khởi tạo thuộc tính hạt toàn diện và chuẩn mực nhất của Niagara trong UE 5.8. Đồ thị vận hành như một **đường ống định tuyến tuần tự (Sequential Pipeline)**: luồng Parameter Map bắt đầu từ `InputMap` (`2B45B5F2...`), lần lượt đi qua 6 trạm kiểm soát rẽ nhánh tĩnh (Static Switches) để thiết lập các nhóm thuộc tính vật lý và hiển thị, rồi kết thúc tại `Output Module` (`B70EDAEE...`).

```mermaid
flowchart TD
    InputMap["InputMap\n2B45B5F2"] --> S1["Trạm 1: Point Core Attributes\n(Position, Mass, Lifetime)"]
    S1 --> S2["Trạm 2: Color Attributes\n(Direct, Range, HSV)"]
    S2 --> S3["Trạm 3: Sprite Attributes\n(Size 5-Mode, Rotation 3-Mode, UV Scale)"]
    S3 --> S4["Trạm 4: Mesh Attributes\n(Scale 5-Mode, MeshIndex & Array Visibility)"]
    S4 --> S5["Trạm 5: Ribbon Attributes\n(Width, Twist, Facing, InitDistance)"]
    S5 --> S6["Trạm 6: Material Random\n(Write Material Random Switch)"]
    S6 --> OutputModule["Output Module\nB70EDAEE"]
```

---

### B. Bóc Tách 6 Trạm Thuộc Tính & 22 Nhánh Rẽ Biên Dịch Tĩnh (Static Switches)

Toàn bộ đồ thị tích hợp **22 node `NiagaraNodeStaticSwitch`** và **30 node `NiagaraNodeParameterMapSet`**, cho phép bộ biên dịch HLSL cắt tỉa triệt để (dead code stripping) các nhánh không sử dụng:

#### 1. Trạm 1: Thuộc Tính Cơ Bản Hạt (Point Core Attributes)
*   **Vị trí (`Position Mode` - GUID: `D64F2C344806917FB61F8D8D1A693AC7`):**
    *   `Unset`: Nối dây qua Reroute `A68C2978...` (không ghi đè vị trí, để các module Location phía sau xử lý).
    *   `Direct Set`: Nhận từ MapGet `BD2320A1:Module.Position` $\to$ ghi vào MapSet `A5DC5D30:Particles.Position`.
    *   `Simulation Position`: Gọi subroutine `SimulationPosition` (`ca4d7c42...`) $\to$ ghi vào MapSet `E174762F:Particles.Position`.
    *   *Offset vị trí:* Kèm 2 Static Switch phụ `UsePositionOffset` (`81F7455A...`, `81AB7EAB...`) cho phép chuyển đổi không gian tọa độ qua `TransformVector`.
*   **Khối lượng (`Mass Mode` - GUID: `B14395714D873A2A147720ACE0D87AFE`):**
    *   `Unset / (Mass of 1)`: Ghi mặc định literal `1.0` vào MapSet `738D4FC3:Particles.Mass`.
    *   `Direct Set`: Nhận từ MapGet `B121CAA9:Module.Mass` $\to$ ghi vào MapSet `F2E34503:Particles.Mass`.
    *   `Random`: Lấy mẫu trong dải `[Mass Min, Mass Max]` qua `CalculateRandomRangeFloat` $\to$ ghi vào MapSet `6C585712:Particles.Mass`.
*   **Vòng đời (`Lifetime Mode` - GUID: `3C49C56B4A7E9417101470821B6D1CB7`):**
    *   `Direct Set`: Nhận từ MapGet `F4478583478328C71BDB24AC9E269A6F:Module.Lifetime` $\to$ ghi vào MapSet `FE50750C44FE8B7588A9E48E89ABF1B0:Particles.Lifetime`.
    *   `Random`: Nhận dải ngẫu nhiên từ MapGet `327C5E5F:Module.Lifetime Min/Max` qua `CalculateRandomRangeFloat` $\to$ ghi vào MapSet `65A8F35A4660A19C86674F973F0F2CDF:Particles.Lifetime`.

#### 2. Trạm 2: Màu Sắc (Color Attributes via `Color Mode` - GUID: `3167F58F46A594FBF60751B3604DAC71`)
*   `Unset`: Đi qua Reroute `C7991C85...` (bảo lưu màu mặc định).
*   `Direct Set`: Nhận `Module.Color` $\to$ ghi vào MapSet `92315715:Particles.Color`.
*   `Random Range`: Nhận `Module.Color Minimum` và `Module.Color Maximum` $\to$ ghi vào MapSet `7A8CFB3C:Particles.Color`.
*   `Random Hue/Saturation/Value`: Gọi subroutine `HueShiftLinearColor` (`e0e29aa3...`) kết hợp 4 Static Switches tinh chỉnh độc lập (`AdjustHue` `B9D0B814...`, `AdjustSaturation` `46CE69F9...`, `AdjustValue` `D46EA73C...`, `AdjustAlpha` `5AC47E2C...`) $\to$ ghi vào MapSet `371D3438:Particles.Color`.

#### 3. Trạm 3: Thuộc Tính Sprite (Sprite Attributes)
*   **Kích thước Sprite (`Sprite Size Mode` - GUID: `25DDCF584C2BC9A22066CDA05FA9EE1A`):**
    *   `Unset`: Bỏ qua (Reroute `F6A10B65...`).
    *   `Uniform`: Nhận float `Module.Uniform Sprite Size` $\to$ sinh vector $(S, S)$ ghi vào MapSet `4C8BFB66:Particles.SpriteSize`.
    *   `Random Uniform`: Lấy ngẫu nhiên float trong `[Min, Max]` $\to$ gán đều hai trục ghi vào MapSet `008B5D06:Particles.SpriteSize`.
    *   `Non-Uniform`: Nhận vector 2D `Module.Sprite Size` $\to$ ghi vào MapSet `407D737A:Particles.SpriteSize`.
    *   `Random Non-Uniform`: Lấy ngẫu nhiên độc lập trục X và Y $\to$ ghi vào MapSet `027C55E9:Particles.SpriteSize`.
*   **Góc quay Sprite (`Sprite Rotation Mode` - GUID: `D4A5483749D6C690B4129798A3A19AAD`):**
    *   `Unset` (Reroute `DAE19CD7...`).
    *   `Direct Angle (Degrees)`: Nhận góc độ thô $\to$ ghi vào MapSet `EF39E469:Particles.SpriteRotation`.
    *   `Direct Normalized Angle (0-1)`: Nhân $360.0^\circ$ $\to$ ghi vào MapSet `54679BAC:Particles.SpriteRotation`.
    *   `Random`: Lấy mẫu góc ngẫu nhiên $\to$ ghi vào MapSet `27B06FD2:Particles.SpriteRotation`.
*   **Sprite UV Scale (`Sprite UV Mode` - GUIDs: `08C46EA6...`, `B170C05F...`):** Ghi nhận tỷ lệ lật/co giãn texture UV vào MapSet `51E205A4:Particles.UVScale`.

#### 4. Trạm 4: Thuộc Tính Mesh (Mesh Attributes)
*   **Tỷ lệ Mesh (`Mesh Scale Mode` - GUID: `DE4F6F5D4C65ACA4AE18B981D99AE1F8`):**
    *   Hỗ trợ tương tự 5 chế độ: `Unset` (`66C0E6A9...`), `Uniform` (`942612F8...`), `Random Uniform` (`11661203...`), `Non-Uniform` (`818DCA1E...`), `Random Non-Uniform` (`1900756B...`) $\to$ cam kết vào `Particles.Scale` (`Vector3f`).
*   **Lựa chọn Mesh đa hình (Mesh Index Selection):**
    *   Static Switch `Mesh Renderer Array Visibility Mode` (`5550EFDE41F07D931EBD15B8E75A5D87`): Điều phối chọn Mesh cố định (`A6868EBD...`) hoặc ngẫu nhiên (`7AFA3EA7...`).
    *   Static Switch `Wrap Index By Mesh Count` (`576487BB488D918C6ADE2EB1410F6589`): Kết nối với Data Interface `MeshRendererInfo` (`A5419082...`) để lấy modulo số lượng mesh thực tế, chống tràn chỉ mục mảng.

#### 5. Trạm 5: Thuộc Tính Ribbon (Ribbon Attributes)
*   `Ribbon Width Mode` (`504E75FC4D8B791A7A48CA9F8D117A1F`): Ghi `Particles.RibbonWidth` (`C355F469...`).
*   `Ribbon Twist Mode` (`9A0345514F6AE9F450C22AA8C3FA6EA1`): Ghi `Particles.RibbonTwist` (`B127179C...`).
*   `Ribbon Facing Mode` (`0CA63FF4471A4D907EACBFB364589334`): Nhận vector hướng mặt dải ruy-băng `Module.Ribbon Facing Vector` $\to$ ghi vào MapSet `CB2D087E:Particles.RibbonFacing`, đồng thời là chặng cuối đưa Parameter Map sang `Output Module` (`B70EDAEE...`).

#### 6. Trạm 6: Nhiễu Ngẫu Nhiên Vật Liệu (Material Random)
*   Static Switch `Write Material Random` (`5B969D5441D4238AEB6451A4D19A95F0`):
    *   Nhánh `true`: Ghi giá trị ngẫu nhiên vào `Particles.MaterialRandom` (`05A05D17...`) để Material Graph có thể đọc qua node `Particle Random` tạo biến thể shader giữa các hạt.
    *   Nhánh `false`: Bỏ qua, chỉ lưu vào namespace biến tạm `Module.Material Random` (`56B3734D...`).

---

### C. Phân Định Ranh Giới Cơ Chế Đồ Thị & Diễn Giải Runtime

1.  **Phần đã chứng minh từ đồ thị (Graph Proven):**
    *   Đồ thị `Initialize Particle V2` thuần túy là các phép gán biến tĩnh/ngẫu nhiên vào Parameter Map thông qua các chuỗi MapSet có điều kiện tĩnh.
    *   Khi một chế độ được đặt là `Unset`, Parameter Map đi tắt qua các Reroute node mà không thực thi `MapSet` cho thuộc tính đó trong module này. Điều này bảo toàn giá trị đã có sẵn từ upstream hoặc để các module phía sau quyết định.
    *   **Phạm vi kiểm toán Suite 13:** Bộ 8 targeted structural assertions (IP-01 đến IP-08) là **kiểm tra chọn lọc** trên 7 nhóm nhánh trọng tâm (Lifetime, Color, Sprite Size, Mesh Scale, Mass, Position, Ribbon Facing), **không phải kiểm toán toàn bộ 22 static switches**.
2.  **Diễn giải tầng Runtime Engine (`runtime_verified = 0`):**
    *   Việc một thuộc tính có bị loại bỏ hoàn toàn khỏi GPU buffer (`FNiagaraDataBuffer`) khi đặt `Unset` hay không phụ thuộc vào toàn bộ đồ thị Emitter (nếu Renderers hoặc các module Update phía sau vẫn yêu cầu thuộc tính đó thì buffer vẫn được cấp phát). Không thể khẳng định chỉ riêng việc đặt `Unset` trong `Initialize Particle` sẽ tự động thu hẹp kích thước byte của hạt trong VRAM.

---

### D. Production Gotchas & Sự Thật Kỹ Thuật Đối Chiếu

1.  **Lỗi Lifetime = 0 hoặc dải nghịch đảo:** Trong chế độ `Random`, nếu `Lifetime Min` lớn hơn `Lifetime Max`, hàm `CalculateRandomRangeFloat` sẽ sinh giá trị biên hoặc đảo dải gây đoản thọ hạt.
2.  **Quy ước Đơn vị Khối Lượng (Unit Mass Convention, không phải rào chắn chống crash duy nhất):**  
    Chế độ `Unset` của `Mass Mode` gán literal `1.0` (`738D4FC3...`) theo quy ước khối lượng chuẩn ($1.0\text{ kg}$). Cần lưu ý rằng `SolveForcesAndVelocity` **đã có sẵn rào chắn Mass Guard độc lập** tại node `Max` (`14A4F9EF...`) kẹp cận dưới literal `'0.000001'` ($\epsilon = 10^{-6}$, đã chứng minh tại assertion MG-01). Do đó, việc gán `Mass = 1.0` ở đây không phải là cơ chế duy nhất bảo vệ engine khỏi lỗi chia cho 0 hay NaN.
3.  **Tác dụng thực tế của chế độ `Unset`:** Đặt `Unset` giúp ngăn `InitializeParticle` ghi đè giá trị mặc định lên Parameter Map, cho phép các module chuyên biệt phía sau (như `ShapeLocation`, `AddVelocity`, hoặc module tự tạo) toàn quyền khởi tạo thuộc tính đó mà không bị xung đột thứ tự ghi đè.

---

## 2. Module `Shape Location V2`

- **Object Path:** `/Niagara/Modules/Spawn/Location/V2/ShapeLocation`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Spawn/Location/V2/ShapeLocation.uasset`
- **Script Usage:** `ParticleSpawnScriptInterpolated` (hỗ trợ phân nhánh linh hoạt Spawn, Update, Event qua Static Switch `Script.Usage`).
- **Trạng thái nghiên cứu:** `explained` (Đã đối chiếu thực nghiệm toàn bộ đồ thị 776 nodes, 3056 pins qua active MCP session; khép kín đệ quy 100% qua 23 subroutines với `missing == 0`; 8 targeted structural assertions trong Suite 14 PASS; giữ `runtime_verified = 0`).
- **Bằng chứng kiểm tra thực nghiệm (Raw Dump):**
  - File dữ liệu thô: `Evidence/Raw/ShapeLocation_RawDump.json`
  - Chỉ số kiểm toán: `node_count`: 776 nodes, `returned_pin_total`: 3056 pins, `custom_hlsl_node_count`: 0, `nodes_truncated`: **`false`**.
  - Dấu vân tay đồ thị: MD5 `4da0cde7734dbb18c9dadf352e19fe3d`.
  - Phụ thuộc đệ quy: Gọi 18 subroutines trực tiếp và 5 subroutines gián tiếp cấp 2/3 (`IsolateLongestVectorComponent`, `InvertQuaternion`, `MakeQuaternionFrom3BasisVectors`, `XYZRotationToQuaternion`, `MatrixToQuaternion`), tổng cộng 23 subroutines khép kín 100% (`missing == 0`).

---

### A. Chức Năng & Kiến Trúc Định Tuyến Đồ Thị (Routing Architecture)

`Shape Location V2` là module định vị không gian hạt toàn diện nhất trong Niagara UE 5.8, hỗ trợ lấy mẫu tọa độ hạt phân bố trên bề mặt hoặc trong thể tích của 6 khối hình học cơ sở.

Đồ thị bắt đầu từ `InputMap` (`2B45B5F2...`), chia thành các luồng song song tính toán hình học thông qua 4 Static Switch `Shape Primitive` (`EA6A5C00...`, `07CD9280...`, `9B2D6DFD...`, `6D09EC2D...`), sau đó hội tụ tại trạm chuẩn hóa không gian tọa độ (Transform Pipeline), cam kết vào `StackContext.Position` và `StackContext.Module.ShapePosition` qua MapSet `A18A413C...`, và đưa Parameter Map ra `Output Module` (`B70EDAEE...`) thông qua Switch `6D09EC2D...`.

```mermaid
flowchart TD
    InputMap["InputMap\n2B45B5F2"] --> PrimSwitch["Static Switch: Shape Primitive\n(EA6A5C00 / 6D09EC2D)"]
    PrimSwitch --> P1["1. Sphere\n(Random / Direct / Uniform, Lathe Profile)"]
    PrimSwitch --> P2["2. Cylinder\n(Random / Direct, Endcap Area Balancing)"]
    PrimSwitch --> P3["3. Box / Plane\n(Box 3D vs Plane 2D via 3F5C25C0)"]
    PrimSwitch --> P4["4. Torus\n(Torus vs TorusKnot via 202A789D)"]
    PrimSwitch --> P5["5. Ring / Disc\n(Circle vs Hexagon via 4C1D78CA)"]
    PrimSwitch --> P6["6. Cone\n(Spherical Cone vs Wedge via 1C33DAD6)"]
    P1 & P2 & P3 & P4 & P5 & P6 --> XForm["Transform Pipeline\n(Default vs Custom Matrix, LocalSpace, OwnerScale)"]
    XForm --> MapSet["MapSet A18A413C\n(StackContext.Position, ShapePosition, ShapeNormal)"]
    MapSet --> OutputModule["Output Module\nB70EDAEE"]
```

---

### B. Bóc Tách 6 Khối Hình Học Cơ Bản (6 Shape Primitives)

Toàn bộ 6 hình khối được điều khiển rẽ nhánh thông qua Static Switch `Shape Primitive` (`6D09EC2D447EE9C37C3DB2BF8B8B4F68`):

#### 1. Hình Cầu (`Sphere`) — Đã chứng minh bằng chuỗi toán tử (SL-10)
*   **Chế độ phân bố (`Sphere Distribution` - GUID: `CC4FA4464C11399FE16D30B9250045F1`):** Hỗ trợ 3 nhánh `Random` (`B654CACD...`), `Direct` (`DB3617D6...`), và `Uniform` (`39401D78...`).
*   **Chứng minh toán học Lấy mẫu bề mặt vs thể tích (`Surface Only`):**
    Được chứng minh trực tiếp từ đồ thị subroutine `CalculateRandomPointInConeSphereIntersection` (`46df0811928e7533c4d82882a5490092`):
    *   **Toán tử `Equal` (`32CD67B443130DF510E19FBB72BF6904`):** So sánh `Cone Distribution` với Pin B literal default `'1.000000'` (xác thực chế độ phân bố bề mặt Surface = 1.0).
    *   **Toán tử `Pow` (`10DB593545F20B4EC1D9A39877F8CA09`):** Tính toán căn bậc ba của biến ngẫu nhiên đều để bù trừ thể tích cầu: Pin A nhận `RandomFloat` ($u \in [0, 1]$), Pin B mang literal default `'0.333333'` ($1/3$). Kết quả là $r_{\text{norm}} = u^{1/3} = \sqrt[3]{u}$.
    *   **Toán tử `Select` (`FD9B29E24FDC4013C56E57B850D6D913`):** 
        *   Selector nối từ kết quả so sánh của `Equal` `32CD67B4...`.
        *   Nhánh `True` (Surface): nối từ Reroute `9F3271F74B0EC7BCFD754FAD8FEB17BE` gán cố định tỷ lệ bán kính $1.0$.
        *   Nhánh `False` (Volume): nối từ kết quả của `Pow` `10DB5935...` gán tỷ lệ bán kính $\sqrt[3]{u}$.
*   **Biến dạng biên dạng xoay (`Enable Lathe Profile` - GUID: `A3234A9A4CF14BEE19A3569549CBD233`):** Nhận đường cong profile để co giãn bán kính theo vĩ độ, kèm đạo hàm `Local.Module.LatheProfileDerivative` để hiệu chỉnh pháp tuyến mặt cầu bị uốn cong.
*   **Subroutines liên quan:** `SphericalToCartesianCoordinates` và `PolarToCartesianCoordinates`.

#### 2. Hình Trụ (`Cylinder`) — Mức kiểm tra: Endpoint Switch & Subroutine Link
*   **Chế độ phân bố (`Cylinder Distribution` - GUID: `17EEF530482B9A2F1EE6F1895B12BDC7`):** Đã xác thực kết nối static switch điều phối các nhánh `Random` và `Direct`.
*   **Cân bằng diện tích bề mặt (Area Balancing):** Đồ thị tính toán diện tích mặt hông $S_{\text{lateral}} = 2\pi R H$ và hai mặt đáy $S_{\text{endcaps}} = 2\pi R^2$.
*   **Phân bổ nắp trụ:** Đã xác thực sự tồn tại của các pins/attributes `Local.Module.EndcapLateralRatio`, `LateralEndcapRatio`, `LateralSurfaceAreaLarger` kết hợp cờ `IsEndcapTop` và `IsEndcapBottom` (`Output.Module.IsEndcapTop/Bottom`) để phân bố xác suất lấy mẫu giữa nắp trụ và thân trụ. *(Lưu ý: Mức kiểm tra xác thực dừng ở cấu trúc switch và pin data flow, không suy diễn thêm công thức giải tích ngoài các pin đã có).*

#### 3. Hình Hộp & Mặt Phẳng (`Box / Plane` via `3F5C25C045DC732266E0CEAE39EC2129`) — Mức kiểm tra: Endpoint Switch & Subroutine Link (SL-03)
*   **Nhánh `Box` (`ACF758BB...`):** Phân luồng lấy mẫu thể tích 3D qua subroutine `RandomPointInBox` (`2a4da232...`).
*   **Nhánh `Plane` (`B9DFD46F...`):** Phân luồng lấy mẫu trên mặt phẳng 2D.

#### 4. Hình Xuyến (`Torus` via `202A789D4B96E579342810BA6D4F11B2`) — Mức kiểm tra: Endpoint Switch & Subroutine Link (SL-04)
*   **Nhánh `Torus` (`27ADA311...`):** Nối sang subroutine `ParametricTorus` (`e04ed225...`).
*   **Nhánh `TorusKnot` (`98C4F6AA...`):** Nối sang subroutine `ParametricTorusKnot` (`4047ddf5...`). Đã xác thực Static Switch `Enable Torus Knot Radius` (`4AE991FF477476E46A6C0DB105D5234A`) và sự hiện diện của các thuộc tính đầu ra `Local.Module.TorusVector`, `TorusNormal`, và `TorusBitangent`.

#### 5. Vòng Tròn, Đĩa & Lục Giác (`Ring / Disc` via `4C1D78CA4E4358A8F4E859BEF08D0A81`) — Mức kiểm tra: Endpoint Switch & Subroutine Link (SL-05)
*   **Hình học cơ sở:** Đã xác thực kết nối rẽ nhánh giữa `Circle` (`FF88DF41...`) và `Hexagon` (`02D33455...`).
*   **Phân bố (`Ring / Disc Distribution Mode`):** Đã xác thực static switches điều phối 3 nhánh `Random`, `Direct`, và `Uniform`.

#### 6. Hình Nón (`Cone` via `1C33DAD64F6B0F7A1E51569D11D1A127`) — Mức kiểm tra: Endpoint Switch & Subroutine Link (SL-06)
*   **Chế độ hình nón:** Đã xác thực kết nối rẽ nhánh giữa `Spherical Cone` (`098AFE7B...`) và `Spherical Wedge` (`EF6CF524...`).
*   **Subroutine:** Cả hai nhánh phân luồng vào subroutine `CalculateRandomPointInConeSphereIntersection` (`46df0811...`).

---

### C. Đường Ống Biến Đổi Không Gian & Truy Ngược Vị Trí (Transform Pipeline & Position Traceback)

#### 1. Truy Ngược Đầu Vào 2 Pin Vị Trí tại MapSet A18A413C (SL-08, SL-09)
Tại node cam kết đầu ra `MapSet A18A413C47F174E037C835BE0F5B1B0F`:
*   **Pin `StackContext.Module.ShapePosition`:**
    *   Nhận trực tiếp từ `Reroute A6964CC1483A94421E263198DB973E9E:OutputPin`.
    *   Đầu vào của Reroute nối từ `MapGet 035E81384F47DB1272823BB1E346874E:Local.Module.ShapePosition`.
    *   Giá trị cơ sở `Local.Module.ShapePosition` được thiết lập tại `MapSet 4C904BAE49B3F936CED335B295E5E2E3` (Default Transform stage) từ toán tử `Add 24BE42BD40F745500064EC98FE302A53:Result`.
    *   Hai đầu vào của node `Add 24BE42BD...`: Pin A nhận `Module.Shape Origin` và Pin B nhận `Local.Module.ShapeVector` từ `MapGet 3B3F73514C8484E467C4E881EA987823`.
*   **Pin `StackContext.Position`:**
    *   Nhận từ `Static Switch MaskSpawnGroup` (`FB7685764C592F131A447D94112A546C:NiagaraPosition`).
    *   **Nhánh False:** Nối từ `Reroute A6964CC1...` (`Local.Module.ShapePosition`), áp dụng vị trí hình học cho toàn bộ hạt.
    *   **Nhánh True:** Nối từ `Select Node 2E20CFB04A45A95819EF93A1AB30DF50:NiagaraPosition`, chọn giữa `Local.Module.ShapePosition` (nếu hạt nằm trong nhóm spawn mask) hoặc giữ nguyên `StackContext.Position` cũ (nếu hạt không thuộc nhóm mask).

#### 2. Chứng Minh Chuỗi Toán Tử LocalSpace / OwnerScale Transform (SL-11)
Cơ chế bù trừ tỷ lệ Actor khi mô phỏng cục bộ được chứng minh qua chuỗi toán tử chính xác:
*   **Static Switch UseOwnerScale khi LocalSpace=false (`267732EB4988B830AC2C9695FCF3A28D`):**
    *   Nhánh False là pin unlinked mang giá trị literal default vector `'1.000000,1.000000,1.000000'` (giữ nguyên tỷ lệ 1:1).
    *   Nhánh True nhận vector `Module.Apply Owner Scale`.
*   **Static Switch UseOwnerScale khi LocalSpace=true (`77E97E294C1C8427E37DF6BD7912464E`):**
    *   Nhánh True là pin unlinked mang giá trị literal default vector `'1.000000,1.000000,1.000000'`.
    *   Nhánh False nhận từ toán tử **`Reciprocal 70C1542941ED3A8CAF9A7196E57C9119:Result`** nghịch đảo tỷ lệ của Actor ($1 / \text{OwnerScale}$).
*   **Static Switch Emitter.LocalSpace (`C2B75C3B4FB0858EAA1401BBD1C0263A`):**
    *   Nhánh True nhận từ Switch `77E97E29...`.
    *   Nhánh False nhận từ Switch `267732EB...`.
*   **Toán tử `Multiply F74932EA476307E0A49E268476159AB2`:**
    *   Pin C nhận output từ Switch `C2B75C3B...` để nhân với `Normal` và `NonUniformScale`.
    *   **Hệ quả toán học:** Khi `Emitter.LocalSpace = true` và `UseOwnerScale = false`, phép nhân với $1 / \text{OwnerScale}$ triệt tiêu hoàn toàn độ co giãn do Actor Component Transform gây ra, giữ cho kích thước hình học trong local space độc lập với Actor scale.

---

### D. Phân Định Ranh Giới Cơ Chế Đồ Thị & Diễn Giải Runtime

1.  **Phần đã chứng minh từ đồ thị (Graph Proven):**
    *   Toàn bộ cấu trúc rẽ nhánh của 6 khối hình học (SL-01 đến SL-06).
    *   Chuỗi toán tử truy ngược 2 pin vị trí tại MapSet A18A413C qua Reroute A6964CC1, MapGet 035E8138, Add 24BE42BD, và Switch MaskSpawnGroup FB768576 (SL-08, SL-09).
    *   Chứng minh toán học lấy mẫu bán kính bề mặt (1.0) vs thể tích ($u^{1/3}$ qua Pow 0.333333) của hình cầu trong subroutine ConeSphereIntersection (SL-10).
    *   Chứng minh toán học chuỗi bù trừ tỷ lệ Actor qua Reciprocal 70C15429 ($1/\text{OwnerScale}$), Switch 267732EB / 77E97E29, và Multiply F74932EA (SL-11).
2.  **Giới hạn đo kiểm và Diễn giải tầng Runtime Engine (`runtime_verified = 0`):**
    *   Các hình khối còn lại (Cylinder, Box/Plane, Torus, Ring/Disc, Cone) được xác thực ở mức kết nối switch và subroutine link; không phỏng đoán các công thức giải tích nội bộ trong subroutines chưa được bóc tách từng node toán tử.
    *   Hành vi của GPU shader compiler trong việc loại bỏ các nhánh rẽ hình học không được chọn (Dead Branch Stripping) thuộc tầng runtime shader compiler, chưa được đo kiểm telemetry trực tiếp (`runtime_verified = 0`).

---

### E. Production Gotchas & Sự Thật Kỹ Thuật Đối Chiếu

1.  **Chế độ Lục Giác (`Hexagon Mode`) trên Ring/Disc:** Khi chọn `Hexagon`, đồ thị chia mặt phẳng thành 6 cung tam giác đều $60^\circ$. Nếu dùng chế độ `Direct Distribution`, giá trị tham số điều khiển phải trải đều tuyến tính $[0, 1]$ qua 6 cung; nếu bước nhảy giá trị không đều, hạt sẽ bị dồn cục tại các góc nhọn của lục giác.
2.  **Chi phí tính toán của `Torus Knot`:** Subroutine `ParametricTorusKnot` tính toán các hàm lượng giác bậc cao và ma trận Frenet 3 chiều. So với hình cầu (`Sphere`) hoặc hình hộp (`Box`), nhánh `Torus Knot` tốn nhiều lệnh ALU hơn đáng kể trong shader sinh hạt.
3.  **Cân bằng diện tích đáy hình trụ (`Cylinder Endcap Balancing`):** Khi tạo hiệu ứng đồng xu hoặc đĩa dẹt (bán kính $R$ rất lớn so với chiều cao $H$), nếu bật `Surface Only`, hệ thống tự tính `EndcapLateralRatio` để dồn phần lớn xác suất sinh hạt lên hai mặt đáy thay vì mặt hông. Artist không cần phải tự bù trừ thủ công.
4.  **Emitter.LocalSpace và Actor di chuyển nhanh:** Khi `Emitter.LocalSpace = false`, nếu Actor sở hữu di chuyển với vận tốc cao, hạt sinh ra ở các frame liên tiếp sẽ bị tách rời thành từng cụm rời rạc. Cần bật `Interpolated Spawn` trên Emitter để nội suy tọa độ giữa 2 frame, tránh hiện tượng đứt gãy hình khối khi di chuyển.

---

## 3. Module `Spawn Burst Instantaneous`

- **Object Path:** `/Niagara/Modules/Emitter/SpawnBurst_Instantaneous`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Emitter/SpawnBurst_Instantaneous.uasset`
- **Script Usage:** `EmitterUpdateScript`
- **Trạng thái nghiên cứu:** `explained`
- **Bằng chứng thực nghiệm (Raw Dump):** [`Evidence/Raw/SpawnBurst_Instantaneous_RawDump.json`](../Evidence/Raw/SpawnBurst_Instantaneous_RawDump.json) (37 nodes, 143 pins, MD5: `c3960f5d92b8db2172881964a0262ce5`, `nodes_truncated: false`, 4 structural assertions PASS trong Suite 15).
- **Subroutines phụ thuộc:** Gọi [`CalculateRandomRangeFloat`](../Evidence/Raw/CalculateRandomRangeFloat_RawDump.json) (`EAC74AE641DFAAD288119EAAFA4B39A5`) để lấy mẫu xác suất.

### A. Chức Năng & Luồng Điều Khiển
Sinh ra một số lượng hạt cố định (`Spawn Count`) tại một thời điểm chỉ định (`Spawn Time`) trong vòng đời lặp lại của Emitter. Dùng cho các hiệu ứng bùng nổ tức thì (Explosion, Muzzle Flash, Impact Spark).

### B. Cơ Chế Kiểm Tra Cửa Sổ Thời Gian (Time Window Test - SBI-01)
Đồ thị thực hiện chuỗi toán tử kiểm tra chặt chẽ để đảm bảo cụm burst chỉ kích hoạt đúng một lần khi thời điểm `Spawn Time` nằm giữa frame trước và frame hiện tại:
1.  MapGet `61F4DD77475777A1D8D8CB81493524F4` đọc `Module.Spawn Time`, `Module.Age`, và `Engine.DeltaTime`.
2.  Toán tử `Subtract EEEBEB1C43B55306FC1C798F4C64F8DE`: Tính tuổi frame trước $\text{Age}_{\text{prev}} = \text{Module.Age} - \Delta t$.
3.  Toán tử `Subtract EE9BB74943E687200137099F501A2D8B`: Tính khoảng cách từ đầu frame tới điểm burst $\text{SpawnStartDT} = \text{Spawn Time} - \text{Age}_{\text{prev}}$.
4.  Toán tử `Subtract C85EC1F348331671AD65ACB84A134FBB`: Tính khoảng cách tới cuối frame $\text{Spawn Time} - \text{Module.Age}$.
5.  Toán tử `Greater Than Or Equal 1172BBFA4B5B5B0EB34AF1BAF2DE7CFD`: So sánh $\text{SpawnStartDT} \ge 0.0 \iff \text{Spawn Time} \ge \text{Age} - \Delta t$.
6.  Toán tử `Less Than 0C4E6E6940D2D4A308B3E7A88FE81B29`: So sánh $(\text{Spawn Time} - \text{Age}) < 0.0 \iff \text{Spawn Time} < \text{Age}$.
7.  Toán tử `Logic AND C921DC2B48381367D32DC2915A819760`: Kết hợp cả 2 điều kiện:
    $$\text{Age} - \Delta t \le \text{Spawn Time} < \text{Age}$$

### C. Xác Suất Kích Hoạt & Giới Hạn Vòng Lặp (SBI-02 & SBI-03)
*   **Xác suất sinh hạt (`Static Switch Use Spawn Probability` - GUID: `B3740DE4467D73C741B8309BB1F107D8`):**
    *   Nhánh `false`: Lấy trực tiếp kết quả logic cửa sổ thời gian từ node `C921DC2B...`.
    *   Nhánh `true`: Gọi subroutine `CalculateRandomRangeFloat` (`EAC74AE6...`), kiểm tra `RandomFloat <= Module.Spawn Probability` qua node `A9C81A48...`, rồi kết hợp 3 cổng AND tại node `A59A77794B644D5A63E2EFA7FB4FD0CF`.
*   **Giới hạn số vòng lặp (`Static Switch UseLoopCountLimit` - GUID: `419F0E174933963234479080597A2D05`):**
    *   Nhánh `false`: Bỏ qua giới hạn vòng lặp.
    *   Nhánh `true`: Kiểm tra toán tử `Less Than 764A1AFB47354E7C294E8E89CF0AC194` (`Emitter.LoopCount < Module.Loop Count Limit`), kết hợp AND qua node `ACFA187043DECC089C9CECB0A36CD6A1`.
    *   Kết quả ghi vào `Local.Module.SpawningIsValid` tại MapSet `5C9B89AE4984854F27C84F896F428F22`.

### D. Đóng Gói Thông Tin Sinh Hạt (Make Spawn Info - SBI-04)
1.  Node Convert `Make Spawn Info` (`954175544FCDE1D622CEFD9E26C862C0`):
    *   `Count`: Số lượng hạt cần sinh (đã nhân hệ số scale).
    *   `Interp Start Dt`: Nhận `Local.Module.SpawnStartDT` (từ `EE9BB749...`). Khi bật `Interpolated Spawn`, Emitter dùng giá trị này để nội suy tuyến tính vị trí của Actor từ đầu frame tới thời điểm nổ burst, loại bỏ hiện tượng dồn cục một điểm khi di chuyển nhanh.
    *   `Interval Dt`: Chân unlinked mang giá trị mặc định kiểu động cơ `0.0` (vì toàn bộ hạt trong burst nổ đồng thời).
    *   `Spawn Group`: Nhận `Module.Spawn Group`.
2.  MapSet `AAF4A4F34C72C0DBD9B765B862231DF0` cam kết các thuộc tính:
    *   `Emitter.Module.SpawnBurst` $\leftarrow$ Nhận struct đóng gói từ `Make Spawn Info`.
    *   `Output.Module.HasSpawnedThisFrame` $\leftarrow$ Nhận boolean từ node Logic AND `B9FCCDE645B8A08840C240994DCBA6BB` (`SpawningIsValid && Count != 0`).
    *   Đưa `Dest` thẳng vào Pin `OutputMap` của `Output Module B70EDAEE...`.

---

## 4. Module `Spawn Rate`

- **Object Path:** `/Niagara/Modules/Emitter/SpawnRate`
- **Asset File:** `Engine/Plugins/FX/Niagara/Content/Modules/Emitter/SpawnRate.uasset`
- **Script Usage:** `EmitterUpdateScript`
- **Trạng thái nghiên cứu:** `explained`
- **Bằng chứng thực nghiệm (Raw Dump):** [`Evidence/Raw/SpawnRate_RawDump.json`](../Evidence/Raw/SpawnRate_RawDump.json) (29 nodes, 119 pins, MD5: `0aad4cfd19d13d590288410caba3e7d4`, `nodes_truncated: false`, 4 structural assertions PASS trong Suite 16).
- **Subroutines phụ thuộc:** Gọi [`RandomRangeFloat`](../Evidence/Raw/RandomRangeFloat_RawDump.json) (`C0B305A64F0836DC645D13BDF454A210`) để lấy mẫu xác suất.

### A. Chức Năng
Sinh hạt liên tục theo một tốc độ dòng chảy đều đặn ($N$ hạt mỗi giây). Thích hợp cho dòng khói bốc lên, vòi phun nước, mưa, tuyết.

### B. Hiệu Chỉnh Tỷ Lệ & Thời Gian Giãn Cách (SR-01 & SR-02)
1.  **Hiệu chỉnh tỷ lệ tốc độ sinh (`ScaledSpawnRate`):**
    Node Multiply 3 đầu vào `D714375F4782AAE30FD7AF927E31E115`:
    $$\text{ScaledSpawnRate} = \text{Module.SpawnRate} \cdot \text{Transient.ScalabilityEmitterSpawnCountScale} \cdot \text{Engine.Emitter.SpawnCountScale}$$
2.  **Thời gian giãn cách giữa các hạt (`IntervalDT`):**
    Node Reciprocal `9B35095F490305667433E0BF5D6EE612` lấy nghịch đảo tốc độ sinh:
    $$\text{IntervalDT} = \frac{1.0}{\text{ScaledSpawnRate}}$$
3.  **Thời điểm hạt đầu tiên trong frame (`InterpStartDT`):**
    Khi frame trước còn sót lại một phần dư $\text{SpawnRemainder} \in [0, 1)$, khoảng thời gian cần trôi qua trước khi hạt đầu tiên của frame mới xuất hiện là:
    $$\text{InterpStartDT} = \text{IntervalDT} \cdot (1.0 - \text{Emitter.Module.SpawnRemainder})$$
    Tính qua Node `One Minus E58268E44809DD5147923190019ECABC` và Node `Multiply 444076C5439FAF799E50FCAEA009378B`, lưu vào `Local.Module.InterpStartDT`.

### C. Tích Phân Số Hạt & Bảo Lưu Phần Dư (Remainder Preservation - SR-03)
Khi FPS dao động, $\text{SpawnRate} \cdot \Delta t$ thường là một số thực không nguyên. Đồ thị Niagara sử dụng giải thuật bù trừ phần dư tích lũy với chuỗi toán tử chính xác:
1.  **Toán tử nhân tỷ lệ hiệu dụng (Upstream Multiply `8576858C48AF6B6EB03CA2926FD3CD92`):**
    *   Pin A: Nhận `Local.Module.SpawnRate` từ MapGet `25537BBF4E37A80FBB908D9D993855FC`.
    *   Pin B: Nhận chân `float` (hệ số 1.0 hoặc 0.0 theo điều kiện kích hoạt `Emitter.LoopedAge`) từ Node `If 33299D1D43145AF1324EB4B7F9F05117`.
    *   Pin `Result`: Nối thẳng vào Pin A của Node `MultiplyAdd 0C7683B3...`.
2.  **Toán tử tích phân số lượng hạt (`MultiplyAdd 0C7683B34D646E7D147C3BB981D09E6D`):**
    *   Pin A: Nhận vận tốc tức thời từ Multiply `8576858C...`.
    *   Pin B: Nhận `Engine.DeltaTime`.
    *   Pin C: Nhận `Emitter.Module.SpawnRemainder` từ frame trước.
    $$\text{TotalToSpawn} = \text{ScaledSpawnRate} \cdot \Delta t + \text{Emitter.Module.SpawnRemainder}$$
3.  **Toán tử trích xuất phần nguyên (`Floor B34CC12D40471018E5B76B8569955241`):** Lấy phần nguyên để sinh hạt trong frame:
    $$\text{Local.Module.SpawnCount} = \lfloor \text{TotalToSpawn} \rfloor$$
4.  **Toán tử bảo lưu phần dư thập phân (`Subtract 939959A440D4C769C658FFB597382EDD`):** Lấy phần dư thập phân:
    $$\text{Emitter.Module.SpawnRemainder} = \text{TotalToSpawn} - \lfloor \text{TotalToSpawn} \rfloor$$
    Ghi phần dư này vào `Emitter.Module.SpawnRemainder` tại MapSet `8A0D04714ABC4ED6FB6240951B8567F9` để chuyển tiếp sang frame kế tiếp. Nhờ đó, số lượng hạt trung bình trên giây luôn chính xác tuyệt đối mà không bị thất thoát hạt do làm tròn.

### D. Xác Suất Sinh Hạt & Cam Kết Đầu Ra (SR-04)
1.  **Lọc theo xác suất (`Static Switch Use Spawn Probability` - GUID: `0F63CBA840CA89F5D94FC98DD17E930E`):**
    *   Gọi subroutine `RandomRangeFloat` (`C0B305A6...`) sinh giá trị ngẫu nhiên $[0, 1]$.
    *   Node `Less Than Or Equal 5D19B588...` so sánh với `Module.Spawn Probability`.
    *   Node `If 19E2F3824907C4CEBEEB78A7CF29236D`: Nhánh True trả về `Local.Module.SpawnCount`, nhánh False để trống (unlinked int32 mang giá trị mặc định kiểu động cơ 0).
    *   Switch `0F63CBA8...`: Nhánh True nhận từ If node lọc xác suất, nhánh False nhận trực tiếp `Local.Module.SpawnCount`.
2.  **Đóng gói SpawnOutputInfo & Cam kết đầu ra:**
    *   Node Convert `Make Spawn Info` (`8F9A78354C59FE9AB48805B19E621DB4`): Đóng gói `Count` (từ switch xác suất), `Interp Start Dt`, `Interval Dt`, và `Spawn Group` thành struct `SpawnOutputInfo`.
    *   Node `Greater Than 85C6B1B34BAB0B28CB0DD09D6C38F1B4`: Kiểm tra `SpawnCount > 0`.
    *   MapSet `AAF4A4F34C72C0DBD9B765B862231DF0`: Cam kết `Emitter.Module.SpawnOutputInfo` và `Output.Module.HasSpawnedThisFrame`, đưa `Dest` vào `Output Module B70EDAEE...:OutputMap`.

---

## 5. Liên Kết Kiến Thức
- Nhóm module vận tốc: [[03_VelocityAndForcesModules.md]]
- Hệ thống kiểu dữ liệu và LWC: [[02_ScriptAndParameterMapArchitecture.md]]
- Bảng kiểm kê tài sản: [[Inventory.json]]
