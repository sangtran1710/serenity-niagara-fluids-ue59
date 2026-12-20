# Cấu Trúc Giao Diện Niagara Editor và Ngăn Xếp Module trong UE 5.8 (Editor Panels & Stack)

Tài liệu này giải thích cấu trúc các panel chức năng, luồng tương tác và cơ chế kiểm tra lỗi ngăn xếp (Stack Issues) trong giao diện Niagara Editor của Unreal Engine 5.8.

---

## 1. Bản Đồ Các Panel Giao Diện Chính

```
┌───────────────────────────┬───────────────────────────────────────────┬───────────────────────────┐
│       PREVIEW VIEWPORT    │              SYSTEM OVERVIEW              │          DETAILS          │
│  - Điều khiển camera 3D   │  - Overview Graph hiển thị Emitter cards  │  - Thuộc tính chi tiết    │
│  - Playback, Loop, Step   │  - Stack Module tuần tự theo từng Stage   │    của Module/Renderer    │
│  - Hiển thị Bounds, Stats │  - Add Stage / Add Module buttons         │  - Override Pins, Inputs  │
├───────────────────────────┼───────────────────────────────────────────┴───────────────────────────┤
│       TIMELINE & CURVES   │                         PARAMETERS TAB                            │
│  - Dải thời gian System   │  - Danh sách User Parameters (phơi bày ra Blueprint)                 │
│  - Track Emitter Bursts   │  - System / Emitter / Engine Parameters                               │
│  - Chỉnh sửa Curve editor │  - Hierarchy tổ chức danh mục (Categories) theo chuẩn UE 5.7+         │
└───────────────────────────┴───────────────────────────────────────────────────────────────────────┘
```

---

## 2. Hệ Thống Stack Module và Kiểm Tra Lỗi Phụ Thuộc (Stack Issues)

Ngăn xếp (Stack) trong System Overview là nơi thể hiện thứ tự thực thi thực tế của các module. Niagara Editor có một bộ phân tích tĩnh thời gian thực (Static Stack Validator):

- **Biểu tượng Cảnh báo Màu Vàng / Đỏ trên Module:**
  1. **`Unsatisfied Dependency` (Thiếu phụ thuộc):**
     - Xảy ra khi Module $B$ yêu cầu đọc một biến mà không có module nào phía trên nó ghi ra.
     - *Ví dụ:* Đặt `Drag` mà không có `Solve Forces and Velocity`, hoặc dùng `Collision` trước khi tính toán `Add Velocity`.
     - *Cách giải quyết:* Bấm vào nút **"Fix Issue"** màu vàng; Niagara sẽ tự động chèn module bị thiếu vào đúng vị trí cần thiết trên stack!
  2. **`Dependency Cycle` (Vòng lặp phụ thuộc):**
     - Hai module cùng đọc và ghi đè lẫn nhau, tạo thành vòng lặp logic. Trình biên dịch sẽ từ chối compile cho đến khi vòng lặp được gỡ bỏ.
  3. **`Deprecated Version Warning`:**
     - Module đang dùng phiên bản cũ (ví dụ V1). Bấm nút nâng cấp để tự động chuyển đổi sang V2.

---

## 3. Công Cụ Baker Tool (Tạo Flipbook / SVT Tự Động)

Trong Niagara Editor của UE 5.8, thanh công cụ trên cùng tích hợp sẵn **Niagara Baker**:
- Cho phép render tự động hiệu ứng hạt thành:
  1. **Texture Atlas Flipbook (2D):** Tạo các bảng sprite $8 \times 8$ hoặc $4 \times 4$ kèm kênh Normal và Motion Vector.
  2. **Sparse Volume Texture (SVT 3D):** Bake trực tiếp mô phỏng khói lửa thành chuỗi voxel 3D lưu vào Content Browser.
