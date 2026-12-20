# Inventory Rút Gọn: Các Module & Data Interface Thực Chiến Trọng Tâm (UE 5.8)

> **Cảnh báo (Disclaimer):** Bảng kiểm kê này (Inventory) được chủ đích đánh dấu là **PARTIAL**. Tài liệu này phân loại rạch ròi các thực thể có thể xác thực (UClass, Script Asset, Graph Node). Đường dẫn Asset Path được ghi nhận từ mã nguồn vật lý (filesystem) chứ không phải Live Registry (Object Path).

---

## 1. Hạng Mục Data Interfaces (Kiểu `UClass` C++)

| Thực Thể C++ (UClass) | Family | Usecase Thực Chiến | Current Evidence State | Priority |
|---|---|---|---|---|
| `/Script/Niagara.NiagaraDataInterfaceSimCacheReader` | Cache | Playback offline sim cache từ bake sequencer vào realtime FX | `discovered` (Kiến trúc 07) | High |
| `/Script/Niagara.NiagaraDataInterfaceNeighborGrid3D` | Grid | Flocking, PBD, Particle-to-Particle interaction trên GPU | `discovered` (Kiến trúc 08) | High |
| `/Script/Niagara.NiagaraDataInterfaceGrid2DCollection` | Grid | RenderTarget painting, 2D fluid advection | `explained` (Simulation Stages) | Med |
| `/Script/Niagara.NiagaraDataInterfaceGrid3DCollection` | Grid | 3D volumetric fog, fluid sim, SDF manipulation | `discovered` | High |
| `/Script/Niagara.NiagaraDataInterfaceExport` | Utility | Gửi mảng dữ liệu (position, hit) từ GPU mô phỏng ngược về CPU | `discovered` | Med |
| `/Script/Niagara.NiagaraDataInterfaceCollisionQuery` | Collision | Asynchronous scene trace, depth buffer lookup, distance field | `explained` (Solvers) | Med |
| `/Script/Niagara.NiagaraDataInterfaceCurve` | Math | Float curves đánh giá theo NormalizedAge (Color Curve là DI riêng) | `inspected` | Low |
| `/Script/Niagara.NiagaraDataInterfaceLandscape` | Geometry | Sampling landscape height/normal map cho cỏ, bụi | `discovered` | High |
| `/Script/Niagara.NiagaraDataInterfaceVectorField` | Vector | Hút hạt theo 3D grid vectors pre-computed (FGA) | `discovered` | Med |
| `/Script/Niagara.NiagaraDataInterfaceRenderTargetVolume` | Volume | Đọc/Ghi 3D Texture Render Targets cho GPU volumetric clouds | `discovered` | High |
| `/Script/Niagara.NiagaraDataInterfaceSkeletalMesh` | Sampling | Lấy vị trí bone/socket cho vfx dính trên nhân vật (Sword trail) | `explained` | Med |
| `/Script/Niagara.NiagaraDataInterfaceStaticMesh` | Sampling | Sampling point, normal, UV từ Mesh tĩnh | `explained` | Med |
| `/Script/Niagara.NiagaraDataInterfaceTexture` | Sampling | Đọc pixel từ UTexture2D (mask, color, displacement) | `discovered` | Med |
| `/Script/Niagara.NiagaraDataInterfaceVolumeTexture` | Sampling | Đọc dữ liệu từ 3D Volume Texture thực sự (không phải packed 2D) | `discovered` | Med |
| `/Script/Niagara.NiagaraDataInterfaceCamera` | Camera | Culling thủ công theo camera FOV/cự ly, hoặc scale sprite | `discovered` | Low |

---

## 2. Hạng Mục Scripting (Kiểu `UNiagaraNode` trong Graph)

| Thực Thể C++ (UNiagaraNode) | Family | Usecase Thực Chiến | Current Evidence State | Priority |
|---|---|---|---|---|
| `/Script/NiagaraEditor.NiagaraNodeCustomHlsl` | Scripting | Chèn inline shader code vào Scratch Pad để tối ưu math/matrix | `discovered` (Kiến trúc 06) | High |
| `/Script/NiagaraEditor.NiagaraNodeParameterMapGet` | Scripting | Trích xuất giá trị từ Parameter Map flow | `explained` | High |
| `/Script/NiagaraEditor.NiagaraNodeParameterMapSet` | Scripting | Ghi giá trị vào Parameter Map flow (tạo Side-effects) | `explained` | High |

---

## 3. Hạng Mục Core Modules (Kiểu `UNiagaraScript` Assets)

*Đường dẫn thực tế được xác minh từ thư mục `Content/Modules` của Engine Plugin, ánh xạ ảo vào `/Niagara/Modules/`.*

| File System Path | Tiêu đề Node | Usecase Thực Chiến | Current Evidence State | Priority |
|---|---|---|---|---|
| `/Niagara/Modules/Spawn/Location/V2/ShapeLocation` | `Shape Location` | Sinh hạt dạng khối cầu, hộp, vòng | `explained` | High |
| `/Niagara/Modules/Events/GenerateLocationEvent` | `Generate Location Event` | Phát event vị trí; không tự spawn hạt phụ. Điều kiện phát và payload cụ thể cần inspect graph, không mặc định là death/collision event. | `discovered` | Med |
| `/Niagara/Modules/Update/Forces/VortexForce` | `Vortex Force` | Xoáy hạt quanh một trục 3D định sẵn (Tornado, portal) | `discovered` | Med |
| `/Niagara/Modules/Collision/Collision` | `Collision` | Tương tác bật nảy hạt với môi trường | `explained` | Low |
| `/Niagara/Modules/Update/Lifetime/KillParticles` | `Kill Particles` | Bỏ hạt vượt ranh giới hoặc điều kiện logic (Culling) | `explained` | Low |
| `/Niagara/Modules/Update/Size/ScaleSpriteSize` | `Scale Sprite Size` | Nội suy kích thước sprite qua curve theo tuổi hạt | `inspected` | Low |

*(Bảng này liệt kê chính xác 24 hạng mục cốt lõi).*
