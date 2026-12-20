# Mutation blocker

The runtime aspect sweep and native 3-quarter captures completed successfully. The next approved hypothesis was a full-contract centerline rewrite of `SP_P23_CurlVeilUpdate`. The actor was detached successfully.

A single `Niagara.set_niagara_scratch_pad_custom_hlsl` call with the exact module name, exact node name, approved analysis, and all 25 declared inputs caused the UE 5.9 editor connection to reset and produced a crash directory:

`SerenityFlowUE59/Saved/Crashes/UECC-Windows-6D0573D84C0557E92541E8A4F6475EB0_0000`

No success response was received and no asset save was requested. The master must be treated as mutation-unknown until re-inspected after restart. The same payload will not be retried.

Next route is a scratch clone or a native SimulationStage experiment with explicit rollback, then compile and visual capture.
