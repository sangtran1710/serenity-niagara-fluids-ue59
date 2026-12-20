> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Native HTTP Workflow Verification (FORGE-NATIVE-HTTP-INSTANCE-CLOSE-01)

Date: 2026-10-06. Target: `D:/01_Work_Projects/ExampleProject`.  
Allowed edits only: runner, mocked tests, this doc. **No live UE/HTTP in worker session.** Final closure live re-run **PENDING** until Codex executes.

## Accepted prior INSTANCE-01 live SUCCESS (initial proof)

| Field | Value |
| :--- | :--- |
| Record | `Saved/Automation/ForgeHttpWorkflow_20261006_103517_8275cae6_record.json` |
| Outcome | `SUCCESS` (exit 0) |
| Engine | Exact UE **5.8.3** PID **21020** |
| Override / asset / clear | Actor **4.5**, asset default **3.25**, clear fallback **3.25**, linked identity retained |
| Cleanup | Scene-owned actor cleanup receipt PASS; five protected hashes match; scratch absent |
| Independent mocks | **37/37** normal and `-O` (each ~0.178 s); gateway **11/11**; reviewer **2/2** |

**Honesty:** That initial live SUCCESS predated fail-closed get/clear identity gates. Missing or wrong returned `label` / `param_name` / `param_type` on get, or missing clear identity, could previously pass when values alone matched. Asset-path mismatch after exact label match could also leave an owned Entry actor without cleanup. Do not treat `…103517_8275cae6` as closure proof.

**NONCLAIMS (unchanged):** no particle/visual/GPU/perf proof; destroy receipt ≠ global bind/leak proof.

## INSTANCE-CLOSE-01 (this milestone)

Bounded fail-closed closure only — preserve feature behavior; no transport/framework growth; no relaxation of value/default/hash gates.

1. `_assert_get_niagara_parameter_identity`: require nonempty exact actor `label`, exact resolved `param_name` (no friendly guess on get), `param_type==float`.
2. Clear: require nonempty returned `label`/`param_name`; label must equal owned; param compatible via `_user_param_names_compatible` (friendly allowed only where clear contract normalizes).
3. Lifecycle: set `owned_label` after exact returned-label match but **before** `asset_path` guard so mismatched-system spawn still destroys the known owned actor. Never destroy arbitrary returned label on label mismatch.
4. Mocks: extend wrong-spawn with asset-path mismatch + cleanup assert; add missing/wrong get identity and missing clear identity with owned cleanup.

### Mocks

- End-to-end instance success / clear fallback / retained link / cleanup (identity fields present).
- Wrong spawn: label mismatch → no destroy; asset_path mismatch → destroy owned label.
- Asset-default isolation failure with owned actor cleanup.
- Clear wrong effective_value with cleanup.
- Get/clear identity failures (missing label, wrong get param_name, missing clear label) with owned cleanup.

## Commands for Codex

```bat
cd /d D:\01_Work_Projects\ExampleProject\Plugins\VFXForge\Tools\MCP
python -m unittest test_native_http_runner_mocked -v
python -O -m unittest test_native_http_runner_mocked -v
python -m unittest test_vfxforge_gateway -v
python test_native_http_workflow.py --authoring
```

Final INSTANCE-CLOSE live SUCCESS remains **PENDING**. Initial live baseline `…103517_8275cae6` accepted with the missing-field gate risk noted above.
