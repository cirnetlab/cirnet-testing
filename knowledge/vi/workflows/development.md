# Quy trình phát triển có kiểm chứng

Dùng phạm vi do chủ sở hữu phê duyệt cho từng giai đoạn. Mỗi giai đoạn ghi
trạng thái qua các công cụ DevKit hiện có.

| Giai đoạn | Đầu vào và đầu ra |
| --- | --- |
| Đặc tả | Ghi kết quả người dùng thấy được, ràng buộc và tiêu chí có thể kiểm tra độc lập trong [mẫu đặc tả](../templates/spec.md). Giữ tiêu chí đã duyệt trong khai báo Task Continuity. |
| Chuẩn bị | Xác minh worktree và đầu vào đã ghim, rồi cấp [phiên build](../docs/distribution.md#dùng-lại-phiên-artifact-của-task). Chọn các phép kiểm bị ảnh hưởng và ghi lệnh cùng kết quả mong đợi. |
| Thực thi | Dùng lệnh đã rà soát trong [Task Continuity](../docs/task-continuity.md). Lưu bước tiếp theo và các điều kiện chặn ở checkpoint trước khi đổi giai đoạn hoặc bàn giao. |
| Kiểm chứng | Với một lỗi, tái hiện lỗi gốc, sửa rồi chạy lại đúng phép kiểm. Rà soát diff và toàn bộ nhóm kiểm thử bị ảnh hưởng. Ghi bằng chứng kèm mã thoát và đầu vào thực tế. Quyền nghiệm thu thuộc chủ sở hữu. |

Chỉ chạy giai đoạn có đủ đầu vào và quyền. Khi tiếp tục, dùng checkpoint đã
ghi sau khi kiểm tra lại phạm vi, worktree và bằng chứng cần thiết.

<!-- source: knowledge/en/workflows/development.md -->
<!-- source-sha256: 636219518886254ac9391d08551ab064c942da72e9d02c9044426653b98d8686 -->
