# Resolved input reading and quick frame capture

UE 5.8.3. Discover current schemas before calling. Both operations are read-only and ungated. No simulation, asset save or implicit compile is performed.

## Read one emitter

Call `Niagara.get_niagara_module_inputs` with:
```json
{
  "asset_path": "/Game/TechLab/Effects/Spark/NS_Spark_Impact",
  "emitter_name": "MainStreaks",
  "view": "resolved",
  "resolution_context": {
    "scope": "component",
    "component_path": "/Game/TechLab/Maps/L_VFX.L_VFX:PersistentLevel.NiagaraActor_4.NiagaraComponent0"
  },
  "include_renderers": true,
  "curve_samples": [0, 0.5, 1]
}
```

An exact component path is session-specific; inspect the current level before reusing this example. Omit `resolution_context` for asset defaults, or use `scope: "niagara_preview"` for the exact native open preview. Missing or mismatched component contexts fail instead of silently returning asset defaults. Component entries describe the observed parameter store, not proof that a Blueprint has not changed a value later, nor proof of an explicit artist override.

Resolved inputs contain `summary` and a tagged `resolution`: constant, configured random range, independent curve channels, symbolic expression, or unresolved with a reason. Native scalar arithmetic and lerp use canonical script paths and current exposed versions. Unknown scripts, HLSL and runtime particle/system/engine attributes are not executed. Supported portions of nested expressions remain readable. The first implementation does not propagate interval arithmetic through arbitrary random expressions.

Curve samples are **curve-domain coordinates**, not automatically seconds. Unweighted cubic extrema include Hermite tangent overshoot over the authored key domain. Weighted tangent ranges are explicitly approximate (65 samples per segment). Extrapolation modes and independent channel times remain visible. CPU curve summaries do not claim GPU LUT extrema or sampled particle behavior.

The resolver has a request budget of 10,000 nodes and depth 32, plus the existing source traversal limits. Curve output contains at most 256 keys per channel; extrema evaluation is limited to 4,096 authored keys. Up to 32 explicit sample coordinates are accepted. Coverage and truncation remain explicit. Use `include_source_tree: true` when investigating unresolved sources.

The native MCP encoder also rejects cyclic object graphs and oversized results before serialization (100,000 JSON nodes, depth 256, 8 Mi UTF-16 string units). `TOOL_RESULT_NOT_SERIALIZABLE` is actionable: narrow the reader request. Curve sampling dependencies exclude the curve summary itself, so the response remains a serializable tree.

Default `view: "raw"` preserves the original input fields and writer contracts. `include_renderers` in resolved view adds compact renderer identity, material and selected binding/alignment controls; use the renderer reader for the full reflected inventory.

## Capture the currently displayed frame

Call `VFXReview.capture_vfx_frame` with:
```json
{
  "asset_path": "/Game/TechLab/Effects/Spark/NS_Spark_Impact",
  "source": "auto",
  "capture_name": "CurrentReview",
  "return_image": true
}
```

Auto chooses a visible native Niagara Preview whose world/component maps to the requested system, then an exact level instance. An explicit `component_path` selects the level instance. Multiple level instances require this selector. `source: "niagara_preview"` never falls back. `expected_world_package` constrains identity. Only `mode: "current_frame"` is supported.

The registry selects the canonical asset/system key from each tool's schema. New `asset_path` contracts and legacy VFXReview `system_path` contracts both remain usable; aliases with conflicting values are refused before execution.

The operation does not seek age, restart, toggle realtime, change show flags, move cameras, focus windows or start PIE. Modal obstruction, pending compilation and unavailable/ambiguous viewports return errors. Current source and artist overlay flags are retained, including sprite rendering flags.

Artifacts use `Saved/Forge/Effects/<Effect>/Captures/<NN>_<Name>/frame.png` and `capture.json`, with the existing reservation/index allocator. Results include source identity, camera, observed paused/realtime/seed, timestamp, dimensions and SHA256. Exact simulation age and exposure certification are unavailable. `file_written: true` proves an artifact exists; `effect_visibility: "unknown"` requires image inspection. A single image cannot certify motion, collision or onset/decay.

MCP returns text, structuredContent and a native image/png ImageContent block. Only this operation's validated canonical PNG with matching hash is eligible. Inline image size is capped at 8 MiB; larger original files remain on disk and return `image_content_error`. Viewports are limited to 8192 per dimension and 16 megapixels. The gateway preserves upstream content. Use `return_image: false` for metadata-only clients.

## Verification

Native tests: `VFXForge.ResolvedInputs.Native`, `VFXForge.QuickCapture.Native`, `VFXForge.Niagara.Automation.SpeedCurves`. Rendered acceptance: `VFXForge.QuickCapture.Rendered.NativeViewports` in an isolated real-RHI editor (NullRHI explicitly skips rendered evidence). Gateway: `python -m unittest discover -s Tools/MCP -p test_vfxforge_gateway.py`.
