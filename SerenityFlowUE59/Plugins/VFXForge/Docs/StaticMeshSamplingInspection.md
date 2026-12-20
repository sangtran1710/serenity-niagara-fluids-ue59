# Static mesh sampling inspection

## Codex verification — 2026-10-06

Source review corrected two native preconditions: fallback queries require observed valid Nanite data; async completion is checked before render-data-derived getters. Test helper shared-reference compile repair was also reviewed. Build `Saved/Logs/ForgeStaticMeshInspectionBuildFix_20261006.log` succeeded (8.55s UBT, 7.39s executor). Earlier failed build remains recorded separately.

Owned D3D12 commandlet test report `Saved/Automation/ForgeStaticMeshInspection_20261006/index.json`: all six `VFXForge.AssetRegistry` selectors succeeded, zero failed/notRun/test warnings, engine test duration 0.046872s, process exit 0. Both new sampling selectors and four existing registry regressions passed. Startup log contains environment/plugin warnings; zero test warnings does not mean a warning-free entire editor log. All five protected asset hashes still match baseline.

HTTP reader verification and selecting a CPU-readable mesh remain pending. This build/test result does not promote the failed Cube particle sampling to runtime PASS. Pending-compilation and Nanite-present branches have not been exercised by these fixtures.

`AssetRegistry.inspect_static_mesh_sampling` loads one requested StaticMesh and returns CPU triangle-sampling metadata. The other Asset Registry tools still do not load assets.

`StaticLoadObject` can run the engine's ordinary load and `PostLoad`. After that load, the tool does not call `Build`, `FinishCompilation`, or a render-data getter while `IsAsyncTaskComplete` is false (`StaticMesh.h:1983`). It does not promise that the load itself is nonblocking. It does not modify, save, import, or duplicate the mesh, and it does not invoke the editor feedback fix that calls `Modify()`.

This is not a sampling result. `runtime_guarantee` is always false. Niagara still resolves the source, mesh parameter, attach parent, or `DefaultMesh`, then applies the Nanite fallback check, `bAllowCPUAccess` against the bound VM functions, and LOD availability. See `NiagaraDataInterfaceStaticMesh.cpp:890-944`.

## Input

- `asset_path` (required): one package or object path, such as `/Engine/BasicShapes/Cube.Cube`. A package path uses its last segment as the object name. A missing field is `INVALID_ARGUMENT`. An unmounted path is `INVALID_PACKAGE_PATH`.
- `lod_index` (optional, default 0): schema type integer, minimum 0, maximum 7. Booleans, fractions, negatives, and values above 7 are `INVALID_ARGUMENT` before the mesh is interpreted.

## Read order

`IsAsyncTaskComplete` is checked before `GetRenderData`, `GetNumLODs`, `GetNumTriangles`, `GetNumVertices`, `HasValidNaniteData`, and `HasNaniteFallbackMesh`. `HasValidNaniteData` (`StaticMesh.cpp:5087`) calls `GetRenderData`, and the const getter (`4836-4838`) calls `WaitUntilAsyncPropertyReleased`. While compilation is pending, those getters are not called.

`HasNaniteFallbackMesh` is called only when compilation is complete, render data was observed, `HasValidNaniteData` is true, and `GDynamicRHI` is active. `FStaticMeshRenderData::HasNaniteFallbackMesh` (`StaticMesh.cpp:3042`) asserts unless `HasValidNaniteData()` is true. The `UStaticMesh` wrapper (`5097`) reaches that assert whenever render data exists.

## Result

Success means the object loaded and the request was well formed. It does not mean the mesh is eligible.

- `allow_cpu_access` is `UStaticMesh::bAllowCPUAccess` (`StaticMesh.h:1418-1423`). It is not a render-data getter.
- While compilation is pending, `render_data_present`, `lod_count`, `triangle_count`, `vertex_count`, and `nanite_valid` are null. That is unobserved data, not a false Nanite result.
- When compilation is complete, `render_data_present` is whether `GetRenderData()` returned resources. Counts then use `GetNumLODs` (`StaticMesh.h:2177`), `GetNumTriangles` (`2152`), and `GetNumVertices` (`2147`). If render data is absent, `nanite_valid` stays null.
- `fallback_evaluation` is `not_applicable`, `unavailable`, or `evaluated`.
  - `not_applicable`: render data was observed and `HasValidNaniteData` (`StaticMesh.h:2187`, implementation `StaticMesh.cpp:5087`) is false. `fallback_present` is null and `fallback_evaluation_available` is false. Non-Nanite geometry does not need a fallback.
  - `unavailable`: compilation is pending, render data is absent, or Nanite data is valid but no shader platform is active. `fallback_present` is null.
  - `evaluated`: `HasNaniteFallbackMesh(GMaxRHIShaderPlatform)` (`StaticMesh.h:2192`) ran. `fallback_present` is that boolean and `shader_platform` is the active `EShaderPlatform` value.
- `cpu_triangle_sampling_metadata` is `blocked`, `eligible_metadata`, or `unavailable`.
  - `eligible_metadata` requires the CPU flag and a nonempty requested LOD. It requires an evaluated fallback only when Nanite data is valid.
  - `blocked` means that geometry was observed and the CPU flag, or an evaluated missing Nanite fallback, still prevents the Niagara CPU path.
  - `unavailable` means compilation, render data, LOD contents, or a required Nanite platform evaluation was not usable. A mesh with no render data stays unavailable even when the CPU flag is true.
- A LOD index inside 0..7 but outside an observed LOD count is `INVALID_LOD`, not eligibility. A pending compile does not invent an LOD count.

Missing objects return `ASSET_NOT_FOUND`. A loaded object that is not a StaticMesh returns `WRONG_ASSET_CLASS`.

The pending-compilation return is source-ordered and not covered by an artificial async build task.

## Verification

`Saved/Logs/ForgeStaticMeshInspectionBuild_20261006.log` failed in `VFXForgeAssetRegistryTests.cpp` with C2440: `SamplingInput` returned `TSharedPtr` while the refusal locals and lambda require `TSharedRef`. The helper always uses `MakeShared`, so its return type is now `TSharedRef`. That build did not reach the automation tests. This note is not a later build or test pass.

## Not claimed

Metadata eligibility is not a CPU buffer readout, a particle-position result, or permission to change Engine Cube. The stored Niagara DI snapshot still cannot prove `bAllowCPUAccess`.
