# H3 Sprite Field Probe

Approved analysis `analysis-1085EE7E401250166FC14DBAD1803693`.

Material inspection confirmed `MI_SonatFlow_LitGrainSprite` is a masked DefaultLit Niagara Sprite material. It is valid for SpriteRenderer and was assigned only on the scratch CPU emitter. No master asset was modified or saved.

Scratch asset `/Game/VFX/SonatFlow/Research/NS_H3_CPU_Field` compiled after correcting the HLSL input contract to use the named `UID` input. Native captures were produced at 1920x1080, side view, and 1080x1440.

Observed result

- Side view shows a grounded fan-shaped plume with depth reach and a tapered outer edge.
- Front view shows three scale bands, but they read as sparse curtains rather than dense organic curl formations.
- The output remains visually white and lacks verified texture-driven color behavior.
- Front and side framing still touch the capture edge. `3:4` is edge-clean.
- Interior density is visibly gappy at native resolution. Distinct curled tips are not proven.

Verdict FAIL. Do not integrate, save, commit, or push.
# H3 dense rerun addendum

Spawn rate was increased from 1,800 to 12,000 for a density probe. Native side capture becomes denser and shows a grounded tapered fan. It still fails because the silhouette is a curtain/fan instead of a curled formation, the top edge remains touched, the front contains no distinct camera-ward tips, and the material remains visually white. This is a topology experiment only and is not eligible for master integration.

Master integrity check after the probe

- `/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster`
- `emitter_handle_count=2`
- `owned_emitter_object_count=2`
- no scratch emitter added to master
- no master save, commit, or push
