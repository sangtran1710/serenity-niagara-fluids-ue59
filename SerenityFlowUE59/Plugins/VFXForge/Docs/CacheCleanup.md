# Clean Cache

Click **Forge → Clean Cache** to permanently remove generated capture, preview and temporary cache in the current project. It starts immediately: no age filter, keep-last rule, selection panel or confirmation dialog.

The cleanup runs in the background. A notification reports deleted file count, bytes freed and skipped entries; details appear in Output Log. Repeated clicks are disabled while it is running. It does not create a second copy of deleted media or accumulate cleanup backup files.

## Removed cache

- `Saved/Forge/Effects/<Effect>/Captures`: generated image/video files and run JSON sidecars.
- Legacy `Saved/VFXForge/Reviews`, `Screenshots`, `NiagaraPreviewCaptures`, `NiagaraPreviewComparisons`, `MaterialProbes`, `PythonTemp`.

Only known generated media/metadata/temp file types inside these exact roots are eligible. Fresh cache is deleted as well as old cache. Empty cache subdirectories are removed.

## Kept data

Assets, project/plugin source, source art, bakes, deployment packages, backups, checkpoints and authored review reports remain. Review Lab's own workspace is not deleted. Unrecognized files or nested source/backup directories are skipped. Capture index identity/number records are retained and marked `cache_deleted`, so IDs are not reused when media disappears. Cleanup does not reset the existing capture-number capacity limit.

Cache currently used by a capture/import job is not cleaned until that job finishes. Existing allocation locks, file locks and unsafe/reparse paths are skipped and reported. New MCP tool calls are refused while the worker is deleting cache. Cached bridge capture handles expire after cleanup; recapture before another push. External links to deleted cache files will no longer resolve.

The function never follows junctions/symlinks or accepts an arbitrary deletion path from the menu. Traversal is bounded; cancellation, unsupported files, permissions and locks may produce a partial cleanup instead of a false success.

## Verification

Native tests under `VFXForge.CacheCleanup` use synthetic project fixtures, including an explicitly preseeded junction. Tests assert all-age deletion, index tombstones, repeat behavior, protected data, writer locks, path containment and menu registration. Do not execute the user-facing action on an artist project merely to verify deployment.
