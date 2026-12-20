> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Material Function discovery — live verification

Date: 2026-10-08. Scope: read-only existing tools, one engine function, UE 5.8.3 CL58210709 / plugin 0.2.1.

## Verified target

Lead-owned hidden UnrealEditor-Cmd PID 27944; project `D:/01_Work_Projects/ExampleProject/`, MCP `http://127.0.0.1:19090/mcp`, server instance `24674368482516FE5DAEC5991EBFBD96`. Both session listing and active-session identity matched before queries. No Material/Function asset mutation was requested.

## Observed workflow

1. `AssetRegistry.find_assets_by_class`: `/Script/Engine.MaterialFunction` under `/Engine/Functions`, max_results 3. Registry finished loading; 483 matches, 3 returned, explicit truncation.
2. `Material.describe_material_function` on the first returned object, `/Engine/Functions/DistanceFields/Combiners/DistanceField_Intersection.DistanceField_Intersection`: two scalar inputs named `Distance Field 1` and `Distance Field 2`, output `Result` at index 0. Neither input uses its preview value as an unconnected-call default.
3. `Material.inspect_material`, max_nodes 20: all four expressions returned without truncation. FunctionInput recipe properties expose PreviewValue as Vector4f `{X:0,Y:0,Z:0,W:1}`, separate from the false default-enable flag. Max connects to Result. Two input nodes share an expression GUID; inspection flags that handle unstable and preserves individual object paths. No ambiguous node edit was attempted; refusal enforcement was not tested by these read-only calls.
4. `AssetRegistry.inspect_asset_dependencies`, max_results 10: successful immediate package query with zero results, registry not loading. This does not establish completeness of a recursive dependency closure or shader dependencies.

Raw structured responses retained: `Saved/ForgeCoordination/MaterialFunctionHttpEvidence_20261008.json`. Lead checked the successful responses, signature, expression count and PreviewValue fields rather than equating tool return with semantic verification.

## Process lifecycle and preserved evidence

First probe PID18892 used `-ExecutePythonScript`, which completed and the editor exited before HTTP probing; it establishes no HTTP result. Log retained as `Saved/Logs/ForgeMaterialFunctionHttp_20261008_Lead01.log`.

Corrected launch uses `-ExecCmds="py .../material_function_probe_lifecycle_20261008.py"` with a Slate tick callback for normal owned-process exit after a Saved-only stop marker (240-second fallback). No integration/configuration or plugin source changes. The second log records `FORGE_FUNCTION_PROBE_NORMAL_EXIT_REQUEST` and normal shutdown; CIM confirmed no remaining editor process. Log: `Saved/Logs/ForgeMaterialFunctionHttp_20261008_Lead02.log`.

After all build/tests/queries, five protected SHA-256 hashes matched the current baseline and Content count remained 4672. No every-Content-file hash claim.

## Boundaries

Verified one existing function discovery/inspection path over HTTP. No new discovery subsystem was required. Function-instance overrides, every Epic function, function graph authoring, shader evaluation, rendered appearance, GPU parity and performance remain outside this proof.
