# Tổng Quan 27 Nhóm Module Bản Địa trong Niagara UE 5.8 (Core Module Families Overview)

Hệ thống thư viện module bản địa của Unreal Engine 5.8 được phân bố trong thư mục engine `C:\Program Files\Epic Games\UE_5.8\Engine\Plugins\FX\Niagara\Content\Modules` gồm 283 asset chia thành 27 nhóm chuyên biệt:

---

## 1. Bảng Phân Loại 27 Nhóm Module

| STT | Nhóm Module | Đường Dẫn Asset | Số Lượng Module | Chức Năng Cốt Lõi |
|---|---|---|---|---|
| 1 | **Spawn** | `Modules/Spawn/` | 18 | Khởi tạo hạt (`InitializeParticle V2`), cấp phát ID, thiết lập trạng thái ban đầu. |
| 2 | **Location** | `Modules/Spawn/Location/` | 14 | Định vị vị trí hạt trên các hình khối (`ShapeLocation V2`), bề mặt mesh, đường cong. |
| 3 | **Velocity** | `Modules/Spawn/Velocity/` | 8 | Cấp vận tốc ban đầu (`AddVelocity`, `VelocityInCone`, `LinearVelocity`). |
| 4 | **Solvers** | `Modules/Solvers/` | 6 | Tích phân chuyển động, giải phương trình lực (`SolveForcesAndVelocity`). |
| 5 | **Forces** | `Modules/Update/Forces/` | 16 | Các trường lực tác động liên tục (`CurlNoiseForce V2`, `Drag`, `GravityForce`, `WindForce`, `PointAttraction`, `VortexForce`). |
| 6 | **Collision** | `Modules/Collision/` | 12 | Xử lý va chạm vật lý: CPU Line Trace, GPU Scene Depth, Distance Fields. |
| 7 | **Color** | `Modules/Update/Color/` | 8 | Kiểm soát màu sắc, độ trong suốt và HDR phát sáng (`ScaleColor`, `ColorFade`). |
| 8 | **Lifetime** | `Modules/Update/Lifetime/` | 6 | Quản lý vòng đời hạt, chuyển đổi trạng thái sống/chết (`ParticleState`, `KillParticles`). |
| 9 | **Emitter** | `Modules/Emitter/` | 15 | Quản lý chu kỳ Emitter, tần suất sinh hạt (`SpawnBurst_Instantaneous`, `SpawnRate`, `EmitterState`). |
| 10 | **System** | `Modules/System/` | 6 | Điều phối vòng đời System (`SystemState`). |
| 11 | **Scale** | `Modules/Update/Scale/` | 10 | Co giãn kích thước hạt (`ScaleSpriteSize`, `ScaleMeshSize`). |
| 12 | **Rotation** | `Modules/Update/Rotation/` | 12 | Tốc độ quay góc, xoay quanh trục (`InitialMeshOrientation`, `RotateAroundPoint`). |
| 13 | **Orientation** | `Modules/Update/Orientation/` | 8 | Hướng mặt hạt theo vector vận tốc hoặc camera (`SpriteFacingAndAlignment`). |
| 14 | **Ribbons** | `Modules/Ribbons/` | 14 | Nối hạt thành dải ruy-băng, phân dải UV, xoắn dây cáp (`RibbonTwist`, `SetRibbonWidth`). |
| 15 | **Mesh** | `Modules/Mesh/` | 10 | Điều khiển Static Mesh particles, xoay mesh, mesh flipbook. |
| 16 | **Decal** | `Modules/Decal/` | 6 | Chiếu Decal từ hạt, làm mờ decal theo thời gian sống. |
| 17 | **Light** | `Modules/Light/` | 6 | Điều khiển bán kính đèn và cường độ sáng cho Light Renderer. |
| 18 | **Audio** | `Modules/Audio/` | 8 | Phát âm thanh theo vị trí hạt, đọc biên độ âm thanh. |
| 19 | **Events** | `Modules/Events/` | 12 | Tạo và tiêu thụ Event (`GenerateCollisionEvent`, `EventHandler`). |
| 20 | **AttributeReader** | `Modules/AttributeReader/` | 8 | Đọc thuộc tính hạt từ emitter khác (Lead-Follower particles). |
| 21 | **Constraints** | `Modules/Constraints/` | 10 | Khóa cứng khoảng cách, ràng buộc lò xo cơ học giữa các hạt. |
| 22 | **Landscape** | `Modules/Landscape/` | 6 | Lấy mẫu độ cao, độ dốc và lớp đất đá của Landscape. |
| 23 | **RVT** | `Modules/RVT/` | 6 | Đọc/ghi vào Runtime Virtual Texture. |
| 24 | **Scalability** | `Modules/Scalability/` | 8 | Cắt tỉa chi tiết hạt theo khoảng cách camera và Significance. |
| 25 | **NeighborQuery** | `Modules/NeighborQuery/` | 8 | Tính toán bầy đàn (Boids/Flocking) qua GPU Neighbor Grid. |
| 26 | **PostSolvers** | `Modules/PostSolvers/` | 8 | Chỉnh sửa vị trí sau vật lý: dính sàn, kẹp biên độ giới hạn. |
| 27 | **Debug** | `Modules/Debug/` | 12 | Vẽ vector lực, tọa độ, hộp bao và in chữ chẩn đoán trên hạt. |

---

## 2. Trật Tự Khuyên Dùng Chuẩn Trong Particle Stack

Để mô phỏng ổn định và không bị lỗi phụ thuộc biến (Dependency Warnings), thứ tự sắp xếp module trong stack luôn phải tuân theo thứ tự vật lý:

### Trong `Particle Spawn`:
1. `Initialize Particle` (Cấp phát Lifetime, Size, Color, Mass ban đầu).
2. `Shape Location` (Đặt tọa độ xuất phát).
3. `Add Velocity` (Cấp vector vận tốc khởi đầu).
4. `Set Parameters / Map Set` (Lưu các biến gốc bất biến: `HomePosition`, `HomeNormal`).

### Trong `Particle Update`:
1. `Particle State` (Tăng tuổi hạt `Age += dt`, kiểm tra cái chết).
2. Các trường lực (`GravityForce`, `WindForce`, `CurlNoiseForce`, `Drag`).
3. Lực tùy biến hoặc lò xo trong `Scratch Pad`.
4. `Solve Forces and Velocity` (**Bắt buộc nằm SAU các module Lực và TRƯỚC các module vị trí**).
5. `Collision` (Kiểm tra va chạm sau khi đã tính vận tốc mới).
6. Biến đổi hiển thị (`Scale Color`, `Scale Sprite Size`, `Dynamic Material Parameters`).
