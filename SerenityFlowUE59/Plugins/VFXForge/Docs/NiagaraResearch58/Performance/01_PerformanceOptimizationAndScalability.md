# Tối Ưu Hóa Hiệu Năng & Khả Năng Mở Rộng Hệ Thống Niagara (Performance & Scalability)

> **Phiên bản engine đối chiếu:** Unreal Engine `5.8.3`  
> **Source code C++ đối chiếu:**  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Classes/NiagaraEffectType.h` (L23-L392, L403-L576)  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraEffectType.cpp` (L20-L125, L295-L365)  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraScalabilityManager.h` (L15-L111)  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraScalabilityManager.cpp` (L10-L77, L208-L373, L377-L481, L560-L650)  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraWorldManager.h` (L73-L92, L96-L250)  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraWorldManager.cpp` (L2100-L2250)  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Classes/NiagaraSystem.h` (L814-L855)  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraSystem.cpp` (L4235-L4334, L4341-L4372)  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Classes/NiagaraEmitter.h` (L300-L352, L994-L995)  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraEmitter.cpp` (L3743-L3780)  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Internal/Stateless/NiagaraStatelessEmitter.h`  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Private/Stateless/NiagaraStatelessEmitter.cpp` (L420-L452, L587-L598)  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Private/Stateless/NiagaraStatelessEmitterInstance.cpp` (L580-L605)  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraLightRendererProperties.h` (L37)  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Private/Stateless/NiagaraStatelessComputeManager.cpp` (L57-L71, L257-L350)  
> - `Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraComponentPool.cpp`  
> **Asset thực nghiệm dự án đối chiếu:**  
> - `NET_Gameplay_Burst` (`/Game/NiagaraExamples/EffectTypes/NET_Gameplay_Burst.NET_Gameplay_Burst`)  
> - `NS_Explosion` (`/Game/NiagaraExamples/FX_Explosions/NS_Explosion.NS_Explosion`)  
> **Raw Evidence đối chiếu:**  
> - `Evidence/Raw/NET_Gameplay_Burst_Inspection.json`  
> - `Evidence/Raw/NS_Explosion_SystemInspection.json`  

---

## 1. Bản Chất Các Nguồn Tiêu Hao Tài Nguyên Trong Niagara

Một hiệu ứng hạt Niagara tiêu tốn tài nguyên trên 3 phân hệ độc lập:
1. **CPU GameThread:** Quản lý vòng đời Actor/Component, tính toán khoảng cách culling tới camera, cập nhật tham số `User Parameters`, điều phối pooling, và chạy mã mô phỏng hạt CPU Sim (VectorVM SIMD).
2. **GPU Compute Shader:** Chạy các dispatch compute mô phỏng vật lý hạt GPU (`FNiagaraGPUInstanceDispatch`), tính toán Curl Noise, lực hút, và va chạm Scene Depth / Distance Field.
3. **GPU Rasterizer & Pixel Shader (Render Pass):** Vẽ hình học hạt (Quad Sprites, Ribbons, Meshes) lên các Render Targets / G-Buffer hoặc Translucent Buffer. Đây là nơi thường xảy ra nghẽn nghiêm trọng nhất do hiện tượng **Translucent Overdraw** khi nhiều lớp hạt bán trong suốt chồng lấn diện tích màn hình.

---

## 2. Kiến Trúc Khả Năng Mở Rộng: `UNiagaraEffectType` & Scalability Manager

Trong môi trường sản xuất thực tế, việc tinh chỉnh thông số culling hoặc giảm số lượng hạt không bao giờ được cấu hình thủ công phân tán trên từng System hay Emitter riêng lẻ. Unreal Engine cung cấp kiến trúc phân tầng 3 cấp: **Effect Type $\to$ System Overrides $\to$ Emitter Overrides**, được điều phối tập trung bởi `FNiagaraScalabilityManager` và `FNiagaraWorldManager`.

### 2.1. Sơ Đồ Phân Cấp Sở Hữu & Ghi Đè (Ownership & Override Hierarchy)

```mermaid
graph TD
    subgraph Layer1["1. Project / Asset Type Level: UNiagaraEffectType"]
        ET["UNiagaraEffectType (Shared CDO / Asset)"]
        ET_Freq["UpdateFrequency (SpawnOnly / Low / Med / High / Continuous)"]
        ET_React["CullReaction (Deactivate / DeactivateImmediate / Asleep / Pause)"]
        ET_Sig["SignificanceHandler (Distance / Age / Custom)"]
        ET_PlatSys["SystemScalabilitySettings [Array per PlatformSet]"]
        ET_PlatEmit["EmitterScalabilitySettings [Array per PlatformSet]"]
        ET --> ET_Freq
        ET --> ET_React
        ET --> ET_Sig
        ET --> ET_PlatSys
        ET --> ET_PlatEmit
    end

    subgraph Layer2["2. System Level: UNiagaraSystem"]
        Sys["UNiagaraSystem (Asset Cụ Thể, vd: NS_Explosion)"]
        Sys_Ref["EffectType Reference: GetEffectType()"]
        Sys_Bounds["bFixedBounds & FixedBounds (Bắt buộc cho View Pre-Culling)"]
        Sys_OverBool["bOverrideScalabilitySettings: bool"]
        Sys_Overrides["SystemScalabilityOverrides (FNiagaraSystemScalabilityOverride)"]
        Sys_Resolve["UNiagaraSystem::ResolveScalabilitySettings()"]
        
        Sys --> Sys_Ref
        Sys --> Sys_Bounds
        Sys --> Sys_OverBool
        Sys --> Sys_Overrides
        Sys_Ref -.->|Inherits Baseline| Sys_Resolve
        Sys_Overrides -.->|Selective Override| Sys_Resolve
    end

    subgraph Layer3["3. Emitter Level: UNiagaraEmitter"]
        Emit["UNiagaraEmitter (Emitters trong System)"]
        Emit_Scal["EmitterScalabilityOverrides (bOverrideSpawnCountScale)"]
        Emit_Imp["Importance (Low / Normal / High / Critical)"]
        Emit_Resolve["UNiagaraEmitter::ResolveScalabilitySettings()"]
        
        ET_PlatEmit -.->|Inherits Baseline SpawnCountScale| Emit_Resolve
        Emit_Scal -.->|Selective Override SpawnCountScale| Emit_Resolve
        Emit --> Emit_Imp
        Emit --> Emit_Resolve
    end

    subgraph Runtime["Runtime Execution: GameThread & WorldManager"]
        WM["FNiagaraWorldManager::CalculateScalabilityState()"]
        SM["FNiagaraScalabilityManager::Update()"]
        Sort["ProcessSignificance() & SortedSignificanceCull()"]
        Apply["ApplyScalabilityState()"]
        
        Sys_Resolve --> WM
        WM --> SM
        SM --> Sort
        Sort --> Apply
    end
```

#### Quy Tắc Kế Thừa & Ghi Đè (Resolution Rules)
Căn cứ mã nguồn C++ tại `NiagaraSystem.cpp:4235-4305` và `NiagaraEmitter.cpp:3743-3775`:
1. **Tại cấp System (`UNiagaraSystem::ResolveScalabilitySettings`):**
   - Engine khởi tạo `CurrentScalabilitySettings` từ `ActualEffectType->GetActiveSystemScalabilitySettings()`.
   - Nếu `bOverrideScalabilitySettings == true`, engine duyệt qua danh sách `SystemScalabilityOverrides.Overrides` tìm Platform Set đang active (`Override.Platforms.IsActive()`).
   - Việc ghi đè được thực hiện **có chọn lọc (Selective Granular Override)** qua các cờ bool độc lập:
     * `bOverrideDistanceSettings`: Ghi đè `bCullByDistance` và `MaxDistance`.
     * `bOverrideInstanceCountSettings`: Ghi đè `bCullMaxInstanceCount` và `MaxInstances`.
     * `bOverridePerSystemInstanceCountSettings`: Ghi đè `bCullPerSystemMaxInstanceCount` và `MaxSystemInstances`.
     * `bOverrideVisibilitySettings`: Ghi đè `VisibilityCulling` (`bCullWhenNotRendered`, `bCullByViewFrustum`, `bAllowPreCullingByViewFrustum`, `MaxTimeOutsideViewFrustum`, `MaxTimeWithoutRender`).
     * `bOverrideGlobalBudgetScalingSettings`: Ghi đè struct `BudgetScaling`.
     * `bOverrideCullProxySettings`: Ghi đè `CullProxyMode` và `MaxSystemProxies`.
   - Engine áp đặt giới hạn an toàn tối thiểu: `CurrentScalabilitySettings.MaxDistance = FMath::Max(GNiagaraScalabiltiyMinumumMaxDistance, CurrentScalabilitySettings.MaxDistance);`.
   - Engine tính toán cờ `bNeedsSortedSignificanceCull`: bật thành `true` nếu có bất kỳ giới hạn instance count nào, hoặc cull proxy bật, hoặc có script Niagara nào trong System đọc thuộc tính `SignificanceIndex` (`Script->GetVMExecutableData().bReadsSignificanceIndex`).
2. **Tại cấp Emitter (`UNiagaraEmitter::ResolveScalabilitySettings`):**
   - Mặc định kế thừa `CurrentScalabilitySettings = ActualEffectType->GetActiveEmitterScalabilitySettings()`.
   - Nếu Emitter định nghĩa `ScalabilityOverrides` khớp với platform đang active và bật `bOverrideSpawnCountScale`, giá trị `SpawnCountScale` và `bScaleSpawnCount` cục bộ sẽ ghi đè thiết lập từ Effect Type.
   - Khi scalability thay đổi, engine tự động dọn dẹp bộ nhớ ước lượng runtime: `EmitterData.ClearRuntimeAllocationEstimate(INDEX_NONE);`.

---

### 2.2. Bảng Thuộc Tính Cốt Lõi & Cơ Chế Vận Hành (Core Properties & Source Mechanics)

| Nhóm Thuộc Tính | Biến C++ Trong Header / Source | Giá Trị Hợp Lệ / Kiểu Dữ Liệu | Cơ Chế Kỹ Thuật (Source-Backed) | Ý Nghĩa Thực Chiến |
| :--- | :--- | :--- | :--- | :--- |
| **Update Frequency** | `UNiagaraEffectType::UpdateFrequency` (`NiagaraEffectType.h:427`) | `ENiagaraScalabilityUpdateFrequency`: `SpawnOnly`, `Low`, `Medium`, `High`, `Continuous` | Tại `NiagaraScalabilityManager.cpp:609-612`, nếu `SpawnOnly`, sau pha spawn (`bNewOnly = true`), hàm `Update` của Scalability Manager **thoát ngay lập tức (`return;`)**, bỏ qua hoàn toàn việc đánh giá culling định kỳ. **Lưu ý:** Điều này không triệt tiêu toàn bộ CPU tick của Component (CPU Sim VectorVM, Emitter update, Transform update, Particle Spawn/Update, Parameter evaluation, và Render commands vẫn diễn ra bình thường nếu Component đang hoạt động). Với `Low/Med/High`, chu kỳ kiểm tra lần lượt là 1.0s, 0.5s, 0.25s (`fx.NiagaraScalabilityUpdateTime_*`). `Continuous` cập nhật mỗi frame. Engine áp đặt giới hạn `GScalabilityMaxUpdatesPerFrame = 50` instance/frame để chống nghẽn GameThread, nhưng có **3 ngoại lệ bỏ qua giới hạn 50 này** (xử lý toàn bộ trong frame): (1) `bNewOnly` (spawn evaluation pass), (2) `Continuous`, và (3) `bRefreshOwnerAllowsScalability`. | Thường dùng `SpawnOnly` cho one-shot burst effects ngắn hạn không cần culling sau khi đã sinh hạt. Nếu burst effects có thời gian tồn tại dài hoặc cần culling giữa chừng khi camera quay đi, có thể dùng `Low` hoặc `Medium`. Dùng `Low/Medium` cho ambient loops. Tránh lạm dụng `Continuous`. |
| **Cull Reaction** | `UNiagaraEffectType::CullReaction` (`NiagaraEffectType.h:434`) | `ENiagaraCullReaction`: `Deactivate`, `DeactivateImmediate`, `DeactivateResume`, `DeactivateImmediateResume`, `PauseResume` | Tại `NiagaraScalabilityManager.cpp:420-433`, phân tách thành 2 nhánh:<br>1. **Terminal Reactions (`bKilled = true`):** `Deactivate` (ngừng sinh, hạt cũ chết tự nhiên) hoặc `DeactivateImmediate` (giết sạch hạt ngay). Component bị **hủy đăng ký khỏi Scalability Manager**, không bao giờ tự động sống lại.<br>2. **Resumable Reactions (`bKilled = false`):** `DeactivateResume` (Asleep), `DeactivateImmediateResume` (Asleep and Clear), hoặc `PauseResume` (Pause). Component **vẫn được lưu trong manager để theo dõi có chủ đích (intentional dormancy tracking)**, khi quay lại tầm nhìn hoặc thỏa mãn budget sẽ được tự động kích hoạt lại qua `ActivateInternal(false, true)` hoặc `SetPausedInternal(false, true)`. Đây là cơ chế dormancy có chủ đích của engine, không phải là memory leak. | Lựa chọn phản ứng culling phụ thuộc vào đặc tính vòng đời và kiến trúc gameplay spawner (đồng bộ với Mục 2.4): Với các hiệu ứng bùng nổ (Burst FX) ngắn hạn dùng một lần, thường ưu tiên `DeactivateImmediate` hoặc `Deactivate` để hủy đăng ký hoàn toàn, giải phóng tài nguyên quản lý. Tuy nhiên, nếu burst FX được spawn trước (pre-spawned) hoặc cần chuyển sang trạng thái ngủ (dormancy) chờ người chơi quay lại khu vực thì có thể dùng các chế độ `Resume` tùy spawner logic. Với các hiệu ứng môi trường lặp lại (Ambient loops), thường ưu tiên các chế độ `Resume` (`DeactivateResume`, `DeactivateImmediateResume`, `PauseResume`) để tự động hồi sinh khi người chơi quay lại tầm nhìn mà không cần gọi hàm spawn mới từ gameplay. |
| **Distance Culling** | `FNiagaraSystemScalabilitySettings::bCullByDistance`, `MaxDistance` (`NiagaraEffectType.h:198-210`) | `bool`, `float` (cm) | `WorldMan->DistanceCull`: Tính khoảng cách Euclid giữa tọa độ Component/System và Camera gần nhất. Nếu $> \text{MaxDistance}$, đánh dấu `bCulled = true`. | Cho phép triệt tiêu mô phỏng các hiệu ứng ở quá xa tầm mắt của người chơi. |
| **Visibility Pre-Culling** | `bCullByViewFrustum`, `bAllowPreCullingByViewFrustum` (`NiagaraEffectType.h:170-175`) | `bool`, `float` | Căn cứ `NiagaraWorldManager.cpp:2143-2167`, hàm `CalculateScalabilityState` thực hiện tuần tự: (1) Gọi `DistanceCull(EffectType, ScalabilitySettings, Component, OutState)` trước tiên; (2) Nếu `GEnableNiagaraVisCulling` bật, tính `Bounds = Component->CalcBounds(...)`; (3) Tại nhánh `if (bIsPreCull)`, engine kiểm tra `if (System->bFixedBounds)` rồi mới gọi `ViewBasedCulling(...)`. **Lưu ý quan trọng:** Không tồn tại câu lệnh `if(bIsPreCull && !System->bFixedBounds) return false;`. Việc thiếu Fixed Bounds chỉ bỏ qua nhánh `ViewBasedCulling` trong pre-cull, hoàn toàn **không vô hiệu hóa toàn bộ pre-cull** vì `DistanceCull` độc lập chạy trước đó và các kiểm tra instance count / budget culling phía sau vẫn thực thi bình thường.<br>*(Lưu ý: Đây là năng lực C++ của engine; trong cấu hình thực tế của sample `NET_Gameplay_Burst`, các cờ `bCullByViewFrustum` và `bAllowPreCullingByViewFrustum` đều mang giá trị `false`)*. | Bật `Fixed Bounds` trên System là điều kiện tiên quyết nếu muốn áp dụng kiểm tra góc nhìn camera (Frustum Pre-Cull) ngay tại thời điểm spawn để chặn sinh hạt ngoài màn hình. |
| **Visibility Culling** | `bCullWhenNotRendered`, `MaxTimeWithoutRender` (`NiagaraEffectType.h:163-184`) | `bool`, `float` (giây) | Phụ thuộc vào phản hồi từ Render Thread: `GetWorld()->LastRenderTime - Component->GetLastRenderTime()`. Nếu thời gian không được render vượt quá `MaxTimeWithoutRender` (mặc định 1.0s), đánh dấu culling. Không thể dùng làm Pre-Cull vì cần proxy đã tồn tại. | Dọn dẹp các hiệu ứng bị che khuất hoàn toàn sau tường hoặc vật cản lớn trong thời gian dài. |
| **Significance Handlers** | `UNiagaraEffectType::SignificanceHandler` (`NiagaraEffectType.h:438`) | `UNiagaraSignificanceHandlerDistance`, `UNiagaraSignificanceHandlerAge`, Custom C++ | `Distance`: Độ quan trọng $= 1.0 / \text{LODDistance}$ (`NiagaraEffectType.cpp:325`).<br>`Age`: Độ quan trọng $= 1.0 / \text{Age}$ (`NiagaraEffectType.cpp:356`, mới hơn thì quan trọng hơn).<br>Khi số lượng vượt quá `MaxInstances` hoặc `MaxSystemInstances`, `ProcessSignificance` sắp xếp giảm dần theo Significance; hàm `SortedSignificanceCull` giữ lại $N$ instance quan trọng nhất, cull toàn bộ số còn lại. **Lưu ý:** Hệ thống Significance sắp xếp các đối tượng `UNiagaraComponent*` / System instances, không phải từng hạt particle đơn lẻ.<br>*(Lưu ý: Trong cấu hình thực tế của sample `NET_Gameplay_Burst`, các cờ `bCullMaxInstanceCount` và `bCullPerSystemMaxInstanceCount` đều mang giá trị `false`)*. | Kiểm soát trần số lượng effect đồng thời trên màn hình mà không làm chớp giật các effect quan trọng đang ở gần người chơi. |
| **Global Budget Scaling** | `FNiagaraGlobalBudgetScaling` (`NiagaraEffectType.h:114-152`) | `bCullByGlobalBudget`, `bScaleMaxDistanceByGlobalBudgetUse`, `FNiagaraLinearRamp` | Khi hệ thống đo đạc hiệu năng toàn cục (`FFXBudget::GetWorstAdjustedUsage()`) vượt ngưỡng tải, engine dùng đường cong `FNiagaraLinearRamp` để **co ngắn `MaxDistance` và hạ trần `MaxInstances` theo thời gian thực**, tăng tính hung hăng của culling khi frame rate tụt.<br>*(Lưu ý: Trong cấu hình thực tế của sample `NET_Gameplay_Burst`, `bCullByGlobalBudget` mang giá trị `false`)*. | Giữ vững tốc độ khung hình (frame pacing) trong các pha combat hỗn loạn có quá nhiều hiệu ứng bùng nổ cùng lúc. |
| **Cull Proxies** | `CullProxyMode`, `MaxSystemProxies` (`NiagaraEffectType.h:237-246`) | `ENiagaraCullProxyMode::Instanced_Rendered` | Tại `NiagaraScalabilityManager.cpp:339-356`, khi các instance ở xa bị culling, thay vì tắt ngấm, engine chạy **1 instance mô phỏng duy nhất** và vẽ đại diện tại vị trí của tất cả các instance bị cull qua Instanced Draw Calls (tối đa `MaxSystemProxies` đại diện). Không áp dụng cho instance bị cull bởi Visibility. | Giúp duy trì sự hiện diện thị giác ở hậu cảnh xa bằng cách chỉ chạy 1 instance mô phỏng duy nhất và vẽ đại diện qua Instanced Draw Calls, tránh chạy nhiều instance mô phỏng độc lập. |

---

### 2.3. Case Study Thực Tế: Phân Tích Cặp Asset `NET_Gameplay_Burst` & `NS_Explosion`

Từ các bản trích xuất trực tiếp trong thư mục `Evidence/Raw/` (`NET_Gameplay_Burst_Inspection.json` và `NS_Explosion_SystemInspection.json`):

```mermaid
graph LR
    subgraph NET["Asset: NET_Gameplay_Burst"]
        F["UpdateFrequency: SpawnOnly"]
        R["CullReaction: DeactivateImmediate"]
        S["SignificanceHandler: UNiagaraSignificanceHandlerAge"]
        P_Low["Low (-31): MaxDist=150m, SpawnScale=0.3"]
        P_Med["Med (-30): MaxDist=200m, SpawnScale=0.6"]
        P_High["High (-28): MaxDist=300m, SpawnScale=0.8"]
        P_Epic["Epic (-24): MaxDist=500m, SpawnScale=1.0"]
        P_Cine["Cine (-16): MaxDist=Unlimited, SpawnScale=1.0"]
    end

    subgraph SYS["NS_Explosion"]
        FB["system_fixed_bounds: Enabled (Min=-750, Max=750)"]
        EmitCount["8 Emitters (CPUSim & GPUSim)"]
        Link["EffectType Link: NET_Gameplay_Burst"]
    end

    NET -->|Áp Đặt Scalability Policy| SYS
```

#### Bảng Dữ Liệu Kỹ Thuật Độc Lập Giữa Các Mức Chất Lượng
Theo dữ liệu serialized của `NET_Gameplay_Burst`:

| Mức Chất Lượng (Quality Level) | Quality Mask | `bCullByDistance` | `maxDistance` (cm / m) | `bScaleSpawnCount` | `spawnCountScale` (Hệ số cấu hình) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Low** | `-31` | `true` | `15,000 cm` (150 m) | `true` | `0.30` (Hệ số 0.3) |
| **Medium** | `-30` | `true` | `20,000 cm` (200 m) | `true` | `0.60` (Hệ số 0.6) |
| **High** | `-28` | `true` | `30,000 cm` (300 m) | `true` | `0.80` (Hệ số 0.8) |
| **Epic** | `-24` | `true` | `50,000 cm` (500 m) | `false` | `1.00` (Hệ số 1.0) |
| **Cine** | `-16` | `false` | `0 cm` (Không giới hạn) | `false` | `1.00` (Hệ số 1.0) |

#### Rationale Thiết Kế Của Cặp Asset Mẫu
1. **Sự kết hợp giữa `UpdateFrequency = SpawnOnly` và `CullReaction = DeactivateImmediate`:**
   - `NS_Explosion` là một vụ nổ one-shot (vòng đời hữu hạn ~1.5 - 2.5 giây).
   - **Phân biệt Pre-Cull trước khi tạo Component vs Cull sau Activation:**
     * *Pre-Cull tại điểm sinh (`NiagaraFunctionLibrary.cpp:120-161`):* Nếu gọi spawn qua hàm `SpawnSystemAtLocationWithParams` với `bPreCullCheck = true`, khi camera đứng cách vụ nổ $> 150\text{ m}$ (trên máy Low) hoặc $> 500\text{ m}$ (trên máy Epic), hàm `WorldManager->ShouldPreCull` trả về `true` $\to$ Engine **không gọi `CreateNiagaraSystem`**, trả về con trỏ `PSC = nullptr`. Hoàn toàn không tạo Component, không cấp phát tài nguyên mô phỏng GPU (particle data buffer, instance counter offset), không chạy Compute Shader, và không có delegate hay pooling nào diễn ra ở frame 0 vì Component chưa hề tồn tại (lưu ý: điều này không suy ra toàn engine không có bất kỳ bộ nhớ framework tạm thời nào phát sinh trong quá trình đánh giá tham số).
     * *Cull sau Activation (`NiagaraScalabilityManager.cpp:420-432`):* Nếu Component đã được tạo trước đó và sau đó bị culling trong quá trình chạy, `ApplyScalabilityState` thực thi `DeactivateImmediateInternal`, tiêu diệt các hạt đang sống và đưa về trạng thái Complete để thu hồi về pool (nếu pooling được bật). Trong trường hợp này, tài nguyên GPU có thể đã được cấp phát từ frame trước.
     * *Pha thực thi sau khi spawn:* Nếu vụ nổ nằm trong cự ly hợp lệ và được sinh thành công, `SpawnOnly` bỏ qua việc đưa instance vào vòng lặp kiểm tra scalability định kỳ của `FNiagaraScalabilityManager::Update` (`NiagaraScalabilityManager.cpp:609-612`), giúp tiết kiệm chi phí GameThread cho Scalability Manager. Tuy nhiên, CPU GameThread vẫn tiếp tục xử lý các tick mô phỏng hạt (VectorVM), Emitter update, transform update và parameter evaluation của Component cho tới khi nó hoàn thành.
2. **Vai trò của `Fixed Bounds` trên `NS_Explosion` & Ranh Giới Capability vs Sample:**
   - Trong `NS_Explosion_SystemInspection.json`, `system_fixed_bounds_enabled = true` với `Min=(X=-750, Y=-750, Z=-100)`, `Max=(X=750, Y=750, Z=750)`.
   - **Về mã nguồn C++ đối chiếu:** Căn cứ `NiagaraWorldManager.cpp:2141-2167`:
     ```cpp
     DistanceCull(EffectType, ScalabilitySettings, Component, OutState);

     if (GEnableNiagaraVisCulling)
     {
         FBoxSphereBounds Bounds = Component->CalcBounds(Component->GetComponentToWorld());
         ...
         if(bIsPreCull)
         {
             if (System->bFixedBounds)//We need valid bounds for view based culling so if we're preculling, restrict to systems with fixed bounds.
             {
                 ViewBasedCulling(EffectType, ScalabilitySettings, Bounds.GetSphere(), TimeSinceRendered, bIsPreCull, OutState);
             }
         }
         else
         {
             if (GbAllowVisibilityCullingForDynamicBounds || System->bFixedBounds)
             {
                 ViewBasedCulling(EffectType, ScalabilitySettings, Bounds.GetSphere(), TimeSinceRendered, bIsPreCull, OutState);
             }
         }
     }
     ```
     Đoạn mã trên chứng minh rõ ràng: Khi thực hiện pre-cull, engine **chỉ gọi `ViewBasedCulling` khi `System->bFixedBounds == true`**. Nếu System dùng Dynamic Bounds, engine chỉ đơn thuần bỏ qua nhánh kiểm tra góc nhìn camera `ViewBasedCulling`, **hoàn toàn không vô hiệu hóa kiểm tra `DistanceCull`** đã chạy trước đó ở dòng 2143.
   - **Về cấu hình thực tế của Sample:**
     * Trong file kiểm tra `NET_Gameplay_Burst_Inspection.json`, các cờ `bCullByViewFrustum`, `bAllowPreCullingByViewFrustum`, `bCullMaxInstanceCount`, `bCullPerSystemMaxInstanceCount`, và `bCullByGlobalBudget` đều mang giá trị `false`.
     * Trong file kiểm tra `NS_Explosion_SystemInspection.json`, công cụ kiểm tra hiện tại chưa trích xuất struct `SystemScalabilityOverrides` $\to$ Đánh dấu **`[Unresolved]`** đối với System Overrides.
     * **Kết luận:** Do chưa có bằng chứng thực nghiệm về overrides, **tuyệt đối không kết luận sample `NS_Explosion` đang pre-cull phía sau camera hoặc đang dùng instance/global-budget culling**. Vai trò thực tế của Fixed Bounds trên `NS_Explosion` trong sample là cố định hộp bao tĩnh cho rendering/culling cơ bản mà không tốn chi phí tính Dynamic Bounds trên GPU mỗi frame, đồng thời sẵn sàng đáp ứng điều kiện tiên quyết của engine nếu sau này dự án bật `bAllowPreCullingByViewFrustum`.
3. **Thang đo mật độ hạt theo phần cứng (`spawnCountScale`):**
   - Giá trị `SpawnCountScale` (Low=0.3, Med=0.6, High=0.8) là thiết lập cấu hình khai báo trong Emitter Scalability Settings của `NET_Gameplay_Burst`.
   - Cần lưu ý rằng đây là hệ số tỉ lệ đầu vào của hệ thống scale. Việc số lượng hạt thực tế của từng emitter trong 8 emitters của `NS_Explosion` có giảm chính xác về 30% hay không phụ thuộc vào việc Emitter có cấu hình ghi đè (`bOverrideSpawnCountScale`), logic phân bổ trong module spawn (như Dynamic Inputs, hàm làm tròn, hoặc clamp số lượng hạt). Cần kiểm tra override và logic của từng emitter trước khi kết luận số lượng hạt thực tế.

---

### 2.4. Phân Tích Thực Chiến Cho Technical Artist (Production Architecture)

#### 1. Khi Nào Dùng Chung vs Bắt Buộc Tách Riêng Effect Type?
- **Dùng chung (`Shared Effect Type`):**
  * Áp dụng cho các nhóm hiệu ứng có **cùng bản chất vòng đời (Lifetime Profile)** và **cùng mức độ ưu tiên gameplay**.
  * Ví dụ chuẩn: Tạo 1 `NET_Gameplay_Burst` dùng chung cho toàn bộ: tiếng súng bắn, đạn va chạm tường, máu văng, tia lửa tóe, vụ nổ lựu đạn nhỏ. Tạo 1 `NET_Ambient_Loop` dùng chung cho: khói ống khói, đuốc lửa gắn tường, sương mù đáy vực, bụi lơ lửng.
- **Bắt buộc tách riêng (`Distinct Effect Types`):**
  * **Hiệu ứng có tính chất Gameplay-Critical (Sống còn với lối chơi):** Vòng cảnh báo đỏ (Telegraph AOE) của Boss trước khi tung đòn sát thủ, tia laser ngắm bắn của Sniper quái, vệt độc dưới đất.
    * *Phân định kỹ thuật về Local-Player Classification (`bIsPlayerEffect` vs `IsLocalPlayerEffect`):*
      - Tại spawn API (`NiagaraFunctionLibrary.cpp:123-138`), `SpawnParams.bIsPlayerEffect` là biến bool được truyền vào qua struct `FFXSystemSpawnParameters`. Nếu `bIsPlayerEffect == true`, hàm gọi `PSC->SetForceLocalPlayerEffect(true)`.
      - Tại component (`NiagaraComponent.cpp:3652-3655`), `bool UNiagaraComponent::IsLocalPlayerEffect() const { return GetForceLocalPlayerEffect() || FNiagaraWorldManager::IsComponentLocalPlayerLinked(this); }`.
      - Hàm `FNiagaraWorldManager::IsComponentLocalPlayerLinked(const USceneComponent* InComponent)` (`NiagaraWorldManager.cpp:2652-2683`) kiểm tra `Owner` hoặc `Instigator` có phải là `APawn` đang được locally viewed (`OwnerPawn->IsLocallyViewed()`), hoặc đệ quy duyệt cây liên kết (`InComponent->GetAttachParent()`).
      - Do đó, **không thể suy ra phân loại Local Player Effect chỉ thuần túy từ việc ai là người kích hoạt (Người chơi vs Boss vs Môi trường)** mà phải đối chiếu cách truyền cờ `bIsPlayerEffect` tại API hoặc cấu trúc Scene Component hierarchy gắn kết với Pawn cục bộ. Nếu hiệu ứng cảnh báo Boss không gắn với local player pawn và không set flag, nó mang giá trị `false`. Khi đó, điều kiện `if (NiagaraSystem->AllowCullingForLocalPlayers() || bIsPlayerEffect == false)` sẽ thỏa mãn và engine vẫn culling bình thường nếu vượt cự ly!
    * *Giải pháp kiến trúc đúng đắn:* Không khuyến nghị đặt "vô hạn instance" hay ỷ lại vào cờ local player, mà cần áp dụng **chính sách phân tầng Primary Cue / Lightweight Fallback**: Khi hệ thống tiệm cận trần budget, thay vì cull ngắt hoàn toàn khiến người chơi mất cảnh báo đòn đánh nguy hiểm, hệ thống gameplay spawn một fallback cue cực nhẹ (ví dụ Decal phẳng chiếu đất không hạt, mesh unlit đơn giản, hoặc audio cue) để vừa bảo toàn thông tin gameplay then chốt vừa giữ vững frame pacing.
  * **Lựa chọn phản ứng theo vòng đời và gameplay:**
    * Không cứng nhắc áp đặt quy tắc tuyệt đối "Burst chỉ được dùng terminal, Loop bắt buộc Resume". Lựa chọn `CullReaction` phụ thuộc vào **vòng đời mong muốn (Lifecycle Profile) và khả năng tự phục hồi của logic Gameplay**:
      - *Nhóm One-shot Burst ngắn hạn:* Thường cấu hình các phản ứng kết thúc (`Deactivate` hoặc `DeactivateImmediate`) vì sau khi bị cull, effect thường không cần sống lại giữa chừng. Tuy nhiên, nếu gameplay spawner có cơ chế kiểm soát riêng hoặc burst effect kéo dài nhiều giây muốn culling tạm thời khi quay góc nhìn rồi thức dậy tiếp tục, việc chọn `DeactivateResume` vẫn hợp lệ theo thiết kế gameplay.
      - *Nhóm Ambient Loop:* Thường chọn các chế độ phục hồi (`DeactivateResume`, `DeactivateImmediateResume`, hoặc `PauseResume`) để tự động thức tỉnh khi camera quay lại. Tuy nhiên, nếu hệ thống gameplay hoặc world streaming tự quản lý việc spawn/destroy effect theo vùng (zone-based spawning) mà không cần Scalability Manager giữ tracking, việc dùng `Deactivate` cũng là một lựa chọn hợp lý để giảm tải bộ nhớ quản lý của Manager.

#### 2. Phân Biệt Rõ Rệt 4 Khái Niệm Vòng Đời: Culling vs Deactivate vs Completion vs Component Pooling

```mermaid
stateDiagram-v2
    [*] --> Spawning: SpawnSystemAtLocation / Play
    Spawning --> PreCulled: Fails Distance/Frustum Pre-Cull (ShouldPreCull == true)
    PreCulled --> [*]: Return nullptr (No Component Created, No Simulation Buffer Allocated)
    
    Spawning --> ActiveSimulating: Passes Pre-Cull -> CreateNiagaraSystem
    ActiveSimulating --> CulledMidLife: Exceeds MaxInstances / Distance (ApplyScalabilityState)
    
    state CulledMidLife {
        DeactivateReaction --> NaturalDeath: Particles Finish Lifetime (bKilled=true)
        DeactivateImmediateReaction --> InstantKill: Particles Killed Instantly (bKilled=true)
        AsleepReaction --> Dormant: Intentional Dormancy Tracking (bKilled=false)
    }
    
    ActiveSimulating --> NaturalDeath: Emitters Finish Execution
    NaturalDeath --> Complete: ExecutionState == Complete
    InstantKill --> Complete
    
    Complete --> ComponentPool: ReleaseToPool (If ENCPoolMethod Allows)
    Dormant --> ActiveSimulating: Passes Cull Check Again (ActivateInternal)
    ComponentPool --> [*]
```

- **Culling:** Là **quyết định logic** của hệ thống Scalability (`FNiagaraScalabilityManager` / `FNiagaraWorldManager`) dựa trên các điều kiện ngoại cảnh (khoảng cách camera, góc nhìn frustum, tổng instance, tải ngân sách phần cứng). Phân biệt hai thời điểm:
  1. *Pre-Cull trước khi tạo Component (`SpawnSystemAtLocationWithParams`):* Nếu `ShouldPreCull` trả về `true`, `CreateNiagaraSystem` không được gọi, hàm trả về `nullptr`. Hoàn toàn không tạo Component và không cấp phát buffer mô phỏng GPU.
  2. *Post-Activation Cull (`ApplyScalabilityState`):* Xảy ra trên Component đã tồn tại, ra lệnh cho Component phản ứng theo chính sách `CullReaction`.
- **Deactivate (`Component->DeactivateInternal(false)`):** Là lệnh **dừng cấp phát / ngừng sinh hạt mới (`SpawnRate = 0`)**. Các hạt đã sinh ra vẫn tiếp tục chuyển động và hiển thị cho tới khi hết tuổi thọ tự nhiên (`Age >= Lifetime`). Hiệu ứng suy tàn mềm mại, không gây giật cục thị giác.
- **Deactivate Immediate (`Component->DeactivateImmediateInternal`):** Là lệnh **tiêu diệt toàn bộ hạt đang sống ngay lập tức trong frame hiện tại**, xóa sổ toàn bộ dữ liệu hạt trong buffer, đưa trạng thái Emitter về ngừng hoạt động.
- **Completion (`Component->IsComplete()`):** Căn cứ `NiagaraComponent.cpp:1640-1643`, `bool UNiagaraComponent::IsComplete() const { return SystemInstanceController ? SystemInstanceController->IsComplete() : true; }`. Nếu `SystemInstanceController == nullptr`, hàm trả về `true`. Căn cứ `NiagaraSystemInstance.h:266`, `inline bool IsComplete() const { return ActualExecutionState == ENiagaraExecutionState::Complete || ActualExecutionState == ENiagaraExecutionState::Disabled; }`. Như vậy, Completion phụ thuộc vào trạng thái `ActualExecutionState` (`Complete` hoặc `Disabled`), **không đồng nhất với `NumParticles == 0`**. Một Emitter có thể tạm thời có `NumParticles == 0` (đang delay, loop interval, hoặc chờ dữ liệu Data Channel) nhưng chưa Complete, và ngược lại một Component chỉ Complete khi toàn bộ Emitters đều hoàn tất phiên chạy theo Execution State.
- **Component Pooling (`UNiagaraComponentPool`):** Quản lý phương thức hoàn trả thông qua enum class `ENCPoolMethod` (`NiagaraComponentPoolMethodEnum.h`):
  * `ENCPoolMethod::None`: Component được khởi tạo mới độc lập từ bộ nhớ, hoàn toàn không lấy từ pool.
  * `ENCPoolMethod::AutoRelease`: Component được cấp phát từ pool và sẽ tự động hoàn trả về pool khi hoàn thành (hoặc sau tick spawn với hiệu ứng one-shot fire-and-forget). Người dùng không nên can thiệp vào component sau tick sinh vì không an toàn.
  * `ENCPoolMethod::ManualRelease`: Component được cấp phát từ pool nhưng **người dùng nắm quyền sở hữu và bắt buộc phải gọi `ReleaseToPool()` thủ công khi kết thúc, nếu không component sẽ bị rò rỉ (leak)**. Việc chỉ bật pooling không đảm bảo component tự động được thu hồi nếu dùng chế độ này!
  * `ENCPoolMethod::ManualRelease_OnComplete`: Chế độ cho phép gọi release thủ công nhưng component sẽ chờ cho tới khi chuyển sang trạng thái Complete mới thực sự quay trở lại pool.
  * `ENCPoolMethod::FreeInPool`: Trạng thái nội bộ đánh dấu component đang rảnh rỗi nằm trong pool sẵn sàng tái sử dụng.

#### 3. Bẫy Thường Gặp (Gotchas) & Lưu Ý Thực Chiến
- **Bẫy Loop Effect bị Cull giật hình (Asleep / DeactivateResume Artifact):** Khi người chơi quay camera đi, effect loop bị đưa vào trạng thái Asleep (`DeactivateResume`). Khi quay lại, effect được activate lại. Nếu Emitter có module Burst Spawn hoặc không có cơ chế Warmup phù hợp, effect sẽ nổ bùm một lượng hạt lớn bất thường hoặc bắt đầu sinh lại từ con số 0 (ví dụ một ngọn thác nước tự nhiên mọc lại từ đỉnh sau khi quay camera lại), gây phá vỡ tính liên tục của thế giới game.
- **Bẫy One-shot gán Resume:** Nếu đặt `CullReaction = DeactivateResume` cho vụ nổ hay vết đạn, khi bị culling, Component vẫn được lưu trong danh sách `ManagedComponents` của Scalability Manager để chờ cơ hội "thức dậy". Đối với hiệu ứng one-shot hữu hạn, đây là sự lãng phí tài nguyên tracking không cần thiết của Manager. (Lưu ý: Đối với hiệu ứng Loop, đây là hành vi dormancy có chủ đích, không phải memory leak).
- **Bẫy Fixed Bounds lệch tâm:** Nếu bật `bCullByViewFrustum` hoặc `bAllowPreCullingByViewFrustum` mà hộp bao `Fixed Bounds` được thiết lập quá nhỏ so với quỹ đạo bay thực tế của hạt, khi effect nằm ở rìa màn hình, engine sẽ tưởng rằng nó đã ra ngoài Frustum và lập tức cull mất hạt, gây hiện tượng hiệu ứng biến mất đột ngột ngay trước mắt người chơi.
- **Cảnh Báo Về Chi Phí Hiệu Năng (Performance Caveat):** Tuyệt đối không phỏng đoán rằng "Cứ bật Effect Type là game sẽ chạy nhanh hơn". Việc bật `UpdateFrequency = Continuous` trên hàng trăm effect instances kết hợp với sắp xếp `UNiagaraSignificanceHandlerDistance` hay `Age` sẽ tiêu tốn CPU GameThread để tính toán và sort mảng instances mỗi frame. Chi phí GameThread này đôi khi còn nặng hơn cả việc để GPU mô phỏng tự nhiên! Do đó, Technical Artist phải luôn profiling thực nghiệm (Unreal Insights / CSV Profiler) để cân bằng tần suất cập nhật.

---

### 2.5. Kế Hoạch Smoke Test Runtime Đề Xuất (Phân loại: `[Proposed Smoke Test - Unexecuted]`)

> *Ghi chú tuân thủ kỷ luật nghiên cứu:* Do nguyên tắc kiểm toán nghiêm ngặt cấm can thiệp đột biến (mutation) lên project và không chạy PIE trong phiên nghiên cứu phân tích tĩnh, các bài test dưới đây được đề xuất làm quy trình chuẩn để đội ngũ Tech Art / QA triển khai xác thực trong môi trường runtime:

#### Test Case 1: Kiểm Chứng Tỉ Lệ Sinh Hạt (Spawn Count Scale Verification)
- **Mục tiêu:** Xác nhận `NS_Explosion` khi gán `NET_Gameplay_Burst` điều chỉnh số lượng hạt theo hệ số cấu hình `spawnCountScale` (Low=0.30, Medium=0.60, High=0.80, Epic=1.00).
- **Cách thức thực hiện:**
  1. Mở console lệnh trong game hoặc Standalone PIE.
  2. Thiết lập chất lượng qua CVar: `sg.EffectsQuality 0` (Low), `sg.EffectsQuality 1` (Medium), `sg.EffectsQuality 2` (High), `sg.EffectsQuality 3` (Epic).
  3. Kích hoạt chẩn đoán qua: `stat Niagara` (hiển thị Total Particles, Active Systems) hoặc `fx.Niagara.Debug.Hud Enabled=1 OverviewEnabled=1` (không dùng `UNiagaraComponent::GetNumActiveParticles()` vì API này không tồn tại trong source Niagara UE 5.8.3; các số liệu hạt CPU/GPU cần được quan sát qua Debug HUD hoặc Niagara Profiler telemetry).
  4. Spawn `NS_Explosion` tại tọa độ cố định.
  5. Đọc tổng số lượng hạt sinh ra tại thời điểm đỉnh điểm của vụ nổ.
- **Tiêu chí PASS:** Số lượng hạt đo được tại Low và Medium thể hiện rõ sự suy giảm tỉ lệ thuận với hệ số cấu hình (`SpawnCountScale`) so với mức Epic (sau khi đã kiểm tra và trừ hao các emitter có logic clamp hoặc ghi đè `bOverrideSpawnCountScale`).

#### Test Case 2: Kiểm Chứng Khoảng Cách Culling Tại Điểm Sinh (Distance Pre-Cull Verification)
- **Mục tiêu:** Xác nhận cơ chế Pre-Culling trong `SpawnSystemAtLocationWithParams` từ chối khởi tạo Component khi tọa độ sinh vượt quá `maxDistance`.
- **Cách thức thực hiện:**
  1. Đặt `sg.EffectsQuality 0` (Mức Low, `maxDistance = 15000 cm = 150 m`).
  2. Đặt camera người chơi tại gốc tọa độ `(0, 0, 0)`.
  3. Gọi `UNiagaraFunctionLibrary::SpawnSystemAtLocation` sinh `NS_Explosion` tại tọa độ `(16000, 0, 0)` (Cách 160m, ngoài tầm) với `bPreCullCheck = true`.
  4. Kiểm tra con trỏ trả về `UNiagaraComponent* PSC`.
  5. Gọi spawn tiếp một instance tại tọa độ `(14000, 0, 0)` (Cách 140m, trong tầm).
- **Tiêu chí PASS:** 
  - Tại cự ly 160m (ngoài tầm): Hàm spawn trả về `PSC == nullptr`. Hoàn toàn không tạo Component, không có buffer GPU nào được cấp phát, và không yêu cầu delegate `OnSystemFinished` ở frame 0 vì Component không tồn tại.
  - Tại cự ly 140m (trong tầm): Hàm spawn trả về `PSC != nullptr`, Component khởi tạo thành công, sinh hạt và mô phỏng bình thường.

#### Test Case 3: Đo Đạc Chi Phí CPU GameThread Giữa Các Tần Suất Cập Nhật
- **Mục tiêu:** Đo lường chi phí chu kỳ GameThread của `FNiagaraScalabilityManager::Update` khi dùng `SpawnOnly` so với `Continuous`.
- **Cách thức thực hiện:**
  1. Tạo test map spawn đồng thời 300 instance vụ nổ ngắn hạn.
  2. Sử dụng Unreal Insights kích hoạt kênh `NiagaraChannel` và xem stat `STAT_UpdateScalabilityManagers`.
  3. So sánh thời gian chiếm dụng GameThread của hàm `FNiagaraScalabilityManager::Update` giữa trường hợp Effect Type đặt `SpawnOnly` so với trường hợp bị ép chạy `Continuous`.
- **Tiêu chí PASS:** Nhóm `SpawnOnly` bỏ qua toàn bộ việc đánh giá scalability định kỳ sau frame spawn (do nhánh `if (UpdateFrequency == SpawnOnly) return;` trong `NiagaraScalabilityManager.cpp:609-612`), giúp triệt tiêu chi phí duyệt mảng của Scalability Manager so với chi phí đánh giá liên tục mỗi frame của nhóm `Continuous`.

---

## 3. Kiến Trúc Hạt Phi Trạng Thái Trong UE 5.8 (`Niagara Stateless Emitter`)

Kiến trúc **Stateless Emitter** (`UNiagaraStatelessEmitter`) là một bước đột phá trong hệ thống Niagara của UE 5.8, được thiết kế để loại bỏ chi phí lưu trữ trạng thái frame-by-frame và bộ đệm Ping-Pong truyền thống cho các hiệu ứng có thể mô hình hóa giải tích.

### 3.1. Sơ Đồ Kiến Trúc: Tuyến Thực Thi Thực Tế vs Năng Lực Toàn Phần Của Engine

Cần phân biệt rõ rệt giữa **Tuyến chạy THỰC TẾ của sample `Decal_Light_Flash_0`** (chạy CPU Sim trong pha Concurrent Tick do Light Renderer) với **Năng lực GPU Compute Manager của Engine** (dành cho các emitter chạy thuần GPU):

```mermaid
graph TD
    subgraph AssetData["1. Asset Data & Template (Editor / CDO)"]
        SE["UNiagaraStatelessEmitter (Decal_Light_Flash_0)"]
        TMP["UNiagaraStatelessEmitterDefault (Template 25 Modules)"]
        MODS_EN["6 Enabled Modules (Initialize, Solve, Decal, DynMat, Light, ScaleSize)"]
        MODS_DIS["19 Disabled Modules (AddVelocity, CurlNoise, Gravity, Drag...)"]
        RENDS["3 Renderers: Decal, Light, Sprite"]
        SPAWN["SpawnInfos: Burst 1 hạt tại t=0"]
        BOUNDS["FixedBounds: FBox (-100, 100)"]
        CFG_FM["AllowedFeatureMask: 3 (ExecuteGPU | ExecuteCPU)"]
        
        SE --> TMP
        SE --> MODS_EN
        SE --> MODS_DIS
        SE --> RENDS
        SE --> SPAWN
        SE --> BOUNDS
        SE --> CFG_FM
    end

    subgraph BuildTime["2. Build & Target Determination (NiagaraStatelessEmitter.cpp)"]
        SED["FNiagaraStatelessEmitterData"]
        FM_CALC["FeatureMask Intersection:<br/>Globals ∩ AllowedFM ∩ EnabledModules \ (!Shader?GPU:0)"]
        COMP_TGT{"ComputeSimTarget()<br/>(NiagaraStatelessEmitter.cpp:587-598)"}
        CHK_LIGHT["LightRenderer->IsSimTargetSupported(GPU) == false<br/>(NiagaraLightRendererProperties.h:37)"]
        
        SE -->|BuildCompiledDataSet| SED
        SED --> FM_CALC
        FM_CALC --> COMP_TGT
        COMP_TGT --> CHK_LIGHT
        CHK_LIGHT -->|Tồn tại Renderer không hỗ trợ GPU| TARGET_CPU["SimTarget = ENiagaraSimTarget::CPUSim<br/>(ĐƯỜNG CHẠY THỰC TẾ CỦA SAMPLE)"]
        COMP_TGT -->|Tất cả Renderer hỗ trợ GPU| TARGET_GPU["SimTarget = ENiagaraSimTarget::GPUComputeSim<br/>(NĂNG LỰC ENGINE CHO GPU EMITTERS)"]
    end

    subgraph SampleCPURuntime["3. Đường Chạy Thực Tế Của Sample (CPU Sim trong pha Concurrent Tick)"]
        INST_CPU["Tick_Concurrent -> Emitter::Tick<br/>(TaskGraph Worker Task hoặc Inline GameThread)"]
        BEG_SIM["ParticleDataSet->BeginSimulate()<br/>(NiagaraStatelessEmitterInstance.cpp:593)"]
        SIM_CTX["FParticleSimulationContext::Simulate(Age, SpawnInfos)<br/>(NiagaraStatelessEmitterInstance.cpp:595-596)"]
        END_SIM["ParticleDataSet->EndSimulate()<br/>(NiagaraStatelessEmitterInstance.cpp:598)"]
        DSET_BUF["FNiagaraDataBuffer (CPU Particle Data)"]
        
        TARGET_CPU --> INST_CPU
        INST_CPU --> BEG_SIM
        BEG_SIM --> SIM_CTX
        SIM_CTX --> END_SIM
        END_SIM --> DSET_BUF
    end

    subgraph EngineGPURuntime["4. Năng Lực Engine: GPU Compute Manager (RenderThread / GDME)"]
        INST_RT["FEmitterInstance_RT (RenderThread Data)"]
        CM["FNiagaraStatelessComputeManager::GetDataBuffer"]
        EVAL_PATH{"DetermineComputeExecutionPath()"}
        CACHE["FStatelessDataCache (Reuse FreeData)"]
        DISPATCH["FComputeShaderUtils::Dispatch (UAV Overlap)"]
        GPU_BUF["FNiagaraDataBuffer (GPU Buffers)"]
        
        TARGET_GPU --> INST_RT
        INST_RT --> CM
        CM --> EVAL_PATH
        EVAL_PATH -->|bAllowGPUExec| DISPATCH
        CACHE <--> GPU_BUF
        DISPATCH --> GPU_BUF
    end

    subgraph RenderPass["5. Chuyển Giao Dữ Liệu Cho Renderers"]
        R_DECAL["NiagaraDecalRenderer (Lý thuyết Fade Curve 10s: 0.25s ramp, 7.75s hold, 2.0s decay)"]
        R_LIGHT["NiagaraLightRenderer (System.LightColor, Radius 1000)"]
        R_SPRITE["NiagaraSpriteRenderer (Flash Quad Sprite 1000x1000)"]
        
        DSET_BUF -->|Sample Data Flow| R_DECAL
        DSET_BUF -->|Sample Data Flow| R_LIGHT
        DSET_BUF -->|Sample Data Flow| R_SPRITE
        GPU_BUF -.->|GPU Emitter Flow| R_SPRITE
    end
```

---

### 3.2. Bóc Tách Kiến Trúc Cốt Lõi

#### Bước 1: Dữ Liệu Asset & Module Container (`UNiagaraStatelessEmitter`)
- Lớp `UNiagaraStatelessEmitter` kế thừa trực tiếp từ `UNiagaraEmitterBase` (`NiagaraStatelessEmitter.h:32`).
- Thay vì xây dựng Script Graph với các nút và dây dẫn như Stateful Emitter, Stateless Emitter sử dụng mô hình danh sách module trực tiếp:
  * `Modules`: Mảng `TArray<TObjectPtr<UNiagaraStatelessModule>> Modules` (`NiagaraStatelessEmitter.h:220`).
  * `RendererProperties`: Mảng `TArray<TObjectPtr<UNiagaraRendererProperties>>` (`NiagaraStatelessEmitter.h:223`).
  * `SpawnInfos`: Mảng `TArray<FNiagaraStatelessSpawnInfo>` xác định số lượng hạt và phân bổ theo thời gian (Burst hoặc Rate).
  * `AllowedFeatureMask`: Mặt nạ cấu hình ban đầu `ENiagaraStatelessFeatureMask` (`NiagaraStatelessCommon.h:10-20`): `ExecuteGPU = 1 << 0`, `ExecuteCPU = 1 << 1`, `All = ExecuteGPU | ExecuteCPU`.

#### Bước 2: Build Time, Phép Giao FeatureMask & Xác Định SimTarget
Căn cứ mã nguồn C++ tại `NiagaraStatelessEmitter.cpp:427-452`:
1. **Phép giao FeatureMask (Feature Mask Intersection):**
   ```cpp
   StatelessEmitterData->FeatureMask = FNiagaraStatelessGlobals::Get().FeatureMask;
   StatelessEmitterData->FeatureMask &= ENiagaraStatelessFeatureMask(AllowedFeatureMask);

   for (const UNiagaraStatelessModule* Module : Modules)
   {
       if (Module->IsModuleEnabled())
       {
           StatelessEmitterData->FeatureMask &= Module->GetFeatureMask();
       }
   }

   if (!StatelessEmitterData->GetShader().IsValid())
   {
       StatelessEmitterData->FeatureMask &= ~ENiagaraStatelessFeatureMask::ExecuteGPU;
   }

   if (StatelessEmitterData->FeatureMask == ENiagaraStatelessFeatureMask::None)
   {
       StatelessEmitterData->bCanEverExecute = false;
       UE_LOGF(LogNiagara, Log, "Stateless Emitter (%ls) can not execute on any available path and will be disabled.", *GetFullName());
   }
   ```
   *Nhận định quan trọng:* `AllowedFeatureMask = 3` trong asset chỉ là mask cấu hình ban đầu. Runtime Feature Mask thực tế là **kết quả phép giao giữa Globals, AllowedFeatureMask, FeatureMask của tất cả Enabled Modules, và bị loại bỏ ExecuteGPU nếu shader compute không hợp lệ**. Nếu phép giao bằng `None`, emitter bị vô hiệu hóa (`bCanEverExecute = false`) và log warning; engine không tự suy ra crash.

2. **Xác định Simulation Target (`ComputeSimTarget`):**
   Căn cứ `NiagaraStatelessEmitter.cpp:587-598`:
   ```cpp
   ENiagaraSimTarget UNiagaraStatelessEmitter::ComputeSimTarget() const
   {
       for (UNiagaraRendererProperties* Renderer : RendererProperties)
       {
           if (Renderer && Renderer->GetIsEnabled())
           {
               if (Renderer->IsSimTargetSupported(ENiagaraSimTarget::GPUComputeSim) == false)
               {
                   return ENiagaraSimTarget::CPUSim;
               }
           }
       }
       return ENiagaraSimTarget::GPUComputeSim;
   }
   ```
   Căn cứ `NiagaraLightRendererProperties.h:37`:
   ```cpp
   virtual bool IsSimTargetSupported(ENiagaraSimTarget InSimTarget) const override 
   { 
       return InSimTarget == ENiagaraSimTarget::CPUSim || SourceMode == ENiagaraRendererSourceDataMode::Emitter; 
   };
   ```
   Do `NiagaraLightRendererProperties` có `SourceMode == Particles` (mặc định), hàm `IsSimTargetSupported(GPUComputeSim)` trả về `false`. Do đó, **`ComputeSimTarget()` ép `SimTarget` của emitter về `ENiagaraSimTarget::CPUSim`**. Điều này được xác nhận 100% trong file raw `NS_Explosion_SystemInspection.json` (L1216-1219): `ParticleDataSetCompiledData.SimTarget.name == "CPUSim"`.

#### Bước 3: Tuyến Thực Thi Thực Tế Của Sample Trên CPU Sim (Pha Concurrent Tick)
Căn cứ mã nguồn C++ tại `NiagaraSystemInstance.cpp:2659, 2714-2720`, `NiagaraSystemSimulation.cpp:380-410, 997-1023` và `NiagaraStatelessEmitterInstance.cpp:583-598`:
1. **Pha điều phối Concurrent Tick (`Tick_Concurrent`):**
   - Trong quá trình tick của System (`FNiagaraSystemSimulation::Tick`), nếu `Context.IsRunningAsync()` và `!bExecuteInstanceTickImmediate`, engine dispatch tác vụ `FNiagaraSystemInstanceTickConcurrentTask` lên worker thread của TaskGraph (`NiagaraSystemSimulation.cpp:380-410`).
   - Nếu `bExecuteInstanceTickImmediate == true` (hoặc chế độ async tick bị tắt), instance tick sẽ thực thi đồng bộ (inline) ngay trên thread điều phối (thường là GameThread) (`NiagaraSystemSimulation.cpp:1018-1023`).
   - Tại `FNiagaraSystemInstance::Tick_Concurrent` (`NiagaraSystemInstance.cpp:2659, 2714-2720`), engine duyệt qua danh sách emitter và gọi `Emitter->Tick(DeltaSeconds)`.
2. **Mô phỏng giải tích trên CPU:**
   - Khi `SimTarget == CPUSim`, quá trình đánh giá hạt diễn ra trong hàm `Tick` của Emitter Instance:
```cpp
// If CPU simulation execute immediately
if (SimTarget == ENiagaraSimTarget::CPUSim)
{
    if (bNeedsShaderParametersUpdate)
    {
        ShaderParameters.Reset(WeakStatelessEmitter->AllocateShaderParameters(EmitterTransforms, RendererBindings));
        ShaderParameters->Common_RandomSeed = RandomSeed;
        NiagaraStatelessEmitterInstancePrivate::SetShaderParameterTransforms(EmitterTransforms, ShaderParameters.Get());
    }

    FNiagaraDataBuffer& DataBuffer = ParticleDataSet->BeginSimulate();

    FParticleSimulationContext ParticleSimulation(EmitterData.Get(), ShaderParameters.Get(), RendererBindings.GetParameterDataArray());
    ParticleSimulation.Simulate(RandomSeed, Age, DeltaSeconds, SpawnInfos, &DataBuffer);

    ParticleDataSet->EndSimulate();
}
```
   - Context mô phỏng `FParticleSimulationContext` chạy giải tích hàm toán học của 6 enabled modules trên CPU, tính toán trực tiếp vị trí, kích thước sprite, thông số đèn và fade của decal, ghi vào `FNiagaraDataBuffer` của `ParticleDataSet`.
   - Dữ liệu này sau đó được cấp phát trực tiếp cho 3 renderers.
   - **Ranh giới quan trọng:** Tuyến này **hoàn toàn không thông qua `FNiagaraStatelessComputeManager`**, không dispatch GPU Compute Shader, và không sử dụng `FStatelessDataCache`.
   - **Lưu ý kiến trúc về Thread:** Không đồng nhất CPUSim chỉ chạy trên GameThread. Tùy thuộc vào cấu hình scheduling và trạng thái async của System Simulation, pha mô phỏng này có thể chạy trên TaskGraph worker thread hoặc chạy đồng bộ inline trên GameThread. Khi chưa có dữ liệu profiling trace trực tiếp từ session runtime, cần ghi nhận đây là **CPU Simulation trong pha Concurrent Tick**.

#### Bước 4: Năng Lực Engine Cho GPU Target (`FNiagaraStatelessComputeManager`)
Khi một Stateless Emitter chỉ sử dụng các renderer hỗ trợ GPU (như Sprite, Mesh, Ribbon) và `SimTarget == GPUComputeSim`:
1. Dữ liệu thực thi được chuyển giao sang RenderThread thông qua `FEmitterInstance_RT`.
2. Hàm `FNiagaraStatelessComputeManager::GetDataBuffer` điều phối quá trình sinh hạt.
3. `DetermineComputeExecutionPath` (`NiagaraStatelessComputeManager.cpp:57-71`) quyết định đường chạy:
   ```cpp
   EComputeExecutionPath DetermineComputeExecutionPath(const FNiagaraStatelessEmitterData* EmitterData, uint32 ActiveParticlesEstimate, bool bAllowGPUGeneration)
   {
       const bool bAllowGPUExec = EnumHasAnyFlags(EmitterData->FeatureMask, ENiagaraStatelessFeatureMask::ExecuteGPU) && bAllowGPUGeneration;
       const bool bUseCPUExec = EnumHasAnyFlags(EmitterData->FeatureMask, ENiagaraStatelessFeatureMask::ExecuteCPU) && (!bAllowGPUExec || (ActiveParticlesEstimate <= uint32(GParticleCountCPUThreshold)));
       if (bUseCPUExec)
       {
           return EComputeExecutionPath::CPU;
       }
       if (bAllowGPUExec)
       {
           check(EmitterData->GetShader().IsValid());
           return EComputeExecutionPath::GPU;
       }
       return EComputeExecutionPath::None;
   }
   ```
   *Rào chắn Deferred Generation:* Biến `bAllowGPUGeneration = bAllowDeferredGeneration` (`NiagaraStatelessComputeManager.cpp:257-260`). Trong các pha ngoài `PreInitViews`/`PreRender` (như GDME của Shadow Pass), engine bắt buộc fallback sang CPU nếu cờ `ExecuteCPU` được bật. Nếu cả CPU và GPU đều không khả dụng, engine trả về `EComputeExecutionPath::None` và con trỏ `nullptr`, emitter không vẽ trong frame đó.
4. Quản lý Cache: `FStatelessDataCache` xoay vòng và tái sử dụng các buffer từ danh sách `FreeData` khớp với `DataSetLayoutHash` khi CVar `fx.NiagaraStateless.ComputeManager.UseCache = 1`.
5. Dispatch: `FComputeShaderUtils::Dispatch` thực thi compute shader giải tích trên GPU.

---

### 3.3. Case Study Thực Tế: Emitter `Decal_Light_Flash` Trong Asset `NS_Explosion`

Từ bản trích xuất `Evidence/Raw/NS_Explosion_SystemInspection.json` (L382-L820, L1216-1219, L1394-2500, L3418-3542):

```mermaid
graph LR
    subgraph EmitterConfig["Decal_Light_Flash_0 (Stateless CPUSim)"]
        M["Mode: Stateless"]
        SimTgt["SimTarget: CPUSim (Do LightRenderer)"]
        FB["FixedBounds: (-100, 100)"]
        FM["AllowedFeatureMask: 3 (ExecuteAll)"]
        SP["Burst: 1 hạt tại t=0, Duration=7.0s"]
    end

    subgraph ModuleStatus["25 Modules: 6 Enabled vs 19 Disabled"]
        EN["ĐANG BẬT (6 Modules):<br/>• Initialize Particle<br/>• Solve Forces And Velocity<br/>• Decal Attributes<br/>• Dynamic Material Parameters<br/>• Light Attributes<br/>• Scale Sprite Size"]
        DIS["ĐANG TẮT (19 Modules):<br/>• Add Velocity, Curl Noise, Gravity, Drag<br/>• Shape Location, Acceleration Force<br/>• Initial Mesh Orientation, Camera Offset<br/>• Mesh Index, Rotation Rate, Scale Color..."]
    end

    subgraph MultiRenderers["3 Renderers Cùng Nhận Dữ Liệu"]
        R1["NiagaraDecalRenderer: Vết cháy mặt đất"]
        R2["NiagaraLightRenderer: Chớp sáng dynamic light"]
        R3["NiagaraSpriteRenderer: Quầng sáng flash ban đầu"]
    end

    EmitterConfig --> ModuleStatus
    ModuleStatus --> MultiRenderers
```

#### 1. Phân Tích Hiện Trạng 25 Modules (Enabled vs Disabled)
- Trong template `NiagaraStatelessEmitterDefault`, danh sách `Modules` serialized chứa 25 modules, nhưng **chỉ có ĐÚNG 6 module `enabled: true`**:
  1. `Initialize Particle` (`NiagaraStatelessModule_InitializeParticle`): Khởi tạo tuổi thọ (Lifetime = 10.0s), màu ánh sáng (System.LightColor), kích thước sprite ban đầu (1000x1000).
  2. `Solve Forces And Velocity` (`NiagaraStatelessModule_SolveVelocitiesAndForces`): Module giải tích tích phân vị trí từ vận tốc.
  3. `Decal Attributes` (`NiagaraStatelessModule_DecalAttributes`): Điều khiển hướng chiếu decal, kích thước decal và đường cong `Fade`.
  4. `Dynamic Material Parameters` (`NiagaraStatelessModule_DynamicMaterialParameters`): Truyền tham số động vào vật liệu decal/sprite.
  5. `Light Attributes` (`NiagaraStatelessModule_LightAttributes`): Điều khiển bán kính đèn (Radius=1000), màu đèn và độ suy giảm.
  6. `Scale Sprite Size` (`NiagaraStatelessModule_ScaleSpriteSize`): Điều khiển tỷ lệ kích thước quầng flash sprite theo thời gian.
- **19 module còn lại đều mang giá trị `enabled: false`:**
  * `Add Velocity`, `Acceleration Force`, `Gravity Force`, `Drag`, `Curl Noise Force`: Hoàn toàn tắt.
  * `Shape Location`, `Initial Mesh Orientation`, `Camera Offset`, `Apply Owner Scale To Attributes`: Hoàn toàn tắt.
  * `Mesh Index`, `Mesh Rotation Rate`, `Scale Mesh Size`, `Scale Mesh Size By Speed`: Hoàn toàn tắt.
  * `Scale Color`, `Scale Ribbon Width`, `Scale Sprite Size By Speed`, `Sprite Facing And Alignment`, `Sprite Rotation Rate`, `Sub UV Animation`: Hoàn toàn tắt.
- **Kết luận kiến trúc:** Emitter này **hoàn toàn không áp dụng Curl Noise, Gravity, Drag hay Add Velocity**. Hạt không có chuyển động hay lực tác động nào; nó đứng yên tại gốc tọa độ sinh, chỉ giải tích sự biến thiên của độ mờ decal, quầng sáng sprite và nguồn sáng dynamic light.

#### 2. Phân Định Rạch Ròi 3 Tầng Timing Độc Lập
Dữ liệu raw chỉ ra 3 thông số thời gian khác biệt hoàn toàn:
1. **Emitter Loop Duration = 7.0s (`LoopBehavior = Once`):** Căn cứ `NS_Explosion_SystemInspection.json:444-469`, chu kỳ vòng lặp của Emitter State được cấu hình là 7 giây.
2. **Particle Lifetime = 10.0s:** Căn cứ `NS_Explosion_SystemInspection.json:1410-1435`, module `Initialize Particle` cấu hình `LifetimeDistribution` với `Min = 10.0, Max = 10.0`. Như vậy hạt có tuổi thọ giải tích kéo dài 10 giây.
3. **Đường cong Decal Fade lý thuyết (Decal Attributes.Fade Curve):** Căn cứ `NS_Explosion_SystemInspection.json:3418-3542`, curve chuẩn hóa trên miền tuổi thọ hạt [0, 1] (tương ứng miền thời gian cấu hình 0.0s đến 10.0s) có 4 mốc (keys):
   * Key 0: `time = 0.0, value = 0.0`: Bắt đầu ở độ trong suốt 0.
   * Key 1: `time = 0.025, value = 1.0`: Đạt độ đậm cực đại trong $0.025 \times 10\text{s} = 0.25\text{ giây}$ (ramp-up rất nhanh tạo cảm giác nổ tức thì).
   * Key 2: `time = 0.80, value = 1.0`: Giữ nguyên vết cháy đen kịt (value=1.0) từ $0.25\text{s}$ đến $0.80 \times 10\text{s} = 8.0\text{ giây}$ (hold trong 7.75 giây).
   * Key 3: `time = 1.0, value = 0.0`: Mờ dần từ $8.0\text{s}$ về $0.0$ tại thời điểm $10.0\text{ giây}$ (decay trong 2.0 giây).
- **Ranh giới then chốt:** Đây là **kết quả phân tích cấu hình lý thuyết** ($t \times \text{Lifetime}$), hoàn toàn chưa có kiểm chứng trực quan tại runtime (`visually_reviewed = 0`). Tuyệt đối không kết luận decal sống hay fade đúng 7 giây chỉ từ `LoopDuration = 7.0s`. Ba giá trị này thuộc 3 tầng điều khiển độc lập: Chu kỳ lặp Emitter (7s) $\neq$ Tuổi thọ hạt (10s) $\neq$ Đường cong fade lý thuyết (ramp 0.25s, hold 7.75s, decay 2.0s).

#### 3. Mô Hình Phối Hợp Đa Renderer (Multi-Renderer Co-location)
- Emitter này sinh đúng **1 hạt duy nhất** nhưng hạt này đồng thời cấp dữ liệu cho **3 Renderers khác nhau**:
  * `NiagaraDecalRenderer`: Chiếu vết nổ cháy xém đen lên mặt sàn.
  * `NiagaraLightRenderer`: Tạo nguồn sáng chớp nổ dynamic light soi sáng môi trường xung quanh.
  * `NiagaraSpriteRenderer`: Tạo quầng sáng flash chói mắt hình cầu tại tâm vụ nổ.
- Thay vì tạo 3 Emitter riêng biệt gây phân tán quản lý vòng đời Component/Emitter, cấu trúc Stateless gộp cả 3 hiệu ứng phụ trợ vào **đúng 1 Emitter instance duy nhất**.

---

### 3.4. Phân Loại Năng Lực & Giới Hạn Chuyển Đổi Từ Stateful Emitter

| Nhóm Tính Năng | Trạng Thái Hỗ Trợ Trong Stateless (UE 5.8) | Cơ Chế Thực Hiện / Giới Hạn Kỹ Thuật |
| :--- | :--- | :--- |
| **Renderers Hỗ Trợ** | **Sprite, Ribbon, Mesh, Light, Decal** | Đọc dữ liệu trực tiếp từ `FNiagaraDataBuffer` được sinh ra. *Lưu ý:* `LightRenderer` với `SourceMode == Particles` không hỗ trợ `GPUComputeSim` (`NiagaraLightRendererProperties.h:37`), khiến emitter bắt buộc chạy đường `CPUSim`. Volume và Component Renderer không được hỗ trợ. |
| **Spawn Hỗ Trợ** | **Burst Spawn & Rate Spawn** | Đánh giá qua `FNiagaraStatelessSpawnInfo`. Không hỗ trợ spawn kích hoạt bởi Event hoặc Data Channel. |
| **Lực & Chuyển Động** | **Hàm toán học giải tích có dạng đóng (Closed-form math)** | Hỗ trợ: `AddVelocity`, `AccelerationForce`, `GravityForce`, `Drag` (giải tích hàm mũ), `CurlNoiseForce` (dạng tĩnh hoặc panning theo thời gian). *Trong sample `Decal_Light_Flash_0`, tất cả các module lực này đều bị TẮT.* |
| **Va Chạm (Collision)** | **KHÔNG HỖ TRỢ** | Va chạm nảy đất yêu cầu tích phân số học bước nhảy và lưu trữ vận tốc phản xạ qua các frame, hoàn toàn không tương thích với mô hình phi trạng thái. |
| **Tương Tác Giữa Các Hạt** | **KHÔNG HỖ TRỢ** | Không hỗ trợ Particle Neighbor Grid, Particle Reads lẫn nhau, hoặc sắp xếp phụ thuộc lịch sử (Sorting giữa các frame). |
| **Data Channels & Events** | **KHÔNG HỖ TRỢ** | Không thể đọc/ghi dữ liệu động từ Niagara Data Channels hoặc lắng nghe Spawn Events trong vòng đời hạt. |
| **Simulation Stages & Iterations** | **KHÔNG HỖ TRỢ** | Không hỗ trợ Grid2D, Render Target write-back, hoặc các vòng lặp đa bước (Multi-pass solvers). |
| **Scratch Pad & Custom Graph** | **Bị giới hạn theo Module Template** | Không thể mở Graph kéo node tùy ý; chỉ được cấu hình thông qua các thuộc tính của các lớp `UNiagaraStatelessModule` bản địa đã được engine định nghĩa sẵn. |

---

### 3.5. Bảng Phân Tách 4 Tầng Ranh Giới Cơ Chế (Epistemic Boundaries)

1. **Source-Backed Mechanics (Đã đối chiếu mã nguồn C++):**
   - Light Renderer từ chối GPUComputeSim khi SourceMode là Particles (`NiagaraLightRendererProperties.h:37`).
   - `ComputeSimTarget` ép SimTarget về `CPUSim` khi có renderer không hỗ trợ GPU (`NiagaraStatelessEmitter.cpp:587-598`).
   - Tuyến thực thi CPUSim chạy trong pha Concurrent Tick (`Tick_Concurrent`) qua `FParticleSimulationContext::Simulate` (`NiagaraStatelessEmitterInstance.cpp:583-598`), có thể được dispatch lên TaskGraph worker thread qua `FNiagaraSystemInstanceTickConcurrentTask` hoặc chạy đồng bộ inline trên thread điều phối tùy scheduling mode (`NiagaraSystemInstance.cpp:2659, 2714-2720`, `NiagaraSystemSimulation.cpp:380-410, 997-1023`).
   - Phép giao FeatureMask tại build time giữa Globals, AllowedFeatureMask, Enabled Modules và Shader Validity (`NiagaraStatelessEmitter.cpp:427-448`).
   - Kiến trúc GPU Compute Manager, `DetermineComputeExecutionPath` và `FStatelessDataCache` dành cho GPU-target emitters (`NiagaraStatelessComputeManager.cpp:57-71, 265-317`).
2. **Sample Configuration Evidence (Đối chiếu asset thực tế `NS_Explosion`):**
   - Emitter `Decal_Light_Flash_0` có `SimTarget == CPUSim` (`NS_Explosion_SystemInspection.json:1216-1219`).
   - Template chứa 25 modules nhưng chỉ đúng 6 module `enabled = true` (`NS_Explosion_SystemInspection.json:1394-2500`). Các module CurlNoise, Gravity, Drag, AddVelocity đều mang giá trị `enabled = false`.
   - Ba tầng timing độc lập theo phân tích cấu hình lý thuyết (chưa kiểm chứng trực quan `visually_reviewed = 0`): Emitter Loop Duration = 7.0s, Particle Lifetime = 10.0s, Decal Fade curve cấu hình 4 keys lý thuyết (ramp 0.25s, hold 7.75s, decay 2.0s) (`NS_Explosion_SystemInspection.json:444-469, 1410-1435, 3418-3542`).
3. **Inferred Architectural Mechanics (Suy luận kỹ thuật hợp lý):**
   - Việc tích hợp 3 renderers (Decal, Light, Sprite) vào cùng một Stateless Emitter giúp tập trung hóa việc điều phối, giảm bớt việc phải tạo các emitter/component phụ trợ riêng lẻ.
   - Loại bỏ nhu cầu cấp phát và duy trì 2 buffer Ping-Pong frame-by-frame đối với các hiệu ứng có thể mô hình hóa giải tích.
4. **Unverified Runtime Telemetry (`runtime_verified = 0`):**
   - Chưa có phép đo runtime độc lập phân tách giữa thời gian thực thi tác vụ mô phỏng CPU (`FParticleSimulationContext::Simulate` / worker task duration) và thời gian GameThread điều phối hoặc chờ đợi (`GameThread wait / orchestration duration`) so với VectorVM Stateful Emitter trên cùng một tập dữ liệu.
   - Hiệu quả tiết kiệm băng thông và latency thực tế của GPU Compute Manager trên các dòng GPU phần cứng khác nhau chưa có dữ liệu đo đạc trực tiếp.
   - **Phân định công cụ đo kiểm hiệu năng:** Cần phân biệt rõ rệt ba nhóm công cụ: (1) Đo đạc thời gian thực thi (Timing Profiling): dùng Unreal Insights (`NiagaraChannel`, timer scopes) và CPU/GPU timer queries; (2) Kiểm tra trạng thái tài nguyên (Resource Inspection): dùng RenderDoc để chụp snapshot cấu hình buffer, layout, format, và shader parameters; (3) Đo lường băng thông phần cứng thực tế (Hardware Bandwidth & DRAM Traffic): bắt buộc phải dùng các bộ đếm phần cứng (hardware counters) từ GPU profiler chuyên dụng của nhà sản xuất (NVIDIA Nsight Graphics, AMD Radeon GPU Profiler - RGP). Tuyệt đối không mô tả RenderDoc hay Unreal Insights như những công cụ có thể tự động đo lường lưu lượng DRAM bus traffic.

---

### 3.6. Hướng Dẫn Thực Chiến & Kế Hoạch Smoke Test Đề Xuất Cho Technical Artist

#### 1. Khi Nào Nên Dùng Stateless Emitter?
- **Hiệu ứng một lần tích hợp đa visual cues (Multi-cue one-shots):** Vết nổ kết hợp quầng sáng flash, ánh sáng dynamic light và vết decal cháy trên sàn trong 1 emitter duy nhất như `Decal_Light_Flash`.
- **Hiệu ứng môi trường giải tích (Ambient environmental FX):** Bụi khí lơ lửng, tro tàn bay theo hướng gió, mưa rơi đều, tuyết rơi chậm, các vệt sao băng bay theo quỹ đạo cố định.
- **Tối ưu hóa hiệu ứng số lượng lớn nhưng chuyển động đơn giản:** Các tia lửa điện bắn ra theo hàm parabol có thời gian sống ngắn.

#### 2. Khi Nào Tuyệt Đối KHÔNG Dùng Stateless Emitter?
- Hiệu ứng bắt buộc có **va chạm vật lý nảy đất (bouncing debris)** hoặc phản lực mặt sàn.
- Hiệu ứng mô phỏng chất lưu / khói cuộn phức tạp cần tương tác qua lại giữa các hạt hoặc giải thuật vi phân số học lặp (Grid2D Solvers).
- Hiệu ứng cần trao đổi dữ liệu hai chiều với gameplay thông qua Niagara Data Channels hoặc sinh hạt theo sự kiện va chạm (Event Handlers).

#### 3. Bẫy Thường Gặp (Gotchas)
- **Bẫy Ngộ Nhận Về Đường Chạy Sample:** Đừng lầm tưởng rằng mọi Stateless Emitter đều chạy trên GPU Compute Manager. Nếu gắn `NiagaraLightRenderer` (với SourceMode = Particles), engine sẽ ép emitter chạy đường `CPUSim` trong pha Concurrent Tick (có thể trên TaskGraph worker thread hoặc inline GameThread)! Technical Artist cần kiểm tra kỹ renderer để biết hiệu ứng đang tiêu tốn CPU hay GPU.
- **Bẫy Phụ Thuộc Fallback Trong Shadow Pass:** Trên các Stateless Emitter chạy GPU, GDME trong Shadow Pass được gọi ngoài pha `PreInitViews`/`PreRender`. Nếu emitter bị tắt cờ `ExecuteCPU` trong FeatureMask, engine không thể fallback sang CPU và sẽ trả về `nullptr`, khiến hiệu ứng không vẽ bóng.
- **Bẫy Nhầm Lẫn Giữa Emitter Loop Duration Và Particle Lifetime:** Như minh chứng trong case study, `LoopDuration = 7s` không quyết định thời gian tồn tại trực quan của decal; tuổi thọ hạt thực tế là `10s` và độ mờ decal được điều khiển bởi 4 keys trong đường cong `Fade` của `Decal Attributes`.
- **Bẫy Ngộ Nhận "Stateless Là Không Tốn GPU":** Stateless Emitter chỉ loại bỏ trạng thái frame-by-frame; compute shader vẫn phải dispatch (với GPU emitter) và rasterizer vẫn phải vẽ các quad sprite / decal / mesh. Nếu số lượng hạt quá lớn hoặc overdraw dày đặc, GPU vẫn sẽ bị nghẽn ở khâu Pixel Shader như thường lệ.

#### 4. Kế Hoạch Smoke Test Runtime Đề Xuất (Phân loại: `[Proposed Smoke Test - Unexecuted]`)
- **Test Case Stateless 1 (Kiểm Chứng Thời Gian Thực Thi CPUSim & Phân Tách Chi Phí Thread):**
  * Nhắm vào sample `Decal_Light_Flash_0` (đã xác minh chạy đường `CPUSim`).
  * Sử dụng Unreal Insights kích hoạt kênh `NiagaraChannel` hoặc profiling timer scopes để **đo tách biệt hai đại lượng**: (1) Thời lượng thực thi tác vụ mô phỏng CPU (`FParticleSimulationContext::Simulate` / worker task duration), và (2) Thời lượng GameThread điều phối hoặc đợi task hoàn tất (`GameThread wait / orchestration duration`).
  * So sánh chi phí CPU giữa `Decal_Light_Flash_0` với một Stateful Emitter tương đương chạy trên VectorVM CPU Sim.
- **Test Case Stateless 2 (Kiểm Chứng Tái Sử Dụng Bộ Đệm Cache Trên GPU-Target Emitter):**
  * Nhắm vào một Stateless Emitter chạy thuần GPU (`SimTarget == GPUComputeSim`, ví dụ chỉ chứa Sprite Renderer).
  * Kích hoạt `stat NiagaraStateless`.
  * Bật/tắt CVar `fx.NiagaraStateless.ComputeManager.UseCache`: Quan sát stat `Buffer Memory` và số lượng buffer allocations để kiểm chứng việc tái sử dụng buffer từ `FreeData` pool.
- **Test Case Stateless 3 (Kiểm Chứng Ngưỡng Chuyển Đổi CPU/GPU Execution Path):**
  * Trên GPU Stateless Emitter, thiết lập `fx.NiagaraStateless.ComputeManager.CPUThreshold 10`.
  * Spawn emitter với 5 hạt $\to$ Quan sát bộ đếm `CPU Simulate` tăng lên 1, `GPU Simulate` $= 0$.
  * Spawn emitter với 100 hạt $\to$ Quan sát bộ đếm `GPU Simulate` tăng lên 1, `CPU Simulate` $= 0$. Xác nhận hàm `DetermineComputeExecutionPath` hoạt động chuẩn xác theo cấu hình.

---

## 4. Tối Ưu Hóa Khâu Kết Xuất (Rendering Optimization)

### 4.1. Cắt Giảm Translucent Overdraw Bằng Bounding Cutout
- **Hiện tượng:** Khi nhiều hạt bán trong suốt chồng lấn trong cùng một vùng màn hình, Rasterizer phải thực hiện Pixel Shader nhiều lần trên cùng một pixel.
- **Giải pháp Bounding Cutout:**
  - Trong Sprite Renderer, chuyển đổi hình học bao từ Quad chữ nhật 4 đỉnh sang đa giác bao quanh (`8-Vertex Hull` hoặc `Custom Geometry`).
  - Loại bỏ các vùng pixel hoàn toàn trong suốt ở 4 góc của Texture hạt, giúp giảm diện tích pixel trong suốt phải xử lý trong Pixel Shader pass.

### 4.2. Hồ Chứa Đối Tượng Component (`UNiagaraComponentPool`)
Việc liên tục khởi tạo và giải phóng các `UNiagaraComponent` trong các tình huống tần suất cao (bắn đạn liên thanh, bước chân liên tục) làm gia tăng áp lực dọn rác trên GameThread.
- Engine tích hợp cơ chế pooling để tái sử dụng các instance đã kết thúc:
  - `FX.NiagaraComponentPool.Enable 1`
  - `FX.NiagaraComponentPool.KillUnusedTime`: Thời gian giữ component nhàn rỗi trong pool.
  - `FX.NiagaraComponentPool.CleanTime`: Chu kỳ dọn dẹp các component hết hạn.

### 4.3. Đánh Giá Mesh Renderer vs Sprite Renderer
- **Sprite:** Số lượng đỉnh thấp (4 đỉnh cho quad hoặc 8 đỉnh cho cutout), nhưng chi phí Pixel Shader tăng khi hạt có kích thước lớn và xếp chồng.
- **Mesh:** Số lượng đỉnh phụ thuộc vào lưới tĩnh, nhưng với vật liệu Masked, GPU có thể tận dụng phần cứng Early-Z để loại bỏ pixel bị che khuất sớm.

---

## 5. Bảng Quy Tắc Tối Ưu Hóa Kỹ Thuật

1. **Sử dụng `Fixed Bounds` cho GPU Emitter:** Tránh dùng `Dynamic Bounds` trên GPU vì việc đọc bounding box từ GPU về CPU gây cản trở đường ống dựng hình. Đồng thời Fixed Bounds là điều kiện bắt buộc để bật Pre-Culling góc nhìn camera (`NiagaraWorldManager.cpp:2163-2166`).
2. **Gán `UNiagaraEffectType` chuẩn cho mọi System:** Đảm bảo tất cả các effect đều chịu sự kiểm soát của culling khoảng cách và culling số lượng instance theo tầng chất lượng phần cứng.
3. **Khai thác `bAllowPreCullingByViewFrustum` khi cần:** Ngăn chặn việc khởi tạo và cấp phát tài nguyên cho các effect nằm ngoài góc nhìn camera ngay tại thời điểm spawn. Yêu cầu `Fixed Bounds` hợp lệ; cần cân nhắc kỹ kích thước hộp bao để tránh pop-in ở rìa màn hình (lưu ý: cờ này mặc định tắt trong sample `NET_Gameplay_Burst`).
4. **Phân tách UpdateFrequency hợp lý:** Thường dùng `SpawnOnly` cho burst effects ngắn hạn; dùng `Low` hoặc `Medium` cho ambient looping effects hoặc burst dài cần culling giữa chừng. Tránh để `Continuous` trừ khi thực sự cần phản ứng từng frame.
5. **Cân nhắc cấu trúc Ribbon Renderer:** Ribbon yêu cầu sắp xếp index và tessellation liên tục; với số lượng hạt lớn, xem xét chuyển sang Sprite có thuộc tính `Velocity Aligned`.
6. **Ưu tiên Static Switch cho các biến thể tĩnh:** Loại bỏ các nhánh rẽ điều kiện động trong Graph khi tham số không thay đổi tại runtime.
7. **Kiểm soát vòng đời hạt (`Lifetime`):** Sử dụng module `Kill Particles` khi hạt không còn đóng góp vào visual để thu hồi tài nguyên buffer sớm.
8. **Phân chia `Sim Target` phù hợp:** Dùng CPUSim khi cần tương tác logic/Data Interface với gameplay hoặc số hạt rất ít; chuyển sang GPUComputeSim khi mật độ hạt cao.
9. **Kiểm soát chi phí va chạm CPU:** Hạn chế số lượng raycast đồng thời trên CPU; cân nhắc sử dụng GPU Collision (Scene Depth / Distance Field) khi mô phỏng trên GPU.
10. **Khai thác Bounding Cutout cho Texture hạt bán trong suốt.**
11. **Áp dụng Stateless Emitter cho các hiệu ứng môi trường giải tích:** Giảm chi phí lưu trữ trạng thái frame-by-frame cho các hiệu ứng bụi ambient, mưa, tuyết.

---

## 6. Liên Kết Kiến Thức
- Kiến trúc System & Emitter: [[01_SystemAndEmitterArchitecture.md]]
- Bóc tách hệ thống Renderers: [[01_NiagaraRenderersOverview.md]]
- Công cụ chẩn đoán Debug HUD: [[02_DebuggerAndDiagnostics.md]]
- Bảng tra cứu biến dòng lệnh CVar: [[02_ConsoleVariablesCheatSheet.md]]
- Quản lý kênh dữ liệu NDC: [[02_NiagaraDataChannelsDeepDive.md]]
- Vòng đời Simulation Stages: [[04_SimulationStagesDeepDive.md]]
- Lưới Grid2D & RenderTarget2D: [[05_Grid2DAndRenderTargetLifecycle.md]]
