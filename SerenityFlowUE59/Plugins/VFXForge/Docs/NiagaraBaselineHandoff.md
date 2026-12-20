> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Niagara baseline handoff

Date: 2026-10-06. Project: `D:/01_Work_Projects/ExampleProject` (UE 5.8 migration copy).

**READY FOR USER EXERCISE.**

## Accepted supplement — 2026-10-07

Codex accepts the bounded additional evidence in `NiagaraLocalSpaceVerification.md`, `NiagaraLocalSpaceResponseVerification.md`, `NiagaraLocalSpaceHttpVerification.md`, `NiagaraEmitterRandomnessVerification.md`, `NiagaraEmitterRandomnessCpuResponseVerification.md`, and `NiagaraHttpPersistenceVerification.md`.

- Category 4 now includes local-space authoring and the tested CPU coordinate-frame response, plus emitter determinism/seed authoring and a four-phase CPU Lifetime response keyed by full persistent particle IDs. Same-seed repeat/restoration matched within 1e-4; a distinct seed changed Lifetime for all 20 particles in this fixture.
- Category 8 now includes one physical local-space save/reopen over two independently identified HTTP processes. Accepted raw record: `Saved/Automation/ForgeHttpWorkflow_20261007_213940_9de18b06_record.json`. The saved bool was read before explicit compilation in process 2, the disk hash remained unchanged, and the owned fixture was archived with the same hash. This is not proof for every property or serialized VM bytecode.
- The historical category matrix and deferred list below describe the 2026-10-06 baseline. Their statements that these writers and HTTP save/reopen are absent are superseded only to the extent above. Other deferred evidence gaps remain deferred, not required implementation tasks.

Baseline feature development stops here pending the user's exercise. All eight categories have bounded accepted examples; this does not mean complete Niagara coverage, universal production readiness, or that every evidence layer in each category passed. No Material/Blueprint work or optional Niagara feature is authorized by this supplement. No commit, release tag, or immutable source snapshot was created.

Final Codex review: accepted 2026-10-06. Post-callback HTTP regression `Saved/Automation/ForgeHttpWorkflow_20261006_214938_0c0dda20_record.json` is accepted: SUCCESS exit0, owned Cmd PID43664, project identity rechecked before writes, five protected hashes unchanged. This resolves the pending lead-acceptance statements in the category6 cell and historical unknown below. It proves stored authoring/refusal regression only; the separate 3/3 native tests prove derived offset/copy preservation. No additional implementation task is running or assigned.

This is the stop point for the current Niagara scope. It is not a claim that Niagara is complete, and it is not production-ready. No completion percentage is stated. Material and Blueprint implementation are outside this baseline. Nothing here authorizes another Niagara feature branch.

Four evidence layers stay separate. A row in one layer does not fill another.

- Stored authoring: values written and read back on an unsaved system.
- CPU or GPU dataset: particle counts, positions, or a GPU frame read back from simulation.
- Rendered review: decoded frames a person looked at.
- Performance: a measured cost against a stated budget. No such budget was set, so this layer is empty.

Lead narrative for older HTTP slices: `Plugins/VFXForge/Docs/NativeHttpWorkflowCodexReview.md`. Category closure of the same date: `Saved/ForgeCoordination/NiagaraEightItemGapMap.md`.

## Category matrix

| # | Tested capability | Supporting record | Known limits |
|---|---|---|---|
| 1 Native module HTTP | Stored authoring of the public HTTP chain: create, module add, one input composition, compile, and readback on an unsaved scratch system. | `Saved/Automation/ForgeHttpWorkflow_20261006_102200_478af5a8_record.json` (dynamic RandomRangeFloat on discovered Lifetime). Earlier chain notes in `NativeHttpWorkflowCodexReview.md`. | Not the 11-module C++ chain. C++ `NativeChainIntegration` / `NativeChainSimulation` are fixture evidence, not this HTTP path. No dataset, raster, or performance claim. |
| 2 Input composition | Stored: static switch, dynamic range, child literal, linked user parameter, instance override and clear. Stored float-curve keys. CPU dataset: constant SpawnRate `FloatFromCurve` counts. | Linked `ForgeHttpWorkflow_20261006_102920_a535268f`. Instance `ForgeHttpWorkflow_20261006_103846_ae634f32`. Curve stored `ForgeHttpWorkflow_20261006_121826_193e7071`. Curve CPU `ForgeHttpWorkflow_20261006_193541_fdcec398`: counts 15 `[1,2,4]`, 45 `[3,8,12]`, restored 15, literal 45. `CurveRuntimeVerification.md`. | Varying-time interpolation is not tested. Curve capture PNGs were not visually reviewed. No GPU curve and no performance number. |
| 3 GPU workflow | Stored sim-target and fixed-bounds config (C++). One async HTTP GPU frame. One C++ GPU SimCache capture. | Async frame `ForgeHttpWorkflow_20261006_130925_bd48f7bb`, PID 50088. SimCache `Saved/Automation/ForgeGpuReadbackClose_20261006/index.json`, 1/1, PID 9476. | No GPU gravity response, no GPU raster, no timing budget. The synchronous HTTP GPU readback `ForgeHttpWorkflow_20261006_115653_866cb5ea` failed cleanup and is not accepted. Row cap 64. |
| 4 Emitter / system lifecycle | Stored same-system clone over HTTP. C++ add, clone, copy-between-systems, and remove. | `ForgeHttpWorkflow_20261006_124107_8b4de1e3`, PID 39588. | No writer for local space, determinism, or seed. HTTP module dependency coverage is one move, not the C++ preflight suite. No particle-count claim. |
| 5 Renderer + material | Stored sprite material round trip, stored mesh renderer (Cube, FacingMode), stored ribbon attribute binding. CPU rasters: sprite, mesh, ribbon, with lead viewing the sprite and ribbon frames. | Mesh stored `ForgeHttpWorkflow_20261006_151205_0d21b8d8`. Ribbon binding `ForgeHttpWorkflow_20261006_162503_30a8a0c0`. Sprite raster `ForgeHttpWorkflow_20261006_174727_1e97a18f` (green disc, then absent). Mesh raster `ForgeHttpWorkflow_20261006_184059_c6251457`. Ribbon raster `ForgeHttpWorkflow_20261006_191821_906e9b2f` (strip at 0.40 and 0.85, none at 1.30). | Light has no accepted HTTP or raster row. Custom materials, GPU raster parity, art quality, and performance are not accepted. Ribbon review is three sampled times, not continuous motion. |
| 6 Data interfaces and related assets | Stored: float curve, texture user parameter, Effect Type policy, one simulation stage, Data Channel schema, Static Mesh DI on Cube, Curl Noise Seed 17/29/17 plus refusal rollback. CPU dataset: constant curve counts above; Data Channel native two-row publish/read. Curl derived offset on the replacement data interface. Static Mesh CPU metadata preflight. | Texture `ForgeHttpWorkflow_20261006_135501_95805eaa`. Effect Type `ForgeHttpWorkflow_20261006_140328_9a3e279b`. Stage `ForgeHttpWorkflow_20261006_141503_ea26ae8b`. Data Channel HTTP `ForgeHttpWorkflow_20261006_144404_2a192205`. Data Channel native `Saved/Automation/ForgeDataChannelPayloadFix_20261006/index.json`, 2/2. Static Mesh stored `ForgeHttpWorkflow_20261006_194729_96d9ad19`. Static Mesh CPU metadata `ForgeHttpWorkflow_20261006_203507_5d07f1af` (`NO_CPU_READABLE_CANDIDATE`). Curl stored/rollback `ForgeHttpWorkflow_20261006_210510_dacce1cf`; automation `ForgeCurlRollbackFix_20261006` 2/2; build UBT 17.94s. Curl offset automation `ForgeCurlSeedCallback_20261006` 3/3; build UBT 19.82s. | See deferred list. Static Mesh surface sampling is blocked, not passed. Curl noise response is unverified. The file `ForgeHttpWorkflow_20261006_214938_0c0dda20` reports `test_state` SUCCESS and is cited in `CurlNoiseSeedCallbackVerification.md`; lead review accepted this post-callback HTTP run on 2026-10-06 for stored authoring/refusal regression only; noise simulation remains unverified. |
| 7 Scratch Pad | One stored named graph, Multiply Clamp, with validator replay. | `ForgeHttpWorkflow_20261006_132909_1bd9cacd`, PID 5824. | Other recipes, HLSL, and rendered frames are not in that acceptance. C++ covers one Numeric Add and named examples, not arbitrary graphs. |
| 8 Production gates | Accepted runs keep `save_asset` false, leave scratch Content absent, and match the five protected hashes. Effect Type stored a policy field. | The records named above. Effect Type record in category 6. | No HTTP save/reopen proof. No scalability session gate. No frame-time or overdraw budget, so production readiness is not established. `TerminateProcess` on the owned editor is not a graceful shutdown. |

## Deferred gaps

These are remaining holes in the evidence. They are not tasks to start.

- Skeletal mesh data-interface consumption. The allowlist exists. No accepted authoring or sampling record.
- Varying-time curve interpolation, tangents, and LUT accuracy. Only a constant SpawnRate curve was counted.
- Niagara Data Channel emitter consumption, and an HTTP runtime writer. Schema create and the native game-visible payload are the accepted parts.
- GPU data-interface sampling and GPU raster parity with the CPU sprite, mesh, and ribbon reviews.
- HTTP save/reopen, and any performance budget.
- Scratch graphs other than the accepted named recipe.
- Light renderer authoring and raster. C++ lifecycle can add the type. No accepted Light HTTP or viewed frame.
- Static Mesh CPU surface sampling. BasicShapes metadata showed no CPU-readable candidate (`allow_cpu_access` false, or geometry unavailable). `ForgeHttpWorkflow_20261006_200215_c90bc4f7` failed before capture and is not a sampling pass. Engine meshes were not edited.
- Curl noise runtime. Stored Seed, refusal rollback, and the derived `OffsetFromSeed` member are accepted. `SampleNoiseField` and the render proxy were not asserted. Forge does not call native `PreEditChange`, whose implementation flushes the render thread. Each Seed write replaces the data interface; an already simulating GPU instance was not measured.

## Rollback paths not exhaustively verified

The Curl Noise preflight refuses a bad category, `asset_path`, or property name before the transaction, and the fractional Seed `17.5` undo restores the current edit (`CurlNoiseDiRefusalPreservesSeed`). These other paths were not given the same proof:

- Nested dynamic-input children are not prevalidated.
- Curve `keys` are still checked after `Modify`.
- `COMPILE_PENDING`, `COMPILE_ERRORS`, and `SAVE_FAILED` still call `UndoLastEdit`. Those transactions are not proven to always have a serialized delta.
- A successful Curl Seed write now sends one named `PostEditChangeProperty` and skips the property-less `PostEditChange`. That skip is not proven to preserve every side effect of the old second call.

## Factual unknowns

- Post-callback HTTP lead acceptance is resolved by the final review above.
- Whether skipping the property-less edit callback changes undo or package behavior on a successful Seed write.
- Whether Seed 0, 17, and 29 could collide inside the private noise hash. The automation compared the public callback result; it did not read the private function.
- What a user exercise will show next. That is the reason this baseline stops.
