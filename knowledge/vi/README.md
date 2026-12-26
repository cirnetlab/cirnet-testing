# CIRNET Common Rules & Agent Skills Toolkit

Bắt đầu với [baseline độc lập](AGENTS.md) và chỉ dẫn áp dụng của repo đích.
Dùng tiếng Anh cho Agent và tiếng Việt để rà soát. Đọc source của bên sở hữu,
rule và [Skill](skills/README.md) liên quan đến tác vụ.

| Nhu cầu | Đọc |
| --- | --- |
| Chọn context cho tác vụ | [Nạp context](docs/context.md) |
| Chọn kiến trúc, tìm chủ sở hữu và rà soát ưu tiên Lab-First | [Chính sách kiến trúc](policies/architecture.md) · [Định tuyến repository](references/architecture-routing.md) |
| Triển khai, gỡ lỗi, refactor và kiểm chứng trong phạm vi | [Skills thực thi](skills/README.md) · [Kiểm thử](rules/testing.md) |
| Kiểm tra quyền và ràng buộc cụ thể | [Quyền](policies/permissions.md) · [Coding](rules/coding.md) · [Bảo mật](rules/security.md) · [Liên repo](rules/cross-repo.md) |
| So phiên bản, contract và artifact được chọn | [Bằng chứng tương thích](docs/compatibility.md) |
| Xác định ownership file và kiểm tra di chuyển | [Đề xuất tiêu chuẩn tổ chức](rules/repository-organization.md) · [Mẫu bản đồ repository](templates/repository-map.md) |
| Thiết lập client, đóng gói hoặc restore bundle local | [Thiết lập](docs/setup.md) · [Phân phối](docs/distribution.md) |
| Bảo trì tài liệu song ngữ và chạy checker | [Policy tài liệu](policies/documentation.md) · [Kiểm tra](hooks/README.md) |
| Thực hiện một tác vụ từ đặc tả đến kiểm chứng | [Quy trình phát triển có kiểm chứng](workflows/development.md) |
| Soạn chỉ dẫn local hoặc ghi hồ sơ task | [AGENTS local](templates/AGENTS.md) · [Task Continuity](docs/distribution.md#task-continuity) |

Thay đổi candidate nằm trong [changelog](../../CHANGELOG.md).
Bằng chứng sản phẩm có ngày trong [reference](references/README.md).
Dùng [kiểm tra tương thích có trọng tâm](docs/model-compatibility.md) và
[benchmark Candidate một phiên](docs/behavioral-evaluation.md) khi thay đổi mô hình
hoặc ranh giới công cụ.

[Giấy phép](../../LICENSE) · [Thông báo bên thứ ba](../../THIRD_PARTY_NOTICES.md)

<!-- source: knowledge/en/README.md -->
<!-- source-sha256: 392a0051a12aec97543c96aab110fb3b0d1da5788e6b9376ef21293421312815 -->
