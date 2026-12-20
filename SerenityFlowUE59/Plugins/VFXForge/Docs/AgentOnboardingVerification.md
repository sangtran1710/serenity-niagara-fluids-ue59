> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Agent onboarding feedback update — 2026-10-08

Status: onboarding verification passed on rebuilt UE 5.8.3; the independent combined Material regression crash remains unresolved.

## Scope and decisions

Antigravity's session feedback motivates clearer discovery and recovery guidance, not weakening safety controls. Direct child calls remain refused; material plan approval, Knowledge analysis, session identity, mutation no-retry behavior, and human-only Custom HLSL opt-in remain unchanged.

Changes:

- MCP server and stdio gateway initialization return `instructions` explaining discovery and nested `call_tool` arguments. The gateway also explains project/session verification.
- Unsupported root child calls retain `-32602`, now include `UNSUPPORTED_META_TOOL` diagnostic data and concrete discovery/wrapper recovery instructions. No fallback child dispatch was added.
- `execute_python` description and missing material marker error explain the separate Knowledge and MaterialAnalysis contracts.
- Session isolation test adds onboarding/refusal/error-ID/session-preservation checks. Existing Custom HLSL preflight test adds missing-plan recovery assertions.
- MCP README links `AgentToolingQuickstart.md`, covering these contracts, named rotation arguments, modern actor enumeration, and limits of screenshot/statistics evidence.

No scene, material asset, editor setting, integration configuration, or safety policy was mutated for this update. The pre-existing graph-layout gate worker is a separate workstream with non-overlapping edited files.

## Executed checks

Command from the project root:

```powershell
python -m unittest discover -s Plugins/VFXForge/Tools/MCP -p test_vfxforge_gateway.py -v
```

Result: 11 tests passed, process exit 0. Retained log:
`Saved/ForgeCoordination/AgentOnboardingGatewayTests_20261008.log`.
The existing offline initialization test now verifies onboarding hints and request-ID preservation. Existing gateway tests continue to cover identity pinning, refusal to retarget, and no replay after mutation timeout/session loss.

`git diff --no-index --check` was run against recoverable snapshots for all seven modified pre-existing files; no whitespace-error diagnostics. Git emitted line-ending conversion notices only. Snapshot directory:
`Saved/ForgeCoordination/AgentOnboardingBaseline_20261008/`.

## Initial pending verification (historical)

The human Editor PID 62208 was present during source edits; a subsequent process check found no UnrealEditor/UnrealEditor-Cmd process. No build or Editor restart was performed. The separate Material layout implementation was still being edited when checked, so a shared plugin build was not attempted against that moving source tree.

After that candidate is stable and the Editor-closed guard is rechecked:

1. Build ExampleProjectEditor Win64 Development without Hot Reload.
2. Run `VFXForge.MCP.SessionIsolation` and `VFXForge.Python.CustomHlslPreflight` into unique report directories; inspect JSON results and logs.
3. Verify initialize instructions and direct-root refusal through the rebuilt HTTP endpoint, without a material mutation.

Those initial pending checks were subsequently executed as recorded below. Gateway process restart and plugin rebuild/restart remain distinct activation steps.

## Independent closure execution

- Gateway: 11/11 passed, retained `Saved/ForgeCoordination/AgentOnboardingGatewayTests_20261008_Closure.log`.
- Build: `Saved/Logs/ForgeMaterialClosureBuild_20261008_Lead04.log`, exit 0, UBA 7.50 s, total UBT 8.63 s.
- Automation: `Saved/Automation/ForgeMaterialClosureTargets_20261008_Lead02/index.json`; SessionIsolation and CustomHlslPreflight each passed cleanly. Combined target run: 14 passed, zero failed, two expected negative-fixture warnings.
- Real HTTP: `Saved/ForgeCoordination/MaterialFeedbackHttpFixed_20261008.json`, process 23484, server instance `81D0CF1A4BDCFD3DB01238AE5B7D6B23`, exact target project verified. Initialize guidance and correlated direct-root refusal verified; no Python mutation was performed by that refusal test.
- No safety gate was disabled. Live clients that predate these changes still require their normal reconnect/restart to load updated gateway guidance.

## Feedback corrections and non-claims

- Python Rotator ordering must not be inferred from C++. Published Epic Python references list roll/pitch/yaw; installed UE 5.8 positional ordering was not probed here. Use explicit keyword arguments.
- Native material nodes are not a crash-free or visual-correctness guarantee.
- Shader instruction count is not measured GPU time; no new verification of the reported 91-instruction material was performed.
- The reported stable session does not close the previously recorded combined Material regression crash. That issue remains separate and unresolved.

Method: realtime-vfx-technical-art and karpathy-guidelines; surgical changes with technical validity kept separate from visual/performance claims.
