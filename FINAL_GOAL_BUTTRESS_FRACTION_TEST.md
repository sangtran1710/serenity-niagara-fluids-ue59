# E2 Under-Buttress Fraction Test

## Approved hypothesis
`H1_STRUCTURAL_BUTTRESS` from visual analysis `analysis-E2879B99407B1C8A218A4DA030C5375F`.

## Change tested
Raised the E2 under-buttress spawn fraction from the current 50% wedge threshold to 58%, keeping the mantle, root-sync and divergence-free fields unchanged.

## Measurements

- Buttress 58%: seam P90 `14.039`, empty occupancy `44.507%`, holes `88`
- Restored 50%: seam P90 `14.199`, empty occupancy `44.141%`, holes `85`

The 58% candidate increased empty occupancy and cavitation holes, so it was reverted. The 50% wedge remains selected. Compile stayed healthy and physics lint remained `0 errors / 0 warnings`.

Stage 1 remains open.
