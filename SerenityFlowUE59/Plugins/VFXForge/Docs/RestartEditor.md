# Restart Editor

Choose **Forge → Restart Editor...** (also available in Tools → Forge). Forge uses Unreal's native restart/close workflow, rather than launching a duplicate process or killing the editor.

When the project has dirty packages, Unreal shows the actual asset/map package list with its usual checkboxes and actions:

- **Save Selected**: save the checked packages, then continue restarting. Leave all packages selected to save all changes. Source-control checkout, Save As and write failures use Unreal's existing workflow; cancellation/failure can stop the restart.
- **Don't Save**: discard unsaved changes for this restart, without writing those packages.
- **Cancel** (or closing the save dialog): stay in the current editor.

If nothing needs saving, the restart proceeds without an extra save confirmation. Unreal may still block close for active imports/lighting, editor tabs or plugin vetoes. Forge never clears dirty flags to force a close and never suppresses the native dialogs.

The current project reopens using Unreal's restart mechanism. A currently saved map is passed as the startup map. An untitled/new map has no saved startup path: saving it via Save As retains the new map on disk, while the restarted editor follows normal startup-map behavior. Don't Save loses the untitled map. Asset tabs/layout restoration follows Unreal's own settings.

The action is unavailable during PIE, cleanup, Forge capture/review jobs and open modal dialogs. Finish those operations first. The console command `VFXForge.RestartEditor` uses the same interactive workflow; it is not an MCP restart endpoint. Unattended/script execution is refused to prevent Unreal's unattended close path from silently skipping the save choices. A fresh launch line prevents replaying previous ExecCmds/Python/automation runs; custom one-off launch switches are not carried over.

This feature does not delete cache, autosave on a timer, force-close an editor, or edit content before the user's native save choice.
