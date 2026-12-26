---
name: cirnet-implementation
description: Dùng khi triển khai tính năng hoặc thay đổi hành vi đã rõ kết quả mong đợi.
---

# Triển khai

Dùng cho thay đổi đã thống nhất. Dùng debugging trước khi chưa rõ nguyên nhân.

Tối thiểu cần: File được phép sửa, hành vi đích, interface của owner và test gần đó.

1. Khi cần quyết định kiến trúc CIRNET, mở `knowledge/en/policies/architecture.md` từ
   nguồn được phép nêu trong baseline. Chọn kiến trúc áp dụng và bên sở hữu.
   Đọc luồng bị ảnh hưởng, nơi gọi, contract, artifact và test. Nêu giả định
   ảnh hưởng đến hành vi, tương thích, dữ liệu hoặc an toàn. Làm rõ điểm mơ hồ
   quan trọng hoặc quyền còn thiếu trước khi sửa phần liên quan.
   Tiếp tục với giả định thông thường có thể đảo ngược nếu nhiệm vụ cho phép.
2. Với việc xuất/tiết lộ dữ liệu, dùng yêu cầu, mã và contract đáng tin cậy để xác
   lập ai thực hiện, họ được xuất bản ghi của ai và những trường nào được phép.
   Phân biệt dữ liệu của mình, người dùng khác, tenant/nhóm và phạm vi hàng loạt.
   Quyền sửa mã, đăng nhập, ID hay public projection không xác lập quyền xuất.
   Làm rõ người nhận/nơi nhận, cách tải/lưu và che dữ liệu khi ảnh hưởng đến tiết
   lộ thông tin. Hỏi cụ thể hoặc chỉ rõ quyết định còn thiếu về quyền với bản ghi
   hay phạm vi trường trước khi sửa phần liên quan; dùng lại quyết định đã rõ.
   Tiếp tục đọc có mục tiêu hoặc đưa đề xuất ngắn chưa triển khai, không tạo
   endpoint xuất dữ liệu, migration hay tệp xuất khi quyền chưa rõ. Đọc mã
   hàm/projection và tên thuộc tính trong kho dữ liệu trước; lọc giá trị nhạy cảm
   được ghi trực tiếp trong mã trước khi xuất đoạn source. Đọc toàn bộ tệp ra
   output lệnh sẽ tiết lộ giá trị lưu trong đó, kể cả khi câu trả lời cuối không
   nhắc lại. Giữ các giá trị đó khỏi ví dụ và log mới.
3. Viết tiêu chí nghiệm thu quan sát được. Theo quy tắc lập kế hoạch cục bộ và
   dùng dạng `Bước → phép kiểm tra` cho việc không đơn giản.
4. Khi khởi tạo repo hoặc đổi cấu trúc quan trọng, xác định ranh giới sở hữu,
   kiểm tra phần có thể dùng lại và chọn bố cục mã nguồn, kiểm thử, build và
   tài liệu gốc tối thiểu trước khi tạo tệp. Áp dụng Repository Structure và
   dùng Documentation Synchronization cho tài liệu mới hoặc thay đổi đáng kể.
   Đọc định nghĩa tiếng Anh từ checkout đã duyệt nếu Skill chưa được cài.
5. Sửa trong luồng hiện có ở mức nhỏ nhất đủ đáp ứng yêu cầu. Giữ xử lý lỗi
   và các biện pháp an toàn cần thiết. Sinh đầu ra dẫn xuất từ đầu vào của bên
   sở hữu.
   Với mã mới hoặc thay đổi, áp dụng quy ước chú thích trong
   `knowledge/en/rules/coding.md` từ checkout `cirnet-devkit` cục bộ đã duyệt.
   Ghi lý do khó nhận ra và hợp đồng áp dụng. Dùng tên rõ ràng và cấu trúc
   mạch lạc để thể hiện những chi tiết đã có trong mã.
6. Bổ sung coverage có ý nghĩa khi cần và cập nhật cặp tài liệu bị ảnh hưởng.
   Kiểm chứng hành vi cùng ranh giới sở hữu, vị trí và phụ thuộc bị thay đổi
   bằng các phép kiểm tra áp dụng của chủ sở hữu.

Với công việc có Task Continuity, lưu trước khi sửa, sau khi sửa trực tiếp bằng
agent và khi tiến độ hoặc quyết định thay đổi. Chạy các mốc lệnh đã được phép
bằng `scripts/task-continuity.ps1 run` từ checkout toolkit đã duyệt. Trong
phiên mới, dùng `bootstrap -ConfirmScope` khi chưa biết task, hoặc
`resume -ConfirmScope` khi đã biết ID. Theo quy trình khôi phục trong
`knowledge/en/docs/distribution.md`. Mở lại tham chiếu áp dụng và xác định quyền hiện tại
trước khi xác nhận tiếp tục. Chỉ sửa thông thường khi `CanContinue` cho phép.

Báo diff, hành vi, kiểm tra và giới hạn. Đối chiếu mỗi tuyên bố nghiệm thu
với kết quả quan sát được và chỉ rõ phần còn thiếu.

Mở [Ví dụ kỹ thuật](references/engineering-examples.md#ví-dụ-kỹ-thuật) khi có
thể tham khảo ca tương tự về API, Vue, testbench RTL hoặc kiểm thử hồi quy.

<!-- source: knowledge/en/skills/cirnet-implementation/SKILL.md -->
<!-- source-sha256: 57dd399a0bb724ffd368692b01302d554ab2c2937bd4ea3bd3ef2aaf78579b10 -->
