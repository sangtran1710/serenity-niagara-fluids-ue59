# Epic channel contract — UE 5.8.3, inspected before pack implementation

## Observed, not inferred from EOO filename

- `M_SmokeAndFire_Sprites`: Emissive Texture uses atlas **R**, Occlusion Texture **G**, Opacity Texture **A** (unless explicitly selecting Use Red Channel For Opacity). Native Particle SubUV and Material SubUV branches agree. `MI_ExplosionRoil_8x8` binds the Sprites EOO/Normals textures; Use Material SubUV defaults false. Normals uses a separate Normal sampler.
- Native texture source decode: Sprites EOO 2048² RGBA16F; R range 0..0.99707, G .32495..1, **B constant zero**, A 0...77637; alpha mean .20093 and variance .06828. Source settings SRGB=true, default compression, alpha retained. These are source-linear float values, not compressed GPU pixels.
- Sprites Normals 2048² RGBA16F, SRGB=false, TC_Normalmap; alpha constant1. R .29395...76953, G .30371...77979, B 0...08667. Do NOT assume source B points positive Z: material normal sampler/compression reconstructs runtime normal from RG. The historical processing provenance is not established.
- Utility-folder textures are 4096² and have different pixel statistics; same basename does not establish byte equality or exact ancestry.

## Inspected utilities

- `EUB_ShuffleTextureChannels` exposes independent source texture/channel for R/G/B/A, assigns one-hot channel vectors to `M_ShuffleTextureChannelsCrowd`; that material routes RGB selectors to emissive and `1-selectedAlpha` to opacity for render-target alpha transport. It is not an EOO-specific preset. Static texture creation preserves source SRGB/compression and may drop alpha when selected missing; Forge must not blindly invoke its defaults.
- `EUB_CrossFadeSpriteLoop` passes TilesX/Y, texture and Normalize to `M_CrossFadeSpriteLoop`, renders RGBA16F and creates `_Loop`, preserving SRGB/compression. Graph offsets source by floor(TilesX*TilesY/2), wraps row-major, constructs cell-time crossfade, smoothstep and lerp. Optional RGB normalization decodes `(rgb-.5)*2`, normalizes, re-encodes `.5*n+.5`; alpha is crossfaded independently. `NormalizeRGB` has the same decode/normalize/re-encode rule.
- `Grid3D_Gas_InitializeBakerTools` graph: static Baker Mode==1 selects AO, ==2 selects normals, >0 enables Baker. Static Use Emissive Material and Multiply Color With Extinction are ANDed with UseBaker. Existing generic runtime literal writer correctly refuses these static RI inputs; do not bypass it with a guessed runtime int write.

## Forge pilot contract

EOO stores linear `(clamp(Emissive.R), clamp(Occlusion.R), 0, clamp(Opacity))`; normals retain a separate explicit encoded-vector contract. Native small-bake SceneColorHDR alpha must be inverted once. Any unpremultiply, background, normalization or remap must be recorded, not inferred from an asset label. Output uses linear float source initially to avoid silently applying the historical source SRGB flag to mask bytes.

Evidence in lab: `Saved/Forge/Tools/Tests/FluidsPipeline/05_EpicGraphEvidence.json`, `04_EpicPixels/channels.receipt.json`, 32 per-channel previews, `06_SourceChannelTest/index.json` (1/1 pass). Native TextureExporterTGA is NOT safe for this float source: the first lab editor asserted SupportsTexture; crash/log retained. Source.GetMipImage reader succeeded without mutating original assets. Graph inspection kept package_dirty false.

This verifies the consumer contract and utility implementation; it does not prove how Epic historically generated or graded each final texture.
