> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Bộ Công Thức Thực Chiến Sản Xuất VFX Bằng Native Nodes (Production Recipes)

> **Phiên bản engine đối chiếu:** Unreal Engine `5.8.3`  
> **Tài sản mẫu kiểm chứng thực tế:**  
> - `/Game/NiagaraExamples/FX_Explosions/NS_Explosion`  
> - `/Game/NiagaraExamples/FX_NDC/NS_NDC_Footsteps` & `NDC_Footsteps`  
> - `ScratchPad/02_MathematicalKinematicsInScratchPad.md` (Harmonic Core)  

---

## 1. Giới Thiệu

Tài liệu này cung cấp các công thức thực chiến xây dựng hiệu ứng từ cấp độ cơ bản đến kiến trúc nâng cao trong Unreal Engine 5.8 dựa trên các tài sản mẫu chính thức của Epic Games. Mọi bước thiết lập đều sử dụng **Native Modules và Native Nodes**, tuân thủ các nguyên lý về tổ chức dữ liệu, bộ nhớ và khả năng mở rộng (Scalability).

---

## 2. Công Thức 1: Vụ Nổ Đa Tầng Kèm Rung Màn Hình (`NS_Explosion`)

> [!NOTE]
> **Đối chiếu thực nghiệm:** Asset `/Game/NiagaraExamples/FX_Explosions/NS_Explosion.NS_Explosion` trong project mẫu `ExampleProject` (Unreal Engine `5.8.3`).  
> **Phạm vi kiểm chứng:** Toàn bộ kiến trúc System, 8 Emitters, 150 module instances, 4,669 tham số input, renderer bindings, và Effect Type đã được inspect và đối chiếu bằng chứng thực nghiệm qua các bản raw dump (`NS_Explosion_SystemInspection.json`, `NS_Explosion_ModuleInputs.json`, `NS_Explosion_RendererProperties.json`, `NET_Gameplay_Burst_Inspection.json`).  
> **Giới hạn kiểm chứng thị giác & Runtime (Visual Review & Runtime Limitation):** Các phân tích về chuyển động và pha trộn màu sắc được suy ra từ logic graph, shader bindings và dynamic inputs. Trong raw dump của asset, cờ `compile_outstanding = true`, đồng thời chưa có profiling hiệu năng trên phần cứng hay ảnh chụp viewport rendered thực tế (`visually_reviewed = 0`, `runtime_verified = 0`). Không tuyên bố asset đạt chuẩn hiệu năng hay tối ưu tuyệt đối khi chưa đo benchmark thực nghiệm.

```mermaid
graph TD
    SYS["NS_Explosion (System Lifecycle: Once 10s, Fixed Bounds)"] --> E0["0. Streamers_Source (CPUSim, Invisible Kinematic Leader)"]
    E0 -.->|Spawn & Sample From Other Emitter| E1["1. Streamers (CPUSim, Ribbon Follower)"]
    SYS --> E2["2. Decal_Light_Flash (Stateless, Tri-Renderer: Decal + Light + Sprite)"]
    SYS --> E3["3. Explosion (CPUSim, Roil 8x8 Flipbook, Buoyancy Force)"]
    SYS --> E4["4. Debris (GPUComputeSim, Hybrid Mesh + Sprite via VisibilityTag)"]
    SYS --> E5["5. SparkDebris (GPUComputeSim, Dual Burst: Sparks + Pebbles)"]
    SYS --> E6["6. NE_PostProcess (CPUSim, Dual Component: PostProcess + CameraShake)"]
    SYS --> E7["7. GroundDust (GPUComputeSim, Planar Expansion Ring, Roil 8x8)"]
```

### 2.1. Cấu hình System Tổng Thể & Khả Năng Mở Rộng (Scalability)
- **Vòng đời System (SystemState):** `Loop Behavior = Once`, `Loop Duration = 10.0s`, `Inactive Response = Complete`.
- **System Fixed Bounds:** Asset hiện được thiết lập Fixed Bounds cố định:
  $$\text{Min} = (-750, -750, -100) \text{ cm}, \quad \text{Max} = (750, 750, 750) \text{ cm}$$
  *(Lưu ý: Đây là cấu hình thiết lập riêng của asset này nhằm tránh chi phí tính toán lại bounding box theo từng frame của các hạt văng xa, không phải yêu cầu bắt buộc của engine đối với mọi Niagara System).*
- **Effect Type (`NET_Gameplay_Burst`):**
  - **Cull Reaction:** `DeactivateImmediate` (ngắt sinh hạt tức thời khi vượt ngoài tầm hiển thị).
  - **Update Frequency:** `SpawnOnly` (Dẫn chứng C++ UE 5.8: `ENiagaraScalabilityUpdateFrequency::SpawnOnly` trong `NiagaraScalabilityState.h` và `NiagaraSystemSimulation.cpp`). Cờ này chỉ đánh giá điều kiện culling tại thời điểm khởi tạo/spawn actor hoặc system; nó **không** làm cho một simulation đang chạy tự động ngừng tick CPU ngoài tầm nhìn nếu system đã được spawn trước đó.
  - **Bảng giải mã Scalability Bitmask UE 5.8 (`NiagaraPlatformSet.h`):**  
    Thuộc tính `qualityLevelMask` (signed 32-bit int) định nghĩa các ngưỡng khoảng cách cull rời rạc và tỷ lệ sinh hạt theo từng preset chất lượng:
    | Quality Level | Bitmask (Signed Int) | `bCullByDistance` | `maxDistance` (cm) | `spawnCountScale` |
    | :--- | :--- | :--- | :--- | :--- |
    | **Low** | `-31` (`0xFFFFFFE1`, Bit 0) | `True` | $15,000$ | $0.30$ |
    | **Medium** | `-30` (`0xFFFFFFE2`, Bit 1) | `True` | $20,000$ | $0.60$ (`0.6000000238418579`) |
    | **High** | `-28` (`0xFFFFFFE4`, Bit 2) | `True` | $30,000$ | $0.80$ |
    | **Epic** | `-24` (`0xFFFFFFE8`, Bit 3) | `True` | $50,000$ | $1.00$ (Unscaled) |
    | **Cine** | `-16` (`0xFFFFFFF0`, Bit 4) | `False` | $0$ (Unculled) | $1.00$ |
    *(Lưu ý kỹ thuật: Đây là các mốc khoảng cách cull tuyệt đối theo từng mức cấu hình đồ họa, không phải một khoảng fade tuyến tính từ 15,000 đến 50,000 cm. Ở mức Medium, tỷ lệ sinh hạt thực tế là ~0.6, không phải 0.5).*
- **Tham số người dùng công khai (User Parameters):**
  - `User.Decal Material` (`MaterialInterface`, mặc định `/Game/NiagaraExamples/Materials/MI_Explosion_Decal_Frame0.MI_Explosion_Decal_Frame0`).
  - `User.Dirt Color` (`LinearColor`, mặc định `(0.7, 0.7, 0.7, 1.0)`).
  - `User.Smoke Color` (`LinearColor`, mặc định `(0.5, 0.5, 0.5, 0.7)`).
- **Tích hợp gió môi trường (Wind Integration):** SystemUpdate đọc trực tiếp từ Niagara Parameter Collection `NPC.NPC_NiagaraExamples` các biến: `System.WindDirection`, `System.WindStrength`, `System.WindTurbulenceScale`, `System.WindTurbulenceFrequency`.
- **Kiểm toán Scratch Pad:** Toàn bộ System có **0 Scratch Pad**. 100% logic tùy biến được giải quyết bằng 14 native `NiagaraNodeAssignment` (SetVariables) và dynamic inputs.

---

### 2.2. Chi Tiết Từng Emitter Trong Kiến Trúc 8 Tầng

#### Emitter 0: `Streamers_Source` (Kinematic Leader Particle)
- **Mục tiêu kỹ thuật:** Đóng vai trò là hạt dẫn đường vô hình (invisible kinematic leader) bay văng ra ngoài theo quỹ đạo hỗn loạn, làm nguồn tọa độ cho Emitter dải khói bám theo.
- **Sim Target:** `CPUSim`, World Space, Determinism = False.
- **Spawn Stack:** `SpawnBurst_Instantaneous` (sinh 3 hạt tại thời điểm 0.0s). `AddVelocityInCone` vận tốc lớn hướng chéo lên.
- **Update Stack:**
  - `GravityForce`: Kéo rơi xuống mặt đất.
  - `Drag`: Hệ số hãm `2.0`.
  - `CurlNoiseForce`: Nhiễu xoáy tạo độ rung lắc tự nhiên cho quỹ đạo.
  - `Collision`: Va chạm nảy với môi trường.
- **Renderer:** `NiagaraSpriteRendererProperties` nhưng bị tắt (`enabled = false`) $\to$ Hạt chỉ tính toán vật lý chuyển động, hoàn toàn không tốn chi phí render pixel.

#### Emitter 1: `Streamers` (Ribbon Follower)
- **Mục tiêu kỹ thuật:** Đi theo dấu vết của `Streamers_Source` để vẽ nên các dải khói xoáy cuộn (smoke trails).
- **Sim Target:** `CPUSim`, World Space.
- **Ghép nối liên Emitter (Inter-Emitter Coupling & Reader Tracing):**
  - **EmitterUpdate:** Module `SpawnParticlesFromOtherEmitter` khai báo và tạo đối tượng `Attribute Reader` liên kết tường minh với Emitter nguồn `Streamers_Source`.
  - **ParticleSpawn:** Module `SampleParticlesFromOtherEmitter` nhận input `Emitter.SpawnParticlesAttributeReader`. Trong đồ thị AST tĩnh, pin này giữ giá trị khai báo mặc định (`kind: "script_default", default_mode: "Value"`). Ở runtime, giá trị này được ghi và liên kết động bởi producer module `SpawnParticlesFromOtherEmitter` ở EmitterUpdate, từ đó cho phép các hạt follower đọc chính xác tọa độ (`Position`) và vận tốc (`Velocity`) từ leader particles của `Streamers_Source`.
- **Update Stack:** `Scale Ribbon Width` (nở to dần theo tuổi thọ), `Scale Color` (fade out Alpha).
- **Renderer:** `NiagaraRibbonRendererProperties` (`enabled = true`), vật liệu vệt khói dải (`MI_Explosion_Ribbon`).

#### Emitter 2: `Decal_Light_Flash` (Stateless Tri-Renderer Flash)
- **Mục tiêu kỹ thuật:** Ánh chớp chói lóa tại tâm vụ nổ, nguồn sáng động Deferred tức thời và vết cháy xém trên mặt đất.
- **Emitter Mode:** **`Stateless`** (Kiến trúc hạt phi trạng thái UE 5.8, loại bỏ per-particle state buffer truyền thống).
- **Renderer Stack đồng thời (Tri-Renderer Architecture):**
  1. `NiagaraDecalRendererProperties`: Chiếu Decal vết nổ xuống sàn, vật liệu liên kết từ `User.Decal Material`.
  2. `NiagaraLightRendererProperties`: Chiếu nguồn sáng điểm (Point Light) tức thời, bán kính nguồn sáng liên kết trực tiếp với `System.LightRadius`.
  3. `NiagaraSpriteRendererProperties`: Flash flare lóe sáng dạng billboard 2D hướng về camera (`MI_ExplosionFlare`).
- **StatelessSimulate Stack:** Module `Light Attributes` tự động gán suy giảm ánh sáng và bán kính từ `System.LightRadius`.

#### Emitter 3: `Explosion` (Cầu Lửa Cuộn Trào Bốc Cao)
- **Mục tiêu kỹ thuật:** Khối lửa cuộn trào nở bung dạng flipbook 8x8, bốc cao theo lực đẩy nhiệt độ.
- **Sim Target:** `CPUSim`, World Space.
- **Cơ chế Spawn kép (Dual Spawn Mechanism):**
  - `SpawnBurst_Instantaneous`: Sử dụng native dynamic input `RandomRangeInt`. *Lưu ý về ranh giới dữ liệu:* Trong bản dump phản chiếu tĩnh (`NS_Explosion_ModuleInputs.json`), các child inputs (`Minimum`, `Maximum`, `Random Seed`) trả về giá trị 0 thuộc `default_inputs` với mảng `inputs: []` rỗng do giới hạn của extractor (chưa serialize vào sâu bên trong đồ thị con của dynamic input instance). Do đó, giá trị số hạt burst thực tế được đánh dấu là **unresolved**; tài liệu tuyệt đối không suy đoán số hạt per-burst.
  - `SpawnRate`: Sử dụng native dynamic input `FloatFromCurve003` điều khiển bởi `Emitter.LoopedAge`. Đồ thị curve được đối chiếu đầy đủ thuộc tính: ngoại suy 2 đầu `pre/post_infinity_extrapolation = RCCE_Constant`, điểm mấu 0 tại $t = 0.0\text{s}$, $v = 1.0$ (nội suy `RCIM_Cubic`, tiếp tuyến `RCTM_User` arrive/leave = 0.0), điểm mấu 1 tại $t = 0.25\text{s}$, $v = 0.0$ (nội suy `RCIM_Cubic`, tiếp tuyến arrive/leave = $-11.8596$). Child input `Scale Curve` trong `default_inputs` nhận giá trị mặc định 0 (unresolved effective multiplier).
- **Động học & Màu sắc:**
  - `SubUVAnimation001`: Flipbook $8 \times 8$ (`MI_ExplosionRoil_8x8.MI_ExplosionRoil_8x8`), chạy từ frame 0 đến 63 theo tuổi thọ.
  - `LinearForce` (Upward Thermal Buoyancy): Lực đẩy phương $Z$ tỷ lệ thuận với nhiệt độ: $F_z = 450 \times \text{Temperature}$.
  - `DynamicMaterialParameters`: Đẩy tham số `Temperature` vào Dynamic Parameter `Param0.Y` để shader điều khiển emissive blackbody radiation.
  - `Module.Color` trong `InitializeParticle` liên kết trực tiếp với tham số người dùng `User.Smoke Color`.
- **Renderer:** `NiagaraSpriteRendererProperties`.

#### Emitter 4: `Debris` (Mảnh Vụn Hỗn Hợp Mesh & Sprite)
- **Mục tiêu kỹ thuật:** Bắn các tảng đá vụn 3D và các mảnh vỡ 2D văng ra ngoài theo hình nón.
- **Sim Target:** `GPUComputeSim`, World Space.
- **Phân vùng hiển thị (Partition & Visibility Multiplexing):**
  - Gọi module `PartitionParticles` phân chia hạt thành 2 nhóm.
  - Module `SetVariables_BAA67E73` gán `Module.Particles.VisibilityTag` thông qua hàm native dynamic input `MakeCustomIntFromBool`:
    - `VisibilityTag = 1`: Hiển thị qua `NiagaraMeshRendererProperties` (các khối đá Static Mesh 3D, `RendererVisibility = 1`, bind `Particles.VisibilityTag`).
    - `VisibilityTag = 0`: Hiển thị qua `NiagaraSpriteRendererProperties` (`MI_SimpleDebris`, `RendererVisibility = 0`, bind `Particles.VisibilityTag`).
  - `Module.Color` liên kết với tham số người dùng `User.Dirt Color`.
- **Renderer Stack:** 1 Mesh Renderer + 1 Sprite Renderer cùng chạy song song trên GPU compute.

#### Emitter 5: `SparkDebris` (Tia Lửa & Sỏi Đá Tốc Độ Cao)
- **Mục tiêu kỹ thuật:** Phun các tia lửa nóng sáng rực rỡ và sỏi vụn li ti bay nhanh.
- **Sim Target:** `GPUComputeSim`.
- **Cơ chế Burst kép:**
  - `SpawnBurst_Instantaneous` (Burst 0): Sử dụng native dynamic input `RandomRangeInt` (`MI_Sparks`). Các child inputs `Minimum`/`Maximum` trả về 0 trong bản dump do giới hạn serialize của extractor $\to$ đánh dấu **unresolved**, không võ đoán số lượng hạt.
  - `SpawnBurst_Instantaneous001` (Burst 1): Kích hoạt sinh sỏi đá tốc độ cao với override trực tiếp trong stack: `Module.Spawn Count = 1000`, `Module.Spawn Group = 1` (`MI_Pebbles`), đã được kiểm chứng độc lập.
- **Phân vùng hạt:** Sử dụng `PartitionParticles` chia làm 6 nhóm luân phiên để tránh hiện tượng vón cục.
- **Renderer Stack:** 2 `NiagaraSpriteRendererProperties` riêng biệt cho tia lửa và sỏi.

#### Emitter 6: `NE_PostProcess` (Physical Camera Shake & Post Process)
- **Mục tiêu kỹ thuật:** Tạo chấn động rung camera vật lý và hiệu ứng hậu kỳ (bloom/exposure) tức thời tại tâm vụ nổ mà không cần gọi Blueprint ngoài Game Thread.
- **Sim Target:** `CPUSim` (**Bắt buộc, Component Renderer không hỗ trợ GPU**).
- **Renderer Stack kép (Dual Component Renderers):**
  1. `NiagaraComponentRendererProperties` (Component 0): `ComponentType = /Script/Engine.PostProcessComponent`, tạo vùng hậu kỳ thoáng qua.
  2. `NiagaraComponentRendererProperties` (Component 1): `ComponentType = /Script/Engine.CameraShakeSourceComponent`, tham chiếu template UObject `CameraShakeSourceComponent_1`. *Lưu ý về ranh giới bằng chứng:* Bản serialize phản chiếu chỉ ghi nhận đường dẫn UObject của template (`CameraShakeSourceComponent_1`), chưa serialize thuộc tính nội hàm bên trong sub-object này; do đó việc gán pattern `CS_Explosion_01` được ghi nhận là **unresolved** trong phạm vi raw dump hiện tại.
- **Ngữ nghĩa C++ chuẩn của Component Renderer (đối chiếu `NiagaraComponentRendererProperties.h:86-102`):**
  - `ComponentCountLimit = 1`: Là **giới hạn tổng số lượng component tối đa mà renderer này được phép tạo hoặc cập nhật mỗi frame trong emitter** (`The max number of components that this emitter will spawn or update each frame`), KHÔNG phải là quota cấp cho từng particle.
  - `bAssignComponentsOnParticleID = True`: Là cơ chế **duy trì mapping cố định giữa component và hạt dựa theo `ParticleID` độc nhất** qua các tick (`try to stick to the same particle based on its unique id`), tránh tình trạng component bị gán đổi luân phiên gây lỗi render/motion blur.
  - **Lưu ý an toàn:** Hai thuộc tính này hoàn toàn KHÔNG chứng minh hệ thống leak-free ngoài World nếu Gameplay liên tục spawn các Niagara System Actor mới mà không thu hồi.

#### Emitter 7: `GroundDust` (Sóng Bụi Quét Mặt Đất)
- **Mục tiêu kỹ thuật:** Sóng xung kích dạng đĩa bụi quét sát mặt đất lan tỏa từ tâm vụ nổ.
- **Sim Target:** `GPUComputeSim`.
- **Spawn & Chuyển động:**
  - `ShapeLocation`: Hình trụ dẹt/hình đĩa (`Cylinder/Disc`), phân bố hạt lan tỏa theo phương ngang $(X, Y)$, triệt tiêu gia tốc trục $Z$.
  - Chia làm 6 nhóm hạt, mỗi nhóm 5 hạt nở rộng theo bán kính.
  - Sử dụng chung vật liệu flipbook khói cuộn `MI_ExplosionRoil_8x8.MI_ExplosionRoil_8x8`.
  - `Module.Color` liên kết với `User.Smoke Color`.
- **Renderer:** `NiagaraSpriteRendererProperties`.

---

### 2.3. Cơ Chế Phối Hợp Đa Tầng (Layering Coordination Timeline)

1. **Giai đoạn $t = 0.0\text{s}$ (Ánh chớp & Xung chấn tức thời):**
   - Emitter `Decal_Light_Flash` (Stateless) tức thời tẩy trắng màn hình qua flash sprite, kích hoạt Deferred point light chiếu sáng địa hình, và in vết nổ `User.Decal Material` xuống sàn.
   - Emitter `NE_PostProcess` kích hoạt `CameraShakeSourceComponent` làm rung camera người chơi và đẩy nhẹ exposure/bloom.
2. **Giai đoạn $t = 0.0 - 0.2\text{s}$ (Phóng thích động năng):**
   - Hạt dẫn đường vô hình `Streamers_Source` bắn ra 3 hướng với vận tốc lớn; Emitter `Streamers` bám theo vẽ nên các dải ribbon khói cuộn xoắn.
   - Hạt mảnh vụn tốc độ cao `Debris` (đá 3D/mảnh 2D phân vùng qua `VisibilityTag`) và `SparkDebris` (tia lửa `RandomRangeInt` + sỏi đá count 1000) bung nở theo hình nón.
3. **Giai đoạn $t = 0.2 - 1.5\text{s}$ (Khối lửa cuộn bốc cao & Bụi quét đất):**
   - `Explosion` kích hoạt burst qua `RandomRangeInt` kết hợp `SpawnRate` qua `FloatFromCurve003` suy giảm về 0 tại $t = 0.25\text{s}$. Lực đẩy nhiệt $F_z = 450 \times \text{Temperature}$ đẩy khối lửa bốc cuộn lên cao theo trục $Z$, đồng thời truyền nhiệt độ vào `Param0.Y` làm tắt dần màu phát quang rực rỡ và chuyển hóa thành khói đen.
   - `GroundDust` nở bung dạng vòng đĩa quét sát mặt đất. Màu sắc của khói và bụi được đồng bộ hóa từ `User.Smoke Color` và `User.Dirt Color`.
4. **Giai đoạn $t > 1.5\text{s}$ (Lắng đọng & Tiêu biến):**
   - Lực hãm `Drag` ghìm chặt vận tốc các đám khói và bụi; các hạt fade out Alpha tự nhiên và bị tiêu hủy khi hết Lifetime. System tự động chuyển sang trạng thái `Complete` nhờ thiết lập `Inactive Response = Complete`.

---

### 2.4. Bẫy Kỹ Thuật (Gotchas) & Failure Modes Cần Tránh

- **Gotcha 1: Ràng buộc CPU-to-CPU trong liên kết liên Emitter (`Streamers_Source` $\to$ `Streamers`)**
  - **Triệu chứng:** Dải ribbon của `Streamers` đứng yên tại gốc tọa độ, không bay theo hạt dẫn đường.
  - **Nguyên nhân:** Một trong hai Emitter bị chuyển nhầm sang `GPUComputeSim`. Các module `SpawnParticlesFromOtherEmitter` và `SampleParticlesFromOtherEmitter` chỉ đọc được trực tiếp cấu trúc hạt trên bộ nhớ CPU.
  - **Cách debug:** Luôn đảm bảo cả Emitter nguồn và Emitter đích đều được đặt `CPUSim`.
- **Gotcha 2: Emitter chế độ `Stateless` không có Stack Update truyền thống**
  - **Triệu chứng:** Không thể thêm module Update thông thường vào `Decal_Light_Flash` hoặc cố đọc thuộc tính tùy biến bị lỗi.
  - **Nguyên nhân:** Kiến trúc Stateless trong UE 5.8 loại bỏ hoàn toàn bộ đệm lưu trữ per-particle state qua các frame để tối ưu chi phí per-particle. Mọi thuộc tính biến thiên theo thời gian phải được giải quyết qua giai đoạn `StatelessSimulate`.
  - **Cách debug:** Gán tham số thời gian và bán kính ánh sáng thông qua `System.LightRadius` thay vì tự tạo dynamic parameter per-particle.
- **Gotcha 3: Nguy cơ tràn bộ nhớ và rò rỉ của `Component Renderer` trong `NE_PostProcess`**
  - **Triệu chứng:** Engine sụt giảm FPS nghiêm trọng hoặc rò rỉ Actor/Component trong World khi kích hoạt nhiều vụ nổ liên tiếp.
  - **Nguyên nhân:** Căn cứ mã nguồn C++ (`NiagaraComponentRendererProperties.h`), `ComponentCountLimit = 1` chỉ là pool cap cấp emitter của renderer, và `bAssignComponentsOnParticleID = True` chỉ là cơ chế gán dính theo ParticleID. Hai thiết lập nội bộ này **không thể ngăn ngừa rò rỉ ngoài World** nếu Gameplay liên tục spawn các Niagara System Actor mới mà không thu hồi (Destroy/Deactivate) chúng khi vòng đời kết thúc.
  - **Cách debug:** Bắt buộc kích hoạt `Inactive Response = Complete`, kiểm soát việc spawn system qua Object Pooling hoặc tự hủy Component khi hoàn tất.

---

### 2.5. Ranh Giới Kiểm Chứng & Độ Phủ Nghiên Cứu (Coverage & Verification Boundary)

Nhằm đảm bảo tính trung thực kỹ thuật và ngăn chặn suy diễn chủ quan, ranh giới kiểm chứng của `NS_Explosion` được phân lập rõ ràng:

1. **Phân ranh giới giữa Stack Inspection và Graph AST Closure:**
   - **Đã dump và kiểm chứng Graph AST Closure đầy đủ (13 Native Modules):** `SolveForcesAndVelocity`, `Collision`, `KillParticles`, `InitializeParticle`, `ShapeLocation`, `SpawnBurst_Instantaneous`, `SpawnRate`, `GravityForce`, `Drag`, `AddVelocity`, `CurlNoiseForce`, `ScaleColor`, `ParticleState`. Các module này sở hữu toàn bộ đồ thị AST (`nodes_truncated = false`), được xác minh toán tử 2 đầu, static switch, và vượt qua 118 negative control tests độc lập.
   - **Phạm vi kiểm toán của NS_Explosion (System Architecture & Stack Bindings):** Đạt trạng thái `explained` cho phạm vi **kiến trúc System/Emitter, vòng đời, bộ nhớ, Effect Type scalability và renderer bindings** (Suite 24 gồm 6 assertions `NSE-01..NSE-06` và 15 negative tests `NEG-104..NEG-118`). Không đánh đồng mức độ này với việc đã khép kín 100% full graph semantics của toàn bộ 150 module instances bên trong.
2. **Danh mục các hạng mục chưa giải quyết (Unresolved Gaps):**
   - **Dynamic Inputs Child Parameters:** Các child inputs của `RandomRangeInt` (`Minimum`, `Maximum`, `Seed`) trong `Explosion` và `SparkDebris`, cũng như `Scale Curve` trong `FloatFromCurve003`, trả về default 0 trong raw dump do giới hạn của extractor (chưa serialize nội hàm dynamic input instances). Được ghi nhận là **unresolved**; không suy đoán số hạt hay rate.
   - **TemplateComponent Sub-object Properties:** Template của `CameraShakeSourceComponent` chỉ serialize object path, chưa dump reflection properties bên trong $\to$ việc gán `CS_Explosion_01` là **unresolved** trong raw dump.
   - **Compile Status:** Trong raw dump (`NS_Explosion_SystemInspection.json`), cờ `compile_outstanding = true`. Asset chưa có bằng chứng compile-valid tĩnh.
   - **Runtime & Visual Review:** Chưa kết nối GPU profiler (RenderDoc/Unreal Insights) hay chụp màn hình Viewport thực tế. Chỉ số duy trì:
     $$\text{runtime\_verified} = 0, \quad \text{visually\_reviewed} = 0$$

---

## 3. Công Thức 2: Dấu Chân Tách Rời Đa Nhân Vật Qua Niagara Data Channels (`NS_NDC_Footsteps`)

> [!NOTE]
> Phân tích chuyên sâu về lý thuyết bus dữ liệu, chi tiết đồ thị AST của 3 scratch pads (`ReadFromNDC`, `SpawnConditional`, `SpawnDirect`), cấu hình lưới phân vùng không gian `NiagaraDataChannel_GameplayBurst`, và các bẫy kỹ thuật được trình bày đầy đủ tại [[04_NiagaraDataChannelsDeepDive|04_NiagaraDataChannelsDeepDive.md]]. Mục này tập trung vào quy trình tái tạo và phối hợp thực tế của công thức.

```mermaid
sequenceDiagram
    autonumber
    actor Anim as Animation Sequence / Montage
    participant AN as AN_Footstep (UAnimNotify)
    participant BP as NDCSystem (Blueprint Graph)
    participant NDC as NDC_Footsteps (GameplayBurst Channel)
    participant NS as NS_NDC_Footsteps (Pooled System Instance)
    participant Decal as Emitter: Decal (CPUSim)
    participant Smoke as Emitter: Smoke (GPUComputeSim)
    participant Debris as Emitter: Debris (GPUComputeSim)

    Anim->>AN: Kích hoạt Notify khi chân tiếp đất
    AN->>BP: Received_Notify -> Use NDC == true -> Gọi NDCSystem()
    BP->>BP: LineTraceByChannel từ socket chân (foot_l / foot_r)
    BP->>BP: Tra cứu Phys Mat Systems -> Gán biến BP Niagara System (Fallback nội bộ: NS_NDC_Footsteps)
    BP->>BP: Make (NDCAccess Context Gameplay Burst) Instance (bOverrideSystemToSpawn = true)
    BP->>NDC: Write To Niagara Data Channel (Ghi 8 trường Payload)
    Note over NDC: Phân phối ô lưới không gian (Cấu hình mẫu CellSize = 2500x2500x2500 cm)<br/>Buffer lưu giữ khung hình trước (bKeepPreviousFrameData = true)
    NDC->>NS: Cấp phát / kích hoạt pooled instance theo ô lưới (GetSystemToSpawn)
    Note over NS: Đọc buffer khung hình trước (bReadCurrentFrame = false -> trễ 1 frame có chủ đích)<br/>CompleteIfUnused giám sát: khi NumParticles == 0 trong 3.0s -> Complete -> ReleaseToPool
    par Xử lý đa luồng trên các Emitters
        NS->>Decal: SpawnConditional (SurfaceType == 1) -> In Decal M_Footprint_Decal (Bắt buộc CPUSim)
    and
        NS->>Smoke: SpawnDirect (1-2 hạt) -> Bụi khói MI_SmokePuffLight_8x8 (GPUComputeSim)
    and
        NS->>Debris: SpawnConditional (50-70 hạt) -> Sỏi đá văng S_Concrete_Rubble (GPUComputeSim)
    end
```

### 3.1. Thiết Lập Tài Sản Niagara Data Channel (`NDC_Footsteps`)
1. Tạo asset `Niagara Data Channel` kiểu `NiagaraDataChannel_GameplayBurst` đặt tên là `NDC_Footsteps`.
2. Khai báo 8 biến Payload trong `ChannelVariables`:
   - `Position` (`Position` - LWC World Vector): Tọa độ tiếp xúc mặt đất.
   - `Normal` (`Vector` - World Vector): Pháp tuyến bề mặt va chạm.
   - `SurfaceType` (`Int32`): Định danh loại vật liệu vật lý (*Lưu ý: Producer mẫu để unlinked, nhận default 0*).
   - `Distance` (`Float`): Khoảng cách từ camera tới điểm va chạm (*Lưu ý: Producer mẫu để unlinked, bỏ ngỏ*).
   - `Facing` (`Vector` - World Vector): Hướng xoay của bàn chân.
   - `FootstepType` (`Int32`): 0 = Chân trái, 1 = Chân phải.
   - `Velocity` (`Vector` - World Vector): Vận tốc di chuyển của nhân vật.
   - `Color` (`LinearColor`): Màu sắc hỗ trợ (*Lưu ý: Producer mẫu để unlinked, nhận default đen `(0,0,0,1)`*).
3. Thiết lập thông số kênh:
   - `CellSize = (2500, 2500, 2500)` $(25\text{m} \times 25\text{m} \times 25\text{m})$: Phân vùng lưới không gian để quản lý instance cục bộ. Đây là **cấu hình mẫu** phù hợp với bán kính di chuyển nhân vật thông thường, không phải universal optimum cho mọi quy mô bản đồ.
   - `FinalWriteTickGroup = TG_EndPhysics`: Tick group mục tiêu cho việc ghi. Do `bEnforceTickGroupReadWriteOrder = false` trong cấu hình kênh, engine không khóa cứng thứ tự ghi phải kết thúc tại TG_EndPhysics.
   - `bKeepPreviousFrameData = true`: Giữ lại buffer của khung hình trước để Consumer đọc không bị rỗng.

### 3.2. Cấu Hình Producer trong Animation Notify (`AN_Footstep`)
1. Trong đồ thị `Received_Notify`: Rẽ nhánh theo cờ boolean `Use Niagara Data Channel`.
2. Trong hàm `NDCSystem`:
   - Đọc socket `foot_l` hoặc `foot_r` từ Character Mesh $\to$ Bắn `LineTraceByChannel` xuống sàn.
   - Tra cứu Map `Phys Mat Systems` theo vật liệu vật lý va chạm để gán vào biến Blueprint `Niagara System`. Khi không tìm thấy (`Branch.else`), biến Blueprint giữ nguyên giá trị hiện thời đang lưu trong biến đó (nếu trước đó chưa bị ghi đè thì mang giá trị mặc định là `/Game/NiagaraExamples/FX_NDC/NS_NDC_Footsteps`; không mặc định biến được tự động reset về CDO mỗi lần Notify nếu chưa có bằng chứng runtime).
   - Khi có va chạm (`Hit Result`):
     - Gọi `Make (NDCAccess Context Gameplay Burst) Instance`: Nối `Location = Hit Location`, đặt `bOverrideSystemToSpawn = true` và nối biến Blueprint `Niagara System`.
       - *Đối chiếu C++ (`NiagaraDataChannel_Map.cpp`):* Do `bOverrideSystemToSpawn = true`, hàm `GetSystemToSpawn` trả thẳng `TypedContext.SystemToSpawn` (đường fallback được giải quyết nội bộ cấp Blueprint). Nếu muốn kênh tự fallback về `DefaultSystemToSpawn` của asset NDC, Producer bắt buộc phải đặt `bOverrideSystemToSpawn = false`.
     - Gọi `Write To Niagara Data Channel`:
       - `Channel = NDC_Footsteps`.
       - `bVisibleToNiagaraCPU = true`, `bVisibleToNiagaraGPU = true`.
       - Nối các trường: `Position <- Hit Location`, `Normal <- Hit Normal`, `Facing <- Foot Direction`, `Velocity <- Character Velocity`, `FootstepType <- Foot Index`.
       - Ba trường `SurfaceType`, `Distance`, `Color` để unlinked (nhận default).

### 3.3. Cấu Hình System Lắng Nghe & Sinh Hiệu Ứng (`NS_NDC_Footsteps`)
1. **System Level:**
   - Trong `SystemUpdate`: Module `SetVariables` gán đối tượng `System.NDCRead` (`NiagaraDataInterfaceDataChannelRead`) với `Channel = NDC_Footsteps` và `bAutoLinkToSpawningNDC = true` (tự liên kết với ô lưới sinh ra nó).
   - Cấu hình Reader: `bReadCurrentFrame = false` tạo độ trễ **1 frame ở tầng đọc dữ liệu (data reading layer)** trong pipeline để triệt tiêu phụ thuộc thứ tự tick giữa Actor và Niagara Component. Độ trễ hiển thị thực tế (rendered visual latency) cần bằng chứng đo runtime để kiểm chứng chính xác.
   - Trong `SystemUpdate`: Chạy module `CompleteIfUnused` với `UnusedTimeTillInactive = 3.0\text{s}`.
     - *Cơ chế vòng đời:* Module giám sát `NumParticles == 0`. Nếu `NumParticles > 0`, biến timer bị reset về 0 liên tục. Khi hạt cuối cùng biến mất (`NumParticles == 0`), timer đếm lên $3.0\text{s}$. Khi đủ 3 giây, System đổi state thành `Complete` (`InternalCompletion`).
     - *Thời gian sống thực tế:* Con số **8.0s** (Lifetime Decal 5s + 3.0s đếm ngược) chỉ là **ví dụ minh họa** nếu hạt Decal thực sự spawn và sống trọn vẹn 5 giây mà không có điều kiện nào khác kéo dài hay rút ngắn.
     - *Thu hồi bộ nhớ & dọn dẹp:* Khi Complete, GameplayBurst Map Handler gọi `ReleaseToPool()` (`EPSCPoolMethod::ManualRelease`) đưa Component vào pool. Thời gian dọn dẹp `FreeUnusedTime` (mặc định $60\text{s}$) là của **NDC map-entry pool** (`UNiagaraDataChannelHandler_MapBase`), không phải của NiagaraComponent pool; không bảo đảm dọn dẹp đúng một thời điểm tuyệt đối. Chưa có bài đo runtime telemetry chứng minh leak-free.
2. **Emitter 1: `Decal` (Vết Chân Mặt Đất - CPUSim):**
   - **Sim Target:** Bắt buộc `CPUSim`. Căn cứ mã nguồn C++ (`NiagaraDecalRendererProperties.h:35` `IsSimTargetSupported`), Decal Renderer chỉ hỗ trợ GPU khi `SourceMode == Emitter`. Khi render theo từng hạt (`SourceMode == Particles`), engine bắt buộc 100% phải chạy trên `CPUSim`.
   - **Renderer:** `NiagaraDecalRendererProperties`, vật liệu `M_Footprint_Decal`.
   - **EmitterUpdate:** `SpawnConditional` (lọc `SurfaceType == 1`, Spawn Count = 1).
   - **ParticleSpawn:** Đọc `Position`, `Normal`, `Facing`. Gán `Particles.RightFoot = (FootstepType == 0)`.
   - **ParticleUpdate:** Module `Decal_Attributes`: Gán `Decal Facing <- Normal`, `Decal Alignment <- Facing`. Dùng dynamic input `MakeCustomVectorFromBool(RightFoot)` để lật kích thước trục X/Y của Decal, giúp tái sử dụng 1 vật liệu duy nhất cho cả chân trái và chân phải.
3. **Emitter 2: `Smoke` (Bụi Khói Tiếp Đất - GPUComputeSim):**
   - **Renderer:** `NiagaraSpriteRendererProperties`, vật liệu flipbook `MI_SmokePuffLight_8x8`.
   - **EmitterUpdate:** `SpawnDirect` (Min = 1, Max = 2 hạt).
   - **ParticleSpawn:** `AddVelocity 1 <- Normal` (thổi khói bốc lên) + `AddVelocity 2 <- Velocity` (kéo khói bay theo đà chạy của nhân vật).
4. **Emitter 3: `Debris` (Sỏi Đá Văng - GPUComputeSim):**
   - **Renderer:** `NiagaraMeshRendererProperties`, gồm 3 Static Mesh sỏi đá `S_Concrete_Rubble`.
   - **EmitterUpdate:** `SpawnConditional` (Min = 50, Max = 70 hạt).
   - **ParticleSpawn:** Phân bố vị trí bằng `ShapeLocation` với Uniform Index nối từ `NDC Spawn Index` và `NDC Spawn Count`.
   - **Ranh giới culling:** `RendererVisibilityTagBinding` so khớp `Particles.VisibilityTag` với `RendererVisibility = 1` để **lọc hiển thị cho từng particle** (particle nào có tag == 1 thì được vẽ, tag khác 1 bị lọc bỏ), **KHÔNG bật/tắt toàn bộ renderer instance** và **KHÔNG chọn 1 trong 3 mesh**. Thuộc tính `Particles.MeshIndex` không được ghi trong stack của Emitter. Thổi vận tốc nón bằng `ShapeNormal` kết hợp đà chạy `Velocity`.

---

## 4. Công Thức 3: Lõi Từ Tính Ma Thuật Đa Chiều Bằng Scratch Pad (`NS_MagneticCore_Harmonic`)

```mermaid
graph LR
    A["50,000 Hạt GPU"] --> B["Shape Location (Sphere 1000 cm)"]
    B --> C["Scratch Pad Module: Damped Spring Oscillator"]
    C --> D["Semi-Implicit Euler Solver"]
    D --> E["Sprite / Ribbon Renderer (Aligned to Velocity)"]
```

### 4.1. Mục tiêu thị giác
50,000 hạt phát sáng xoay tròn và bị hút mạnh mẽ về tâm một quả cầu năng lượng theo quy luật dao động lò xo điều hòa có giảm chấn, tạo cảm giác lực từ tính vật lý hữu cơ cực kỳ mượt mà.

### 4.2. Cấu hình Stack
- **Sim Target:** `GPUComputeSim` (**Bắt buộc cho 50,000 hạt**).
- **Spawn Stack:**
  - `Spawn Burst Instantaneous`: `Count = 50000`.
  - `Initialize Particle`: `Lifetime = 12.0s`, `Sprite Size = (4, 4)`.
  - `Shape Location`: `Sphere Radius = 1200 cm`, chọn chế độ chỉ sinh trên bề mặt vỏ (`Surface Only`).

### 4.3. Module Scratch Pad: `HarmonicAttractorModule`
Tạo một Scratch Pad Module trong `Particle Update`:
- **Inputs:**
  - `TargetPosition` (`Position`, Mặc định `System.Position`).
  - `SpringStiffness` (`Float`, Mặc định `18.0`).
  - `DampingRatio` (`Float`, Mặc định `0.85` - Gần mức tới hạn).
  - `MaxForce` (`Float`, Mặc định `8000.0`).
- **Logic Graph:**
  1. Tính khoảng cách vector từ hạt đến tâm: $\vec{D} = \text{TargetPosition} - \text{Particles.Position}$.
  2. Tính gia tốc lò xo: $\vec{A}_{\text{spring}} = \vec{D} \times \text{SpringStiffness}$.
  3. Tính hệ số cản theo công thức tới hạn: $C_{\text{damp}} = 2.0 \times \text{DampingRatio} \times \sqrt{\text{SpringStiffness}}$.
  4. Tính lực cản triệt tiêu dao động dư thừa: $\vec{F}_{\text{damp}} = - \text{Particles.Velocity} \times C_{\text{damp}}$.
  5. Thêm thành phần vận tốc tiếp tuyến tạo chuyển động xoay quanh trục $Z$:
     $$\vec{V}_{\text{tangent}} = \text{Normalize}\left(\vec{D} \times \text{Vector}(0, 0, 1)\right) \times 400.0$$
  6. Tổng hợp gia tốc:
     $$\vec{A}_{\text{total}} = \vec{A}_{\text{spring}} + \vec{F}_{\text{damp}} + \vec{V}_{\text{tangent}}$$
  7. Giới hạn độ lớn gia tốc bằng hàm `Clamp Length` với bán kính `MaxForce`.
  8. Ghi vào thuộc tính tạm: `Map Set -> Transient.SpringAcceleration`.
- **Cập nhật vận tốc:**
  - Đưa `Transient.SpringAcceleration` vào `Acceleration Force`.
  - Gọi `Solve Forces and Velocity` để cập nhật tọa độ hạt.

### 4.4. Khâu hiển thị (Renderer)
- **Sprite Renderer:**
  - `Alignment`: `Velocity Aligned`.
  - `Facing Mode`: `Camera Position`.
  - Kích thước kéo dài theo tốc độ: Trục $X$ tỷ lệ thuận với `Length(Velocity)`, tạo cảm giác tia sáng năng lượng vút bay.
  - Màu sắc: Scale Color theo tốc độ (Hạt bay càng nhanh thì chuyển màu sang Trắng xanh Cyan cực sáng, hạt đứng yên chuyển về Tím thẫm).

---

## 5. Danh Mục Kiểm Tra Chất Lượng Sản Phẩm (Production Ready Checklist)

Trước khi submit bất kỳ Niagara System nào vào source code dự án, Technical Artist phải kiểm tra đủ 6 mục sau:
- [ ] Đã gán `UNiagaraEffectType` hợp lệ chưa?
- [ ] Bounding Box đã chuyển sang `Fixed Bounds` chưa? (Tuyệt đối không để Dynamic Bounds trên GPU Emitter).
- [ ] Cờ `bAllowPreCullingByViewFrustum` đã được bật chưa?
- [ ] Đã kích hoạt Bounding Cutout Geometry cho các Texture khói lửa chưa?
- [ ] Vòng đời `Lifetime` của hạt có bị tràn vô hạn không?
- [ ] Đã test thử với lệnh `fx.Niagara.Debug.Hud ValidationEnabled=1` và không có lỗi `NaN` nào trong log chưa?
