> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Niagara CPU Randomness Response — Source Verification

**Document:** `FORGE-NIAGARA-RANDOMNESS-CPU-RESPONSE-SOURCE-20261007`  
**Project:** `D:/01_Work_Projects/ExampleProject`  
**Engine cited:** Unreal Engine 5.8.3, changelist 58210709 (`C:/Program Files/Epic Games/UE_5.8`)  
**Status:** **VERIFIED (BUILD SUCCEEDED, TARGET & REGRESSION AUTOMATION SELECTORS PASSED, INVARIANTS PRESERVED)**

This note records the isolated automation test added for CPU simulation response and its empirical execution results under `FORGE-NIAGARA-RANDOMNESS-CPU-VERIFY-20261007`. It establishes technical validity for CPUSim deterministic simulation repeatability and seed sensitivity; it does not claim GPU behavior, a rendered visual look, or a runtime performance budget.

## What was added

- Test file: `Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeNiagaraEmitterRandomnessResponseTests.cpp`
- Class: `FVFXForgeNiagaraEmitterRandomnessCpuResponseTest`
- Selector: `VFXForge.Niagara.EmitterRandomnessCpuResponse`
- No production writer, shared helper, or existing test file was edited.
- The new `.cpp` is picked up by the module directory. `VFXForge.Build.cs` was not changed.

`Plugins/VFXForge/Docs/NiagaraEmitterRandomnessVerification.md` and `VFXForgeNiagaraEmitterRandomnessTests.cpp` remain the writer evidence. This response test does not replace them.

## Configuration the test actually authors

Transient unsaved packages under `/Game/VFXForge/Tests/RandomnessCpu_<guid>/`. Every `save_asset` field is false. The test fails if either package exists on disk at the end.

Stack, in order:

- `EmitterUpdate`: `EmitterState`, `SpawnBurst_Instantaneous`
- `ParticleUpdate`: `ParticleState`
- `ParticleSpawn`: `InitializeParticle`
- Sprite renderer

`Spawn Count` is whatever `ReadModuleInputs` reports for that pin. The test writes `20` with the reported `write_type` and reads it back.

Lifetime does **not** assume a `Lifetime Mode` value of `Random Range`, and it does not invent Min/Max pins on `InitializeParticle`.

1. If inspection lists `Lifetime Mode` and one `enum_choices` entry has name or display name `Direct Set`, the registered tool `set_niagara_module_input` writes that choice's entry name.
2. If `Direct Set` is not among the reported choices, the test stops and logs the choices.
3. If `Lifetime Mode` is absent, the test continues only when `Lifetime` is present with `write_type` `float`.
4. Registered `set_niagara_module_input_random_range` then targets that inspected pin with `range_type` `float`, minimum `1`, maximum `10`.
5. Readback must show source `dynamic_input`, script `/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat`, literal Minimum `1`, literal Maximum `10`, and rapid-iteration `Random Seed` `0`.

That dynamic-input path is the writer implementation in `VFXForgeNiagaraInputSourceOperations.cpp` (`range_type` `float` selects `RandomRangeFloat` and child inputs `Minimum` / `Maximum`). The same script and child names are already asserted by `VFXForgeNiagaraModuleInputWriteTests.cpp` and used on `InitializeParticle.Lifetime` by `VFXForge.Niagara.NativeChainRandomRangeSimulation`. Those are prior project contracts, not a new pin guess.

Emitter `bDeterminism` and `RandomSeed` are written only through registered `set_niagara_emitter_randomness`.

- First call: `determinism` true and `random_seed` `12345` together. `native_seed_notification` must be false, because a determinism change is not the seed-only path (`VFXForgeNiagaraToolset.cpp` sets that flag only in the seed-only branch).
- Repeat phase: no writer call.
- Seed B: `random_seed` `54321` only. `determinism` is omitted.
- Restore: `random_seed` `12345` only.

Seed-only calls require one emitter version, no pending compile, `compile_healthy` true, `native_seed_notification` true, and the same four runnable script objects, paths, and `NCS_UpToDate` status afterward.

## Fixture-only system seed lock

`UNiagaraSystem::bDeterminism` and `RandomSeed` are protected. The test sets them through `FBoolProperty` / `FIntProperty` on the transient system, then checks public `NeedsDeterminism()` and `GetRandomSeed()`.

Native split, read from UE 5.8.3:

- `NiagaraSystem.h` 1073–1085: system determinism uses the system seed plus the component offset; when disabled, reset generates a seed.
- `NiagaraSystem.h` 423–424: `NeedsDeterminism()` / `GetRandomSeed()`.
- `NiagaraSystemInstance.cpp` 893: `RandomSeed = NeedsDeterminism() ? GetRandomSeed() : FMath::Rand()`.
- `NiagaraSystemInstance.cpp` 2138: system-script parameter seed is that value plus `RandomSeedOffset`.
- `NiagaraEmitterInstanceImpl.cpp` 247: emitter seed is `EmitterData->RandomSeed + ParentSystemInstance->GetRandomSeedOffset()`.
- `NiagaraEmitterInstanceImpl.cpp` 1383: that emitter seed is `EmitterParameters.EmitterRandomSeed`.

The system `FMath::Rand()` value is not added into the emitter seed. It still feeds system-script parameters, so the fixture forces system determinism on and system seed `0` before compilation. There is no production writer for that system pair.

`UNiagaraComponent::SetRandomSeedOffset` / `GetRandomSeedOffset` are `NiagaraComponent.h` 458–461. `NiagaraComponent.cpp` 1219 passes the component offset into `FNiagaraSystemInstanceController::Initialize` before activation. Each phase sets offset `0`, reads the component back before `Activate`, and reads `FNiagaraSystemInstance::GetRandomSeedOffset()` (`NiagaraSystemInstance.h` 482–483) after the ticks. The private `FNiagaraSystemInstance::RandomSeed` member is not readable from this test.

VectorVM opcode names were not used as evidence that a particle value is random.

## Identity

`VFXForgeNiagaraNativeChainTests.cpp` 809–816 reads Position, Velocity, Color, SpriteSize, Lifetime, and Age. It does not read `FNiagaraID`. The planning note that said it did is wrong.

`FNiagaraID` is `NiagaraTypes.h` 361–385: `Index` plus `AcquireTag`, with equality and hash on both. `NiagaraDataSetAccessor.h` 666–678 is the native `FNiagaraID` dataset reader. `NiagaraEmitter.h` 359–361 is `bRequiresPersistentIDs`, described as stable `Particles.ID`. `NiagaraEmitter.cpp` 1266–1272 marks the graph unsynchronized when that flag changes.

Before the readiness compile, the test sets `bRequiresPersistentIDs` on the system-owned emitter data and calls `MarkNotSynchronized`, then `RequestCompile(false)` and `WaitForCompilationComplete(false, false)`. It does not call `RequestCompile(true)`.

Samples are keyed by the full `(Index, AcquireTag)` pair. Duplicate keys fail. Missing `ID`, `Age`, or `Lifetime` accessors fail. There is no sort by lifetime and no execution-index fallback.

## Phases and thresholds

Fixed `dt = 1/30`, five `AdvanceSimulation(1, dt)` calls, burst `20`, lifetime range `1..10`.

These thresholds were chosen before any run of this test:

| Check | Threshold |
| --- | --- |
| Count, every phase | exactly 20 |
| Age | finite, `>= 0`, and `age + 1e-4 < lifetime` |
| Lifetime | finite and inside `[1, 10]` within `1e-4` |
| Baseline lifetime spread | `>= 1` second |
| Repeat and restore | same keyset; per-key age and lifetime `abs <= 1e-4` |
| Seed B | same keyset and per-key age `abs <= 1e-4`; at least one lifetime `abs > 0.05` seconds |

Seed B logs `changed_count` and `max_lifetime_delta`. It does not require an 80% fraction.

## Readiness and cleanup

After the persistent-ID compile and after every randomness write: `EnsureFullyLoaded`, `WaitForCompilationComplete(false, false)`, `LoadObject` again, public `IsReadyToRun() == true`, `SimTarget == CPUSim`, and these four scripts `NCS_UpToDate` with valid VM data and zero VM error events: system spawn, system update, particle spawn, particle update.

Every phase, including early failure: `DeactivateImmediate`, `DestroyInstance`, controller-invalid check, `RemoveComponent` only if the component was added, then `World->Tick(LEVELTICK_All, 0)`. No `UnbindAll` and no `CollectGarbage`. Owned assets are unregistered and moved to the transient package on scope exit.

A failed gate returns immediately.

## Source review

Reviewed against the writer in `VFXForgeNiagaraToolset.cpp`, the random-range forwarder in `VFXForgeNiagaraInputSourceOperations.cpp`, and the engine lines cited above.

- Emitter determinism and seed are not assigned in the test body.
- Seed-only calls omit `determinism` and require the one-version notification receipt.
- The first call is the combined determinism-plus-seed call, so it must not claim `native_seed_notification`.
- Cleanup runs from `ON_SCOPE_EXIT` if a phase returns before its own release.
- The test still has to be compiled and run. A missing `ID` attribute, a `Lifetime Mode` enum without `Direct Set`, or a hidden `Lifetime` float pin will fail closed. That is intentional.

## Execution and Verification Results (FORGE-NIAGARA-RANDOMNESS-CPU-VERIFY-20261007)

- **Execution Date:** 2026-10-07 17:28:18 – 17:31:34 (UTC+7)
- **Pre-flight Checks:** Confirmed no `UnrealEditor.exe` or `UnrealEditor-Cmd.exe` running. Baseline protected asset hashes and Content count confirmed identical to baseline.
- **Build Execution:**
  - Command:
    ```powershell
    & 'C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat' `
        ExampleProjectEditor Win64 Development `
        -Project='D:\01_Work_Projects\ExampleProject\ExampleProject.uproject' `
        -WaitMutex -NoHotReload
    ```
  - Log: [`Saved/Logs/Build_RandomnessCpu_20261007.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/Build_RandomnessCpu_20261007.log)
  - Result: **SUCCEEDED** (Total time: 14.92s, UBA executor: 12.01s, 4 compile/link actions). Compiled `VFXForgeNiagaraEmitterRandomnessResponseTests.cpp` and linked `UnrealEditor-VFXForge.dll` cleanly with zero warnings/errors.
  - Prior build logs preserved: [`Build_Randomness_20261007.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/Build_Randomness_20261007.log), [`Build_Randomness_Reverify_20261007.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/Build_Randomness_Reverify_20261007.log).

### Automation Execution Summary (Sequential Isolated Child Processes)

Each test was executed in an isolated `UnrealEditor-Cmd.exe` process with parameters:  
`/Engine/Maps/Entry -d3d12 -RenderOffScreen -Unattended -NoSplash -NoSound -TestExit="Automation Test Queue Empty"`.

| # | Selector | Exit Code | JSON State | Discovered | Errors | Warnings | Duration | Report Export Path |
|---|---|:---:|:---:|:---:|:---:|:---:|:---:|---|
| 1 | `VFXForge.Niagara.EmitterRandomnessCpuResponse` | 0 | **Success** | 1 | 0 | 0 | 2.712s | [`Saved/Automation/Reports_RandomnessCpuResponse_20261007/index.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/Reports_RandomnessCpuResponse_20261007/index.json) |
| 2 | `VFXForge.Niagara.EmitterRandomnessSchema` | 0 | **Success** | 1 | 0 | 2* | 0.007s | [`Saved/Automation/Reports_RandomnessSchema_CpuPass_20261007/index.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/Reports_RandomnessSchema_CpuPass_20261007/index.json) |
| 3 | `VFXForge.Niagara.EmitterRandomnessExecution` | 0 | **Success** | 1 | 0 | 0 | 2.319s | [`Saved/Automation/Reports_RandomnessExecution_CpuPass_20261007/index.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/Reports_RandomnessExecution_CpuPass_20261007/index.json) |

*\* Note on Selector 2: 2 warnings represent expected schema validation failures for intentional non-existent asset paths (`DoesNotExist` and `DoesNotExistAlias`).*

### Extracted Stochastic Simulation Metrics (Selector 1: `EmitterRandomnessCpuResponse`)

- **Cohort & Identity:** Instantaneous burst of 20 particles; keyed by canonical `FNiagaraID` `(Index, AcquireTag)` pairs via `FNiagaraDataSetAccessor<FNiagaraID>`. Keyset identity verified across all 4 phases with zero duplicate keys and zero missing accessors.
- **Phase A (Baseline Seed 12345):**
  - Particle count: 20
  - Lifetime spread: `7.657551` s (meets threshold `>= 1.0` s)
  - All particle ages strictly inside `[0, lifetime)` with `dt = 1/30` over 5 ticks.
- **Phase A Repeat (Identical Seed 12345):**
  - Lifetime spread: `7.657551` s (exact match to baseline)
  - Per-particle delta across all 20 keys: `|lifetime_delta| <= 1e-4`, `|age_delta| <= 1e-4`.
- **Phase B Sensitivity (Seed 54321):**
  - Emitter seed updated via seed-only writer call (`native_seed_notification = true`, scripts kept `NCS_UpToDate`).
  - Lifetime spread: `8.801979` s
  - Sensitivity metrics: `changed_count = 20` (100% of particles had altered lifetime), `max_lifetime_delta = 7.541016` s (meets threshold `> 0.05` s).
  - Keyset and per-particle age progression maintained.
- **Phase A Restored (Seed 12345 restored):**
  - Lifetime spread: `7.657551` s (exact restoration to baseline spread)
  - Per-particle values match Baseline A exactly within tolerance `1e-4`.
- **Package & Instance Cleanup:** Component `DestroyInstance`, controller invalidation, and `RemoveComponent` verified; transient packages confirmed unsaved and absent from disk post-test. In-memory UObject reclamation by Engine Garbage Collection (`CollectGarbage`) was not forced or measured.

### Resource Invariants Measured (Post-Verification)

- **Total `Content/` File Count:** **4667** (strictly unchanged).
- **SHA-256 Hashes of 5 Protected Assets:**
  1. `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`:  
     `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` (100% match)
  2. `Content/VFXTest/Maps/L_VFX.umap`:  
     `FA8F087CE68FB817E397D082EA59E1F9EE25173EEAB438EAA6178F29CBD93B07` (100% match)
  3. `Content/VFXTest/VFX/NS_MagneticCore.uasset`:  
     `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` (100% match)
  4. `Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`:  
     `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` (100% match)
  5. `Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`:  
     `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` (100% match)

## Scope Boundaries & Limitations

- **Technical validity:** Established for CPUSim deterministic simulation repeatability, seed sensitivity, writer contracts, and script compilation health.
- **Visual review:** Not established (no viewport capture, PIE session, or rendered asset frame comparisons).
- **Production readiness:** Not established (no runtime GPU/CPU performance budgets, overdraw, or scalabilities measured).
- **GPUComputeSim:** Not claimed. Determinism on GPU simulation targets remains subject to hardware-level thread scheduling and wave ordering.
- **Cross-hardware bit equality:** Determinism verified on current host environment (x86_64, Windows 11 D3D12); cross-platform bit-exact equality across differing compilers or architectures is not claimed.
