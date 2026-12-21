# Research_08 stock-backed prototype result
Duplicating the full stock Grid3D system preserved the emitter-level dependency graph and produced real field motion
- Grid3D gas p50 90.98 cm/s
- Advect_Particles_With_Grid p50 74.09 cm/s
- ParticleSourceEmitter p50 211.82 cm/s
- multi-layer overhang ratio 0.7170
- heightfield collapse warning false
- compile diagnostics 0 errors, 0 warnings

The copied CurlVeils emitter ran at zero position/speed because its scratch-pad function references still pointed to Research_07. UE refused to save the mixed system with invalid references. The stock-backed system remains a valid in-memory research diagnostic, but no Research_08 asset was committed. This identifies the correct architecture and the next required fix is to recreate or relink CurlVeils scratch-pad modules inside the new system before saving.
