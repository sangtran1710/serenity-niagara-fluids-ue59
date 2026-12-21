# 10 — CHỈ THỊ ĐIỀU PHỐI TỔNG THỂ CHO CODEX: CHẤM DỨT SCRATCH TỪ SỐ 0, KẾ THỪA NỀN TẢNG `P25O` ĐÃ KIỂM CHỨNG & GIẢI QUYẾT 4 NÂNG CẤP CẤU TRÚC CUỐI CÙNG

- **Ngày ban hành:** 2026-12-21
- **Nhánh áp dụng:** `ue59-handoff` (Unreal Engine `5.9.0-61469031`)
- **Mục đích sống còn:** Chấm dứt ngay vòng lặp thử sai từ con số 0 (`V15 -> V16 -> V17 -> V18 -> 8f86dab FastTrack`), đưa toàn bộ lộ trình phát triển trên UE 5.9 quay về đứng trên **nền tảng `P25O` đã đạt ~75–80% chất lượng nghệ thuật & hiệu năng `71+ FPS` Standalone** (vừa được đồng bộ đầy đủ mã HLSL và bảng chứng minh hình ảnh vào `Codex_UE59_Harness/Baseline_P25O_Foundation/`), và tập trung 100% nguồn lực giải quyết **4 nâng cấp cấu trúc cụ thể còn thiếu** để chạm ngưỡng `9/10` so với *Dance of Serenity*.

---

## 1. CHẨN ĐOÁN CHIẾN LƯỢC: TẠI SAO PHẢI DỪNG NGAY NHÁNH `FastTrack / V15–V18`?

Hãy mở và đặt cạnh nhau hai bức ảnh sau trước khi viết bất kỳ dòng code nào:
1. **`Codex_UE59_Harness/Baseline_P25O_Foundation/P25o_Stage1_VisualProof.png`** (Nền tảng `P25O` trên `NS_Research_P25_IntegratedSerenityMaster`)
2. **`References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4`** & **`References/Ref_Annotated_Deneme.jpg`**

**Sự thật kỹ thuật & thị giác đã rõ ràng:**
- Các bản scratch viết lại từ đầu (`V15` spiral tĩnh, `V16` đệm phồng phẳng, `V18` 6 ống phun giao cắt, và `8f86dab` 1 gờ đồi đơn trị đứng im `0.53 cm/s` với hạt phình `1.62x` + đứt `User.ColorTexture`) đều **tụt lùi xa so với nền tảng `P25O` vốn đã có sẵn trong dự án**.
- Ngược lại, **`P25O` (`Codex_UE59_Harness/Baseline_P25O_Foundation/`) đã giải quyết thành công và được xác nhận giữ làm nền tảng bắt buộc (Fallback & Foundation) cho các yếu tố cốt lõi sau:**
  1. **Mật độ nền cát (`E1` Granular Bed):** Dày, tơi từng hạt khoáng sắc nét, không đè bệt (`E1Max/Grain = 1.23`, `Gap = 0.43%`), nối liền mạch với chân các khối sóng Curl Noise.
  2. **Độ mỏng của lưỡi sóng & Không bị phình củ hành (`BulbAct = 0.0%`):** Các dải sóng mỏng, mềm, có chiều sâu bóng đổ 3D sâu (`Contrast ~ 4.12x`) và khối nhìn ngang đặc (`GeomVoid = 0.06%`).
  3. **Bảng màu khoáng chất loang màu nước (`T_SonatFlow_SerenityMasterPalette_V17`):** Giàu sắc độ, tự nhiên, nối đúng hợp đồng `LiveSwap` (`0` reset) & `Pure-Black` (`0.0` RGB thật trong SimCache).
  4. **Khung dọc `3:4` (`BoxHalfExtentX = 90`, `BoxHalfExtentY = 120`, tỷ lệ `0.750`) & Hiệu năng:** Đạt `> 71 FPS` ở `1920x1080` Standalone với `0` hitch.

> **LỆNH CẤM TUYỆT ĐỐI:**
> 1. **NGỪNG HOÀN TOÀN** việc phát triển tiếp trên `NS_FastTrack_UnifiedField_CrestRibbon_Test`, `NS_Scratch_UnifiedField_CrestRibbon`, hay `V15..V18`.
> 2. **KHÔNG ĐƯỢC** tự viết các hàm mặt cao độ đơn trị tĩnh kiểu `z = bed + ribbon * lift` hay khóa chậm vận tốc hạt xuống `< 5 cm/s` để lấy điểm `flow_warped_gray_d1` thấp giả tạo.
> 3. **KHÔNG ĐƯỢC** sửa đè trực tiếp lên asset gốc `/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster` — hãy **nhân bản (copy)** nó sang một asset làm việc mới:
>    **`/Game/VFX/SonatFlow/Research/NS_Research_P25P_UE59_Candidate`**
>    rồi nạp bộ mã HLSL chuẩn từ `Codex_UE59_Harness/Baseline_P25O_Foundation/` làm điểm xuất phát `Step 0`, xác nhận chụp trên UE 5.9 ra đúng chất lượng của `P25o_Stage1_VisualProof.png` (Panel 3–9) trước khi thực hiện 4 nâng cấp dưới đây!

---

## 2. BỐN (04) YÊU CẦU NÂNG CẤP CẤU TRÚC TRÊN NỀN `P25O -> P25P`

Giữ nguyên toàn bộ những gì `P25O` đã làm tốt (mật độ nền cát tơi không chồng bệt, độ mỏng của màn sóng, bảng màu `V17`, bóng đổ studio, chuyển động mượt của Curl Noise), và giải quyết từ gốc **đúng 4 điểm còn thiếu** khi đối chiếu 1:1 với *Dance of Serenity*:

### Yêu cầu 1 — Đầu ngọn sóng sắc nét (`Clearly Defined Tips`) kéo vươn dọc trục chiều sâu (`+Z`) hướng về phía Camera `Straight-On`
- **Nguyên nhân gốc trong `P25O`:** Trong `veil_spawn_P25o.hlsl` / `veil_update_P25o.hlsl`, các dải sóng `E2` được sinh dọc đường đồng mức 2D và bị lực `v_collar` + kéo cụp `-Z` (`tuck-under`) giữ nằm ngang, nên sóng cuộn đẹp theo mặt phẳng `XY` nhưng thiếu các **mũi/đầu ngọn sóng thon nhọn vươn bứt lên theo trục `+Z` (trục hướng thẳng từ mặt cát về phía ống kính `Straight-On`)** rồi xoắn nhẹ ở chóp như trong `TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4`, `01_Deneme_Dec09_244AM.png` (mục 4), `01_Deneme_Dec17.png` (4 vòng tròn đỏ), và các khung `AI SAMPLE` (`Deneme.png`, `Deneme_13.png`).
- **Yêu cầu giải quyết cấu trúc:**
  - Giải phóng thành phần kéo cụp đè bẹp đỉnh sóng trên các cụm sóng chính; bổ sung **trường vận tốc xoáy hình nón / 3D Curl-Noise hội tụ dọc `+Z` (`Cone-Masked 3D Curl Plume Pull`, tham chiếu cơ chế vật lý trong `References/ArtDirection_Notes_Dec19/CurlNoiseForce_Patreon.uasset`)** tại các vùng phát triển ngọn sóng.
  - Để dòng hạt khi dâng lên đỉnh được **kéo vút về phía camera (`+Z`) đồng thời xoắn hội tụ tiết diện ngang (`streamline convergence`) thành đầu ngọn thon sắc nét**, trước khi tơi nhẹ và mờ dần ở cuối hành trình — tuyệt đối không phình thành đầu tròn tù (`bulb`).

### Yêu cầu 2 — Phân hóa kích thước rõ rệt giữa các cụm sóng (`Multi-Scale Formation Hierarchy` + `25–35%` Calm Bed)
- **Nguyên nhân gốc trong `P25O`:** Các dải sóng trên khung hình còn khá đồng đều về quy mô (cùng cỡ trung bình-lớn), thiếu sự tương phản bất đối xứng giữa cụm chủ đạo và các cụm phụ nhỏ.
- **Yêu cầu giải quyết cấu trúc:**
  - Thiết lập trường năng lượng bao (`spatial envelope` bất đối xứng, biến thiên chậm không tuần hoàn trên khung `3:4` `BoxHalfExtentX = 90, BoxHalfExtentY = 120`) để trên cùng một khung hình luôn cùng tồn tại:
    1. **1–2 cụm sóng lớn chủ đạo (`Large-Scale Hero Curl Formations`)** dâng cao và vươn sâu dọc `+Z`;
    2. **Nhiều cụm sóng phụ nhỏ và rất nhỏ (`Small-Scale / Meso-Micro Curl Formations`)** nhấp nhô tự nhiên trên mặt nền xung quanh (đúng chú thích trên `References/Ref_Annotated_Deneme.jpg` và `01_Deneme_Dec09_244AM.png`);
    3. **Khoảng `25–35%` diện tích mặt cát êm (`Calm Thin Particle Surface`)** có độ nhấp nhô 3D nhẹ liên tục liền một khối vật chất với sóng (không phải mặt phẳng cứng chết).

### Yêu cầu 3 — Không còn khe hở / lỗ thủng hay đám chấm hạt rời bên trong thân và hốc sóng (`Zero Interior Gaps / Cavitation`)
- **Nguyên nhân gốc trong `P25O`:** Khi một lưỡi sóng `E2` bị trường xoáy kéo giãn mạnh hoặc khi hạt co nhỏ ở cuối đời, một số hốc sóng xuất hiện khe thưa lộ nền tối bên dưới (như các ảnh lỗi cần tránh `References/ArtDirection_Notes_Dec20_Review/IMG_5812.png` – `IMG_5814.png`).
- **Yêu cầu giải quyết cấu trúc:**
  - Tập trung trọng số cấp hạt (`spawn / entrainment density weighting`) cao hơn vào chính các dải chịu độ giãn lớn của sóng để thân sóng và mép cuộn luôn **đặc khít hạt mịn như vải cát (`granular cloth`) trong `Instagram_DUrV0NWksl9_Cover.jpg`**.
  - **CẤM TUYỆT ĐỐI** lấp lỗ bằng cách phóng to `SpriteSize` của hạt sóng vượt quá **`1.25x` `User.GrainSize`** (giữ kích thước hạt giữa nền `E1` và sóng `E2` đồng nhất để không biến sóng thành sỏi thô).

### Yêu cầu 4 — Hạt mờ dần (`Fade-Out`) chậm, êm thật sự trong `2.5–3.5 giây` bằng Độ trong suốt / Dither (`Zero Size-Shrink Polka-Dots, Zero Abrupt Pop`)
- **Nguyên nhân gốc trong `P25O`:** `veil_update_P25o.hlsl` / `applycolor_P25o.hlsl` từng dùng thu nhỏ kích thước `sz *= w_die` với hàm lũy thừa bậc cao `1 - u_die^3.6`, khiến hạt giữ nguyên trạng thái đặc suốt phần lớn thời gian rồi vừa biến thành đám chấm bi sáng li ti trên nền tối, vừa tắt phụt trong `~0.45s` cuối.
- **Yêu cầu giải quyết cấu trúc:**
  - **Bỏ hoàn toàn việc thu nhỏ `SpriteSize` về `0` để làm mờ hạt** (giữ `SpriteSize` ổn định hoặc chỉ giảm tối đa `10–15%` rất nhẹ).
  - Thực hiện mờ dần thật sự kéo dài **`2.5 – 3.5 giây` cuối đời hạt** bằng đường cong `OutColor.a` mượt (`smoothstep` / `cosine ease-out` tuyến tính trên mắt nhìn 60fps, không dùng hàm mũ dồn về cuối) đi qua ngõ `ParticleColor.A -> DitherTemporalAA` trên `OpacityMask` của vật liệu `MI_SonatFlow_LitGrainSprite` (hoặc kiểm tra vật liệu để chắc chắn `ParticleColor.A` điều khiển dither dissolve mượt theo pixel với TAA, không bị ngưỡng `OpacityMaskClipValue = 0.333` cắt phụt nhị phân!).
  - **Kiểm tra bắt buộc cho bước Fade:** Nếu `MI_SonatFlow_LitGrainSprite` đang nối cứng `RadialMask -> OpacityMask` mà **chưa nhân `DitherTemporalAA(ParticleColor.A)`**, thì việc giảm `OutColor.a` sẽ bị `Masked` clip cắt phụt tại `Alpha = 0.333`! Hãy dùng `Material.inspect_material` kiểm tra ngay `M_SonatFlow_LitGrainSprite` ở Bước 1 trước khi code fade!

---

## 3. CÁC RÀNG BUỘC CHỐNG DƯƠNG TÍNH GIẢ (ANTI-REWARD-HACKING GATES — BẮT BUỘC VƯỢT QUA TRƯỚC KHI PUSH)

Mọi commit xin Anti-Review tiếp theo sẽ bị đánh **`FAIL` tự động** nếu vi phạm bất kỳ điều nào sau đây:

1. **Hợp đồng `User.ColorTexture` & `Pure-Black` Thật trong `SimCache` (Không dùng HDR tắt đèn):**
   - Trong `SimCache` ở `User.ColorMode = 2.0`:
     - Khi `User.ColorTexture = __SOLID_BLACK__`: **`max_simcache_black_rgb <= 0.0001`** (bắt buộc đọc từ `SimCache`, không dựa vào `max_rendered_hdr_black_rgb` trong `FPreviewScene` không đèn).
     - Khi `User.ColorTexture = T_SonatFlow_SerenityMasterPalette_V17`: màu render trong studio khớp dải màu khoáng loang nước của `P25O`, và khi đổi `User.ColorTexture` lúc đang chạy (`LiveSwap`), màu hạt đổi thật với `continuity_ratio >= 0.98` (`0` reset).
   - Tuyệt đối không có thành phần `+ k * TimeIn` làm màu tự trôi trên các hạt nền đứng yên.
2. **Hợp đồng Chuyển động 3D Thật (Cấm đóng băng dòng chảy):**
   - Vận tốc hạt vùng sóng hoạt động trong `SimCache` phải có chuyển động dòng chảy thật (**`speed_p90` của emitter sóng `>= 15.0 cm/s`**; cấm trạng thái `99.9%` hạt `< 5 cm/s` như `8f86dab`).
   - Tỷ lệ cuộn chồng đa tầng 3D trên `probe_niagara_simcache` (`dz_hollow = 12 cm`) phải đạt **`multi_layer_overhang_ratio >= 0.08`** và góc chụp `side_color` / `side_grey` phải thấy rõ các đầu ngọn sóng vươn cao, thon và hướng về phía camera `Straight-On`.
3. **Hợp đồng Kích thước Hạt & Mờ dần Thật:**
   - Tỷ lệ `max(SpriteSize) / User.GrainSize <= 1.25` trên toàn bộ cả hạt nền lẫn hạt sóng.
   - Đọc `SimCache` thuộc tính `Color.A` xác nhận phân phối hạt trong pha chết trải đều liên tục từ `Alpha = 1.0 -> 0.0` suốt `2.5–3.5s` cuối đời, và **video cận cảnh `2.5x Tip Close-Up` `60 FPS` chứng minh bằng mắt thường hạt tan mờ êm vào không gian, không tắt phụt ở ngưỡng `0.333` và không rã thành chấm bi rời**.
4. **Vệ sinh Compile & Hiệu năng Standalone `3:4` / `1080p`:**
   - Lưu `.uasset` chỉ sau khi tất cả các script (`System`, `EmitterSpawn`, `EmitterUpdate`, `ParticleSpawn`, `ParticleUpdate`) đều ở trạng thái **`NCS_UpToDate`** (`compile_outstanding == false` ngay khi cold-load).
   - Dọn sạch tham số DI thừa không sử dụng (như `User.Collide_Meshes` nếu không đọc trong HLSL) trên bản copy `NS_Research_P25P_UE59_Candidate` để `get_niagara_stack_issues` đạt `0 errors, 0 warnings`.
   - Benchmark Standalone đạt **`Mean FPS >= 60.0`**, **`0` hitches `> 50 ms`**.
5. **Quy chuẩn Đóng gói Git (Cấm giấu Evidence trong `_tmp_work/`):**
   - Toàn bộ mã nguồn Python + `.hlsl` phải được commit vào **`Codex_UE59_Harness/P25P/`**.
   - Toàn bộ sản phẩm kiểm chứng phải được commit vào **`Deliverables/P25P/`** (thư mục được Git theo dõi, KHÔNG nằm trong `_tmp_work/`), bao gồm bắt buộc:
     1. `P25P_3x4_StraightOn_60fps_8s.mp4` (`810x1080` hoặc `1080x1440`, `60 FPS`, `>= 8 giây` sau warm-up để thấy trọn vòng đời dâng ngọn -> vươn `+Z` -> mờ dần `3s`);
     2. `P25P_3x4_3Quarter_60fps_8s.mp4` & `P25P_TipFade_Closeup_2x_60fps_6s.mp4`;
     3. `grey_front.png`, `grey_side.png`, `color_front.png`, `color_side.png`;
     4. `Compare_TARGET01_vs_P25O_vs_P25P.png` (bảng 3 cột không chữ quảng cáo thừa: Trái = *Dance of Serenity* `TARGET_01`, Giữa = `P25O` foundation, Phải = `P25P` mới — để chứng minh trực quan `P25P` **tốt hơn hẳn `P25O` ở cả 4 điểm mà không làm mất bất kỳ ưu điểm nào của `P25O`**);
     5. `simcache_audit.json`, `runtime_contracts.json`, `standalone_benchmark.json`, và `README.md` trung thực 100%.

---

## 4. TRÌNH TỰ THỰC THI KHUYẾN NGHỊ CHO CODEX (1 WRITER DUY NHẤT)

1. **Bước 0 (Tái lập chuẩn `P25O` trên UE 5.9 — 10 phút):** Đọc `Codex_UE59_Harness/Baseline_P25O_Foundation/p25o_hlsl.py` và các file `*_P25o.hlsl`. Copy `NS_Research_P25_IntegratedSerenityMaster` sang `NS_Research_P25P_UE59_Candidate`, áp mã `P25O` với khung `3:4` (`BoxHalfExtentX = 90, BoxHalfExtentY = 120`), chụp ảnh đối chiếu để xác nhận bạn đã tái tạo được đúng hình ảnh của `P25o_Stage1_VisualProof.png` (Panel 9) trên UE 5.9.
2. **Bước 1 (Kiểm tra Material Dither Fade — 5 phút):** Dùng `Material.inspect_material` kiểm tra `M_SonatFlow_LitGrainSprite` / `MI_SonatFlow_LitGrainSprite` xem `ParticleColor.A` đã điều khiển `DitherTemporalAA` trên `OpacityMask` chưa. Nếu đang bị clip nhị phân ở `0.333`, tạo một bản copy vật liệu nghiên cứu trong `/Game/VFX/SonatFlow/Research/` có `RadialSoftMask * DitherTemporalAA(ParticleColor.A)` để hạt tan mờ mịn thật sự ở 60fps với TAA/TSR, đồng thời tuân thủ đầy đủ Resource Evaluation Gate trong `AGENTS.md`.
3. **Bước 2 (Nâng cấp 4 điểm cấu trúc trên `NS_Research_P25P_UE59_Candidate`):** Thực hiện lần lượt *(a)* Fade `2.5–3.5s` không thu nhỏ hạt, *(b)* Bù mật độ vùng xoáy căng triệt tiêu khe hở với `SpriteSize <= 1.25x Grain`, *(c)* Phân hóa quy mô cụm sóng lớn – cụm sóng phụ nhỏ + `25–35%` calm bed, *(d)* Kéo vươn đầu ngọn sóng sắc nét dọc `+Z` hướng về phía camera `Straight-On`.
4. **Bước 3 (Tự kiểm định khắt khe trước khi Push):** Tự soi bằng mắt bảng 3 cột `TARGET_01 vs P25O vs P25P` và video cận cảnh `2x` fade-out. Nếu `P25P` trông xấu hơn, cứng hơn, hoặc thưa hạt hơn `P25O` ở bất kỳ vùng nào, **tự sửa cho đến khi vượt trội hoàn toàn `P25O` rồi mới commit vào `Deliverables/P25P/` và push lên `origin/ue59-handoff`**.
