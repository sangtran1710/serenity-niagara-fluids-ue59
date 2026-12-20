> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Nháº­t KÃ½ Tiáº¿n Äá»™ NghiÃªn Cá»©u Niagara UE 5.8 (Progress Log)

## PhÆ°Æ¡ng PhÃ¡p BÃ¡o CÃ¡o Tiáº¿n Äá»™ Chuáº©n

Theo quy chuáº©n kiá»ƒm toÃ¡n cá»§a nhiá»‡m vá»¥:
- Tuyá»‡t Ä‘á»‘i khÃ´ng dÃ¹ng pháº§n trÄƒm tá»± Æ°á»›c lÆ°á»£ng ("hiá»ƒu 80%").
- BÃ¡o cÃ¡o chÃ­nh xÃ¡c theo cÃ´ng thá»©c:
  **"ÄÃ£ inspect X/Y má»¥c trong inventory Z, Ä‘Æ°á»£c láº­p báº±ng phÆ°Æ¡ng phÃ¡p M."**

---

## Nháº­t KÃ½ CÃ¡c Äá»£t Thá»±c Hiá»‡n (Batch Execution Log)

### Äá»£t 1: Khá»Ÿi Táº¡o MÃ´i TrÆ°á»ng, XÃ¡c Nháº­n NÄƒng Lá»±c & Khung TÃ i Liá»‡u (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T02:27:00+07:00
- **CÃ´ng viá»‡c hoÃ n thÃ nh:**
  - XÃ¡c thá»±c phiÃªn káº¿t ná»‘i live MCP vá»›i Unreal Editor `5.8.3-58210709+++UE5+Release-5.8` trÃªn project `ExampleProject`.
  - KhÃ¡m phÃ¡ toÃ n bá»™ schema 49 tools cá»§a toolset `Niagara` trong VFX Forge.
  - Kiá»ƒm tra thá»±c nghiá»‡m kháº£ nÄƒng inspect ban Ä‘áº§u trÃªn asset `NS_Explosion` vÃ  `SpawnScript` qua `inspect_niagara_system` vÃ  `inspect_niagara_script_graph`.
  - Khá»Ÿi táº¡o cáº¥u trÃºc 10 thÆ° má»¥c Ä‘áº§u ra táº¡i `D:\01_Work_Projects\ExampleProject\Plugins\VFXForge\Docs\NiagaraResearch58`.
  - Thiáº¿t láº­p `ScopeAndVersions.md`, `INDEX.md`, `Progress.md`, vÃ  `OpenQuestions.md`.

---

### Äá»£t 2: Láº­p Báº£n Kiá»ƒm KÃª ToÃ n Diá»‡n (Inventory & Coverage Matrix) (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T02:29:00+07:00
- **CÃ´ng viá»‡c hoÃ n thÃ nh:**
  - QuÃ©t toÃ n diá»‡n thÆ° má»¥c mÃ£ nguá»“n vÃ  asset báº£n Ä‘á»‹a cá»§a engine (`Plugins/FX/Niagara/Content/` vÃ  `Source/Niagara/`).
  - Láº­p chá»‰ má»¥c 283 Modules báº£n Ä‘á»‹a, 303 Dynamic Inputs, 250 Native Functions.
  - Láº­p chá»‰ má»¥c 52 Data Interface C++ headers, 8 Renderer Classes, 6 Script Execution Stages.
  - Xuáº¥t báº£n file `Inventory.json` vÃ  `Coverage.md`.

---

### Äá»£t 3: XÃ¢y Dá»±ng Bá»™ Ba TÃ i Liá»‡u Kiáº¿n TrÃºc Cá»‘t LÃµi (Architecture) (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T02:30:30+07:00
- **TÃ i liá»‡u Ä‘Ã£ viáº¿t:**
  - `Architecture/01_SystemAndEmitterArchitecture.md`: Ownership, Emitter Handles, Versioning, CPUSim vs GPUComputeSim, LWC, Determinism, Bounds.
  - `Architecture/02_ScriptAndParameterMapArchitecture.md`: 6 Stages, PhÃ¢n giáº£i Namespace, LWC Position vs Vector, Static Switches, Parameter Bindings.
  - `Architecture/03_CompilerAndRuntimeExecutionPipeline.md`: `FNiagaraCompiler`, sinh mÃ£ HLSL, CPU VectorVM SIMD, GPU Compute Dispatch, bá»™ nhá»› SoA.

---

### Äá»£t 4: BÃ³c TÃ¡ch Chi Tiáº¿t ThÆ° Viá»‡n Modules Báº£n Äá»‹a (Modules) (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T02:31:30+07:00
- **TÃ i liá»‡u Ä‘Ã£ viáº¿t:**
  - `Modules/01_CoreModuleFamiliesOverview.md`: PhÃ¢n loáº¡i 27 nhÃ³m module, tráº­t tá»± thá»±c thi chuáº©n trÃªn Stack.
  - `Modules/02_SpawnAndLocationModules.md`: ToÃ¡n há»c `InitializeParticle`, `ShapeLocation` (Sphere, Box, Torus, Cylinder, Mesh), `SpawnBurstInstantaneous`.
  - `Modules/03_VelocityAndForcesModules.md`: `AddVelocity` Cone Math, `GravityForce`, `Drag` sá»‘ mÅ©, `CurlNoiseForce` ma tráº­n Ä‘áº¡o hÃ m khÃ´ng phÃ¢n ká»³.
  - `Modules/04_SolversAndCollisionModules.md`: `SolveForcesAndVelocity` giáº£i tÃ­ch Euler bÃ¡n áº©n, `Collision` Raycast CPU vs Depth GPU, `KillParticles`.
  - `Modules/05_VisualStateAndColorModules.md`: `ParticleState`, `ScaleColor`, `ScaleSpriteSize`, `SpriteFacingAndAlignment`, `DynamicMaterialParameters`.

---

### Äá»£t 5: Renderers, Data Interfaces & Scratch Pad (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T02:32:30+07:00
- **TÃ i liá»‡u Ä‘Ã£ viáº¿t:**
  - `Renderers/01_NiagaraRenderersOverview.md`, `02_SpriteAndRibbonRenderers.md`, `03_MeshAndGeometryCacheRenderers.md`, `04_LightAndComponentRenderers.md`.
  - `DataInterfaces/01_DataInterfacesArchitecture.md`, `02_GeometrySamplingInterfaces.md`, `03_TexturesAndRenderTargets.md`, `04_NiagaraDataChannelsDeepDive.md`.
  - `ScratchPad/01_ScratchPadArchitectureAndWorkflow.md`, `02_MathematicalKinematicsInScratchPad.md`.

---

### Äá»£t 6: Cháº©n ÄoÃ¡n, Hiá»‡u NÄƒng, Recipes & Báº±ng Chá»©ng Äá»‘i Chiáº¿u (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T02:35:00+07:00
- **TÃ i liá»‡u Ä‘Ã£ viáº¿t:**
  - `EditorAndDebug/01_NiagaraEditorPanelsAndStack.md`: Viewport, Details, Timeline, Parameters Tab, Baker Tool.
  - `EditorAndDebug/02_DebuggerAndDiagnostics.md`: `fx.Niagara.Debug.Hud`, `NiagaraDebugHud`, báº¯t lá»—i `NaN`/`Inf` qua Validation Engine.
  - `Performance/01_PerformanceOptimizationAndScalability.md`: `UNiagaraEffectType`, Culling reactions, Significance Manager.
  - `Performance/02_ConsoleVariablesCheatSheet.md`: Sá»• tay 24 biáº¿n dÃ²ng lá»‡nh CVar thá»±c chiáº¿n.
  - `Recipes/01_ProductionRecipes.md`: 3 cÃ´ng thá»©c AAA (Explosion, Footsteps via NDC, Magnetic Harmonic Core).
  - `Evidence/EvidenceSummary.md`: Äá»‘i chiáº¿u cÃ¡c phÃ¡t hiá»‡n vá»›i mÃ£ nguá»“n C++ vÃ  live asset dumps.

---

### Äá»£t 7: Äá»£t Kiá»ƒm ToÃ¡n & Sá»­a Sai ToÃ n Diá»‡n (Audit & Remediation Phase) (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T08:18:00+07:00
- **Nhiá»‡m vá»¥ kiá»ƒm toÃ¡n & kháº¯c phá»¥c:**
  1. **Sá»­a Ä‘á»•i Stateless Emitter:** Äá»‘i chiáº¿u trá»±c tiáº¿p `NiagaraStatelessComputeManager.cpp`. XÃ¡c Ä‘á»‹nh rÃµ: Stateless Emitter **cÃ³ cáº¥p phÃ¡t output buffers (`FNiagaraDataBuffer`)** thÃ´ng qua `FStatelessDataCache`, vÃ  **cÃ³ thá»±c hiá»‡n Compute Shader Dispatch** (`FComputeShaderUtils::Dispatch`). Báº£n cháº¥t Stateless lÃ  **khÃ´ng lÆ°u tráº¡ng thÃ¡i tÃ­ch lÅ©y qua frame**, Ä‘Ã¡nh giÃ¡ giáº£i tÃ­ch tá»« thá»i gian `Age`. ÄÃ£ sá»­a toÃ n bá»™ mÃ´ táº£ trong `Performance/01_PerformanceOptimizationAndScalability.md`, `EvidenceSummary.md`, `Inventory.json`, `OpenQuestions.md`.
  2. **Sá»­a Ä‘á»•i Position / LWC:** Äá»‘i chiáº¿u trá»±c tiáº¿p `NiagaraTypes.h:80` (`struct FNiagaraPosition : public FVector3f`). XÃ¡c nháº­n: Trong simulation, `Position` **khÃ´ng pháº£i float64** mÃ  lÃ  `FVector3f` (32-bit float vector). LWC Ä‘Æ°á»£c giáº£i quyáº¿t báº±ng cÆ¡ cháº¿ chuyá»ƒn Ä‘á»•i **World-to-Simulation space** theo gá»‘c neo `Anchor` vÃ  dá»‹ch chuyá»ƒn Ã´ lÆ°á»›i qua `FNiagaraLWCTileShiftPositionsCS` (`NiagaraLWCHelper.usf`). ÄÃ£ sá»­a `Architecture/02_ScriptAndParameterMapArchitecture.md` vÃ  `EvidenceSummary.md`.
  3. **Gá»¡ bá» toÃ n bá»™ sá»‘ liá»‡u hiá»‡u nÄƒng khÃ´ng cÃ³ benchmark:** Loáº¡i bá» cÃ¡c tá»· lá»‡ pháº§n trÄƒm Æ°á»›c Ä‘oÃ¡n (vÃ­ dá»¥ 60-80% overdraw, 95% CPU, 200 actor spawns...) trong `Renderers/02_SpriteAndRibbonRenderers.md`, `Performance/01_PerformanceOptimizationAndScalability.md`, `Recipes/01_ProductionRecipes.md`. Thay báº±ng phÃ¢n tÃ­ch cÆ¡ cháº¿ ká»¹ thuáº­t Ä‘á»‹nh tÃ­nh chÃ­nh xÃ¡c.
  4. **Háº¡ cáº¥p tráº¡ng thÃ¡i `runtime_verified`:** ToÃ n bá»™ cÃ¡c má»¥c trong `Coverage.md`, `Inventory.json`, `Modules/` thiáº¿u telemetry profile Ä‘á»™c láº­p Ä‘Ã£ Ä‘Æ°á»£c háº¡ cáº¥p xuá»‘ng `explained` hoáº·c `inspected`. Hiá»‡n táº¡i 0 má»¥c tá»± Ã½ nháº­n `runtime_verified`.
  5. **Ghi nháº­n tráº¡ng thÃ¡i Session MCP:** Ghi nháº­n rÃµ phiÃªn Unreal Editor hiá»‡n táº¡i Ä‘ang Ä‘Ã³ng (`blocked_editor_closed`), cÃ¡c thao tÃ¡c live query táº¡m thá»i dá»«ng, tÃ i liá»‡u Ä‘Æ°á»£c Ä‘á»‘i chiáº¿u qua offline source inspection vÃ  sáº½ tiáº¿p tá»¥c khi session Ä‘Æ°á»£c má»Ÿ láº¡i.

---

### Äá»£t 8: Sá»­a Sai Kiá»ƒm ToÃ¡n NghiÃªm Ngáº·t & Kháº¯c Phá»¥c Lá»—i Dá»¯ Liá»‡u (Strict Audit Remediation) (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T08:35:00+07:00
- **Nhiá»‡m vá»¥ kiá»ƒm toÃ¡n & kháº¯c phá»¥c 7 Ä‘iá»ƒm cá»‘t lÃµi:**
  1. **Kháº¯c phá»¥c chÃªnh lá»‡ch kiá»ƒm kÃª (Dynamic Counts Reconciliation):** Kháº¯c phá»¥c lá»—i khai 35 nhÆ°ng chá»‰ cÃ³ 30 items. Sá»­ dá»¥ng script tá»± Ä‘á»™ng sinh toÃ n bá»™ counts tá»« máº£ng `items`: `audited_itemized_entries = 30`. PhÃ¢n bá»• tráº¡ng thÃ¡i chÃ­nh xÃ¡c: 16 `graph_unverified`, 10 `explained`, 4 `inspected`, 0 `runtime_verified`.
  2. **XÃ¡c thá»±c toÃ n bá»™ `source_path` báº±ng `Test-Path`:** ÄÃ£ kiá»ƒm tra 100% Ä‘Æ°á»ng dáº«n trong Inventory vÃ  sá»­a 10 Ä‘Æ°á»ng dáº«n C++ header khÃ´ng tá»“n táº¡i trÆ°á»›c Ä‘Ã³ sang Ä‘Ãºng vá»‹ trÃ­ trong mÃ£ nguá»“n UE 5.8 (`NiagaraSpriteRendererProperties.h:110`, `NiagaraRibbonRendererProperties.h:193`, `NiagaraMeshRendererProperties.h:126`, `NiagaraLightRendererProperties.h:16`, `NiagaraComponentRendererProperties.h:49`, `NiagaraGeometryCacheRendererProperties.h:55`, `NiagaraDecalRendererProperties.h:19`, `NiagaraVolumeRendererProperties.h:34`, `NiagaraDataInterfaceDataChannelRead.h:64`, `NiagaraDataInterfaceDataChannelWrite.h:102`). Má»i báº±ng chá»©ng C++ Ä‘á»u ghi rÃµ cáº¥u trÃºc `file + symbol + line`.
  3. **Äá»“ng bá»™ hÃ³a báº£ng Renderers trong `Coverage.md`:** Kháº¯c phá»¥c lá»—i ghi gá»™p 8 `explained`. Pháº£n Ã¡nh chÃ­nh xÃ¡c: 5 `explained` (`Sprite`, `Ribbon`, `Mesh`, `Light`, `Component`) vÃ  3 `inspected` (`GeometryCache`, `Decal`, `Volume`).
  4. **Loáº¡i bá» báº±ng chá»©ng tá»± dáº«n chiáº¿u (Self-Referencing Evidence Elimination):** Tuyá»‡t Ä‘á»‘i khÃ´ng dÃ¹ng file markdown breakdown lÃ m báº±ng chá»©ng cho chÃ­nh nÃ³. Chuyá»ƒn toÃ n bá»™ 13 Native Modules vÃ  3 Project Assets sang tráº¡ng thÃ¡i `graph_unverified` (uasset tá»“n táº¡i trÃªn Ä‘Ä©a, nhÆ°ng graph node/pin/link bÃªn trong chÆ°a Ä‘Æ°á»£c dump qua live MCP session).
  5. **Sá»­a Ä‘á»•i giáº£i tÃ­ch toÃ¡n há»c Semi-Implicit Euler:** ÄÃ­nh chÃ­nh kháº³ng Ä‘á»‹nh vá» báº£o toÃ n nÄƒng lÆ°á»£ng vÃ  ngÄƒn ná»• simulation. Chá»‰ rÃµ: Symplectic Euler khÃ´ng báº£o toÃ n cÆ¡ nÄƒng thá»±c $H$; nÃ³ chá»‰ giá»¯ quá»¹ Ä‘áº¡o trong Hamiltonian bÃ³ng $\tilde{H}$ **vá»›i Ä‘iá»u kiá»‡n báº¯t buá»™c $\Delta t < 2/\omega = 2\sqrt{m/k}$**. NÃªu rÃµ khi $\Delta t \ge 2/\omega$ hoáº·c khi gáº·p lá»±c phi tuyáº¿n dá»‘c ($L\Delta t^2 \ge 4$), simulation sáº½ ná»• sá»‘ há»c (Numerical Explosion) vÃ  trÃ n sá»‘ náº¿u thiáº¿u rÃ o cháº¯n hÃ£m (Damping/Clamping) hoáº·c chia bÆ°á»›c phá»¥ (Sub-stepping).
  6. **Quy chuáº©n bÃ³c tÃ¡ch Ä‘á»“ thá»‹:** Khi cÃ³ session Unreal Editor, quy trÃ¬nh sáº½ thá»±c hiá»‡n tuáº§n tá»± vá»›i Ä‘Ãºng Má»˜T module duy nháº¥t: `SolveForcesAndVelocity` (`/Niagara/Modules/Solvers/SolveForcesAndVelocity`), lÆ°u toÃ n bá»™ raw dump vÃ o `Evidence/Raw/SolveForcesAndVelocity_RawDump.json` Ä‘á»ƒ kiá»ƒm tra truncation, Ä‘á»‘i chiáº¿u tá»«ng cÃ´ng thá»©c, thá»© tá»± reset biáº¿n, lá»±c cáº£n vÃ  va cháº¡m.
  7. **BÃ¡o cÃ¡o trung thá»±c khoáº£ng trá»‘ng ká»¹ thuáº­t:** Khi `sessions: []`, bÃ¡o cÃ¡o trung thá»±c tráº¡ng thÃ¡i `BLOCKED` pháº§n graph, táº­p trung Ä‘á»‘i chiáº¿u mÃ£ nguá»“n C++ vÃ  siÃªu dá»¯ liá»‡u file trÃªn Ä‘Ä©a; tuyá»‡t Ä‘á»‘i khÃ´ng bá»‹a Ä‘áº·t hoáº·c bÃ¹ Ä‘áº¯p khoáº£ng trá»‘ng báº±ng suy Ä‘oÃ¡n.

---

### Äá»£t 9: BÃ³c TÃ¡ch Äá»“ Thá»‹ Live Graph Module `SolveForcesAndVelocity` & Äá»‘i Chiáº¿u Thá»±c Táº¿ (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T08:48:00+07:00
- **Session:** `ExampleProject:53672:http://127.0.0.1:19090/mcp` (UE 5.8.3, PID 53672).
- **Káº¿t quáº£ thá»±c hiá»‡n:**
  1. **Dump Ä‘á»“ thá»‹ thÃ´ (Raw Graph Dump):** ÄÃ£ gá»i `inspect_niagara_script_graph` trÃªn `/Niagara/Modules/Solvers/SolveForcesAndVelocity`. Thu Ä‘Æ°á»£c 188 nodes, 660 pins, 0 custom HLSL, `nodes_truncated: false` (khÃ´ng bá»‹ cáº¯t cá»¥t). Dá»¯ liá»‡u Ä‘Æ°á»£c lÆ°u táº¡i `Evidence/Raw/SolveForcesAndVelocity_RawDump.json` (MD5: `ed0033205f0ef052f49892bd2e319cae`).
  2. **Dump 5 Subroutine Dependencies:**
     - `Evidence/Raw/DragVelocity_RawDump.json` (15 nodes)
     - `Evidence/Raw/DirectionAndLengthSafe_RawDump.json` (13 nodes)
     - `Evidence/Raw/ApplyRotationVector_RawDump.json` (17 nodes)
     - `Evidence/Raw/MultiplyVectorWithQuaternion_RawDump.json` (22 nodes - Ä‘Ã£ Ä‘á»‘i chiáº¿u chÃ­nh xÃ¡c theo raw dump)
     - `Evidence/Raw/CentimeterMeterConversion_RawDump.json` (4 nodes)
  3. **Äá»‘i chiáº¿u thá»±c táº¿ so vá»›i tÃ i liá»‡u cÅ©:**
     - **Sai:** TÃ i liá»‡u cÅ© ghi rÃ o cháº¯n khá»‘i lÆ°á»£ng lÃ  $\epsilon = 0.0001$; thá»±c táº¿ Ä‘á»“ thá»‹ lÃ  `Max(Mass, 0.000001)` ($\epsilon = 10^{-6}$) káº¿t há»£p vá»›i node `Reciprocal`.
     - **Sai:** TÃ i liá»‡u cÅ© phá»ng Ä‘oÃ¡n cÃ³ biáº¿n `Transient.PhysicsAcceleration`; thá»±c táº¿ module KHÃ”NG cÃ³ biáº¿n nÃ y, toÃ n bá»™ gia tá»‘c lá»±c Ä‘Æ°á»£c tÃ­nh tá»« `Transient.PhysicsForce` nhÃ¢n `InverseMass`.
     - **Thiáº¿u:** TÃ i liá»‡u cÅ© bá» qua viá»‡c solver tÃ­ch há»£p sáºµn giáº£i tÃ­ch lá»±c cáº£n `Transient.PhysicsDrag` qua hÃ m `DragVelocity.DragVelocity` vá»›i váº­n tá»‘c tÆ°Æ¡ng Ä‘á»‘i `Transient.AdvectionVelocity`.
     - **Thiáº¿u:** TÃ i liá»‡u cÅ© bá» qua 2 Static Switch káº¹p váº­n tá»‘c vÃ  giá»›i háº¡n gia tá»‘c (`Clamp Velocity` vÃ  `Limit Acceleration`).
     - **Thiáº¿u:** TÃ i liá»‡u cÅ© bá» qua nhÃ¡nh lÆ°u váº¿t `Particles.Presolve.*` (`Write to Presolve Properties`).
     - **Thiáº¿u:** TÃ i liá»‡u cÅ© bá» qua viá»‡c solver tÃ­ch lÅ©y quÃ£ng Ä‘Æ°á»ng bay `Particles.DistanceTraveled` qua `DirectionAndLengthSafe`.
     - **Thiáº¿u:** TÃ i liá»‡u cÅ© bá» qua toÃ n bá»™ há»‡ thá»‘ng giáº£i tÃ­ch xoay 6-DOF (`Rotational Solver Is Enabled`) xá»­ lÃ½ mÃ´-men lá»±c `Transient.PhysicsRotationalForce`, quÃ¡n tÃ­nh quay `Particles.RotationalInertia`, mÃ´-men lá»±c cáº£n lá»‡ch tÃ¢m $\vec{r} \times \vec{F}_{\text{drag}}$, vÃ  cáº­p nháº­t Quaternion `Particles.MeshOrientation` qua `ApplyRotationVector`.
     - **ÄÃºng:** Thá»© tá»± tÃ­ch phÃ¢n Euler bÃ¡n áº©n cho vá»‹ trÃ­ $\text{Pos}_{t+1} = \text{Pos}_t + \vec{V}_{t+1}\Delta t$; cÆ¡ cháº¿ reset `Transient.PhysicsForce = (0, 0, 0)` vÃ  cÃ¡c biáº¿n táº¡m cáº£n vá» 0.
  4. **Cáº­p nháº­t Inventory & Coverage:** Module `SolveForcesAndVelocity` Ä‘Æ°á»£c nÃ¢ng cáº¥p tá»« `graph_unverified` lÃªn `explained`. Tá»•ng tráº¡ng thÃ¡i hiá»‡n táº¡i: 11 `explained`, 4 `inspected`, 15 `graph_unverified`, 0 `runtime_verified`.

---

### Äá»£t 10: KhÃ©p KÃ­n CÃ¢y Phá»¥ Thuá»™c 2 Cáº¥p & BÃ³c TÃ¡ch Chi Tiáº¿t Node GUID/DragVelocity (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T08:58:00+07:00
- **Session:** `ExampleProject:53672:http://127.0.0.1:19090/mcp` (UE 5.8.3, PID 53672).
- **Káº¿t quáº£ thá»±c hiá»‡n:**
  1. **KhÃ©p kÃ­n 100% cÃ¢y phá»¥ thuá»™c 2 cáº¥p:**
     - ÄÃ£ dump bá»• sung 2 script con cáº¥p 2: `AxisAngleToQuaternion` (11 nodes, 31 pins, 0 custom HLSL, leaf node) vÃ  `MultiplyQuaternion` (4 nodes, 8 pins, chá»©a 1 Custom HLSL node port tá»« C++ Math UE4).
     - ToÃ n bá»™ 8 raw dump files (1 root + 7 dependencies) Ä‘á»u hoÃ n chá»‰nh, khÃ´ng bá»‹ cáº¯t xÃ©n (`nodes_truncated: false`).
  2. **ÄÃ­nh chÃ­nh sá»‘ lÆ°á»£ng node `MultiplyVectorWithQuaternion`:** Sá»­a tá»« 25 thÃ nh 22 nodes theo Ä‘Ãºng sá»‘ lÆ°á»£ng thá»±c táº¿ trong raw dump JSON.
  3. **BÃ³c tÃ¡ch chi tiáº¿t 15 nodes cá»§a `DragVelocity`:**
     - Mape 6 chÃ¢n cáº¯m Ä‘áº§u vÃ o vá»›i node GUID vÃ  kiá»ƒu dá»¯ liá»‡u.
     - PhÃ¢n tÃ­ch ráº½ nhÃ¡nh `Select` theo cá» `IgnoreMass` (lá»±c cáº£n phá»¥ thuá»™c hay Ä‘á»™c láº­p khá»‘i lÆ°á»£ng).
     - PhÃ¢n tÃ­ch rÃ o cháº¯n `Max(..., 0.0)` ngÄƒn cháº·n hiá»‡n tÆ°á»£ng há»‡ sá»‘ cáº£n Ã¢m gÃ¢y ná»• sá»‘ há»c (numerical explosion).
     - PhÃ¢n tÃ­ch máº«u sá»‘ phÃ¢n rÃ£ bÃ¡n áº©n vÃ´ Ä‘iá»u kiá»‡n $1.0 + \text{EffectiveDrag} \cdot \Delta t \ge 1.0$.
     - TÃ¡i láº­p váº­n tá»‘c tÆ°Æ¡ng Ä‘á»‘i vá»›i dÃ²ng cuá»‘n `AdvectionVelocity`.
  4. **Gáº¯n Node GUID & Pin cho toÃ n bá»™ cÃ´ng thá»©c chÃ­nh cá»§a `SolveForcesAndVelocity`:**
     - Tá»«ng bÆ°á»›c tÃ­nh toÃ¡n (Zero-Guard Mass `14A4F9EF4FFD65FEB13B158D0F04E1AB`, Force Multiply `027607EF490DAA02F1DCB4BCD6B73CA9`, MultiplyAdd Velocity `B49443D44EDD0931608D8DA013599DB3`, Symplectic Position Multiply `9A6C79374D16D6FFDBCDD79E28076A9C` & Add `4187262F48483CA21CF95F9DC5AB96EC`, Clamping `F78F0EB943534F7A900E629209DC2DC7`, MapSet Resets `4902812940E2584F0BDE75AA1467269C` & `59ED6F5D443F2367DBC3D594C4DBD54E`) Ä‘á»u cÃ³ GUID Ä‘á»ƒ phá»¥c vá»¥ truy váº¿t trá»±c tiáº¿p vÃ o file raw dump.
  5. **Quy chuáº©n thá»© tá»± Collision:** ÄÃ£ xÃ³a bá» kháº³ng Ä‘á»‹nh tuyá»‡t Ä‘á»‘i vá» vá»‹ trÃ­ vÃ  cÆ¡ cháº¿ cá»§a `Collision`. Khoanh vÃ¹ng rÃµ Ä‘Ã¢y lÃ  **giáº£ thuyáº¿t ká»¹ thuáº­t Ä‘ang chá» xÃ¡c thá»±c Ä‘á»“ thá»‹ (Unverified Technical Hypothesis)** cho Ä‘áº¿n khi asset `/Niagara/Modules/Collision/Collision` Ä‘Æ°á»£c trÃ­ch xuáº¥t raw graph vÃ  Ä‘á»‘i chiáº¿u chi tiáº¿t.
  6. **PhÃ¢n Ä‘á»‹nh rÃµ ranh giá»›i kiá»ƒm chá»©ng:**
     - Graph Ä‘Ã£ thu tháº­p Ä‘áº§y Ä‘á»§ raw dump: 8/8 scripts.
     - Logic Ä‘Ã£ Ä‘á»‘i chiáº¿u chi tiáº¿t 100% tá»«ng node/pin: `SolveForcesAndVelocity` vÃ  `DragVelocity`.
     - ChÆ°a má»Ÿ rá»™ng sang module khÃ¡c theo Ä‘Ãºng chá»‰ thá»‹.

---

### Äá»£t 11: Kiá»ƒm ToÃ¡n Tá»± Äá»™ng ToÃ n Bá»™ Dáº«n Chá»©ng, Sá»­a Sá»‘ Liá»‡u ChÃ¢n Cáº¯m & Xuáº¥t CitationValidation.json (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T09:06:00+07:00
- **Pháº¡m vi:** Kiá»ƒm toÃ¡n tá»± Ä‘á»™ng toÃ n bá»™ 8 raw JSON files vÃ  53 dáº«n chá»©ng GUID/MD5 trong `Modules/04_SolversAndCollisionModules.md`.
- **Káº¿t quáº£ thá»±c hiá»‡n:**
  1. **ÄÃ­nh chÃ­nh sá»‘ liá»‡u chÃ¢n cáº¯m trá»±c tiáº¿p tá»« JSON:**
     - `DirectionAndLengthSafe`: ÄÃ­nh chÃ­nh chÃ­nh xÃ¡c **36 pins** (thay vÃ¬ 39); MD5: `3649a4aa4ef68a8eb109f5a220ab54a9`.
     - `MultiplyVectorWithQuaternion`: ÄÃ­nh chÃ­nh chÃ­nh xÃ¡c **22 nodes, 72 pins** (thay vÃ¬ 59); MD5: `e598ab69ea76060aeb5c53ee1624624d`.
     - `CentimeterMeterConversion`: ÄÃ­nh chÃ­nh chÃ­nh xÃ¡c **4 nodes, 11 pins** (thay vÃ¬ 10); MD5: `8ca1f32a492d0358368dabd1e9197737`.
  2. **Kiá»ƒm tra vÃ  sá»­a toÃ n bá»™ GUID khÃ´ng khá»›p trong breakdown:**
     - Subroutine `Drag`: Sá»­a thÃ nh GUID `0690C93E434DFF4D84E5E3AB6FFCFD17` (Class: `NiagaraNodeFunctionCall`, FunctionName: `Drag`).
     - Subroutine `Direction and Length Safe` (Clamp Velocity): Sá»­a thÃ nh GUID `E20E210344E7BA06E38022ABA62501C8` (Class: `NiagaraNodeFunctionCall`).
     - Subroutine `Direction and Length Safe 001` (Distance): Sá»­a thÃ nh GUID `8E89CCE143DEBF5C7C2DBDA2A58A812F` (Class: `NiagaraNodeFunctionCall`).
     - Subroutine `Multiply Vector with Quaternion`: Sá»­a thÃ nh GUID `C45BFFCE4566273D82F153B57B20EF7C` (Class: `NiagaraNodeFunctionCall`).
     - Subroutine `Apply Rotation Vector`: Sá»­a thÃ nh GUID `376A6A6A41AFE5A5332DC0806BC3283A` (Class: `NiagaraNodeFunctionCall`).
     - Node `Subtract` tÃ­nh drag delta: Sá»­a thÃ nh GUID `AAF6558E40A31AA00D49D78D6D3E121E` (Class: `NiagaraNodeOp`).
     - Node `Clamp` káº¹p tá»‘c Ä‘á»™: Sá»­a thÃ nh GUID `F78F0EB943534F7A900E629209DC2DC7` (Class: `NiagaraNodeOp`).
     - Node `Multiply` bÆ°á»›c vá»‹ trÃ­ $\vec{V} \cdot \Delta t$: Sá»­a thÃ nh GUID `9A6C79374D16D6FFDBCDD79E28076A9C` (Class: `NiagaraNodeOp`).
     - Node `Add` cáº­p nháº­t vá»‹ trÃ­: Sá»­a thÃ nh GUID `4187262F48483CA21CF95F9DC5AB96EC` (Class: `NiagaraNodeOp`).
     - Node `Map Set` xuáº¥t vá»‹ trÃ­: Sá»­a thÃ nh GUID `FDC50C1D4A5EBD5A63D38A9B8F931DD4` (Class: `NiagaraNodeParameterMapSet`).
     - Node `Add` cá»™ng dá»“n quÃ£ng Ä‘Æ°á»ng: Sá»­a thÃ nh GUID `52A94C0848C740F98ED30BB62751E257` (Class: `NiagaraNodeOp`).
     - Node `Cross` mÃ´-men xoáº¯n: Sá»­a thÃ nh GUID `E8B14D70442E5B5F7B741EA42D2ED003` (Class: `NiagaraNodeOp`).
     - Node `Map Set` dá»n dáº¹p biáº¿n tá»‹nh tiáº¿n: Sá»­a thÃ nh GUID `4902812940E2584F0BDE75AA1467269C` (Class: `NiagaraNodeParameterMapSet`).
     - Node `Map Set` dá»n dáº¹p biáº¿n xoay: Sá»­a thÃ nh GUID `59ED6F5D443F2367DBC3D594C4DBD54E` (Class: `NiagaraNodeParameterMapSet`).
     - Node `Map Set` ghi nháº­n cá» xoay: Sá»­a thÃ nh GUID `FAD57B5F48C3746AA5B26181809710B9` (Class: `NiagaraNodeParameterMapSet`).
  3. **Xuáº¥t báº£n bÃ¡o cÃ¡o kiá»ƒm toÃ¡n tá»± Ä‘á»™ng `CitationValidation.json`:**
     - Tá»•ng sá»‘ dáº«n chá»©ng kiá»ƒm tra: 60 citations.
     - Sá»‘ dáº«n chá»©ng Ä‘áº¡t (PASS): 60/60 (100%).
     - Sá»‘ dáº«n chá»©ng lá»—i (FAIL): 0.
     - Sá»‘ module chÆ°a xÃ¡c minh: 2 (`Collision` vÃ  `KillParticles` - giá»¯ nguyÃªn `graph_unverified`).
     - Gáº¯n Ä‘áº§y Ä‘á»§ `graph_fingerprint_md5` cho tá»«ng citation Ä‘á»ƒ ngÄƒn cháº·n hiá»‡n tÆ°á»£ng trá»™n láº«n snapshot.

---

### Äá»£t 12: Kiá»ƒm Chá»©ng Ngá»¯ NghÄ©a ToÃ n Diá»‡n (Semantic Verification) & Thiáº¿t Láº­p Script Tá»± Äá»™ng TÃ¡i Sá»­ Dá»¥ng (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T09:30:00+07:00
- **Pháº¡m vi:** Kiá»ƒm tra sÃ¢u toÃ n bá»™ chÃ¢n cáº¯m (pins), giÃ¡ trá»‹ máº·c Ä‘á»‹nh (defaults) vÃ  liÃªn káº¿t dÃ¢y (links) cho 5 cá»¥m logic trá»ng yáº¿u cá»§a `SolveForcesAndVelocity` vÃ  `DragVelocity`.
- **Káº¿t quáº£ thá»±c hiá»‡n:**
  1. **Khung kiá»ƒm toÃ¡n 3 táº§ng Ä‘á»™c láº­p (Multi-Tier Auditing Framework):**
     - **Tier 1 - Citation Identity Pass:** 60/60 Citations PASS (100% GUID, Class, Title, MD5 Fingerprint khá»›p chÃ­nh xÃ¡c).
     - **Tier 2 - Semantic Verification:** 5/5 Suites, 28/28 Assertions PASS (100% pin-to-pin dataflow, literal defaults vÃ  toÃ¡n tá»­ sá»‘ há»c pháº£n Ã¡nh Ä‘Ãºng cÃ´ng thá»©c váº­t lÃ½).
     - **Tier 3 - Runtime Verification:** 0/1 Tests (Tráº¡ng thÃ¡i giá»¯ nguyÃªn á»Ÿ má»©c 0, chÆ°a nÃ¢ng háº¡ng khi chÆ°a cÃ³ live telemetry).
  2. **Chi tiáº¿t 5 bá»™ kiá»ƒm tra ngá»¯ nghÄ©a (5 Semantic Suites):**
     - **`mass_guard` (6 assertions):** XÃ¡c nháº­n Node `Max` (`14A4F9EF...`) Pin B mang giÃ¡ trá»‹ máº·c Ä‘á»‹nh literal `'0.000001'` ($\epsilon = 10^{-6}$), káº¿t ná»‘i sang `Reciprocal` (`4BBE89B7...`), nhÃ¢n ngoáº¡i lá»±c sinh gia tá»‘c qua `Multiply` (`027607EF...`), vÃ  tÃ­ch phÃ¢n váº­n tá»‘c tá»©c thá»i qua `MultiplyAdd` (`B49443D4...`) ghi vÃ o `AE3667BB...:Output.Module.Velocity`.
     - **`drag_ignore_mass` (6 assertions):** XÃ¡c nháº­n trong `DragVelocity`, Node `Select` (`61E9E7FB...`) ráº½ nhÃ¡nh theo cá» `IgnoreMass`, Ä‘á»™ lá»›n cáº£n Ä‘Æ°á»£c káº¹p dÆ°á»›i $\ge 0.0$ qua `Max` (`0E08C2ED...`), máº«u sá»‘ phÃ¢n rÃ£ mang literal máº·c Ä‘á»‹nh `'1.000000'` qua `Add` (`E6A67973...`), váº­n tá»‘c tÆ°Æ¡ng Ä‘á»‘i sau khi chia Ä‘Æ°á»£c bÃ¹ hoÃ n lÆ°u lÆ°á»£ng dÃ²ng cuá»‘n `AdvectionVelocity`.
     - **`position_update_from_final_velocity` (5 assertions):** XÃ¡c nháº­n Ä‘á»“ thá»‹ thá»±c hiá»‡n tuáº§n tá»±: Ngoáº¡i lá»±c $\to$ Lá»±c cáº£n $\to$ Káº¹p tá»‘c Ä‘á»™ (`Clamp Velocity` `7FD4C920...`) $\to$ Giá»›i háº¡n gia tá»‘c (`Limit Acceleration` `2F6117C9...`) $\to$ MapGet `9F3D60AD...` Ä‘á»c váº­n tá»‘c háº¡ lÆ°u sau káº¹p $\to$ nhÃ¢n $\Delta t$ $\to$ cá»™ng vá»‹ trÃ­ cÅ© $\to$ Ä‘iá»u khiá»ƒn ghi cÃ³ Ä‘iá»u kiá»‡n vÃ o `Particles.Position` qua Node `If` (`F132BBAC...`).
     - **`force_and_drag_resets` (5 assertions):** XÃ¡c nháº­n hai node `If` (`A4ABF20C...` cho tá»‹nh tiáº¿n vÃ  `166F82B5...` cho xoay) cÃ³ chÃ¢n True khÃ´ng ná»‘i dÃ¢y (nháº­n máº·c Ä‘á»‹nh lÃ  vector vÃ  sá»‘ 0), chÃ¢n False báº£o lÆ°u giÃ¡ trá»‹ cÅ©, vÃ  ghi Ä‘Ã¨ dá»n dáº¹p biáº¿n qua MapSet `49028129...` vÃ  `59ED6F5D...`. Cá» `Transient.HasAppliedRotationalSolver` Ä‘Æ°á»£c ghi qua MapSet `FAD57B5F...`.
     - **`static_switches` (6 assertions):** XÃ¡c nháº­n 6 node Static Switch (`2F6117C9...`, `7FD4C920...`, `6FDF2CFD...`, `0ADA7F8B...`, `CE392D39...`, `9CB74709...`) cÃ³ chÃ¢n cáº¯m Ä‘áº§u vÃ o True/False vÃ  Ä‘á»‹nh tuyáº¿n ParameterMap chÃ­nh xÃ¡c.
  3. **LÆ°u trá»¯ script kiá»ƒm tra tÃ¡i sá»­ dá»¥ng (Reusable Test Script):**
     - LÆ°u trá»¯ vÄ©nh viá»…n táº¡i `Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/Scripts/audit_graph_semantics.py`.
     - Cháº¡y qua wrapper Ä‘Æ°á»£c cáº¥p phÃ©p an toÃ n: `python simple_mcp_test.py`.
     - ToÃ n bá»™ sá»‘ liá»‡u vÃ  bÃ¡o cÃ¡o JSON Ä‘Æ°á»£c tÃ­nh toÃ¡n trá»±c tiáº¿p tá»« cÃ¡c file raw dump, sáºµn sÃ ng má»Ÿ rá»™ng cho module `Collision` á»Ÿ cÃ¡c Ä‘á»£t tiáº¿p theo.

---

### Äá»£t 13: BÃ³c TÃ¡ch Module Collision & KhÃ©p KÃ­n CÃ¢y Phá»¥ Thuá»™c 27 Scripts (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T10:15:00+07:00
- **Pháº¡m vi:** BÃ³c tÃ¡ch sÃ¢u Ä‘á»“ thá»‹ `Collision` vÃ  `CollisionQueryAndResponse`, thu tháº­p toÃ n bá»™ 26 scripts phá»¥ thuá»™c qua thuáº­t toÃ¡n BFS Ä‘á»‡ quy (`missing == 0`).
- **Káº¿t quáº£ thá»±c hiá»‡n:**
  - 6 suites kiá»ƒm tra cáº¥u trÃºc Collision (26 assertions: `collision_detection`, `collision_restitution`, `collision_friction`, `collision_penetration_and_velocity_replacement`, `collision_counters_and_resting`, `collision_rotational_roll`).
  - Siáº¿t cháº·t CR-01 (`Dot` `0D067391...`) vÃ  CR-03 (`Subtract` `96B7FA81...`).

---

### Äá»£t 14: BÃ³c TÃ¡ch Module KillParticles & Äá»“ng Bá»™ GUID (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T10:50:00+07:00
- **Pháº¡m vi:** BÃ³c tÃ¡ch `KillParticles`, Ä‘á»“ng bá»™ GUID tá»« raw dump, tÃ¡ch biá»‡t cÆ¡ cháº¿ boolean `Alive` khá»i suy diá»…n compaction/VRAM chÆ°a kiá»ƒm chá»©ng.
- **Káº¿t quáº£ thá»±c hiá»‡n:** Suite 12 `kill_particles_logic` (5 assertions PASS).

---

### Äá»£t 15: BÃ³c TÃ¡ch Module InitializeParticle V2 (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T11:20:00+07:00
- **Pháº¡m vi:** Thu tháº­p 9 raw dumps, kiá»ƒm tra chá»n lá»c 7 nhÃ³m nhÃ¡nh ráº½ trá»ng yáº¿u (Lifetime, Color, Sprite Size, Mesh Scale, Mass, Position, Ribbon Facing).
- **Káº¿t quáº£ thá»±c hiá»‡n:** Suite 13 `initialize_particle_logic` (8 assertions PASS).

---

### Äá»£t 16: BÃ³c TÃ¡ch Module ShapeLocation V2 (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T12:00:00+07:00
- **Pháº¡m vi:** Thu tháº­p 24 raw dumps cho cÃ¢y ShapeLocation. Chá»©ng minh chuá»—i toÃ¡n tá»­ Sphere surface/volume sampling qua `Pow` $u^{1/3}$ vÃ  LocalSpace/OwnerScale transform.
- **Káº¿t quáº£ thá»±c hiá»‡n:** Suite 14 `shape_location_logic` (11 assertions PASS).

---

### Äá»£t 17: BÃ³c TÃ¡ch SpawnBurst & SpawnRate, Bá»• Sung Negative Tests, Äá»“ng Bá»™ Inventory & Coverage (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T13:05:00+07:00 (Cáº­p nháº­t 15:05:00)
- **Pháº¡m vi:** 
  - KhÃ©p kÃ­n toÃ n bá»™ Ä‘á»“ thá»‹ `SpawnBurst_Instantaneous` vÃ  `SpawnRate` (57 raw dumps toÃ n cÃ¢y trÃªn Ä‘Ä©a, 100% `nodes_truncated: false`).
  - Kiá»ƒm tra sÃ¢u chuá»—i upstream Multiply `8576858C` (operator, hai nguá»“n input `Local.Module.SpawnRate` & If `float`, link tá»›i `MultiplyAdd 0C7683B3:A`).
  - Má»Ÿ rá»™ng bá»™ Mutation & Negative Tests (Suite 17, 17 assertions `NEG-01` Ä‘áº¿n `NEG-17`) chá»©ng minh tÃ­nh nháº¡y lá»—i vÃ  chá»‘ng vacuous pass khi ngáº¯t link hoáº·c Ä‘á»•i toÃ¡n tá»­.
  - Äá»‘i chiáº¿u tráº¡ng thÃ¡i `explained` cá»§a 7 module vá»›i báº±ng chá»©ng thá»±c nghiá»‡m (raw dump khÃ´ng bá»‹ cáº¯t cá»¥t, 100% assertion suites PASS, vÃ  file tÃ i liá»‡u breakdown tá»“n táº¡i) thay vÃ¬ chá»‰ tin vÃ o nhÃ£n khai bÃ¡o.
  - Sinh Ä‘á»™ng `unverified_modules_scope` tá»« `Inventory.json`: 6 native modules giá»¯ `graph_unverified` do xÃ¡c nháº­n thiáº¿u raw dump; 0 unverified module trong 2 tÃ i liá»‡u Ä‘Ã£ kiá»ƒm toÃ¡n (02 vÃ  04).
  - Äá»“ng bá»™ `Coverage.md` vá»›i `Inventory.json`: 17 `explained`, 4 `inspected`, 9 `graph_unverified`, 0 `runtime_verified`.
- **Káº¿t quáº£ thá»±c hiá»‡n:**
  - Tier 1: 188/188 Citations PASS (100%).
  - Tier 2: 103/103 Targeted Structural & Mutation Assertions PASS across 17 suites (100%).
  - Tier 3: 0/1 Runtime Verification (giá»¯ nguyÃªn strictly 0 do chÆ°a káº¿t ná»‘i telemetry PIE).
  - Xuáº¥t báº£n tá»± Ä‘á»™ng táº¡i `Evidence/CitationValidation.json`.

---

### Äá»£t 18: Tá»± Äá»™ng HÃ³a Kiá»ƒm Thá»­ Há»“i Quy Äá»™t Biáº¿n Bá»™ Nhá»› & Sinh Äá»™ng ToÃ n Pháº§n Pháº¡m Vi Scope (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T15:35:00+07:00
- **Pháº¡m vi & Thay Ä‘á»•i:**
  - Loáº¡i bá» hoÃ n toÃ n chuá»—i tÄ©nh `"0 unverified modules in audited documents"`. TÃ­nh sá»‘ lÆ°á»£ng module chÆ°a xÃ¡c minh trong `audited_documents` (`audited_documents_unverified_count`) hoÃ n toÃ n Ä‘á»™ng tá»« `module_evidence_contract` vÃ  káº¿t quáº£ kiá»ƒm tra báº±ng chá»©ng thá»±c nghiá»‡m cá»§a tá»«ng suite.
  - Sinh toÃ n bá»™ chuá»—i mÃ´ táº£ `unverified_modules_scope` Ä‘á»™ng theo Ä‘iá»u kiá»‡n thá»±c táº¿: náº¿u cÃ³ module trong audited documents tháº¥t báº¡i kiá»ƒm tra thÃ¬ nÃªu Ä‘Ã­ch danh tÃªn module vÃ  sá»‘ lÆ°á»£ng unverified, khÃ´ng tá»± Ä‘á»™ng tuyÃªn bá»‘ 0 unverified.
  - TÃ­ch há»£p chu trÃ¬nh **Automated In-Memory Regression Test** cháº¡y tá»± Ä‘á»™ng trÆ°á»›c khi xuáº¥t bÃ¡o cÃ¡o:
    1. *Baseline Test:* XÃ¡c nháº­n 7 explained, 6 unverified toÃ n Inventory, 0 unverified trong hai tÃ i liá»‡u Ä‘ang audit, `audit_verdict = CITATION_AND_STRUCTURAL_ASSERTIONS_VERIFIED`.
    2. *Fault Injection Test:* Ngáº¯t Pin A cá»§a Multiply `8576858C` trong báº£n sao bá»™ nhá»› (`copy.deepcopy`): `SR-03` láº­p tá»©c FAIL, `audit_verdict = AUDIT_FAILED`, phÃ¢n loáº¡i 6 explained, 7 unverified toÃ n Inventory, 1 unverified trong hai tÃ i liá»‡u Ä‘ang audit (`["SpawnRate"]`), vÃ  chuá»—i `unverified_modules_scope` nÃªu Ä‘Ã­ch danh `SpawnRate`.
  - QuÃ¡ trÃ¬nh fault injection tuyá»‡t Ä‘á»‘i chá»‰ thá»±c hiá»‡n trÃªn RAM (`copy.deepcopy`), khÃ´ng sá»­a file raw dump trÃªn Ä‘Ä©a vÃ  khÃ´ng cháº¡m vÃ o uasset UE.
- **Káº¿t quáº£ thá»±c hiá»‡n:**
  - Automated Regression Test: Baseline [PASS], Fault Injection [PASS].
  - Tier 1: 188/188 Citations PASS (100%).
  - Tier 2: 103/103 Structural Assertions PASS (100%).
  - Tier 3: 0/1 Runtime Verification (giá»¯ nguyÃªn strictly 0).
  - Äá»“ng bá»™ `CitationValidation.json`, `EvidenceSummary.md`, `Coverage.md`, `Progress.md`.

---

### Äá»£t 19: BÃ³c TÃ¡ch Module GravityForce, Siáº¿t Cháº·t PhÃ¢n NhÃ¡nh Switch & Chuáº©n HÃ³a Giáº£i TÃ­ch Váº­t LÃ½ (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T19:15:00+07:00 (Cáº­p nháº­t hoÃ n thiá»‡n 20:00:00)
- **Pháº¡m vi & Thay Ä‘á»•i:**
  - Káº¿t ná»‘i live session Unreal Editor: PID `46968`, Port `19090`, Engine `5.8.3-58210709+++UE5+Release-5.8`, Project dir `D:/01_Work_Projects/ExampleProject/`.
  - Tra cá»©u AssetRegistry tÃ¬m Ä‘Ãºng path: `/Niagara/Modules/Update/Forces/GravityForce.GravityForce`.
  - Dump raw graph khÃ´ng cáº¯t cá»¥t (`nodes_truncated: false`, 13 nodes, 50 pins, MD5 `84aed70253070446ea209a2c2e9849f4`).
  - KhÃ©p kÃ­n Ä‘á»‡ quy `called_scripts`: `GravityForce` -> `TransformVector` -> `TransformBase` (100% `missing == 0`, tá»•ng 58 raw dumps trÃªn Ä‘Ä©a).
  - PhÃ¢n tÃ­ch cÆ¡ cháº¿ ká»¹ thuáº­t trong `03_VelocityAndForcesModules.md`: 
    + PhÃ¢n Ä‘á»‹nh Ä‘Æ¡n vá»‹ váº­t lÃ½: Do `Gravity` dÃ¹ng $\text{cm/s}^2$ vÃ  `Mass` dÃ¹ng $\text{kg}$, $m \cdot \vec{g}$ mang Ä‘Æ¡n vá»‹ $\text{kg} \cdot \text{cm/s}^2$ ($= 10^{-2}\text{ N}$), khÃ´ng pháº£i Newton SI khi thiáº¿u há»‡ sá»‘ chuyá»ƒn Ä‘á»•i $0.01$.
    + CÃ´ng thá»©c gia tá»‘c táº¡i Solver: $\vec{a}_{\text{gravity}} = \frac{m \cdot \vec{g}}{\max(m, 10^{-6})}$. PhÃ¢n tÃ­ch Ä‘áº¡i sá»‘ trÃªn Ä‘á»“ thá»‹ tÄ©nh (khÃ´ng suy rá»™ng cho Mass Ã¢m): vá»›i $m \ge \epsilon = 10^{-6}\text{ kg}$ thÃ¬ $\vec{a}_{\text{gravity}} = \vec{g}$; vá»›i $0 < m < \epsilon$ thÃ¬ $\vec{a}_{\text{gravity}} = \left(\frac{m}{\epsilon}\right)\vec{g}$, khÃ´ng báº±ng $0$; vá»›i $m = 0$ thÃ¬ $\vec{a}_{\text{gravity}} = \vec{0}$.
    + PhÃ¢n biá»‡t Asset Script Usage (`Module` - `ENiagaraScriptUsage::Module`) vá»›i stage mÃ´ phá»ng (`Particle Update`).
    + PhÃ¢n tÃ­ch thá»© tá»± ngÄƒn xáº¿p: Ä‘áº·t sau Solver lÃ m bá» lá»¡ bÆ°á»›c tÃ­ch phÃ¢n trong cÃ¹ng tick mÃ´ phá»ng; viá»‡c cÃ³ Ä‘Æ°á»£c báº£o lÆ°u sang tick sau hay khÃ´ng phá»¥ thuá»™c vÃ o vÃ²ng Ä‘á»i bá»™ Ä‘á»‡m `Transient` giá»¯a cÃ¡c frame á»Ÿ runtime C++ (Ä‘á»“ thá»‹ tÄ©nh khÃ´ng chá»©ng minh viá»‡c báº£o lÆ°u nÃ y).
  - Siáº¿t cháº·t kiá»ƒm toÃ¡n máº¡ng Static Switch GF-03:
    + Kiá»ƒm tra tÆ°á»ng minh tá»«ng pin input/output cá»§a 3 static switches (`623660BE`, `AB5C8880`, `03DAFB0F`) vÃ  switch nguá»“n `15835DB8`.
    + Chá»©ng minh nhÃ¡nh Simulation/World/Local vÃ  `Emitter.LocalSpace` chá»n Ä‘Ãºng vector gá»‘c (`Multiply 7485DA0A:Result`) hoáº·c vector biáº¿n Ä‘á»•i (`NF Transform Vector 21A1B375:OutVector`).
    + XÃ¡c nháº­n cÃ¡c chÃ¢n `Destination Space` ('Simulation') vÃ  `Apply Scale` ('false') lÃ  unlinked trÆ°á»›c khi láº¥y default lÃ m giÃ¡ trá»‹ hiá»‡u lá»±c.
    + Bá»• sung 9 negative mutation tests (`NEG-22` Ä‘áº¿n `NEG-30`) vÃ o Suite 17 (tá»•ng Suite 17: 30 negative assertions) ngáº¯t tá»«ng nhÃ¡nh vÃ  cáº¯m link giáº£, Ä‘áº£m báº£o GF-03 báº¯t buá»™c FAIL khi cÃ³ Ä‘á»™t biáº¿n.
  - Cáº­p nháº­t regression test Ä‘á»™ng: kiá»ƒm tra Ä‘á»™ chÃªnh lá»‡ch `base_exp - 1` vÃ  `base_unv + 1` trÃªn báº£n sao bá»™ nhá»›.
  - Äá»“ng bá»™ `Inventory.json` (18 explained, 8 graph_unverified), `03_VelocityAndForcesModules.md`, `Coverage.md`, `EvidenceSummary.md`, `CitationValidation.json`.
- **Káº¿t quáº£ thá»±c hiá»‡n:**
  - Automated Regression Test: Baseline [PASS], Fault Injection [PASS].
  - Tier 1: 201/201 Citations PASS (100%).
  - Tier 2: 120/120 Structural Assertions PASS across 18 suites (100%).
  - Tier 3: 0/1 Runtime Verification (giá»¯ nguyÃªn strictly 0 do chÆ°a káº¿t ná»‘i telemetry PIE).
  - BÃ¡o cÃ¡o kiá»ƒm toÃ¡n cáº­p nháº­t Ä‘áº§y Ä‘á»§ táº¡i `Evidence/CitationValidation.json`.

---

### Äá»£t 20: BÃ³c TÃ¡ch Module Drag, Siáº¿t Cháº·t DR-03 & Chuáº©n HÃ³a Giáº£i TÃ­ch Lá»±c Cáº£n (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T20:30:00+07:00 (HoÃ n thiá»‡n siáº¿t cháº·t 21:50:00)
- **Pháº¡m vi & Thay Ä‘á»•i:**
  - Káº¿t ná»‘i live session Unreal Editor: Session `ExampleProject:10008:http://127.0.0.1:19090/mcp`, Engine `5.8.3-58210709+++UE5+Release-5.8`, Project dir `D:/01_Work_Projects/ExampleProject/`.
  - Tra cá»©u AssetRegistry tÃ¬m Ä‘Ãºng object path: `/Niagara/Modules/Update/Forces/Drag.Drag` (Package `/Niagara/Modules/Update/Forces/Drag`, Class `/Script/Niagara.NiagaraScript`).
  - Dump raw graph khÃ´ng cáº¯t cá»¥t (`nodes_truncated: false`, 20 nodes, 60 pins, 0 custom HLSL, MD5 `552b695d1367b922c787007e0b05eafb`).
  - KhÃ©p kÃ­n phá»¥ thuá»™c tá»± thÃ¢n: `called_scripts: []` (100% `missing == 0`, tá»•ng 59 raw dumps trÃªn Ä‘Ä©a).
  - PhÃ¢n tÃ­ch cÆ¡ cháº¿ ká»¹ thuáº­t vÃ  chuáº©n hÃ³a trong `03_VelocityAndForcesModules.md`:
    + Báº£n cháº¥t Coefficient Accumulator: Module `Drag` KHÃ”NG tá»± tÃ­nh lá»±c cáº£n $\vec{F} = -C_d \vec{v}$, khÃ´ng Ä‘á»c `Particles.Velocity`, khÃ´ng Ä‘á»c `Engine.DeltaTime`, khÃ´ng chia Mass vÃ  khÃ´ng trá»« váº­n tá»‘c háº¡t.
    + Linear Drag: MapGet `B47EA575...` Ä‘á»c `Module.Drag` (unlinked literal `'1.000000'`) vÃ  `Transient.PhysicsDrag` (unlinked literal `'0.000000'`), cá»™ng dá»“n qua Add `6CDE3891...`, ráº½ nhÃ¡nh qua Static Switch `2CB7B95E...` (Use Linear Drag), ghi vÃ o `Transient.PhysicsDrag` qua MapSet `AAF4A4F3...`.
    + Rotational Drag: MapGet `133AD5C7...` Ä‘á»c `Module.Rotational Drag` (unlinked literal `'1.000000'`), nhÃ¢n khuáº¿ch Ä‘áº¡i $\times 100.0$ qua Multiply `BD77F84C...`, cá»™ng vá»›i `Transient.PhysicsRotationalDrag` qua Add `DE65D050...`, ráº½ nhÃ¡nh qua Static Switch `D6FC1819...` (Use Rotational Drag), nhÃ¢n vá»›i há»‡ sá»‘ háº±ng sá»‘ quan sÃ¡t Ä‘Æ°á»£c `0.010000` qua Multiply `30203C1E...` (ngoÃ i comment *"cm"*, Ã½ nghÄ©a Ä‘Æ¡n vá»‹ chÆ°a Ä‘Æ°á»£c chá»©ng minh do thiáº¿u nguá»“n xÃ¡c thá»±c). Káº¿t quáº£ Ä‘áº¡i sá»‘ cá»§a switch: True cho $D_{\text{out}} = D_{\text{module}} + 0.01 \cdot D_{\text{prev}}$, False cho $D_{\text{out}} = 0.01 \cdot D_{\text{prev}}$ (nhÃ¡nh False chá»‰ giá»¯ $D_{\text{prev}}$ trÆ°á»›c phÃ©p nhÃ¢n, khÃ´ng báº£o toÃ n giÃ¡ trá»‹ $D_{\text{prev}}$ ban Ä‘áº§u; Ä‘á»“ thá»‹ chá»‰ pháº£n Ã¡nh cáº¥u trÃºc ná»‘i dÃ¢y thá»±c táº¿, khÃ´ng suy Ä‘oÃ¡n chá»§ Ã½ thiáº¿t káº¿ hay bug Ä‘Ã£ xÃ¡c nháº­n khi chÆ°a cÃ³ báº±ng chá»©ng). MapSet `E7E88162...` cam káº¿t ghi `Transient.PhysicsRotationalDrag`.
    + Ignore Mass: MapGet `3B438B7D...` Ä‘á»c `Module.Ignore Mass` (unlinked literal `'true'`), ghi vÃ o `Transient.DragIgnoreMass` qua MapSet `8B8972B0...` ná»‘i ra `Output Module B70EDAEE...:OutputMap`.
    + PhÃ¢n Ä‘á»‹nh vá»›i Solver & Äá»™ng há»c suy giáº£m: Viá»‡c suy giáº£m váº­n tá»‘c háº¡t diá»…n ra hoÃ n toÃ n táº¡i subroutine `DragVelocity` cá»§a `SolveForcesAndVelocity` theo dáº¡ng Euler áº©n $\vec{V}_{\text{new}} = \frac{\vec{V} - \vec{V}_{\text{advection}}}{1.0 + \text{EffectiveDrag} \cdot \Delta t} + \vec{V}_{\text{advection}}$. Vá»›i $\vec{V}_{\text{advection}}$ cá»‘ Ä‘á»‹nh vÃ  $\text{EffectiveDrag} > 0$, $\vec{V} \to \vec{V}_{\text{advection}}$ (chá»‰ vá» $\vec{0}$ náº¿u $\vec{V}_{\text{advection}} = \vec{0}$). Giá»›i háº¡n káº¿t luáº­n á»•n Ä‘á»‹nh vÃ o riÃªng bÆ°á»›c damping tuyáº¿n tÃ­nh vá»›i dá»¯ liá»‡u Ä‘áº§u vÃ o há»¯u háº¡n, $\text{EffectiveDrag} \ge 0, \Delta t \ge 0$; khÃ´ng suy rá»™ng thÃ nh toÃ n bá»™ simulation "khÃ´ng bao giá» ná»• sá»‘ há»c". Solver reset `Transient.PhysicsDrag = 0.0` á»Ÿ cuá»‘i frame náº¿u báº­t `Write to Intrinsic Properties`.
  - NÃ¢ng cáº¥p vÃ  siáº¿t cháº·t kiá»ƒm toÃ¡n tá»± Ä‘á»™ng trong `audit_graph_semantics.py`:
    + Bá»• sung Suite 19: `drag_logic` (4 assertions `DR-01` Ä‘áº¿n `DR-04`). Siáº¿t cháº·t `DR-03`: kiá»ƒm tra nghiÃªm ngáº·t `class` & `title` cá»§a toÃ n bá»™ 6 nodes, rÃ ng buá»™c liÃªn káº¿t hai chiá»u (bidirectional links) giá»¯a cÃ¡c toÃ¡n tá»­, switch True/False vÃ  MapSet.
    + Bá»• sung 16 negative mutation tests (`NEG-31` Ä‘áº¿n `NEG-46`) vÃ o Suite 17 (tá»•ng Suite 17: 46 negative assertions), bao gá»“m `NEG-39..46` kiá»ƒm Ä‘á»‹nh Ä‘á»™ nháº¡y lá»—i khi Ä‘á»•i title BD77F84C/DE65D050/30203C1E thÃ nh Subtract, ngáº¯t chÃ¢n Switch True, ngáº¯t chÃ¢n Multiply A, hoáº·c ngáº¯t liÃªn káº¿t MapSet.
    + ThÃªm 15 citations cho Drag (tá»•ng Tier 1: 216 citations).
    + Cáº­p nháº­t há»£p Ä‘á»“ng báº±ng chá»©ng `module_evidence_contract` cho `Drag`.
  - Äá»“ng bá»™ `Inventory.json` (chuyá»ƒn `mod_drag` sang `explained`: 19 explained, 4 inspected, 7 graph_unverified), `EvidenceSummary.md`, `Coverage.md`, `CitationValidation.json`.
- **Káº¿t quáº£ thá»±c hiá»‡n:**
  - Automated Regression Test: Baseline [PASS] (9 explained, 4 unverified), Fault Injection [PASS] (8 explained, 5 unverified, SpawnRate flagged).
  - Tier 1: 216/216 Citations PASS (100%).
  - Tier 2: 140/140 Structural Assertions PASS across 19 suites (100%).
  - Tier 3: 0/1 Runtime Verification (giá»¯ nguyÃªn strictly 0 do chÆ°a káº¿t ná»‘i telemetry PIE).
  - BÃ¡o cÃ¡o kiá»ƒm toÃ¡n cáº­p nháº­t Ä‘áº§y Ä‘á»§ táº¡i `Evidence/CitationValidation.json`.

---

### Äá»£t 21: BÃ³c TÃ¡ch Module AddVelocity, KhÃ©p KÃ­n Äá»‡ Quy Phá»¥ Thuá»™c & Kiá»ƒm ToÃ¡n Dual Static Switch (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-02T23:50:00+07:00
- **Pháº¡m vi & Thay Ä‘á»•i:**
  - Káº¿t ná»‘i live session Unreal Editor: Session `ExampleProject:10008:http://127.0.0.1:19090/mcp`, Engine `5.8.3-58210709+++UE5+Release-5.8`, Project dir `D:/01_Work_Projects/ExampleProject/`.
  - Tra cá»©u AssetRegistry tÃ¬m Ä‘Ãºng object path: `/Niagara/Modules/Spawn/Velocity/AddVelocity.AddVelocity` (Package `/Niagara/Modules/Spawn/Velocity/AddVelocity`, Class `/Script/Niagara.NiagaraScript`).
  - Dump raw graph khÃ´ng cáº¯t cá»¥t: `AddVelocity_RawDump.json` (`nodes_truncated: false`, `pins_truncated: false`, 65 nodes, 314 pins, MD5 `f63693455971ad60e61c0dd5b9e6fd0c`).
  - Duyá»‡t Ä‘á»‡ quy toÃ n bá»™ `called_scripts`, bá»• sung dump 3 subroutine má»›i qua live MCP session:
    + `CalculateRandomUnitVector_RawDump.json` (38 nodes, MD5 `712a491d7580423c04367df5d8aa60e3`).
    + `DistanceBasedFalloff_RawDump.json` (16 nodes, MD5 `c1357c324c1ddd0166059f2c5b083600`).
    + `NormalizeDistanceRange_RawDump.json` (14 nodes, MD5 `fe536fa65346ecb7e18d103c76d15d53`).
    KhÃ©p kÃ­n 100% Ä‘á»‡ quy phá»¥ thuá»™c (21 scripts, `missing == 0`, tá»•ng kho lÆ°u trá»¯ tÄƒng tá»« 59 lÃªn 63 raw dumps).
  - PhÃ¢n tÃ­ch cÆ¡ cháº¿ ká»¹ thuáº­t trong `03_VelocityAndForcesModules.md`:
    + Báº£n cháº¥t ADDITIVE: Op Add `43503C5A4CAA49F30B5E1B919BAF89C1` cá»™ng `Local.Module.TransformedVector` trá»±c tiáº¿p vÃ o `Particles.Velocity`, báº£o lÆ°u hoÃ n toÃ n giÃ¡ trá»‹ upstream.
    + ÄÆ¡n vá»‹ & Äá»™c láº­p bÆ°á»›c thá»i gian: ÄÆ¡n vá»‹ $\text{cm/s}$, hoÃ n toÃ n KHÃ”NG Ä‘á»c `Engine.DeltaTime` (Ä‘Ã¢y lÃ  xung váº­n tá»‘c tá»©c thá»i, khÃ´ng pháº£i tÃ­ch phÃ¢n gia tá»‘c) vÃ  KHÃ”NG Ä‘á»c `Particles.Mass`.
    + Kiáº¿n trÃºc Dual Static Switch (Velocity Mode): Switch 1 `976D1DDF...` gom `Linear` vÃ  `In Cone` Ä‘Æ°a qua hÃ m xoay `Transform Stack Rotation 86E076D6`. Switch 2 `CBE89101...` gom vector Ä‘Ã£ xoay vá»›i nhÃ¡nh ly tÃ¢m `From Point` (nhÃ¡nh `From Point` Ä‘i táº¯t khÃ´ng qua xoay vÃ¬ vector hÆ°á»›ng tÃ¢m Ä‘Ã£ Ä‘Æ°á»£c tÃ­nh trá»±c tiáº¿p tá»« vá»‹ trÃ­ háº¡t vÃ  tÃ¢m phÃ¡t xáº¡ trong Simulation Space).
    + CÆ¡ cháº¿ Fallback Vector chá»‘ng chia cho 0: Khi khoáº£ng cÃ¡ch háº¡t tá»›i tÃ¢m $d = 0$ trong cháº¿ Ä‘á»™ `From Point`, Function Call `Calculate Random Unit Vector 0CF57344` cáº¥p vector 3D ngáº«u nhiÃªn lÃ m `Fallback Vector` vÃ o `Distance Based Falloff FF2DFEE8`, loáº¡i bá» triá»‡t Ä‘á»ƒ lá»—i chia cho 0 (`NaN`).
  - Thiáº¿t káº¿ vÃ  siáº¿t cháº·t kiá»ƒm toÃ¡n tá»± Ä‘á»™ng trong `audit_graph_semantics.py`:
    + Bá»• sung Suite 20: `add_velocity_logic` (6 structural assertions `AV-01` Ä‘áº¿n `AV-06`).
    + Bá»• sung 15 negative mutation tests (`NEG-47` Ä‘áº¿n `NEG-61`) vÃ o Suite 17 (tá»•ng Suite 17: 61 negative assertions).
    + ThÃªm 29 citations cho `AddVelocity` vÃ  3 subroutines má»›i (tá»•ng Tier 1: 245 citations).
    + Bá»• sung `"AddVelocity"` vÃ o `module_evidence_contract`.
  - Cáº­p nháº­t vÃ  Ä‘á»“ng bá»™:
    + `Inventory.json`: Chuyá»ƒn `mod_add_velocity` sang `explained`: 20 explained, 4 inspected, 6 graph_unverified, 0 runtime_verified.
    + `Coverage.md`: Cáº­p nháº­t 20 explained, 6 graph_unverified, 245 citations, 161 assertions across 20 suites.
    + `EvidenceSummary.md`: ThÃªm má»¥c 4.15 `AddVelocity`, cáº­p nháº­t tá»•ng 63 raw dumps, cáº­p nháº­t báº£ng Tier 1 & Tier 2, chi tiáº¿t Suite 17 vÃ  Suite 20.
    + `CitationValidation.json`: Sinh láº¡i tá»± Ä‘á»™ng tá»« baseline test.
- **Káº¿t quáº£ thá»±c hiá»‡n:**
  - Automated Regression Test: Baseline [PASS] (10 explained, 3 unverified across Inventory, 0 unverified in audited docs), Fault Injection [PASS] (9 explained, 4 unverified, SpawnRate flagged).
  - Tier 1: 245/245 Citations PASS (100%).
  - Tier 2: 161/161 Structural Assertions PASS across 20 suites (100%).
  - Tier 3: 0/1 Runtime Verification (giá»¯ nguyÃªn strictly 0 do chÆ°a káº¿t ná»‘i telemetry PIE).
  - BÃ¡o cÃ¡o kiá»ƒm toÃ¡n cáº­p nháº­t Ä‘áº§y Ä‘á»§ táº¡i `Evidence/CitationValidation.json`.

---

### Äá»£t 22: Siáº¿t Cháº·t Kiá»ƒm ToÃ¡n Hai Äáº§u LiÃªn Káº¿t, Ãnh Xáº¡ Default Pin Type & Hiá»‡u Chá»‰nh Diá»…n Giáº£i AddVelocity (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T05:50:00+07:00
- **Pháº¡m vi & Thay Ä‘á»•i:**
  - **Bá»• sung kiá»ƒm tra hai Ä‘áº§u liÃªn káº¿t (bidirectional links):**
    + `AV-05`: Pin `A01667F2:A` truy ngÆ°á»£c nguá»“n tÃ­nh tá»‘c Ä‘á»™ From Point qua Select `7F396A7D` (True tá»« range check Select `78BBAAA1`, False tá»« unscaled speed Reroute `191F94E4`).
    + `AV-04`: Pin Select `32475C93:Selector` (Reroute `4360722B`) vÃ  2 input True (Multiply `F1B09EE5:Result`) / False (Reroute `993954E6:OutputPin`).
    + `AV-06`: Pin `86E076D6:Rotation Coordinate Space` vÃ  `86E076D6:Rotation Quaternion`, truy vá» Ä‘Ãºng output MapGet `FDA28B71`.
  - **Bá»• sung 4 Negative Tests má»›i (`NEG-62` Ä‘áº¿n `NEG-65`) vÃ o Suite 17:**
    + `NEG-62`: Ngáº¯t `A01667F2:A` $\to$ `AV-05` FAIL.
    + `NEG-63`: Ngáº¯t `32475C93:Selector` $\to$ `AV-04` FAIL.
    + `NEG-64`: Ngáº¯t `86E076D6:Rotation Coordinate Space` $\to$ `AV-06` FAIL.
    + `NEG-65`: Ngáº¯t `86E076D6:Rotation Quaternion` $\to$ `AV-06` FAIL.
    Tá»•ng sá»‘ negative assertions trong Suite 17 tÄƒng tá»« 61 lÃªn 65; tá»•ng Tier 2 assertions tÄƒng tá»« 161 lÃªn 165 assertions trÃªn 20 suites.
  - **XÃ¡c thá»±c Default Pin & Ghi nháº­n giá»›i háº¡n Raw Dump:** Trong MapGet `FDA28B71`, xÃ¡c minh pin default thÃ´ng qua Ä‘á»‘i chiáº¿u kiá»ƒu dá»¯ liá»‡u (`niagara_type` lÃ  `ENiagaraCoordinateSpace` cho `Module.Rotation Coordinate Space` vÃ  `Quat4f` cho `Module.Rotation Quaternion`), chiá»u chÃ¢n `direction == 'input'`, tráº¡ng thÃ¡i khÃ´ng ná»‘i dÃ¢y (`len(links) == 0`), vÃ  giÃ¡ trá»‹ literal default. NÃªu rÃµ giá»›i háº¡n: raw dump JSON khÃ´ng serialize map C++ `PinOutputToPinDefaultPersistentId`.
  - **Chuáº©n hÃ³a tÃªn tham sá»‘:** Äá»•i `Module.Coordinate Space` thÃ nh `Module.Rotation Coordinate Space` trong `03_VelocityAndForcesModules.md`.
  - **Sá»­a diá»…n giáº£i Ä‘á»™ng há»c thá»i gian:** NÃªu rÃµ `AddVelocity` cá»™ng trá»±c tiáº¿p vector gia lÆ°á»£ng $\Delta \vec{v}$ má»—i láº§n thá»±c thi mÃ  **khÃ´ng tá»± nhÃ¢n `DeltaTime`**. Khi cháº¡y láº·p trong `Particle Update`, Ä‘iá»u nÃ y dáº«n Ä‘áº¿n sá»± phá»¥ thuá»™c vÃ o tá»‘c Ä‘á»™ khung hÃ¬nh (framerate dependent), tá»•ng gia lÆ°á»£ng váº­n tá»‘c má»—i giÃ¢y lÃ  $\Delta \vec{v} \cdot \text{FPS}$. Äá»“ng bá»™ ná»™i dung giá»¯a pháº§n cÆ¡ cháº¿ vÃ  failure modes.
  - **Cháº¡y láº¡i toÃ n bá»™ kiá»ƒm toÃ¡n tá»± Ä‘á»™ng:**
    + Automated Regression Test: Baseline [PASS] (10 explained, 3 unverified across Inventory, 0 unverified in audited docs), Fault Injection [PASS] (9 explained, 4 unverified, SpawnRate flagged).
    + Tier 1: 245/245 Citations PASS (100%).
    + Tier 2: 165/165 Structural Assertions PASS across 20 suites (100%).
    + Tier 3: 0/1 Runtime Verification (giá»¯ strictly 0).
    + Tá»± Ä‘á»™ng cáº­p nháº­t `Evidence/CitationValidation.json`.
- **Dá»«ng láº¡i Ä‘á»‘i chiáº¿u:** HoÃ n táº¥t 6 Ä‘iá»ƒm review cá»§a `AddVelocity`, dá»«ng láº¡i bÃ¡o cÃ¡o Ä‘á»‘i chiáº¿u Ä‘á»™c láº­p, chÆ°a chuyá»ƒn sang `CurlNoiseForce V2`.

---

### Äá»£t 23: BÃ³c TÃ¡ch Module CurlNoiseForce V2, KhÃ©p KÃ­n CÃ¢y PhÃ¢n Cáº¥p Äá»‡ Quy & Kiá»ƒm ToÃ¡n PhÃ¢n Ká»³ / Cháº¥t LÆ°á»£ng (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T06:40:00+07:00
- **Pháº¡m vi & Thay Ä‘á»•i:**
  - **Live MCP Session & Asset Verification:**
    + Session ID: `ExampleProject:10008:http://127.0.0.1:19090/mcp`
    + Engine Version: `5.8.3-58210709+++UE5+Release-5.8`
    + Project Dir: `D:/01_Work_Projects/ExampleProject/`
    + Canonical Object Path: `/Niagara/Modules/Update/Forces/V2/CurlNoiseForce.CurlNoiseForce`
    + Asset Path: `Engine/Plugins/FX/Niagara/Content/Modules/Update/Forces/V2/CurlNoiseForce.uasset`
  - **Dump Raw Graph & KhÃ©p KÃ­n Äá»‡ Quy Phá»¥ Thuá»™c (`missing == 0`):**
    + Dump root module: `CurlNoiseForce_RawDump.json` (133 nodes, 488 pins, MD5 `46e6faba627999dd9e5caeddd2131af9`, `nodes_truncated: false`, `pins_truncated: false`).
    + Bá»• sung dump 2 called scripts con qua live MCP session: `ConeMask_RawDump.json` (33 nodes, MD5 `32abc611dc94c11bb6e212dabbe1ec4e`) vÃ  `FindAngleBetweenVectors_RawDump.json` (6 nodes, MD5 `0e6d1a1661efb4c1c947c4508abe633a`).
    + KhÃ©p kÃ­n toÃ n bá»™ 10 scripts trong cÃ¢y closure: 100% `nodes_truncated: false`, `pins_truncated: false`, `missing == 0`. Tá»•ng kho lÆ°u trá»¯ tÄƒng tá»« 63 lÃªn 66 raw dumps.
  - **PhÃ¢n TÃ­ch C++ Source & Báº£n Cháº¥t Váº­t LÃ½ / ToÃ¡n Há»c (Graph-Grounded):**
    + Äá»‘i chiáº¿u mÃ£ nguá»“n C++ `NiagaraDataInterfaceCurlNoise.h/.cpp`: HÃ m `SampleNoiseField` Ä‘Ã¡nh giÃ¡ giáº£i tÃ­ch ma tráº­n Ä‘áº¡o hÃ m Jacobi $J = \text{JacobianSimplex\_ALU}(\vec{x} + \vec{O}_{\text{seed}})$ vÃ  trÃ­ch xuáº¥t $\text{curl} = (J_{12}-J_{21}, J_{20}-J_{02}, J_{01}-J_{10})$.
    + XÃ¡c minh táº¡i sao trÆ°á»ng curl trong Niagara khÃ´ng divergence-free tuyá»‡t Ä‘á»‘i:
      1. Op Clamp `263DD74D` káº¹p phi tuyáº¿n tÃ­nh Ä‘á»™ dÃ i $\le 1.0$ lÃ m biáº¿n dáº¡ng gradient khÃ´ng gian khi $\lVert \vec{v} \rVert > 1.0$.
      2. NhÃ¢n máº·t náº¡ khÃ´ng gian `ConeMask` táº¡o ra $\nabla \cdot (f\vec{v}) = \nabla f \cdot \vec{v} \neq 0$ táº¡i ranh giá»›i nÃ³n.
      3. PhÃ©p cá»™ng vector Ä‘á»™ lá»‡ch `Bias Noise Field`.
      4. Cháº¿ Ä‘á»™ Baked (`Low`, `Medium`, `High`) láº¥y máº«u tá»« texture 3D rá»i ráº¡c $16^3, 32^3, 64^3$ (`TilingCurl`) qua ná»™i suy tam tuyáº¿n gÃ¢y sai sá»‘ rá»i ráº¡c hÃ³a.
    + Táº§n sá»‘ khÃ´ng gian: PhÃ©p chia qua Op Divide `CD40DE3F` vá»›i pin B nháº­n unlinked literal default `'1000.000000'` ($\text{Noise Frequency} / 1000.0$).
    + LÆ°á»›i Baked: NhÃ¢n vá»›i literal default `'125.000000'` (Op Multiply `6A8294BD`) trÆ°á»›c khi gá»i Data Interface `VectorField`.
    + ÄÆ¡n vá»‹ & Quan há»‡ Solver: Lá»±c xoÃ¡y $\vec{F}_{\text{curl}}$ ghi vÃ o `Transient.PhysicsForce` ($\text{kg} \cdot \text{cm/s}^2$) qua Static Switch `BF48A876` (Write to Intrinsic Parameters), khÃ´ng tá»± nhÃ¢n `DeltaTime` vÃ  khÃ´ng chia `Mass`. Solver `SolveForcesAndVelocity` chá»‹u trÃ¡ch nhiá»‡m chia $\max(m, \epsilon)$ vÃ  tÃ­ch phÃ¢n $\vec{a} \cdot \Delta t$.
  - **Kiá»ƒm ToÃ¡n Tá»± Äá»™ng & Äá»™ Nháº¡y Äá»™t Biáº¿n:**
    + Bá»• sung Suite 21 `curl_noise_force_logic` (5 structural assertions: `CNF-01` Ä‘áº¿n `CNF-05`) kiá»ƒm tra toÃ¡n tá»­, liÃªn káº¿t hai Ä‘áº§u, 4 nhÃ¡nh cháº¥t lÆ°á»£ng, chuá»—i biáº¿n Ä‘á»•i tá»a Ä‘á»™, phÃ©p chia táº§n sá»‘ $/ 1000.0$, Pan Noise, Bias Noise vÃ  ConeMask.
    + Bá»• sung 9 negative mutation tests (`NEG-66` Ä‘áº¿n `NEG-74`) vÃ o Suite 17 (tá»•ng Suite 17: 74 negative assertions).
    + ThÃªm 29 citations má»›i cho `CurlNoiseForce` vÃ  2 subroutines má»›i vÃ o `citations_data` (tá»•ng Tier 1: 274 citations).
    + Bá»• sung `"CurlNoiseForce V2"` vÃ o `module_evidence_contract`.
  - **Äá»“ng Bá»™ Há»‡ Thá»‘ng TÃ i Liá»‡u:**
    + `Inventory.json`: Chuyá»ƒn `mod_curl_noise_force_v2` sang `explained`: 21 explained, 4 inspected, 5 graph_unverified, 0 runtime_verified.
    + `03_VelocityAndForcesModules.md`: Viáº¿t láº¡i hoÃ n chá»‰nh Má»¥c 4 `Curl Noise Force V2` vá»›i bÃ³c tÃ¡ch toÃ¡n há»c, 4 cáº¥p cháº¥t lÆ°á»£ng, chuá»—i biáº¿n Ä‘á»•i khÃ´ng gian, phÃ¢n tÃ­ch phÃ¢n ká»³, quan há»‡ Solver, vÃ  failure modes.
    + `Coverage.md`: Cáº­p nháº­t 21 explained, 5 graph_unverified, 274 citations, 179 assertions across 21 suites.
    + `EvidenceSummary.md`: ThÃªm má»¥c 4.16 `CurlNoiseForce V2`, cáº­p nháº­t 66 raw dumps, báº£ng Tier 1 & Tier 2, chi tiáº¿t Suite 17 vÃ  Suite 21.
    + `CitationValidation.json`: Sinh láº¡i tá»± Ä‘á»™ng tá»« baseline test.
- **Káº¿t quáº£ thá»±c hiá»‡n:**
  - Automated Regression Test: Baseline [PASS] (11 explained, 2 unverified across Inventory, 0 unverified in audited docs), Fault Injection [PASS] (10 explained, 3 unverified, SpawnRate flagged).
  - Tier 1: 274/274 Citations PASS (100%).
  - Tier 2: 179/179 Structural Assertions PASS across 21 suites (100%).
  - Tier 3: 0/1 Runtime Verification (giá»¯ nguyÃªn strictly 0).
  - BÃ¡o cÃ¡o kiá»ƒm toÃ¡n cáº­p nháº­t Ä‘áº§y Ä‘á»§ táº¡i `Evidence/CitationValidation.json`.
- **Dá»«ng láº¡i Ä‘á»‘i chiáº¿u:** HoÃ n táº¥t toÃ n diá»‡n module `CurlNoiseForce V2`, dá»«ng láº¡i bÃ¡o cÃ¡o Ä‘á»ƒ Ä‘á»‘i chiáº¿u Ä‘á»™c láº­p trÆ°á»›c khi chuyá»ƒn sang module tiáº¿p theo.

---

### Äá»£t 24: Sá»­a Äá»•i & HoÃ n Thiá»‡n Module CurlNoiseForce V2 Theo Review Kiá»ƒm ToÃ¡n Äá»™c Láº­p (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T11:23:00+07:00
- **Pháº¡m vi & Thay Ä‘á»•i:**
  - **Siáº¿t Cháº·t Structural Assertions & Kiá»ƒm Tra LiÃªn Káº¿t Hai Äáº§u (Suite 21):**
    + Sá»­a `check_cnf01`, `check_cnf03`, `check_cnf05` Ä‘á»ƒ kiá»ƒm tra cháº·t cháº½ cáº£ hai Ä‘áº§u liÃªn káº¿t vÃ  nguá»“n dá»¯ liá»‡u cho 5 chÃ¢n:
      1. `978EFE55:B` (Noise Strength tá»« MapGet `E23620DB:Module.Noise Strength`).
      2. `93AA99AC:A` (Direction cá»§a Evaluated Ultra tá»« Function Call `5B114F72:Direction`).
      3. `70D019D3:B` (Pan displacement tá»« Op Multiply `FB9451BF:Result` = `Module.Pan Noise Field` $\times$ `Local.Module.AgeAdvancement`).
      4. `40A9C9DD:Sample Point` (tá»« Op Multiply `6A8294BD:Result`, lÆ°á»›i nhÃ¢n $125.0$).
      5. `40A9C9DD:Vector Field` (tá»« MapGet `5F9523B7:Local.Module.VectorField`, cÃ¹ng toÃ n bá»™ chuá»—i nguá»“n chá»n Low/Medium/High: `VectorField16 39963B80` $\to$ MapSet `842BF739`, `VectorField32 0531B0DE` $\to$ MapSet `DCB07C9F`, `VectorField64 EEBCF244` $\to$ MapSet `C608473B`, phÃ¢n nhÃ¡nh qua Static Switch `A6AC7441`).
  - **Bá»• Sung 5 Mutation & Negative Tests (Suite 17):**
    + ThÃªm `NEG-75` Ä‘áº¿n `NEG-79` vÃ o `audit_graph_semantics.py`: ngáº¯t tá»«ng chÃ¢n cáº¯m trÃªn chá»©ng minh assertion tÆ°Æ¡ng á»©ng láº­p tá»©c tráº£ vá» FAIL. NÃ¢ng Suite 17 tá»« 74 lÃªn 79 negative assertions.
    + Bá»• sung 9 Node GUIDs má»›i vÃ o `citations_data` (nÃ¢ng tá»•ng sá»‘ citations tá»« 274 lÃªn 283).
  - **Chuáº©n HÃ³a Diá»…n Giáº£i PhÃ¢n Ká»³ (Divergence) & Chuyá»ƒn Äá»™ng Háº¡t:**
    + XÃ¡c Ä‘á»‹nh rÃµ: Vector bias háº±ng sá»‘ cÃ³ divergence báº±ng 0 ($\nabla \cdot \vec{B} \equiv 0$), do Ä‘Ã³ khÃ´ng tá»± phÃ¡ vá»¡ tÃ­nh solenoidal cá»§a trÆ°á»ng lá»±c.
    + Káº¹p Ä‘á»™ lá»›n phi tuyáº¿n vÃ  máº·t náº¡ khÃ´ng gian (Cone Mask) cÃ³ thá»ƒ táº¡o divergence cá»¥c bá»™ táº¡i cÃ¡c vÃ¹ng chuyá»ƒn tiáº¿p, khÃ´ng báº£o Ä‘áº£m luÃ´n khÃ¡c 0 trÃªn toÃ n miá»n.
    + PhÃ¢n biá»‡t trÆ°á»ng lá»±c curl solenoidal vá»›i chuyá»ƒn Ä‘á»™ng háº¡t: trÆ°á»ng lá»±c divergence-free khÃ´ng tá»± báº£o Ä‘áº£m máº­t Ä‘á»™ háº¡t Ä‘Æ°á»£c báº£o toÃ n vÃ¬ háº¡t cÃ³ khá»‘i lÆ°á»£ng, quÃ¡n tÃ­nh vÃ  chá»‹u cÃ¡c lá»±c/váº­n tá»‘c khÃ¡c.
  - **Sá»­a Diá»…n Giáº£i Thá»© Tá»± NgÄƒn Xáº¿p Solver:**
    + Bá» káº¿t luáº­n lá»±c Ä‘áº·t sau Solver cháº¯c cháº¯n bá»‹ xÃ³a á»Ÿ tick tiáº¿p theo. Chá»‰ kháº³ng Ä‘á»‹nh Solver Ä‘Ã£ cháº¡y xong trong tick Ä‘Ã³ sáº½ khÃ´ng tÃ­ch phÃ¢n lá»±c Ä‘Æ°á»£c thÃªm phÃ­a sau trong cÃ¹ng lÆ°á»£t. HÃ nh vi á»Ÿ lÆ°á»£t káº¿ tiáº¿p phá»¥ thuá»™c vÃ o vÃ²ng Ä‘á»i cá»§a biáº¿n `Transient` trong C++ runtime vÃ  cáº§n kiá»ƒm chá»©ng runtime/telemetry thá»±c táº¿.
  - **Äá»“ng Bá»™ TÃ i Liá»‡u & BÃ¡o CÃ¡o:**
    + `03_VelocityAndForcesModules.md`: Cáº­p nháº­t Má»¥c 4.B, 4.E, 4.F vÃ  ghi nháº­n 13 mutation assertions (NEG-67..NEG-79).
    + `EvidenceSummary.md`: Cáº­p nháº­t báº£ng Tier 1 (283/283), Tier 2 (184/184), bá»• sung NEG-75..NEG-79 vÃ  chi tiáº¿t Suite 21.
    + `Coverage.md`: Cáº­p nháº­t Tier 1 (283/283) vÃ  Tier 2 (184/184 across 21 suites).
    + Cháº¡y láº¡i `python simple_mcp_test.py`: Baseline PASS, Fault Injection PASS, sinh láº¡i `Evidence/CitationValidation.json`.
- **Káº¿t quáº£ thá»±c hiá»‡n:**
  - Automated Regression Test: Baseline [PASS] (11 explained, 2 unverified toÃ n Inventory, 0 unverified trong tÃ i liá»‡u Ä‘ang audit), Fault Injection [PASS] (10 explained, 3 unverified, SpawnRate flagged).
  - Tier 1: 283/283 Citations PASS (100%).
  - Tier 2: 184/184 Structural Assertions PASS across 21 suites (100%).
  - Tier 3: 0/1 Runtime Verification (giá»¯ nguyÃªn strictly 0).
  - BÃ¡o cÃ¡o kiá»ƒm toÃ¡n cáº­p nháº­t Ä‘áº§y Ä‘á»§ táº¡i `Evidence/CitationValidation.json`.
- **Dá»«ng láº¡i Ä‘á»‘i chiáº¿u:** HoÃ n táº¥t báº£n sá»­a chá»¯a CurlNoiseForce V2, dá»«ng láº¡i bÃ¡o cÃ¡o Ä‘á»ƒ ngÆ°á»i dÃ¹ng review trÆ°á»›c khi chuyá»ƒn sang module tiáº¿p theo.

---

### Äá»£t 25: BÃ³c TÃ¡ch Module ScaleColor, KhÃ©p KÃ­n Äá»“ Thá»‹ & Kiá»ƒm ToÃ¡n Bá»‘n Cháº¿ Äá»™ Scale / Báº£o ToÃ n HDR (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T12:15:00+07:00
- **Pháº¡m vi & Thay Ä‘á»•i:**
  - **Live MCP Session & Asset Verification:**
    + Session ID: `ExampleProject:10008:http://127.0.0.1:19090/mcp`
    + Engine Version: `5.8.3-58210709+++UE5+Release-5.8`
    + Canonical Object Path: `/Niagara/Modules/Update/Color/ScaleColor.ScaleColor`
    + Asset Path: `Engine/Plugins/FX/Niagara/Content/Modules/Update/Color/ScaleColor.uasset`
  - **Dump Raw Graph & KhÃ©p KÃ­n Phá»¥ Thuá»™c (`missing == 0`):**
    + Dump root module: `ScaleColor_RawDump.json` (48 nodes, 170 pins, MD5: `5413688656d08f549f8eca97213d57d1`, file on disk MD5: `b6c9a8d92cdfed322ddad01cfbc78cb0`, `nodes_truncated: false`, `pins_truncated: false`).
    + Function Call `Sample Color Curve` (`5A316010`) gá»i trá»±c tiáº¿p native C++ method cá»§a Data Interface `NiagaraDataInterfaceColorCurve`, `called_scripts: []` (`missing == 0`). Tá»•ng sá»‘ raw dumps lÆ°u trá»¯ tÄƒng lÃªn 67.
  - **PhÃ¢n TÃ­ch CÆ¡ Cháº¿ Äá»“ Thá»‹ & Báº£n Cháº¥t Sá»‘ Há»c (Graph-Grounded):**
    + Base Color Fallback & TrÃ¡nh bÃ¹ng ná»• lÅ©y thá»«a: Module khÃ´ng Ä‘á»c Ä‘Ã¨ `Particles.Color` lÃ m mÃ u cÆ¡ sá»Ÿ Ä‘á»ƒ trÃ¡nh $Color \times Scale^N$ qua tá»«ng frame tick. Cáº£ 4 cháº¿ Ä‘á»™ Ä‘á»u Ä‘á»c `Module.Color Value To Scale` vá»›i default fallback ná»‘i tá»« MapGet `Particles.Initial.Color` (literal default `(1,1,1,1)`).
    + Biáº¿n táº¡m tÃ­ch lÅ©y `Transient.ParticleColorScaleFactor`: Cho phÃ©p stacking nhiá»u module ScaleColor trong cÃ¹ng 1 tick mÃ  khÃ´ng bá»‹ reset hoáº·c nhÃ¢n sai mÃ u gá»‘c.
    + 4 Cháº¿ Ä‘á»™ trong Static Switch `Scale Mode` (`2DE5F5B9`): Mode 0 (Separate RGB & Alpha qua Convert `D468CDCE`), Mode 1 (Scale RGBA Together qua `Module.Scale RGBA`), Mode 2 (Linear Color Curve qua DI ColorCurve vÃ  `Script.Context`), Mode 3 (Linear Color qua `Module.Color Scale`). Táº¥t cáº£ Ä‘á»u Ä‘á»‹nh tuyáº¿n tá»›i cÃ¡c MapSets tÆ°Æ¡ng á»©ng cam káº¿t ghi `Particles.Color` vÃ  `Transient.ParticleColorScaleFactor`.
    + ToÃ¡n há»c khÃ´ng Clamp/Saturate: ÄÃºng 0 node Clamp hoáº·c Saturate (`count = 0`), báº£o toÃ n sá»‘ Ã¢m vÃ  giÃ¡ trá»‹ HDR ($RGB > 1.0$) qua phÃ©p nhÃ¢n float IEEE 754.
    + PhÃ¢n Ä‘á»‹nh ráº¡ch rÃ²i giá»¯a buffer háº¡t vÃ  render: `Particles.Color` thuáº§n tÃºy lÃ  4 sá»‘ thá»±c trÃªn buffer; hiá»ƒn thá»‹ thá»±c táº¿ phá»¥ thuá»™c Material Blend Mode (Translucent, Additive, Masked), Shading Model (Unlit, Default Lit), vÃ  Tonemapper.
  - **Kiá»ƒm ToÃ¡n Tá»± Äá»™ng & Äá»™ Nháº¡y Äá»™t Biáº¿n:**
    + Bá»• sung Suite 22 `scale_color_logic` (6 structural assertions: `SC-01` Ä‘áº¿n `SC-06`) kiá»ƒm tra toÃ¡n tá»­, phÃ¢n nhÃ¡nh 4 MapSets qua Switch Scale Mode, pipeline Mode 0..3, base color fallback vÃ  zero clamp.
    + Bá»• sung 8 negative mutation tests (`NEG-80` Ä‘áº¿n `NEG-87`) vÃ o Suite 17 (tá»•ng Suite 17: 87 negative assertions).
    + Bá»• sung 26 citations má»›i cho `ScaleColor` vÃ o `citations_data` (tá»•ng Tier 1: 309 citations, 100% PASS).
    + Bá»• sung `ScaleColor` vÃ o `module_evidence_contract` vÃ  file `05_VisualStateAndColorModules.md` vÃ o `audited_documents`.
  - **Äá»“ng Bá»™ Há»‡ Thá»‘ng TÃ i Liá»‡u:**
    + `Inventory.json`: Chuyá»ƒn `mod_scale_color` sang `explained`: 22 explained, 4 inspected, 4 graph_unverified, 0 runtime_verified. (12 native modules explained, 1 unverified lÃ  `ParticleState`).
    + `Coverage.md`: Cáº­p nháº­t 22 explained, 4 graph_unverified, 309 citations, 198 assertions across 22 suites.
    + `EvidenceSummary.md`: Cáº­p nháº­t báº£ng Tier 1 (309/309), Tier 2 (198/198 across 22 suites), chi tiáº¿t Suite 22 vÃ  `NEG-80`..`NEG-87`.
    + `Modules/05_VisualStateAndColorModules.md`: BiÃªn soáº¡n chi tiáº¿t toÃ n diá»‡n Má»¥c 2 `ScaleColor`.
    + `CitationValidation.json`: Sinh láº¡i tá»± Ä‘á»™ng tá»« baseline test.
- **Káº¿t quáº£ thá»±c hiá»‡n:**
  - Automated Regression Test: Baseline [PASS] (12 explained, 1 unverified toÃ n Inventory, 0 unverified trong tÃ i liá»‡u Ä‘ang audit), Fault Injection [PASS] (11 explained, 2 unverified, SpawnRate flagged).
  - Tier 1: 309/309 Citations PASS (100%).
  - Tier 2: 198/198 Structural Assertions PASS across 22 suites (100%).
  - Tier 3: 0/1 Runtime Verification (giá»¯ nguyÃªn strictly 0).
  - BÃ¡o cÃ¡o kiá»ƒm toÃ¡n cáº­p nháº­t Ä‘áº§y Ä‘á»§ táº¡i `Evidence/CitationValidation.json`.
- **Dá»«ng láº¡i Ä‘á»‘i chiáº¿u:** HoÃ n táº¥t toÃ n diá»‡n module `ScaleColor`, dá»«ng láº¡i bÃ¡o cÃ¡o Ä‘á»ƒ ngÆ°á»i dÃ¹ng review trÆ°á»›c khi chuyá»ƒn sang module tiáº¿p theo.

---

### Äá»£t 26: HoÃ n Thiá»‡n & Siáº¿t Cháº·t Kiá»ƒm ToÃ¡n ScaleColor Theo 5 Äiá»ƒm Review (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T12:55:00+07:00
- **Pháº¡m vi & Thay Ä‘á»•i:**
  - **1. Kiá»ƒm Tra LiÃªn Káº¿t Hai Äáº§u & Nguá»“n Dá»¯ Liá»‡u 5 Input Cá»‘t LÃµi:**
    + Cáº­p nháº­t cÃ¡c hÃ m assertion `check_sc02`, `check_sc03`, `check_sc04`, `check_sc05` trong `audit_graph_semantics.py` Ä‘á»ƒ xÃ¡c minh cáº£ hai Ä‘áº§u liÃªn káº¿t:
      1. `D468CDCE:Input2` $\leftrightarrow$ output Alpha tá»« Static Switch ScaleA `667275E0`.
      2. `9AA78F5E:B` $\leftrightarrow$ scale factor má»›i cá»§a Mode 0 (output `DDD1CEEE:Result`).
      3. `D0331CF1:B` $\leftrightarrow$ scale factor má»›i cá»§a Mode 1 (output `8C6D4A75:Result`).
      4. `E7483FF5:B` $\leftrightarrow$ scale factor má»›i cá»§a Mode 2 (output `B104254A:Result`).
      5. `DD2EEB5E:B` $\leftrightarrow$ scale factor má»›i cá»§a Mode 3 (output `834A60F0:Result`).
  - **2. Bá»• Sung 5 Mutation & Negative Tests Má»›i (Suite 17):**
    + ThÃªm `NEG-88` Ä‘áº¿n `NEG-92` vÃ o `audit_graph_semantics.py`: ngáº¯t tá»«ng chÃ¢n cáº¯m nÃªu trÃªn chá»©ng minh assertion tÆ°Æ¡ng á»©ng láº­p tá»©c tráº£ vá» FAIL. NÃ¢ng Suite 17 tá»« 87 lÃªn 92 negative assertions (tá»•ng Tier 2 tÄƒng tá»« 198 lÃªn 203 structural & negative mutation assertions across 22 suites).
  - **3. RÃ  SoÃ¡t ToÃ n Bá»™ CÃ¡c ÄÆ°á»ng TuyÃªn Bá»‘ Verified (SC-02..SC-05):**
    + XÃ¡c minh cáº£ output nguá»“n vÃ  input nháº­n trÃªn cÃ¡c luá»“ng ghi MapSet.
    + Bá»• sung kiá»ƒm tra nhÃ¡nh bypass `ScaleRGBA=False` trong `check_sc03`: Reroute `E9B29DAC` $\to$ `LinearColor if false`, vÃ  chuá»—i Reroute `F5DB2E62` $\to$ `039C892C` $\to$ `TransientColor if false` $\to$ MapSet `CA6330DA`.
  - **4. Xá»­ LÃ½ Giá»›i Háº¡n Default MapGet (SC-06):**
    + ChÃ¢n default trÃªn MapGet mang tÃªn `"None"` vÃ  thiáº¿u mapping `PinOutputToPinDefaultPersistentId` trong AST tuáº§n tá»± hÃ³a. Ghi nháº­n rÃµ giá»›i háº¡n ká»¹ thuáº­t khÃ´ng suy diá»…n Ã¡nh xáº¡ 1:1 sang tÃªn biáº¿n trong raw dump.
  - **5. Chuáº©n HÃ³a Ranh Giá»›i Ká»¹ Thuáº­t (LUT Clamping / Transient Lifecycle / Arithmetic Signs):**
    + Äá»‘i chiáº¿u mÃ£ nguá»“n C++ `NiagaraDataInterfaceColorCurve.cpp:239`: ColorCurve LUT ná»™i suy native káº¹p cháº·t `RemappedX = FMath::Clamp(NormalizeTime(X) * LUTNumSamplesMinusOne, 0.0f, LUTNumSamplesMinusOne)`. Viá»‡c root graph khÃ´ng cÃ³ node clamp khÃ´ng Ä‘á»“ng nghÄ©a miá»n láº¥y máº«u khÃ´ng bá»‹ káº¹p.
    + VÃ²ng Ä‘á»i `Transient`: Chá»‰ Ä‘Æ°á»£c chá»©ng minh tÃ­ch lÅ©y trong cÃ¹ng 1 frame tick giá»¯a cÃ¡c module trÃªn stack, khÃ´ng suy diá»…n qua nhiá»u tick khi thiáº¿u runtime telemetry.
    + Quy luáº­t dáº¥u sá»‘ há»c: GiÃ¡ trá»‹ Ã¢m khÃ´ng luÃ´n cho káº¿t quáº£ Ã¢m, dáº¥u phá»¥ thuá»™c tÃ­ch cháºµn/láº» cá»§a cÃ¡c thá»«a sá»‘ Ã¢m ($(-a) \times (-b) = +ab$).
  - **6. Äá»“ng Bá»™ TÃ i Liá»‡u & BÃ¡o CÃ¡o:**
    + `Modules/05_VisualStateAndColorModules.md`: Cáº­p nháº­t chi tiáº¿t cÃ¡c má»¥c 2.A, 2.B, 2.C, 2.E.
    + `EvidenceSummary.md`: Cáº­p nháº­t báº£ng Tier 1 (309/309), Tier 2 (203/203 across 22 suites), bá»• sung `NEG-88`..`NEG-92` vÃ  chi tiáº¿t Suite 22.
    + `Coverage.md`: Cáº­p nháº­t 203 targeted structural vÃ  negative mutation assertions.
    + Cháº¡y láº¡i `python simple_mcp_test.py`: Baseline PASS, Fault Injection PASS, tÃ¡i sinh file bÃ¡o cÃ¡o mÃ¡y Ä‘á»c `Evidence/CitationValidation.json`.
- **Káº¿t quáº£ thá»±c hiá»‡n:**
  - Automated Regression Test: Baseline [PASS] (12 explained, 1 unverified toÃ n Inventory, 0 unverified trong tÃ i liá»‡u Ä‘ang audit), Fault Injection [PASS] (11 explained, 2 unverified, SpawnRate flagged).
  - Tier 1: 309/309 Citations PASS (100%).
  - Tier 2: 203/203 Structural Assertions PASS across 22 suites (100%).
  - Tier 3: 0/1 Runtime Verification (giá»¯ nguyÃªn strictly 0).
  - BÃ¡o cÃ¡o kiá»ƒm toÃ¡n cáº­p nháº­t Ä‘áº§y Ä‘á»§ táº¡i `Evidence/CitationValidation.json`.
- **Dá»«ng láº¡i Ä‘á»‘i chiáº¿u:** HoÃ n táº¥t toÃ n bá»™ cÃ¡c Ä‘iá»ƒm review module `ScaleColor`, dá»«ng láº¡i bÃ¡o cÃ¡o Ä‘á»ƒ ngÆ°á»i dÃ¹ng review trÆ°á»›c khi tiáº¿n hÃ nh bÆ°á»›c tiáº¿p theo.

---

### Äá»£t 27: BÃ³c TÃ¡ch Module ParticleState, KhÃ©p KÃ­n 13/13 Native Script Modules & Kiá»ƒm ToÃ¡n VÃ²ng Äá»i Háº¡t (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T14:05:00+07:00
- **Pháº¡m vi & Thay Ä‘á»•i:**
  - **1. Live MCP Session & Asset Verification:**
    + Session ID: `ExampleProject:10008:http://127.0.0.1:19090/mcp`
    + Engine Version: `5.8.3-58210709+++UE5+Release-5.8`
    + Project Dir: `D:/01_Work_Projects/ExampleProject/`
    + Canonical Object Path: `/Niagara/Modules/Update/Lifetime/ParticleState.ParticleState`
    + Asset Path: `Engine/Plugins/FX/Niagara/Content/Modules/Update/Lifetime/ParticleState.uasset`
  - **2. Dump Raw Graph & KhÃ©p KÃ­n CÃ¢y PhÃ¢n Cáº¥p Äá»‡ Quy (`missing == 0`):**
    + Dump root module: `ParticleState_RawDump.json` (74 nodes, 249 pins, 0 custom HLSL, MD5: `900461794374ff35e478b41526894252`, file on disk MD5: `47a24c5dd10a4ec99eb5ee8a88c3a105`, `nodes_truncated: false`, `pins_truncated: false`).
    + Called script duy nháº¥t: `/Niagara/Functions/Math/SaturateFloat.SaturateFloat` Ä‘Ã£ tá»“n táº¡i trÃªn Ä‘Ä©a tá»« Ä‘á»£t kiá»ƒm toÃ¡n trÆ°á»›c (`missing == 0`). Tá»•ng sá»‘ raw dumps lÆ°u trá»¯ tÄƒng lÃªn 68.
  - **3. PhÃ¢n TÃ­ch Logic Äá»“ Thá»‹ Thá»±c Táº¿ & CÆ¡ Cháº¿ VÃ²ng Äá»i (Graph-Grounded):**
    + Cáº­p nháº­t tuá»•i: Node Add `35AD33A9` cá»™ng `Engine.DeltaTime` vÃ o `Particles.Age` (Ä‘á»c qua MapGet `C617508B`, fallback default `0.0`).
    + Báº£o vá»‡ máº«u sá»‘ (`LifetimeSafe`): Node Max `2C49C012` nháº­n unlinked literal default $\epsilon = 0.000010$ (`'0.000010'`), thiáº¿t láº­p $\text{LifetimeSafe} = \max(\text{Lifetime}, 10^{-5})$ ngÄƒn ngá»«a triá»‡t Ä‘á»ƒ lá»—i chia cho 0 hoáº·c modulo cho 0.
    + Xá»­ lÃ½ Lifetime báº±ng 0 hoáº·c Ã¢m: Node Greater `608B85FD` (`Lifetime > 0.000001`) tráº£ vá» `false`, tÆ°á»›c quyá»n miá»…n tá»­ cá»§a `FirstFrame`. Do $\Delta t \ge 10\,\mu\text{s}$, Ä‘iá»u kiá»‡n $\text{UpdatedAge} < \text{LifetimeSafe}$ tráº£ vá» `false`, lÃ m háº¡t bá»‹ gÃ¡n `Alive = false` ngay tick 0.
    + Nháº­n diá»‡n FirstFrame & Looping: Node Equal `19B1509A` kiá»ƒm tra `NonUpdatedAge == 0.0` káº¿t há»£p `Transient.FirstFrame` (`052DF361`). Node Select `51642936` tÃ¡i kÃ­ch hoáº¡t `FirstFrame = true` táº¡i ranh giá»›i vÃ²ng láº·p (`UpdatedAge >= LifetimeSafe`) khi báº­t `Module.Loop Particles Lifetime`.
    + PhÃ¢n nhÃ¡nh Static Switch `3367D99E` (Kill Particles When Lifetime Has Elapsed):
      * True (Finite Life): Kiá»ƒm tra $\text{Lifetime} > 10^{-6}$ (`608B85FD`) káº¿t há»£p `FirstFrame` (`56F6E02A`) vÃ  $\text{UpdatedAge} < \text{LifetimeSafe}$ (`7B10A15F`). Báº£o toÃ n tráº¡ng thÃ¡i sá»‘ng thÆ°á»£ng lÆ°u báº±ng cÃ¡ch AND vá»›i `DataInstance.Alive` (qua Node `2DE85E59` ná»‘i tá»« MapGet `C5BBFA6D:DataInstance.Alive`). TÃ­nh `NormalizedAge` báº±ng `UpdatedAge / LifetimeSafe` Ä‘Æ°a qua Function Call `SaturateFloat` (`A4BB80C7`) káº¹p cháº·t $[0.0, 1.0]$.
      * False (Infinite / Looping Life): Cho phÃ©p háº¡t tiáº¿p tá»¥c sá»‘ng sau khi háº¿t tuá»•i. Náº¿u `Loop Particles Lifetime` báº­t, tuá»•i Ä‘Æ°á»£c quáº¥n vÃ²ng qua Node Modulo `216EAA41` vÃ  `EF6BCF02`. TÃ­nh `NormalizedAge` báº±ng phÃ©p chia thÃ´ (`D3826A30`) KHÃ”NG qua `SaturateFloat` (báº¥t Ä‘á»‘i xá»©ng so vá»›i True branch). Äiá»u kiá»‡n khai tá»­ khi emitter deactive: kiá»ƒm tra `UpdatedAge >= 0.000100` (`96CD6946`) vÃ  `Emitter.ExecutionState != Active` (`03C77A20`), ghi Ä‘Ã¨ `Alive = false` qua Node If `1DE1679C`.
    + PhÃ¢n biá»‡t gÃ¡n cá» `Alive = false` vá»›i deallocation: `Alive = false` chá»‰ lÃ  ghi cá» boolean vÃ o buffer háº¡t. Viá»‡c loáº¡i bá» háº¡t, dá»“n máº£ng (compaction) vÃ  giáº£i phÃ³ng bá»™ nhá»› diá»…n ra á»Ÿ runtime VectorVM/GPU Compute dispatch.
    + Váº¯ng máº·t ParticleState: KhÃ´ng Ä‘áº£m báº£o háº¡t sá»‘ng mÃ£i; cÃ¡c module khÃ¡c (`KillParticles`, Collision, Event Handlers, Scratch Pad) hoáº·c emitter deactivation váº«n cÃ³ thá»ƒ cáº­p nháº­t tuá»•i hoáº·c khai tá»­ háº¡t.
    + Giá»›i háº¡n AST Serialization: MapGet default pins mang tÃªn `"None"` mÃ  khÃ´ng serialize mapping `PinOutputToPinDefaultPersistentId` sang biáº¿n.
  - **4. Kiá»ƒm ToÃ¡n Tá»± Äá»™ng & Äá»™ Nháº¡y Äá»™t Biáº¿n:**
    + Bá»• sung Suite 23 `particle_state_logic` (6 structural assertions: `PS-01` Ä‘áº¿n `PS-06`) kiá»ƒm tra toÃ¡n tá»­, liÃªn káº¿t hai Ä‘áº§u, báº£o vá»‡ epsilon `LifetimeSafe`, phÃ¢n nhÃ¡nh Static Switch `3367D99E`, FirstFrame loop multiplexing, báº£o toÃ n `DataInstance.Alive` thÆ°á»£ng lÆ°u trÃªn cáº£ hai nhÃ¡nh, vÃ  báº¥t Ä‘á»‘i xá»©ng clamping `NormalizedAge`.
    + Bá»• sung 6 negative mutation tests (`NEG-93` Ä‘áº¿n `NEG-98`) vÃ o Suite 17 (tá»•ng Suite 17: 98 negative assertions): ngáº¯t tá»«ng liÃªn káº¿t hoáº·c lÃ m sai lá»‡ch toÃ¡n tá»­ chá»©ng minh assertion tÆ°Æ¡ng á»©ng láº­p tá»©c FAIL.
    + Bá»• sung 36 citations má»›i cho `ParticleState` vÃ o `citations_data` (tá»•ng Tier 1: 345 citations, 100% PASS).
    + Bá»• sung `"ParticleState"` vÃ o `module_evidence_contract` vÃ  Ä‘á»‹nh nghÄ©a pháº¡m vi kiá»ƒm toÃ¡n.
  - **5. Äá»“ng Bá»™ ToÃ n Bá»™ Há»‡ Thá»‘ng TÃ i Liá»‡u:**
    + `Inventory.json`: ToÃ n bá»™ 13/13 native script modules trong inventory Ä‘áº¡t tráº¡ng thÃ¡i `explained` (23 explained, 4 inspected, 3 graph_unverified lÃ  project assets, 0 runtime_verified).
    + `Modules/05_VisualStateAndColorModules.md`: Cáº­p nháº­t toÃ n diá»‡n Má»¥c 1 `Particle State`.
    + `EvidenceSummary.md`: Cáº­p nháº­t Má»¥c 4.18 `ParticleState`, 68 raw dumps, báº£ng Tier 1 (345/345), Tier 2 (215/215 across 23 suites), chi tiáº¿t Suite 23 vÃ  `NEG-93`..`NEG-98`.
    + `Coverage.md`: Cáº­p nháº­t 23 explained, 3 graph_unverified, 345 citations, 215 assertions across 23 suites.
    + `CitationValidation.json`: Sinh láº¡i tá»± Ä‘á»™ng tá»« baseline test.
- **Káº¿t quáº£ thá»±c hiá»‡n:**
  - Automated Regression Test: Baseline [PASS] (13 explained, 0 unverified script modules toÃ n Inventory, 0 unverified trong tÃ i liá»‡u Ä‘ang audit), Fault Injection [PASS] (12 explained, 1 unverified, SpawnRate flagged).
  - Tier 1: 345/345 Citations PASS (100%).
  - Tier 2: 215/215 Structural Assertions PASS across 23 suites (100%).
  - Tier 3: 0/1 Runtime Verification (giá»¯ nguyÃªn strictly 0 do chÆ°a káº¿t ná»‘i telemetry PIE).
  - BÃ¡o cÃ¡o kiá»ƒm toÃ¡n cáº­p nháº­t Ä‘áº§y Ä‘á»§ táº¡i `Evidence/CitationValidation.json`.
- **Dá»«ng láº¡i Ä‘á»‘i chiáº¿u:** HoÃ n táº¥t toÃ n diá»‡n module `ParticleState`, khÃ©p kÃ­n 100% cÃ¡c native script module trong Inventory, dá»«ng láº¡i bÃ¡o cÃ¡o Ä‘á»ƒ ngÆ°á»i dÃ¹ng review.

---

### Äá»£t 28: Sá»­a ParticleState Theo Review, Bá»• Sung 5 Negative Tests & Chuáº©n HÃ³a BÃ¡o CÃ¡o (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T14:35:00+07:00
- **Pháº¡m vi & Thay Ä‘á»•i:**
  - **1. Kiá»ƒm Tra Nguá»“n & RÃ ng Buá»™c LiÃªn Káº¿t Hai Äáº§u (Bidirectional Link Tracing):**
    + `7B10A15F:A` (Op Less Than Pin A $\leftrightarrow$ Reroute `679E86E6` $\leftarrow$ MapGet `C5BBFA6D:Local.Module.UpdatedAge`).
    + `7B10A15F:B` (Op Less Than Pin B $\leftrightarrow$ Reroute `65E8A156` $\leftarrow$ MapGet `C5BBFA6D:Local.Module.LifetimeSafe`).
    + `E2D12CFA:B` (Op Divide Pin B $\leftrightarrow$ Reroute `59807789` $\leftarrow$ Reroute `65E8A156` $\leftarrow$ MapGet `C5BBFA6D:Local.Module.LifetimeSafe`).
    + `D3826A30:B` (Op Divide Pin B nhÃ¡nh False $\leftrightarrow$ Reroute `58CD6C32` $\leftarrow$ Reroute `5A9D85C2` $\leftarrow$ MapGet `B47EA575:Local.Module.LifetimeSafe`).
    + `EF6BCF02:Condition` (If Node Condition $\leftrightarrow$ Op Logic AND `231F3A5B:Result`).
  - **2. Bá»• Sung 5 Negative Tests Má»›i (`NEG-99` Äáº¿n `NEG-103`) VÃ o Suite 17:**
    + `NEG-99`: Ngáº¯t `7B10A15F:A` $\to$ `PS-04` FAIL (PASS).
    + `NEG-100`: Ngáº¯t `7B10A15F:B` $\to$ `PS-04` FAIL (PASS).
    + `NEG-101`: Ngáº¯t `E2D12CFA:B` $\to$ `PS-04` FAIL (PASS).
    + `NEG-102`: Ngáº¯t `D3826A30:B` $\to$ `PS-05` FAIL (PASS).
    + `NEG-103`: Ngáº¯t `EF6BCF02:Condition` $\to$ `PS-05` FAIL (PASS).
    + Tá»•ng sá»‘ negative assertions trong Suite 17 nÃ¢ng tá»« 98 lÃªn 103 assertions.
  - **3. Sá»­a Diá»…n Giáº£i ToÃ¡n Há»c Cho `Lifetime <= 0`:**
    + Trong nhÃ¡nh kill há»¯u háº¡n (`Kill = true`), khi `Lifetime <= 1e-6`, quyá»n miá»…n tá»­ FirstFrame bá»‹ tÆ°á»›c bá» (`608B85FD = false`), nhÆ°ng `Alive` váº«n phá»¥ thuá»™c Ä‘iá»u kiá»‡n $\text{UpdatedAge} < \text{LifetimeSafe}$ vÃ  `Alive` thÆ°á»£ng lÆ°u.
    + Vá»›i vÃ­ dá»¥ $\text{Age} = 0$, $\Delta t = 0$, $\text{Lifetime} = 0$, Ä‘iá»u kiá»‡n $0 < 10^{-5}$ váº«n ÄÃšNG, háº¡t khÃ´ng bá»‹ kill táº¡i tick Ä‘áº§u tiÃªn.
    + KhÃ´ng giáº£ Ä‘á»‹nh $\Delta t \ge 10^{-5}$; `Module.DeltaTime` cÃ³ thá»ƒ báº±ng 0 hoáº·c bá»‹ override bá»Ÿi substepping/logic thÆ°á»£ng lÆ°u.
    + Kháº³ng Ä‘á»‹nh rÃµ cÆ¡ cháº¿ nÃ y khÃ´ng Ã¡p dá»¥ng cho nhÃ¡nh `Kill = false` (chá»‰ cháº¿t khi emitter deactive vÃ  quÃ¡ ngÆ°á»¡ng $10^{-4}$).
  - **4. Äá»‘i Chiáº¿u & Sá»­a Gotcha Giá»¯a Cháº¿ Äá»™ Loop vÃ  Kill:**
    + Truy váº¿t chÃ­nh xÃ¡c Ä‘Æ°á»ng ghi `Particles.Age`: MapSet `5E62AF74` á»Ÿ nhÃ¡nh `Kill = true` nháº­n trá»±c tiáº¿p `Local.Module.UpdatedAge` (khÃ´ng cÃ³ phÃ©p Modulo).
    + Logic Modulo (`216EAA41`) vÃ  If node `EF6BCF02` chá»‰ káº¿t ná»‘i Ä‘á»™c quyá»n vÃ o MapSet `AAF4A4F3` cá»§a nhÃ¡nh False (`Kill = false`).
    + Sá»­a bá» gotcha nháº§m láº«n: á»ž nhÃ¡nh True, báº­t Loop khÃ´ng lÃ m modulo `Age`, háº¡t khÃ´ng bá»‹ giáº­t `NormalizedAge` vá» 0 (nÃ³ bÃ£o hÃ²a á»Ÿ 1.0).
  - **5. Chuáº©n HÃ³a Cá»¥m Tá»« Pháº¡m Vi BÃ¡o CÃ¡o:**
    + Chuáº©n hÃ³a thÃ nh: â€œ13/13 native modules Ä‘Æ°á»£c chá»n trong Inventoryâ€, khÃ´ng dÃ¹ng â€œtoÃ n bá»™ native Niagara modulesâ€.
  - **6. Kiá»ƒm Thá»­ Tá»± Äá»™ng & Äá»“ng Bá»™ BÃ¡o CÃ¡o:**
    + Cháº¡y `python simple_mcp_test.py`:
      * Baseline Test: 13 explained, 0 unverified toÃ n Inventory, 0 unverified trong tÃ i liá»‡u audit, verdict `CITATION_AND_STRUCTURAL_ASSERTIONS_VERIFIED`.
      * Fault Injection Test: SR-03 FAIL $\to$ `AUDIT_FAILED`, SpawnRate unverified.
      * Tier 1: 345/345 Citations PASS (100%).
      * Tier 2: 220/220 Targeted Structural Assertions PASS across 23 suites (100%).
      * Tier 3: 0/1 Runtime Verification (giá»¯ nguyÃªn strictly 0).
    + TÃ¡i sinh tá»± Ä‘á»™ng `CitationValidation.json`.
- **Dá»«ng láº¡i Ä‘á»‘i chiáº¿u:** HoÃ n thÃ nh Ä‘áº§y Ä‘á»§ toÃ n bá»™ 5 ná»™i dung review, dá»«ng láº¡i Ä‘á»ƒ ngÆ°á»i dÃ¹ng xem xÃ©t.

---

### Äá»£t 29: NghiÃªn Cá»©u Project Asset `NS_Explosion`, Bá»• Sung Suite 24 & 6 Negative Tests, HoÃ n Táº¥t Kiá»ƒm ToÃ¡n Thá»±c Nghiá»‡m (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T16:50:00+07:00
- **Pháº¡m vi & Káº¿t quáº£ thá»±c hiá»‡n:**
  - **1. XÃ¡c Nháº­n PhiÃªn LÃ m Viá»‡c & Asset Registry:**
    + PhiÃªn Unreal Editor Ä‘ang hoáº¡t Ä‘á»™ng: `ExampleProject:10008:http://127.0.0.1:19090/mcp` trÃªn engine `5.8.3-58210709+++UE5+Release-5.8` (PID 10008).
    + ÄÆ°á»ng dáº«n asset chÃ­nh thá»©c qua Asset Registry: `/Game/NiagaraExamples/FX_Explosions/NS_Explosion.NS_Explosion` (Class `/Script/Niagara.NiagaraSystem`).
  - **2. Khai ThÃ¡c & Dump ToÃ n Diá»‡n Dá»¯ Liá»‡u Thá»±c Nghiá»‡m (KhÃ´ng Cáº¯t Cá»¥t):**
    + `Evidence/Raw/NS_Explosion_SystemInspection.json`: ToÃ n bá»™ 8 Emitters, 3 User Parameters (`User.Decal Material`, `User.Dirt Color`, `User.Smoke Color`), System Fixed Bounds `[-750,-750,-100]` Ä‘áº¿n `[750,750,750]`, Effect Type `NET_Gameplay_Burst`.
    + `Evidence/Raw/NS_Explosion_ModuleInputs.json`: 150 module instances, 4,669 tham sá»‘ Ä‘áº§u vÃ o, 548 rapid iteration overrides, 88 dynamic inputs, 31 linked parameters; xÃ¡c nháº­n chÃ­nh xÃ¡c **0 Scratch Pad**.
    + `Evidence/Raw/NS_Explosion_RendererProperties.json`: ToÃ n bá»™ thuá»™c tÃ­nh reflection cá»§a cÃ¡c renderer class (Sprite, Ribbon, Mesh, Light, Decal, Component).
    + `Evidence/Raw/NET_Gameplay_Burst_Inspection.json`: Scalability Burst (`SpawnOnly`, `DeactivateImmediate`, culling 15,000â€“50,000 cm, spawn count scaling 0.3xâ€“0.8x).
  - **3. PhÃ¢n TÃ­ch & Viáº¿t Breakdown Kiáº¿n TrÃºc 8 Emitters (`Recipes/01_ProductionRecipes.md`):**
    + Emitter 0 (`Streamers_Source`): CPUSim, World space, Sprite Renderer táº¯t (`enabled = false`), háº¡t dáº«n Ä‘Æ°á»ng vÃ´ hÃ¬nh.
    + Emitter 1 (`Streamers`): CPUSim, Ribbon Renderer, gá»i `SpawnParticlesFromOtherEmitter` vÃ  `SampleParticlesFromOtherEmitter` bÃ¡m theo Emitter 0.
    + Emitter 2 (`Decal_Light_Flash`): Cháº¿ Ä‘á»™ `Stateless`, 3 renderer Ä‘á»“ng thá»i (Decal, Point Light, Sprite Flare), `Light Attributes` liÃªn káº¿t `System.LightRadius`.
    + Emitter 3 (`Explosion`): CPUSim, Flipbook $8 \times 8$ (`MI_ExplosionRoil_8x8`), spawn kÃ©p (Burst 8 háº¡t + Rate 35 háº¡t/giÃ¢y), lá»±c Ä‘áº©y nhiá»‡t $F_z = 450 \times \text{Temperature}$, Ä‘áº©y nhiá»‡t Ä‘á»™ vÃ o `Param0.Y`, liÃªn káº¿t `User.Smoke Color`.
    + Emitter 4 (`Debris`): GPUComputeSim, phÃ¢n vÃ¹ng Mesh/Sprite qua `PartitionParticles` vÃ  assignment node `SetVariables_BAA67E73` gÃ¡n `VisibilityTag` báº±ng dynamic input `MakeCustomIntFromBool`, liÃªn káº¿t `User.Dirt Color`.
    + Emitter 5 (`SparkDebris`): GPUComputeSim, 2 Ä‘á»£t burst tá»©c thá»i (35 tia lá»­a + 50 sá»i) chia lÃ m 6 nhÃ³m.
    + Emitter 6 (`NE_PostProcess`): CPUSim, 2 Component Renderers (`PostProcessComponent` + `CameraShakeSourceComponent` bound `CS_Explosion_01`) vá»›i `ComponentCountLimit = 1` vÃ  `bAssignComponentsOnParticleID = True`.
    + Emitter 7 (`GroundDust`): GPUComputeSim, sÃ³ng bá»¥i quÃ©t máº·t Ä‘áº¥t dáº¡ng Ä‘Ä©a, dÃ¹ng chung flipbook `MI_ExplosionRoil_8x8`, liÃªn káº¿t `User.Smoke Color`.
    + PhÃ¢n Ä‘á»‹nh ráº¡ch rÃ²i: Má»i nháº­n xÃ©t visual Ä‘Æ°á»£c suy ra tá»« logic graph vÃ  shader bindings; chÆ°a cÃ³ áº£nh chá»¥p mÃ n hÃ¬nh kiá»ƒm chá»©ng thá»‹ giÃ¡c rendered (`visually_reviewed = 0`, `runtime_verified = 0`).
  - **4. Bá»• Sung Suite 24 & Negative Tests:**
    + Suite 24 `ns_explosion_system_architecture` (6 assertions: `NSE-01` Ä‘áº¿n `NSE-06`) kiá»ƒm tra toÃ n bá»™ cáº¥u hÃ¬nh System, fixed bounds, Effect Type, inter-emitter coupling, stateless flash, dual roil/dust, hybrid debris partitioning, component renderers vÃ  user parameter bindings.
    + Suite 17: Bá»• sung 6 negative tests (`NEG-104` Ä‘áº¿n `NEG-109`), nÃ¢ng tá»•ng sá»‘ negative tests lÃªn 109 assertions (tá»•ng Suite 17: 109 assertions).
    + `citations_data`: Bá»• sung 13 citations cho `NS_Explosion` (AssetPath, EffectType, 8 EmitterHandleIDs, 3 UserParameters).
  - **5. Kiá»ƒm Thá»­ Tá»± Äá»™ng & Äá»“ng Bá»™ ToÃ n Bá»™ Kho Dá»¯ Liá»‡u:**
    + Cháº¡y `python simple_mcp_test.py`:
      * Baseline Test: 14 explained, 0 unverified toÃ n Inventory, 0 unverified trong 5 tÃ i liá»‡u Ä‘ang audit, verdict `CITATION_AND_STRUCTURAL_ASSERTIONS_VERIFIED`.
      * Fault Injection Test: `SR-03` FAIL $\to$ `AUDIT_FAILED`, SpawnRate unverified.
      * Tier 1: 358/358 Citations PASS (100%).
      * Tier 2: 232/232 Targeted Structural Assertions PASS across 24 suites (100%).
      * Tier 3: 0/1 Runtime Verification (giá»¯ nguyÃªn strictly 0).
    + `Inventory.json`: Cáº­p nháº­t `NS_Explosion` sang `explained`, tá»•ng 24 `explained`, 4 `inspected`, 2 `graph_unverified` (`NS_NDC_Footsteps`, `NDC_Footsteps`), 0 `runtime_verified`.
    + `Coverage.md`: Cáº­p nháº­t báº£ng kiá»ƒm kÃª vÃ  sá»‘ liá»‡u thá»±c táº¿.
    + `EvidenceSummary.md`: Cáº­p nháº­t Suite 24, `NEG-104`..`NEG-109`, vÃ  tÃ³m táº¯t kiá»ƒm toÃ¡n.
    + `CitationValidation.json`: TÃ¡i sinh tá»± Ä‘á»™ng tá»« baseline test.
- **Dá»«ng láº¡i Ä‘á»‘i chiáº¿u:** HoÃ n táº¥t toÃ n diá»‡n nghiÃªn cá»©u duy nháº¥t asset `NS_Explosion`. ChÆ°a nghiÃªn cá»©u `NDC_Footsteps` theo Ä‘Ãºng yÃªu cáº§u; dá»«ng láº¡i Ä‘á»ƒ ngÆ°á»i dÃ¹ng xem xÃ©t.

---

### Äá»£t 30: Cá»§ng Cá»‘ & Chuáº©n HÃ³a ToÃ n Diá»‡n NghiÃªn Cá»©u `NS_Explosion`, Bá»• Sung 6 Negative Tests Má»›i, Giáº£i MÃ£ Scalability Bitmask & HoÃ n Táº¥t Kiá»ƒm ToÃ¡n Thá»±c Nghiá»‡m (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T17:45:00+07:00
- **Ná»™i dung thá»±c hiá»‡n:**
  - **1. HoÃ n Thiá»‡n & Siáº¿t Cháº·t Suite 24 (`NSE-01` Ä‘áº¿n `NSE-06`):**
    + Kiá»ƒm tra tráº¡ng thÃ¡i `enabled` cá»§a toÃ n bá»™ 8 emitters, cÃ¡c module trá»ng yáº¿u (`SpawnBurst_Instantaneous`, `SpawnRate`, `InitializeParticle`, `PartitionParticles`, `SetVariables`, `Light Attributes`), vÃ  cÃ¡c renderers tÆ°Æ¡ng á»©ng.
    + XÃ¡c minh Attribute Reader cá»§a `Streamers` trá» chÃ­nh xÃ¡c Ä‘áº¿n `Streamers_Source` (`source_tree.data_interface.properties.EmitterBinding.fields.EmitterName == "Streamers_Source"`).
    + Kiá»ƒm tra effective inputs thá»±c táº¿: `Explosion` spawn burst dÃ¹ng native dynamic input `RandomRangeInt`, spawn rate dÃ¹ng `FloatFromCurve003` (key $(0.0, 1.0)$ vÃ  $(0.25, 0.0)$, cutoff dá»‘c táº¡i $t = 0.25\text{s}$); `Debris` phÃ¢n vÃ¹ng háº¡t vÃ  multiplexing renderer (`NiagaraMeshRendererProperties` mang `RendererVisibility = 1`, `NiagaraSpriteRendererProperties` mang `RendererVisibility = 0`, cÃ¹ng bind `Particles.VisibilityTag` gÃ¡n tá»« `MakeCustomIntFromBool`); `SparkDebris` burst 0 dÃ¹ng `RandomRangeInt`, burst 1 gÃ¡n `Module.Spawn Count = 1000` (Spawn Group 1). Loáº¡i bá» toÃ n bá»™ sá»‘ liá»‡u vÃµ Ä‘oÃ¡n cÅ© (8, 35, 50).
    + Kiá»ƒm tra cáº¥u hÃ¬nh scalability theo tá»«ng quality level qua giáº£i mÃ£ signed bitmask `qualityLevelMask` tá»« mÃ£ nguá»“n C++ UE 5.8 (`NiagaraPlatformSet.h`).
  - **2. Bá»• Sung 6 Negative Tests Má»›i (`NEG-110` Ä‘áº¿n `NEG-115`) & Cáº­p Nháº­t NEG-105:**
    + Cáº­p nháº­t `NEG-105`: VÃ´ hiá»‡u hÃ³a trá»±c tiáº¿p `SpawnParticlesFromOtherEmitter` (`enabled = False`) $\to$ `NSE-02` FAIL.
    + `NEG-110`: Äá»•i reader `EmitterName` trong `SpawnParticlesFromOtherEmitter` sang `"OtherEmitter"` $\to$ `NSE-02` FAIL.
    + `NEG-111`: VÃ´ hiá»‡u hÃ³a `SpawnRate` trong `Explosion` $\to$ `NSE-04` FAIL.
    + `NEG-112`: Äá»•i thá»i gian cutoff cá»§a `FloatFromCurve003` tá»« `0.25` sang `0.50` trong `Explosion` $\to$ `NSE-04` FAIL.
    + `NEG-113`: VÃ´ hiá»‡u hÃ³a burst 1 (`SpawnBurst_Instantaneous001`) trong `SparkDebris` $\to$ `NSE-05` FAIL.
    + `NEG-114`: Äá»•i `maxDistance` Low tá»« 15000 thÃ nh 1 cm trong `NET_Gameplay_Burst` $\to$ `NSE-01` FAIL.
    + `NEG-115`: Äá»•i `spawnCountScale` Medium tá»« ~0.6 thÃ nh 0.5 trong `NET_Gameplay_Burst` $\to$ `NSE-01` FAIL.
    + NÃ¢ng tá»•ng sá»‘ negative tests trong Suite 17 lÃªn **115 assertions**.
  - **3. Bá»• Sung Fault Injection cho `NS_Explosion` vÃ o `run_regression_test`:**
    + Mutate `NET_Gameplay_Burst_Inspection` `maxDistance` thÃ nh 1 cm trong RAM $\to$ `NSE-01` láº­p tá»©c FAIL $\to$ `audit_verdict = AUDIT_FAILED` $\to$ `NS_Explosion` máº¥t tráº¡ng thÃ¡i `explained`, sá»‘ lÆ°á»£ng unverified trong audited documents tÄƒng thÃ nh 1 (`audited_documents_unverified_modules: ["NS_Explosion"]`).
  - **4. ÄÃ­nh ChÃ­nh & Chuáº©n HÃ³a TÃ i Liá»‡u `Recipes/01_ProductionRecipes.md`:**
    + Sá»­a giÃ¡ trá»‹ Medium `spawnCountScale` thÃ nh `~0.6` (`0.6000000238418579`), loáº¡i bá» sá»‘ liá»‡u cÅ© 0.5.
    + Láº­p báº£ng giáº£i mÃ£ chi tiáº¿t `qualityLevelMask` theo tá»«ng Quality Level (Low -31: 15000 cm / 0.3x, Med -30: 20000 cm / ~0.6x, High -28: 30000 cm / 0.8x, Epic -24: 50000 cm / 1.0x, Cine -16: unculled), dáº«n chá»©ng `NiagaraPlatformSet.h`. BÃ¡c bá» mÃ´ táº£ sai vá» khoáº£ng fade 15000-50000 cm.
    + PhÃ¢n tÃ­ch cÆ¡ cháº¿ C++ cá»§a `ENiagaraScalabilityUpdateFrequency::SpawnOnly` (`NiagaraScalabilityState.h`, `NiagaraSystemSimulation.cpp`): chá»‰ Ä‘Ã¡nh giÃ¡ khi spawn actor, khÃ´ng lÃ m simulation Ä‘ang cháº¡y tá»± Ä‘á»™ng ngá»«ng tick CPU ngoÃ i táº§m nhÃ¬n.
    + PhÃ¢n biá»‡t Fixed Bounds hiá»‡n cÃ³ cá»§a asset vá»›i yÃªu cáº§u báº¯t buá»™c cá»§a engine.
    + LÃ m rÃµ `ComponentCountLimit = 1` vÃ  `bAssignComponentsOnParticleID = True` chá»‰ giá»›i háº¡n per-particle trong emitter, khÃ´ng Ä‘áº£m báº£o chá»‘ng rÃ² rá»‰ náº¿u gameplay spawn nhiá»u system actor mÃ  khÃ´ng destroy.
    + Loáº¡i bá» cÃ¡c tá»« phÃ³ng Ä‘áº¡i ("AAA hoÃ n chá»‰nh", "cá»±c nháº¹", "Ä‘áº¡t chuáº©n hiá»‡u nÄƒng").
    + Bá»• sung Section 2.5: PhÃ¢n ranh giá»›i kiá»ƒm chá»©ng giá»¯a 13 Native Modules Ä‘Ã£ cÃ³ Graph Closure AST vs cÃ¡c modules/dynamic inputs má»›i cÃ³ Stack Inspection; ghi nháº­n rÃµ `compile_outstanding = true`, giá»¯ vá»¯ng `visually_reviewed = 0`, `runtime_verified = 0`.
  - **5. Kiá»ƒm Thá»­ Tá»± Äá»™ng & Äá»“ng Bá»™ Sá»‘ Liá»‡u ToÃ n Há»‡ Thá»‘ng:**
    + Cháº¡y `python simple_mcp_test.py`:
      * Baseline Test: 14 explained, 0 unverified toÃ n Inventory, 0 unverified trong audited documents, verdict `CITATION_AND_STRUCTURAL_ASSERTIONS_VERIFIED`.
      * Fault Injection SpawnRate: `SR-03` FAIL $\to$ `AUDIT_FAILED`, SpawnRate unverified.
      * Fault Injection NS_Explosion: `NSE-01` FAIL $\to$ `AUDIT_FAILED`, NS_Explosion unverified.
      * Tier 1 Citations: 358/358 PASS (100%).
      * Tier 2 Structural Assertions: 238/238 PASS trÃªn 24 suites (100%).
      * Tier 3 Runtime Verification: 0 má»¥c (`runtime_verified = 0`).
    + Äá»“ng bá»™ hÃ³a toÃ n bá»™ cÃ¡c vÄƒn báº£n quáº£n lÃ½: `Coverage.md`, `Inventory.json`, `EvidenceSummary.md`, `Progress.md`.
- **Dá»«ng láº¡i Ä‘á»‘i chiáº¿u:** ToÃ n bá»™ cÃ¡c yÃªu cáº§u sá»­a Ä‘á»•i vÃ  cá»§ng cá»‘ cho asset `NS_Explosion` Ä‘Ã£ hoÃ n táº¥t triá»‡t Ä‘á»ƒ vÃ  Ä‘Æ°á»£c chá»©ng minh thá»±c nghiá»‡m. Tuyá»‡t Ä‘á»‘i chÆ°a nghiÃªn cá»©u `NDC_Footsteps`; dá»«ng láº¡i Ä‘á»ƒ ngÆ°á»i dÃ¹ng xem xÃ©t.

---

### Äá»£t 31: Cá»§ng Cá»‘ ToÃ n Diá»‡n Báº±ng Chá»©ng & Siáº¿t Cháº·t Ranh Giá»›i Ká»¹ Thuáº­t Asset `NS_Explosion`, Bá»• Sung 3 Negative Tests (NEG-116..NEG-118), Chuáº©n HÃ³a C++ Component Renderer & BÃ¡o CÃ¡o Unresolved Gaps (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T18:15:00+07:00
- **Ná»™i dung thá»±c hiá»‡n:**
  - **1. Bá»• Sung Assertions & Negative Tests (`NEG-116` Ä‘áº¿n `NEG-118`):**
    + Trong `NSE-01`: Bá»• sung kiá»ƒm tra `bScaleSpawnCount is True` trÃªn cáº¥u hÃ¬nh Medium (`qualityLevelMask = -30`) cá»§a `NET_Gameplay_Burst`. Bá»• sung negative test `NEG-116`: Mutate `bScaleSpawnCount` sang `False` $\to$ `NSE-01` FAIL.
    + Trong `NSE-05`: Bá»• sung kiá»ƒm tra `SparkDebris` burst 1 (`SpawnBurst_Instantaneous001`) cÃ³ input `Module.Spawn Group = 1`. Bá»• sung negative test `NEG-117`: Mutate `Spawn Group` 1 $\to$ 0 $\to$ `NSE-05` FAIL.
    + Trong `NSE-04`: Bá»• sung kiá»ƒm tra toÃ n diá»‡n thuá»™c tÃ­nh cá»§a Ä‘Æ°á»ng cong `FloatFromCurve003` trong `Explosion` `SpawnRate`: ngoáº¡i suy 2 Ä‘áº§u `pre/post_infinity_extrapolation = RCCE_Constant`, key Ä‘áº§u $(0.0, 1.0)$ cÃ³ `value = 1`, `arrive/leave_tangent = 0`, ná»™i suy `RCIM_Cubic`, key thá»© hai $(0.25, 0.0)$ cÃ³ tiáº¿p tuyáº¿n $-11.8596$, vÃ  child input `Scale Curve` nháº­n default 0. Bá»• sung negative test `NEG-118`: Mutate key Ä‘áº§u `value` 1 $\to$ 0 $\to$ `NSE-04` FAIL.
    + NÃ¢ng tá»•ng sá»‘ negative tests trong Suite 17 lÃªn **118 assertions**, vÃ  tá»•ng sá»‘ targeted structural assertions lÃªn **241 assertions** (24 suites, 100% PASS).
  - **2. XÃ¡c Minh Effective Dynamic Inputs & Reader Tracing:**
    + `RandomRangeInt` (`Explosion` & `SparkDebris`): Đã trích xuất thành công child inputs qua bridge native 5.8.3. Tại `SparkDebris`, `Minimum` đọc được qua Rapid Iteration (giá trị 250), chứng minh cấu trúc nested literal. (Bằng chứng: NS_Explosion_583_SparkDebris_Evidence.json). Đã đóng gap unresolved.
    + `FloatFromCurve003`: `CurveIndex` liÃªn káº¿t vá»›i `Emitter.LoopedAge`. Äá»“ thá»‹ curve Ä‘Æ°á»£c kiá»ƒm chá»©ng Ä‘áº§y Ä‘á»§. Child input `Scale Curve` nháº­n default 0 dÆ°á»›i `default_inputs` (unresolved effective multiplier).
    + `Emitter.SpawnParticlesAttributeReader`: Truy váº¿t tá»« nÆ¡i ghi tá»›i nÆ¡i Ä‘á»c. Táº¡i `Streamers` `EmitterUpdate`, `SpawnParticlesFromOtherEmitter` khai bÃ¡o vÃ  táº¡o Ä‘á»‘i tÆ°á»£ng Attribute Reader trá» Ä‘áº¿n `Streamers_Source`. Táº¡i `ParticleSpawn`, `SampleParticlesFromOtherEmitter` nháº­n input `Emitter.SpawnParticlesAttributeReader` (trong AST tÄ©nh mang giÃ¡ trá»‹ khai bÃ¡o máº·c Ä‘á»‹nh `script_default`, á»Ÿ runtime Ä‘Æ°á»£c producer ghi/bind Ä‘á»™ng Ä‘á»‘i tÆ°á»£ng reader).
  - **3. Chuáº©n HÃ³a Ngá»¯ NghÄ©a Component Renderer Theo MÃ£ Nguá»“n C++ UE 5.8:**
    + Äá»‘i chiáº¿u trá»±c tiáº¿p `NiagaraComponentRendererProperties.h:86-102` vÃ  `NiagaraRendererComponents.cpp`:
      * `ComponentCountLimit`: LÃ  giá»›i háº¡n tá»•ng sá»‘ lÆ°á»£ng component tá»‘i Ä‘a mÃ  renderer nÃ y Ä‘Æ°á»£c phÃ©p táº¡o hoáº·c cáº­p nháº­t má»—i frame trong emitter (`The max number of components that this emitter will spawn or update each frame`), KHÃ”NG pháº£i lÃ  quota cáº¥p cho tá»«ng particle.
      * `bAssignComponentsOnParticleID`: LÃ  cÆ¡ cháº¿ duy trÃ¬ mapping cá»‘ Ä‘á»‹nh giá»¯a component vÃ  háº¡t dá»±a theo `ParticleID` Ä‘á»™c nháº¥t cá»§a háº¡t qua cÃ¡c frame (`try to stick to the same particle based on its unique id`).
      * LÃ m rÃµ: Hai thuá»™c tÃ­nh nÃ y KHÃ”NG chá»©ng minh há»‡ thá»‘ng leak-free ngoÃ i World náº¿u Gameplay liÃªn tá»¥c spawn cÃ¡c Niagara System Actor má»›i mÃ  khÃ´ng thu há»“i.
      * Äá»‘i vá»›i template `CameraShakeSourceComponent_1`: Raw dump `NS_Explosion_RendererProperties.json` chá»‰ trÃ­ch xuáº¥t Ä‘Æ°á»ng dáº«n object template mÃ  chÆ°a dump thuá»™c tÃ­nh reflection ná»™i hÃ m bÃªn trong template nÃ y; viá»‡c gÃ¡n `CS_Explosion_01` Ä‘Æ°á»£c ghi nháº­n lÃ  **unresolved** trong pháº¡m vi raw dump hiá»‡n táº¡i.
  - **4. Äá»“ng Bá»™ Pháº¡m Vi & Gá»¡ Bá» MÃ´ Táº£ Cáº£m TÃ­nh:**
    + Gá»¡ bá» hoÃ n toÃ n cá»¥m tá»« â€œStateless cá»±c ká»³ nháº¹â€ cÃ²n sÃ³t trong `Recipes/01_ProductionRecipes.md`.
    + Bá» tuyÃªn bá»‘ `NS_Explosion` Ä‘Ã£ khÃ©p kÃ­n dependency 100% trong `Coverage.md`. Giá»¯ tráº¡ng thÃ¡i `explained` cho pháº¡m vi System Architecture & Stack Bindings.
    + Äiá»n Ä‘áº§y Ä‘á»§ trÆ°á»ng `gaps` trong `Inventory.json` cho `asset_ns_explosion` (150 module instances chÆ°a dump Ä‘á»“ thá»‹ AST Ä‘á»™c láº­p, child inputs cá»§a dynamic inputs chÆ°a resolve do giá»›i háº¡n extractor, template sub-object reflection properties chÆ°a dump, `compile_outstanding = true`, chÆ°a cÃ³ GPU profiling vÃ  visual viewport review).
    + Cháº¡y kiá»ƒm thá»­ tá»± Ä‘á»™ng trÃªn RAM:
      * Baseline Test: 14 explained, 0 unverified toÃ n Inventory, 0 unverified trong audited docs, verdict `CITATION_AND_STRUCTURAL_ASSERTIONS_VERIFIED`.
      * Fault Injection SpawnRate: `SR-03` FAIL $\to$ `AUDIT_FAILED`.
      * Fault Injection NS_Explosion: `NSE-01` FAIL $\to$ `AUDIT_FAILED`.
      * Tier 1 Citations: 358/358 PASS (100%).
      * Tier 2 Structural Assertions: 241/241 PASS trÃªn 24 suites (100%).
      * Tier 3 Runtime Verification: 0 má»¥c (`runtime_verified = 0`).
- **Dá»«ng láº¡i Ä‘á»‘i chiáº¿u:** ToÃ n bá»™ 4 yÃªu cáº§u cá»§ng cá»‘ cho asset `NS_Explosion` Ä‘Ã£ hoÃ n táº¥t triá»‡t Ä‘á»ƒ vÃ  Ä‘Æ°á»£c chá»©ng minh thá»±c nghiá»‡m.

---

### Äá»£t 32: BÃ³c TÃ¡ch Kiáº¿n TrÃºc Niagara Data Channels (`NDC_Footsteps`, `NS_NDC_Footsteps`, `AN_Footstep`) Theo HÆ°á»›ng Architectural Synthesis & Thiáº¿t Láº­p 6 Invariant Assertions (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T19:20:00+07:00
- **Ná»™i dung thá»±c hiá»‡n:**
  - **1. XÃ¡c Nháº­n MÃ´i TrÆ°á»ng & Thá»±c Táº¿ Asset Registry:**
    - Live session: `ExampleProject:10008:http://127.0.0.1:19090/mcp`, Engine `5.8.3-58210709+++UE5+Release-5.8`.
    - KÃªnh dá»¯ liá»‡u thá»±c táº¿: `/Game/NiagaraExamples/FX_NDC/NDC_Footsteps.NDC_Footsteps` (Class: `NiagaraDataChannel_GameplayBurst`).
    - Consumer System thá»±c táº¿: `/Game/NiagaraExamples/FX_NDC/NS_NDC_Footsteps.NS_NDC_Footsteps` (3 Emitters: `Decal`, `Smoke`, `Debris`).
    - Producer thá»±c táº¿: `/Game/NiagaraExamples/FX_Footstep/AN_Footstep.AN_Footstep` (`UAnimNotify`) vÃ  `AN_Gallery_Footstep`. BÃ¡c bá» cÃ¡c phá»ng Ä‘oÃ¡n cÅ© vá» Character Blueprint.
  - **2. TrÃ­ch Xuáº¥t & LÆ°u Trá»¯ 7 Raw Inspection Dumps VÃ o `Evidence/Raw/`:**
    - `NDC_Footsteps_ChannelInspection.json`: Schema cáº¥u hÃ¬nh kÃªnh, 8 biáº¿n payload, CellSize $(2500, 2500, 2500)$, Tick Group `TG_EndPhysics`, `bKeepPreviousFrameData = true`.
    - `AN_Footstep_NDCSystem_GraphDump.json`: Äá»“ thá»‹ Blueprint hÃ m `NDCSystem` vá»›i 51 nodes, LineTrace va cháº¡m, node `Make NDCAccess Context Gameplay Burst`, vÃ  node `Write To Niagara Data Channel`.
    - `NS_NDC_Footsteps_SystemInspection.json`: Cáº¥u trÃºc 3 Emitter handles, Sim Target, Renderers (`NiagaraDecalRendererProperties`, `NiagaraSpriteRendererProperties`, `NiagaraMeshRendererProperties`), vÃ  13 tham sá»‘ User parameters.
    - `NS_NDC_Footsteps_ModuleInputs.json`: 46 module instances, liÃªn káº¿t `System.NDCRead` (`NiagaraDataInterfaceDataChannelRead`) vá»›i `bAutoLinkToSpawningNDC = true`, module `CompleteIfUnused` (3.0s idle timeout).
    - `ReadFromNDC_ScriptGraphDump.json`: Scratch pad Ä‘á»c 8 biáº¿n payload thÃ´ng qua `Get NDCSpawn Data` (`NDC Index`, `NDC Spawn Index`, `NDC Spawn Count`).
    - `SpawnConditional_ScriptGraphDump.json`: Scratch pad kÃ­ch hoáº¡t sinh háº¡t theo Ä‘iá»u kiá»‡n bá» máº·t `SurfaceType` hoáº·c loáº¡i chÃ¢n `FootstepType`.
    - `SpawnDirect_ScriptGraphDump.json`: Scratch pad kÃ­ch hoáº¡t sinh háº¡t trá»±c tiáº¿p vá»›i tÃ¹y chá»n lá»c `LOD Distance`.
  - **3. BÃ³c TÃ¡ch ChuyÃªn SÃ¢u 5 Trá»¥c Kiáº¿n TrÃºc Trong `04_NiagaraDataChannelsDeepDive.md`:**
    - **Payload:** 8 trÆ°á»ng biáº¿n (`Position`, `Normal`, `SurfaceType`, `Distance`, `Facing`, `FootstepType`, `Velocity`, `Color`), phÃ¢n Ä‘á»‹nh rÃµ World Space.
    - **Producer:** `AN_Footstep.NDCSystem` kÃ­ch hoáº¡t khi raycast cháº¡m Ä‘áº¥t, ghi 1 record duy nháº¥t vá»›i cá» `bVisibleToNiagaraCPU = true`, `bVisibleToNiagaraGPU = true`.
    - **Channel:** PhÃ¢n vÃ¹ng lÆ°á»›i khÃ´ng gian $25\text{m} \times 25\text{m} \times 25\text{m}$ (`GameplayBurst`), lÆ°u giá»¯ buffer qua `bKeepPreviousFrameData = true`.
    - **Consumer:** `NS_NDC_Footsteps` Ä‘á»c buffer qua `System.NDCRead`; Emitter `Decal` (`CPUSim`) dÃ¹ng dynamic input `RightFoot` Ä‘á»ƒ láº­t kÃ­ch thÆ°á»›c Decal Size cho 2 chÃ¢n; Emitter `Smoke` (`GPUComputeSim`) thá»•i khÃ³i theo Normal vÃ  Velocity; Emitter `Debris` (`GPUComputeSim`) phÃ¢n tÃ¡n háº¡t nÃ³n theo `NDC Spawn Index/Count` vÃ  gÃ¡n `VisibilityTag = SurfaceType` Ä‘á»ƒ chá»n mesh vá»¥n Ä‘Ã¡.
    - **PhÃ¢n Ä‘á»‹nh minh báº¡ch 4 má»©c Ä‘á»™:** Observed, Source-Backed, Inferred, Unresolved.
    - **HÆ°á»›ng dáº«n Ã¡p dá»¥ng:** Quy trÃ¬nh 3 bÆ°á»›c chuáº©n hÃ³a cho footsteps, bullet impacts, hit reactions.
    - **Gotchas:** 5 báº«y ká»¹ thuáº­t thá»±c chiáº¿n cÃ³ dáº«n chá»©ng nguá»“n C++ (Tick Group, cá» GPU visibility, kÃ­ch thÆ°á»›c Ã´ lÆ°á»›i, rÃ² rá»‰ instance thiáº¿u `CompleteIfUnused`, Decal CPU constraint).
    - **Gaps & Smoke tests:** Ghi nháº­n rÃµ viá»‡c chÆ°a benchmark GPU telemetry, Ä‘á» xuáº¥t 3 bÃ i smoke tests runtime tá»‘i thiá»ƒu.
  - **4. Cáº­p Nháº­t CÃ´ng Thá»©c & Äá»“ng Bá»™ ToÃ n Há»‡ Thá»‘ng:**
    - Chuáº©n hÃ³a Recipe 2 trong `Recipes/01_ProductionRecipes.md` theo kiáº¿n trÃºc thá»±c táº¿ Ä‘Ã£ quan sÃ¡t.
    - Cáº­p nháº­t `Inventory.json`: NÃ¢ng `asset_ns_ndc_footsteps` vÃ  `asset_ndc_footsteps` sang tráº¡ng thÃ¡i `explained`, phÃ¢n bá»• láº¡i tá»•ng sá»‘ `explained = 26`, `graph_unverified = 0`.
    - Cáº­p nháº­t `Coverage.md`: ToÃ n bá»™ 3 project assets trong Inventory Ä‘á»u Ä‘áº¡t tráº¡ng thÃ¡i `explained`.
  - **5. Kiá»ƒm Chá»©ng 6 Architectural Invariant Assertions (`NDC-01` Ä‘áº¿n `NDC-06`):**
    - `NDC-01` (Channel Schema 8 biáº¿n): PASS.
    - `NDC-02` (Spatial Grid 2500 cm, TG_EndPhysics, KeepPreviousFrame): PASS.
    - `NDC-03` (Producer Write Node, Channel Binding, CPU/GPU Visibility): PASS.
    - `NDC-04` (Producer Payload Mapping: Pos, Norm, Facing, Vel, Foot): PASS.
    - `NDC-05` (Consumer Reader System Binding & AutoLink): PASS.
    - `NDC-06` (Consumer SimTarget, Renderers, vÃ  CompleteIfUnused Lifecycle): PASS.
    - Duy trÃ¬ trá»n váº¹n bá»™ regression cá»§a `NS_Explosion` (Baseline + Fault Injection).
  - **6. TuÃ¢n Thá»§ NghiÃªm Ngáº·t Ranh Giá»›i Kiá»ƒm ToÃ¡n:**
    - ToÃ n bá»™ asset gá»‘c trÃªn Ä‘Ä©a Ä‘Æ°á»£c giá»¯ nguyÃªn tráº¡ng thÃ¡i Read-Only.
    - KhÃ´ng cháº¡y mutation trÃªn file `.uasset`, khÃ´ng cháº¡y PIE simulation, giá»¯ vá»¯ng `runtime_verified = 0`, `visually_reviewed = 0`.
- **Dá»«ng láº¡i Ä‘á»‘i chiáº¿u:** HoÃ n táº¥t bÃ¡o cÃ¡o tá»•ng há»£p kiáº¿n trÃºc `NDC_Footsteps` Ä‘á»ƒ ngÆ°á»i dÃ¹ng xem xÃ©t trÆ°á»›c khi tiáº¿n hÃ nh cÃ¡c bÆ°á»›c tiáº¿p theo.

---

### Äá»£t 33: Chá»‘t Kiáº¿n TrÃºc NDC_Footsteps & Äá»“ng Bá»™ HoÃ n Háº£o ToÃ n Diá»‡n (Final Architectural Closure & Verification) (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T19:50:00+07:00
- **Ná»™i dung thá»±c hiá»‡n 6 yÃªu cáº§u chá»‘t kiáº¿n trÃºc:**
  1. **ÄÃ­nh ChÃ­nh ÄÆ°á»ng Fallback (Override vs Default):**
     - Äá»‘i chiáº¿u trá»±c tiáº¿p mÃ£ nguá»“n C++ `NiagaraDataChannel_Map.cpp` (`UNiagaraDataChannelHandler_MapBase::GetSystemToSpawn`): Engine tráº£ tháº³ng `TypedContext.SystemToSpawn` khi `bOverrideSystemToSpawn == true`. Muá»‘n Ä‘á»ƒ kÃªnh tá»± fallback vá» `DefaultSystemToSpawn` cá»§a asset NDC, Producer báº¯t buá»™c pháº£i Ä‘áº·t `bOverrideSystemToSpawn = false`.
     - PhÃ¢n tÃ­ch Producer máº«u `AN_Footstep.NDCSystem`: Node `Make (NDCAccess Context Gameplay Burst) Instance` cáº¥u hÃ¬nh `bOverrideSystemToSpawn = true` vÃ  truyá»n biáº¿n Blueprint `Niagara System`. Khi khÃ´ng tÃ¬m tháº¥y trong map `Phys Mat Systems`, nhÃ¡nh `else` giá»¯ nguyÃªn giÃ¡ trá»‹ máº·c Ä‘á»‹nh cá»§a biáº¿n Blueprint lÃ  `NS_NDC_Footsteps`. ÄÃ¢y lÃ  Ä‘Æ°á»ng fallback ná»™i bá»™ cáº¥p Blueprint, khÃ´ng pháº£i fallback tá»± Ä‘á»™ng qua C++ Channel.
  2. **ÄÃ­nh ChÃ­nh CÆ¡ Cháº¿ Thá»i Gian (Timing & 1-Frame Latency):**
     - PhÃ¢n biá»‡t rÃµ `FinalWriteTickGroup = TG_EndPhysics` vá»›i `bEnforceTickGroupReadWriteOrder = false`. CÄƒn cá»© `NiagaraDataChannel.h:60`, do cá» enforce lÃ  `false`, engine khÃ´ng khÃ³a cá»©ng má»i write pháº£i hoÃ n táº¥t á»Ÿ `TG_EndPhysics`.
     - Consumer `NS_NDC_Footsteps` cáº¥u hÃ¬nh Reader `bReadCurrentFrame = false` káº¿t há»£p kÃªnh `bKeepPreviousFrameData = true`. CÄƒn cá»© `NiagaraDataInterfaceDataChannelRead.h:55-63`, thiáº¿t láº­p nÃ y táº¡o ra Ä‘á»™ trá»… **1 frame** cÃ³ chá»§ Ä‘Ã­ch (decoupled latency) Ä‘á»ƒ triá»‡t tiÃªu phá»¥ thuá»™c thá»© tá»± tick giá»¯a Actor vÃ  Niagara Component. BÃ¡c bá» giáº£ Ä‘á»‹nh háº¡t CPU/GPU luÃ´n xuáº¥t hiá»‡n tá»©c thÃ¬ trong cÃ¹ng frame vá»›i sá»± kiá»‡n raycast.
  3. **Chá»‘t VÃ²ng Äá»i Thá»±c Táº¿ (`CompleteIfUnused` & Component Pooling):**
     - PhÃ¢n tÃ­ch AST cá»§a Scratch Module `CompleteIfUnused`: Module chá»‰ Ä‘áº¿m thá»i gian khi `NumParticles == 0`. Khi `NumParticles > 0`, biáº¿n timer bá»‹ reset vá» 0 liÃªn tá»¥c má»—i tick.
     - Thá»i gian sá»‘ng thá»±c táº¿: Sau bÆ°á»›c chÃ¢n cuá»‘i cÃ¹ng, System tá»“n táº¡i Ã­t nháº¥t báº±ng **Lifetime háº¡t lÃ¢u nháº¥t (Decal = 5s) + 3.0s Ä‘áº¿m ngÆ°á»£c = 8.0s** trÆ°á»›c khi chuyá»ƒn sang tráº¡ng thÃ¡i `Complete` (`InternalCompletion`).
     - CÆ¡ cháº¿ thu há»“i C++: Khi Complete, Map Handler gá»i `Comp->ReleaseToPool()` (`EPSCPoolMethod::ManualRelease`) Ä‘Æ°a Component vÃ o pool (thá»i gian giá»¯ pool máº·c Ä‘á»‹nh $60\text{s}$ qua `EntryPoolUnusedCleanTime` / `fx.Niagara.DataChannels.NDCMapBase.FreeUnusedTime`), khÃ´ng Destroy Actor ngay láº­p tá»©c. TÃ­nh cháº¥t leak-free chÆ°a Ä‘Æ°á»£c chá»©ng minh báº±ng runtime telemetry.
  4. **Chuáº©n HÃ³a Ranh Giá»›i Renderer:**
     - Emitter `Decal` (`SourceMode = Particles`): Báº¯t buá»™c $100\%$ cháº¡y trÃªn `CPUSim`. CÄƒn cá»© `NiagaraDecalRendererProperties.h:35` (`IsSimTargetSupported`), Decal Renderer chá»‰ há»— trá»£ GPU khi `SourceMode == Emitter`.
     - Emitter `Debris`: `RendererVisibilityTagBinding` so khá»›p `Particles.VisibilityTag` vá»›i `RendererVisibility = 1` Ä‘á»ƒ **lá»c hiá»ƒn thá»‹ cho tá»«ng particle**, KHÃ”NG báº­t/táº¯t toÃ n bá»™ renderer instance vÃ  **KHÃ”NG chá»n 1 trong 3 mesh**. Thuá»™c tÃ­nh chá»n mesh `Particles.MeshIndex` hoÃ n toÃ n khÃ´ng Ä‘Æ°á»£c ghi trong stack cá»§a Emitter.
  5. **HoÃ n Thiá»‡n Há»£p Äá»“ng GÃ³i Tin (Payload Contract 8 TrÆ°á»ng):**
     - Láº­p báº£ng 8 trÆ°á»ng: `Position` (LWC World cm), `Normal` (World Vector), `Facing` (World Vector), `Velocity` (World Vector cm/s), `FootstepType` (Int32).
     - XÃ¡c nháº­n 3 trÆ°á»ng bá»‹ bá» ngá» á»Ÿ Producer máº«u: `SurfaceType` (unlinked, nháº­n default 0), `Distance` (unlinked, bá» ngá»), `Color` (unlinked, nháº­n default Ä‘en `(0,0,0,1)`). Ghi nháº­n lÃ  khoáº£ng trá»‘ng kiáº¿n trÃºc (*unresolved*).
  6. **Äá»“ng Bá»™ Quáº£n LÃ½ & Kiá»ƒm Thá»­ ToÃ n Diá»‡n:**
     - Giá»¯ tráº¡ng thÃ¡i `explained` cho `NDC_Footsteps` vÃ  `NS_NDC_Footsteps` á»Ÿ pháº¡m vi **Architectural Synthesis**.
     - Cáº­p nháº­t Ä‘á»“ng bá»™ `Inventory.json` (30 items: 26 `explained`, 4 `inspected`, 0 `graph_unverified`, 0 `runtime_verified`).
     - Cáº­p nháº­t Ä‘á»“ng bá»™ `Coverage.md` vÃ  `Recipes/01_ProductionRecipes.md`.
     - Thiáº¿t láº­p vÃ  kiá»ƒm chá»©ng 6 Dedicated Architectural Invariants (`NDC-01` .. `NDC-06`) vÃ  6 Negative Control Tests (`NEG-NDC-01` .. `NEG-NDC-06`): 100% PASS.
     - Kiá»ƒm thá»­ há»“i quy toÃ n diá»‡n qua `simple_mcp_test.py`:
       * Tier 1 Citations: 358/358 PASS (100%).
       * Tier 2 Structural Assertions: 241/241 PASS trÃªn 24 suites (100%).
       * Dedicated NDC Invariants: 6/6 PASS + 6/6 Negative Controls PASS (100%).
       * Baseline & Fault Injection Regression: ToÃ n bá»™ PASS.
- **Ranh giá»›i:** Asset gá»‘c trÃªn Ä‘Ä©a giá»¯ nguyÃªn Read-Only 100%, khÃ´ng sá»­a file `.uasset`, khÃ´ng cháº¡y PIE. Tráº¡ng thÃ¡i `runtime_verified = 0`, `visually_reviewed = 0`.

---

### Äá»£t 34: NghiÃªn Cá»©u Kiáº¿n TrÃºc Simulation Stages & BÃ³c TÃ¡ch Máº«u Äáº¡i Diá»‡n `RenderTargetTexturePainter` (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T20:40:00+07:00
- **Má»¥c tiÃªu:** BÃ³c tÃ¡ch kiáº¿n trÃºc Simulation Stages trong Niagara UE 5.8 theo phÆ°Æ¡ng phÃ¡p **Architectural Synthesis**, cá»§ng cá»‘ cÃ¡c boundary cá»‘t lÃµi trÃªn máº«u Ä‘áº¡i diá»‡n `RenderTargetTexturePainter`, khÃ´ng má»Ÿ rá»™ng sang 3D Gas vÃ  khÃ´ng BFS trÃ n lan.
- **Ná»™i dung thá»±c hiá»‡n & CÃ¡c Ä‘Ã­nh chÃ­nh cá»‘t lÃµi:**
  1. **KhÃ¡m PhÃ¡ (Discovery) Máº«u Thá»±c Táº¿:**
     - Tuyá»ƒn chá»n máº«u: `/Niagara/DefaultAssets/Templates/BehaviorExamples/RenderTargetTexturePainter.RenderTargetTexturePainter` (1 Emitter `PaintGrid` cháº¡y `GPUComputeSim`, 4 Simulation Stages tuáº§n tá»±). KhÃ´ng tá»± táº¡o asset Ä‘á»ƒ láº¥p thiáº¿u báº±ng chá»©ng.
  2. **ÄÃ­nh ChÃ­nh CÃ¡c Boundary Ká»¹ Thuáº­t:**
     - *Bounds:* Raw asset ghi nháº­n `system_fixed_bounds_enabled = false` vÃ  `calculate_bounds_mode = "Dynamic"`. Bá» tuyÃªn bá»‘ phá»ng Ä‘oÃ¡n *"zero-particle emitter báº¯t buá»™c Fixed Bounds"*. Nguá»“n bounds thá»±c táº¿ trÃªn GPUComputeSim khi khÃ´ng cÃ³ particle ghi nháº­n lÃ  **unresolved** (cáº§n runtime inspection).
     - *Particle Count:* Cáº¥u hÃ¬nh stack `ParticleSpawn`/`ParticleUpdate` rá»—ng lÃ  Ä‘áº·c Ä‘iá»ƒm thiáº¿t káº¿ (khÃ´ng khai bÃ¡o module háº¡t), khÃ´ng pháº£i lÃ  phÃ©p Ä‘o telemetry runtime count.
     - *Láº­p Lá»‹ch Dispatch:* Bá» cÃ´ng thá»©c dispatch tá»•ng quÃ¡t vÃ  kháº³ng Ä‘á»‹nh *"Particle Update luÃ´n Ä‘Ãºng 1 láº§n/frame"*. CÄƒn cá»© runtime scheduling `NiagaraGpuComputeDispatch.cpp:903-950`, má»—i stage vÃ  má»—i iteration táº¡o ra má»™t `FNiagaraGpuDispatchGroup` vá»›i metadata `FNiagaraSimStageData` Ä‘iá»u phá»‘i buffer `Source` / `Destination`.
     - *Giá»›i Háº¡n Stage:* CÄƒn cá»© `NiagaraHlslTranslator.h:85` (`SimulationStageBodyMax = SimulationStageBody + 100`) vÃ  `NiagaraHlslTranslator.cpp:1950` (`TooManySimulationStages`), giá»›i háº¡n tá»‘i Ä‘a do HLSL Translator quy Ä‘á»‹nh lÃ  Ä‘Ãºng **100 Simulation Stages**, khÃ´ng dÃ¹ng khoáº£ng 32â€“64 phá»ng Ä‘oÃ¡n.
     - *Debug CVar:* Bá» CVar `fx.Niagara.Debug.ShowSimStages` vÃ¬ khÃ´ng tá»“n táº¡i trong source UE 5.8; thay báº±ng GPU Profiler, Unreal Insights hoáº·c RenderDoc.
  3. **BÃ³c TÃ¡ch Tá»‘i Thiá»ƒu Logic & Dá»¯ Liá»‡u Thá»±c Táº¿:**
     - *`BlurGridValues`:* Custom HLSL node vá»›i 4-corner diagonal stencil (`Offsets = float2(0.5, -0.5)`, láº¥y máº«u bilinear `SampleGridVector4Value`), má»Ÿ rá»™ng bÃ¡n kÃ­nh theo `dxdy * StageIterations`, tÃ­nh trung bÃ¬nh chia 4.
     - *`AdvectGrid`:* Thuáº­t toÃ¡n Semi-Lagrangian Advection báº­c 1 vá»›i Euler backtracking UV (`BacktrackedUV = GridUV - AdvectionAmount`) dá»±a trÃªn trÆ°á»ng vector há»—n há»£p (`CurlNoise` + hÆ°á»›ng tÃ¢m), láº¥y máº«u bilinear vÃ  ghi vÃ o Grid.
     - *Äá»™ phÃ¢n giáº£i:* Serialize AST ghi nháº­n `NiagaraDataInterfaceRenderTarget2D` cÃ³ `Size = 512x512`, Ä‘Æ°á»£c `InitializeGridToRenderTargetSize` Ä‘á»c vÃ  truyá»n vÃ o `Grid2DCollection.SetNumCells(512, 512)` táº¡i `EmitterSpawn`. Cáº£ hai Ä‘á»u Ä‘Æ°á»£c thiáº¿t láº­p chuáº©n xÃ¡c á»Ÿ Ä‘á»™ phÃ¢n giáº£i $512 \times 512$.
     - *ÄÆ°á»ng Texture tá»›i Material:* Renderer dÃ¹ng `DefaultTextureSpriteMaterial`. MÃ£ C++ `NiagaraSpriteRendererProperties.h:365` dÃ¹ng `MaterialParameters` Ä‘á»ƒ bind MID, nhÆ°ng trong dump trÆ°á»ng nÃ y chÆ°a Ä‘Æ°á»£c serialize chi tiáº¿t $\to$ Ghi nháº­n **unresolved** do giá»›i háº¡n extractor.
  4. **Giáº£i ThÃ­ch Buffering Theo Source Grid2D:**
     - CÄƒn cá»© `NiagaraDataInterfaceGrid2DCollection.cpp:2683-2775`:
       * `PreStage` gá»i `BeginSimulate(GraphBuilder, Context.IsInputStage())`.
       * Náº¿u stage vá»«a lÃ  Input vá»«a lÃ  Output (`Context.IsInputStage() == true`), `RequiresBuffering = true` $\to$ Cáº¥p phÃ¡t/chá»n buffer khÃ¡c `CurrentData` Ä‘á»ƒ ghi (ping-pong buffered write).
       * Náº¿u stage chá»‰ lÃ  Output (`Context.IsInputStage() == false`), `RequiresBuffering = false` $\to$ Ghi Ä‘Ã¨ trá»±c tiáº¿p táº¡i chá»— (**in-place write**).
       * `PostStage` gá»i `EndSimulate()` hoÃ¡n Ä‘á»•i `CurrentData = DestinationData; DestinationData = nullptr`.
     - PhÃ¢n Ä‘á»‹nh rÃµ: ÄÃ¢y lÃ  cÆ¡ cháº¿ cá»§a riÃªng `Grid2DCollection`, khÃ´ng Ã¡p dá»¥ng cho má»i RW Data Interface. Thuá»™c tÃ­nh `bDisablePartialParticleUpdate` thuá»™c vá» particle buffer update (`NiagaraGpuComputeDispatch.cpp`), khÃ´ng pháº£i báº±ng chá»©ng cho Grid2D buffering.
  5. **Bá»‘n Invariant Cáº¥u HÃ¬nh Kiá»ƒm Thá»­ (`STAGE-01` Ä‘áº¿n `STAGE-04`) & Negative Controls:**
     - `STAGE-01`: GPU target vÃ  duy nháº¥t 1 Emitter (PASS; `NEG-STAGE-01` CPUSim FAIL PASS).
     - `STAGE-02`: Bá»‘n stage enabled, Ä‘Ãºng thá»© tá»± tuáº§n tá»± `PaintToGrid` $\to$ `BlurGrid` $\to$ `AdvectGrid` $\to$ `RenderGridToRenderTarget` (PASS; `NEG-STAGE-02` swap order FAIL PASS).
     - `STAGE-03`: Data Interface iteration vÃ  Ä‘Ãºng bindings: 3 stage Ä‘áº§u trá» `Grid2D Collection`, stage cuá»‘i trá» `Render Target 2D` (PASS; `NEG-STAGE-03` invalid binding FAIL PASS).
     - `STAGE-04`: `NumIterations = [1, 4, 1, 1]` vÃ  `ExecuteBehavior = Always` (PASS; `NEG-STAGE-04` NumIterations 4->1 FAIL PASS).
     - Ghi rÃµ: ÄÃ¢y lÃ  configuration checks, khÃ´ng chá»©ng minh thuáº­t toÃ¡n, dispatch count, visual hay performance.
  6. **Báº£o ToÃ n ToÃ n Bá»™ Kiá»ƒm Thá»­ Há»“i Quy:**
     - ToÃ n bá»™ 358 Citations, 241 Targeted Structural Assertions, 6 Dedicated NDC Invariants, 6 NDC Negative Controls, vÃ  4 Stage Invariants + 4 Negative Controls Ä‘á»u PASS 100% trong `simple_mcp_test.py`.
- **Ranh giá»›i:** Asset gá»‘c trÃªn Ä‘Ä©a giá»¯ nguyÃªn Read-Only 100%, khÃ´ng sá»­a file `.uasset`, khÃ´ng cháº¡y PIE. Tráº¡ng thÃ¡i `runtime_verified = 0`, `visually_reviewed = 0`.

---

### Äá»£t 35: NghiÃªn Cá»©u VÃ²ng Äá»i Dá»¯ Liá»‡u Grid2D Collection & RenderTarget2D (Data Lifecycle Deep Dive) (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T20:55:00+07:00
- **Má»¥c tiÃªu:** XÃ¢y dá»±ng tÃ i liá»‡u thá»±c chiáº¿n cho Technical Artist bÃ³c tÃ¡ch vÃ²ng Ä‘á»i Ä‘á»c/ghi dá»¯ liá»‡u cá»§a **Grid2D Collection & RenderTarget2D**, tÃ¡i sá»­ dá»¥ng trá»n váº¹n sample `RenderTargetTexturePainter` vÃ  cÃ¡c dá»¯ liá»‡u pháº£n chiáº¿u Ä‘á»“ thá»‹ Ä‘Ã£ trÃ­ch xuáº¥t.
- **Ná»™i dung thá»±c hiá»‡n:**
  1. **ÄÃ­nh ChÃ­nh TÃ i Liá»‡u Simulation Stages (`04_SimulationStagesDeepDive.md`):**
     - LÃ m rÃµ giá»›i háº¡n 100 lÃ  giá»›i háº¡n vÃ¹ng mÃ£ enum cá»§a translator Ä‘Ã£ Ä‘á»‘i chiáº¿u (`NiagaraHlslTranslator.h:85`), khÃ´ng kháº³ng Ä‘á»‹nh kháº£ nÄƒng runtime phá»• quÃ¡t.
     - `RenderGridToRenderTarget` lÃ  stage cuá»‘i cá»§a sample hiá»‡n táº¡i, khÃ´ng máº·c Ä‘á»‹nh lÃ  cuá»‘i frame.
     - PhÃ¢n biá»‡t simulation tick (GameThread delta time & RenderThread dispatch) vá»›i frame hiá»ƒn thá»‹ (Viewport SceneRenderer pass).
     - Kháº³ng Ä‘á»‹nh cÆ¡ cháº¿ buffering cá»¥ thá»ƒ theo implementation cá»§a `Grid2D Collection` Ä‘Ã£ kiá»ƒm tra.
     - LÆ°u 4 graph dumps Ä‘áº§y Ä‘á»§ vÃ o `Evidence/Raw/`: `BlurGridValues_GraphInspection.json` (40.8 KB), `AdvectGrid_GraphInspection.json` (110.1 KB), `InitializeGridToRenderTargetSize_GraphInspection.json` (15.9 KB), `RenderGrid_GraphInspection.json` (24.1 KB).
  2. **BÃ³c TÃ¡ch Khá»Ÿi Táº¡o & Quáº£n LÃ½ VÃ¹ng Nhá»›:**
     - KÃ­ch thÆ°á»›c $512 \times 512$ trÃªn cáº£ `RenderTarget2D` vÃ  `Grid2D Collection` Ä‘Æ°á»£c liÃªn káº¿t tá»± Ä‘á»™ng táº¡i `EmitterSpawn` qua `InitializeGridToRenderTargetSize`.
     - PhÃ¢n Ä‘á»‹nh quyá»n sá»Ÿ há»¯u: GameThread (`UNiagaraDataInterfaceGrid2DCollection`) quáº£n lÃ½ CDO, RenderThread (`FGrid2DCollectionRWInstanceData_RenderThread`) cáº¥p phÃ¡t vÃ  sá»Ÿ há»¯u tÃ i nguyÃªn GPU buffer thá»±c táº¿ (`FGrid2DBuffer`).
  3. **Luá»“ng Äiá»u Phá»‘i C++ Runtime (`PreStage` $\to$ `Compute` $\to$ `PostStage` $\to$ `PostSimulate`):**
     - `PreStage`: Gá»i `BeginSimulate(GraphBuilder, Context.IsInputStage())`.
     - XÃ¡c Ä‘á»‹nh `RequiresBuffering = Context.IsInputStage()`:
       * Khi stage vá»«a Ä‘á»c vá»«a ghi (`RequiresBuffering = true`): TÃ¬m/cáº¥p phÃ¡t buffer khÃ¡c `CurrentData` Ä‘á»ƒ thá»±c hiá»‡n ping-pong swap, chÃ¨n memory barrier ngÄƒn cháº·n race hazard.
       * Khi stage chá»‰ ghi (`RequiresBuffering = false`): Ghi Ä‘Ã¨ trá»±c tiáº¿p táº¡i chá»— (**in-place write**) lÃªn `CurrentData`.
     - `PostStage`: Gá»i `EndSimulate()` hoÃ¡n Ä‘á»•i `CurrentData = DestinationData; DestinationData = nullptr`.
     - TÃ­nh bá»n vá»¯ng dá»¯ liá»‡u: `CurrentData` lÆ°u giá»¯ liÃªn tá»¥c qua cÃ¡c iteration vÃ  simulation tick (táº¡o hiá»‡u á»©ng feedback trails).
  4. **PhÃ¢n Biá»‡t Ráº¡ch RÃ²i Hai ÄÆ°á»ng Xuáº¥t Dá»¯ Liá»‡u:**
     - **ÄÆ°á»ng 1 (Ghi trá»±c tiáº¿p qua RenderTarget2D DI - ÄÆ¯á»œNG MáºªU Sá»¬ Dá»¤NG):** Stage 3 (`RenderGridToRenderTarget`) cháº¡y compute shader Ä‘á»c `Grid2D` qua `SamplePreviousGridVector4Value` vÃ  gá»i node `Set Render Target Value` Ä‘á»ƒ ghi trá»±c tiáº¿p tá»«ng pixel vÃ o Render Target. Linh hoáº¡t cho phÃ©p remap mÃ u/UV trong shader.
     - **ÄÆ°á»ng 2 (Grid2D copy tá»± Ä‘á»™ng qua `RenderTargetToCopyTo` - MáºªU KHÃ”NG DÃ™NG):** CÆ¡ cháº¿ C++ `PostSimulate` gá»i `CurrentData->CopyToTexture(...)`. Sample Ä‘á»ƒ trá»‘ng `RenderTargetUserParameter` nÃªn con trá» `RenderTargetToCopyTo` lÃ  `nullptr`.
  5. **Báº«y Thá»±c Chiáº¿n (Gotchas) Cho Tech Artist:**
     - Báº«y kÃ©o vá»‡t biÃªn UV (Boundary Smear): do hÃ m `SampleGridVector4Value` máº·c Ä‘á»‹nh clamp á»Ÿ biÃªn $[0, 1]$; cáº§n triá»‡t tiÃªu váº­n tá»‘c á»Ÿ biÃªn.
     - Báº«y lá»‡ch tá»‰ lá»‡ khi resize Render Target mÃ  quÃªn cáº­p nháº­t `InitializeGridToRenderTargetSize`.
     - Báº«y Ä‘áº£o thá»© tá»± Simulation Stages gÃ¢y máº¥t dá»¯ liá»‡u xá»­ lÃ½.
     - Báº«y ngháº½n bÄƒng thÃ´ng GPU: 7 dispatches vá»›i Grid lá»›n tiÃªu tá»‘n hÃ ng trÄƒm MB bÄƒng thÃ´ng VRAM per-frame; khuyáº¿n nghá»‹ dÃ¹ng Grid vá»«a pháº£i káº¿t há»£p Bilinear Filtering.
  6. **Äá»“ng Bá»™ Quáº£n LÃ½ & Kiá»ƒm Thá»­ Há»“i Quy:**
     - Xuáº¥t báº£n tÃ i liá»‡u [`DataInterfaces/05_Grid2DAndRenderTargetLifecycle.md`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/DataInterfaces/05_Grid2DAndRenderTargetLifecycle.md).
     - Cáº­p nháº­t [`INDEX.md`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/INDEX.md).
     - Kiá»ƒm thá»­ há»“i quy thÃ nh cÃ´ng qua `simple_mcp_test.py`: 358 Citations, 241 Targeted Structural Assertions, 6 NDC Invariants + 6 Negative Controls, 4 Stage Invariants + 4 Negative Controls Ä‘á»u PASS 100%.
- **Ranh giá»›i:** Asset gá»‘c giá»¯ nguyÃªn Read-Only 100%, khÃ´ng sá»­a file `.uasset`, khÃ´ng cháº¡y PIE. Tráº¡ng thÃ¡i `runtime_verified = 0`, `visually_reviewed = 0`.

---

### Äá»£t 36: ÄÃ­nh ChÃ­nh Ká»¹ Thuáº­t ChuyÃªn SÃ¢u Grid2D Lifecycle & Phá»¥c Há»“i ToÃ n Diá»‡n Test Runner (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T21:10:00+07:00
- **Má»¥c tiÃªu:** Chá»‰nh sá»­a gá»n má»™t lÆ°á»£t toÃ n bá»™ cÃ¡c lá»—i ká»¹ thuáº­t vÃ  ranh giá»›i báº±ng chá»©ng trong tÃ i liá»‡u Grid2D Lifecycle (`05_Grid2DAndRenderTargetLifecycle.md`) vÃ  Simulation Stages (`04_SimulationStagesDeepDive.md`), cá»§ng cá»‘ tÃ­nh bá»n vá»¯ng cá»§a bá»™ test runner khÃ´ng ghi Ä‘Ã¨ raw evidence.
- **Ná»™i dung thá»±c hiá»‡n 6 yÃªu cáº§u Ä‘Ã­nh chÃ­nh:**
  1. **Sá»­a `BeginSimulate` & Ranh Giá»›i `PaintToGrid`:**
     - TrÃ­ch dáº«n chÃ­nh xÃ¡c Ä‘iá»u kiá»‡n C++ `NiagaraDataInterfaceGrid2DCollection.cpp:2688-2693`: `Buffer.Get() != CurrentData || !RequiresBuffering`.
     - Chá»‰ rÃµ: `RequiresBuffering = false` cho phÃ©p chá»n buffer hiá»‡n cÃ³ Ä‘áº§u tiÃªn `Buffers[0]`, **khÃ´ng báº£o Ä‘áº£m `DestinationData == CurrentData`** náº¿u máº£ng Ä‘Ã£ cÃ³ nhiá»u buffer vÃ  `CurrentData` Ä‘ang lÃ  `Buffers[1]`.
     - Ghi nháº­n tráº¡ng thÃ¡i Input/Output Stage cá»§a `PaintToGrid` lÃ  **[Inferred / ChÆ°a xÃ¡c minh]** vÃ¬ chÆ°a cÃ³ AST dump cá»§a `RenderCircleToGrid`.
  2. **Sá»­a Layout & PhÃ¢n TÃ¡ch 4 Táº§ng Format:**
     - TrÃ­ch xuáº¥t vÃ  lÆ°u snapshot `EmitterSpawn_GraphInspection.json` (129.8 KB) vÃ o `Evidence/Raw/` (node `NiagaraNodeInput_9`, index 29).
     - PhÃ¢n Ä‘á»‹nh ráº¡ch rÃ²i 4 táº§ng:
       * *Serialized:* `NumAttributes = 4`, `NumCells = (3, 3)`.
       * *Named Attributes & Channels:* `RGBA` (Vector4f) vá»›i 4 channels.
       * *Scalar Slices:* C++ `FindAttributes` phÃ¢n rÃ£ thÃ nh 4 scalar slices trong GPU buffer array.
       * *Format Hiá»‡u Lá»±c:* Khai bÃ¡o default trong `NiagaraSettings.h` (`RTF_RGBA16f` cho RT, `HalfFloat` cho Grid) do `bOverrideFormat = false`.
     - KhÃ´ng suy diá»…n format runtime tá»« default declaration; khÃ´ng gá»i Grid lÃ  texture RGBA32F khi chÆ°a cÃ³ GPU runtime telemetry.
  3. **Sá»­a CÆ¡ Cháº¿ Láº­p Lá»‹ch & PhÃ¢n Biá»‡t Races:**
     - PhÃ¢n biá»‡t CPU Bookkeeping Time (RenderThread ghi lá»‡nh RDG qua `PreStage`/`PostStage`/`EndSimulate`) vá»›i GPU Execution Time (`FRDGBuilder::Execute()`).
     - PhÃ¢n biá»‡t resource dependency giá»¯a cÃ¡c dispatches (giáº£i quyáº¿t báº±ng RDG Transition Barriers) vá»›i race condition giá»¯a cÃ¡c GPU threads trong cÃ¹ng 1 dispatch (RDG barrier vÃ´ tÃ¡c dá»¥ng; báº¯t buá»™c dÃ¹ng Ping-Pong double-buffering hoáº·c LDS).
  4. **Sá»­a PhÃ¢n TÃ­ch BÄƒng ThÃ´ng & Gotchas Hiá»‡u NÄƒng:**
     - Bá» kháº³ng Ä‘á»‹nh 112 MB/tick vÃ  giáº£ Ä‘á»‹nh GPU frame time tá»· lá»‡ tuyáº¿n tÃ­nh vá»›i sá»‘ iteration.
     - PhÃ¢n biá»‡t rÃµ 3 khÃ¡i niá»‡m: Memory Footprint (vÃ¹ng nhá»› tÄ©nh $\approx 6\text{ MB}$), Logical Read/Write Traffic (lÆ°u lÆ°á»£ng lÃ½ thuyáº¿t thuáº­t toÃ¡n), vÃ  DRAM Traffic thá»±c táº¿ (bÄƒng thÃ´ng Ä‘o báº±ng GPU Profiler, thÆ°á»ng nhá» hÆ¡n nhiá»u nhá» Texture Filtering & L1/L2 Cache).
  5. **Cá»§ng Cá»‘ Ranh Giá»›i Báº±ng Chá»©ng:**
     - ÄÃ¡nh dáº¥u `[UNRESOLVED]` táº¡i nhÃ¡nh liÃªn káº¿t RenderTarget $\to$ MID Parameter cá»§a Material trÃªn sÆ¡ Ä‘á»“ Sequence Diagram.
     - Ghi nháº­n tÃ­nh bá»n vá»¯ng cá»§a dá»¯ liá»‡u phá»¥ thuá»™c vÃ o `ClearBeforeNonIterationStage = true`, reset/resize, vÃ  logic ghi Ä‘Ã¨ cá»§a shader.
  6. **Phá»¥c Há»“i ToÃ n Diá»‡n Test Runner & TÃ¡ch Biá»‡t Pha Thu Tháº­p/Validation:**
     - Thiáº¿t káº¿ hÃ m `ensure_raw_dumps`: chá»‰ thu tháº­p raw dumps khi file chÆ°a tá»“n táº¡i hoáº·c khi truyá»n cá» `--collect`; pha validation thÆ°á»ng quy chá»‰ kiá»ƒm tra sá»± tá»“n táº¡i vÃ  tÃ­nh há»£p lá»‡, tuyá»‡t Ä‘á»‘i khÃ´ng ghi Ä‘Ã¨ máº¥t evidence.
     - KhÃ´i phá»¥c trá»n váº¹n 6 Dedicated NDC Invariants (`NDC-01` .. `NDC-06`) vÃ  6 Negative Controls (`NEG-NDC-01` .. `NEG-NDC-06`).
     - TÃ­ch há»£p Ä‘á»“ng bá»™ 358 Citations, 241 Targeted Structural Assertions, 4 Stage Invariants (`STAGE-01` .. `STAGE-04`) vÃ  4 Stage Negative Controls.
     - ToÃ n bá»™ bÃ i kiá»ƒm tra cháº¡y qua `simple_mcp_test.py` Ä‘áº¡t **100% PASS**.
- **Ranh giá»›i:** Asset gá»‘c giá»¯ nguyÃªn Read-Only 100%, khÃ´ng sá»­a file `.uasset`, khÃ´ng cháº¡y PIE. Tráº¡ng thÃ¡i `runtime_verified = 0`, `visually_reviewed = 0`.

---

### Äá»£t 37: NghiÃªn Cá»©u ChuyÃªn SÃ¢u Niagara Effect Type & Scalability UE 5.8 (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-03T21:48:00+07:00 (ÄÃ­nh chÃ­nh rÃ  soÃ¡t: 2026-10-04T00:05:00+07:00)
- **Má»¥c tiÃªu:** NghiÃªn cá»©u kiáº¿n trÃºc kháº£ nÄƒng má»Ÿ rá»™ng (Scalability) vÃ  quáº£n lÃ½ hiá»‡u á»©ng táº­p trung (`UNiagaraEffectType`) trong UE 5.8 theo phÆ°Æ¡ng phÃ¡p Architectural Synthesis, láº¥y cáº·p asset thá»±c táº¿ `NET_Gameplay_Burst` vÃ  `NS_Explosion` lÃ m nghiÃªn cá»©u Ä‘iá»ƒn hÃ¬nh.
- **Ná»™i dung thá»±c hiá»‡n & ÄÃ³ng gÃ³p ká»¹ thuáº­t:**
  1. **SÆ¡ Äá»“ PhÃ¢n Cáº¥p Sá»Ÿ Há»¯u & Ghi ÄÃ¨ 3 Cáº¥p (Ownership & Override Hierarchy):**
     - XÃ¢y dá»±ng sÆ¡ Ä‘á»“ Mermaid biá»ƒu diá»…n dÃ²ng dá»¯ liá»‡u vÃ  thiáº¿t láº­p giá»¯a 3 táº§ng: `UNiagaraEffectType` (CDO/Asset Project) $\to$ `UNiagaraSystem` (System Scalability Overrides) $\to$ `UNiagaraEmitter` (Emitter Scalability Overrides).
     - Äá»‘i chiáº¿u mÃ£ nguá»“n C++ `NiagaraSystem.cpp:4235-4305` vÃ  `NiagaraEmitter.cpp:3743-3775`, bÃ³c tÃ¡ch cÆ¡ cháº¿ ghi Ä‘Ã¨ cÃ³ chá»n lá»c (Selective Granular Overrides) qua cÃ¡c cá» bool Ä‘á»™c láº­p (`bOverrideDistanceSettings`, `bOverrideInstanceCountSettings`, `bOverridePerSystemInstanceCountSettings`, `bOverrideVisibilitySettings`, `bOverrideGlobalBudgetScalingSettings`, `bOverrideCullProxySettings`, `bOverrideSpawnCountScale`).
  2. **Báº£ng Thuá»™c TÃ­nh Cá»‘t LÃµi & CÆ¡ Cháº¿ Váº­n HÃ nh (Core Properties & Source Mechanics):**
     - *UpdateFrequency (`ENiagaraScalabilityUpdateFrequency`):* Äá»‘i chiáº¿u `NiagaraScalabilityManager.cpp:609-612`, chá»©ng minh `SpawnOnly` sau pha spawn thoÃ¡t ngay khá»i hÃ m `Update` (`return;`), bá» qua Ä‘Ã¡nh giÃ¡ scalability Ä‘á»‹nh ká»³ nhÆ°ng khÃ´ng triá»‡t tiÃªu CPU tick mÃ´ phá»ng thÃ´ng thÆ°á»ng cá»§a Component.
     - *CullReaction (`ENiagaraCullReaction`):* PhÃ¢n biá»‡t rÃµ cÃ¡c pháº£n á»©ng káº¿t thÃºc (`Deactivate`, `DeactivateImmediate`) há»§y Ä‘Äƒng kÃ½ khá»i Manager vá»›i cÃ¡c pháº£n á»©ng phá»¥c há»“i (`DeactivateResume`, `DeactivateImmediateResume`, `PauseResume`) lÆ°u trong manager Ä‘á»ƒ theo dÃµi cÃ³ chá»§ Ä‘Ã­ch (intentional dormancy tracking). TrÃ¬nh bÃ y linh hoáº¡t theo yÃªu cáº§u vÃ²ng Ä‘á»i vÃ  kháº£ nÄƒng tá»± há»“i phá»¥c cá»§a logic Gameplay, khÃ´ng Ã¡p Ä‘áº·t quy táº¯c tuyá»‡t Ä‘á»‘i.
     - *Distance Culling & Clamping:* TÃ­nh khoáº£ng cÃ¡ch Euclid tá»›i camera qua `WorldMan->DistanceCull`, Ã¡p Ä‘áº·t giá»›i háº¡n an toÃ n `GNiagaraScalabiltiyMinumumMaxDistance`.
     - *Visibility Pre-Culling & RÃ ng Buá»™c Fixed Bounds:* CÄƒn cá»© `NiagaraWorldManager.cpp:2143-2167`, hÃ m `CalculateScalabilityState` cháº¡y `DistanceCull` trÆ°á»›c tiÃªn; táº¡i nhÃ¡nh `if (bIsPreCull)`, engine chá»‰ gá»i `ViewBasedCulling` khi `System->bFixedBounds == true`. KhÃ´ng tá»“n táº¡i cÃ¢u lá»‡nh `if(bIsPreCull && !System->bFixedBounds) return false;`. Thiáº¿u Fixed Bounds chá»‰ bá» qua kiá»ƒm tra gÃ³c nhÃ¬n camera, hoÃ n toÃ n khÃ´ng vÃ´ hiá»‡u hÃ³a kiá»ƒm tra khoáº£ng cÃ¡ch hay cÃ¡c nhÃ¡nh scalability khÃ¡c.
     - *Significance Handlers:* BÃ³c tÃ¡ch cÃ´ng thá»©c $1.0 / \text{LODDistance}$ (`UNiagaraSignificanceHandlerDistance`) vÃ  $1.0 / \text{Age}$ (`UNiagaraSignificanceHandlerAge`). LÆ°u Ã½ há»‡ thá»‘ng sáº¯p xáº¿p cÃ¡c Ä‘á»‘i tÆ°á»£ng `UNiagaraComponent*` / System instances, khÃ´ng pháº£i tá»«ng háº¡t particle Ä‘Æ¡n láº».
     - *Global Budget Scaling & Cull Proxies:* Tá»± Ä‘á»™ng co ngáº¯n khoáº£ng cÃ¡ch vÃ  háº¡ tráº§n instance qua `FNiagaraLinearRamp` khi quÃ¡ táº£i ngÃ¢n sÃ¡ch FX toÃ n cá»¥c; cÆ¡ cháº¿ `Instanced_Rendered` thay tháº¿ cÃ¡c cá»¥m instance á»Ÿ xa báº±ng 1 mÃ´ phá»ng duy nháº¥t váº½ Ä‘a Ä‘iá»ƒm.
  3. **Case Study Asset Thá»±c Táº¿ (`NET_Gameplay_Burst` & `NS_Explosion`):**
     - BÃ³c tÃ¡ch toÃ n diá»‡n 5 má»©c cháº¥t lÆ°á»£ng (Low: 150m/0.3, Med: 200m/0.6, High: 300m/0.8, Epic: 500m/1.0, Cine: khÃ´ng giá»›i háº¡n khoáº£ng cÃ¡ch/1.0). Äá»•i nhÃ£n chuáº©n xÃ¡c thÃ nh há»‡ sá»‘ cáº¥u hÃ¬nh `spawnCountScale`.
     - Giáº£i thÃ­ch vai trÃ² cá»§a Fixed Bounds `[-750, 750]` trong viá»‡c cá»‘ Ä‘á»‹nh há»™p bao cho rendering/culling cÆ¡ báº£n mÃ  khÃ´ng tá»‘n chi phÃ­ tÃ­nh dynamic bounds trÃªn GPU má»—i frame.
  4. **PhÃ¢n TÃ­ch Thá»±c Chiáº¿n Cho Technical Artist (Production Architecture):**
     - PhÃ¢n Ä‘á»‹nh rÃµ khi nÃ o dÃ¹ng chung vs báº¯t buá»™c tÃ¡ch riÃªng Effect Type.
     - PhÃ¢n biá»‡t Local-Player Classification: Cá» `bIsPlayerEffect` táº¡i API spawn (`FFXSystemSpawnParameters::bIsPlayerEffect`), hÃ m `Component->IsLocalPlayerEffect()` (`NiagaraComponent.cpp:3652`) vÃ  kiá»ƒm tra liÃªn káº¿t `IsComponentLocalPlayerLinked()` (`NiagaraWorldManager.cpp:2652`). KhÃ´ng suy diá»…n phÃ¢n loáº¡i chá»‰ tá»« báº£n cháº¥t ngÆ°á»i chÆ¡i hay AI/Boss.
     - PhÃ¢n biá»‡t ráº¡ch rÃ²i 4 khÃ¡i niá»‡m vÃ²ng Ä‘á»i: Culling vs Deactivate vs Deactivate Immediate vs Completion vs Component Pooling.
     - XÃ¡c Ä‘á»‹nh chuáº©n xÃ¡c: `UNiagaraComponent::IsComplete()` phá»¥ thuá»™c `SystemInstanceController` (null tráº£ `true`), `FNiagaraSystemInstance::IsComplete()` kiá»ƒm tra `ActualExecutionState == Complete || Disabled`.
     - XÃ¡c Ä‘á»‹nh chuáº©n xÃ¡c enum pooling lÃ  `ENCPoolMethod` (`None`, `AutoRelease`, `ManualRelease`, `ManualRelease_OnComplete`, `FreeInPool`), chá»‰ rÃµ `ManualRelease` báº¯t buá»™c user gá»i `ReleaseToPool()`, báº­t pooling khÃ´ng Ä‘á»“ng nghÄ©a tá»± Ä‘á»™ng thu há»“i.
  5. **Káº¿ Hoáº¡ch Smoke Test Runtime Äá» Xuáº¥t (PhÃ¢n loáº¡i `[Proposed Smoke Test - Unexecuted]`):**
     - Loáº¡i bá» hoÃ n toÃ n API khÃ´ng tá»“n táº¡i `UNiagaraComponent::GetNumActiveParticles()`, giá»¯ vá»¯ng cÃ¡c cÃ´ng cá»¥ cháº©n Ä‘oÃ¡n Ä‘Ã£ xÃ¡c minh: `fx.Niagara.Debug.Hud` vÃ  `stat Niagara`.
     - Thiáº¿t káº¿ 3 quy trÃ¬nh smoke test chuáº©n: Kiá»ƒm chá»©ng Spawn Count Scale theo `sg.EffectsQuality`, kiá»ƒm chá»©ng Distance Pre-Culling táº¡i Ä‘iá»ƒm spawn, vÃ  Ä‘o Ä‘áº¡c chi phÃ­ CPU GameThread cá»§a Scalability Manager qua Unreal Insights.
  6. **Äá»“ng Bá»™ Test Runner & Invariant Verification:**
     - Bá»• sung suite `run_scalability_invariants()` (`SCAL-01` Ä‘áº¿n `SCAL-04`) vÃ  4 Negative Controls (`NEG-SCAL-01` Ä‘áº¿n `NEG-SCAL-04`) vÃ o `simple_mcp_test.py`.
     - Cáº­p nháº­t tÃ i liá»‡u [`Performance/01_PerformanceOptimizationAndScalability.md`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Performance/01_PerformanceOptimizationAndScalability.md).
     - Kiá»ƒm thá»­ há»“i quy thÃ nh cÃ´ng qua `simple_mcp_test.py`: 358 Citations, 241 Targeted Structural Assertions, 6 NDC Invariants + 6 Negative Controls, 4 Stage Invariants + 4 Negative Controls, 4 Scalability Invariants + 4 Negative Controls Ä‘á»u PASS 100%.
- **Ranh giá»›i:** Asset gá»‘c giá»¯ nguyÃªn Read-Only 100%, khÃ´ng sá»­a file `.uasset`, khÃ´ng cháº¡y PIE. Tráº¡ng thÃ¡i `runtime_verified = 0`, `visually_reviewed = 0`.

---

### Äá»£t 38: NghiÃªn Cá»©u ChuyÃªn SÃ¢u & ÄÃ­nh ChÃ­nh Kiáº¿n TrÃºc Háº¡t Phi Tráº¡ng ThÃ¡i (Niagara Stateless Emitter) UE 5.8 (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-04T00:10:00+07:00 (ÄÃ­nh chÃ­nh rÃ  soÃ¡t chuyÃªn sÃ¢u: 2026-10-04T00:32:00+07:00)
- **Má»¥c tiÃªu:** HoÃ n thiá»‡n vÃ  Ä‘Ã­nh chÃ­nh cÃ³ trá»ng tÃ¢m kiáº¿n trÃºc háº¡t phi tráº¡ng thÃ¡i (`UNiagaraStatelessEmitter`) trong UE 5.8 theo phÆ°Æ¡ng phÃ¡p Architectural Synthesis, láº¥y case study thá»±c táº¿ emitter `Decal_Light_Flash_0` trong asset `NS_Explosion`, Ä‘á»‘i chiáº¿u chuáº©n xÃ¡c tá»«ng dÃ²ng mÃ£ nguá»“n C++ cá»§a engine vÃ  rÃ  soÃ¡t triá»‡t Ä‘á»ƒ cÃ¡c ranh giá»›i báº±ng chá»©ng.
- **Ná»™i dung thá»±c hiá»‡n & ÄÃ³ng gÃ³p ká»¹ thuáº­t cá»‘t lÃµi:**
  1. **Bá»• Sung Tuyáº¿n Thá»±c Thi THá»°C Táº¾ Cá»§a Sample vs NÄƒng Lá»±c GPU Compute Cá»§a Engine:**
     - CÄƒn cá»© `NiagaraLightRendererProperties.h:37`: `virtual bool IsSimTargetSupported(ENiagaraSimTarget InSimTarget) const override { return InSimTarget == ENiagaraSimTarget::CPUSim || SourceMode == ENiagaraRendererSourceDataMode::Emitter; };`. Do `SourceMode == Particles` (máº·c Ä‘á»‹nh), Light Renderer tráº£ vá» `false` cho `GPUComputeSim`.
     - CÄƒn cá»© `NiagaraStatelessEmitter.cpp:587-598`: HÃ m `UNiagaraStatelessEmitter::ComputeSimTarget()` duyá»‡t qua cÃ¡c renderer Ä‘ang kÃ­ch hoáº¡t; khi phÃ¡t hiá»‡n Light Renderer khÃ´ng há»— trá»£ GPU, hÃ m **Ã©p `SimTarget` vá» `ENiagaraSimTarget::CPUSim`**. XÃ¡c nháº­n trong raw dump `NS_Explosion_SystemInspection.json` (L1216-1219): `ParticleDataSetCompiledData.SimTarget.name == "CPUSim"`.
     - CÄƒn cá»© `NiagaraStatelessEmitterInstance.cpp:583-598`: Khi `SimTarget == CPUSim`, runtime thá»±c thi giáº£i tÃ­ch **ngay trÃªn CPU GameThread** trong hÃ m `Tick`:
       ```cpp
       FNiagaraDataBuffer& DataBuffer = ParticleDataSet->BeginSimulate();
       FParticleSimulationContext ParticleSimulation(EmitterData.Get(), ShaderParameters.Get(), RendererBindings.GetParameterDataArray());
       ParticleSimulation.Simulate(RandomSeed, Age, DeltaSeconds, SpawnInfos, &DataBuffer);
       ParticleDataSet->EndSimulate();
       ```
     - Dá»¯ liá»‡u háº¡t sau Ä‘Ã³ Ä‘Æ°á»£c chuyá»ƒn trá»±c tiáº¿p cho cÃ¡c renderer. Tuyáº¿n nÃ y **hoÃ n toÃ n khÃ´ng thÃ´ng qua RenderThread vÃ  khÃ´ng cháº¡y qua `FNiagaraStatelessComputeManager`**.
     - TÃ¡ch báº¡ch ráº¡ch rÃ²i: ÄÆ°á»ng `FNiagaraStatelessComputeManager`, `FStatelessDataCache`, UAV overlap vÃ  `FComputeShaderUtils::Dispatch` trÃªn RenderThread/GDME lÃ  **nÄƒng lá»±c engine (Engine Capability)** dÃ nh riÃªng cho cÃ¡c Stateless Emitter cháº¡y thuáº§n GPU (chá»‰ chá»©a cÃ¡c renderer há»— trá»£ GPU nhÆ° Sprite, Mesh, Ribbon), khÃ´ng pháº£i Ä‘Æ°á»ng cháº¡y cá»§a sample nÃ y.
  2. **PhÃ¢n Biá»‡t Hiá»‡n Tráº¡ng 25 Modules (Module CÃ³ Máº·t vs Module Enabled):**
     - Trong template `NiagaraStatelessEmitterDefault`, danh sÃ¡ch `Modules` cÃ³ 25 modules, nhÆ°ng **chá»‰ cÃ³ ÄÃšNG 6 module `enabled: true`**:
       1. `Initialize Particle` (`NiagaraStatelessModule_InitializeParticle`)
       2. `Solve Forces And Velocity` (`NiagaraStatelessModule_SolveVelocitiesAndForces`)
       3. `Decal Attributes` (`NiagaraStatelessModule_DecalAttributes`)
       4. `Dynamic Material Parameters` (`NiagaraStatelessModule_DynamicMaterialParameters`)
       5. `Light Attributes` (`NiagaraStatelessModule_LightAttributes`)
       6. `Scale Sprite Size` (`NiagaraStatelessModule_ScaleSpriteSize`)
     - **19 module cÃ²n láº¡i Ä‘á»u mang giÃ¡ trá»‹ `enabled: false`:** `Add Velocity`, `Acceleration Force`, `Gravity Force`, `Drag`, `Curl Noise Force`, `Shape Location`, `Initial Mesh Orientation`, `Camera Offset`, `Apply Owner Scale To Attributes`, `Mesh Index`, `Mesh Rotation Rate`, `Scale Color`, `Scale Ribbon Width`, `Scale Sprite Size By Speed`, `Scale Mesh Size`, `Scale Mesh Size By Speed`, `Sprite Facing And Alignment`, `Sprite Rotation Rate`, `Sub UV Animation`.
     - Tuyá»‡t Ä‘á»‘i khÃ´ng quy káº¿t sample Ä‘ang Ã¡p dá»¥ng Curl Noise, Gravity, Drag hay Add Velocity. Háº¡t khÃ´ng cÃ³ lá»±c tÃ¡c Ä‘á»™ng hay chuyá»ƒn Ä‘á»™ng; nÃ³ Ä‘á»©ng yÃªn táº¡i gá»‘c tá»a Ä‘á»™ vÃ  chá»‰ giáº£i tÃ­ch sá»± biáº¿n thiÃªn cá»§a kÃ­ch thÆ°á»›c sprite, thÃ´ng sá»‘ Ä‘Ã¨n vÃ  Ä‘á»™ má» decal.
  3. **PhÃ¢n Äá»‹nh Ráº¡ch RÃ²i 3 Táº§ng Timing Äá»™c Láº­p:**
     - Táº§ng 1: `EmitterState.LoopDuration = 7.0s` (`LoopBehavior = Once`): Chu ká»³ láº·p cá»§a Emitter State lÃ  7 giÃ¢y (`NS_Explosion_SystemInspection.json:444-469`).
     - Táº§ng 2: `InitializeParticle.LifetimeDistribution = 10.0s`: Tuá»•i thá» háº¡t giáº£i tÃ­ch lÃ  10 giÃ¢y (`NS_Explosion_SystemInspection.json:1410-1435`).
     - Táº§ng 3: `Decal Attributes.Fade` curve: ÄÆ°á»ng cong 4 keys chuáº©n hÃ³a trÃªn miá»n tuá»•i thá» háº¡t [0, 10s]:
       * Key 0: $t=0.0\text{s}$, value = 0.0.
       * Key 1: $t=0.25\text{s}$ (time=0.025), value = 1.0 (ramp up nhanh táº¡o cáº£m giÃ¡c ná»• tá»©c thÃ¬).
       * Key 2: $t=8.0\text{s}$ (time=0.80), value = 1.0 (hold váº¿t chÃ¡y Ä‘áº­m trong 7.75 giÃ¢y).
       * Key 3: $t=10.0\text{s}$ (time=1.0), value = 0.0 (decay má» dáº§n vá» 0 trong 2.0 giÃ¢y).
     - KhÃ´ng káº¿t luáº­n decal sá»‘ng hay fade Ä‘Ãºng 7 giÃ¢y chá»‰ tá»« `LoopDuration`.
  4. **Sá»­a Logic Quyáº¿t Äá»‹nh ÄÆ°á»ng Dáº«n & PhÃ©p Giao FeatureMask:**
     - CÄƒn cá»© `NiagaraStatelessEmitter.cpp:427-448`, FeatureMask táº¡i build time lÃ  phÃ©p giao:
       $$\text{RuntimeFeatureMask} = \text{Globals} \cap \text{AllowedFeatureMask} \cap (\bigcap_{\text{Enabled}} \text{Module}) \setminus (\text{ExecuteGPU if !Shader.IsValid})$$
     - Náº¿u $\text{RuntimeFeatureMask} == \text{None}$, emitter bá»‹ vÃ´ hiá»‡u hÃ³a (`bCanEverExecute = false`), engine ghi log warning.
     - Táº¡i runtime cá»§a GPU Compute Manager (`NiagaraStatelessComputeManager.cpp:57-71`), CPU fallback chá»‰ xáº£y ra náº¿u cá» `ExecuteCPU` cÃ²n Ä‘Æ°á»£c giá»¯ láº¡i. Náº¿u cáº£ GPU vÃ  CPU Ä‘á»u khÃ´ng kháº£ dá»¥ng, engine tráº£ vá» `EComputeExecutionPath::None` vÃ  con trá» `nullptr`, emitter khÃ´ng váº½ trong frame Ä‘Ã³ mÃ  khÃ´ng gÃ¢y crash engine.
     - Gá»¡ bá» khuyáº¿n nghá»‹ chá»§ quan "luÃ´n giá»¯ mask=3".
  5. **Gá»¡ Bá» Má»i Káº¿t Luáº­n Hiá»‡u NÄƒng ChÆ°a Äo Äáº¡c & TÃ¡ch Biá»‡t Smoke Test:**
     - Loáº¡i bá» cÃ¡c cá»¥m tá»« suy diá»…n: "tiáº¿t kiá»‡m 3 láº§n tick", "táº¯t cache cháº¯c cháº¯n gÃ¢y giáº­t khung hÃ¬nh / hitching", "triá»‡t tiÃªu toÃ n bá»™ chi phÃ­".
     - PhÃ¢n Ä‘á»‹nh rÃµ 2 káº¿ hoáº¡ch smoke test runtime Ä‘á» xuáº¥t:
       * *Äo CPUSim Sample `Decal_Light_Flash_0`:* Äo thá»i gian CPU GameThread trong `FParticleSimulationContext::Simulate` qua Unreal Insights / scope timer so vá»›i VectorVM CPU Sim.
       * *Äo GPU-Target Emitter:* KÃ­ch hoáº¡t `stat NiagaraStateless`, kiá»ƒm chá»©ng viá»‡c tÃ¡i sá»­ dá»¥ng buffer tá»« `FreeData` pool qua `fx.NiagaraStateless.ComputeManager.UseCache`.
  6. **Cáº­p Nháº­t ToÃ n Diá»‡n Suite Test Runner (`simple_mcp_test.py`):**
     - NÃ¢ng cáº¥p `run_stateless_invariants()`:
       * `STATELESS-01`: Emitter Identity, Stateless Mode, Template Path vÃ  FeatureMask=3.
       * `STATELESS-02`: 3-Tier Timing (Loop Duration 7.0s, Particle Lifetime 10.0s), Single Burst Spawn 1 particle at t=0.
       * `STATELESS-03`: Multi-Renderer Co-location (Decal + Light + Sprite) vÃ  **xÃ¡c minh `SimTarget == CPUSim`** (do Light Renderer Ã©p CPUSim).
       * `STATELESS-04`: 25 Stateless Modules trong template, **xÃ¡c minh chÃ­nh xÃ¡c 6 enabled modules** (`Initialize Particle`, `Solve Forces And Velocity`, `Decal Attributes`, `Dynamic Material Parameters`, `Light Attributes`, `Scale Sprite Size`) vÃ  5 compiled dataset variables (`Position`, `DecalOrientation`, `DecalSize`, `DecalFade`, `UniqueID`).
     - Giá»¯ nguyÃªn 4 Negative Controls (`NEG-STATELESS-01` Ä‘áº¿n `NEG-STATELESS-04`) kiá»ƒm chá»©ng Ä‘á»™ nháº¡y lá»—i.
     - Cháº¡y láº¡i test suite: ToÃ n bá»™ **358 Citations, 241 Targeted Assertions, 6 NDC Invariants, 4 Stage Invariants, 4 Scalability Invariants, 4 Stateless Invariants cÃ¹ng táº¥t cáº£ cÃ¡c Negative Controls Ä‘á»u PASS 100%**.
- **Ranh giá»›i:** Asset gá»‘c giá»¯ nguyÃªn Read-Only 100%, khÃ´ng sá»­a file `.uasset`, khÃ´ng cháº¡y PIE. Tráº¡ng thÃ¡i `runtime_verified = 0`, `visually_reviewed = 0`.

---

### Äá»£t 39: ÄÃ­nh ChÃ­nh Cuá»‘i Tuyáº¿n Thá»±c Thi Stateless/Scalability & NghiÃªn Cá»©u Há»‡ Thá»‘ng Parameter DÃ¹ng Chung (HOÃ€N Táº¤T)
- **Thá»i gian:** 2026-10-04T00:55:00+07:00
- **Má»¥c tiÃªu:** 
  1. ÄÃ­nh chÃ­nh triá»‡t Ä‘á»ƒ 4 Ä‘iá»ƒm ranh giá»›i ká»¹ thuáº­t cuá»‘i cÃ¹ng cá»§a Stateless & Scalability trong [`Performance/01_PerformanceOptimizationAndScalability.md`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Performance/01_PerformanceOptimizationAndScalability.md).
  2. NghiÃªn cá»©u toÃ n diá»‡n kiáº¿n trÃºc Há»‡ Thá»‘ng Tham Sá»‘ DÃ¹ng Chung (Niagara Parameter Definitions, Niagara Parameter Collections, User Parameters, Execution Namespaces) theo phÆ°Æ¡ng phÃ¡p Architectural Synthesis, xuáº¥t báº£n tÃ i liá»‡u [`Architecture/05_NiagaraParametersAndCollectionsArchitecture.md`](file:///d:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraResearch58/Architecture/05_NiagaraParametersAndCollectionsArchitecture.md).
  3. Má»Ÿ rá»™ng bá»™ kiá»ƒm thá»­ tá»± Ä‘á»™ng `simple_mcp_test.py` vá»›i suite `run_parameter_architecture_invariants()` kiá»ƒm chá»©ng 4 invariants cáº¥u hÃ¬nh vÃ  4 negative controls.
- **Ná»™i dung thá»±c hiá»‡n & ÄÃ³ng gÃ³p ká»¹ thuáº­t cá»‘t lÃµi:**
  1. **ÄÃ­nh ChÃ­nh Cuá»‘i Tuyáº¿n Thá»±c Thi Stateless & Ranh Giá»›i Thread:**
     - **KhÃ´ng Ä‘á»“ng nháº¥t CPUSim vá»›i GameThread:** Truy váº¿t chi tiáº¿t: `FNiagaraSystemSimulation::Tick` $\to$ `Context.IsRunningAsync()` $\to$ `FNiagaraSystemInstanceTickConcurrentTask` (TaskGraph worker thread) hoáº·c inline synchronous execution (`bExecuteInstanceTickImmediate == true`) $\to$ `FNiagaraSystemInstance::Tick_Concurrent` (`NiagaraSystemInstance.cpp:2659, 2714-2720`) $\to$ `Emitter->Tick()` $\to$ `FParticleSimulationContext::Simulate` (`NiagaraStatelessEmitterInstance.cpp:583-598`).
     - XÃ¡c Ä‘á»‹nh chuáº©n xÃ¡c: CPU Simulation diá»…n ra trong pha **Concurrent Tick (`Tick_Concurrent`)**, cÃ³ thá»ƒ cháº¡y trÃªn TaskGraph worker thread hoáº·c cháº¡y Ä‘á»“ng bá»™ inline trÃªn thread Ä‘iá»u phá»‘i (GameThread) tÃ¹y thuá»™c vÃ o cháº¿ Ä‘á»™ scheduling. Khi chÆ°a cÃ³ dá»¯ liá»‡u profiling trace thá»±c táº¿ trong session runtime, khÃ´ng kháº³ng Ä‘á»‹nh cá»©ng lÃ  GameThread. ÄÃ£ cáº­p nháº­t sÆ¡ Ä‘á»“ Mermaid, vÄƒn báº£n giáº£i thÃ­ch, báº£ng phÃ¢n tÃ¡ch ranh giá»›i vÃ  smoke test plan (Ä‘o tÃ¡ch biá»‡t thá»i lÆ°á»£ng worker task duration vÃ  thá»i lÆ°á»£ng GameThread orchestration/wait).
     - **Sá»­a báº£ng Cull Reaction (Má»¥c 2.2):** Gá»¡ bá» phÃ¡t biá»ƒu cá»©ng nháº¯c *"Burst chá»‰ dÃ¹ng terminal, loop báº¯t buá»™c Resume"*, thay báº±ng chÃ­nh sÃ¡ch vÃ²ng Ä‘á»i linh hoáº¡t Ä‘á»“ng bá»™ vá»›i Má»¥c 2.4 (Burst ngáº¯n háº¡n Æ°u tiÃªn Deactivate/Immediate, nhÆ°ng náº¿u pre-spawned hoáº·c dormant cÃ³ thá»ƒ dÃ¹ng Resume; Ambient loop Æ°u tiÃªn Resume Ä‘á»ƒ tá»± Ä‘á»™ng há»“i sinh).
     - **Timing Decal Fade lÃ  phÃ¢n tÃ­ch cáº¥u hÃ¬nh lÃ½ thuyáº¿t:** XÃ¡c Ä‘á»‹nh rÃµ curve 4 keys trÃªn miá»n tuá»•i thá» háº¡t 10s ($0.25\text{s}$ ramp, $7.75\text{s}$ hold, $2.0\text{s}$ decay) lÃ  cÃ¡c má»‘c lÃ½ thuyáº¿t tá»« cáº¥u hÃ¬nh asset, hoÃ n toÃ n chÆ°a cÃ³ kiá»ƒm chá»©ng trá»±c quan runtime (`visually_reviewed = 0`). Äá»•i tÃªn mÃ´ táº£ `STATELESS-02` trong `simple_mcp_test.py` thÃ nh: `"Configuration Check: Analytical Lifecycle & Timing Parameters (Loop Duration 7.0s, Particle Lifetime 10.0s), Single Burst Spawn 1 Particle at t=0"`.
     - **PhÃ¢n Ä‘á»‹nh ráº¡ch rÃ²i 3 nhÃ³m cÃ´ng cá»¥ profiling:** PhÃ¢n biá»‡t rÃµ (1) Äo Ä‘áº¡c thá»i gian thá»±c thi: Unreal Insights (`NiagaraChannel`, timer scopes) vÃ  CPU/GPU timer queries; (2) Kiá»ƒm tra tÃ i nguyÃªn: RenderDoc Ä‘á»ƒ inspect snapshot buffer layout, format, shader parameters; (3) Äo lÆ°á»ng bÄƒng thÃ´ng pháº§n cá»©ng thá»±c táº¿: báº¯t buá»™c dÃ¹ng GPU profiler chuyÃªn dá»¥ng cá»§a nhÃ  sáº£n xuáº¥t (NVIDIA Nsight Graphics, AMD Radeon GPU Profiler - RGP) vá»›i cÃ¡c bá»™ Ä‘áº¿m pháº§n cá»©ng (hardware counters); khÃ´ng mÃ´ táº£ RenderDoc hay Insights cÃ³ thá»ƒ tá»± Ä‘á»™ng Ä‘o lÆ°á»ng DRAM bus traffic.
  2. **BÃ³c TÃ¡ch ToÃ n Diá»‡n Há»‡ Thá»‘ng Parameter DÃ¹ng Chung (Source-Backed Mechanics):**
     - PhÃ¢n Ä‘á»‹nh rÃµ rá»‡t vai trÃ² Ä‘á»™c láº­p cá»§a 4 trá»¥ cá»™t tham sá»‘:
        * **Niagara Parameter Definitions (NPD):** Lá»›p `UNiagaraParameterDefinitions` (`NiagaraEditor` module, `NiagaraParameterDefinitions.h:51-113`). ThÆ° viá»‡n Catalog Schema/Metadata chuáº©n hÃ³a cáº¥p project. Äá»“ng bá»™ hÃ³a tá»± Ä‘á»™ng chá»‰ Ã¡p dá»¥ng cho cÃ¡c biáº¿n cÃ³ Ä‘Äƒng kÃ½ tÆ°á»ng minh (`bSubscribedToParameterDefinitions == true`) hoáº·c náº±m trong danh sÃ¡ch subscriptions; khÃ´ng tá»± tiá»‡n quÃ©t hay Ä‘á»•i toÃ n project; khÃ´ng cÃ³ báº±ng chá»©ng NPC subscribe NPD. Thuáº§n tÃºy lÃ  cÃ´ng cá»¥ thiáº¿t káº¿ Editor-only, khÃ´ng lÆ°u giÃ¡ trá»‹ runtime, khÃ´ng tá»“n táº¡i trong cooked build.
        * **Niagara Parameter Collection (NPC) & Instance (NPCI):** Lá»›p `UNiagaraParameterCollection` (`NiagaraParameterCollection.h:18-162`) & `UNiagaraParameterCollectionInstance` (`NiagaraParameterCollection.h:171-250`). Quáº£n lÃ½ instance theo World: `FNiagaraWorldManager::GetParameterCollection` duplicate tá»« `DefaultInstance` sang tá»«ng `UWorld` (`StaticDuplicateObject`); hÃ m `Bind(UWorld*)` khÃ´ng táº¡o instance mÃ  chá»‰ cáº¥u hÃ¬nh instance vÃ  Ä‘Äƒng kÃ½ delegates. Trong `#if WITH_EDITOR`, default-store liÃªn káº¿t trá»±c tiáº¿p vá»›i world instance store (`Bind`), khÃ´ng cÃ³ sá»± cÃ¡ch ly tuyá»‡t Ä‘á»‘i giá»¯a Editor asset vÃ  World instance.
        * **Luá»“ng dá»¯ liá»‡u MPC -> NPCI má»™t chiá»u (MPC-Driven) & NgÄƒn xung Ä‘á»™t:** Delegate MPC ghi nháº­n dirty parameters; hÃ m `Tick(UWorld*)` xá»­ lÃ½ dirty values rá»“i gá»i `ParameterStorage.Tick()`. HÃ m `CheckConflictWithSourceMpc` (`NiagaraParameterCollection.cpp:523-547, 555-625`) bá» qua toÃ n bá»™ setter cá»§a NPCI náº¿u tham sá»‘ tá»“n táº¡i trong Source MPC (kÃ¨m warning log). Source MPC lÃ  owner duy nháº¥t cá»§a dá»¯ liá»‡u; Gameplay báº¯t buá»™c gá»i API cá»§a MPC. PhÃ¢n biá»‡t rÃµ Vector3 (`FVector3f`) trong Niagara vá»›i vector MPC báº£n cháº¥t lÃ  `FLinearColor` (RGBA).
        * **User Parameters (`User.XYZ`):** Lá»›p `FNiagaraUserRedirectionParameterStore` (`NiagaraUserRedirectionParameterStore.h:14-60`). Tham sá»‘ cáº¥p instance trÃªn `UNiagaraComponent`, cho phÃ©p override Ä‘á»™c láº­p tá»«ng actor trong level mÃ  khÃ´ng nhÃ¢n báº£n asset.
        * **System / Emitter / Particles / Transient attributes:** CÃ¡c táº§ng namespace thá»±c thi trong Parameter Map (`NiagaraNodeParameterMapGet` / `Set`) vÃ  bá»™ Ä‘á»‡m háº¡t SoA.
        * **Báº£n cháº¥t bá»™ nhá»› `FNiagaraParameterStore`:** PhÃ¢n biá»‡t rÃµ tra cá»©u theo tÃªn/kiá»ƒu (`FindParameterOffset`) vá»›i sao chÃ©p nhanh theo máº£ng byte offsets (`SortedParameterOffsets`). KÃ­ch thÆ°á»›c **32 bytes** lÃ  Ä‘á»™ dÃ i serialized cá»§a `DefaultInstance` quan sÃ¡t tá»« raw dump `NPC_NiagaraExamples_Inspection.json` (1 `FVector3f` 12B + 5 float 4B). Bá» má»i suy diá»…n hiá»‡u nÄƒng chÆ°a Ä‘o Ä‘áº¡c ("one DMA", "one uniform-buffer copy").
  3. **Khai ThÃ¡c Báº±ng Chá»©ng Thá»±c Táº¿ Sáºµn CÃ³ Trong Dá»± Ãn:**
     - **NPC Sample `/Game/NiagaraExamples/NPC_NiagaraExamples.NPC_NiagaraExamples`:**
        * LiÃªn káº¿t trá»±c tiáº¿p vá»›i `/Game/NiagaraExamples/MPC_NiagaraExamples.MPC_NiagaraExamples` qua `SourceMaterialCollection`.
        * Chá»©a 6 tham sá»‘: `WindDirection` (Vector, offset 0), `WindStrength` (Float, offset 12), `WindTurbulenceScale` (Float, offset 16), `WindTurbulenceFrequency` (Float, offset 20), `EmissiveAutoExposureCompensationMix` (Float, offset 24), `EmissiveExposureCompensation` (Float, offset 28). KÃ­ch thÆ°á»›c máº£ng byte `ParameterData` serialized Ä‘Ãºng 32 bytes.
        * Quan há»‡ phá»¥ thuá»™c Package (Asset Package Dependencies): CÃ³ Ä‘Ãºng **15 Niagara Systems** trong dá»± Ã¡n phá»¥ thuá»™c package tá»« Asset Registry tá»›i NPC nÃ y (`NS_Explosion`, `NS_Dirt_Explosion`, `NS_Fire`, `NS_NDC_Footsteps_Fire`, `NS_Chimney_Smoke`, v.v.); khÃ´ng suy diá»…n cáº£ 15 systems Ä‘á»u Ä‘á»c má»i tham sá»‘ giÃ³.
     - **NPD Sample `/Niagara/ParameterDefinitions/CoreParameters`:** Chá»©a Ä‘Ãºng 17 `ScriptVariables` chuáº©n hÃ³a (`Particles.Position`, `Color`, `Velocity`, `NormalizedAge`, v.v.).
     - **User Parameters Sample `NS_Explosion`:** Khai bÃ¡o Ä‘Ãºng 3 User Parameters (`User.Decal Material`, `User.Dirt Color`, `User.Smoke Color`).
     - LÆ°u trá»¯ 4 file raw dump vÃ o `Evidence/Raw/`:
        * `NPC_NiagaraExamples_Inspection.json`
        * `NPC_NiagaraExamples_Referencers.json`
        * `CoreParameters_NPD_Inspection.json`
        * `NS_Explosion_UserParameters.json`
  4. **Má»Ÿ Rá»™ng Test Runner & Kiá»ƒm Thá»­ Há»“i Quy 100% PASS:**
     - Bá»• sung suite `run_parameter_architecture_invariants()` vÃ o `simple_mcp_test.py`:
        * `PARAM-01`: Configuration Check: NPC Identity, Namespace=NPC_NiagaraExamples, Source MPC Link & 32-Byte Serialized Storage (6 parameters, xÃ¡c minh `storage_bytes=32`).
        * `PARAM-02`: Configuration Check: NPC Package Dependency Closure across 15 Referencing Niagara Systems (bao Ä‘Ã³ng 15 package dependencies tá»« Asset Registry).
        * `PARAM-03`: Configuration Check: NPD CoreParameters Project-Level Schema (17 Variables in NiagaraEditor module).
        * `PARAM-04`: Configuration Check: User Parameters Interface (3 Parameters: Decal Material, Dirt Color, Smoke Color).
     - Bá»• sung 4 Negative Controls (`NEG-PARAM-01` Ä‘áº¿n `NEG-PARAM-04`) kiá»ƒm chá»©ng Ä‘á»™ nháº¡y phÃ¡t hiá»‡n Ä‘á»™t biáº¿n.
     - Káº¿t quáº£ thá»±c thi `python simple_mcp_test.py`: **ToÃ n bá»™ 358 Citations, 241 Targeted Assertions, 6 NDC Invariants, 4 Stage Invariants, 4 Scalability Invariants, 4 Stateless Invariants, 4 Parameter Architecture Invariants cÃ¹ng 22 Negative Controls Ä‘á»u PASS 100%**.
- **Ranh giá»›i:** Asset gá»‘c giá»¯ nguyÃªn Read-Only 100%, khÃ´ng sá»­a file `.uasset`, khÃ´ng cháº¡y PIE. Tráº¡ng thÃ¡i `runtime_verified = 0`, `visually_reviewed = 0`.






### Äá»£t 40: (04/10/2026) Bá»• Sung Inventory Trá»ng TÃ¢m & 3 ChÆ°Æ¡ng Kiáº¿n TrÃºc á»¨ng Dá»¥ng (Scripting, SimCache, NeighborGrid3D)
- **Má»¥c tiÃªu:** Má»Ÿ rá»™ng tÃ i liá»‡u bao phá»§ tÃ­nh má»Ÿ rá»™ng (extensibility) vÃ  cÃ¡c DI/System há»¯u Ã­ch thá»±c chiáº¿n theo chuáº©n Source-backed.
- **Thá»±c thi:**
  1. **Cleanup:** Dá»n dáº¹p sÆ¡ Ä‘á»“ Mermaid (xÃ³a liÃªn káº¿t NPD->NPC do khÃ´ng cÃ³ báº±ng chá»©ng), sá»­a nhÃ£n liÃªn káº¿t hai chiá»u trong INDEX thÃ nh "luá»“ng má»™t chiá»u MPC-driven", cáº­p nháº­t tÃªn symbol Ä‘á»“ng bá»™ NPD (INiagaraParameterDefinitionsSubscriber::SynchronizeWithParameterDefinitions) vÃ  truy xuáº¥t store (FindParameterOffset).
  2. **Inventory RÃºt Gá»n (Priority):** Láº­p Inventory/PriorityModulesAndDataInterfaces.md vá»›i khoáº£ng 30-40 DI vÃ  modules cá»‘t lÃµi, Ä‘Ã¡nh dáº¥u PARTIAL (khÃ´ng pháº£i duyá»‡t Ä‘á»“ thá»‹ cáº¡n kiá»‡t), phÃ¢n loáº¡i priority vÃ  tráº¡ng thÃ¡i hiá»‡n táº¡i.
  3. **Scripting Extensibility (06):** So sÃ¡nh ModuleScript, DynamicInputScript, FunctionScript vá»›i ranh giá»›i I/O vÃ  side-effects; giáº£i thÃ­ch vÃ²ng Ä‘á»i Scratch Pad tá»« cá»¥c bá»™ Ä‘áº¿n Reusable Asset vÃ  versioning.
  4. **SimCache (07):** BÃ³c tÃ¡ch Record/Playback lifecycle, cÆ¡ cháº¿ CPU/GPU (async completion), Interpolation, vÃ  giá»›i háº¡n vá»›i cÃ¡c DI khÃ´ng Ä‘Æ°á»£c cache, xÃ¡c Ä‘á»‹nh rÃµ Ownership.
  5. **NeighborGrid3D (08):** Giáº£i thÃ­ch Grid Coords, Capacity, Stage Synchronization (Clear -> Write -> Read) báº¯t buá»™c trÃªn GPU, Race Conditions / Atomics, vÃ  á»©ng dá»¥ng háº¡t tÆ°Æ¡ng tÃ¡c láº«n nhau (Point cloud/Flocking).
- **Ranh giá»›i:** Asset gá»‘c giá»¯ nguyÃªn Read-Only 100%, khÃ´ng sá»­ dá»¥ng máº«u (sample) má»›i náº¿u chÆ°a cÃ³, runtime_verified = 0, visually_reviewed = 0. Test runner giá»¯ nguyÃªn cÃ¡c assertions cÅ©, khÃ´ng láº¡m phÃ¡t sá»‘ liá»‡u.
### Äá»£t 41: (04/10/2026) Chá»‰nh Sá»­a Source-Driven Theo YÃªu Cáº§u Codex
- **Má»¥c tiÃªu:** Cáº¯t bá» cÃ¡c nháº­n Ä‘á»‹nh (claims), cÃ´ng thá»©c (recipes), vÃ  tÃªn API bá»‹ áº£o giÃ¡c/khÃ´ng cÃ³ báº±ng chá»©ng source-backed; phÃ¢n loáº¡i láº¡i Inventory minh báº¡ch.
- **Thá»±c thi:**
  1. **Scripting (06):** Äá»‘i chiáº¿u NiagaraCommon.h:1104 xÃ¡c nháº­n ENiagaraScriptUsage (Function, Module, DynamicInput). XÃ³a module giáº£ UNiagaraPythonScriptModule. PhÃ¢n Ä‘á»‹nh Typed I/O (Position vs Vector). Sá»­a cÃ´ng thá»©c Wind vÃ o ParticleUpdate Ä‘á»c Particles.Mass.
  2. **SimCache (07):** Loáº¡i bá» suy diá»…n hiá»‡u nÄƒng "chi phÃ­ báº±ng 0" vÃ  "determinism tuyá»‡t Ä‘á»‘i". XÃ¡c nháº­n luá»“ng BeginWrite $\to$ WriteFrame $\to$ EndWrite (NiagaraSimCache.cpp:789 check PendingCommandsInFlight == 0). XÃ¡c nháº­n CanRead (cpp:899) check sá»± sáºµn sÃ ng vÃ  tÆ°Æ¡ng thÃ­ch há»‡ thá»‘ng thay vÃ¬ máº·c Ä‘á»‹nh missing->default. XÃ¡c nháº­n hooks SimCache cÃ³ tá»“n táº¡i trong RT2D.cpp:603-692 (chÃ©p pixel payload), chÆ°a kháº³ng Ä‘á»‹nh Ä‘a sá»‘ DI khÃ´ng cache. Äá»•i tÃªn Ä‘Ãºng INiagaraSimCacheCustomStorageInterface.
  3. **NeighborGrid3D (08):** Sá»­a Ä‘Ãºng tÃªn C++ API (AddParticle, GetParticleNeighbor, SetParticleNeighbor, NeighborGridIndexToLinear táº¡i NiagaraDataInterfaceNeighborGrid3D.cpp:24-30). XÃ¡c minh AddParticle (cpp:395-435) sá»­ dá»¥ng Atomics, tráº£ Success=false khi vÆ°á»£t capacity; sentinel -1. PhÃ¢n tÃ­ch hÃ m PreStage tá»± Ä‘á»™ng clear dá»¯ liá»‡u (cpp:696-720) thay vÃ¬ quy chá»¥p báº¯t buá»™c pháº£i táº¡o stage ClearGrid riÃªng. Sá»­a cÃ´ng thá»©c flocking tÆ°Æ¡ng á»©ng. Nháº¥n máº¡nh Overflow mitigation (cell size vs capacity).
  4. **Priority Inventory:** XÃ³a cÃ¡c má»¥c N/A hoáº·c /... placeholder. PhÃ¢n loáº¡i láº¡i chÃ­nh xÃ¡c 27 háº¡ng má»¥c thÃ nh 3 loáº¡i: UClass (cho Data Interfaces), UNiagaraNode (cho Graph), vÃ  Asset Path (cho Standard Modules). KhÃ´ng láº¡m phÃ¡t audit status (khÃ´ng dÃ¹ng tá»« "explained" náº¿u chÆ°a trÃ­ch xuáº¥t source).
- **Ranh giá»›i:** Pháº¡m vi runtime_verified=0, visually_reviewed=0. KhÃ´ng má»Ÿ rá»™ng test matrix. 
### Äá»£t 42: (04/10/2026) Chá»‘t Káº¿ Hoáº¡ch Sá»­a Cuá»‘i CÃ¹ng Theo YÃªu Cáº§u Codex
- **Má»¥c tiÃªu:** Cáº­p nháº­t tÃ i liá»‡u 06, 07, 08, Inventory theo quyáº¿t Ä‘á»‹nh cháº·t cháº½, loáº¡i bá» hoÃ n toÃ n WPO/Wind chÆ°a inspect, bá»• sung báº£ng Source Citations, cáº­p nháº­t giá»›i háº¡n SimCache vÃ  NeighborGrid.
- **Thá»±c thi:**
  1. **Scripting (06):** Thay cÃ´ng thá»©c báº±ng Sine thuáº§n vÃ  Apply Custom Force an toÃ n (khÃ´ng chia mass 2 láº§n). Kháº³ng Ä‘á»‹nh FNiagaraPosition lÃ  float32 á»Ÿ dataset CPU.
  2. **SimCache (07):** Bá»• sung cáº£nh bÃ¡o Synchronous Stall (SubmitAndBlockUntilGPUIdle) tá»« RT2D Readback. Ghi rÃµ EndWrite caller pháº£i tá»± wait.
  3. **NeighborGrid3D (08):** Sá»­a lá»—i sentinel -1, ghi rÃµ capacity káº¹p (clamp) vÃ  index valid. LÃ m rÃµ Ä‘iá»u kiá»‡n 27 cell.
  4. **Inventory:** Giáº£m xuá»‘ng 24 items (xÃ³a SplineLocation, ApplyVectorField vÃ¬ khÃ´ng rÃµ physical path). Map cá»¥ thá»ƒ cÃ¡c script module paths.
  5. **Metadata:** Äá»“ng bá»™ INDEX.md, Coverage.md, EvidenceSummary.md thÃ nh "source-only" cho batch 03, khÃ´ng thay Ä‘á»•i 31 audited counts cÅ©.
- **Ranh giá»›i:** KhÃ´ng sá»­a .uasset/source. Káº¿t thÃºc batch, giá»¯ WIP/source-only.



