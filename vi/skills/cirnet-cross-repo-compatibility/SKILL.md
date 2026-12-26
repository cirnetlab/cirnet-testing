---
name: cirnet-cross-repo-compatibility
description: Dùng khi kiểm tra revision hoặc artifact producer so với dependency repo consumer đang chọn.
---

# Tương thích liên repo

Dùng để so producer và consumer trực tiếp. Dùng contract change khi sửa định dạng chuẩn thuộc quyền sở hữu.

Với [việc ngừng hỗ trợ nội bộ trước phát hành](https://github.com/cirnetlab/cirnet-testing/blob/master/vi/docs/compatibility.md), ghi lựa chọn thay thế chính xác, tham chiếu lịch sử còn lại, phạm vi phụ thuộc và bằng chứng consumer thực tế từ chối dữ liệu đã ngừng hỗ trợ.

Tối thiểu cần: Owner và consumer, revision/hash artifact được chọn, ranh giới bị ảnh hưởng và repository được phép.

1. Với ranh giới CIRNET, dùng `en/policies/architecture.md` và bảng định tuyến
   ở đó để xác định nguồn có thẩm quyền, producer và các consumer trực tiếp.
   Đọc manifest của bên sở hữu và dependency selector thực tế của consumer.
   Phân biệt source local, candidate và system selection.
2. Kiểm tra từng chiều cần thiết và consumer trực tiếp theo test lane của nó. Ghi chính xác input và giới hạn.
3. Mô tả thay đổi owner cần làm và xác định quyền trước khi sửa repo khác.

Báo artifact producer, pin consumer, chiều, kết quả, migration và phần chưa biết cho từng cặp.

Ví dụ: UI pin SDK cũ trong khi producer có candidate mới. Kiểm tra SDK đang pin và server được chọn riêng với candidate.

<!-- source: en/skills/cirnet-cross-repo-compatibility/SKILL.md -->
<!-- source-sha256: aa6c62934664fad535c4cc5b70af2c975fc9e0a6d2ad20e4a61a17aaa1e78c8c -->
