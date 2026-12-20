# VFX Review workspace

Lab candidate, UE5.8.3. Open **Forge → VFX Review** (the existing Frame Review tab ID is retained for saved layouts).

The default **Review** section owns the existing CPU Frame Review controls. Switching sections keeps that widget and its held component alive; it does not restart, seek, capture or invoke checks. Closing the workspace ends Frame Review through its existing cleanup path. The bound component is the context while a review is active; otherwise exactly one selected level Niagara component supplies the context.

## Sections

- **Review:** Playback → Capture → Feedback, followed by existing captured images and annotations. **Reload** resets the bound effect to frame0 and pauses, from either paused or playing state. Next immediately steps one tick in the same bound session; Play explicitly starts playback. MCP `reload` and `restart` both reset paused. The FPS picker is removed: the panel uses 60Hz integration unless the system has an authored fixed tick delta (which remains authoritative); backend 30/60 FPS requests remain supported. Capture still saves/copies the image; notes retain existing autosave and captured-frame context. No removed seek/export/options controls are restored.
- **Inspect:** explicitly reads the selected system's authored module inputs using the registered read-only tool. Literals/ranges/curves stay distinct; unsupported selectors and unresolved sources are not invented as numbers. Multiple candidate writers are reported instead of picking an effective value. This summary does not resolve every static mode, show an evaluated motion trace, or certify runtime input activity. System defaults are inspected, not component user-parameter overrides.
- **Validate:** explicitly calls combined native compile/stack diagnostics. No automatic compile, save, issue dismissal or enforced mode. Art/performance acceptance stays separate. Loss/change of context clears previous results; refresh is explicit.

## Layout and scope

Three equal section buttons (Review, Inspect, Validate); Reference is removed from this workspace. Two equal Bind/End buttons replace the former three-column Bind/FPS/End row. The remaining layout uses rounded cards with the current Editor theme, native selection/primary actions, shared32px controls and a38px Capture action. Playback icons and section headers establish hierarchy without extra instructions. Section-tab icons appear from480px width; compact panels retain the text labels. Annotation tools and edit actions use two equal-width rows to fit the compact window. Existing paint, normalized image coordinates, original image hashes and export formats remain intact.

No changes to ReviewLab, HTTP publication, FX assets, renderer behavior, exposure or the motion/capture backend. This UI does not solve sparse image/CPU-buffer correspondence or add physical-light calibration.

## Verification

Use the isolated lab marker and `-ForgeFrameReviewTests` with `VFXForge.FrameReview.NativeLifecycleAndCapture`. It captures all three sections at360/640px, verifies Reload holds frame0 and Next advances exactly once without rebind, verifies section switches add no simulation ticks, reads real native diagnostics, and clears stale context on selection loss. Existing lifecycle, clipboard payloads, note persistence, annotation drag/DPI and compact annotation screenshots run in the same fixture.

`VFXForge.Workspace.AuthoredValuesAndUnknowns` covers missing data versus authored zero, ranges and unresolved/group-dependent values. Screenshots must be opened and inspected; a successful render call alone is not visual QA.

## Toolbar presentation

Forge retains its compact native toolbar combo and connection-status dot. Dropdown rows share a 20px leading column with 16px aspect-preserving icons, a 28px minimum height, and one aligned label column. VFX Review uses a play icon so it is distinct from Open Review Lab. Actions, connection toggle, keyboard ownership and enabled-state handling remain native.


Palette update (2026-10-22): lowered Slate linear fill/border values for the charcoal cards, regular/disabled buttons and root panel. Teal remains the active/Capture accent. Native pixel samples verify the card changed from sRGB47/54/59 to24/30/35 and normal button66/74/82 to36/43/52. The change affects presentation only; playback and exposure are unchanged.

Native theme update: Review now uses FStyleColors and FAppStyle Button/PrimaryButton. Root uses Brushes.Panel; cards use Panel/Input, selected tabs use Select/Primary, and icons use Foreground. The earlier fixed charcoal/teal palette is superseded. Layout and playback are unchanged.

Toolbar simplification: Open Review Lab is removed from both the Forge dropdown and Tools menu. VFX Review remains accessible. Existing Review Lab data, backend services and configuration are preserved. The launcher service test calls the service directly rather than a removed menu action.

Compact toolbar rows use a22px content minimum (plus native menu padding),14px icons and an18px leading column. Restart now preserves Unreal's native splash by omitting -nosplash from its fresh launch arguments. A request notification explains native save prompts and variable startup time; a cancelled/blocked close reports that the editor remains open. Native Save/Don't Save/Cancel and cancellation cleanup remain unchanged. No ETA or synthetic percentage is claimed.
