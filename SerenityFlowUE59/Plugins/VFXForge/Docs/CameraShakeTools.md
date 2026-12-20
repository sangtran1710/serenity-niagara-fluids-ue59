# Camera Shake Blueprint tools — UE 5.7

The `Blueprint` toolset supports a narrow class-default workflow, not arbitrary Blueprint Class authoring:

- `inspect_camera_shake_blueprint`: read CameraShakeBase Blueprint identity, parent, compile status, data-only flag and Perlin/Wave defaults. Does not compile or save. Other patterns report identity and a limitation.
- `create_camera_shake_blueprint`: create a new `/Game/` Blueprint directly derived from CameraShakeBase. Required `pattern_type`: `perlin` or `wave`. Uses engine defaults plus explicit settings; refuses existing packages.
- `update_camera_shake_blueprint`: partial defaults edit for valid data-only Blueprints directly derived from CameraShakeBase, with an exact native Perlin/Wave root. No root-type replacement. No custom/legacy/composite/sequence pattern writes, Blueprint-parent chains or logic graphs.

Writes require approved `analysis_id`, `asset_path`, nonempty `settings` and explicit `save_asset`. Unknown fields and nonfinite/negative numeric values are rejected before mutation. Existing fields omitted by the request are preserved. Pattern settings are validated on a transient copy; successful writes compile and verify each supported field before optional saving. Compile/save failures attempt rollback and report rollback compile status.

## Settings

`single_instance` is boolean. `pattern_settings` accepts native case-sensitive names:

- `Duration` in seconds (`0` means infinite; negative durations are not accepted by this tool).
- `BlendInTime`, `BlendOutTime` in seconds.
- `LocationAmplitudeMultiplier`, `LocationFrequencyMultiplier`.
- `RotationAmplitudeMultiplier`, `RotationFrequencyMultiplier`.
- `X`, `Y`, `Z`, `Pitch`, `Yaw`, `Roll`, `FOV`: objects with `Amplitude` and/or `Frequency`.
- Wave axes additionally accept `InitialOffsetType`: `Random` or `Zero`.

Example input for `create_camera_shake_blueprint`:

```json
{
  "asset_path": "/Game/VFXForgeTests/CS_Test",
  "pattern_type": "perlin",
  "settings": {
    "single_instance": true,
    "pattern_settings": {
      "Duration": 0.25,
      "BlendInTime": 0.05,
      "BlendOutTime": 0.15,
      "X": { "Amplitude": 1, "Frequency": 8 }
    }
  },
  "save_asset": false,
  "analysis_id": "<approved session analysis>"
}
```

These are API examples, not tuned camera comfort presets. No tool triggers camera playback, adds level actors, or modifies player camera wiring. Class-default changes can affect users of the Blueprint; inspect before applying to production content. No promise is made for already-running shake instances or already-instantiated external objects.

Automation: `VFXForge.CameraShake` and regression `VFXForge.Audit.BlueprintGate`. Check saved/reloaded defaults separately from compilation. Visual timing and first-person comfort require an explicit in-game preview; they cannot be inferred from a successful tool call.

## Verification — 2026-09-19

UE 5.7.4 Win64 full non-UBA build passed. Both automation tests passed. A separate Unreal process loaded saved Perlin and Wave fixtures, verified duration/blend/axis amplitude/single-instance values and removed the two test assets; exit code 0, no warnings/errors. Default automation leaves no saved fixtures. `-VFXForgeCameraShakePersistence` opts into keeping two uniquely named `/Game/VFXForgeTests/CS_Persist_*` assets for a cold-reload runner; use only in an isolated test project and clean up afterward.

Source/binary baseline is in the ExampleProject project's `Saved/CameraShakeExtensionBackup_20260919`. Compile/save failure recovery and interactive Undo have not been fault-injection/UI tested. These results validate authoring and persistence, not in-game shake appearance or comfort.
