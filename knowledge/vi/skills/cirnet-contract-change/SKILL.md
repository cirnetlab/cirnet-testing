---
name: cirnet-contract-change
description: Dùng khi đổi schema chuẩn, serialization, protocol hoặc ABI do producer sở hữu.
---

# Thay đổi contract

Dùng cho thay đổi dữ liệu hoặc wire của producer. Dùng API compatibility cho semantics operation HTTP.

Áp dụng chính sách ngừng hỗ trợ nội bộ trước phát hành tại `knowledge/vi/docs/compatibility.md` trong checkout `cirnet-devkit` đã duyệt khi chủ sở hữu chọn một phiên bản thay thế. Giữ cấu trúc chuẩn và các khả năng cần thiết. Kiểm thử việc từ chối qua reader và bộ chọn đã ngừng hỗ trợ.

Tối thiểu cần: Nguồn chuẩn và owner, định dạng hiện tại và đề xuất, reader/writer được chọn và lệnh codegen.

1. Với contract CIRNET, dùng `knowledge/en/policies/architecture.md` và bảng định tuyến
   ở đó để xác định nguồn có thẩm quyền và repo sở hữu. Đọc schema chuẩn và
   chính xác các phiên bản được chọn trước khi lập kế hoạch.
2. So encoding, giới hạn, định danh field/enum, byte order, đơn vị và ABI layout khi áp dụng.
3. Kiểm tra reader/writer cũ và mới, dữ liệu lỗi và fixture lưu theo các chiều cần thiết. Sinh binding từ nguồn owner.
4. Ghi version, deprecation, migration dữ liệu và giới hạn rollback. Phối hợp thay đổi owner trong phạm vi được phép.

Báo revision contract, output sinh tự động, các chiều đã so, kết quả và chứng cứ thiếu.

Ví dụ: Giá trị enum mới tới reader cũ nghiêm ngặt. Kiểm tra luồng fallback/từ chối thật trước khi đổi phiên bản producer.

<!-- source: knowledge/en/skills/cirnet-contract-change/SKILL.md -->
<!-- source-sha256: 3df9a38b201ac84ecad6252e8752042f5b90e19cf83f28148c4310f98e52fbba -->
