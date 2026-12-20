> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Kiến Trúc Extensibility & Scripting Nâng Cao Trong Niagara (UE 5.8)

> **Tài liệu Kỹ thuật Phân tích Kiến trúc Niagara UE 5.8 (Architectural Synthesis)**  
> **Dự án kiểm chứng:** `ExampleProject` | **Unreal Engine:** `5.8.3`  
> **Ranh giới thẩm định:** `runtime_verified = 0`, `visually_reviewed = 0` (Phân tích mã nguồn C++ và cấu hình asset tĩnh. Các capability tool ghi nhận là *chưa inspect live*).

Tài liệu này tập trung vào khả năng mở rộng thông qua hệ thống **Niagara Scripts**. Vui lòng xem chéo [[02_ScriptAndParameterMapArchitecture.md]] về luồng dữ liệu và [[../ScratchPad/01_ScratchPadArchitectureAndWorkflow.md]] về cấu trúc Scratch Pad.

---

## 1. Phân Biệt Các Loại Niagara Script (Usage Contexts)

Mã nguồn cốt lõi `NiagaraCommon.h:1104` (`ENiagaraScriptUsage`) định nghĩa các loại script:
- `Function`: Khối logic toán học (Reusable Math Block). Gọi từ bên trong một Niagara Graph.
- `Module`: Gắn vào Emitter/System Stack. Việc hiển thị ở Stage nào (VD: ParticleUpdate) phụ thuộc vào bitmask: `1 << int32(ENiagaraScriptUsage::ParticleUpdateScript)` (`NiagaraCommon.h:1157`).
- `DynamicInput`: Một biểu thức toán học (Expression). Trả về một giá trị duy nhất (Single Output) thay vì tạo trực tiếp side-effects lên hệ thống.

---

## 2. Parameter Map Flow & Typed I/O (LWC)

- **LWC (Large World Coordinates):** Kiểu dữ liệu mô phỏng tọa độ hạt `FNiagaraPosition` (`NiagaraTypes.h:80`) kế thừa từ `FVector3f` (float32). Việc hỗ trợ LWC cho các thế giới rộng lớn không đồng nghĩa với việc CPU Dataset lưu trữ bằng `double`. Thay vào đó, sự chuyển đổi được thực hiện qua các hàm offset `WorldToSimulation` / `SimulationToWorld` kết hợp tọa độ World `FVector` (double).
- **Side Effects:** Một Module tạo Side Effects khi nó ghi (`Map Set`) vào Parameter Map. Nếu không có bằng chứng từ quá trình sinh mã (`HlslTranslator`), việc xác định tính pure hay side-effect hoàn toàn phụ thuộc vào signature đồ thị.

---

## 3. Vòng Đời Scratch Pad: Cục Bộ & Asset

- **Local Scratch Pad:** Lưu trực tiếp trong System/Emitter. Dù là cục bộ, người dùng có thể thực hiện Copy/Migration sang hệ thống khác. Hàm UI giới hạn Dynamic Input chỉ được có 1 Output (`ScratchPadViewModel.cpp:501-508`).
- **Create Asset:** Tính năng tạo Asset từ Script (`ScratchPadViewModel.cpp:562-590`) thực chất duplicate dữ liệu nội bộ ra một file `UNiagaraScript` qua hộp thoại 'Create Script As'. Quản lý phiên bản (`GetExposedVersion`) hỗ trợ đánh dấu thay đổi, nhưng không hứa hẹn tuyệt đối việc nâng cấp sẽ không làm gãy các hệ thống đang liên kết.

---

## 4. Công Thức Đề Xuất (Source-Only Proposed Recipes)

1. **Dynamic Input: "Simple Sine Wave"**
   - **Inputs:** `Time` (Float), `Amplitude` (Float).
   - **Toán học:** `Sine(Time) * Amplitude`.
   - **Output:** `Float`. (Trả về đúng 1 giá trị, không ghi đè Map).
   
2. **Module: "Apply Custom Force"**
   - **Ngữ cảnh (Usage):** Được cho phép ở Stage `ParticleUpdateScript`.
   - **Inputs:** `Force` (Vector).
   - **Toán học:** Lấy `Map Get (Transient.PhysicsForce)`, cộng với Input `Force`. Không chia cho `Mass` tại đây.
   - **Output:** `Map Set (Transient.PhysicsForce)`. 
   - **Quy tắc:** Module này phải được đặt *trước* `SolveForcesAndVelocity` trong Stack. Solver chuyển lực sang gia tốc: `A_force = Transient.PhysicsForce * InverseMass` (`04_SolversAndCollisionModules.md:174`).

---

## Phụ Lục: Source Evidence (Trích Dẫn C++)

| Hạng mục (Claim) | Nguồn (Source File : Line : Symbol) | Ghi chú |
|---|---|---|
| ENiagaraScriptUsage Enums | `NiagaraCommon.h:1104` | Phân biệt Function, Module, DynamicInput |
| Stage Bitmask Usage | `NiagaraCommon.h:1157` | `1 << int32(ENiagaraScriptUsage::ParticleUpdateScript)` |
| FNiagaraPosition (Float32) | `NiagaraTypes.h:80` | Kế thừa `FVector3f`, bộ đệm CPU không dùng double trực tiếp |
| LWC Conversion | `NiagaraTypes.h:243-245` (tham chiếu offset) | Cơ chế offset World/Simulation |
| DynamicInput 1 Output | `ScratchPadViewModel.cpp:501-508` | Hạn chế UI cho Dynamic Inputs |
| Create Script As Dialog | `ScratchPadViewModel.cpp:562-590` | Export local script sang Reusable Asset |
