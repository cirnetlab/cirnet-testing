# Nguyên tắc giao diện không gian làm việc kỹ thuật

Áp dụng quy tắc này cho editor kỹ thuật và workbench tương tác. Chọn biểu
mẫu, bảng hoặc dashboard khi phù hợp với các tác vụ như đăng nhập, tài
khoản, LMS, lập lịch và quản trị.

## Các bất biến thiết kế

1. **Vùng làm việc chính.** Dành vùng thao tác chính cho mạch, sơ đồ, mô
   hình, mã, đồ thị hoặc dữ liệu thí nghiệm đang xử lý. Trong editor mạch
   CIRNET-Interface, giữ viewport 3D tương tác làm vùng chỉnh sửa chính.
2. **Quyền sở hữu theo miền.** Tuân theo chỉ dẫn, mã nguồn và contract của
   chủ sở hữu sản phẩm trong phạm vi [kiến trúc CIRNET](../policies/architecture.md)
   áp dụng. Trong CIRNET-Interface, `SingleWorkspaceShell` chứa workspace,
   các lệnh `CircuitGraph` quản lý kết nối điện, chỉnh sửa tài liệu và lịch sử,
   còn scene Three.js hiển thị đồ thị. Chỉ xác định kết nối điện dựa trên
   ngữ nghĩa đồ thị. Chuyển động camera, giao cắt trên hình và trạng thái
   panel thuộc phần hiển thị.
3. **Điều khiển theo ngữ cảnh.** Sắp xếp thuộc tính và lệnh theo đối tượng,
   vùng chọn, chế độ và tác vụ hiện tại. Xác định mỗi vùng lớn hỗ trợ công
   việc nào. Dùng cây đối tượng, inspector, thanh công cụ, panel tác vụ,
   lịch sử và gizmo khi có ích. Ưu tiên panel gọn hoặc thích ứng để vùng
   làm việc chính và phản hồi quan trọng luôn dễ tiếp cận.
4. **Chỉnh sửa có thể hoàn tác.** Giữ các thao tác chọn, chọn nhiều, hủy,
   xác nhận, hoàn tác/làm lại và xử lý thay đổi chưa lưu mà sản phẩm hỗ trợ.
   Hiển thị chế độ hiện hành và bản xem trước tách khỏi trạng thái tài liệu
   đã xác lập.
5. **Phản hồi kỹ thuật.** Phân biệt các trạng thái đã yêu cầu, đang chờ, đã
   chấp nhận, đã áp dụng, thất bại, không khả dụng và đã đo khi phù hợp.
   Dựa vào contract và bằng chứng vận hành của chủ sở hữu để xác định khả
   năng, mức sẵn sàng, kết quả và xác nhận Run/Stop. Với thao tác Lab, giữ
   quyền cấp phép phần cứng ở Remote và Hardware. Hiển thị đơn vị, dải đo,
   nguồn gốc và độ bất định của phép đo khi có liên quan.
6. **Nhận diện trực quan.** Dùng mật độ, kiểu chữ, thứ bậc, tương phản và
   biểu tượng để thông tin kỹ thuật dễ đọc và thao tác chính xác. Chọn
   thành phần và chủ đề giao diện theo lợi ích cho tác vụ. Giữ nhận diện
   riêng của CIRNET. Tham khảo các mẫu tương tác chung từ công cụ khác.
7. **Khả dụng và hiệu năng.** Giữ khả năng thao tác bằng bàn phím và thiết
   bị trỏ, chỉ báo focus, lệnh dễ tìm, nhãn rõ nghĩa, hành vi khi đổi kích
   thước, vòng đời đồ họa và trạng thái đang tải, lỗi hoặc không hỗ trợ.

## Ngôn ngữ thiết kế kỹ thuật CIRNET

Ưu tiên hiển thị mạch, schematic hoặc đối tượng đang làm việc. Dùng xanh navy
đậm cho khung ứng dụng, cyan cho nhận diện CIRNET, xanh xám sáng cho bề mặt
workbench và xanh dương cho lệnh, focus và lựa chọn. Áp dụng giao diện này
cho trình chỉnh sửa kỹ thuật. Dùng token theo ý nghĩa cho bề mặt, chữ, mật độ,
điều khiển, đường phân chia và phản hồi. Phân biệt focus bàn phím với lựa chọn.
Dùng kiểu chữ ngoại tuyến gọn, hỗ trợ tiếng Việt và chữ số đều chiều rộng khi
hiển thị số đo. Phân biệt lỗi, cảnh báo, không khả dụng và thao tác đã xác nhận
bằng cả chữ và màu.

Giữ header, nhóm Ribbon, công cụ và thanh trạng thái nhất quán. Project Explorer
phản ánh đối tượng và lựa chọn thực tế. PropertyManager phản ánh các thuộc tính
được hỗ trợ và cách chỉnh sửa thực tế. Dùng một định danh biểu tượng cho mỗi
lệnh. Dùng lại biểu tượng chung có giấy phép và nét SVG kỹ thuật gốc. Giữ kích
thước, nét, căn chỉnh, nhãn truy cập và phản hồi nhất quán. Bảo toàn nguồn gốc
tài sản. Dùng hình tham chiếu làm đầu vào thiết kế.

Mỗi panel có cách ẩn và hiện lại độc lập, dễ tìm. Focus Mode khôi phục bố cục cũ
và giữ mạch, lựa chọn, camera cùng trạng thái chưa lưu. Ở chiều rộng nhỏ, giữ
viewport thao tác được và có thể gọi lại lệnh bằng bàn phím. Phân biệt mô phỏng,
bằng chứng đo và quyền thao tác vật lý. Sản phẩm sở hữu token cụ thể và hành vi
component. Chỉ triển khai chỉnh sửa schematic qua mô hình sản phẩm đã được duyệt.

## Phạm vi nghiệm thu

Thử ít nhất một tác vụ đại diện trên vùng làm việc chính đã xác định. Chọn
đối tượng, vào chế độ tương ứng rồi dùng lệnh theo ngữ cảnh hoặc điều khiển
thuộc tính. Với các thao tác được hỗ trợ, xác minh bản xem trước phản ánh
chỉnh sửa đang chờ, thao tác hủy giữ trạng thái tài liệu trước đó, còn xác
lập chỉnh sửa và hoàn tác/làm lại giữ tài liệu và scene nhất quán. Khi lưu,
xác minh revision đã được xác nhận và trạng thái lưu qua các phép kiểm do
chủ sở hữu hỗ trợ.

Thử các thao tác liên quan bằng bàn phím và thiết bị trỏ, rồi xác minh có thể
trả focus về vùng làm việc. Khi mở panel, xác minh vùng thao tác vẫn dùng
được hoặc chỉ ra cách người dùng lấy lại quyền thao tác. Thử các trạng thái
lỗi và không khả dụng liên quan, rồi kiểm tra phản hồi khớp kết quả thực tế.
Xác nhận tác vụ thành công qua tương tác quan sát được và dùng ảnh chụp để
rà soát phần hiển thị. Dùng bằng chứng trên trình duyệt thật khi có quyền
và điều kiện. Giữ các phép kiểm chức năng cùng ranh giới an toàn của chủ sở hữu.

Dùng [Skill giao diện không gian làm việc kỹ thuật](../skills/cirnet-engineering-workspace-ui/SKILL.md)
cho quy trình triển khai và rà soát.

<!-- source: knowledge/en/rules/engineering-workspace-ui.md -->
<!-- source-sha256: a77671f3dd24889b54d15d20aff7b45b6cd6976eb4ca8e289517364a79b618c1 -->
