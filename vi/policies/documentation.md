# Chính sách tài liệu song ngữ

Tiếng Anh dưới `en/` là nguồn chuẩn. Cùng đường dẫn tương đối dưới `vi/` là
bản dịch tiếng Việt cho người đọc. Agent mặc định đọc tiếng Anh; bản Việt không
thêm yêu cầu hoặc ghi đè bản Anh. Khi dịch, cần đọc cả hai.

## Quyền sở hữu tài liệu

Giữ chính sách kỹ thuật và các bản chụp kiến trúc chuẩn trong CIRNET Rules.
Dùng [bảng định tuyến kiến trúc](../references/architecture-routing.md)
để tìm chủ sở hữu từng sản phẩm. Giữ mô tả triển khai hiện hành, vận hành
và lịch sử phát hành tại repo sở hữu. Chỉ mục của tổ chức và website liên
kết tới các nguồn đó. Ghi revision, mã băm và mục đích của bản sao cần giữ
để dùng ngoại tuyến hoặc bảo đảm tương thích.

Dùng [Task Continuity](../docs/distribution.md#task-continuity) cho kế hoạch
thực thi, đặc tả tác vụ, tiến độ và nghiệm thu. Khi công cụ đã chọn cần tệp,
giữ đầu vào dẫn xuất bên ngoài snapshot niêm phong. Giữ đặc tả thiết kế có
giá trị riêng và kế hoạch dài hạn hiện có tại repo sở hữu, rồi ghim chúng
từ checkpoint. Phiên artifact được cấp quyền lưu đầu ra build và test.

## Mặc định cho repository sản phẩm

Dùng các mặc định này khi repo sản phẩm đang triển khai chưa có quy ước
cục bộ đã duyệt. Giữ ngoại lệ của chủ sở hữu và bố cục hiện có nếu phù hợp.

| Vị trí | Trách nhiệm |
| --- | --- |
| `README.md` ở gốc | Nêu mục đích, năng lực sẵn có, điều kiện tiên quyết, cách dùng chính và điều hướng tài liệu. |
| `AGENTS.md` ở gốc | Ghi chủ sở hữu, ràng buộc cục bộ, lệnh build và kiểm thử, cùng liên kết hướng dẫn chung áp dụng. |
| `LICENSE` | Giữ quyết định cấp phép của chủ sở hữu. |
| `docs/en/` và `docs/vi/` | Giữ các cặp hướng dẫn sản phẩm chuẩn khi áp dụng tài liệu song ngữ. Lưu quyết định kiến trúc hoặc thiết kế có giá trị lâu dài tại chủ sở hữu. |
| `CHANGELOG.md` và `docs/changelogs/` | Dùng điều hướng ở gốc và lịch sử tiếng Anh dùng chung theo phiên bản major. |
| Mã nguồn, kiểm thử và manifest gốc | Đặt theo điểm vào build và kiểm thử của ngôn ngữ đã chọn. |
| Hồ sơ tác vụ và kiểm chứng | Dùng Task Continuity cho kế hoạch thực thi và tiến độ, vị trí đầu ra được cấp phát cho log build và test, và lưu bằng chứng khi có giá trị riêng. |

Chỉ chọn đường dẫn phù hợp với độ trưởng thành, cấp phép và phạm vi đã duyệt.
Repo giữ chỗ có thể duy trì tối thiểu. Tìm tài liệu trước khi thêm thiết kế,
kế hoạch, đặc tả hoặc báo cáo. Dùng lại tài liệu chuẩn hay hồ sơ tác vụ nếu
đã phục vụ cùng mục đích.

## Vòng đời tài liệu

1. **Tìm trước khi tạo.** Xác định mục đích và chủ sở hữu. Tìm trong repository
   được phép theo tên tệp, tiêu đề, heading, chủ đề, mã issue và nội dung liên
   quan. Lần theo liên kết trỏ tới tài liệu và chỉ mục để xác định chủ sở hữu.
   Phân biệt hướng dẫn hiện hành, kế hoạch, đặc tả, changelog, kiểm chứng,
   bằng chứng có ngày, ví dụ và fixture.
2. **Cập nhật tài liệu chuẩn.** Dùng lại tài liệu cùng mục đích và liên kết đến
   tài liệu đó từ các trang khác. Với bản sửa, ghi hành vi hiện tại, cách tái
   hiện, kết quả quan sát và giới hạn trong hướng dẫn hoặc báo cáo hiện có.
   Liên kết bằng chứng có ngày và giữ kết quả gốc. Chỉ tạo tệp cho mục đích,
   đối tượng đọc hoặc tính năng riêng, yêu cầu của repository hoặc hồ sơ bằng
   chứng độc lập. Báo lý do và liên kết trỏ tới tệp mới.
3. **Đề xuất hợp nhất.** Nêu các ứng viên, phần trùng và nội dung riêng. Giải
   thích nguồn nào nên quản lý chủ đề. Bảo toàn yêu cầu, quyết định, ví dụ,
   lệnh, tham số, phiên bản, khả năng tương thích, schema, số đo, kết quả kiểm
   thử, giới hạn an toàn và nguồn gốc. Giữ kế hoạch và đặc tả có mục đích
   riêng, bằng chứng có ngày, các phiên bản phục vụ tương thích, cặp EN/VI,
   fixture, mẫu và tài liệu khác được bảo vệ. Cập nhật liên kết, chỉ mục và
   giữ đường dẫn tới lịch sử. Hợp nhất trong phạm vi ghi của nhiệm vụ
   khi có thể bảo toàn nội dung. Đối chiếu cảnh báo tương đồng với mục đích
   của từng tài liệu.
4. **Kiểm chứng.** Xem lại hướng dẫn, ví dụ API và tiến độ kế hoạch/đặc tả bị
   ảnh hưởng. Cập nhật bản Anh theo kết quả đã quan sát, rồi sửa bản Việt
   tương ứng trong cùng thay đổi. Soát nghĩa, nhất là phủ định, quyền, khả
   năng chưa có, đường dẫn, số và PASS/FAIL/NOT_RUN/BLOCKED. Giữ nguyên
   định danh mã và lệnh rồi cập nhật hash nguồn sau khi soát. Đồng bộ bản
   baseline ở root nếu có sửa baseline. Chạy [kiểm tra tài liệu cục bộ](../hooks/README.md)
   với `--new-file PATH` cho mỗi tệp Markdown mới mà checker hỗ trợ, rồi chạy
   `git diff --check`. Khi không có checker phù hợp, kiểm tra thủ công các đường
   dẫn bị ảnh hưởng về mục đích, nội dung trùng, liên kết, fragment và độ mới
   bản dịch khi áp dụng. Xử lý lỗi, rà soát cảnh báo và báo đường dẫn thay đổi,
   quyết định, phần chưa kiểm tra cùng giới hạn.

Trình bày lần lượt mục đích, đầu vào, các bước, kiểm chứng và giới hạn khi cần.
Dùng liên kết nếu tài liệu khác quản lý chi tiết đó. Bỏ câu lặp và giữ lệnh,
tiêu chí nghiệm thu, trường hợp biên và ràng buộc an toàn.

Nếu build không đổi nghĩa tài liệu, ghi nhận đánh giá đó cùng kết quả test thực tế
trong báo cáo task; không sửa vô nghĩa chỉ để chạm hai file.
Typo chỉ thuộc bản dịch có thể sửa riêng tiếng Việt khi nghĩa bản Anh vẫn đúng.
Review cả cặp và giữ hash khớp nguồn Anh.

Thiếu tài liệu Anh/Việt bắt buộc nghĩa là công việc chưa xong. Nếu quyền truy cập
hoặc phạm vi ngăn đồng bộ, đánh dấu bước liên quan BLOCKED, chỉ rõ bản còn thiếu
và tiếp tục phần độc lập được phép. Build pass không thay thế cập nhật tài liệu cần thiết.

## Liên kết và changelog

- **Ưu tiên cục bộ.** Đọc mã nguồn và hướng dẫn từ checkout cục bộ đã duyệt.
  Báo rõ khi thiếu checkout, tệp, đối tượng Git hoặc khi revision không tương thích.
- **Ưu tiên đường dẫn tương đối.** Dùng liên kết Markdown tương đối trong cùng
  kho. Với bộ chọn nguồn và hướng dẫn nằm ngoài gói Skill, dùng đường dẫn
  tương đối từ gốc kho. Kiểm tra tên, chữ hoa thường và fragment của tiêu đề.
- **Phân giải qua danh mục kho mã.** Xác định kho khác bằng danh tính chuẩn và
  đường dẫn tương đối từ gốc kho đó. Chọn và xác minh checkout trong
  [Danh mục kho mã](../docs/development-management.md#phân-giải-tham-chiếu-cục-bộ).
  Dùng [CIRNET Storage](../docs/distribution.md#dùng-lại-phiên-artifact-của-task)
  để phân giải checkpoint, nhật ký, báo cáo, bằng chứng và đầu ra build.
- **Ghim revision của bằng chứng.** Giữ nguyên SHA commit đầy đủ, đường dẫn gốc,
  nguồn gốc và mã băm đã ghi. Đọc đối tượng cục bộ với Git transport bị tắt.
  Pin bị thiếu vẫn không khả dụng cho đến khi checkout đã được cấp quyền hoặc
  artifact đã kiểm chứng cung cấp được đối tượng.
- **Giảm phụ thuộc GitHub.** Giữ liên kết tài liệu công khai, bản phát hành,
  danh tính upstream, trích dẫn giấy phép, pin phụ thuộc, tham chiếu CI/CD
  và permalink lịch sử khi cần. Trong quá trình phát triển, phân giải permalink
  lịch sử theo chủ sở hữu, commit và đường dẫn đã ghi.

Duy trì mỗi changelog tiếng Anh theo một phiên bản chính trong `docs/changelogs/`.
Dùng `CHANGELOG.md` ở thư mục gốc và chỉ mục của thư mục changelog để điều hướng.
Đặt Unreleased đầu tệp major mới nhất, sau đó xếp các mục Semantic Versioning
đầy đủ từ mới tới cũ. Ghi ngày công bố đã kiểm chứng cho bản phát hành và nêu
trạng thái của mốc phát triển, bản tiền phát hành và ứng viên. Giữ dữ kiện riêng
khi dịch lại mục cũ. Changelog và chỉ mục dùng chung tiếng Anh, không có bản dịch
tiếng Việt tương ứng.

## Metadata của cặp tài liệu

Kết thúc mỗi tài liệu Markdown dưới `vi/` bằng hai comment sau. Dùng đường dẫn
và digest của tệp tiếng Anh tương ứng hiện tại:

```text
<!-- source: en/policies/documentation.md -->
<!-- source-sha256: <64 lowercase hexadecimal characters> -->
```

Tính SHA-256 trên byte tiếng Anh UTF-8/LF chính xác. Ví dụ chạy từ root repo:

```powershell
(Get-FileHash -Algorithm SHA256 -LiteralPath .\en\policies\documentation.md).Hash.ToLowerInvariant()
```

Hook kiểm tra độ mới, không chứng minh dịch đúng. Không chỉ đổi hash để làm mất
lỗi bản dịch cũ. Không có chế độ tự stamp/dịch; sửa bản dịch, review rồi cập nhật
metadata của nó.

## Nguồn và ngoại lệ

- `en/AGENTS.md` là baseline để sửa; root `AGENTS.md` là bản phân phối giống hệt,
  tự đủ nghĩa. Root `CLAUDE.md` chứa `@AGENTS.md`.
- Root README điều hướng song ngữ. LICENSE và thông báo bên thứ ba ở root giữ vai
  trò pháp lý/attribution; không nhân bản hay dịch điều khoản như thể bản dịch
  thay thế bản gốc. File Git và mã checker dùng chung.
- Mọi Markdown dưới en/vi, gồm tài liệu skill và hồ sơ task, đều có cặp.
  Chỉ cài định nghĩa từ `en/skills/`; `vi/skills/` dành cho người đọc.
- Giữ nguyên các [bản lưu kiến trúc](architecture.md) được cung cấp dưới
  `docs/`. Ghi đường dẫn và digest của cặp EN/VI trong
  `docs/architecture-sources.tsv`.
- Di chuyển hoặc ngừng dùng cả cặp cùng lúc và cập nhật các link trỏ tới nó.
  Giữ bằng chứng lịch sử; tách rõ ngày/phạm vi gốc với kiểm chứng hiện tại.
- Repo sản phẩm giữ chính sách ngôn ngữ và output riêng. Common không cấp quyền
  tạo cây song ngữ hoặc sửa repository khác.

<!-- source: en/policies/documentation.md -->
<!-- source-sha256: 9a1c2a28a48cb5ea804cbd92fe794f01e72d586c24ffcb689f42902b19167bc8 -->
