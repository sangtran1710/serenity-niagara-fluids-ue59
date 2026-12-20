# Blueprint scalar declarations through edit checkpoints

This extends the existing [graph edit checkpoint](BlueprintGraphEditPlan.md), not a new bypass or a general Blueprint structural transaction engine. It uses shared native types on UE 5.3.2 and UE 5.8.3 and contains no project/effect-specific capability rules.

## Agent workflow

1. Verify the bridge's selected project/session and permitted asset scope. Inspect the Blueprint and select an exact locally owned K2 `graph_path`.
2. Call `Blueprint.plan_blueprint_graph_edit` with its normal `asset_path`, `graph_path`, `session_id` and `operations`. Add an operation with `operation=declare_scalar_variable`, `variable_name`, `variable_type` and typed JSON `value`.
3. Review its exact generated variable GUID, normalized declaration default, precision flag when present, identity and checkpoint limits. Variables are **class members**, not local variables of the selected graph; the graph anchors the editing context only.
4. Apply the stored ticket through the existing Knowledge authoring gate with explicit boolean approval. No caller operation overrides, silent rename or replacement of an existing variable.
5. Inspect the declarations. Before creating get/set nodes that require the generated/skeleton property, call the explicit compile tool and inspect diagnostics. Apply does not regenerate the skeleton or compile a class. The cached generated class/CDO remains stale until compilation.
6. Compile/save and later graph edits can invalidate the checkpoint. If recovery is needed before those boundaries, call the existing rollback tool. Use durable backups for workflows that must survive compilation/save/restart; these checkpoints are not such backups.

Example operation (in the normal plan's `operations` array):

```json
{
  "operation": "declare_scalar_variable",
  "variable_name": "Intensity",
  "variable_type": "float",
  "value": 1.25
}
```

## Supported types and defaults

| `variable_type` | Required JSON `value` | Native compiled property |
|---|---|---|
| `bool` | Boolean, not a string | `FBoolProperty` |
| `int32` | Finite integral number within −2,147,483,648…2,147,483,647 | `FIntProperty` |
| `float` | Finite number within single-precision range | `FFloatProperty`, not double |
| `double` | Finite number | `FDoubleProperty` |
| `name` | String shorter than native `NAME_SIZE` | `FNameProperty`, native FName identity/case semantics |
| `string` | String, including empty, up to 4,096 characters | `FStrProperty` |

Values are required. No string-to-number/boolean coercion. Float defaults round to native single precision; the preview includes `default_rounding_applied` when applicable. A nonzero value that underflows to float zero is refused; choose double or an explicit zero. Overflow/nonfinite/fractional integer values are refused. String/name defaults preserve raw text as required by Blueprint's native `PropertyValueFromString`, rather than adding ImportText quotation marks. Embedded null characters are unsupported. Empty string defaults are valid.

Variable names use ASCII identifiers (letter/underscore first, then letters/digits/underscores), at most 100 characters, plus native `FKismetNameValidator` checks. Conflicts with local/uncompiled declarations, inherited members, graph/function/component names and native names are refused. Names in one batch must be unique by FName identity, including case-insensitive duplicates. Apply rechecks native name availability to catch pending ancestor declarations added since preview.

No arrays/maps/sets, struct/enum/object/soft references, Text/localized fields, replication/instance-editing flags, category/metadata editing, rename/delete or function outputs are provided by this operation. Existing object-variable tools are not removed. Discover the running schema instead of guessing unsupported fields.

## Single-asset safety boundary

Declarations require the exact native `UBlueprint` class, `BPTYPE_Normal`, an existing parent/generated/skeleton class, an owned native K2 graph, a completed cached AssetRegistry index and no known descendants. Loaded descendants are checked by Blueprint hierarchy; indexed descendants are queried by the exact generated-class asset path. Non-transient assets need an exact on-disk index record; no implicit scan/save/wait is performed. Cached registry evidence is not a fresh disk/cook-wide dependency closure. The `/Engine/Transient` exception is for in-memory fixtures, not permission to bypass checks on arbitrary unsaved production assets.

The native `FBlueprintEditorUtils::AddMemberVariable` convenience function can validate/rename child members and regenerate the skeleton. This checkpoint intentionally constructs only the supported scalar `FBPVariableDescription`, matching the native scalar declaration flags/default category, and appends it to the selected Blueprint. It does not invoke child renaming or skeleton compilation. Defaults are Blueprint-editable and disabled for instance editing, as in the native scalar creation path. Unsupported asset/descendant cases require a separately authorized multi-asset contract; they are not silently processed.

The observation now includes the complete exported local `FBPVariableDescription` fields (GUID/type/default/category/flags/metadata), not only the structure reader's abbreviated declaration payload. Exported declaration text is limited to 65,536 characters per variable and 1,048,576 characters total; 256 resulting declarations maximum. Graph traversal still has its existing count limits, not a universal byte/time bound.

Within a mixed batch, node fields are written first and declarations appended second; supported operations are independent and do not add/bind nodes. Postconditions verify the existing declaration prefix and every appended description exactly. Partial failure restores written node fields and removes only the new declaration GUID/name pairs. Explicit rollback refuses changed observations, removes those same pairs, and preserves all graph nodes and pre-existing metadata. It does **not** call `RemoveMemberVariable`, which can delete variable-reference nodes. Neither path rewinds compiler/cache/CDO/runtime/disk state.

These are reversible declaration fields, not a complete structural asset snapshot. Existing checkpoint expiry/session/identity/gate limits still apply. `declaration_compile_required=true` is not a compile-success certificate. Legacy writers are not automatically routed through this plan.

## Verification scope

The new `VFXForge.Blueprint.ScalarDeclarations` automation test covers all six compiled native property types and exact default values, single/double precision distinction, UTF-8/Vietnamese text with quotes/newline/backslash and empty string, original metadata/GUID preservation, no implicit class replacement, duplicate/uncompiled/inherited name refusal, typed-input/range limits, float rounding/underflow, loaded child collision without rename, pending ancestor conflict at apply, mixed-batch recovery and partial-declaration failure recovery. Explicit compilation is tested separately and invalidates an old rollback ticket.

Tests are isolated, in-memory fixtures. External MCP transport, non-transient disk-asset/indexed-descendant fixtures, saved Blueprint roundtrip, PIE/gameplay and full Forge regression are not certified here. The native cached descendant query is not represented as an exhaustive fresh dependency audit. Earlier UE 5.3 DataChannel/material-rendering release blockers remain unrelated and open.

Native source references in both engine installations: `Runtime/Engine/Classes/Engine/Blueprint.h` (`FBPVariableDescription`), `Editor/UnrealEd/Private/Kismet2/BlueprintEditorUtils.cpp` (`AddMemberVariable`, `RemoveMemberVariable`, `ValidateBlueprintChildVariables`, `PropertyValueFromString_Direct`), `Editor/UnrealEd/Public/Kismet2/Kismet2NameValidators.h`, and `Runtime/AssetRegistry/Public/AssetRegistry/IAssetRegistry.h`. Source availability alone is not runtime certification; check the accompanying test receipts.

Final isolated Win64 results, 2026-10-09: UE 5.8.3 build 18 succeeded in 10.656 seconds; runtime 12 passed 8 selectors with no test warnings/failures in 21.335 seconds. UE 5.3.2 build 35 succeeded in 8.698 seconds; runtime 16 passed 8 selectors (3 successes + 5 successes with warnings, no failures) in 18.525 seconds. ScalarDeclarations has three retained native `/Engine/Transient` scan warnings on UE 5.3 and zero errors; no such test warnings on UE 5.8. Seven shared Blueprint files match across candidates; originals remain unchanged. These are observed incremental build/runtime times, not a tool performance benchmark.
