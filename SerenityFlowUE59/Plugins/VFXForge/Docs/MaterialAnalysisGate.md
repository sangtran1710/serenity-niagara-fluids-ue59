# VFX Forge Material Analysis Gate

Material work now has two gates:

1. `Knowledge` is the general Unreal/VFX knowledge and visual-analysis gate.
2. `MaterialAnalysis` is the material-specific execution contract.

An agent must approve a Knowledge visual analysis before any editor mutation.
Material graph commits additionally require the approved material plan described
below.

Material graph commits must start with a structured visual plan. The plan is
kept in-memory for the current Unreal editor session.

## Required workflow

1. Call `MaterialAnalysis.list_material_recipes`.
2. Call `MaterialAnalysis.create_material_plan` with the observed visual
   contract.
3. Call `MaterialAnalysis.approve_material_plan`.
4. Build only the approved representation.
5. Call `MaterialAnalysis.validate_material_implementation`.
6. Commit through `Material.commit_material_edit` with `material_plan_id`.

`Material.commit_material_edit` rejects missing, draft, expired, or mismatched
plans. For Python material mutation scripts, include this marker:

```python
# VFXForgeMaterialPlanId: material-plan:<approved-id>
```

Without the marker, Python scripts containing material mutation APIs are
rejected. Read-only Python and non-material scene scripts are unaffected.

## Implementation mode

`create_material_plan` accepts an optional `implementation_mode`:

| Value | Meaning |
| --- | --- |
| `native_graph` | Default. Material graph nodes only. |
| `texture_assisted` | Native graph plus authored texture inputs. |
| `custom_hlsl` | Permits a Custom HLSL (`MaterialExpressionCustom`) node. |

Omitting the field keeps the previous behavior and resolves to `native_graph`.
Any other value is rejected with `MATERIAL_PLAN_INVALID`. The resolved mode is
returned by `create_material_plan`, `get_material_plan`, and
`approve_material_plan` as `implementation_mode`.

## Custom HLSL policy

Custom HLSL from MCP automation is off by default and fails closed.

- `create_material_plan` with `implementation_mode=custom_hlsl` is rejected with
  `CUSTOM_HLSL_NOT_ALLOWED` while the opt-in is off.
- `Python.execute_python` rejects any material mutation script that creates or
  configures a `MaterialExpressionCustom` node with `CUSTOM_HLSL_NOT_ALLOWED`
  while the opt-in is off. This check runs before the plan lookup.
- With the opt-in on, such a script is allowed only when its referenced approved
  plan declares `implementation_mode=custom_hlsl`. A `native_graph` or
  `texture_assisted` plan is rejected with `CUSTOM_HLSL_PLAN_MODE_MISMATCH`.
- `MaterialExpressionCustomOutput` is a different node type and is not gated.
- Read-only Python and non-HLSL material mutation behavior are unchanged.

### Manual opt-in location

The opt-in is a human-only action. No MCP tool can read-modify-write it.

- Editor: **Editor Preferences > Plugins > VFX Forge MCP > Safety > Allow Custom
  HLSL From MCP**.
- Config file: `Config/DefaultEditorPerProjectUserSettings.ini`

```ini
[/Script/VFXForge.VFXForgeMcpSettings]
bAllowCustomHlslFromMcp=True
```

The setting is per-project editor user settings, so enabling it does not affect
other machines or other projects. Turning it back off restores the fail-closed
behavior immediately; existing `custom_hlsl` plans then stop being usable for
Python HLSL authoring.

## ElectricRadialRing2D guardrails

The curated `ElectricRadialRing2D` recipe enforces:

- `camera_facing_plane` or `sprite` representation;
- `centered_polar` UV space;
- `polar_uv_flow` or `uv_panner` motion;
- no `WorldPositionOffset`;
- no procedural `Noise` expression;
- expression-count proxy budget of 120;
- animation source required.

The expression count is a planning proxy, not a shader instruction count.
Final shader instructions still require a compiled material stats read from the
editor.
