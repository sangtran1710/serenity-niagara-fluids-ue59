# Organization plan gate — proposed contract before implementation

Recorded after slice04 acceptance, 2026-10-16. User approval of this schema is
required before deployment. Implementation and tests are authorized in the lab.

Project-owned profile: `Config/ForgeOrganization.json`. Forge reads this file;
it never creates, edits or normalizes it. Seed example derived from the naming
section of the project's AGENTS.md (project roots must be set by its owner):

```json
{
  "schema_version": 1,
  "mode": "warn",
  "effects_root": "/Game/BlueprintLab/Effects",
  "ns_first": true,
  "plugin_parent_roots": ["/NiagaraFluids/"],
  "asset_rules": {
    "system": {"prefix":"NS_", "folder":""},
    "emitter": {"prefix":"NE_", "folder":"Emitters"},
    "material": {"prefix":"M_", "folder":"Materials"},
    "material_instance": {"prefix":"MI_", "folder":"Materials"},
    "texture": {"prefix":"T_", "folder":"Textures"},
    "source_link": {"prefix":"SRC_", "folder":"Textures"}
  }
}
```

Profile schema: object, required `schema_version`=1, `effects_root`=/Game/package
path, `ns_first`=true, `plugin_parent_roots`=array of plugin mount roots,
`asset_rules`=nonempty map of the six kinds shown. Each rule requires nonempty
`prefix` and relative `folder` (empty permitted). `mode` is optional, default
`warn`; `enforce` is recognized only when explicitly set in this owner file.
Missing/invalid profile always reports warnings and never enables enforcement.
No caller parameter can enable enforcement. Profile max256KiB.

Optional `organization_plan` on existing Knowledge.create_visual_analysis:

```json
{
  "schema_version": 1,
  "effect_name": "Sparkle",
  "assets": [
    {"kind":"system", "path":"/Game/BlueprintLab/Effects/Sparkle/NS_Sparkle"},
    {"kind":"material", "path":"/Game/BlueprintLab/Effects/Sparkle/Materials/M_Sparkle"}
  ],
  "emitters": [
    {"ownership":"embedded", "system_path":"/Game/BlueprintLab/Effects/Sparkle/NS_Sparkle"},
    {"ownership":"plugin_parent", "system_path":"/Game/BlueprintLab/Effects/Sparkle/NS_Sparkle", "parent_path":"/NiagaraFluids/Emitters/NE_Template"}
  ]
}
```

Plan schema: object with `schema_version`=1, nonempty single-segment effect_name,
`assets` array1..256 of {kind,path}; package paths (no object suffix), unique.
`emitters` array0..256 with ownership embedded/plugin_parent/reusable_asset and
system_path referencing a planned system. plugin_parent requires parent_path
under a profile-approved plugin mount. reusable_asset requires parent_path to
a planned emitter and nonempty reuse_reason. Embedded emitters do not require
NE assets. Each standalone emitter must be justified by a reusable_asset entry.

Result `organization_audit`: mode, status pass/warn, blocking, read_only=true,
profile_path and issues[{status,code,message,path}]. Missing plan warns without
breaking existing create/approve calls in warn mode. Bad prefix/folder warns.
Analysis stores the plan. Get/approve and mutation authorization re-read profile
and re-evaluate; owner-file enforcement may block approval/mutation, never move
or rename anything. Knowledge.audit_organization_plan performs an end-of-turn
read-only audit of the plan plus existing asset paths under the effect folder;
missing planned assets are unknown (a plan is not an asset creation receipt).
No total score, auto-fix, file movement, rename, or profile write.

Generated output NN_Description naming stays an AGENTS.md caller convention;
this slice checks planned Unreal asset prefixes/folders, not arbitrary files.
