---
name: cirnet-release-changelog
description: Dùng khi đề xuất phiên bản hoặc chuẩn bị changelog, bước nâng cấp và rollback cho candidate.
---

# Release và changelog

Dùng để chuẩn bị release. Dùng implementation khi task chỉ sửa code.
Phát hành cần quyền riêng.

Khi ngừng hỗ trợ nội bộ trước phát hành, áp dụng `vi/docs/compatibility.md` trong checkout `cirnet-testing` đã duyệt và ghi quyết định của chủ sở hữu, lựa chọn chuẩn, hành vi runtime đã ngừng và phục hồi dữ liệu được phê duyệt riêng. Áp dụng chính sách tương thích hiện hành cho các bản đã phát hành ra bên ngoài.

Tối thiểu cần: Phiên bản đã phát hành gần nhất, policy owner, thay đổi người dùng thấy, artifact đã kiểm tra và giới hạn.

1. Phân loại tác động người dùng và miền phiên bản bị ảnh hưởng. Đề xuất tăng version theo policy owner.
2. Mô tả thay đổi, phần breaking, bước migration và rủi ro rollback. Giữ lịch sử đã phát hành và dữ kiện release được chọn.
3. Ghi revision/artifact đã thử, trạng thái candidate và kiểm tra release/nền tảng chưa chạy.

Duy trì tệp tiếng Anh theo phiên bản chính trong `docs/changelogs/`. Dùng chỉ
mục ở thư mục gốc và thư mục changelog để điều hướng. Dùng Unreleased và phiên
bản Semantic Versioning đầy đủ với ngày công bố hoặc trạng thái có bằng chứng.
Xem chính sách tài liệu trong checkout Rules đã duyệt.

Cung cấp đề xuất version, changelog và ghi chú nâng cấp/rollback kèm giới hạn kiểm chứng.

Ví dụ: Tên skill đổi. Liệt kê tên cũ/mới và migration an toàn cho bản cài chưa rõ ownership. Việc tạo tag thuộc thao tác release được phép.

<!-- source: en/skills/cirnet-release-changelog/SKILL.md -->
<!-- source-sha256: 6e7506809a13b2d5ece8183f5dc9eb2896bbe97f46070682219a6de4b4563de8 -->
