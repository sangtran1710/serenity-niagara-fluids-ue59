# Đánh Giá Độc Lập `V18` (`316bb37`) & Định Hướng Thử Nghiệm Quyết Định Tiếp Theo

- **Commit được kiểm định (`Reviewed SHA`):** `316bb37d647482aed5ad334b19adce0bf20f42dc` (đối chiếu trực tiếp với `V17` tại `c6305c2` và `V16` tại `7ad2648` trên nhánh `ue59-handoff`).
- **Phạm vi kiểm định:** Tuân thủ tuyệt đối `Deliverables/V18/ANTI_REVIEW_PROMPT.md`, `00_REFERENCE_MAP_READ_FIRST.md` và Mục 2–5 của `06_ANTI_REVIEW_OF_V16_AND_NEXT_DIRECTION.md`. Chỉ sử dụng các **positive references** đã khóa (`References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4`, `Instagram_DUrV0NWksl9_Cover.jpg`, `03_Insta_Ref_12Step_Board.jpg`, `Ref_Annotated_Deneme.jpg`, `03_Deneme_Extra_452AM.png`, `01_Deneme_Dec09_244AM.png`, `01_Deneme_Dec17.png`, các ô `AI SAMPLE` của `Deneme.png` / `Deneme_13.png`, và nửa trái `Deneme.mp4`).
- **Tính toàn vẹn kho mã:** Không một Niagara asset, map, script hay deliverable hiện có nào bị chỉnh sửa; chưa khởi tạo `V19`.

---

## 1. Kết Luận Tổng Thể & Bảng Điểm Từng Tiêu Chí Nghiệm Thu (Gates 1–5)

### Kết Luận Nghệ Thuật Tổng Thể (`Overall Art Verdict`): **`FAIL` (`ART FAIL` — Không duyệt làm bản phát hành thương mại)**

`V17 -> V18` là một **bước tiến thực sự về mặt nền tảng kỹ thuật** so với mô hình thảm cao su biến dạng `z = f(x,y)` của `V16`: hệ thống đã có lớp nền cát bền vững không nhấp nháy sinh tử, hạt sóng tích phân quỹ đạo 3D thực sự tạo được độ nhô cao `~75–105 cm` phủ bên trên mặt nền nguyên vẹn, màu sắc trôi theo hạt (Lagrangian UV) không còn dính tường, và lỗi sập đen vùng tối của `V16` đã được xóa bỏ hoàn toàn.

**Tuy nhiên, xét nghiêm ngặt về mặt thị giác khi đặt cạnh `TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4`, `V18` vẫn `FAIL` rõ rệt:**
- Thay vì nhìn như **một dải lụa cát mỏng, mềm mại, uốn chữ S tự nhiên trên nền cát thoáng đãng và tơi nhẹ ở đầu ngọn**, `V18` hiện trông giống **6 ống bột nặn / nếp ruột dày đâm xuyên qua nhau chật kín khung hình**, với một **chiếc "sừng tê giác / vây cá mập" nhọn cứng vươn thẳng đứng ở bên phải** và các **vệt sọc đỏ tươi bão hòa quá gắt như vằn ngựa vằn**.

### Bảng Phán Quyết Độc Lập Từng Gate (Theo 5 Gate của Báo Cáo 06)

| Gate | Tiêu chí nghiệm thu | Kết luận | Tóm tắt căn cứ quyết định |
| --- | --- | --- | --- |
| **Gate 1** | Khối sóng 3D nhô cao & cuộn phủ (`overhang`) bên trên mặt nền cát nguyên vẹn (`Side View` & `SimCache`) | **`PARTIAL`** | Đạt về số học độ cao (`75.25–104.87 cm` trên nền) và có cả hạt đang bốc lên lẫn cuộn về bên trên mặt nền liên tục; nhưng hình khối 3D bị biến dạng thành một cột sừng nhọn đối xứng tâm (`jet`) cộng các ống tròn dày cắt xuyên nhau, chưa ra tấm màn cát mỏng cuộn lật tự nhiên. |
| **Gate 2** | Đầu ngọn sóng vuốt mảnh hướng về camera (`+Z`) & phân cấp kích thước bất đối xứng + khoảng thở nền tĩnh | **`FAIL`** | Ngọn chính (`region 1`) nhìn như vây/sừng đặc cứng chứ không phải mép dải cát kéo giãn; các cụm `region 2..6` tù đầu hoặc cụt mép đột ngột; 6 vùng ống nhồi kín khung `3:4` làm mất hoàn toàn khoảng không gian nền cát êm (`25–35%` diện tích) của `TARGET_01`. |
| **Gate 3** | Mật độ hạt đồng nhất, 0 lỗ rỗng (`cavitation`), 0 đám hạt lấm tấm tách rời (`speckle`) & 0 tự đâm xuyên | **`FAIL`** | Xuất hiện hốc rỗng xốp như bọt biển ở vùng giao cắt trên-giữa (`grey_front.png` `x=[335..410], y=[240..365]`), đám bụi hạt lấm tấm rời rạc ở sườn mờ trên-phải (`x=[420..530], y=[180..350]`), và hiện tượng 6 trường vận tốc riêng biệt đâm xuyên qua nhau gây tranh chấp chiều sâu (`Z-fighting`). |
| **Gate 4** | 0 sập đen vùng bóng đổ ở bản màu, 4 viền ngoài đen tuyệt đối `(0,0,0)` & hòa sắc khoáng tự nhiên | **`PARTIAL`** | Phần kỹ thuật ánh sáng/viền **PASS** xuất sắc (`edge_max = 0` trên cả 360 frame, `worst_zero = 2 / 472,000` px, `lowest_p05 = 22/255` — hết sạch mảng đen chết của `V16`); nhưng phần thẩm mỹ màu **FAIL** do xoắn UV kép quá dày + nhân ép kênh Đỏ `1.40x` tạo vằn đỏ neon chói và rối. |
| **Gate 5** | Độ mượt thời gian (`60 FPS`), vận chuyển màu Lagrangian & hiệu ứng tan mờ đầu ngọn `3.2s` thuyết phục | **`PARTIAL`** | Vùng nền thật sự tĩnh đạt `d1/d10 = 0.2165 < 0.25`, màu bám chặt theo hạt không trượt tường; nhưng sai số dư sau bù quang lưu (`flow_warped_gray_d1`) tăng **+65.5%** so với `V17` (`1.198 -> 1.982`, vùng sóng nhanh lên tới `2.867`) gây nhiễu lấm tấm (`grain speckle`), và quá trình mờ hạt chưa tạo được cảm giác tơi mảnh dần từ chóp ngọn vào trong. |

---

## 2. Phân Nhóm Minh Bạch: Số Liệu Đã Xác Minh · Đánh Giá Thị Giác · Giả Thuyết Chưa Kiểm Chứng

### A. Các Phát Hiện Đã Xác Minh Bằng Số Liệu Đo Đạc & Kiểm Toán Mã Nguồn (`Measured & Code-Verified Facts`)

1. **Tính toàn vẹn khung hình & biên đen `3:4` (Độc lập giải mã 360 frame `V18_3x4_60fps.mp4`, `810 × 1080 @ 60.00 FPS`):**
   - `360/360` frame độc nhất; giá trị lớn nhất trên cả 4 đường biên ngoài cùng của toàn bộ 360 frame là **`edge_max = 0`** (khớp chính xác `video_metrics.json`).
2. **Kiểm định độc lập vùng tối & phân vị màu trong ROI trung tâm `x=[110,700), y=[140,940)` (`472,000` pixel):**
   - Ảnh tĩnh `grey_front.png`: `zero (maxRGB == 0) = 0` px, `p05 = 53.0 / 255`.
   - Ảnh tĩnh `color_front.png`: `zero = 0` px, `dark (maxRGB <= 5) = 11` px (`0.0023%`), phân vị `[p01, p05, p25, p50, p75, p95] = [19.0, 25.0, 99.0, 153.0, 177.0, 208.0]`.
   - Xuyên suốt 360 frame video giải mã của `V18`: `worst_zero = 2` px (`0.0004%`, giảm từ `6,157` px của `V16`), `worst_dark_le5 = 78` px (tăng nhẹ so với `16` px của `V17`), `lowest_p05 = 22.0 / 255` (`V17` là `24.0`).
3. **Giải mã nghịch lý chỉ số thời gian `d1/d10` và bù trừ quang lưu (`Optical-Flow-Compensated Residual`):**
   - **Cửa sổ góc dưới-trái lịch sử `x=[132,232), y=[795,895)` KHÔNG còn là nền tĩnh ở `V18`:** Đo trực tiếp vận tốc quang lưu Farneback cho thấy tốc độ trung vị tại cửa sổ này ở `V17` chỉ là **`1.34 px/s`** (`d1 = 0.3997`, `d10 = 2.2584`, `d1/d10 = 0.1770`), nhưng sang `V18` đã vọt lên **`20.62 px/s` (nhanh gấp `15.4 lần`)** do luồng cuộn cam-xanh của `region 3` và xoáy nền `c = (-0.415, -0.49)` quét thẳng qua đó (`d1 = 4.2292`, `d10 = 10.4613`, `d1/d10 = 0.4043`). Do đó không thể dùng cửa sổ cố định này làm thước đo nhiễu nền tĩnh cho `V18`.
   - **Đo riêng trên các ô nền tĩnh thực sự vs các ô sóng chuyển động nhanh (chia ROI thành lưới `8 × 6 = 48` ô `98 × 100` px):**

     | Vùng đo độc lập (trên 360 frame giải mã) | `V17` | `V18` | Nhận xét định lượng |
     | --- | --- | --- | --- |
     | **Toàn bộ ROI** (`d1` / `d10` / `ratio` RGB) | `2.9761` / `8.0024` / **`0.3719`** | `4.3277` / `12.1581` / **`0.3560`** | `ratio` giảm nhẹ chỉ vì `d10` (chuyển động lớn) tăng mạnh `+51.9%`, còn biến thiên 1-frame `d1` thực tế tăng `+45.4%`. |
     | **Toàn bộ ROI — Sai số dư sau bù quang lưu (`flow_warped_gray_d1`)** | **`1.1981`** | **`1.9823`** | **Tệ hơn `+65.5%`** (khớp với `flow.json`: `1.191 -> 1.9825`). |
     | **6 ô nền tĩnh nhất (`True Calm Bed Tiles`)** | Tốc độ `1.60 px/s`, `ratio =` **`0.1866`**, `warped_d1 =` **`0.4360`** | Tốc độ `3.05 px/s`, `ratio =` **`0.2165`**, `warped_d1 =` **`0.6909`** | Nền bền vững `525,696` hạt **vẫn đạt `< 0.25`**, chứng minh không bị tái phát lỗi sinh tử hạt nền của `V16`. |
     | **8 ô sóng chạy nhanh nhất (`Fastest Moving Plume Tiles`)** | Tốc độ `79.42 px/s`, `warped_d1 =` **`1.9483`** | Tốc độ `106.24 px/s`, `warped_d1 =` **`2.8674`** | Nguồn gây nhiễu thời gian tăng vọt ở `V18` nằm tập trung **ngay trên thân các nếp sóng chuyển động và vùng mờ biên** (`+47.2%` residual). |

   - *Giới hạn của phép đo bù quang lưu:* Quang lưu 2D dày đặc giả định bảo toàn độ sáng của một bề mặt đơn trị; tại các mép nơi hai lớp sóng ở độ cao `Z` khác nhau trượt chồng lên nhau hoặc nơi `DitherTemporalAA` xuyên thấu qua hai lớp có vận tốc ngược nhau (`TARGET_01` có `warped_gray_d1 = 5.14` do tốc độ sóng rất nhanh và nhiều tầng hạt đan xen), phần dư `warped_d1` phản ánh tổng hợp cả chuyển động đa lớp lẫn nhiễu lấm tấm (`speckle`). Vì vậy phải kết hợp soi frame kế cận `1:1` ở Mục 2.B.
4. **Kiểm toán toán học mã nguồn HLSL (`volume.hlsl`, `spawn.hlsl`, `update.hlsl`, `pigment.hlsl`):**
   - **6 trường vận tốc tách rời gây tự đâm xuyên (`Self-Intersection`):** Trong `spawn.hlsl` (dòng 23) và `update.hlsl` (dòng 1, 26), mỗi hạt sóng mang nhãn cứng `region in {1..6}` và tích phân theo một trường vận tốc riêng `F18.field(p, region, ...)`. Hai hạt ở **cùng một tọa độ không gian 3D `(x, y, z)` tại cùng thời điểm `t`** nhưng thuộc hai `region` khác nhau sẽ nhận hai vector vận tốc khác hẳn nhau -> các khối sóng bắt buộc đâm xuyên qua nhau trong không gian 3D thay vì tương tác như một môi trường liên tục duy nhất.
   - **Hàm `jet()` (`volume.hlsl` dòng 143–160) là phễu ép hướng tâm 0 chiều, chỉ bật cho `region == 1`:** Với mọi hạt `region 1` có `p.z > 0.305`, `jet` nén đẳng hướng cả `x` lẫn `y` về **một điểm tâm duy nhất `core = (0.09, 0.09 + 0.13*sin(0.68*t))`** theo hệ số `stretch = rsqrt(1 + 15.3*h^2)` đồng thời bắn `p.z += 5.1*h^3`. Phép biến đổi bảo toàn tích phân thể tích vi phân ($\det J_{\text{jet}} = (\text{stretch})^2 \cdot (1 + 3 k h^2) = 1$), nhưng về hình học nó biến mọi mảng cát rộng thành **một chiếc sừng tròn nhọn đâm thẳng đứng lên trời**, trong khi `region 2..6` (`if (r != 1) return p;`) không hề có lực kéo ngọn `+Z` nào.
   - **Tính không nén được (`Divergence / Density`) KHÔNG được bảo toàn qua toàn chuỗi biến đổi:** Dù từng phép `twist` 2D có $\det J_{xy} = 1$ và `jet` có $\det J_{3D} = 1$, nhưng trong `update.hlsl` dòng 20–38:
     1. `flowMap(p, z, t)` có góc xoắn phụ thuộc mạnh vào `z` (`high = smoothstep(0, 0.54, z)`, `mid = smoothstep(0, 0.285, z)`), khi hợp thành với `lip` và vận tốc dọc `v.z != 0` sẽ sinh ra các số hạng cắt chéo $\partial \text{flowMap}/\partial z$ không triệt tiêu;
     2. Dòng 33–34 co giãn trực tiếp tọa độ tương đối theo bán kính ridge mới (`lerp(prev.y, curr.y, 0.74)` và `lerp(prev.z, curr.z, 0.64)`), có $\det J \neq 1$;
     3. Dòng 39 kẹp cứng sàn `p.z = max(-Grain/unit, p.z)` không có áp suất đẩy ngang, khiến `~5,300+` hạt đang rơi xuống (`v.z < -2 cm/s`) dồn chồng vào lớp nền;
     4. Nguồn phát `spawn.hlsl` bơm cố định `145,000 hạt/giây` vào 6 khe hẹp rộng chỉ `4.35 * Grain = 5.39 cm` mà không rút hạt từ nền, nên nơi hai sườn sóng tách xa nhau mật độ mặt sẽ rách thành lỗ xốp, còn nơi hai `region` chồng lên nhau mật độ tăng gấp đôi.
   - **Nguyên nhân toán học của màu Đỏ neon chói và vằn dày (`spawn.hlsl` dòng 42–51 & `pigment.hlsl` dòng 9–10):** `spawn.hlsl` xoắn trước tọa độ `label` qua 5 xoáy mạnh (`|strength| = 2.24..3.23`) cộng nhiễu tần số rất cao (`sin(19*y + 7*x)`, `sin(31*x)`) trước khi tra vào texture `V17` (vốn đã có sẵn vân loang), rồi `flowMap` lại xoắn tiếp 5 xoáy nữa. Sau đó `pigment.hlsl` dòng 9–10 tính `seam = smoothstep(0.01, 0.15, raw18.r - raw18.g)` và nhân `float3(1.40, 0.54, 0.65)` — đẩy mọi sắc cam đất/hồng phấn dịu của bảng màu thành dải đỏ rực bão hòa cứng.
   - **Motion Vectors & Bounds:** `MotionVectorSetting = Precise` cùng `OutPrevPos = PosIn` và `OutVel = (next18 - oldPos)/Dt` đã được nối đúng trên `SpriteRenderer`; hộp `FixedBounds` `[-320, 320] × [-320, 320] × [-80, 320]` bao trọn thể tích `120 × 160 × ~110 cm` không gây cắt cụt frustum.

---

### B. Các Nhận Định Đánh Giá Thị Giác Trực Quan (`Direct Visual Judgments` — Đối Chiếu Ở Độ Phân Giải Gốc `1:1`)

Đã kiểm tra trực tiếp ở các mốc frame `0, 60, 119, 180, 239, 300, 359` và các chuỗi frame liền kề `118–125`, `178–185`, `238–245` giữa `TARGET_01`, `V17` và `V18`:

1. **Những cải thiện thị giác thực tế của `V18` so với `V17`:**
   - Ở `V17` (`V17/color_front.png`, frame `0..180`), toàn bộ trung tâm bị chiếm bởi một khối bọt màu xanh nhạt to, phẳng và tù đầu như chiếc gối phồng (`x=[170..530], y=[310..590]`). Sang `V18`, khối tù đơn điệu đó đã được bẻ thành dải chữ S ngang qua tâm (`x=[210..660], y=[310..560]`) nối sang nhánh cuộn hồi ở góc dưới-phải (`x=[420..670], y=[580..880]`).
   - Vùng bóng đổ sâu dưới gầm các lọn sóng dưới-phải (`Tip_Shadow_1to1.png` hàng 2–3, `x=[382..682], y=[630..890]`) giữ được chi tiết hạt xanh đậm rõ ràng, không hề bị bệt đen như `V16`.
2. **Những thoái lui & lỗi hình thái nghiêm trọng so với `TARGET_01` (kèm frame & tọa độ chính xác):**
   - **Ngọn sóng biến thành "sừng/vây đặc" thay vì mép lụa cát kéo giãn:**
     - Nhìn `color_side.png` / `grey_side.png` (`x=[200..310], y=[355..495]`) và `color_front.png` (`f0` tại `x=[565..685], y=[285..615]`; `f180..f359` tại `x=[560..690], y=[250..560]`): ngọn `region 1` dựng đứng và nhọn hoắt như một chiếc sừng đặc hoặc vây cá mập cứng. Trong `TARGET_01` (`f60, f300, f540, f780`), không bao giờ có chiếc cọc tròn nào đâm thẳng lên như vậy — các đầu ngọn của `TARGET_01` là **mép/góc của một tấm màn cát mỏng** uốn lượn chữ S vươn về phía người xem, bản mỏng dẹt và tơi dần thành đám hạt thưa mềm ở rìa ngoài (`01_Deneme_Dec17.png`).
   - **Hốc rỗng xốp (`porous cavitation`) & các vết cắt mép đột ngột (`sudden span cuts`):**
     - Tại `grey_front.png` (`f0`, `x=[335..415], y=[240..370]`): ngay khe giữa thùy trên-trái và thùy trên-phải lộ ra một vùng hạt rách xốp lỗ chỗ đen sẫm (thiếu hạt cục bộ khi sườn ống bị kéo giãn mạnh bởi `lip`), khác hẳn bề mặt mịn khít của nền xung quanh.
     - Tại chuỗi frame kế cận `f118..f125` góc trên-phải (`x=[440..610], y=[185..345]` và hàng 1 của `Tip_Shadow_1to1.png` `f60 -> f240`): đầu dải xanh dương-trắng kết thúc bằng một **mép cuộn cụt lủn hình móng tay** (do biên cứng `span(r)`), trong khi sườn trái của nó (`x=[400..475], y=[180..330]`) lại bung ra đám **hạt xanh lá lấm tấm rời rạc như bụi phấn (`isolated speckle haze`)**.
   - **Mật độ nếp gấp quá chật, lặp mô-típ ruột cuộn & vằn đỏ chói (`f119..f359`):**
     - Từ `f119` đến `f359` tại vùng tâm và dưới (`x=[230..650], y=[360..870]`), các ống `region 2, 3, 4, 5, 6` đùn chồng lên nhau thành từng múi song song dày đặc, phủ đầy các đường viền đỏ tươi sắc lẹm lặp đi lặp lại. So với `TARGET_01` (nơi các mảng màu xanh ngọc, vàng cốm, trắng kem, cam san hô chuyển sắc êm như màu nước trên giấy nhám và luôn chừa những thung lũng cát phẳng yên tĩnh), `V18` bị quá tải thị giác, rối mắt và nặng chất "procedural shader".
   - **Nhiễu hạt lấp lánh (`grain speckle`) và nhòe đuôi nhẹ (`TAA ghosting / layer conflict`) khi xem liên tiếp `f118->121` và `f238->241`:**
     - Trên các thùy đang mờ (`alpha in (0.15, 0.85)`) đè lên lớp nền có màu tương phản bên dưới (ví dụ lớp bụi xanh lá mờ đè lên nền xanh dương-trắng ở `x=[405..475], y=[185..340]` tại `f118..121`), từng frame kế cận xuất hiện nhiễu lấm tấm nhảy hạt do `DitherTemporalAA` đục lỗ ngẫu nhiên làm lộ lớp nền chuyển động khác hướng bên dưới, khiến bộ khử răng cưa TAA không thể hội tụ mượt.

---

### C. Các Giả Thuyết Kỹ Thuật Chưa Được Kiểm Chứng (`Unverified Hypotheses`)

1. **Hiệu năng thời gian thực `>= 60 FPS` ở `1080p` / `3:4` Standalone:** Toàn bộ dữ liệu hiện tại được chụp offline qua `SceneCapture2D` từng bước (`advance_simulation(1, 1/60)`). Dù `1.42M` hạt với phép toán giải tích không nhánh trên RTX 3090 có chi phí tính toán lý thuyết thấp, hiệu năng thực tế trong tiến trình `-game` Standalone `1920×1080` (`Mean FPS >= 60`, `0` hitch `> 50 ms`, đặc biệt chi phí overdraw của `450k` hạt `BLEND_Masked` đang chạy `DitherTemporalAA` và đổ bóng) **hoàn toàn chưa được đo**.
2. **Các hợp đồng Runtime bắt buộc (`Runtime Contracts`):** Khả năng thay nóng `User.ColorTexture` (`LiveSwap`) với `0` lần reset mô phỏng, phản hồi với texture đen tuyệt đối `(0,0,0)` cho ra `max_rgb == 0.0`, và việc co giãn mượt về khung vuông `1:1` (`BoxHalfExtentX = BoxHalfExtentY = 120`) trên cùng asset chưa được kiểm chứng trên `V18`.
3. **Giả thuyết khử nhiễu `DitherTemporalAA` trên lớp sóng chồng:** Việc thay mờ dither ngẫu nhiên toàn phần trong suốt `3.2s` bằng kết hợp giữ hạt đặc lâu hơn ở thân sóng và chỉ mở dither mượt + thu nhẹ kích thước vi mô ở `15%` cuối đời tại đúng chóp ngọn (hoặc dùng `Grid3D` nướng bóng hốc mềm để giảm tần số răng cưa vi mô) sẽ kéo `warped_gray_d1` của vùng sóng nhanh xuống mức mịn tự nhiên — đây là giả thuyết cần kiểm chứng bằng thực nghiệm ở bước tới.

---

## 3. Một Thử Nghiệm Quyết Định Duy Nhất Tiếp Theo (Không Tinh Chỉnh Lẻ Tẻ Hằng Số Scalar)

**Tuyệt đối không tiếp tục tinh chỉnh các hệ số `rx, rz, w, k, shear` của 6 ống `region 1..6` hay hệ số màu trong `V18`.** Kiến trúc "6 trường vận tốc riêng biệt + phễu điểm 0D `jet`" chính là nguyên nhân gốc rễ sinh ra sừng nhọn cứng, các ống đâm xuyên nhau và bố cục nhồi nhét.

### Thử Nghiệm Quyết Định Đề Xuất: **Hợp Nhất Thành MỘT Trường Vận Tốc 3D Không Phân Kỳ Duy Nhất $\mathbf{u}(\mathbf{x}, t)$ + Kéo Giãn Dạng Mép Dải Lụa (`1D Curved Crest Ribbon Pull`) Trên Không Gian Nền Thoáng `35%`**

Thực hiện đúng **1 bước chuyển kiến trúc cốt lõi** trong prototype thử nghiệm tiếp theo để chứng minh hoặc bác bỏ dứt điểm trong một vòng ngắn:

1. **Xóa bỏ hoàn toàn biến `region` trong phương trình vận tốc `Update` (`1` trường 3D chung cho mọi hạt sóng):**
   - Mọi hạt cát được nhấc lên khỏi nền phải chuyển động trong **cùng một trường vận tốc 3D liên tục và không phân kỳ duy nhất** $\mathbf{u}(\mathbf{x}, t) = \nabla \times \boldsymbol{\Psi}(\mathbf{x}, t)$ (tổng của 2–3 tầng thế vector 3D quy mô lớn – vừa – nhỏ có biến thiên trơn theo không gian và thời gian).
   - **Hệ quả toán học quyết định:** Vì phương trình vi phân $\dot{\mathbf{x}} = \mathbf{u}(\mathbf{x}, t)$ là trường đơn trị theo không gian, các quỹ đạo hạt **không bao giờ tự cắt hay đâm xuyên qua nhau** (triệt tiêu 100% lỗi `Z-fighting` giữa các thùy chồng lấn và vết rách giao tuyến), đồng thời xoáy lớn chữ S và các xoáy con thứ cấp tự động cuộn nối liền thành **một tấm màn cát thống nhất**.
2. **Thay phễu điểm 0D `jet(core)` bằng lực nâng chọn lọc hướng camera (`+Z Cone-Gated Curl Lift`) dọc theo đường sống sóng cong 1D & giữ `30–35%` nền cát tĩnh thoáng đãng:**
   - Thay vì bơm hạt từ 6 khe thẳng rải khắp mặt bàn, chỉ khởi phát hạt sóng từ **2–3 vùng nguồn bất đối xứng có biên độ êm** (chừa hẳn `30–35%` diện tích khung `3:4` làm vùng nền cát phẳng lặng như góc trên-phải của `TARGET_01`).
   - Không bao giờ nén đẳng hướng `(x, y)` về một điểm `core` (gây sừng nhọn). Để tạo **đầu ngọn sóng mỏng vươn về camera (`+Z`)**: khuếch đại thành phần vận tốc `+Z` chỉ tại những vùng mà trường `curl Psi` tự nhiên hướng lên phía camera (`dot(normalize(u_curl), +Z) > cos_cone`) kết hợp lực hội tụ ngang *chỉ vuông góc với mặt tấm màn cát* (làm mỏng chiều dày tấm màn thành lưỡi lụa dẹt và vuốt nhọn dần theo góc chéo của dải chữ S khi hạt già tuổi, giống hệt cái chóp lụa cát trong `Deneme.png` / `Deneme_13.png` `AI SAMPLE` và `TARGET_01` `f300, f540`).
3. **Trả lại bảng màu khoáng loang tự nhiên & gắn quá trình tan mờ với khoảng cách vươn ngọn:**
   - Bỏ hẳn phép nhân ép đỏ `float3(1.40, 0.54, 0.65)` trong `pigment.hlsl` và giảm mạnh độ xoắn UV tần số cao trước khi đọc `User.ColorTexture` để khôi phục các mảng màu loang rộng, êm dịu (xanh ngọc, trắng ngà, vàng cốm, điểm xuyết chỉ đỏ mảnh tự nhiên của texture `V17`, vẫn giữ `gate` bảo vệ màu đen tuyệt đối và bù sáng vùng tối `gain` đã làm rất tốt ở Gate 4).
   - Điều biến tốc độ lão hóa hạt theo độ cao/độ vươn xa khỏi mặt nền để **chỉ những chóp và rìa màn cát vươn cao mới tan mờ mượt vào không gian**, trong khi chân sóng sát nền vẫn đặc khít không bị lấm tấm bụi mờ.

---

### Tiêu Chí Bác Bỏ Rõ Ràng (`Explicit Rejection Criteria` Cho Vòng Thử Nghiệm Tới)

Bác bỏ ngay prototype tiếp theo (không đem đi tối ưu hay đóng gói) nếu khi kiểm tra ở độ phân giải gốc `1:1` trên clip `6–8s` (`3:4`, `60 FPS`) còn xuất hiện **bất kỳ một** hiện tượng nào sau đây:

1. **Còn cọc/sừng nhọn đối xứng trục:** Ở `Side View` hoặc `Front View` vẫn còn bất kỳ đỉnh sóng nào nhô lên dạng cọc tròn/sừng tê giác thay vì là mép mỏng của một tấm màn cát uốn cong.
2. **Mất khoảng thở nền tĩnh hoặc các thùy tự đâm xuyên:** Tỷ lệ diện tích nền cát êm (không bị sóng cao che phủ) nhỏ hơn `25%` khung `3:4`, hoặc còn thấy hai thùy sóng cắt xuyên qua nhau tạo đường gãy sắc.
3. **Còn hốc rỗng xốp hoặc vằn đỏ neon dày đặc:** Xuất hiện mảng rách xốp lộ khe tối giữa các hạt trên thân sóng ở bản `grey_front`, hoặc bảng màu còn các dải đỏ tươi lặp sọc dày như `V18`.
4. **Thoái lui các chỉ số Gate 4 & Nền tĩnh đã đạt:** `edge_max > 0`, `worst_zero > 5` pixel trong ROI màu, `lowest_p05 < 20/255`, hoặc `d1/d10` trên các ô nền tĩnh vượt quá `0.25` và `flow_warped_gray_d1` toàn ROI không giảm rõ rệt so với mức `1.98` của `V18`.
