---
title: "Niagara Simulation Stage: Debug và Guardrail"
brain_core_id: "simulation-stage"
trust_level: "community_crosschecked"
source_grade: "A+C"
engine_versions: ["UE5"]
mutation_policy: "approval_inspect_version_checkpoint"
reviewed: true
editor_verified: false
last_reviewed: "2026-07-31"
official_source: "https://dev.epicgames.com/documentation/unreal-engine/niagara-simulation-stages"
---

# Niagara Simulation Stage: Debug và Guardrail

## Ý chính

Simulation Stage chạy compute work trên GPU và phù hợp với grid, neighbor interaction hoặc nhiều iteration. Chi phí có thể tăng rất nhanh theo resolution, particle count và số vòng lặp. Bài Qiita gốc dùng UE4.26 khi tính năng còn experimental, nên chỉ giữ các nguyên tắc debug còn hợp lý và không coi tên UI cũ là chuẩn hiện tại.

## Khi nào dùng

- Mô phỏng Grid2D/Grid3D, fluid hoặc particle interaction cần GPU.
- Cần chạy một stage nhiều iteration độc lập với Particle Update thông thường.

## Khi không nên dùng

- Chỉ cần math per-particle đơn giản trong Particle Update.
- Không có budget GPU, bounds và giới hạn iteration rõ ràng.

## Cách làm trong Unreal/Niagara/Material

- Bắt đầu với resolution, particle count và iteration nhỏ.
- Dùng biến `Local` để chụp giá trị cũ trước khi ghi nhiều output liên quan.
- Phát triển Custom HLSL trong Scratch Pad, kiểm tra compile rồi mới chuyển thành module dùng chung.
- Mở generated code để định vị dòng HLSL lỗi; không chỉ tin thông báo tổng quát của stack.
- Debug Grid bằng Render Target hoặc visualization riêng, không đưa readback GPU→CPU vào runtime nếu không cần.
- Profile GPU sau mỗi lần tăng resolution hoặc iteration.

## Lỗi thường gặp

- **Triệu chứng:** Editor treo hoặc GPU timeout.
- **Nguyên nhân:** Iteration/resolution tăng ngoài budget.
- **Cách debug:** Giảm từng trục, đo lại GPU time và đặt hard limit cho input.

- **Triệu chứng:** Giá trị lịch sử không ổn định.
- **Nguyên nhân:** Đọc và ghi nhiều pin trên cùng Parameter Map Set với giả định sai về thứ tự.
- **Cách debug:** Chụp input sang biến local rồi mới ghi output.

## Ví dụ production

Một shockwave dùng Grid2D chỉ cần vùng 128×128 và vài iteration quanh tâm va chạm. Clamp resolution theo scalability tier và tắt simulation khi bounds không còn trong view.

## Liên kết liên quan

- [[01_Niagara_Execution_Model]]
- [[03_Niagara_Namespace_Scope_and_Lifetime]]
- Source: [Qiita — Simulation Stage Tips, @marv_kurushimay](https://qiita.com/marv_kurushimay/items/1dc485762c06bdef1c75)
- Epic: [Niagara Simulation Stages](https://dev.epicgames.com/documentation/en-us/unreal-engine/niagara-simulation-stages)
