# Niagara Baker — Small Bake adapter (UE 5.8 only)

## Scope

`Niagara.get_niagara_baker_settings` reads authored native settings without calling the lazy-creating `GetBakerSettings` getter. It returns all camera bookmarks (mode, location, rotation, orbit, FOV, ortho width and aspect), selected camera, output properties/path formats and requested sample times. No compile or save is performed by this reader.

`begin_niagara_small_bake` is a bounded Forge adapter using public native simulation/render APIs. It is **not** a call to the private engine `FNiagaraBakerViewModel::RenderBaker`, whose symbols are not exported in the installed 5.8.3 DLL. No engine sources are modified. Scope: one explicit Texture2D output, up to 64 cells, square 16–128 pixel cells. None/SceneColorHDR and EmitterDI bindings are supported; other bindings are refused, never silently replaced. Full Baker parity, SVT, particle-attribute outputs and Fluids channel packing are not claimed.

The write tool requires the existing Knowledge gate. It accepts an explicit new `/Game/` atlas package and effect/bake names. It clones the simulation in memory, leaving the input asset/settings untouched. Authored quality must match the lab runtime quality; the adapter refuses mismatches instead of changing a global override. Compile errors/pending work refuse before output allocation. Poll `get_niagara_small_bake_job` with `job_id`; completed jobs remain process-local and are not silently replaced. One slot, 16 retained results, 300-second per-job timeout.

## Timing

UE source: `NiagaraEditor/Private/ViewModels/NiagaraBakerViewModel.cpp`, `NiagaraBakerRenderer.cpp`, and `Niagara/Private/NiagaraBakerSettings.cpp`.

For N = columns × rows:

`requested_age[i] = start + float(i) * (duration / float(N))`, i = 0..N−1.

The endpoint is excluded. For start3, duration2.5, 8×8, fps30:

- 64 atlas cells; delta0.0390625s; ages3..5.4609375, not5.5.
- Simulation seek delta1/30s; 75 simulation intervals over2.5s, not75 atlas cells.
- Playback25.6 cells/sec. Native frame A=floor(q×N), B=next/clamp, interpolation=frac(q×N); q is looped/clamped relative_time/duration.
- Requested age and measured simulation age are separate receipt fields. GPU/integrator quantization is not hidden or described as an exact requested-age guarantee.

The adapter yields actual engine frames around capture/readback, waits for pending shaders, and refreshes the render-component-only list with attached volume primitives. Initial render-state settling holds the same requested age; it does not consume/shift atlas cells.

## Output contract and protection

Atlas source: row-major RGBA16F, linear (`sRGB=false`), uncompressed HDR texture setting, clamp, no mips for this small proof. Alpha from SceneColorHDR is inverted once, following native Baker semantics; DI alpha is not inverted.

PNG frames follow native Baker `ToFColor(true)`: sRGB8 RGB and linear8 alpha. Values outside0..1 may clip in PNG preview; this does not redefine the float atlas contract. Do not use PNG preview bytes as an HDR source.

Files are reserved under `Saved/Forge/Effects/<Effect>/Bakes/NN_<Name>/`, with PNG01..64 and `bake.receipt.json`. Receipts are run evidence, not a job index. A retained reservation is evidence of ownership/interruption, not permission to overwrite. Windows file writes use native `CreateFileW(CREATE_NEW)`, verified by a sentinel overwrite test; there is no unverified fallback on other platforms. The engine's `IFileManager::CreateFileWriter(FILEWRITE_NoReplaceExisting)` path did not preserve the sentinel in the initial test, so that flag alone is not used as evidence of exclusivity. An existing package/file refuses; package serialization is staged first, then the destination file is created exclusively. Partial failures are reported with recovery instructions. Empty/constant small proof output is rejected rather than presented as a visible bake.

This is not an overwrite/update/reimport service. Do not target existing textures or native authored output path formats. Full production transaction/journal support is outside this stage.

Staging is outside the mounted Content tree, so native SavePackage treats it as procedural and does not finalize the destination package's normal saved state. The adapter serializes saved-package flags, then sets the actual mounted loaded path and importable/fully-loaded state only after exclusive publication succeeds. This is required for normal native asset lifecycle operations; file presence alone is not sufficient. The sandbox-only PublicationLifecycle fixture checks real publication, colored RGBA source readback and actual native file deletion.

## Lab acceptance

Unit tests: reader non-mutating behavior,64/75 timing/native playback, existing package refusal, existing file byte preservation, cleanup and publication metadata. Integration fixtures `VFXForge.BakerFixture.AtlasRoundtrip` and `PublicationLifecycle` require explicit lab flags. The former requires a successful bake receipt, reopens the atlas in a fresh process, decodes all64 PNGs, and compares RGBA bytes to their corresponding float-source cells after native conversion with zero tolerance. Preview encoding uses the quantized half-float value, including inverted alpha, so the PNG and atlas do not diverge by one alpha byte. Real SubUV material rendering is separate visual evidence; tests do not approve art or performance.

No TechLab deployment or Review Lab publication is authorized by this document. Stage03 requires separate user approval.
