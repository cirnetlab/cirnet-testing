---
name: cirnet-cross-repo-compatibility
description: Dùng khi kiểm tra revision hoặc artifact producer so với dependency repo consumer đang chọn.
---

# Tương thích liên repo

Dùng để so producer và consumer trực tiếp. Dùng contract change khi sửa định dạng chuẩn thuộc quyền sở hữu.

Khi ngừng hỗ trợ nội bộ trước phát hành, áp dụng `knowledge/vi/docs/compatibility.md` trong checkout `cirnet-devkit` đã duyệt và ghi lựa chọn thay thế chính xác, tham chiếu lịch sử còn lại, phạm vi phụ thuộc và bằng chứng consumer thực tế từ chối dữ liệu đã ngừng hỗ trợ.

Tối thiểu cần: Owner và consumer, revision/hash artifact được chọn, ranh giới bị ảnh hưởng và repository được phép.

1. Với ranh giới CIRNET, dùng `knowledge/en/policies/architecture.md` và bảng định tuyến
   ở đó để xác định nguồn có thẩm quyền, producer và các consumer trực tiếp.
   Dùng liên kết đã xác minh trong Danh mục kho mã và đường dẫn tương đối
   của từng kho để đọc manifest của chủ sở hữu và bộ chọn phụ thuộc thực tế
   của consumer. Phân biệt nguồn cục bộ, candidate và lựa chọn hệ thống.
2. Kiểm tra từng chiều cần thiết và consumer trực tiếp theo test lane của nó. Ghi chính xác input và giới hạn.
3. Mô tả thay đổi owner cần làm và xác định quyền trước khi sửa repo khác.

Báo artifact producer, pin consumer, chiều, kết quả, migration và phần chưa biết cho từng cặp.

Ví dụ: UI pin SDK cũ trong khi producer có candidate mới. Kiểm tra SDK đang pin và server được chọn riêng với candidate.

<!-- source: knowledge/en/skills/cirnet-cross-repo-compatibility/SKILL.md -->
<!-- source-sha256: 0f647346a68d285f62ba5f7567afc7d7db77a8525b185e0c0f9ea4747a7f7c7d -->
