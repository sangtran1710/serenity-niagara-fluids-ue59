> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Báo Cáo Nghiên Cứu và Phân Tích Hệ Thống Niagara trong Unreal Engine 5.8 (Bản Kiểm Toán Đối Chiếu Mã Nguồn)

> **Đầu ra nghiên cứu:** `D:\01_Work_Projects\ExampleProject\Plugins\VFXForge\Docs\NiagaraResearch58\`  
> **Mục tiêu:** Cung cấp tài liệu kỹ thuật chuẩn xác, đối chiếu trực tiếp từ mã nguồn C++, USF shaders và cấu trúc asset của UE 5.8. Mọi trạng thái nghiên cứu tuân thủ nghiêm ngặt quy tắc kiểm toán: phân biệt minh bạch giữa `inspected`, `explained` và `runtime_verified`. Không đưa ra số liệu hiệu năng ước lượng thiếu benchmark truy xuất được.

---

## Mục Lục Tài Liệu (Navigation & Document Structure)

### 1. Nền Tảng & Phạm Vi
- [**ScopeAndVersions.md**](ScopeAndVersions.md): Xác nhận phiên bản Engine (`5.8.3`), session VFX Forge, năng lực kiểm tra qua MCP và ranh giới nghiên cứu.
- [**Coverage.md**](Coverage.md): Bảng kiểm toán độ phủ kiến thức, thống kê trạng thái các hạng mục (discovered / inspected / explained / runtime_verified).
- [**Inventory.json**](Inventory.json): Bản kiểm kê có cấu trúc JSON liệt kê toàn bộ Modules, Dynamic Inputs, Data Interfaces, Renderers, Script Stages và Editor Panels.
- [**PriorityModulesAndDataInterfaces.md**](Inventory/PriorityModulesAndDataInterfaces.md): Bảng kiểm kê rút gọn (PARTIAL) của 24 Core Modules & DI thiết yếu nhất.
- [**Progress.md**](Progress.md): Nhật ký tiến độ thực thi từng đợt kiểm tra và breakdown.
- [**OpenQuestions.md**](OpenQuestions.md): Các câu hỏi mở kỹ thuật, hành vi chưa thể chứng minh bằng tool và hướng khảo sát tiếp theo.

### 2. Kiến Trúc Cốt Lõi (Architecture)
- [**01_SystemAndEmitterArchitecture.md**](Architecture/01_SystemAndEmitterArchitecture.md): Cấu trúc sở hữu (Ownership), Emitter Handles, Emitter Inheritance/Versioning, Trật tự thực thi (Execution Order), Khác biệt sống còn giữa CPUSim và GPUComputeSim, Hệ tọa độ (Local vs World vs Simulation Space), Vòng đời (Lifecycles), Spawning, Determinism, Persistent IDs, Bounds và Scalability.
- [**02_ScriptAndParameterMapArchitecture.md**](Architecture/02_ScriptAndParameterMapArchitecture.md): Các tầng thực thi (Stages: System/Emitter/Particle Spawn/Update, Events, Simulation Stages), Cơ chế phân giải Namespace (`System.`, `Emitter.`, `Particles.`, `Module.`, `User.`, `Engine.`), Luồng dữ liệu Parameter Map, Hệ thống kiểu dữ liệu (LWC - Large World Coordinates, Position vs Vector, LinearColor, Matrix, Quat, Bool, Enum), Static Switches, Parameter Bindings và Metadata.
- [**03_CompilerAndRuntimeExecutionPipeline.md**](Architecture/03_CompilerAndRuntimeExecutionPipeline.md): Quy trình biên dịch đồ thị (`FNiagaraCompiler`), sinh mã HLSL (`FNiagaraHlslTranslator`), thực thi Bytecode trên CPU VM vs Compute Shader Dispatch trên GPU, Cấu trúc bộ nhớ (Array of Structures vs Structure of Arrays), Lịch trình mô phỏng và luồng truyền dữ liệu GameThread $\to$ RenderThread $\to$ GPU.
- [**04_SimulationStagesDeepDive.md**](Architecture/04_SimulationStagesDeepDive.md): Bóc tách chuyên sâu kiến trúc **Simulation Stages** (`RenderTargetTexturePainter`), các nguồn lặp (`Particles`, `DataInterface`, `DirectSet`), multi-pass dispatches, ping-pong buffer swapping và lệnh cấm CPU tuyệt đối.
- [**05_NiagaraParametersAndCollectionsArchitecture.md**](Architecture/05_NiagaraParametersAndCollectionsArchitecture.md): Bóc tách chuyên sâu hệ thống tham số dùng chung: **Niagara Parameter Definitions** (NPD - Project Schema Catalog trong `NiagaraEditor`), **Niagara Parameter Collection** (NPC - Global Shared Bus & luồng một chiều từ `MPC_NiagaraExamples`, bao đóng 15 package dependencies), **User Parameters** (cấp instance trên Component), và cơ chế bộ nhớ `FNiagaraParameterStore`.
- [**06_NiagaraScriptingAndExtensibility.md**](Architecture/06_NiagaraScriptingAndExtensibility.md): Phân biệt Module / Function / Dynamic Input, Node-first workflows, Typed I/O, Side Effects, và Scratch Pad local to reusable asset.
- [**07_NiagaraSimCacheArchitecture.md**](Architecture/07_NiagaraSimCacheArchitecture.md): Record/Playback lifecycle, CPU/GPU paths, interpolation, và giới hạn bộ nhớ/DI cache.
- [**08_NiagaraNeighborGrid3D.md**](Architecture/08_NiagaraNeighborGrid3D.md): GPU Spatial Hashing, Stage Synchronization (Clear/Write/Read) và tương tác hạt (PBD/Flocking).
### 3. Thư Viện Modules Bản Địa (Modules & Functions)
- [**01_CoreModuleFamiliesOverview.md**](Modules/01_CoreModuleFamiliesOverview.md): Tổng quan phân loại 27 nhóm module trong thư viện bản địa của UE 5.8.
- [**02_SpawnAndLocationModules.md**](Modules/02_SpawnAndLocationModules.md): Phân tích chi tiết `InitializeParticle`, `ShapeLocation` (Sphere, Box, Cylinder, Torus, Mesh), `SpawnBurstInstantaneous`, `SpawnRate`.
- [**03_VelocityAndForcesModules.md**](Modules/03_VelocityAndForcesModules.md): Phân tích chi tiết `AddVelocity`, `Drag`, `GravityForce`, `WindForce`, `PointAttraction`, và `CurlNoiseForce`.
- [**04_SolversAndCollisionModules.md**](Modules/04_SolversAndCollisionModules.md): Phân tích chi tiết `SolveForcesAndVelocity`, `Collision` (CPU Line Trace vs GPU Depth/Distance Field), và `KillParticles`.
- [**05_VisualStateAndColorModules.md**](Modules/05_VisualStateAndColorModules.md): Phân tích chi tiết `ScaleColor`, `ParticleState`, `ScaleSpriteSize`, `SpriteFacingAndAlignment`, `DynamicMaterialParameters`.

### 4. Hệ Thống Kết Xuất (Renderers)
- [**01_NiagaraRenderersOverview.md**](Renderers/01_NiagaraRenderersOverview.md): Tổng quan các loại Renderer bản địa và cơ chế Render Scene Proxy.
- [**02_SpriteAndRibbonRenderers.md**](Renderers/02_SpriteAndRibbonRenderers.md): Chi tiết Sprite Renderer (Facing, Alignment, SubUV, Cutout) và Ribbon Renderer (Tessellation, Multi-Ribbon ID, Twist).
- [**03_MeshAndGeometryCacheRenderers.md**](Renderers/03_MeshAndGeometryCacheRenderers.md): Chi tiết Mesh Renderer (SubUV, Material Overrides, LOD) và Geometry Cache Renderer (Alembic Playback vs VAT).
- [**04_LightAndComponentRenderers.md**](Renderers/04_LightAndComponentRenderers.md): Chi tiết Light Renderer (Deferred passes) và Component Renderer (`PostProcessComponent`, `CameraShakeSourceComponent`, Pooling Lifecycle).

### 5. Giao Tiếp Dữ Liệu (Data Interfaces & NDC)
- [**01_DataInterfacesArchitecture.md**](DataInterfaces/01_DataInterfacesArchitecture.md): Tổng quan về NDI, khả năng hỗ trợ CPU vs GPU, quyền đọc/ghi.
- [**02_GeometrySamplingInterfaces.md**](DataInterfaces/02_GeometrySamplingInterfaces.md): Skeletal Mesh NDI (Bone, Socket, Surface sampling) và Static Mesh NDI.
- [**03_TexturesAndRenderTargets.md**](DataInterfaces/03_TexturesAndRenderTargets.md): Texture 2D NDI, RenderTarget2D NDI (Interactive Snow/Mud/Ripples) và Sparse Volume Texture (SVT) NDI.
- [**04_NiagaraDataChannelsDeepDive.md**](DataInterfaces/04_NiagaraDataChannelsDeepDive.md): Bóc tách chuyên sâu Niagara Data Channels (`NDC_Footsteps`, `NDC_Impacts`) cho kiến trúc game tối ưu hiệu năng cao.
- [**05_Grid2DAndRenderTargetLifecycle.md**](DataInterfaces/05_Grid2DAndRenderTargetLifecycle.md): Bóc tách chuyên sâu vòng đời đọc/ghi dữ liệu của **Grid2D Collection & RenderTarget2D** (`RenderTargetTexturePainter`), cơ chế `PreStage`/`PostStage`, ping-pong buffering vs in-place, và phân biệt hai đường xuất Texture.

### 6. Scratch Pad & Lập Trình Toán Học
- [**01_ScratchPadArchitectureAndWorkflow.md**](ScratchPad/01_ScratchPadArchitectureAndWorkflow.md): Quy chuẩn `Map Get` $\to$ `Custom HLSL / Math Graph` $\to$ `Map Set`, cách khai báo pins, namespace rules và dynamic inputs.
- [**02_MathematicalKinematicsInScratchPad.md**](ScratchPad/02_MathematicalKinematicsInScratchPad.md): Thuật toán lò xo giảm chấn (Spring-Damping Kinematics), điểm hút đa trục (Attractor Fields) và biến dạng Point Cloud.

### 7. Editor, Debug & Hiệu Năng (Editor, Debug & Profiling)
- [**01_NiagaraEditorPanelsAndStack.md**](EditorAndDebug/01_NiagaraEditorPanelsAndStack.md): Cấu trúc Stack, Overview Graph, Parameters Tab, Timeline, Baker Tool.
- [**01_PerformanceOptimizationAndScalability.md**](Performance/01_PerformanceOptimizationAndScalability.md): Kiến trúc quản lý khả năng mở rộng Effect Type (3 tầng Ownership & Overrides), cơ chế Culling (Distance, Visibility Pre-Culling với Fixed Bounds, Significance Handlers, Global Budget Scaling, Cull Proxies), phân tích thực tế cặp asset `NET_Gameplay_Burst` & `NS_Explosion`, bẫy vòng đời thực chiến (Culling vs Deactivate vs Pool Release), và kiến trúc Stateless Emitters.
- [**02_ConsoleVariablesCheatSheet.md**](Performance/02_ConsoleVariablesCheatSheet.md): Danh mục các lệnh CVar cứu nguy trong sản xuất.

### 8. Công Thức Sản Xuất & Bằng Chứng (Recipes & Evidence)
- [**01_ProductionRecipes.md**](Recipes/01_ProductionRecipes.md): Các công thức hiệu ứng hoàn chỉnh đã kiểm chứng (Explosion, Footsteps via NDC, Magnetic Core).
- [**EvidenceSummary.md**](Evidence/EvidenceSummary.md): Tổng hợp bằng chứng trích xuất từ source code C++, USF và asset inspection dumps.

---

## Hướng Dẫn Sử Dụng Cho Technical Artist

1. **Khi cần dựng hiệu ứng mới từ đầu:** Bắt đầu từ [01_SystemAndEmitterArchitecture.md](Architecture/01_SystemAndEmitterArchitecture.md) để chọn đúng `Sim Target` (CPU vs GPU) và không gian tọa độ, sau đó tra cứu các module cần thiết trong thư mục `Modules/`.
2. **Khi gặp lỗi biên dịch (Compile Error / Missing Variables):** Đọc [02_ScriptAndParameterMapArchitecture.md](Architecture/02_ScriptAndParameterMapArchitecture.md) và [01_ScratchPadArchitectureAndWorkflow.md](ScratchPad/01_ScratchPadArchitectureAndWorkflow.md) để hiểu về Namespace scoping và chân cắm Input/Output.
3. **Khi game bị drop FPS:** Mở ngay [02_ConsoleVariablesCheatSheet.md](Performance/02_ConsoleVariablesCheatSheet.md) và [01_PerformanceOptimizationAndScalability.md](Performance/01_PerformanceOptimizationAndScalability.md) để bật HUD chẩn đoán và cô lập nguyên nhân nghẽn.
