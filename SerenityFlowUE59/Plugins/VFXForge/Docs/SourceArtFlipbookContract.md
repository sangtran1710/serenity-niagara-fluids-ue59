# Source Art flipbook candidate · slice04

The UE5.8 lab accepts schema_version2 jobs with one kind=flipbook output through
existing manifest discovery, export jobs and explicit preview/approval import.
Creation UI still creates v1 texture starters. Existing v1 texture jobs retain
their behavior. Gate04 passed in lab: native static-sheet roundtrip,
45_Regression13/13 and fresh46_Runtime1/1. No TechLab deployment is implied.

Proposed v2 output (job/source identity remains in the existing manifest):

```json
{
  "kind": "flipbook",
  "format": "grayscale8",
  "width": 1040,
  "height": 1040,
  "srgb": false,
  "generate_mips": false,
  "compression": "grayscale",
  "creation_target": "/Game/Effects/T_SparkleAtlas",
  "graph": "Sparkle",
  "color_space": "linear",
  "channels": "R=mask",
  "layout": {
    "frame_count": 16,
    "columns": 4,
    "rows": 4,
    "order": "row_major_top_left",
    "padding_pixels": 2,
    "last_frame_black": false
  },
  "frame": {"width": 256, "height": 256, "bit_depth": 8},
  "timing": {
    "parameter": "Time",
    "start": 0,
    "end": 1,
    "sampling": "front_loaded",
    "power": 2
  }
}
```

For N sampled frames, sample i is `start+(end-start)*(i/(N-1))^power`,
including both endpoints. Linear requires power1; front_loaded requires1<p<=8.
An optional final black cell is synthetic, does not consume a time sample, and
requires at least two other sampled frames. It never changes the source graph.

The full grid must contain exactly frame_count cells (2..256). Per-cell padding
is outside the declared frame dimensions on all four edges. Atlas dimensions
are columns×(width+2padding) and rows×(height+2padding); each axis <=8192 and
decoded grayscale storage <=128MiB. Accepted source contracts are G8/G16 linear.
The native pack/sweep helper handles G8/G16. The runtime manifest adapter requires
an explicit G8 export: TC_Grayscale, sRGB off, no mips. G8 preserves exported
8-bit values rather than adding BC4 block loss; it quantizes the approved G16
source, which stays untouched. G16 runtime import is refused, not silently converted.

The source checker requires exactly one named graph and exactly one exposed
float1 parameter with the declared name. It performs no Designer operation.
Exposure proves the parameter exists, not that its semantics animate the art.
The approved PolishedStatic source exposes only Variant0..8. The user confirmed
the static3x3 contract. Set playback=random_static with parameter=Variant,
start0/end8, linear power1 and nine frames. These are nine shape variants,
not animation times; Niagara must select a cell at spawn and hold it.

Native evidence covers resolver/diagnostics-gated sweep, frame receipts/hashes,
packing, exclusive staging/publication and G8 same-object import/update with grid
metadata. Metadata is in ForgeSource.Flipbook on the texture package and is part
of import diffs, stale-plan fingerprint and rollback. No-mips is explicit:
per-cell mip generation remains unverified; minification can alias. Padding
requires consumer UV remapping to the inner frame rectangle. Merely setting
Niagara grid dimensions does not remove padded-cell gutters.

Acceptance evidence: Saved/Forge/Tools/Tests/Overnight04/48_Gate.json. Native
SpriteRenderer SubUV, stable spawn indices, fresh-editor persistence, v2 stale
metadata/real post-save rollback, time-sweep G16 pixel oracle and13 regression
tests passed. Import does not create or modify an artist's material/Niagara consumer.

No deployment is authorized by this document.


