# FINAL GOAL Brightness Normalization Test

Tested `User.ColorBrightnessNorm` while keeping `ColorMode=1.72`, `MineralGrainContrast=0.36`, and `GroundDepthWave=1.15`.

The sweep was affected by long-running SimCache calls and did not produce a stable full table. A final probe at the transient `0.3` state measured seam `14.043`, which did not beat the selected baseline. The parameter was restored and saved at the original `0.2` value.

Runtime contracts pass after restore.
