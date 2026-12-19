# FINAL GOAL - Serenity UE5.9 Stage 1 to Commercial Release

## Mục tiêu duy nhất

Hoàn tất Serenity Organic Granular Fluid Continuum trong Unreal Engine 5.9 ở trạng thái có thể nghiệm thu và đóng gói thương mại Gumroad.

## Điều kiện hoàn tất

Goal chỉ được đánh dấu hoàn tất khi toàn bộ các mục dưới đây có evidence trong repository.

### Stage 1

- Optical flow `8.5-16.5 px / 0.25 s`
- Black side-view void `<= 3.5%`
- E1 sprite ratio `<= 1.25`
- `bedCover <= 1.16`
- Seam DeltaE2000 đạt ngưỡng Stage 1
- `G_C2 <= 3.5%`
- `Gap <= 1.15%`
- Geometric warp Jacobian folding `0.00%`
- Color warp Jacobian folding `0.00%`
- Fade duration `1.75-2.35 s`
- 1080p proof visible, resident, edge-clean
- Physics lint `0 errors / 0 warnings`

### Cold 1:1 Art QC

- Kiểm tra frame strip và crop pixel gốc
- Đánh giá silhouette, grain scale, color seam, crest dissolve, side volume và black void
- Không trục nào được `2/4` hoặc thấp hơn

### Stage 2

- Hai benchmark Standalone 1920x1080, mỗi benchmark 60 giây
- Mean FPS `>= 60`
- Zero frame time `> 50 ms`
- LiveSwap reset count `0`
- Pure-black output `max_rgb == 0`
- Xuất bốn video 1080p60 sạch
- Xuất video comparison không banner, không title, divider trung tính 2 px
- Tạo commercial copies dưới `/Game/VFX/SerenityFlow/`
- Xuất 7 HLSL, parameter manifest, CSV, MP4 và release checklist

## Quy trình bắt buộc

`Stage 1 -> Cold 1:1 Art QC -> Stage 2 -> Commercial Packaging`

Không được bỏ qua gate trước. Mỗi iteration phải ghi hypothesis, thay đổi, compile/lint, metrics, visual evidence và quyết định keep/revert.

## Trạng thái hiện tại

P25N compile và runtime contracts đang pass. Stage 1 vẫn chưa pass vì seam, cavitation và framing. Goal vẫn mở cho đến khi toàn bộ điều kiện hoàn tất.
