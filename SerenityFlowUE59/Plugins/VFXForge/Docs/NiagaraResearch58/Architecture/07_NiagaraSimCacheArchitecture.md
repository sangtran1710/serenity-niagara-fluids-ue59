> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Kiến Trúc Niagara SimCache: Record, Playback & Ranh Giới (UE 5.8)

> **Tài liệu Kỹ thuật Phân tích Kiến trúc Niagara UE 5.8 (Architectural Synthesis)**  
> **Dự án kiểm chứng:** `ExampleProject` | **Unreal Engine:** `5.8.3`  
> **Ranh giới thẩm định:** `runtime_verified = 0`, `visually_reviewed = 0` (Phân tích mã nguồn C++, các capability được ghi nhận là *chưa inspect live* do không tìm kiếm toàn diện sample)

Tính năng **Niagara SimCache** (`UNiagaraSimCache`) lưu trữ trạng thái mô phỏng tĩnh. Dữ liệu Cache phân tách rạch ròi giữa **System Data**, **Emitter Data**, **Particle Data** và **Custom DI Storage**. Một file Cache Asset có thể đọc lại (Playback) từ nhiều nguồn nhưng quá trình phát lại vẫn tiêu tốn chi phí render, upload lên VRAM và đọc bộ nhớ (không phải là chi phí bằng 0).

---

## 1. Khung Ghi (Record Flow) & Cảnh Báo Synchronous Stall

Quy trình ghi tuân thủ vòng đời: `BeginWrite` $\to$ `WriteFrame` $\to$ `EndWrite`. Cache không bị đóng băng vĩnh viễn sau `EndWrite`: `BeginWrite` khởi tạo lại dữ liệu (`NiagaraSimCache.cpp:346`, `CacheFrames.Empty()`); nối thêm dùng `BeginAppend` (`cpp:534`) và phải thỏa các điều kiện tương thích của hàm đó.

- **Completion Constraint:** Hàm `EndWrite()` (`NiagaraSimCache.cpp:789`) gọi `check(PendingCommandsInFlight == 0);`. Điều này có nghĩa engine **không tự động đợi (wait) hay sử dụng callback** bên trong hàm. Hệ thống gọi (caller) bắt buộc phải đảm bảo mọi lệnh GPU đã hoàn tất trước khi kết thúc chu trình ghi.
- **Ranh Giới Caching Của Data Interfaces (RT2D):** Một Data Interface có thể tự định nghĩa việc lưu trữ bằng cách thực thi `INiagaraSimCacheCustomStorageInterface`. 
  - Đối chiếu `NiagaraDataInterfaceRenderTarget2D.cpp:616-685`, quá trình `SimCacheWriteFrame` sinh ra một `ENQUEUE_RENDER_COMMAND` và ép buộc chép pixel payload về RAM thông qua `FRHIGPUTextureReadback`.
  - **Cảnh báo chí mạng:** Đường dẫn này gọi `SubmitAndBlockUntilGPUIdle` và `FlushRenderingCommands`. Đây là một điểm **Synchronous Stall** (chặn luồng đồng bộ) nghiêm trọng lên GPU, không phải quá trình đọc bất đồng bộ (async) nền. Việc bắt hình RT2D độ phân giải lớn có thể làm treo khung hình ứng dụng trong tích tắc.

---

## 2. Khung Đọc (Playback Flow) & Tính Tương Thích

Cần phân biệt cơ chế Playback ghi đè toàn bộ hệ thống bằng Component (`SetSimCache`) với việc trích xuất dữ liệu mẫu cục bộ qua DI `SimCacheReader`.
- **Nội suy (Interpolation):** Phải được kích hoạt có chủ ý và bị giới hạn bởi thuộc tính (mapping limits/types).
- **Kiểm tra tương thích (`CanRead`):** Mã nguồn `NiagaraSimCache.cpp:899` thực hiện kiểm tra ngặt nghèo trước khi đồng ý cho Playback. Engine kiểm tra: System Asset gốc có khớp không (`SoftNiagaraSystem.Get()`), Component đã sẵn sàng chưa (`IsReadyToRun()`), số lượng Emitter, Layout Mapping, và `SimTarget` (CPU/GPU). 

---

## Phụ Lục: Source Evidence (Trích Dẫn C++)

| Hạng mục (Claim) | Nguồn (Source File : Line : Symbol) | Ghi chú |
|---|---|---|
| Bắt buộc hoàn tất GPU Command | `NiagaraSimCache.cpp:789` | `check(PendingCommandsInFlight == 0)` trong `EndWrite` |
| Rào chắn tương thích đọc | `NiagaraSimCache.cpp:899` | Kiểm tra System, Emitter Count, SimTarget trong `CanRead` |
| Interface lưu trữ DI Cache | `INiagaraSimCacheCustomStorageInterface` | Interface chuẩn để DI tự định nghĩa payload |
| Synchronous Stall Capture RT2D | `NiagaraDataInterfaceRenderTarget2D.cpp:616-685` | Lệnh `SubmitAndBlockUntilGPUIdle` khi đọc pixel payload |
