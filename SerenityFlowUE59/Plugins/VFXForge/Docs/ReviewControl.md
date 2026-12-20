# Review Control — isolated UE 5.8 candidate

No TechLab deployment is implied. Runtime lighting proof is a disposable CPU fixture, not an FX art/performance certificate.

## Light renderer

- Inspect `Niagara.get_niagara_light_renderer_bindings` with `asset_path`, `emitter_name`, `renderer_index`.
- Write `Niagara.set_niagara_light_renderer_binding` with the same identity, `binding_name`, `attribute_name`, explicit `save_asset` and approved Knowledge `analysis_id`.
- Supported bindings: `ColorBinding`, `RadiusBinding`, `LightExponentBinding`. Attributes must be unambiguous compiled `Particles.<Name>` values of the exact native binding type. Color is LinearColor, radius/exponent NiagaraFloat.
- Supported binding source: stateful CPU particle Light renderer. Other source modes/targets are explicitly refused, not silently converted.
- Existing `set_niagara_renderer_property` remains the scalar API for `RadiusScale` and `bUseInverseSquaredFalloff`.
- There is no native `IntensityBinding` in the inspected UE 5.8 source. Runtime RGB optionally scales by color alpha, then adds ColorAdd. Exponent applies only with inverse-squared falloff disabled.
- A relevant open Niagara system tab refuses writes. Readers do not close tabs or compile. Failed recovery is reported as unverified; save failure does not promise disk rollback.

## Ordered sequence captures

`VFXReview.capture_vfx_review_sequence` accepts optional `effect_name` and `capture_name`. Use descriptive labels such as `SparkBurst` and `FanWidth`; do not supply the numeric prefix. Names are 1–64 letters/digits/underscore, beginning with a letter; spaces/path separators are refused, not rewritten. Defaults are the system name without `NS_`, and `Capture`.

New output:

```
Saved/Forge/Effects/<Effect>/Captures/
  captures.json
  01_Baseline/
    01_Frame.png
    02_Frame.png
    ...
    sequence_manifest.json
```

IDs stay inside JSON. The index uses relative directory names, a monotonically increasing two-digit number, and pending/completed/failed state. Existing directories reserve their number even if absent from the index. Same labels get new numbers. Capacity stops at 99 without wrapping.

An exclusive CREATE_NEW `.allocation.lock` covers allocation/capture/index publication. A concurrent writer is refused as busy. A crash can retain the lock: inspect the owning process and pending directory before manually removing only that lock; Forge never silently steals it. Partial output is retained rather than presented as completed. Warm-up does not allocate a number.

The existing `sequence_manifest.json` frame/timing contract and legacy capture reader are unchanged. Existing GUID-named folders are not moved or rewritten; consumers must follow recorded frame paths rather than assume a filename pattern. Naming does not change SourceArt, deployment backups, exposure/seed behavior or the source-revision gate.

Stale revision: original root cause remains unknown. Keep the gate unchanged and use fresh-session capture/push evidence; do not substitute disk hash for unsaved source state.
