# Material feedback closure — 2026-10-08

Overall: partial closure, 3 of 4 work items verified. Combined rendering regression remains open; not production-readiness approval.

| Work item | Evidence and outcome |
| --- | --- |
| Agent discovery/recovery guidance | Gateway 11/11; SessionIsolation and CustomHlslPreflight passed; initialize guidance and direct-root refusal verified over real HTTP. |
| Mandatory graph layout | Six LayoutGate cases passed, including layout-only coordinate preservation, late compile rollback, ambiguity refusal and repeat-arrangement invariance. Gate covers Material edit committer, not arbitrary external/Python graph edits. Geometry is estimated, not pixel QA. |
| Asset thumbnail through HTTP | Required analysis_id allowlist repaired without bypassing Knowledge validation. Actual 256x256 PNG inspected; hash/byte count/dirty-state receipt verified. |
| Combined RenderCore crash | Reproduced, narrowed to non-no-op reset fixture plus later rendering group. Actor cleanup, pre-discard compilation/render drain and valid texture substitution do not resolve it. Exact root cause unknown; no final combined suite PASS. |

## Retained evidence

- Target suite: `Saved/Automation/ForgeMaterialClosureTargets_20261008_Lead02/index.json`, 14 passed / 0 failed / 0 not run, two expected negative-fixture warnings, engine 2.87963 s, process exit 0.
- Actual HTTP: `Saved/ForgeCoordination/MaterialFeedbackHttpFixed_20261008.json`, PID 23484, exact project identity, engine 5.8.3. PNG: `Saved/VFXForge/MaterialProbes/closure_http_material_20261008_202052.png`; SHA256 `10710587C5CAF4F0265A25606E8CEE64F0CC3E676AB1E81383A48F08F987D155`.
- Latest build: `Saved/Logs/ForgeMaterialResetValidTextureBuild_20261008_Lead02.log`, exit 0, total 10.64 s. Only reset test fixture changed after the 14-test target and HTTP runs; their production sources are unchanged.
- Failed combined run: `Saved/Logs/ForgeMaterialClosureRegression_20261008_Lead01.log`, exit 3, AV 0x22adb, no index.json.
- Isolation and rejected hypotheses: `MaterialInstanceVisualEvidenceVerification.md` and `MaterialInstanceResetVerification.md`.

## Source safety and limits

Five protected hashes match the fresh pre-run baseline; Content remains 4675 files. L_VFX hash is `BCABC5CF1592A21D260D88E5D72E3F79D6513856A4DF8559CA4679696E4C1674`; older report baselines do not overwrite later user work. No production asset save or forced human Editor shutdown. Owned diagnostic runners exited; no UnrealEditor process remained at final check.

No final FX appearance, arbitrary material graph semantic equivalence, texture/static-switch visual response, GPU time or crash-free operation claimed. Unknown engine stack offsets must not be assigned function names without symbols.

Method: realtime-vfx-technical-art and karpathy-guidelines; preserve provenance, separate build/transport/render evidence, and reject unverified fixes.
