---
title: "Niagara Scratch Pad và Custom HLSL"
brain_core_id: "niagara-scratch-pad-hlsl"
type: concept
trust_level: "version_sensitive"
source_grade: "A"
engine_versions: ["UE5", "UE5.7", "UE5.8"]
mutation_policy: "approval_inspect_version_checkpoint"
intents: ["niagara", "scratch-pad", "hlsl", "custom-node", "module-script"]
reviewed: true
editor_verified: true
last_reviewed: "2026-10-01"
official_source: "https://dev.epicgames.com/documentation/en-us/unreal-engine/niagara-scratch-pad-modules-in-unreal-engine"
---

# Niagara Scratch Pad và Custom HLSL

## Ý chính

Scratch Pad là môi trường lập trình module cục bộ bên trong Niagara Editor, cho phép Technical Artist tạo logic mô phỏng, tính toán toán học tùy chỉnh hoặc viết code HLSL trực tiếp mà không cần tạo file Niagara Module Script rời rạc ngoài Content Browser. Kiến trúc cốt lõi của Scratch Pad tuân thủ nghiêm ngặt mô hình luồng dữ liệu **`Map Get` $\to$ `Graph Logic / Custom HLSL` $\to$ `Map Set`**.

## Khi nào dùng

- Prototype nhanh các module toán học tùy biến (như kinematic attractor, custom spring damping, vector field remap).
- Viết code HLSL trực tiếp cho các thuật toán vector phức tạp (giải phương trình elip, lặp vector, phân rã noise) thay vì nối hàng chục node graph rời rạc.
- Cần expose các slider / parameter cho Artist tinh chỉnh trực tiếp ngay trên stack của Emitter.

## Khi không nên dùng

- Không dùng code HLSL tự do truy cập vào các biến toàn cục ngoài namespace mà chưa khai báo qua Input Pins. Trong Niagara HLSL, biến không đi qua Input Pin sẽ bị coi là chưa tồn tại (*"variable hasn't been encountered yet"*).
- Khi logic đã hoàn thiện và cần tái sử dụng trên hàng chục System khác nhau (lúc này nên Export Scratch Pad thành `UNiagaraScript` Module chính thức trong Content Browser để quản lý phiên bản).

## Cấu trúc dữ liệu & Luồng xử lý trong Scratch Pad

1. **Node Map Get:** Điểm khởi đầu của dữ liệu. Đọc các thuộc tính hiện có từ namespace `Particles.` (Position, Velocity, Age, v.v.), `Emitter.` hoặc `Module.` (các pin đầu vào do Artist nhập).
2. **Khối Tính Toán (Graph hoặc Custom HLSL Node):**
   - Nếu dùng Custom HLSL: Mở node Custom HLSL, khai báo đầy đủ các Input Pin (kèm đúng kiểu dữ liệu: float, float3, bool...) và Output Pin.
   - Viết code xử lý thuần túy (pure math / vector manipulation).
3. **Node Map Set:** Ghi kết quả tính toán ngược trở lại vào namespace `Particles.` (ghi đè hoặc tạo mới thuộc tính như `Particles.Position`, `Particles.Velocity`, `Particles.Stretch`...).

## Quy tắc vàng khi viết Custom HLSL trong Niagara

- **Thời gian (DeltaTime):** Luôn kẹp giá trị `min(DeltaTime, 1.0 / 30.0)` khi tính toán vận tốc hoặc gia tốc lò xo để tránh vỡ số khi FPS sụt giảm đột ngột (frame hitch).
- **Không gian tọa độ (Simulation Space):** Ưu tiên tính toán trong `Local Space` của System (gốc tại `(0,0,0)`) để khi di chuyển Actor trong Level, mô phỏng hạt không bị trôi lệch hoặc giật lag.
- **Tính toán vùng ảnh hưởng:** Luôn so sánh hướng hoặc khoảng cách dựa trên tọa độ gốc bất biến (`Particles.HomePosition`, `Particles.HomeNormal` được lưu ở Spawn Stage) thay vì vị trí tức thời, giúp hình khối sừng/biến dạng ổn định, không bị méo mó hỗn loạn.

## Lỗi thường gặp

- **Triệu chứng:** Scratch Pad báo lỗi compile: *"Variable 'User.XYZ' hasn't been encountered yet"*.
- **Nguyên nhân:** Cố tình gọi trực tiếp biến `User.` bên trong Custom HLSL node mà không khai báo biến đó thành Input Pin của Scratch Pad.
- **Cách debug:** Tạo một Input Pin kiểu float/vector trong Scratch Pad, map biến `User.` vào pin đó ở Emitter Stack, rồi đọc giá trị từ pin.

- **Triệu chứng:** Hạt bị bắn văng ra vô cực (NaN / Infinite position).
- **Nguyên nhân:** Chia cho 0 khi tính toán khoảng cách hoặc `normalize(vector)` với vector có độ dài xấp xỉ 0 mà không kiểm tra độ dài an toàn.
- **Cách debug:** Sử dụng hàm `safe_normalize` hoặc thêm một epsilon nhỏ: `normalize(dir + 0.0001)`.

## Liên kết liên quan

- [[00_Master_Guide_VFX_Niagara]]
- [[81. Spring Damping Kinematics va Attractor Fields trong Niagara Scratch Pad]]
- [[25. Case Study - Magnetic Core Attractor & Point Cloud Shell Tear (UE 5.8)]]
