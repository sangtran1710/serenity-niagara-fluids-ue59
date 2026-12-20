# Observation and request correctness — lab candidate

Scope: revision diagnostics/scheduling, server argument checks, Knowledge excerpt coverage, retained simulation audit jobs, and read-only native stack issues. No production deployment is authorized by this document. See the lab-root OBSERVATION_ACCEPTANCE.md for evidence and unresolved cases.

## Source revisions

Existing validator tools and budget audit remain the entry points. Referenced graphs are scheduled once rather than once per waiting caller. Every previously fingerprinted unique object is still serialized; object/call/byte limits were not raised. revision_diagnostics identifies limit_name, observed, limit, object/call counts and serialized_bytes. A summary reports these diagnostics; stale-page refusals preserve their error code and report unavailable-revision diagnostics when applicable. This is not an unrestricted graph analyzer.

## Arguments

The registry checks declared JSON shapes and additionalProperties:false boundaries recursively before authorization or execution. Semantic requirements/ranges continue to be enforced by the child tool. Explicit opaque value/property maps are not arbitrary schema-inferred structs; the numeric and renderer codecs reject undeclared vector/color components after resolving the native type. The bounded source-tree schema now declares its nested child inputs and float-curve keys. No alias guessing or automatic correction.

Niagara.activate_system takes activate, not active. A typo returns INVALID_ARGUMENT with argument_path and discovery context, and does not invoke the actor delegate. Native IDs and approved Knowledge gates remain required for writes.

## Knowledge excerpts

read_playbook_context retains documents and characters_used and adds source_results for every requested source. status is returned, truncated or skipped; reasons distinguish exhausted budget, unavailable source and empty source. A nonempty returned excerpt is counted as read. Truncated does not mean the complete document was read. Skipped sources are not newly added to the session's read set; a previous successful read is not revoked by a later skipped call.

## Audit jobs

Only one simulation audit can be queued/running at a time. AUDIT_JOB_BUSY includes the active job ID/state. Completed results remain queryable after a new job starts, within this Editor process's audit_session_id. No silent eviction: 32 completed archival slots plus the current slot are bounded; full capacity refuses new work with AUDIT_JOB_CAPACITY_FULL. No cross-process/restart recovery or disk persistence. Poll the exact returned job_id in the same selected project/session. This policy is explicit but not a long-term job database.

## Native stack issues

Discover Niagara.get_niagara_stack_issues through describe_toolset. Required asset_path; optional exact emitter_name and module_guid. A module GUID filter without an emitter can return multiple inherited occurrences; identity is the emitter/module/issue tuple, not issue_id alone.

```json
{"toolset_name":"Niagara","tool_name":"get_niagara_stack_issues","arguments":{"asset_path":"/Game/Effects/NS_Example.NS_Example","emitter_name":"Primary"}}
```

The tool reads FStackIssue severity, short/long text and descriptive fix options using an owned system, inherited-parent and referenced-script closure. Full issue mode is required because Epic suppresses module issues in data-processing mode. Compilation, compile-for-edit and simulation are disabled. Fix delegates are never executed or exposed as write handles. Source revision and dirty state are checked afterward. Native source caches in shared graphs must not be treated as permission to write originals.

Limits: 64 parents, 256 copied scripts, 8192 stack entries, 64 levels, 2048 issues. complete:false indicates bounded traversal, not a clean stack. Unsupported/ambiguous source identity refuses. Native issues are not compiler diagnostics, simulation correctness or visual approval. No apply-fix writer is included.

## Rollout boundary

All builds and fixtures belong to marked lab projects. Keep the running TechLab pilot untouched. A future deployment requires explicit user approval, target-Editor closure, an exact current-plugin backup, comparison of target-only integrations and accepted source/DLL identities, then a read-only MCP loading check. Do not copy lab Content, Saved fixtures or Intermediate into production.
