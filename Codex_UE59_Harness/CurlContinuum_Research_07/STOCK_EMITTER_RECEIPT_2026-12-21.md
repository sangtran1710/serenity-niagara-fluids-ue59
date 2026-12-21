# Stock emitter comparison receipt
- `NS_Grid3D_StockReference` has three native emitters: `Grid3D_Gas_Master_Emitter`, `Advect_Particles_With_Grid`, and `ParticleSourceEmitter`.
- `Advect_Particles_With_Grid` is an emitter instance, not a module script. Attempting to add `/NiagaraFluids/Modules/Grid3D/Advect_Particles_With_Grid...` was rejected as `MODULE_SCRIPT_NOT_FOUND`, with no mutation saved.
- This confirms the Lagrangian copy cannot be repaired by adding a module with that name. It must retain the stock emitter instance or have its emitter-level parent/DI dependencies rebuilt.
