# Flipbook contract proposal — NOT implemented

Source Art v1 still accepts only kind=texture. Do not route this pilot through that service or claim it accepts flipbooks. A future version requires a separately approved kind=flipbook schema:

```json
{
  "schema_version": 2,
  "kind": "flipbook",
  "id": "stable-output-id",
  "layout": {"rows": 8, "columns": 8, "frame_count": 64, "order": "row_major", "padding_pixels": 0},
  "timing": {"start_seconds": 3.0, "duration_seconds": 2.5, "endpoint": "excluded", "sample_delta_seconds": 0.0390625, "playback_cells_per_second": 25.6, "simulation_fps": 30},
  "outputs": [
    {"role": "eoo", "source": "relative-path", "channels": {"r": "emissive", "g": "ambient_occlusion", "b": "unused_zero", "a": "opacity"}, "color_space": "linear", "source_format": "rgba16f", "compression": "hdr_uncompressed"},
    {"role": "normals", "source": "relative-path", "channels": {"r": "encoded_normal_x", "g": "encoded_normal_y", "b": "encoded_normal_z_source_only", "a": "one"}, "color_space": "linear", "source_format": "rgba16f", "compression": "normalmap", "runtime_z": "positive_reconstruction_from_rg"}
  ],
  "loop": {"method": "half_count_smoothstep", "offset_frames": 32, "normalize_normals": true, "seam_evidence": "relative-receipt-path"},
  "consumer": {"renderer": "NiagaraSprite", "sub_image_size": [8,8], "sub_image_blend": true, "index_attribute": "Particles.SubImageIndex"},
  "mips": "disabled_pilot_only",
  "provenance": {"generator_version": "profile-local", "source_hash": "receipt", "seed_and_camera": "receipt"}
}
```

Validation must separately enforce matching layout/timing/provenance across channel passes, vector normalization, opacity transport, filtering/padding/mips, material sampler type, forward/up convention and actual sprite playback/seam. A PNG preview is not interchangeable with linear float mask data. Production mips/padding and target memory limits remain a future acceptance gate. Toolchain machine paths stay in the local profile, not this manifest.
