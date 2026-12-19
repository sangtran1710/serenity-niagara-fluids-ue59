# FINAL GOAL Pressure Iterations Test

Swept `User.Pressure Iterations` for FLIP/PIC projection quality.

- `10`: seam `15.032`, empty `45.410%`, holes `105`
- `14`: seam `14.025`, empty `44.177%`, holes `87`
- `15`: seam `14.693`, empty `43.945%`, holes `84`
- `16`: seam `15.547`, empty `43.823%`, holes `86`
- `17`: seam `14.472`, empty `43.713%`, holes `83`
- `18`: seam `15.863`, empty `43.469%`, holes `84`

Restored and saved `14` because it preserves the best seam result while materially improving holes over the low-iteration case. Runtime contracts pass.
