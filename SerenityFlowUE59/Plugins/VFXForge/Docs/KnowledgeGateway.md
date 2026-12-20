# VFX Forge Knowledge Gateway

VFX Forge has a general planning gate for Unreal and VFX tasks. It is
separate from the material recipe gate so the same workflow can be used for
Materials, Niagara, Scene, Rendering, Animation, and future toolsets.

## Runtime workflow

```text
User task/reference
    -> Knowledge.search_playbook
    -> Knowledge.read_playbook_context      (required, not optional)
    -> Knowledge.create_visual_analysis
    -> Knowledge.approve_visual_analysis
    -> editor mutation tools with analysis_id
    -> domain validation/QA
```

The gateway does not pretend to understand an image by itself. The agent must
record observations and competing implementation hypotheses after consulting
the returned playbook context. An approved hypothesis is attached to every
mutating tool call through `analysis_id`.

## Reading is enforced, not assumed

The gateway remembers which `source_id`s `read_playbook_context` actually
returned content for during the current editor session. `create_visual_analysis`
rejects a `knowledge_ref` that exists in the index but was never read with
`KNOWLEDGE_REFERENCE_NOT_READ`. Finding a document through `search_playbook` is
not proof of reading, and neither is a `source_id` that was skipped because the
character budget ran out. Unknown IDs still fail with
`KNOWLEDGE_REFERENCE_NOT_FOUND`.

`Reset` (and re-configuring roots) clears this read-state along with stored
analyses, so a new session must read its context again.

## Knowledge sources

The gateway indexes Markdown, JSON, and TXT files from:

- Roots configured in **Project Settings > Plugins > VFX Forge MCP > Knowledge > Knowledge Root Paths**
- The active project's `Plugins/VFXAgent/Knowledge`, `Docs`, and `Process`
- The active project's `Plugins/VFXForge/Knowledge`, `Docs`, and `Process`

Default roots are only added when the folder exists, so a project without
`Plugins/VFXForge/Knowledge` indexes nothing extra. VFX Forge's own folders are
indexed under the `plugin` scope, the same as VFXAgent's.

Additional roots are configured through **Project Settings > Plugins >
VFX Forge MCP > Knowledge > Knowledge Root Paths**. Search returns bounded
excerpts and `read_playbook_context` applies an explicit character budget so
the entire vault is never injected into a model prompt.

Relative configured paths are resolved from the active Unreal project's root.
For example, a project may use `_briefs` or `VFXKnowledge` without placing
those project-owned documents inside the plugin.

Keep client briefs, project asset inventories, milestones, and project-specific
agent instructions outside `Plugins/VFXForge`. Put them in a project-owned
folder and add that folder through **Knowledge Root Paths** when the gateway
needs to index it. The plugin's `Knowledge`, `Docs`, and `Process` folders are
part of the reusable VFX Forge distribution and must remain project-neutral.

## Required analysis content

`create_visual_analysis` requires:

- task domain and request summary;
- observations grounded in the supplied visual/task input;
- at least one playbook source reference that has actually been read;
- a complete `visual_structure` block;
- exactly 2 or 3 competing hypotheses with unique IDs;
- a non-empty `rejection_criteria` array.

### visual_structure is effect-agnostic

`visual_structure` describes *how* an effect is constructed, never *which*
effect it is. There is no vortex field, no ring field, and no electric field.
The same nine keys apply to a shield, a waterfall, a muzzle flash, a decal, or
a post-process, which is what lets one gate serve every toolset.

Strings, all required and non-empty:

| Field | Records |
| --- | --- |
| `silhouette` | Outline/shape family read from the reference |
| `topology` | surface, shell, volume, ribbon, sprite sheet, point cloud, ... |
| `spatial_organization` | radial, linear, layered, scattered, hierarchical, ... |
| `motion_model` | static, panning, pulsing, lifetime driven, simulated, ... |
| `value_structure` | Where the bright core, midtones, and falloff sit |
| `color_structure` | Ramps, gradients, hue shifts, tint sources |

Non-empty arrays of strings, all required:

| Field | Records |
| --- | --- |
| `layer_decomposition` | Separable layers to build independently, coarse to fine |
| `representation_constraints` | What the representation may not do |
| `performance_constraints` | Instruction, overdraw, particle, or memory budgets |

Any missing or empty field fails with `ANALYSIS_VISUAL_STRUCTURE_INVALID`, and
the message names the offending field.

### Hypotheses must compete

A single hypothesis is not an analysis, it is a guess. The gateway requires 2 or
3 so representations are actually compared, and caps at 3 so the agent commits
instead of enumerating. Each hypothesis needs non-empty `id`, `representation`,
`rationale`, plus non-empty arrays for `implementation_steps`,
`expected_strengths`, and `failure_risks`. Stating expected strengths and
failure risks up front is what makes the later comparison honest.

Error codes: `ANALYSIS_HYPOTHESIS_COUNT_INVALID` outside 2-3,
`ANALYSIS_HYPOTHESIS_ID_DUPLICATE` for repeated IDs, and
`ANALYSIS_HYPOTHESIS_INVALID` for a missing or empty field.

### rejection_criteria stops the tuning spiral

`rejection_criteria` lists observable conditions that mean the chosen
representation is wrong and work must return to analysis, rather than being
tuned indefinitely. Missing or empty fails with
`ANALYSIS_REJECTION_CRITERIA_REQUIRED`.

The gateway stores the validated content as a draft, and
`get_visual_analysis` returns every validated field including
`visual_structure`, `rejection_criteria`, and the full hypothesis set.
`approve_visual_analysis` selects one hypothesis. Mutation tools reject missing,
stale, or draft analysis IDs with `KNOWLEDGE_GATE_REQUIRED` or
`KNOWLEDGE_ANALYSIS_NOT_APPROVED`.

## Important boundary

This is an execution gate, not a replacement for visual QA. It prevents
ungrounded implementation, but the final effect still needs an implementation
probe, screenshot/pixel comparison, and performance validation. The existing
`MaterialAnalysis` and `MaterialRuntime` tools remain responsible for those
domain-specific checks.
