# Bằng chứng tương thích

Chọn miền trước khi đề xuất phiên bản. Toolkit, package/library, API công khai,
schema, protocol, SDK sinh tự động, firmware/board profile và system release
selection có owner và phiên bản riêng. Đọc selector thật của consumer và nguồn
chuẩn producer. Một số phép kiểm tra cần cả hai chiều writer/reader hoặc sender/receiver.

| Ranh giới | Đọc skill | Xem xét |
| --- | --- | --- |
| HTTP client thấy hoặc SDK công khai | [Tương thích API](../skills/cirnet-api-compatibility/SKILL.md) | Request, response, default, lỗi, auth và hành vi SDK |
| Dữ liệu chuẩn, wire format hoặc ABI | [Thay đổi contract](../skills/cirnet-contract-change/SKILL.md) | Encoding, định danh, độ dài, reader cũ, binding sinh tự động |
| Artifact producer và pin consumer | [Tương thích liên repo](../skills/cirnet-cross-repo-compatibility/SKILL.md) | Revision chính xác, input được chọn và test lane cần thiết |
| Đề xuất version và migration người dùng | [Release và changelog](../skills/cirnet-release-changelog/SKILL.md) | Policy version của owner, tác động breaking và giới hạn khôi phục |

Phân loại riêng source, wire, dữ liệu lưu và hành vi. Ghi bằng chứng trong
[ma trận](../templates/compatibility-matrix.md) tại vị trí owner cho phép.
Field mới tùy chọn vẫn có thể làm validator nghiêm ngặt lỗi. Ghi migration dữ liệu
hoặc bước không thể đảo ngược trước khi đề nghị rollback. Trạng thái release đến
từ system owner và artifact đang được chọn.

## Ngừng hỗ trợ trước khi phát hành nội bộ

**Một phiên bản chuẩn duy nhất – Không hỗ trợ runtime cho phiên bản cũ** áp
dụng khi chủ sở hữu phê duyệt thay thế một contract do CIRNET sở hữu trong giai
đoạn phát triển nội bộ trước khi phát hành. Ghi chính xác lựa chọn chuẩn của
producer và consumer. Giữ miền phiên bản riêng của từng contract độc lập.

- Kiểm kê reader, writer, codec, adapter, migration, thao tác API, artifact
  sinh tự động, đóng gói, bên gọi trực tiếp và dữ liệu đã lưu trước khi ngừng
  hỗ trợ. Ánh xạ mỗi khả năng được giữ sang triển khai chuẩn và bảo toàn ngữ
  nghĩa wire hiện có trong phiên bản đã chọn.
- Gỡ đăng ký, bộ chọn và đường tương thích đã lỗi thời. Kiểm thử từ chối dữ
  liệu cũ trước khi sửa, thực thi hoặc công bố, kể cả phiên bản trộn và trường
  hợp đưa tài liệu đã ngừng hỗ trợ qua đường opaque. Kiểm tra hành vi được
  giữ bằng artifact producer và consumer thực tế đã chọn. Giữ nội dung
  opaque hợp lệ, định dạng tương lai chưa biết và các miền phiên bản độc lập.
- Giữ dữ liệu gốc và tham chiếu phục hồi đã kiểm chứng. Việc chuyển đổi cần
  phê duyệt riêng và quy trình ngoại tuyến dùng công cụ lịch sử đã ghim.
  Ghi nhận vướng mắc về dữ liệu, phát hành và điều kiện an toàn độc lập.
  Snapshot lịch sử và fixture kiểm thử từ chối có thể giữ định danh gốc.

Các bản đã phát hành ra bên ngoài tiếp tục theo chính sách tương thích hiện
hành. Thay đổi chính sách đó cần quyết định riêng của chủ sở hữu.

<!-- source: knowledge/en/docs/compatibility.md -->
<!-- source-sha256: 7fe32258a1b5d0b7d0845714e97f543582f946bc2f7b01b1f72e53b5016f9630 -->
