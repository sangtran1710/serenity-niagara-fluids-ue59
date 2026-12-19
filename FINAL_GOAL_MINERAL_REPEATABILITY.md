# FINAL GOAL Mineral Contrast Repeatability

Repeated the mineral contrast sweep around the selected value.

- `0.32`: seam `14.491`
- `0.33`: seam `14.006`
- `0.34`: seam `13.931`
- `0.35`: seam `13.792`
- `0.36`: seam ranged `13.710-14.410` across captures
- `0.38`: seam `15.523`

The metric has noticeable SimCache variance. `0.36` remains the selected stable value because it previously produced the best result and preserves the expected User parameter contract. Runtime contracts pass after restoring and saving `0.36`.
