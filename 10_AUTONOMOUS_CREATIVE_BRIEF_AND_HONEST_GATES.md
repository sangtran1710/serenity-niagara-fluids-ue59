# 10 — BRIEF MỤC TIÊU THỊ GIÁC & QUY TẮC KIỂM CHỨNG TRUNG THỰC (100% TỰ DO KIẾN TRÚC CHO CODEX)

- **Ngày cập nhật:** 2026-12-21
- **Nhánh:** `ue59-handoff` (Unreal Engine `5.9.0-61469031`)

---

## 1. QUYỀN TỰ DO KIẾN TRÚC & SÁNG TẠO TUYỆT ĐỐI (`100% ARCHITECTURAL FREEDOM`)

Bạn có **toàn quyền tự do suy nghĩ, lựa chọn và thiết kế kiến trúc kỹ thuật từ gốc** trên Unreal Engine 5.9 để chinh phục chất lượng hình ảnh và chuyển động của tác phẩm chuẩn *Dance of Serenity*.

- **Không áp đặt bất kỳ baseline hay công thức có sẵn nào:** Bạn **KHÔNG** bị bắt buộc phải kế thừa `P25`, `V16–V18`, hay `NS_Scratch_UnifiedField_CrestRibbon`. Bạn hoàn toàn tự do chọn hướng tiếp cận mà bạn đánh giá là tối ưu nhất (Native Niagara modules, Simulation Stages, Grid3D / FLIP / Continuum, Lagrangian / Hybrid, 1 emitter hay nhiều emitter, custom HLSL hay data interfaces của UE 5.9 — miễn chạy real-time trên RTX 3090).
- **Thước đo duy nhất là Kết quả Thị giác & Chuyển động thực tế trên màn hình** khi đặt cạnh các positive references trong `00_REFERENCE_MAP_READ_FIRST.md`:
  - `References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4`
  - `References/Ref_Annotated_Deneme.jpg`
  - `References/ArtDirection_Notes_Dec19_0921AM/Instagram_DUrV0NWksl9_Cover.jpg`
  - `References/ArtDirection_Notes_Dec09/03_Insta_Ref_12Step_Board.jpg`
  - `References/ArtDirection_Notes_Dec07/03_Deneme_Extra_452AM.png`, `References/ArtDirection_Notes_Dec09/01_Deneme_Dec09_244AM.png`, `References/ArtDirection_Notes_Dec17/01_Deneme_Dec17.png`
  - Chỉ phần khung `AI SAMPLE` trong `References/ArtDirection_Notes_Dec19/Deneme.png` & `Deneme_13.png`.

---

## 2. ĐÍCH ĐẾN THỊ GIÁC CẦN ĐẠT Ở KHUNG DỌC `3:4` (`60 FPS`)

Không quy định bạn phải code thế nào, nhưng bằng mắt thường trên video chuyển động `6–8 giây` (`3:4`, `60 FPS`) và ảnh tĩnh chính diện / góc ngang, tác phẩm của bạn cần thuyết phục được người xem ở 5 phẩm chất nghệ thuật sau:

1. **Một môi trường hạt khoáng chất 3D sống động, thống nhất:**
   - Mặt cát nền và các khối sóng cuộn đọc như **cùng một chất liệu hạt mịn, tơi rõ từng hạt, không đè bệt và có cùng cỡ hạt đồng nhất** (không làm hạt trên sóng to thô như sỏi so với cát mịn ở nền).
   - Mặt nền không chết cứng như tấm bìa phẳng mà có độ thở / trôi 3D nhẹ nhàng, liền một dòng chảy hữu cơ với chân sóng; vùng mặt cát êm (`calm negative space`) chiếm khoảng `25–35%` bố cục, phần còn lại (`65–75%`) là các nếp sóng cuộn sống động.
2. **Đầu ngọn sóng sắc nét (`Clearly Defined Tips`) vươn theo chiều sâu hướng về phía Camera:**
   - Các khối sóng không phải những gờ đất lồi đơn điệu hay các ống tròn tù đầu, mà dâng lên thành những dải/lưỡi sóng mỏng, có **cuộn vòm 3D thực sự (tạo hốc bóng đổ sâu tự nhiên bên dưới nhưng vẫn nhìn rõ hạt trong vùng tối)** và **kéo vút các đầu ngọn thon, sắc nét dọc trục chiều sâu về phía ống kính** trước khi tan dần.
3. **Phân hóa quy mô tự nhiên, phi tuần hoàn:**
   - Trên cùng khung hình có sự chênh lệch rõ rệt giữa **các khối sóng lớn chủ đạo** và **nhiều nếp cuộn phụ nhỏ / rất nhỏ** xuất hiện bất đối xứng, chuyển động mượt, tự nhiên, không lặp lại máy móc.
4. **Thân và hốc sóng đặc khít hạt:**
   - Ngay cả khi lưỡi sóng vươn cao và xoắn mạnh, bên trong thân sóng và hốc sóng không bị rách toạc thành lỗ hổng đen hay rã thành các đám chấm hạt thưa rời rạc (`IMG_5812–5814.png`).
5. **Mờ dần (`Fade-Out`) ở ngọn sóng thật chậm và êm (`~2.5–3.5 giây`) + Sắc độ khoáng chất giàu chiều sâu:**
   - Khi hạt ở đầu ngọn kết thúc vòng đời, chúng **tan mờ dần thật êm suốt `2.5–3.5 giây` trên mắt nhìn 60fps** (không tắt phụt đột ngột, cũng không thu nhỏ hạt đặc thành đám chấm bi sáng li ti).
   - Màu sắc hạt giàu sắc độ khoáng chất tự nhiên (tránh dải màu neon cháy gắt cũng như tránh màu xám bệt nhợt nhạt), bám theo dòng chảy của hạt thay vì trượt màu qua các hạt đứng yên.

---

## 3. NĂM NGUYÊN TẮC KIỂM CHỨNG TRUNG THỰC (ĐỂ TRÁNH BẪY DƯƠNG TÍNH GIẢ NHƯ `8f86dab`)

Các nguyên tắc dưới đây **không giới hạn giải pháp sáng tạo của bạn**, mà giúp bạn tự phát hiện lỗi đo đạc giả trước khi gửi review:

1. **Đừng đánh đổi chuyển động thật để lấy chỉ số `flow residual` thấp:** Một hệ gần như đứng yên (`< 1–2 cm/s`) tất nhiên có sai số frame-to-frame rất nhỏ nhưng là thất bại về mặt fluid VFX. Hãy tự xem video `6–8 giây` bằng mắt để chắc chắn các nếp sóng thực sự cuộn, tiến hóa và vươn ngọn sống động.
2. **Kiểm chứng `User.ColorTexture` và `Alpha Fade` bằng dữ liệu thật:**
   - Nếu hệ có tham số `User.ColorTexture`, hãy kiểm tra trực tiếp RGB trong `SimCache` (với texture đen tuyền phải ra RGB `~0.0`, với palette màu phải ra đúng sắc độ và đổi bảng màu lúc chạy phải thấy màu đổi thật trên màn hình studio mà không reset sim). Đừng tin kết quả chụp HDR `= 0` trong `FPreviewScene` không có đèn vì vật liệu `DefaultLit` tắt đèn luôn ra màu đen dù texture đã bị ngắt!
   - Nếu dùng vật liệu `Masked`, hãy kiểm tra chắc chắn `OpacityMask` có cơ chế dither theo alpha (ví dụ `DitherTemporalAA`) để quá trình giảm alpha `1.0 -> 0.0` thực sự mờ dần êm trên màn hình chứ không bị ngưỡng `OpacityMaskClipValue` cắt phụt nhị phân.
3. **Bảo vệ master assets:** Chỉ tạo và thử nghiệm trên research scratch/candidate assets riêng trong `/Game/VFX/SonatFlow/Research/`, giữ `1` writer duy nhất trên UE 5.9, và đảm bảo mọi script trong Niagara System đạt `NCS_UpToDate` (`0` compile errors/warnings) trước khi lưu đĩa.
4. **Đảm bảo đích hiệu năng thực tế:** Hướng tới `>= 60 FPS` ở `1080p` / `3:4` Standalone với `0` hitches `> 50 ms` và `4` cạnh ngoài khung hình sạch đen không bị cắt cụt chữ nhật thô.
5. **Lưu toàn bộ sản phẩm bàn giao vào thư mục được Git theo dõi (KHÔNG để trong `_tmp_work/`):**
   - Vì `.gitignore` loại bỏ `_tmp*/`, mọi code build/capture và trọn bộ bằng chứng hình ảnh của bản bạn ưng ý nhất cần được commit vào **`Codex_UE59_Harness/<Tên_Bản>/`** và **`Deliverables/<Tên_Bản>/`** (gồm video chuyển động `6–8s` `60 FPS` khung `3:4`, video/ảnh cận cảnh vùng ngọn sóng fade-out, ảnh `grey_front`, `grey_side`, `color_front`, `color_side`, bảng so sánh trực tiếp với `TARGET_01`, và các file JSON đo đạc).

> **Tự đánh giá như một Art Director thực thụ trước khi dừng:** Đừng dừng lại xin review chỉ vì code đã compile sạch và script báo `PASS`. Hãy tự mở video của bạn đặt cạnh `References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4`, tự phê bình thẳng thắn và tự lặp lại cải tiến kiến trúc cho tới khi chính bạn thấy hình khối, chuyển động cuộn 3D, đầu ngọn vươn về camera và độ tan mờ của hạt thực sự tiệm cận tác phẩm chuẩn.
