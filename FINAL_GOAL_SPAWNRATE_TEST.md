# E2 Spawn Rate Test

## Hypothesis
Current SimCache had only about 1.09M E2 particles and 1.55M total live particles. Increasing E2 SpawnRate from `498,000/s` to `560,000/s` could improve volume coverage and reduce cavitation without changing physical forces.

## Measurements

- `560,000/s`: seam P90 `13.883`, empty occupancy `44.141%`, holes `92`, flow `77.708 px/s`, coverage `11.942%`
- Restored `498,000/s`: runtime contracts pass with `1,605,932` matched surviving particles and pure-black max RGB `0`

The higher spawn rate increased cavitation and did not materially improve seam or coverage. It was reverted and the original rate remains selected.
