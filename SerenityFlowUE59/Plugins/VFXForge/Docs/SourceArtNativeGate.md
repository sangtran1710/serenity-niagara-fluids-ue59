# Source Art native gate — lab implementation, not released

## Scope and portability

UE 5.8 only. The resolver, SHA256 dependency snapshot, CLI process runner,
diagnostic policy and PNG decode are native C++. XmlParser, PlatformCrypto and
IImageWrapper are engine modules. This source-art path does not invoke system
Python, UE Python, Pillow, a shell, Designer GUI, bridge or mailbox. Other existing
Forge features still depend on UE's bundled Python plugin.

`VFXForgeMcpSettings` adds `SourceArtRoot` (default `SourceArt`) and
`SourceArtToolchainProfile` (default `Config/ForgeSourceArtToolchain.local.json`).
The profile holds local absolute `cooker`, `renderer`, `standard_packages` paths.
Do not put machine paths into a job manifest or commit the local profile.
These settings now feed the lab create/export job service; human UI and import
integration remain pending. See SourceArtLinks.md for actual supported scope.

## Native gate

`StageExport` is worker-only and requires a new staging directory within the
canonical source root. It resolves and hashes the SBS, standard library packages
and external resources, checks CLI diagnostics after cook and render, decodes
PNG8 against channel/dimension contracts and rechecks dependencies. A result is
only `validated`; it is never published or imported by this function. The current
adapter expects one output mask; general job contracts are still pending.

Limits: 256 dependencies, 64 package recursion depth, 64 MiB per file,
128 MiB aggregate, 200,000 parsed XML nodes, 120 seconds per process,
2 MiB process text output. Unknown resource/alias adapters, DTD/entities,
encoded resource URLs and paths outside canonical roots are rejected explicitly.
This is not a general XML parser or complete support for every Designer graph.

`SaveExportReceipt` is create-only. It includes run ID, timestamps, dependency
hashes, executable/arguments, native exit, elapsed time, verbatim stdout/stderr,
rejected multiline diagnostics, failure and staged output. A failed run must
retain its receipt; do not infer success from an SBSAR or PNG left in staging.
No cleanup, publication, import, asset rollback or multi-file journal is provided
by this layer.

## Warning approvals

Default: any warning/error diagnostic rejects the run, even at CLI exit zero.
The policy reads reviewed project rules; the lab now has a human-only review UI,
not yet click/render accepted, and no public MCP operation for creating rules. Automation fixtures are not
human approvals and must not be copied into a project's approved rules.

The provisional rule schema is version 1, up to 64 rules, with `id`, `source`
(`cooker`/`renderer`), `match: exact`, `exact_line` (the entire multiline diagnostic),
`reason`, `reviewer`, `reviewed_utc`, and optional `normalization`.
Errors cannot be approved. Regex/wildcard modes are refused. Matching includes
continuation lines such as parameter name and graph path, not only the header.

`normalization: native_package_uid_v1` normalizes only an unsigned numeric
`?dependency=` ID on an `IN_GRAPH: pkg:///` line with an empty tail or ` [1]`.
Adobe changes this transient package number between runs. All other text must
match exactly; a different parameter or diagnostic remains rejected. `none`
requires exact text throughout. The raw original diagnostic remains in receipts.
The human dialog shows raw text and this narrow normalization policy before
approval; agents may only propose a review. On the shortcut choose Review Export
Warnings, select a rejected receipt, choose a warning, enter reason/reviewer,
then approve. Source/manifest/dependencies and receipt must remain unchanged.
Config/ForgeSourceArtWarnings.json is project-wide intent; old config backups and
staged candidates remain under Saved/ForgeSourceArt/WarningReviews. A saved rule
does not automatically export/reimport. Synthetic persistence tests passed;
actual human-click/real-warning re-export acceptance remains open.

## Verification and remaining work

Native tests: `VFXForge.SourceArt.NativePolicy`, `NativeCLI`, `LinkIdentity`,
`CreateJob`, `ExportJob`, `ImportUpdate`, `ImportUpdateRGBA`, and
`DesignerOpenPolicy`. The clean project
runner is `RunSourceArtClean.ps1` in the UE 5.8 lab, which narrows PATH to Windows
directories and rejects the run if system Python resolves.

Native tests do not certify visual art, project delivery readiness, or the whole
slice. The provisional manifest/scan/read-only placement foundation now exists;
see `SourceArtLinks.md`. Create/export APIs passed native and sampled live MCP;
Human UI actions, import/update backups and P2 launch rules now have lab source
and native test evidence; actual click/render and full fault/relocation acceptance
still remain open. No TechLab deployment is authorized
by this document.

Process receipts now also record native `process_id` and `process_stopped`.
A termination request is followed by a bounded2s handle observation on the worker.
If still running, `CLI_TERMINATION_UNVERIFIED` identifies the PID and refuses
success. This does not claim an artist GUI was stopped or every possible
detached DCC subprocess is covered. The owned CLI timeout fixture is separate
from license, human approval, visual or complete production acceptance.
