# Blueprint validation — UE 5.8.3

Date: 2026-10-09. Target: isolated Win64 Development Editor project, not a production deployment.

## Build

- Engine 5.8.3, changelist 58210709 (compatible changelist 55116800).
- Engine-selected MSVC toolchain 14.44.35219, installed directory 14.44.35207; Windows SDK 10.0.22621.0; bundled .NET 10.
- Attempt 01: failed, 316.609 seconds. Three Niagara test fixtures carried UE 5.3-specific API differences: a private compatibility header, version mutation through a const instance and the removed `bInterpolatedSpawning` member.
- Repair: restore native UE 5.8 fixtures and reapply only the project-neutral sandbox guard. No removed tests, disabled features or UE 5.3 compatibility bridges.
- Attempt 02: succeeded, 278.236 seconds, including compilation and linking `UnrealEditor-VFXForge.dll`.

Build scripts, logs and machine-readable evidence live in the containing validation project, outside this reusable plugin.

## Selected runtime verification

Unattended UnrealEditor-Cmd, NullRHI, no sound, isolated project. Duration 54.754 seconds. Native exit 0 and exported automation report independently checked: exactly five successes, zero failures and zero test warning successes.

| Selector | Result |
|---|---|
| VFXForge.Blueprint.CompileDiagnosticsContract | Success |
| VFXForge.Blueprint.GraphOperations | Success |
| VFXForge.Blueprint.StructureInspection | Success |
| VFXForge.MCP.SessionIsolation | Success |
| VFXForge.Safety.ProjectNeutralSandboxIdentity | Success |

The raw engine log retains a directory-watcher warning for an absent Content directory in the empty sandbox. It does not change these automation outcomes. Other platform SDKs are unavailable; only Win64 was built.

## Preservation and limits

Protected original-plugin comparison: 637 entries, zero changed. Candidate source: 195 files, ten approved overlay changes; all other native source matches its baseline. No production installation, asset/map/stash changes or commit/push performed.

This is a build/test staging copy, not the full companion-tools distribution. No full Niagara/Material regression, rendered appearance, GPU/performance measurement, Blueprint gameplay/PIE, save/reopen or external MCP transport invocation of the new inspector was verified here. The editor process used for tests exited normally. A successful build and this selected partition do not certify all Forge capabilities.
