> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Phạm Vi Nghiên Cứu và Xác Nhận Phiên Bản (Scope & Versions)

## 1. Thông Tin Phiên Bản và Môi Trường Hoạt Động

Dữ liệu được xác thực trực tiếp qua phiên kết nối MCP thời gian thực (Live MCP Session) với Unreal Editor:

- **Engine Version:** `5.8.3-58210709+++UE5+Release-5.8` (Epic Games Launcher Build)
- **Engine Source & Header Root:** `C:\Program Files\Epic Games\UE_5.8\Engine`
- **Project Name:** `ExampleProject`
- **Project Root:** `D:\01_Work_Projects\ExampleProject`
- **Live MCP Session (Lúc ban đầu):** Process ID `48956`, Endpoint `http://127.0.0.1:19090/mcp`
- **MCP Session Hiện Tại (Lúc Audit):** Trạng thái `blocked_editor_closed` (Editor hiện đang đóng; các lệnh live query tạm thời dừng, chuyển sang đối chiếu offline mã nguồn C++/USF/Filesystem)
- **MCP Plugin Name & Version:** `VFX Forge` v0.2.1
- **Target Shader Platform / RHI:** Direct3D 12 (SM6), Ray Tracing disabled (theo DefaultEngine.ini)
- **Thời điểm xác nhận ban đầu:** 2026-10-02T02:27:00+07:00
- **Thời điểm audit & hiệu chỉnh:** 2026-10-02T08:16:00+07:00

---

## 2. Năng Lực Kiểm Tra (Inspect Capabilities) của VFX Forge MCP

Qua việc kiểm tra manifest và schema của toolset `Niagara` trên VFX Forge (gồm 49 tools), khả năng đọc và bóc tách dữ liệu bao gồm:

### A. Khả năng Kiểm tra Đầy đủ (Supported Read-Only Operations)
1. **`inspect_niagara_system`**: Đọc cấu trúc toàn bộ System: Emitter handles, GUID, chế độ mô phỏng (`CPUSim` / `GPUComputeSim`), không gian tính toán (`LocalSpace`), bounds (`FixedBounds`), danh sách Renderer kèm vật liệu đã resolve, danh sách Event Handlers, Simulation Stages, và toàn bộ stack module của từng stage.
2. **`inspect_niagara_script_graph`**: Đọc sâu vào đồ thị script của từng Stage, Module hoặc Dynamic Input: danh sách nodes (GUID, class, title), toàn bộ chân kết nối (Pins, direction, kiểu dữ liệu `NiagaraType`, giá trị mặc định), các liên kết dây (Links), danh sách các script con được gọi (`called_scripts`), và trạng thái biên dịch (`last_compile_status`, `graph_fingerprint_md5`).
3. **`get_niagara_module_inputs`**: Đọc chính xác giá trị và nguồn gốc đầu vào của từng module trên stack: xác định nguồn là `rapid_iteration` (giá trị local nhập tay), `override_pin`, `linked_parameter` (đọc biến khác), `dynamic_input`, `custom_expression` hay `script_default`.
4. **`get_niagara_renderer_properties`**: Đọc sâu thuộc tính đặc thù của từng loại Renderer (Sprite, Mesh, Ribbon, Light, Component, Decal).
5. **`get_niagara_module_input_curve`**: Trích xuất dữ liệu curve dạng keyframe/tangent.
6. **`inspect_niagara_components`**: Kiểm tra các Actor và NiagaraComponent đang tồn tại trong Level hoạt động.

### B. Khoảng Trống / Giới Hạn Cần Bổ Sung Thủ Công (Tool Gaps)
- VFX Forge hiện **chưa có tool trích xuất trực tiếp mã HLSL đã sinh (Generated HLSL Translator dump)** qua lệnh một chạm. Khoảng trống này được bù đắp bằng cách:
  - Tra cứu mã nguồn C++ của bộ dịch mã: `C:\Program Files\Epic Games\UE_5.8\Engine\Plugins\FX\Niagara\Source\NiagaraEditor\Private\NiagaraHlslTranslator.cpp`.
  - Đọc trực tiếp các template USF/USH trong `C:\Program Files\Epic Games\UE_5.8\Engine\Plugins\FX\Niagara\Shaders\Private\`.
- VFX Forge là công cụ quản trị Stack và Compiler, không mô phỏng thao tác chuột trên giao diện (Slate UI viewports). Mọi phân tích giao diện được đối chiếu qua mã nguồn `NiagaraEditor` và tài liệu chính thức của Epic Games.

---

## 3. Ranh Giới Nghiên Cứu (Research Boundaries & Safety Contract)

1. **Nguyên tắc Read-Only Tuyệt Đối:**
   - Không thực hiện bất kỳ lệnh sửa đổi, biên dịch lại, lưu đè, di dời, hay xóa bỏ asset nào trong `Content/` của project hoặc engine.
   - Thư mục đầu ra duy nhất cho tài liệu nghiên cứu là:
     `D:\01_Work_Projects\ExampleProject\Plugins\VFXForge\Docs\NiagaraResearch58\`
2. **Đối tượng Nghiên Cứu:**
   - **Tầng Engine Native:** Toàn bộ hệ thống Niagara cốt lõi trong `C:\Program Files\Epic Games\UE_5.8\Engine\Plugins\FX\Niagara\` (Modules, DynamicInputs, DataInterfaces, Shaders, C++ Source).
   - **Tầng Project Samples:** Bộ học liệu chính thức **Niagara Examples Pack** của Epic Games nằm trong `Content/NiagaraExamples/` (Explosions, NDC, Footsteps, Pickups, Players, etc.).
   - **Tầng Prototype Kiểm Chứng:** Asset thực nghiệm `NS_MagneticCore` tại `/Game/VFXTest/VFX/NS_MagneticCore`.
3. **Tiêu chuẩn Bằng Chứng (Evidence-Based Research):**
   - Mọi khẳng định kỹ thuật đều phải có ít nhất một trong ba bằng chứng:
     - Đường dẫn tệp C++ / USF cụ thể kèm tên hàm / class.
     - Dữ liệu JSON dump thực tế từ tool `inspect_niagara_system` hoặc `inspect_niagara_script_graph`.
     - Asset mẫu thực tế đang hoạt động trong project.
