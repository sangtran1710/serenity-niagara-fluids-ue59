# UE 5.3.2 port candidate — compatibility status

Target checked: Windows Win64, UE 5.3.2 (29314046). This is an isolated trial, not approved production deployment. Original plugin installations remain untouched.

## Evidence so far

The port compiled using the target engine, including native API repairs rather than only changing EngineVersion. Discovery exposed 13 toolsets / 174 child tools. The broad D3D12 automation partition reported 39 successes, 4 successes with warnings and 1 failure across 44 tests. A separate Material visual-evidence attempt crashed. Therefore neither full runtime support nor production readiness is established.

## Release blockers

- Niagara DataChannel game payload: a two-row fixture reads four rows through the UE 5.3 native path. The fixture remains failed; expectations were not weakened and engine source was not modified.
- MaterialInstance visual evidence/shader statistics: incomplete root shader compilation followed by a render-thread crash. Not resolved. Exclusion from subsequent diagnostic subsets is not removal of the test or certification.
- Offscreen D3D12 startup emitted a SwapChain4 ensure. Environment/render-capture verification remains incomplete.

## Explicit compatibility boundaries

- Stateless/lightweight Niagara is unavailable in this engine; refused explicitly.
- Solo-mode emitter enable is not implemented natively in this version; unsupported operations are refused.
- Source VDB grids and validated source import/export lack matching engine support; affected exports are refused.
- AssetRegistry cook-rule/chunk-only queries lack corresponding support; refused rather than fabricated.
- Nanite fallback metadata and root Material pin inspection can be unknown.
- Material navigator automatic scrolling/pulsing is unavailable.
- SimCache support is limited to loaded-object identity/default debug metadata; do not infer full recorded simulation inspection.
- Native/private API adapters are pinned to this engine version and require a fresh audit when upgrading.

CPU native-chain, local-space and randomness diagnostics have passed in the tested partition. This does not certify GPU rendering, art quality, all assets, performance or the advanced external persistence runner on arbitrary projects.

Integration requires user approval, a clean staging copy, target-project dependency/build validation, isolated runtime validation of the blockers and a recoverable replacement procedure. Do not merge this candidate merely because it builds.
