# Kiến Trúc và Quy Trình Làm Việc Với Scratch Pad trong UE 5.8 (Scratch Pad Architecture & Workflow)

## 1. Bản Chất của Scratch Pad

Scratch Pad là môi trường phát triển module cục bộ nằm ngay bên trong Niagara Editor. Nó cho phép Technical Artist:
1. Tạo ra các module logic tùy biến hoàn toàn mới mà không cần tạo file asset `UNiagaraScript` rời rạc ngoài Content Browser.
2. Viết mã nguồn HLSL thuần túy thông qua node **`Custom HLSL`** để thực hiện các phép toán phức tạp hoặc các vòng lặp vi phân.
3. Expose các slider và tham số đầu vào trực tiếp lên Emitter Stack để Artist có thể tinh chỉnh mỹ thuật dễ dàng.

---

## 2. Hợp Đồng Luồng Dữ Liệu Bắt Buộc (Data Flow Contract)

Mọi đồ thị module trong Scratch Pad bắt buộc phải tuân thủ cấu trúc 3 phần bất di bất dịch:

```
[Node Input: Map Get] ──► [Khối Tính Toán / Custom HLSL Node] ──► [Node Output: Map Set]
```

1. **`Node Input (Map Get)`:**
   - Đọc các thuộc tính cần thiết từ namespace:
     - `Particles.Position`, `Particles.Velocity`, `Particles.Age` (Dữ liệu hạt).
     - `Module.MySliderFloat`, `Module.MyVectorParam` (Các chân cắm đầu vào do người dùng nhập từ Emitter Stack).
     - `Engine.DeltaTime`, `Engine.Owner.Position` (Dữ liệu do engine cấp).
2. **`Khối Tính Toán (Pure Math / Custom HLSL)`:**
   - Thực hiện biến đổi vector, tích phân vi phân, ma trận xoay.
   - **Kỷ luật Pure Logic:** Không được phép gọi các hàm có side-effect ngoài luồng tính toán toán học.
3. **`Node Output (Map Set)`:**
   - Ghi đè hoặc sinh mới các thuộc tính vào namespace `Particles.`:
     - Ghi đè: `Particles.Position`, `Particles.Velocity`.
     - Tạo biến tùy biến mới: `Particles.HomePosition`, `Particles.StretchAmount`, `Particles.MyCustomID`.

---

## 3. Quy Chuẩn Khai Báo Chân Cắm (Pins) và Namespace Rules trong Custom HLSL

Khi sử dụng node **Custom HLSL** bên trong Scratch Pad, đây là những quy tắc bắt buộc để trình biên dịch `FNiagaraCompiler` không báo lỗi:

### A. Quy Tắc Khai Báo Pins
- **Không truy cập biến toàn cục tự do:** Trong Niagara Custom HLSL, bạn **không thể** viết trực tiếp `User.MyColor` hay `Particles.Position` bên trong thân hàm HLSL nếu chưa khai báo chân cắm. Nếu viết tự do, trình biên dịch sẽ báo lỗi:
  *"Variable 'XYZ' hasn't been encountered yet"*.
- **Cách làm đúng:**
  1. Tạo Input Pin trên node Custom HLSL: đặt tên ví dụ `InPos` (kiểu `float3`), `InVelocity` (kiểu `float3`), `DeltaTime` (kiểu `float`).
  2. Nối dây từ node `Map Get` vào các Input Pin này.
  3. Trong mã code HLSL, chỉ thao tác trên các định danh pin: `InPos`, `InVelocity`, `DeltaTime`.
  4. Tạo Output Pin: đặt tên ví dụ `OutPos` (kiểu `float3`), nối vào node `Map Set`.

### B. Kẹp An Toàn DeltaTime (Numerical Stability Guardrail)
Trong game thời gian thực, hiện tượng giật khung hình (Hitching/Lag) có thể khiến $\Delta t$ tăng đột ngột từ $0.016s$ lên $0.5s$ hoặc $1.0s$. Nếu nhân trực tiếp $\Delta t$ lớn này vào gia tốc lò xo, vị trí hạt sẽ bị nổ tung ra vô cực ($NaN$).
- **Quy tắc bắt buộc:** Luôn kẹp an toàn thời gian vi phân:
  ```hlsl
  float dt = min(DeltaTime, 1.0 / 30.0); // Không bao giờ cho phép bước lặp vượt quá 33.3ms
  ```

### C. Xử Lý Phép Chia Cho Không (Division-by-Zero Safety)
- Khi chuẩn hóa vector: `normalize(dir)` sẽ sinh lỗi $NaN$ nếu vector `dir` có độ dài xấp xỉ bằng $0$.
- **Cách khắc phục chuẩn:**
  ```hlsl
  float lenSq = dot(dir, dir);
  float3 safeDir = (lenSq > 0.00001f) ? (dir * rsqrt(lenSq)) : float3(0.0, 0.0, 1.0);
  ```
