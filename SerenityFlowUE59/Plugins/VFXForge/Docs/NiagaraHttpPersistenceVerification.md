> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Báo Cáo Kỹ Thuật: Bản Vá An Toàn Vòng Đời & Giao Thức (Safety Repair 2) - Lưu Trữ Bền Vững Hai Tiến Trình (`LOCAL_SPACE_PERSISTENCE_HTTP_ROUNDTRIP`)

**Mã tài liệu:** `FORGE-NIAGARA-PERSISTENCE-SAFETY-REPAIR-02`  
**Dự án mục tiêu:** `D:/01_Work_Projects/ExampleProject/ExampleProject.uproject`  
**Engine mục tiêu:** Unreal Engine 5.8.3 CL 58210709 (`C:/Program Files/Epic Games/UE_5.8`)  
**Mục tiêu cột mốc:** **SAFETY REPAIR 2 COMPLETED — LIFECYCLE, OWNERSHIP, PROTOCOL SOURCE CANDIDATE & EXPANDED 68 MOCK TESTS VERIFIED (NO LIVE ASSET WRITE / NO REAL EDITOR EXECUTION YET)**  
**Trạng thái phê duyệt:** Đã hoàn tất sửa đổi và kiểm định toàn bộ các yêu cầu an toàn theo Codex Decision Brief (`134c3bccb8e2`). Toàn bộ 68/68 ca kiểm thử mock vượt qua 100% ở cả chế độ thường và `python -O`. 5 mã băm tài sản được bảo vệ, số lượng 4667 tệp Content và mã băm Engine template được bảo toàn nguyên vẹn. Đang chờ Codex Final Source Review.  
**Thư mục Snapshot an toàn trước Repair 2:** [`Saved/ForgeCoordination/PersistenceSourcePreRepair2_20261007/`](file:///D:/01_Work_Projects/ExampleProject/Saved/ForgeCoordination/PersistenceSourcePreRepair2_20261007/)  
**Tệp mã nguồn đã chỉnh sửa:**
- [`Plugins/VFXForge/Tools/MCP/test_native_http_workflow.py`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Tools/MCP/test_native_http_workflow.py)
- [`Plugins/VFXForge/Tools/MCP/test_native_http_runner_mocked.py`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Tools/MCP/test_native_http_runner_mocked.py)
- [`Plugins/VFXForge/Docs/NiagaraHttpPersistenceVerification.md`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/NiagaraHttpPersistenceVerification.md)

---

## 1. Mục Tiêu & Tuyên Bố Phạm Vi (Scope & Explicit Non-Claims)

Cột mốc này giải quyết dứt điểm các rủi ro an toàn về vòng đời tiến trình, tính nguyên tử trong thu dọn, kiểm tra ngân sách thời gian, và xác thực phong bì giao thức theo phản biện của Codex (`44e741efe988` và `134c3bccb8e2`):

### 1.1. Phạm vi đã hoàn thành (Implemented & Verified Scope):
1. **Duy trì Tham chiếu Tiến trình & Cờ Thoát Dính (`child_exit_unconfirmed`):**
   - Trong `_teardown_child_editor()`: Chỉ gán `self.child_proc = None` và `self.child_pid = None` khi `exit_confirmed == True`. Nếu có timeout (`TimeoutExpired`) hoặc lỗi OS (`OSError`), tham chiếu tiến trình và PID được **giữ nguyên**, đồng thời bật cờ dính `self.child_exit_unconfirmed = True`.
   - Trong khối `finally` của `run()`: Kiểm tra `self.child_exit_unconfirmed or (self.child_proc and self.child_proc.poll() is None)`. Nếu cờ bật hoặc tiến trình còn sống, lập tức gắn cờ `EDITOR_ALIVE_CLEANUP_ABORTED` và từ chối tuyệt đối việc dọn dẹp kiểm dịch; tệp dữ liệu được giữ nguyên vẹn trong `Content/` làm bằng chứng.
   - Thử nghiệm mock được cập nhật để kiểm tra hàm thực `_teardown_child_editor()` khi gặp timeout (không vá/chặn mock hàm teardown).
2. **Loại bỏ Hoàn toàn Fallback Tự Chế Ngữ cảnh Sở hữu:**
   - Khi `self.scratch_persistence_dir` tồn tại nhưng `self.ownership_context is None` (ví dụ lỗi xảy ra trước khi xác thực ngữ cảnh hợp lệ), khối `finally` từ chối tự tạo ngữ cảnh từ chuỗi đường dẫn, gắn nhãn `EMERGENCY_CLEANUP_NO_CONTEXT` và giữ nguyên tệp để ngăn ngừa dọn dẹp mù.
3. **Kiểm tra Reparse Point & Tồn tại từ trước Bằng `os.lstat` Fail-Closed:**
   - Thay thế việc dựa vào `os.path.lexists` (vốn nuốt lỗi `OSError`/`PermissionError`) bằng vòng lặp trực tiếp `try: os.lstat(p) except FileNotFoundError: pass except (OSError, PermissionError): raise` tại cả `is_reparse_point()`, `assert_no_reparse_in_path_or_ancestors()`, `check_safe_sandbox_dir()`, và `check_safe_quarantine_dir()`.
4. **Kiểm tra Dự Trữ Ngân Sách Thời Gian Trước Khi Khởi Chạy P2:**
   - Trước khi spawn Process 2, runner kiểm tra ngân sách còn lại qua `_remaining_timeout_s()`. Yêu cầu dự trữ tối thiểu `STARTUP_TIMEOUT_S + REQUEST_TIMEOUT_S` (120.0s). Nếu ngân sách không đủ, ném `TimeoutError` và dừng trước khi spawn tiến trình mới.
   - Bỏ việc làm tròn sàn giả tạo `max(1.0, ...)` trong đầu dò đọc thử (`readability probe`).
5. **Thẩm định Nghiêm ngặt Bắt tay & Định danh Process 2:**
   - Phản hồi `initialize` của P2 được thẩm định phong bì JSON-RPC đầy đủ qua `_validate_jsonrpc_envelope()`.
   - Bắt buộc kiểm tra `protocolVersion == PROTOCOL_VERSION`.
   - Lưu trữ `engine_version` từ Process 1 và đối soát bắt buộc rằng Process 2 phải có cùng `engine_version`. Chỉ cập nhật `self.server_info = dict(p2_ping)` sau khi toàn bộ định danh P2 hợp lệ.
6. **Sổ cái Sự kiện Gia tăng (`self.persistence_facts`):**
   - Khởi tạo ngay từ đầu hàm chuỗi persistence và cập nhật từng bước (`p1_identity`, `p1_save_receipt`, `p1_manifest`, `p1_teardown`, `port_released`, `p2_budget_check`, `p2_spawn`, `p2_identity`, `p2_inspect_pre`, `p2_compile`, `p2_inspect_post`, `p2_teardown`, `quarantine`). Nếu đứt gãy ở bất kỳ bước nào, toàn bộ dữ kiện đã hoàn thành trước đó vẫn được lưu lại trọn vẹn trong báo cáo JSON.
7. **Bảo tồn Nguyên nhân Cốt lõi khi Phát hiện Lệch Số Lượng Tệp Content:**
   - Khi `content_count_match == False`, thông báo drift được nối tiếp vào `blocked_reason` hiện có thay vì ghi đè, bảo toàn nguyên nhân lỗi ban đầu.
8. **Mở rộng Bộ Kiểm thử Mock Lên 68 Ca Kiểm Thử (68/68 PASS):**
   - Bổ sung kiểm thử thực tế `_teardown_child_editor` timeout, từ chối không có context, thiếu ngân sách P2, sai phong bì JSON-RPC P2, sai protocolVersion P2, lệch engine_version P2, và trích xuất sự kiện gia tăng khi P2 thất bại.

### 1.2. Giới hạn & Tuyên bố Không Xác Nhận (Explicit Non-Claims):
- **TUYỆT ĐỐI CHƯA THỰC THI TRÊN TIẾN TRÌNH THẬT HAY GHI TÀI SẢN THẬT:** Đây là bản vá an toàn ở tầng mã nguồn và kiểm thử mock. Không có tiến trình Unreal Editor nào được khởi chạy và không có tệp uasset nào được ghi vào `Content/` thực tế trong nhiệm vụ này.
- **Không khẳng định tính an toàn nguyên tử của Win32 TerminateProcess:** Tiến trình con được thu hồi qua `proc.terminate()` tương ứng với `TerminateProcess` (`rc=1`). Đây là một rủi ro tồn đọng của HĐH Windows và được phản ánh trung thực qua cờ `child_exit_unconfirmed`.
- **Không tuyên bố bytecode serialization:** Thao tác biên dịch trong Process 2 chỉ chứng minh graph nạp từ đĩa có cấu trúc hợp lệ để biên dịch sạch (`compile_healthy: True`).
- **Không tuyên bố GPU / Rasterization:** Toàn bộ phạm vi chỉ giới hạn ở CPU simulation data model.

---

## 2. Chi Tiết Thực Thi Bản Vá An Toàn (Safety Repair 2 Details)

### 2.1. Quản lý Vòng đời & Cờ Dính Thoát Tiến trình Con
```python
def _teardown_child_editor(self) -> tuple[str, int | None, bool]:
    mechanism = "none"
    actual_rc = None
    exit_confirmed = False
    proc = self.child_proc
    if proc:
        try:
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=TERMINATION_WAIT_S)
                    mechanism = "owned_process_terminated (TerminateProcess)"
                    actual_rc = proc.returncode
                    exit_confirmed = True
                except subprocess.TimeoutExpired:
                    proc.kill()
                    try:
                        proc.wait(timeout=KILL_WAIT_S)
                        mechanism = "owned_process_killed (ForcedKill)"
                        actual_rc = proc.returncode
                        exit_confirmed = True
                    except subprocess.TimeoutExpired:
                        mechanism = "kill_wait_timeout_exit_unconfirmed"
                        actual_rc = proc.poll()
                        exit_confirmed = False
                    except OSError:
                        mechanism = "kill_wait_oserror"
                        actual_rc = proc.poll()
                        exit_confirmed = False
                except OSError:
                    mechanism = "terminate_wait_oserror"
                    actual_rc = proc.poll()
                    exit_confirmed = False
            else:
                actual_rc = proc.returncode
                mechanism = "already_exited"
                exit_confirmed = True
        finally:
            if exit_confirmed:
                self.child_proc = None
                self.child_pid = None
            else:
                self.child_exit_unconfirmed = True
    ...
```

### 2.2. Khối Bảo vệ Khẩn cấp trong `run().finally`
```python
if self.scratch_persistence_dir and os.path.exists(self.scratch_persistence_dir):
    if self.child_exit_unconfirmed or (self.child_proc and self.child_proc.poll() is None):
        cleanup_diagnostics.append(
            f"Editor process (PID {self.child_pid}) still running/unconfirmed; refusing to archive {self.scratch_persistence_dir}; evidence retained in Content/"
        )
        test_state = "FAILED"
        exit_code = EXIT_FAILURE
        tier_reached = f"{tier_reached}__EDITOR_ALIVE_CLEANUP_ABORTED"
    elif self.ownership_context is None:
        cleanup_diagnostics.append(
            f"Emergency cleanup aborted: ownership context is None for {self.scratch_persistence_dir}; refusing unvalidated cleanup; evidence retained in Content/"
        )
        test_state = "FAILED"
        exit_code = EXIT_FAILURE
        tier_reached = f"{tier_reached}__EMERGENCY_CLEANUP_NO_CONTEXT"
    else:
        # Validated context cleanup
        archived = archive_sandbox_to_quarantine(self.ownership_context)
```

### 2.3. Kiểm tra Ngân sách Thời gian & Bắt tay P2
```python
# Pre-spawn budget reserve check before Process 2 launch
p2_reserve_required = STARTUP_TIMEOUT_S + REQUEST_TIMEOUT_S  # 120.0s
remaining_budget = self._remaining_timeout_s()
if remaining_budget < p2_reserve_required:
    raise TimeoutError(
        f"Insufficient workflow budget to launch Process 2: {remaining_budget:.1f}s remaining < {p2_reserve_required:.1f}s required reserve"
    )
self.persistence_facts["steps_completed"].append("p2_budget_check")

# P2 Handshake Envelope & Protocol Version
init_res = self._validate_jsonrpc_envelope(init_data, self.rpc_id, "P2 Initialize Protocol")
p2_proto_ver = init_res.get("protocolVersion")
if p2_proto_ver != PROTOCOL_VERSION:
    raise ValueError(f"Process 2 protocolVersion mismatch: expected {PROTOCOL_VERSION!r}, got {p2_proto_ver!r}")

# P2 Engine Version Cross-Check
p1_engine_ver = p1_server_info.get("engine_version")
p2_engine_ver = p2_ping.get("engine_version")
if p1_engine_ver and p2_engine_ver != p1_engine_ver:
    raise ValueError(f"Process 2 engine_version mismatch with Process 1: {p2_engine_ver!r} != {p1_engine_ver!r}")
```

---

## 3. Kết Quả Kiểm Thử Giả Lập An Toàn (Mocked Safety Test Results)

Bộ kiểm thử tại [`Plugins/VFXForge/Tools/MCP/test_native_http_runner_mocked.py`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Tools/MCP/test_native_http_runner_mocked.py) đã được chạy kiểm định đầy đủ:

### 3.1. Chạy tiêu chuẩn (`python -m unittest -b`):
- **Tổng số ca kiểm thử:** **68 tests** (tăng thêm 6 tests mới chuyên sâu về teardown failure, no context, budget reserve, JSON-RPC envelope, protocol version, engine version, và incremental facts).
- **Thời gian thực thi:** 15.565 s
- **Kết quả:** **OK (0 failures, 0 errors)**

### 3.2. Chạy với cờ tối ưu hóa (`python -O`):
- **Mục đích:** Xác nhận không có assertion kiểm tra an toàn nào bị triệt tiêu khi cờ `__debug__` tắt.
- **Thời gian thực thi:** 15.505 s
- **Kết quả:** **68/68 PASS (Mã thoát 0, 100% assertions an toàn duy trì hiệu lực)**

### 3.3. Bảng Tổng Hợp 6 Ca Kiểm Thử An Toàn Mới của Repair 2:
| Tên Ca Kiểm Thử Mới | Trọng Tâm Kiểm Chứng | Kết Quả |
| :--- | :--- | :---: |
| `test_persistence_emergency_cleanup_editor_alive` | Gọi hàm thực tế `_teardown_child_editor` khi gặp timeout, xác nhận giữ lại proc/PID, bật `child_exit_unconfirmed = True`, và outer `finally` chặn dọn dẹp kiểm dịch (`EDITOR_ALIVE_CLEANUP_ABORTED`). | **PASS** |
| `test_persistence_emergency_cleanup_no_context` | Khối `finally` từ chối dọn dẹp mù khi `ownership_context is None`, gắn nhãn `EMERGENCY_CLEANUP_NO_CONTEXT` và giữ nguyên tệp làm bằng chứng. | **PASS** |
| `test_persistence_pre_spawn_budget_reserve_refusal` | Ném `TimeoutError` và chặn mở Process 2 nếu ngân sách thời gian còn lại < 120s (`STARTUP_TIMEOUT_S + REQUEST_TIMEOUT_S`). | **PASS** |
| `test_persistence_chain_p2_envelope_validation` | Thẩm định phong bì JSON-RPC phản hồi bắt tay P2 qua `_validate_jsonrpc_envelope`, từ chối phong bì dị dạng. | **PASS** |
| `test_persistence_chain_p2_protocol_version_mismatch` | Từ chối P2 nếu `protocolVersion != PROTOCOL_VERSION`. | **PASS** |
| `test_persistence_chain_p2_engine_version_mismatch` | Đối soát bắt buộc `engine_version` của Process 2 phải trùng khớp với Process 1. | **PASS** |
| `test_persistence_chain_incremental_facts_on_failure` | Ghi nhận sự kiện gia tăng theo từng bước; khi P2 thất bại, dữ kiện P1 và các bước đã qua vẫn tồn tại nguyên vẹn trong báo cáo. | **PASS** |

---

## 4. Đối Soát Toàn Vẹn Tài Sản Được Bảo Vệ (Protected Hashes & Content Count Audit)

Hệ thống đã thực hiện kiểm định đối soát trực tiếp trên không gian làm việc thực tế:

| Tên Tài Sản / Chỉ Số | Đường Dẫn Thực Tế | SHA-256 Kỳ Vọng | Trạng Thái Đối Soát |
| :--- | :--- | :--- | :---: |
| `NS_Explosion.uasset` | `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset` | `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B` | **Khớp 100% (True)** |
| `L_VFX.umap` | `Content/VFXTest/Maps/L_VFX.umap` | `FA8F087CE68FB817E397D082EA59E1F9EE25173EEAB438EAA6178F29CBD93B07` | **Khớp 100% (True)** |
| `NS_MagneticCore.uasset` | `Content/VFXTest/VFX/NS_MagneticCore.uasset` | `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18` | **Khớp 100% (True)** |
| `NS_RoundtripSystem_1.uasset` | `Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset` | `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595` | **Khớp 100% (True)** |
| `NS_RoundtripSystem_2.uasset` | `Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset` | `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE` | **Khớp 100% (True)** |
| **SimpleSpriteBurst.uasset** | `.../Niagara/Content/DefaultAssets/Templates/Emitters/SimpleSpriteBurst.uasset` | `8376953AF35C71879DE5A178434304865F2AD8A37DCA94F2717649ADF88F750C` | **Khớp 100% (True)** |
| **Dynamic Content File Count** | `D:/01_Work_Projects/ExampleProject/Content/` | **4667 tệp** | **Khớp 100% (4667 == 4667, True)** |

---

## 5. Kết Luận & Bàn Giao Codex Review

1. **Kết quả:** Bản vá an toàn Safety Repair 2 đã hoàn tất toàn bộ các yêu cầu của Codex Decision Brief (`134c3bccb8e2`). Cả 68 bài kiểm thử mock đều vượt qua 100% ở cả 2 chế độ chạy.
2. **Kỷ luật dự án:** Giữ nguyên trạng 4667 tệp Content và 5 tài sản được bảo vệ. Không khởi chạy Unreal Editor thật và không ghi tệp asset nào lên đĩa thật trong nhiệm vụ này.
3. **Bàn giao:** Đã sẵn sàng ứng viên mã nguồn và tài liệu kỹ thuật hoàn chỉnh để Codex thực hiện Source Review cuối cùng.

---

## 6. Kết Quả Thực Thi Thực Tế (Actual Execution Results — FORGE-NIAGARA-PERSISTENCE-EXECUTE-20261007)

- **Thời điểm thực thi:** 2026-10-07 21:15:30 – 21:16:03 (UTC+7)
- **Lệnh thực thi duy nhất được phê duyệt:**
  ```powershell
  python Plugins/VFXForge/Tools/MCP/test_native_http_workflow.py --selector LOCAL_SPACE_PERSISTENCE_HTTP_ROUNDTRIP
  ```
- **File nhật ký (Log):** [`Saved/Logs/ForgeHttpWorkflow_20261007_211531_66665a21.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/ForgeHttpWorkflow_20261007_211531_66665a21.log)
- **File kết quả (Record JSON):** [`Saved/Automation/ForgeHttpWorkflow_20261007_211531_66665a21_record.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/ForgeHttpWorkflow_20261007_211531_66665a21_record.json)

### 6.1. Tiến Trình Thực Thi & Điểm Gãy Chẩn Đoán (Execution Trace & Failure Diagnostic)

1. **Khởi chạy Process 1 (Writer):**
   - Tiến trình con headless editor được spawn thành công với PID 46960.
   - Máy chủ HTTP MCP trên cổng 19090 sẵn sàng sau 20.25s.
   - Bắt tay khởi tạo session thành công: `B3BFBEC84040696A1BEA988826016E74`.
   - `System.ping`: Xác nhận đúng PID 46960, đúng đường dẫn dự án `ExampleProject/`, chạy trên GameThread (`GameThread=True`), phiên bản engine `5.8.3-58210709+++UE5+Release-5.8`.
   - Kiểm tra 403 Origin refusal: Vượt qua (HTTP 403 Forbidden).
   - Kiểm tra hợp đồng Niagara toolset & tái kiểm tra định danh trước ghi (Pre-write identity): Vượt qua.
   - Thử nghiệm tạo scratch system không có analysis_id: Bị máy chủ từ chối chính xác theo mô hình an toàn `[KNOWLEDGE_GATE_REQUIRED]`.
2. **Cổng Cấp Phép Knowledge Gateway (Tier 3 Approval):**
   - Runner gọi chuỗi cấp phép Knowledge: `search_playbook` và `read_playbook_context` hoàn tất thành công.
   - Hàm `_build_diagnostic_analysis` lắp ráp payload visual analysis chứa **4 giả thuyết** (`HYPOTHESIS_CPU_SPRITES`, `HYPOTHESIS_MESH`, `HYPOTHESIS_LOCAL_SPACE_HTTP_ROUNDTRIP`, `HYPOTHESIS_LOCAL_SPACE_PERSISTENCE_HTTP_ROUNDTRIP`).
   - Lệnh gọi tool native C++ `Knowledge.create_visual_analysis` bị từ chối và trả về lỗi:
     ```json
     {
       "success": false,
       "error_code": "ANALYSIS_HYPOTHESIS_COUNT_INVALID",
       "error_message": "hypotheses must contain exactly 2 or 3 competing hypotheses, got 4."
     }
     ```
   - Ngoại lệ bắt được: `Step 'Knowledge.create_visual_analysis': Tool returned result.isError == True`.
   - Trạng thái dừng quy trình: `TIER_3_AUTHORING_PROBE__EXCEPTION`, Mã thoát: `1` (`EXIT_FAILURE`).
3. **Cơ Chế Thu Dọn Vòng Đời Tiến Trình & Hiện Trường:**
   - Hàm `_teardown_child_editor()` gửi tín hiệu terminate tới PID 46960.
   - Tiến trình con thoát thành công: cơ chế `owned_process_terminated (TerminateProcess)`, mã thoát `rc=1` (đây là mã thoát Win32 dự kiến của `TerminateProcess`, không phải graceful exit 0). Cờ xác nhận thoát `exit_confirmed = True`.
   - **Tài nguyên sandbox đĩa:** Do lỗi xảy ra tại bước duyệt Knowledge trước khi vào chuỗi persistence, thư mục sandbox `Content/VFXForge/Tests/Persistence_<guid>/` chưa từng được tạo ra trên đĩa. Không có bất kỳ tệp uasset nào được ghi vào `Content/` và không có tệp nào được tạo trong `Saved/Automation/Quarantine/`.
   - Toàn bộ bằng chứng nhật ký và bản ghi JSON được bảo toàn nguyên vẹn.

### 6.2. Phân Tích Nguyên Nhân Cốt Lõi (Root Cause Analysis)

- **Hợp đồng Native C++:** Công cụ `create_visual_analysis` trong module Knowledge kiểm tra ngặt nghèo số lượng giả thuyết cạnh tranh: bắt buộc nằm trong khoảng $[2, 3]$ (`2 <= Hypotheses.Num() <= 3`).
- **Lỗi Trong Mã Nguồn Runner:** Trong `Plugins/VFXForge/Tools/MCP/test_native_http_workflow.py` (dòng 2530–2637), hàm `_build_diagnostic_analysis` đã bổ sung giả thuyết `LOCAL_SPACE_PERSISTENCE_HTTP_ROUNDTRIP` thành phần tử thứ 4 mà không thực hiện chọn lọc hoặc cắt giảm các giả thuyết khác để duy trì tổng số lượng trong giới hạn cho phép ($2..3$).
- **Nguyên nhân Bộ Mock Không Phát Hiện:** Bộ 68 bài kiểm thử mock (`test_native_http_runner_mocked.py`) đã mock trực tiếp phản hồi của `create_visual_analysis` trả về `draft` thành công mà không thực hiện validation độ dài mảng giả thuyết, dẫn đến khoảng trống kiểm thử giữa mock và runtime thật.
- **Tuân thủ kỷ luật dự án:** Theo đúng chỉ thị của Codex, worker KHÔNG tự ý sửa mã nguồn, KHÔNG tự ý biên dịch lại hay chạy lại; dừng ngay lập tức và báo cáo trung thực dữ kiện thực tế.

### 6.3. Đo Lường Bất Biến Sau Thực Thi (Post-Execution Invariant Integrity)

- **Tổng số lượng tệp thư mục `Content/`:** **4667** (nguyên vẹn 100%, 0 tệp phát sinh, 0 tệp rò rỉ).
- **Mã băm SHA-256 các tài sản được bảo vệ & Engine Template (Khớp 100%):**
  1. `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`:  
     `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B`
  2. `Content/VFXTest/Maps/L_VFX.umap`:  
     `FA8F087CE68FB817E397D082EA59E1F9EE25173EEAB438EAA6178F29CBD93B07` *(Bảo lưu động baseline người dùng)*
  3. `Content/VFXTest/VFX/NS_MagneticCore.uasset`:  
     `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18`
  4. `Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`:  
     `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595`
  5. `Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`:  
     `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE`
  6. `SimpleSpriteBurst.uasset` (Engine Template):  
     `8376953AF35C71879DE5A178434304865F2AD8A37DCA94F2717649ADF88F750C`
- **Trạng thái cổng mạng & tiến trình:** Tiến trình con PID 46960 đã được chấm dứt hoàn toàn. Cổng 19090 đã được giải phóng sạch sẽ.

---

## 7. Kết Quả Tái Thực Thi Thành Công (Successful Retry Execution Results — FORGE-NIAGARA-PERSISTENCE-RETRY-20261007)

- **Thời điểm thực thi:** 2026-10-07 21:39:39 – 21:40:52 (UTC+7)
- **Lệnh thực thi:**
  ```powershell
  python Plugins/VFXForge/Tools/MCP/test_native_http_workflow.py --selector LOCAL_SPACE_PERSISTENCE_HTTP_ROUNDTRIP
  ```
- **File nhật ký P1:** [`Saved/Logs/ForgeHttpWorkflow_20261007_213940_9de18b06.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/ForgeHttpWorkflow_20261007_213940_9de18b06.log)
- **File nhật ký P2:** [`Saved/Logs/ForgeHttpWorkflow_20261007_213940_9de18b06_proc2.log`](file:///D:/01_Work_Projects/ExampleProject/Saved/Logs/ForgeHttpWorkflow_20261007_213940_9de18b06_proc2.log)
- **File kết quả (Record JSON):** [`Saved/Automation/ForgeHttpWorkflow_20261007_213940_9de18b06_record.json`](file:///D:/01_Work_Projects/ExampleProject/Saved/Automation/ForgeHttpWorkflow_20261007_213940_9de18b06_record.json)
- **Trạng thái cuối cùng:** **SUCCESS (Mã thoát: 0)**
- **Tier đạt tới:** **`TIER_4_LOCAL_SPACE_PERSISTENCE_HTTP_ROUNDTRIP_PASSED`**

### 7.1. Tiến Trình Hai Tiến Trình Độc Lập (Two-Process Roundtrip Trace)

1. **Chấp Nhận Cổng Knowledge (Knowledge Gate Acceptance):**
   - Bản vá chọn lọc giả thuyết của Cursor đã khắc phục lỗi mảng: số lượng giả thuyết cạnh tranh được điều chỉnh chính xác trong khoảng $2..3$.
   - `Knowledge.create_visual_analysis` chấp thuận bản nháp: `analysis-9D13D31E403B6316134C93A82C572E85`.
   - `Knowledge.approve_visual_analysis` phê duyệt thành công: `approved_hypothesis_id = "LOCAL_SPACE_PERSISTENCE_HTTP_ROUNDTRIP"`.
2. **Process 1 (Writer — Tạo, Thay Đổi & Ghi Xuống Đĩa):**
   - Định danh P1: PID `39884`, session `DC3EE7514B30B22F191F0982542C5FDB`, server instance `ADF07C224A6D7AB7290830BCFA3343CA`.
   - Tạo sandbox độc quyền: `/Game/VFXForge/Tests/Persistence_8dc45c2193f44ff8b4c64498596ad538/NS_Persistence`.
   - Thêm emitter mẫu engine `SimpleSpriteBurst` (`save_asset=False`).
   - Kiểm tra baseline: `local_space = False`, `sim_target = "CPUSim"`, handle id `2C221B8C460E45C5324DDEA1BE9617EB`.
   - Gọi `set_niagara_emitter_local_space(local_space=True, save_asset=True)`: Biên nhận trả về `saved=True, local_space=True`.
   - Tệp uasset trên đĩa được xác nhận: `NS_Persistence.uasset` (216,918 bytes, SHA-256: `50A36CB4EB44E5338831EA6BB3A3DAB14847286FD61C20A6F7CD5A1AB5CBB09F`). Thăm dò đọc (readability probe) thành công.
   - Thu hồi P1: `owned_process_terminated (TerminateProcess)`, mã thoát `rc=1` (kỳ vọng Win32 TerminateProcess, exit_confirmed=True). Cổng 19090 giải phóng sạch sẽ.
3. **Process 2 (Reader — Nạp Lại Độc Lập Từ Đĩa & Biên Dịch):**
   - Ngân sách thời gian trước P2: Đạt điều kiện dự trữ > 120s.
   - Spawn tiến trình P2 mới: PID `58728` (hoàn toàn khác P1 39884).
   - Định danh P2 mới: session `E6249FE0470FA75F0D99478F17248E04`, server instance `334360584F3A20BFF8F6C2892BF73D1C`, engine version khớp P1 (`5.8.3-58210709+++UE5+Release-5.8`).
   - Nạp lại đối tượng đã lưu từ đĩa (không tạo lại):
     - `p2_inspect_pre`: `local_space = True` (khớp giá trị đã lưu), `sim_target = "CPUSim"`, handle id giữ nguyên `2C221B8C460E45C5324DDEA1BE9617EB`.
   - Biên dịch sạch: `compile_niagara_system(force=False)` thành công sạch sẽ.
   - `p2_inspect_post`: `local_space = True`, `sim_target = "CPUSim"`.
   - Bất biến tệp đĩa: SHA-256 và kích thước của `NS_Persistence.uasset` giữ nguyên 100% trong suốt quá trình P2 kiểm tra và biên dịch (`50A36CB4EB44E5338831EA6BB3A3DAB14847286FD61C20A6F7CD5A1AB5CBB09F`).
   - Thu hồi P2: `owned_process_terminated (TerminateProcess)`, mã thoát `rc=1`, exit_confirmed=True.
4. **Lưu Trữ Kiểm Dịch & Dọn Dẹp Sandbox (Quarantine Archival):**
   - Tệp uasset được sao chép độc quyền vào:  
     `Saved/Automation/Quarantine/Persistence_8dc45c2193f44ff8b4c64498596ad538/NS_Persistence.uasset`.
   - SHA-256 của tệp trong quarantine khớp 100% với manifest: `50A36CB4EB44E5338831EA6BB3A3DAB14847286FD61C20A6F7CD5A1AB5CBB09F`.
   - Tệp nguồn trong `Content/` được gỡ bỏ an toàn (`os.unlink`), thư mục sandbox rỗng được xóa (`os.rmdir`).
   - Xác nhận: Thư mục sandbox `Content/VFXForge/Tests/Persistence_8dc45c2193f44ff8b4c64498596ad538` không còn tồn tại trong `Content/`.

### 7.2. Đối Soát Toàn Vẹn Bất Biến Dự Án Sau Tái Thực Thi (Post-Retry Invariants)

- **Tổng số lượng tệp thư mục `Content/`:** **4667** (100% nguyên vẹn, không có drift hay tệp thừa).
- **Mã băm SHA-256 các tài sản được bảo vệ & Engine Template (Khớp 100%):**
  1. `Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset`:  
     `1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B`
  2. `Content/VFXTest/Maps/L_VFX.umap`:  
     `FA8F087CE68FB817E397D082EA59E1F9EE25173EEAB438EAA6178F29CBD93B07` *(Bảo lưu động baseline người dùng)*
  3. `Content/VFXTest/VFX/NS_MagneticCore.uasset`:  
     `C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18`
  4. `Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset`:  
     `83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595`
  5. `Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset`:  
     `A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE`
  6. `SimpleSpriteBurst.uasset` (Engine Template):  
     `8376953AF35C71879DE5A178434304865F2AD8A37DCA94F2717649ADF88F750C`
- **Trạng thái cổng mạng & tiến trình:** Cả hai tiến trình con P1 (PID 39884) và P2 (PID 58728) đã được thu hồi hoàn toàn. Cổng 19090 tự do.

