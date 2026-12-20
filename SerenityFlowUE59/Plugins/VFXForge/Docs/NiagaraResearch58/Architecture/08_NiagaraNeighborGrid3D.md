> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Kiến Trúc NeighborGrid3D: GPU Spatial Hashing & Tương Tác Hạt (UE 5.8)

> **Tài liệu Kỹ thuật Phân tích Kiến trúc Niagara UE 5.8 (Architectural Synthesis)**  
> **Dự án kiểm chứng:** `ExampleProject` | **Unreal Engine:** `5.8.3`  
> **Ranh giới thẩm định:** `runtime_verified = 0`, `visually_reviewed = 0` (Phân tích mã nguồn C++, các capability được ghi nhận là *chưa inspect live* do không tìm kiếm toàn diện sample)

`UNiagaraDataInterfaceNeighborGrid3D` là Data Interface (DI) tổ chức bộ nhớ GPU (Spatial Hashing) phục vụ tương tác hạt lân cận (Flocking, PBD). 

---

## 1. Bản Chất Bộ Nhớ & Định Vị Hạt (Indices)

Giá trị lưu trữ bên trong Grid là **Dataset Particle Index** (địa chỉ bộ nhớ hiện hành của hạt), **không phải Persistent ID**. Việc truy xuất chia làm 3 tầng rạch ròi:
1. **Cell Linear Index:** Chỉ số của 1 ô trong lưới 3D, tính bằng `x + y*Nx + z*Nx*Ny`. Số lượng hạt đếm được trong ô là $N$ = `clamp(GetParticleNeighborCount(cellLinear), 0, MaxNeighborsPerCell)`.
2. **Neighbor Slot Linear:** Với mỗi hạt kề cận trong ô (vòng lặp slot `0` đến `N-1`), tính địa chỉ slot tuyến tính thông qua `NeighborGridIndexToLinear(x, y, z, slot)`.
3. **Dataset Index:** `GetParticleNeighbor(neighborSlotLinear)` trả lại số nguyên do writer lưu. Recipe phải ghi Dataset Particle Index, không phải Persistent ID. Bỏ qua index âm (sentinel clear là `-1`), rồi dùng Attribute Reader đọc **theo index**, kiểm tra output `Valid` trước khi sử dụng dữ liệu. Writer và reader phải dùng cùng dataset/snapshot hợp lệ; `Valid` không chứng minh một index cũ vẫn chỉ đúng hạt sau khi dataset sắp xếp lại.

---

## 2. Vòng Đời Đọc/Ghi & Khởi Tạo (Stage Sync)

- **Clear Lưới (Reset & PreStage):** Hàm `ResetData` luôn luôn clear buffer về `-1` và count về `0`. Trong khi đó, `PreStage` (`cpp:696-720`) clear một cách có điều kiện: chỉ clear nếu Stage đó được đánh dấu là Output Stage và cấu hình `ClearBeforeNonIterationStage` bật.
  $\to$ **Cảnh báo:** Stage thực hiện thao tác Read (truy vấn lân cận) tuyệt đối **không** được đánh dấu ghi đè (mark output grid) nếu không engine sẽ auto-clear dữ liệu vừa write trước khi read kịp diễn ra.
- **Write Pass (`AddParticle`):** Mã nguồn `cpp:395-435` sử dụng `InterlockedAdd` (Atomics) trên bộ đếm. Nó đảm bảo slot được tăng an toàn, nhưng **không đảm bảo thứ tự các hạt** được xếp vào cell (non-deterministic).

---

## 3. Rủi Ro Thường Gặp (Gotchas)

1. **Count Overflow (Vượt dung lượng ô):** Nếu `InterlockedAdd` vượt quá `MaxNeighborsPerCell`, hàm `AddParticle` gán `Success = false` và hạt bị phớt lờ. 
   - *Mitigation:* Tăng dung lượng `MaxNeighborsPerCell` (tốn VRAM), hoặc tăng độ phân giải Grid (Resolution) bằng cách **giảm kích thước Cell (Cell Size)**. Việc làm Cell to ra (tăng cell size) thực chất sẽ dồn nhiều hạt hơn vào cùng một ô, gây tồi tệ thêm overflow. Việc chỉ thu nhỏ kích thước hình ảnh của hạt không làm giảm mật độ occupancy.
2. **Giới Hạn Duyệt Lưới (27 Cells):** Thuật toán dò lân cận thường kiểm tra khối 3x3x3 (27 ô) xung quanh hạt. Điều kiện đủ (sufficient condition) để đảm bảo không lọt lưới láng giềng là: Bán kính tương tác (Interaction Radius) $\le \min(\text{CellSize}_{X,Y,Z})$.

---

## Phụ Lục: Source Evidence (Trích Dẫn C++)

| Hạng mục (Claim) | Nguồn (Source File : Line : Symbol) | Ghi chú |
|---|---|---|
| APIs Danh nghĩa | `NiagaraDataInterfaceNeighborGrid3D.cpp:24-30` | `AddParticle`, `GetParticleNeighbor`, `NeighborGridIndexToLinear` v.v. |
| Giới hạn CPU/GPU Boundaries | `NiagaraDataInterfaceNeighborGrid3D.cpp:90` | `SetNumCells` signature `bSupportsCPU=true`, `bSupportsGPU=false` |
| GPU Atomics Increment | `NiagaraDataInterfaceNeighborGrid3D.cpp:395-435` | Logic HLSL của `AddParticle`, check overflow và trả flag Success |
| Conditional PreStage Clear | `NiagaraDataInterfaceNeighborGrid3D.cpp:696-720` | `Context.IsOutputStage() && ProxyData.ClearBeforeNonIterationStage` |
