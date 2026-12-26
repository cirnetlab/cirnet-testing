# Mẫu chỉ dẫn cục bộ cho repository

Đây chỉ là mẫu: rà soát và điều chỉnh các gợi ý này trước khi dùng. Gộp các mục hữu
ích vào chỉ dẫn hiện có; không bao giờ thay thế `AGENTS.md` của repository một cách
mù quáng. Bỏ gợi ý không áp dụng. Giữ hành vi chung trong bộ quy tắc nền tảng dùng chung.

## Định danh và quyền sở hữu

Nêu định danh, mục đích, chủ sở hữu, giao diện thuộc quyền sở hữu và nguồn
chuẩn upstream của repository. Chỉ rõ đường dẫn được bảo vệ hoặc sinh tự động và lệnh chịu trách nhiệm
sinh chúng.

## Kiến trúc, bố cục và lệnh

Liên kết kiến trúc chung áp dụng, tiêu chuẩn tổ chức repository và chỉ dẫn
thư mục con. Ghi rõ cách phiên agent mới tìm được checkout dùng chung đã
duyệt. Xác định vị trí đã duyệt của mã nguồn, kiểm thử, cấu hình và
tài liệu cùng chủ sở hữu. Cung cấp lệnh thiết lập, build và kiểm thử gốc,
thư mục làm việc và điều kiện tiên quyết cho từng luồng. Xác định đầu vào,
đầu ra sinh tự động, chủ sở hữu và vị trí cấp phát đầu ra kiểm thử. Giữ
bằng chứng trước đây.

## Quy trình cục bộ

Nêu khi nào bắt buộc có plan/spec và vị trí chính xác của chúng trong repository.
Mô tả quy ước tài liệu/bản dịch và các bước xác minh bắt buộc.
Với tài liệu song ngữ, chỉ rõ nguồn tiếng Anh và đường dẫn tiếng Việt tương ứng,
bước kiểm tra đồng bộ và cập nhật bắt buộc trước khi báo hoàn tất.
Tách quyền phát hành, triển khai và vận hành vật lý khỏi quyền viết mã.

## Giới hạn bằng chứng

Phân biệt đầu vào của bản phát hành ứng viên với bản được chọn và nêu các năng lực
không sẵn có. Trỏ đến thông tin thực tế do chủ sở hữu duy trì; tránh sao chép thông
tin từ bên sử dụng hoặc dữ liệu lịch sử.

Dùng [bản đồ repository](repository-map.md) cho chi tiết khi task cần đọc thêm.

<!-- source: knowledge/en/templates/AGENTS.md -->
<!-- source-sha256: 96ae54c63ff86fd07af7f1864469eaf19b2e6ea6e15e01c4ef067100ec18fe73 -->
