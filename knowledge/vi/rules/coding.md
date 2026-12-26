# Chọn cách triển khai nhỏ nhất nhưng nhất quán

Dùng phần bổ trợ này cho quyết định thiết kế hoặc tái cấu trúc sau khi đọc mã bị
ảnh hưởng và [bộ quy tắc nền tảng](../AGENTS.md).

- Lần theo đầu vào qua ranh giới hiện có đến đầu ra. Đọc nơi gọi trực tiếp,
  contract và test để giải quyết điểm chưa rõ. Nêu các giả định ảnh hưởng đến
  tương thích, dữ liệu hoặc an toàn. Nếu vẫn còn cách hiểu hợp lý cho kết quả
  khác biệt đáng kể, tóm tắt các đánh đổi và hỏi về quyết định chưa rõ. Với chi
  tiết thông thường, nêu giả định có thể đảo ngược rồi tiếp tục.
- Ưu tiên mở rộng luồng đã có trước khi thêm nguồn dữ liệu chuẩn thứ hai. Dùng
  helper nhỏ nếu đủ đáp ứng yêu cầu. Khi thêm phụ thuộc, cấu hình hoặc điểm mở
  rộng, căn cứ vào nhu cầu hiện tại và cân nhắc chi phí bảo trì. Tối ưu dựa
  trên vấn đề đã quan sát hoặc mục tiêu đã xác định. Ưu tiên mã dễ đọc hơn
  việc giảm số dòng.
- Giữ kiểm tra đầu vào không tin cậy, phân quyền, xử lý hết thời gian chờ, hủy,
  dọn dẹp, kiểm tra toàn vẹn và cơ chế liên động an toàn ở nơi cần thiết. Giữ
  nguyên lỗi mà nơi gọi nhận được và các hành vi quan sát được khác, trừ phần
  nhiệm vụ yêu cầu thay đổi.
- Gắn từng nhóm trong diff với yêu cầu, lỗi quan sát được hoặc kiểm tra và tài
  liệu cần cho thay đổi. Theo phong cách có sẵn. Giữ nguyên cách đặt tên, định
  dạng, kiến trúc không liên quan và mã thừa có từ trước. Trước khi xóa import,
  biến hoặc helper trở nên thừa do thay đổi này, kiểm tra nơi gọi, quy trình
  sinh mã và cách sử dụng động nếu có.
- Sinh tệp dẫn xuất từ nguồn và lệnh do chủ sở hữu quy định. Nếu bên cung cấp hoặc
  bộ sinh không sẵn có, báo phần còn thiếu thay vì sửa đầu ra sinh tự động như thể
  đó là nguồn chuẩn.
- Cập nhật tài liệu hiện có làm nguồn chuẩn khi thay đổi hành vi. Tìm theo mục
  đích và chủ sở hữu trước khi thêm Markdown. Tuân thủ [chính sách tài liệu](../policies/documentation.md)
  và quy tắc cục bộ về dịch thuật, vị trí kế hoạch/đặc tả, phụ thuộc và kiến trúc.
  Chọn ngôn ngữ và phiên bản công cụ trong phạm vi repository được phép.

## Quy ước chú thích mã nguồn

Áp dụng quy ước này khi sửa mã nguồn và review các thay đổi đó.

- **CC-01 — Chỉ dùng tiếng Anh.** Dùng tiếng Anh cho chú thích mã nguồn và chú
  thích tài liệu do CIRNET viết khi thêm mới hoặc chịu ảnh hưởng đáng kể.
  Giữ nội dung được bảo vệ, văn bản kiểm thử hoặc bản địa hóa có chủ đích
  và ngoại lệ đã được chủ sở hữu duyệt. Báo xung đột thực sự. Markdown song
  ngữ và văn bản lúc chạy đã bản địa hóa có thể dùng ngôn ngữ theo mục đích.
- **CC-02 — Mã tự diễn giải.** Ưu tiên tên rõ ràng và cấu trúc nhất quán. Thêm
  chú thích khi chúng truyền đạt thông tin mà mã khó thể hiện rõ.
- **CC-03 — Ngắn gọn và rõ ràng.** Dùng lời giải thích chính xác ngắn nhất
  vẫn giữ được ngữ cảnh có hệ quả. Tránh kể lại điều hiển nhiên, lặp ý,
  dải phân cách trang trí, suy đoán và chỉ tiêu số lượng chú thích.
- **CC-04 — Giải thích lý do.** Ghi lý do, ràng buộc, quyết định, đánh đổi và
  cách xử lý lỗi khó nhận ra. Giải thích mã làm gì hoặc làm thế nào khi hợp
  đồng, thuật toán, giao thức hoặc trình tự phần cứng cần ngữ cảnh đó.
- **CC-05 — Ghi tài liệu hợp đồng.** Dùng dạng tài liệu gốc của ngôn ngữ khi
  phù hợp với API công khai và các ranh giới quan trọng. Nêu đầu vào, tiền
  điều kiện, đơn vị, đầu ra, lỗi, tác dụng phụ, quyền sở hữu, tương thích và
  điều kiện an toàn áp dụng. Tránh lặp chữ ký hoặc thêm nội dung theo mẫu
  cho mọi hàm.
- **CC-06 — Đồng bộ chú thích.** Cập nhật hoặc xóa chú thích lỗi thời bị ảnh
  hưởng khi hành vi thay đổi. Giữ lý do còn đúng và chỉ thị có ý nghĩa. Giữ
  dạng hiện có của chú thích chính xác nếu thay đổi duy nhất là thêm hoặc
  sửa nhãn.
- **CC-07 — Chú thích có nhãn nhất quán.** Dùng các nhãn tùy chọn viết hoa
  bên dưới khi hữu ích. Theo cú pháp gốc, quy ước cục bộ tương thích và
  công cụ định dạng hiện có. Chú thích không có nhãn vẫn hợp lệ.
- **CC-08 — Bảo vệ thông tin nhạy cảm.** Loại thông tin xác thực thật, mật
  khẩu, token truy cập hoặc khôi phục, khóa API hoặc khóa riêng, dữ liệu
  cá nhân riêng tư và giá trị nhạy cảm khác khỏi chú thích và ví dụ. Dùng
  giá trị giả lập hoặc đã che. Xử lý lộ lọt theo [Quy tắc bảo mật](security.md)
  và báo vị trí mà không chép lại bí mật. Đổi thông tin xác thực và dọn lịch
  sử cần quyền riêng. Dữ liệu vẫn có thể còn lộ trong lịch sử sau khi xóa
  khỏi văn bản hiện tại.
- **CC-09 — Giữ khả năng truy vết lý do.** Dẫn issue, quyết định, nguồn
  upstream hiện có hoặc điều kiện gỡ bỏ rõ ràng cho nợ kỹ thuật, giải pháp
  tạm, ngoại lệ tương thích và quyết định khó nhận ra có liên quan. Dùng
  tham chiếu có thật và được phép công bố. Giữ lịch sử kỹ thuật lâu dài
  cùng nguồn chuẩn do chủ sở hữu quản lý.
- **CC-10 — Giữ đúng phạm vi.** Áp dụng dần cho mã mới và chú thích chịu ảnh
  hưởng đáng kể bởi thay đổi được phép. Giữ mã nguồn không liên quan và để
  quy trình của chủ sở hữu xử lý nội dung bên ngoài hoặc sinh tự động.

### Nhãn chú thích tùy chọn

| Nhãn | Ý nghĩa |
| --- | --- |
| `NOTE:` | Ngữ cảnh kỹ thuật hữu ích, khó nhận ra. |
| `WARNING:` | Rủi ro, giới hạn hoặc hậu quả đáng kể. |
| `TODO:` | Việc còn chờ. Cần xác lập việc phê duyệt riêng. |
| `FIXME:` | Lỗi hoặc hành vi sai đã biết. |
| `SAFETY:` | Giả định, tiền điều kiện hoặc bất biến về an toàn. |
| `SECURITY:` | Lý do hoặc yêu cầu về bảo mật hay ranh giới tin cậy. |
| `INVARIANT:` | Điều kiện phải luôn đúng. |
| `COMPAT:` | Ràng buộc tương thích hoặc hành vi cũ được giữ lại. |
| `PERF:` | Lý do hoặc đánh đổi hiệu năng dựa trên bằng chứng. |
| `WORKAROUND:` | Cách xử lý tạm một giới hạn đã biết. Nêu điều kiện gỡ bỏ hoặc tham chiếu khi hữu ích. |

Trong cú pháp chú thích gốc, có thể dùng một trong hai dạng tùy chọn. Giữ
định dạng cục bộ tương thích, tiêu đề tài liệu gốc và chỉ thị do công cụ đọc.

```text
TAG: Concise explanation.
TAG(reference): Concise explanation.
```

Các ví dụ giả định sau minh họa sự khác nhau giữa kể lại thao tác và giải
thích lý do. Tuyên bố về bất biến hoặc hiệu năng cần dựa trên dữ kiện đã
được xác minh.

```cpp
// Redundant: Check if expired.

// Useful when this is the verified rationale:
// Reject expired leases to prevent unauthorized device access.

// INVARIANT: Acquire locks in device-to-session order to prevent circular wait.

// PERF: Reuse the compiled runner to avoid repeated compilation.

// TODO(#123): Remove this fallback after the migration is verified.
```

### Lý do kỹ thuật và hợp đồng

Ghi lý do chính xác hoặc hợp đồng áp dụng khi ràng buộc khó nhận ra hay có
tính quyết định đối với an toàn hoặc tương thích. Kiểm tra các khía cạnh
liên quan.

- Xử lý đồng thời và thứ tự lấy khóa.
- Ranh giới bảo mật, tin cậy và phân quyền.
- Giới hạn điện, cơ chế liên động và trạng thái an toàn của phần cứng.
- Giả định mô phỏng, đơn vị và dung sai số.
- Quyền sở hữu, vòng đời và căn chỉnh bộ nhớ trong mã và qua FFI, kể cả
  giải thích an toàn cho Rust unsafe.
- Đóng khung giao thức, thời gian chờ, thử lại và tính idempotent.
- Tương thích, phục hồi, rollback và bảo toàn dữ liệu.
- Đánh đổi hiệu năng có số đo.

Báo điểm chưa chắc chắn hoặc khiếm khuyết khi chưa xác lập được giả định
hoặc tiền điều kiện bắt buộc. Vẫn phải có kiểm tra an toàn, permit, liên động,
phân quyền, kiểm thử và cơ chế bảo vệ lúc chạy đã được xác minh ở mọi nơi
cần áp dụng.

Dùng chú thích triển khai cho lý do cục bộ và chú thích tài liệu cho hành vi
và hợp đồng API. Giữ kiến trúc, quyết định, vận hành và bằng chứng trong tài
liệu kỹ thuật do [chủ sở hữu nguồn chuẩn](../policies/documentation.md#quyền-sở-hữu-tài-liệu)
duy trì.

### Dạng gốc và nội dung được bảo vệ

| Ngôn ngữ | Dạng chú thích |
| --- | --- |
| Rust | `//`, `///`, `//!` và các mục `# Safety`, `# Errors` của rustdoc khi áp dụng. |
| C/C++ | `//`, `/* */` và Doxygen ở nơi đã dùng. |
| TypeScript/JavaScript | `//` và JSDoc/TSDoc khi phù hợp. |
| Vue | Cú pháp gốc cho các khối template, script và style. |
| Python | `#` và docstring. |
| PowerShell | `#` và trợ giúp dựa trên chú thích. |
| C# | `//` và tài liệu XML. |
| Verilog/SystemVerilog | `//` và `/* */`, với ngữ cảnh có ý nghĩa về tín hiệu, định thời hoặc hợp đồng. |
| SQL | `--` hoặc `/* */` ở nơi được hỗ trợ. |

Giữ tiêu đề SPDX và giấy phép, shebang, chỉ thị trình biên dịch, lint và
kiểu dữ liệu, chỉ thị chặn chẩn đoán TypeScript, pragma tổng hợp và thông
báo tệp sinh tự động. Giữ nội dung pháp lý, bên thứ ba, sinh tự động, lịch
sử và văn bản kiểm thử, bản địa hóa có chủ đích. Coi chú thích do công cụ
đọc là có thể ảnh hưởng đến chức năng. Khi sửa chú thích, giữ hành vi
build, kiểm thử và tổng hợp. Báo mọi thay đổi hành vi có chủ đích và đã
được cấp quyền.

<!-- source: knowledge/en/rules/coding.md -->
<!-- source-sha256: 6a203561559aaf8f882fbb47e996efd97007bd21eb70c45eefee37c9f6078e1b -->
