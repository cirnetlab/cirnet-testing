# Quản lý phát triển

## Quy trình cho chủ dự án và Agent

Testing là hạ tầng phát triển dùng chung của CIRNETLAB. Có thể thực hiện
thay đổi thường lệ trong phạm vi được phép theo Rules và các phép kiểm của
kho mã. Lộ trình, mốc, kế hoạch phát triển và bước duyệt kế hoạch là tùy chọn
cho công việc này. Khi chủ dự án chọn quản lý công việc bằng kế hoạch đã
duyệt, áp dụng quy trình dưới đây.

1. Trao đổi lộ trình, milestone và kế hoạch với AI Chat. Trong **Lộ trình &
   Kế hoạch**, chủ dự án lưu phạm vi, yêu cầu và tiêu chí nghiệm thu đã duyệt.
   Chỉ tách thêm nhiệm vụ khi việc chia nhỏ giúp triển khai.
2. Mở Agent trực tiếp trong worktree được phép và cung cấp checkout
   quản lý cùng ID kế hoạch đã duyệt. Agent đọc kế hoạch và các tham chiếu
   áp dụng, kiểm tra phạm vi và checkpoint rồi triển khai phần việc đã duyệt.
3. Agent thực hiện [Kiểm chứng](../skills/cirnet-verification/SKILL.md#kiểm-chứng-và-sửa-lỗi-cho-kế-hoạch-hiện-tại)
   cho kế hoạch đã duyệt, sửa lỗi và kiểm chứng lại phần bị ảnh hưởng đến khi
   hoàn tất kỹ thuật hoặc gặp điểm chặn đáng kể. Agent ghi kết quả theo
   revision của kế hoạch đó. Làm mới **Tiến độ & Changelog** để xem các mục
   theo ngày.
4. Chủ dự án rà soát kết quả và ghi nhận nghiệm thu theo quy trình phê duyệt
   áp dụng. Dùng **Kiểm thử** và **Benchmark** cho các phép kiểm độc lập.

Ví dụ, yêu cầu Agent “Triển khai kế hoạch plan-1 đã duyệt từ checkout
quản lý này trong worktree được phép. Đọc kế hoạch và checkpoint hiện tại,
sau đó ghi thay đổi và kết quả kiểm chứng thực tế.”

CLI dùng chung `scripts/development-plan.ps1` đọc và ghi
`management/development-plans.json` trong worktree Git đã chọn. Liệt kê
các hồ sơ và nạp kế hoạch đã duyệt khi Dashboard đóng.

```powershell
./scripts/development-plan.ps1 -Action List -Repository $management
'{"id":"plan-1"}' |
    pwsh -NoProfile -NonInteractive -File scripts/development-plan.ps1 -Action Context -Repository $management
```

Chủ dự án dùng `Save` để tạo hoặc sửa lộ trình, milestone và kế hoạch.
Khi ghi, gửi `result.basis` hiện tại, hồ sơ dự kiến và
`-ConfirmOwner` hoặc `confirmOwner: true`. Dùng `RecordProgress` để ghi thay
đổi thực tế với ID kế hoạch, basis và mục tiến độ. Trong `evidence`, ghi
`criterionId`, `result` và `observation` cho từng tiêu chí. Kèm tham chiếu
artifact và SHA-256 khi có. Ghi nội dung sửa trong `changes` và điểm chặn
chưa giải quyết trong `blockers`. Dùng trạng thái tiến độ `verified` khi mọi
tiêu chí kỹ thuật bắt buộc đạt, và `blocked` khi cần chủ dự án can thiệp.
Các mục tiến độ theo ngày tạo thành changelog của kế hoạch. Có thể truyền
JSON qua `-RequestFile`. Nếu xung đột, tải lại và rà soát phần việc bị ảnh
hưởng trước khi ghi lại.
Sửa đổi quan trọng giữ bản và kết quả đã ghi, đồng thời đánh giá lại mức áp
dụng. Dùng [Task Continuity](distribution.md#task-continuity) cho checkpoint
và công việc bị gián đoạn. Duyệt kế hoạch xác định phạm vi. Thay đổi yêu cầu,
nghiệm thu độc lập và công bố cần quyền riêng.

Mỗi tiêu chí nghiệm thu có thể khai báo mảng JSON `referencePaths`. Chọn
đường dẫn từ các tệp tham chiếu hoặc đường dẫn đặc tả của kế hoạch. Ô tương
ứng trong trình sửa tiêu chí dùng cùng cú pháp mảng JSON. Bỏ trường này hoặc
để trống ô sẽ kế thừa toàn bộ tệp tham chiếu của kế hoạch. Mảng rỗng nghĩa
là tiêu chí không dùng các tệp đó. Dấu vân tay vẫn bao gồm tiêu chí, yêu cầu
liên kết, phạm vi triển khai đã duyệt và các phụ thuộc kỹ thuật. Tiêu chí
hiện có giữ phạm vi kế thừa cho đến khi chủ dự án rà soát và duyệt phạm vi
hẹp hơn.

Khi thiếu hoặc không đọc được tham chiếu bắt buộc, hiệu lực của bằng chứng
chưa xác định được. Tiêu chí vẫn chưa kiểm chứng và chi tiết bằng chứng liệt
kê các nguồn còn thiếu. Cần kiểm chứng lại khi dấu vân tay đã ghi khác với
đầu vào hiện tại có thể đối chiếu. Khôi phục đúng đầu vào có thể giúp kết quả
lịch sử áp dụng trở lại. Trang Tiến độ và nhật ký ghi rõ trạng thái được báo
cáo lúc đó và trạng thái hiện tại của kế hoạch.

**Tiến độ và nhật ký** có hai chế độ chỉ đọc dùng chung dòng thời gian và
khung chi tiết. **Cập nhật phát triển** hiển thị các mục trong sổ quản lý
theo tên kế hoạch ở phiên bản đã ghi nhận, đồng thời đánh dấu kế hoạch đã
lưu trữ hoặc nằm trong Thùng rác. **Cập nhật mã nguồn** đọc nhật ký hiện có
trong Storage, bao gồm cả thay đổi thường ngày không có Kế hoạch phát triển.
Phạm vi mọi kho mã đọc nhật ký chung. Chọn một kho mã để đọc nhật ký riêng.
Tìm kiếm và bộ lọc ngày áp dụng cho phần dữ liệu đã tải. **Khoảng ngày tùy
chọn** bao gồm cả ngày bắt đầu và ngày kết thúc theo múi giờ hiển thị.
Chọn kế hoạch phát triển, trạng thái đã báo cáo hoặc múi giờ hiển thị ngay
trên màn hình để áp dụng tức thì. Bộ chọn kế hoạch và trạng thái nằm trong
**Cập nhật phát triển**. Chọn **Tải cập nhật cũ hơn** để mở rộng phạm vi.
Các dòng định dạng cũ vẫn đọc được, còn thông tin không có trong nhật ký
được để trống.

Để diễn tập, truyền `-Isolated` với worktree Git dùng riêng, có commit cục bộ
và không có origin. Tùy chọn khởi chạy Dashboard `--isolated-authoring` bật
phạm vi tương ứng. Hồ sơ Context đã nhập chỉ dùng để đọc. Xem
[thẩm quyền Development Management](#thẩm-quyền-development-management).

### Lưu trữ, xóa mềm và khôi phục hồ sơ kế hoạch

Lộ trình và kế hoạch dùng một cây hồ sơ với bộ lọc **Mọi loại hồ sơ**.
Kế hoạch độc lập xuất hiện cùng cây phân cấp. Bấm mũi tên để mở hoặc thu
gọn nhánh. Bấm biểu tượng, tên hoặc thông tin bên dưới tên để mở chi tiết.
Bấm phần còn lại của hàng để chọn hồ sơ, rồi nhấn Enter hoặc Space để mở.
Tìm kiếm và bộ lọc giữ các hồ sơ cha của kết quả phù hợp. Làm mới giữ mục chọn, vị
trí cuộn và các nhánh đã mở thủ công. **Trạng thái phát triển**, **Trạng thái
kế hoạch** và **Thứ tự kế hoạch** nằm trên cùng thanh công cụ với ô tìm kiếm.
Hai bộ lọc trạng thái áp dụng khi danh sách có hiển thị Kế hoạch phát triển.
Tên ngắn và định danh đầy đủ của cùng kho mã CIRNETLAB dùng chung một mục lọc.

Tab **Mốc** và **Kế hoạch phát triển** chỉ hiện hồ sơ con đang hoạt động của
hồ sơ đang xem, theo thứ tự trong sổ kế hoạch. Mỗi hàng hiện kho mã hoặc phạm
vi tổ chức cùng trạng thái. Nút **Quay lại** đưa bạn về lượt xem trước và
khôi phục tab, mục đang chọn và vị trí cuộn. **Lộ trình và kế hoạch** đưa
bạn về thẳng danh sách. Các liên kết còn lại trên đường dẫn mở đúng các hồ
sơ cha của hồ sơ đang xem.
Kế hoạch có tab **Yêu cầu và tiêu chí** và liên kết tới **Tiến độ và nhật ký**
của kế hoạch. Mọi loại hồ sơ đều có **Lịch sử phiên bản**. Tab tổng quan
hiện phụ thuộc, tài liệu tham chiếu và thông tin kỹ thuật khi có dữ liệu.
Mở rộng tham chiếu hoặc thông tin kỹ thuật để xem và sao chép đường dẫn,
phiên bản và mã băm đầy đủ.

Lộ trình và kế hoạch dùng chung trạng thái phát triển từ sổ quản lý với
Tổng quan phát triển. **Đã kiểm chứng** yêu cầu bằng chứng PASS còn áp dụng
cho từng tiêu chí. **Cần kiểm chứng lại** chỉ ra các tiêu chí có bằng chứng
đã cũ. Trạng thái phê duyệt và vòng đời hiển thị riêng. Mở hồ sơ để xem yêu
cầu, tiêu chí và lịch sử đã ghi nhận.

**Lộ trình và kế hoạch** hiển thị hồ sơ đang hoạt động và lịch sử phiên
bản của từng hồ sơ. Nhấp phải để lưu trữ hoặc chuyển hồ sơ vào **Thùng
rác**. Mở **Lưu trữ** trên thanh bên để tìm và lọc **Hồ sơ đã lưu trữ**
và **Thùng rác** theo kho mã và loại hồ sơ. Danh sách mặc định xếp mới
nhất trước theo thời điểm ghi nhận lần chuyển trạng thái. Có thể khôi phục
hồ sơ với trạng thái phê duyệt đã lưu hoặc chuyển hồ sơ đã lưu trữ vào
Thùng rác. Trang chi tiết hiển thị hồ sơ con còn được giữ và trạng thái
vòng đời của chúng. Tham chiếu đến hồ sơ đang hoạt động mở trong **Lộ
trình và kế hoạch**. **Nhiệm vụ lịch sử** và **Tài liệu đã nhập** hiển thị
hồ sơ Context đã ghim ở chế độ chỉ đọc kèm thông tin nguồn.

Hộp thoại xác nhận hiển thị hồ sơ, phiên bản và trạng thái đích. Lưu trữ và
xóa bị chặn nếu còn hồ sơ con hoặc hồ sơ phụ thuộc đang hoạt động. Khôi phục
yêu cầu hồ sơ cha và các hồ sơ được tham chiếu đang hoạt động. Xử lý các hồ
sơ được liệt kê trước khi thử lại. Mỗi thao tác có thể khôi phục chỉ thêm một phiên bản cho hồ
sơ đã chọn. Kế hoạch không hoạt động không thể cấp ngữ cảnh thực thi đã duyệt
hoặc nhận tiến độ mới.

Chọn **Xóa vĩnh viễn** trong menu của từng hồ sơ, hoặc chọn nhiều hồ sơ
trong Thùng rác rồi chọn **Xóa vĩnh viễn mục đã chọn**. Có thể xóa trực
tiếp hồ sơ đủ điều kiện ở cả ba trạng thái đang hoạt động, đã lưu trữ và
trong Thùng rác, kể cả bản nháp đã commit. Rà soát từng hồ sơ, trạng thái
và số phiên bản rồi xác nhận. Nếu sổ quản lý đã thay đổi, hãy làm mới và
rà soát bản xem trước mới. Sổ quản lý xóa toàn bộ mục đã chọn trong
một lần cập nhật nguyên tử và giữ ID để tránh cấp lại. Hồ sơ con hoặc
phụ thuộc còn giữ trong bất kỳ phiên bản nào, phiên bản từng được phê
duyệt, liên kết checkpoint, tiến độ hoặc bằng chứng đã ghi đều chặn toàn
bộ lượt xóa. Hãy lưu trữ hồ sơ đã hoàn thành để đưa hồ sơ ra khỏi phạm
vi phát triển hiện hành và vẫn truy xuất được nguồn gốc phê duyệt, bằng
chứng. Lịch sử Git, hồ sơ đã nhập, tệp checkpoint và bằng chứng bên ngoài
vẫn có thể truy cập.

Với CLI, gọi **PreviewLifecycle** với ID và thao tác, rồi gửi lại basis
được trả về cùng ID và xác nhận của chủ dự án:

```powershell
'{"id":"plan-1","operation":"Archive"}' |
    pwsh -NoProfile -File scripts/development-plan.ps1 -Action PreviewLifecycle -Repository $management
'{"id":"plan-1","basis":"<basis from preview>","confirmOwner":true}' |
    pwsh -NoProfile -File scripts/development-plan.ps1 -Action Archive -Repository $management
```

**Delete** và **Restore** nhận yêu cầu ghi có cùng cấu trúc. Gọi **List**
với `{"includeInactive":true}` để thấy cả hồ sơ không còn hoạt động.
**Read** hỗ trợ xem theo ID ở mọi trạng thái. Nếu basis của sổ quản lý hoặc
Git thay đổi, xem trước lại thao tác trước khi xác nhận.

Để xóa vĩnh viễn, gọi **PreviewLifecycle** với
`{"operation":"PermanentDelete","recordIds":["draft-1","draft-2"]}`.
Gọi **PermanentDelete** với đúng `recordIds`, `basis` và `fingerprint`
trả về, cùng `"confirmOwner":true`. Khóa worktree và bước đối chiếu basis
hiện có sẽ chặn xung đột trước khi cập nhật sổ.

### Phát hành hồ sơ kế hoạch trên master

Mã nguồn và hồ sơ phát triển dùng chung nhánh chuẩn `master`.
`management/development-plans.json` lưu lộ trình, mốc, kế hoạch, lịch sử
phiên bản và các mục tiến độ theo ngày tạo thành changelog. Dashboard và
tác nhân chạy độc lập sửa ledger cục bộ trong worktree `master` đã duyệt.
**Đồng bộ kế hoạch** và `SyncStatus` hiển thị trạng thái cục bộ cùng revision
`origin/master` quan sát gần nhất.

1. Gọi `PreviewPublication` với `{"operation":"commit","recordIds":["plan-1"]}`
   để xem trước hồ sơ đã chọn. Bỏ `recordIds` để xem mọi hồ sơ đang chờ.
   Khi được cho phép, gọi `Publish` với cùng lựa chọn, `fingerprint` và
   `"confirmOwner":true`. Commit cập nhật `master` và chỉ sửa ledger.
   Hồ sơ chưa chọn vẫn nằm trong worktree. Nội dung các tệp ngoài phạm vi
   được giữ nguyên ở cả index và worktree.
2. Xem trước `{"operation":"push"}` và xin phép push riêng. Bản xem trước
   liệt kê chính xác các commit quản lý giữa `origin/master` và `master`
   cục bộ. Áp dụng với fingerprint riêng. Nếu dải commit có mã nguồn hoặc
   merge commit, review và công bố qua quy trình Git thông thường với
   quyền cho phép riêng.
3. Người đọc GitHub được cấp quyền ghim commit ở `refs/heads/master` và
   đọc `management/development-plans.json` tại commit đó. Truyền chính
   commit đó làm `publishedRevision` cho `List`, `Read`, `Context` hoặc
   `Export` khi nó có trong lịch sử `origin/master` cục bộ. Liên kết bằng
   chứng giữ nguồn gốc và yêu cầu quyền truy cập artifact.

Khi master cục bộ đi sau hoặc phân kỳ, đang merge, hoặc ledger đã stage,
hãy review trạng thái. Khi được cho phép cập nhật upstream, chạy
`git fetch origin master`. Đối chiếu bằng Git rồi mở lại bản xem trước.
Nút làm mới trên Dashboard chỉ đọc lại trạng thái Git cục bộ.

Khi ledger thay đổi, CI kiểm tra schema và việc giữ lịch sử hồ sơ. Dải
commit có thể xác minh mà chỉ chạm ledger sẽ chạy kiểm tra hồ sơ quản lý.
Dải còn chạm mã nguồn, công cụ, bộ kiểm thử hoặc snapshot Context sẽ
chạy thêm ma trận CI kỹ thuật. Dải chưa xác minh được chạy ma trận kỹ thuật.

## Điều hướng và chế độ xem Desktop

Dùng **Tìm kiếm** hoặc **Ctrl+K** để tìm trang, ID kế hoạch đang làm, nhiệm vụ
đã ghim, tài liệu và lượt chạy cục bộ của kho mã đang chọn. Mở kết quả để xem
đúng hồ sơ. **Thông báo** lưu các thông điệp gần đây và các lượt chạy đã quan
sát thấy hoàn tất trong phiên. Chọn thông báo của lượt chạy để mở báo cáo.

**Bảng điều khiển** mở một trang **Tổng quan phát triển**. Dùng bộ chọn kho mã
để đặt phạm vi, rồi mở kế hoạch đang làm, checkpoint, phép kiểm hoặc bằng
chứng liên quan từ **Cần xử lý**. **Mọi kho mã** bao gồm sổ kế hoạch đang làm
và kết quả kiểm chứng của các liên kết kho mã đã xác minh. Các vấn đề kiểm chứng dựa trên revision chính xác đã chọn và được theo dõi
riêng theo loại và hồ sơ phép kiểm. Cảnh báo điều kiện được nhóm theo kho mã
và nguyên nhân. Mở cảnh báo điều kiện để xem đúng phép kiểm theo kho mã và
revision sau khi dò, kể cả phép kiểm bị chặn.
Thanh công cụ hiển thị thời điểm bắt đầu làm mới tổng quan. Mở rộng để xem
phạm vi và thời điểm quan sát của từng nguồn. Checkpoint được tìm trong không
gian làm việc Testing. Chế độ **Mọi kho mã** xếp hàng dò điều kiện kiểm chứng
cho từng liên kết đã xác minh và dùng lại các quan sát gần đây. Bước dò chỉ
đọc thông tin phép kiểm. **Phạm vi một phần** cho biết dữ liệu trong phạm vi
hỗ trợ chưa được đọc đầy đủ. **Phạm vi giới hạn** cho biết nguồn chỉ phục vụ
một phần các kho đã chọn, như checkpoint của không gian Testing.

Thanh **Kiểm chứng phát triển** bao gồm các tiêu chí đã duyệt trong sổ kế hoạch.
Thanh hiển thị kết quả PASS và FAIL còn áp dụng, bằng chứng đã cũ và tiêu chí
chưa kiểm chứng. Kết quả vẫn áp dụng qua các phiên bản kế hoạch nếu cơ sở
tiêu chí có thẩm quyền vẫn khớp. Mục Cần xử lý dẫn đến các kế hoạch có tiêu
chí cần kiểm chứng lại. Kế hoạch đã kiểm chứng được tính vào KPI tương ứng.
Yêu cầu rà soát theo quy trình được ghi nhận riêng. Hoạt động gần đây phân
biệt kiểm chứng lịch sử với bằng chứng còn áp dụng. Từ Chất lượng kỹ thuật có thể mở Kiểm thử, Đo kiểm và
báo cáo liên quan. Trung vị chậm hơn được hiển thị dưới dạng xu hướng đo. Màn
hình xác nhận suy giảm hiệu năng khi các phép đo độc lập lặp lại trên từng
revision có khoảng quan sát không chồng lấn và ứng viên luôn chậm hơn. Đo
kiểm sản phẩm so sánh cấu hình đã rà soát giữa các revision đã chốt. Báo cáo
thiếu mã băm cấu hình vẫn cần nguồn gốc hồ sơ trùng khớp. Các lần đo lặp
trên ứng viên vẫn cần một mốc tương thích. Tổng quan hiển thị
nghiệm thu khi báo cáo khớp ghi nhận đã nghiệm thu hoặc đủ điều kiện chờ chủ
sở hữu nghiệm thu. Chi tiết nguồn cho biết khi báo cáo chưa cấu hình, không
khả dụng, ngoài phạm vi hoặc chưa ghi nhận nghiệm thu.
**Lịch sử** mở nhiệm vụ lịch sử, bằng chứng đã commit và tài liệu lưu trữ ở
chế độ chỉ đọc.

Mở **Báo cáo & Bằng chứng → Theo dõi lượt chạy** để xem hoạt động và dùng
**Tùy chỉnh thẻ** để hiện, ẩn hoặc đổi thứ tự thẻ. Mở lộ trình hoặc báo cáo
liên quan từ thẻ để xem chi tiết. Để chọn cột hiển thị, dùng **Cột** hoặc
nhấp phải vào tiêu đề bảng. **Alt+C** mở cùng menu khi bảng
có tiêu điểm. Thứ tự, độ rộng và trạng thái hiển thị của cột được lưu cục bộ.
Bộ lọc nhiệm vụ và tài liệu được khôi phục khi mở lại màn hình.

## Kiểm thử và benchmark độc lập

Mở **Kho mã** để xem danh sách đăng ký cục bộ. Khi khởi động hoặc chọn **Làm
mới**, Dashboard dò các checkout Git trong thư mục đã cấu hình ở Storage và
đọc lại các liên kết đã lưu. Danh sách có **Trạng thái Git** và **Trạng thái
kiểm chứng**. Chọn **Kiểm chứng cần xử lý** để tìm checkout hoặc commit không
khả dụng, hoặc hồ sơ không tương thích. **Liên kết sẵn sàng** nghĩa là registry
đã kiểm tra checkout, revision và liên kết với hồ sơ nếu có. Xem các điều kiện
chạy tác vụ trong Kiểm thử hoặc Đo kiểm. Nhấp phải tiêu đề để chọn cột. Chọn
một dòng để xem checkout, HEAD, manifest, upstream cục bộ và thời điểm **Quan
sát lần cuối**.

Chọn **Sửa liên kết** để theo HEAD, ghim một commit chính xác hoặc chọn hồ sơ
sản phẩm. Thao tác lưu kiểm tra checkout, commit và liên kết với hồ sơ trước
khi cập nhật. Nếu xác minh thất bại, hộp thoại nêu lý do và giữ cấu hình đã lưu.
Thay đổi registry chỉ có hiệu lực sau khi ghi cài đặt thành công. Nếu lưu
thất bại, liên kết hoặc kho đang chọn được giữ nguyên. Hãy kiểm tra tệp cài
đặt và quyền ghi trước khi thử lại.
Revision và hồ sơ vẫn được lưu khi không khả dụng và xuất hiện trong chi tiết
kho mã. **Dùng để kiểm chứng** và liên kết kho mã trong Tổng quan phát triển
kiểm tra lại binding trước khi đặt ngữ cảnh dùng chung. Nếu binding không khả
dụng hoặc revision của tác vụ đã đổi, Tổng quan nêu lý do và giữ nguyên trang.
Registry kiểm
tra danh tính và lịch sử đã ghi nhận trước khi dùng lại liên kết tại đường
dẫn được khôi phục. Khi đổi thư mục dò, các liên kết cũ vẫn được giữ và đánh
dấu nếu nằm ngoài thư mục mới. Phạm vi **Mọi kho mã** trong Tổng quan phát
triển dùng các liên kết trong thư mục dò và không gian Testing để tổng hợp
kiểm chứng. Chi tiết phạm vi nêu rõ khi việc dò tìm chưa đầy đủ và lý do.
Vẫn có thể chọn từng liên kết nằm ngoài thư mục dò.

Chọn **Gỡ liên kết không còn dùng** trong menu chuột phải của bảng. Có thể
gỡ liên kết không hoạt động khi xác nhận checkout đã mất, thư mục không còn
dấu hiệu Git, hoặc checkout nằm ngoài thư mục dò đã xác minh. Menu giải
thích lý do chưa thể gỡ, chẳng hạn khi liên kết đang được chọn để kiểm chứng
hoặc checkout trong thư mục dò đang được bảo vệ. Khi xác nhận, revision đã
lưu và liên kết với hồ sơ sẽ bị xóa khỏi registry. Tệp trong checkout, hồ sơ
sản phẩm và bằng chứng kiểm chứng vẫn được giữ trên đĩa. Mở
**Công cụ & Môi trường** để xem công cụ và điều kiện của hồ sơ đã chọn.

Trong **Kiểm thử**, xem kho mã, commit chính xác và hồ sơ sản phẩm ở khung
thông tin. Mở **Cấu hình** để sửa các đầu vào đó hoặc chọn trình biên dịch đã
đối chiếu. Chọn **Tìm phép kiểm** trong **Danh sách phép kiểm**, sau đó tìm kiếm
hoặc lọc theo loại, khả năng thực thi hoặc kiểu tích hợp. **Thực thi cục bộ**,
**Chỉ dùng cho fixture** và **Chỉ để tham khảo** mô tả kiểu tích hợp của adapter.
Danh sách và khung chi tiết hiển thị
riêng khả năng thực thi và kết quả trong phiên hiện tại. **Tổng quan** hiển thị
các điều kiện, lý do bị chặn và hướng xử lý. Kiểm tra bản xem trước thành công
trong **Chẩn đoán**, rồi cấp quyền qua **Chạy lệnh đã duyệt**. Nút **Hủy lượt
chạy** khả dụng khi engine ghi nhận lượt đang chạy. Phép kiểm đang xem trước
hoặc đang chạy vẫn hiện khi đổi bộ lọc. **Kết quả** hiển thị commit, thời điểm,
thời lượng, các số liệu đã ghi và liên kết đến báo cáo đã lưu. Tỷ lệ thực thi
lấy số ca đã chạy chia cho tổng số ca nếu adapter cung cấp đủ số liệu cho tổng
đó. Tỷ lệ đạt lấy số ca đạt chia cho tổng số ca đạt và lỗi. PASS là kết quả
kỹ thuật của phép kiểm đã chọn. Chủ dự án nghiệm thu qua quy trình riêng.
**Chẩn đoán** hiển thị lỗi, các bước, mã thoát và thời lượng nếu có. Có thể
chuyển giữa JSON gốc và trích đoạn stdout hoặc stderr đã ghi, tìm kiếm và sao
chép đầu ra đang hiện. Báo cáo lưu đường dẫn và mã băm của log gốc.

Dùng **Báo cáo kiểm thử** để tìm phép kiểm, commit hoặc mã lượt chạy, lọc theo
kết quả gồm cả ERROR, sắp xếp và điều chỉnh độ rộng cột. Chọn một hàng đang
hiện để xem bằng chứng hoặc xuất JSON của lượt đã hoàn tất. Nếu bộ lọc ẩn
hàng đó, hãy chọn hàng khác trước khi xem hoặc xuất. Lượt kiểm thử đang chạy
vẫn tiếp tục khi chuyển trang.
Trong **Benchmark**, chọn tác vụ đo và xem trước lệnh trước khi cấp
quyền. Lịch sử benchmark hiển thị mẫu đã lưu hoặc số đo tổng hợp, với chú
giải theo mili giây. Trong **Báo cáo và bằng chứng**, mở **Báo cáo lượt chạy**
để xem báo cáo đã hoàn tất, **Bằng chứng chất lượng** để xem kết quả đã ghi và
hiệu lực, hoặc **Theo dõi lượt chạy** để xem lượt đang chạy, đang hủy và bị
gián đoạn. Theo dõi lượt chạy hiển thị trạng thái thực thi, tiến độ, thời
gian đã chạy khi có dữ liệu và cho phép mở chi tiết lượt chạy. Chọn Đang chạy,
Đang hủy hoặc Bị gián đoạn để lọc trước khi phân trang. Số đếm theo vòng đời
phản ánh phạm vi kho mã, phép kiểm, tìm kiếm và ngày. Khi chỉ quét một phần,
giao diện hiển thị số đếm của các trạng thái đã quan sát được. Dùng **Bộ lọc**
để chọn ngày theo UTC. Bộ lọc kết quả đã lưu tiếp tục áp dụng khi được tải.
Khi chọn trạng thái vòng đời, trạng thái đó thay bộ lọc kết quả trong lượt xem
hiện tại.

Trong **Bằng chứng chất lượng**, chọn bằng chứng tiêu chí đã ghi trong sổ quản
lý phát triển hoặc báo cáo so sánh từ hồ sơ bằng chứng cục bộ. Mỗi quan sát
hiển thị thời điểm, phiên bản kế hoạch đã ghi và hiệu lực. Có thể mở đúng cập
nhật trong Tiến độ và nhật ký hoặc kế hoạch trong Lộ trình và kế hoạch. Mở
**Thông tin kỹ thuật** để xem hiện vật và nguồn gốc khả dụng. Danh sách chứa
tối đa sáu bản ghi tiến độ gần đây, tám quan sát mỗi bản ghi và có thông báo
khi phạm vi chỉ bao phủ một phần. Nếu báo cáo so sánh hiển thị **Chưa cấu hình**,
mở cài đặt hồ sơ bằng chứng và cung cấp commit cơ sở chính xác.

Trong Báo cáo lượt chạy, menu **Bộ lọc** chứa ô ID phép kiểm chính xác và các
thao tác lưu, áp dụng hoặc xóa bộ lọc. Thanh công cụ cho biết khi bộ lọc nâng
cao đang được áp dụng. Có thể chép toàn bộ ID lượt chạy từ
menu của hàng. Cột **Trạng thái** mặc định được ẩn và có thể bật lại trong
**Cột**. Ngày hiển thị và khoảng ngày tùy chỉnh bao gồm cả hai đầu mút theo
UTC. Hồ sơ đã quét được lọc và sắp xếp trước khi phân trang. Khi chỉ quét
được một phần, tổng số được đánh dấu là tạm thời.

Mở báo cáo để xem tổng quan, kết quả, nguồn gốc, hiện vật và nhật ký hoặc JSON
gốc. Trong Kết quả, **Tìm mốc đối chiếu** tìm trong kho mã của lượt đã chọn
trên phạm vi rộng hơn trang hiện tại. Tab Kết quả liệt kê các số đo đã ghi
kèm đơn vị. Đối chiếu kiểm tra tính tương thích của báo cáo và hiển thị các
số đo có ở cả hai lượt cùng mức chênh lệch. Mẫu đo đã ghi được hiển thị khi
có dữ liệu. Khi chọn mốc khác, kết quả đối chiếu trước đó được xóa. Giao diện
thông báo khi chỉ quét một phần hoặc danh sách mốc bị giới hạn.

Chọn các hàng để xuất cùng bộ trường tóm tắt ra CSV, JSON, XML tương thích Excel
hoặc PDF. Có thể xuất JSON đầy đủ cho một lượt đã hoàn tất. Lựa chọn nhiều hàng
áp dụng cho trang đang hiển thị. Theo dõi lượt chạy và Báo cáo lượt chạy lưu
bộ lọc và bố cục cột riêng.

Dùng đường dẫn tuyệt đối tới `rustc` native đã duyệt. Khi dùng Rustup,
lấy đường dẫn bằng `rustup which rustc`. Ví dụ sau xem trước và chạy kiểm
thử phần mềm sau khi chủ dự án duyệt bản xem trước.

```powershell
$target = @('-Repository', $checkout, '-Revision', $commit, '-Engine', $rustc)
./scripts/run-verification.ps1 -Action Discover -Repository $checkout -Revision $commit -Engine $rustc
$preview = '{"checkId":"rust-test"}' |
    pwsh -NoProfile -NonInteractive -File scripts/run-verification.ps1 -Action Preview @target |
    ConvertFrom-Json
# Review the preview before supplying authorization.
$run = @{
    checkId = 'rust-test'
    fingerprint = $preview.result.fingerprint
    authorized = $true
    runId = [guid]::NewGuid().ToString('N')
}
$run | ConvertTo-Json -Compress |
    pwsh -NoProfile -NonInteractive -File scripts/run-verification.ps1 -Action Run @target
```

Trong **Cấu hình** của Testing hoặc **Chi tiết cấu hình** của Benchmark,
có thể gõ hoặc bấm mũi tên để chọn **Kho mã**, **Commit đã ghim**,
**Hồ sơ sản phẩm** và **Trình biên dịch Rust đã đối chiếu**. Khi chọn kho,
Dashboard quét lịch sử Git cục bộ và hồ sơ đã lưu ở chế độ nền.
**Làm mới danh sách** đọc lại các thay đổi. Chọn một mục sẽ điền đường dẫn
hoặc SHA đầy đủ.

- Checkout chọn trong Kiểm thử hoặc Đo kiểm áp dụng cho phiên kiểm chứng
  tương ứng. Các checkout dùng gần đây được lưu riêng với danh sách đăng ký.
- **Sửa liên kết**, Kiểm thử, Đo kiểm và cài đặt không gian làm việc dùng cùng
  bộ chọn commit. Danh sách gồm các commit có thể truy cập từ HEAD và các ref
  cục bộ, sắp từ mới đến cũ. Tìm theo nội dung hoặc một phần SHA. Bộ chọn đánh
  dấu HEAD và lưu SHA đầy đủ của commit đã chọn. Dùng nút làm mới trong bộ
  chọn để đọc lại các ref cục bộ.
- Trong **Sửa liên kết**, **Theo HEAD** xác định HEAD khi registry đọc checkout.
  **Ghim commit chính xác** mở bộ chọn và xác minh commit trước khi lưu.
  Các màn hình cấu hình khác dùng một commit chính xác.
- Danh sách hồ sơ lọc theo kho và commit đã chọn. Bấm **Tạo hồ sơ kiểm thử
  phần mềm**, lưu và gắn hồ sơ đã rà soát trong **Công cụ & Môi trường**,
  hoặc dùng **Duyệt…** để thêm tệp JSON tương thích.
- Ô trình biên dịch điền sẵn trình biên dịch Rust đã liên kết trong **Công cụ &
  Môi trường** nếu có. Mở danh sách thả xuống để chọn toolchain đã cài hoặc
  trình biên dịch dùng gần đây, hoặc bấm **Duyệt…** để chọn tệp thực thi cục bộ.

Trong tab **Phiên AI** của Testing, gõ Task ID hoặc chọn ID đã dùng gần đây.
Gõ ID rồi rời ô nhập để lưu vào danh sách gần đây.

Với CLI, Interface, Contracts, Remote và Database, chọn kho mã và commit
chính xác, rồi dùng **Tạo hồ sơ kiểm thử phần mềm** trong cấu hình. Công cụ tạo
hồ sơ nháp từ các phép kiểm đã commit và lưu trong output Storage đã cấp. Rà
lại chương trình, phụ thuộc, phạm vi kiểm thử và kho liên quan trước khi xem
trước và duyệt lệnh. Rust có bộ test đầy đủ, từng bộ test tích hợp, kiểm tra
biên dịch và Clippy. Interface có các nhóm unit test, script test, TypeScript,
kiểm tra hợp đồng và ranh giới, nhóm kiểm thử trình duyệt và build production.
Remote ghim commit của Contracts và Database; thiếu công cụ hoặc phụ thuộc đã
rà soát thì phép kiểm bị chặn.

Benchmark bộ test Cargo release (kể cả toàn bộ target), kiểm tra Cargo đã
làm nóng, các nhóm unit test Interface, kiểm tra TypeScript và build Vite
production đo 20 lượt sau một lượt làm nóng, bao gồm chi phí của lệnh đã mô
tả. Workload CLI help và tìm linh kiện vẫn có. Báo cáo có mẫu đo gốc hiển thị p50, p90, p95, p99, nhỏ nhất,
lớn nhất, trung bình, khoảng biến thiên, độ lệch chuẩn, phương sai, tổng thời
gian, hệ số biến thiên và số lượt workload mỗi giây. Tiến trình đã hoàn tất
có thêm thời gian CPU user/kernel, mức sử dụng CPU so với một lõi và bộ nhớ
đỉnh. Linux đo RSS lớn nhất của tiến trình con đã thu hồi; Windows đo bộ nhớ
commit đỉnh của job. Hai cách đo bộ nhớ có định nghĩa riêng. Trên Linux còn có số lỗi trang nhẹ/nặng,
số thao tác nhập/xuất hệ thống tệp và chuyển ngữ cảnh tự nguyện/không tự nguyện.
Trên Windows có lỗi trang của job, số tiến trình, số thao tác và byte I/O.
Runner ghi tài nguyên từng mẫu, số ca và thời lượng từng bộ kiểm thử được
báo cáo, cùng dung lượng artifact đã xác minh. Chỉ số chưa đo không có giá trị.
Kết quả Testing và Measurements của Benchmark có biểu đồ đường, bậc, miền,
cột, phân bố, hộp, bản đồ nhiệt và phân tán, kèm chi tiết khi rê chuột. Mỗi
biểu đồ có đường trục rõ ràng, vạch chia, tên trục, đơn vị và số quan sát có
dữ liệu. Nút **Dữ liệu…** mở giá trị và nhãn từng quan sát. Khi chỉ có một
giá trị ghi nhận, biểu đồ ghi giá trị trực tiếp. Cả tám kiểu vẫn chọn được.
Kiểu đường, bậc và miền hiển thị các điểm riêng lẻ đến khi có quan sát liên
tiếp; biểu đồ hộp một giá trị thu về giá trị đã ghi nhận và bản đồ nhiệt một
giá trị hiển thị một ô. Các quan sát thiếu để trống. Khi lượt chạy kết thúc trước khi đo đủ mẫu, trang
Measurements ghi số mẫu chưa hoàn tất. Mở **Chẩn đoán thực thi** để xem các
bước chạy đã quan sát riêng với mẫu đo benchmark.
Lịch sử benchmark tương thích có biên độ độ trễ và xu hướng tài nguyên.
Báo cáo JSON trình duyệt có kết quả đúng kỳ vọng, ngoài kỳ vọng, không ổn định,
bỏ qua, số lượt thử và thời lượng. Báo cáo component palette của chủ dự án có
độ trễ tìm kiếm theo quy mô, truy vấn, số kết quả, thời gian tạo chỉ mục,
các pha thumbnail CPU và vòng đời tài nguyên mô hình.
Biểu đồ bộ nhớ hiển thị giá trị đỉnh theo mẫu hoặc bước chạy. Báo cáo tổng hợp
của chủ dự án chỉ hiện chỉ số được cung cấp. Phép đo phần mềm chưa chứng minh
hiệu năng thiết bị vật lý.

Testing và Benchmark đặt mã nguồn, phụ thuộc, tệp build trung gian và chương
trình thực thi trong thư mục tạm cục bộ thuộc dữ liệu ứng dụng. CIRNET Storage
đã chọn vẫn lưu trạng thái lượt chạy, báo cáo, log và artifact chủ dự án.
Runner xóa thư mục thực thi cục bộ sau lượt chạy thành công, thất bại hoặc
bị hủy khi việc dọn tiến trình đã được xác nhận. Nếu chưa xác nhận dọn tiến
trình hoặc không xóa được thư mục tạm, runner giữ lại thư mục và ghi lý do.
Unit test Interface còn ghim lựa chọn artifact Contracts ngoại tuyến và bốn
tệp cache đã rà soát theo SHA-256 khi xem trước; runner sao chép chúng và đổi
đường dẫn lựa chọn sang thư mục tạm cục bộ. Phép kiểm Interface đã rà soát có
thể đặt `artifactRoot` tuyệt đối chứa `selection.json` và các artifact đã khóa,
cùng `dependencyRoot` tương ứng. Khi revision sử dụng API giao bài, bước xem
trước kiểm tra các operation tương ứng trong Remote OpenAPI.
**Nhật ký chạy** mở cửa sổ cập nhật
trong và sau Testing hoặc Benchmark. Thư mục báo cáo mỗi lượt chứa
`run-events.jsonl` có thời gian (staging, lệnh, mẫu đã đo, kết quả) cùng
`*.stdout.log` và `*.stderr.log` của từng lệnh, ghi khi output xuất hiện.
Lượt gián đoạn giữ phần log trong giới hạn, ghi độ đầy đủ và hash.

Chọn `rust-benchmark` để đo phần mềm. Engine chạy khởi động một lần và đo
20 lần. `History` liệt kê các lượt chạy đã hoàn tất gần đây. Với màn hình
theo dõi và báo cáo, `Activity` đọc một trang trạng thái đang chạy, bị gián
đoạn hoặc đã hoàn tất từ kho bằng chứng cục bộ đã chọn. Lệnh nhận `kind`,
`status`, `state` (`active`, `completed` hoặc `interrupted`), `search`,
`from`, `to`, `limit` và `offset`. Ngày dùng mốc UTC và khoảng ngày bao
gồm cả hai đầu. Bỏ `repositories` để dùng kho mã đã chọn, hoặc truyền một
mảng đường dẫn gốc worktree cục bộ đã duyệt. Dùng `nextOffset` để đọc
trang tiếp theo. `truncated` cho biết đã chạm giới hạn quét. Xem toàn bộ
báo cáo qua `Status` và `Export` với `runId`. `Cancel` cũng nhận `runId`.
`Compare` nhận `runId` ứng với candidate và
`baselineRunId`, rồi kiểm tra khả năng so sánh giữa hai phép đo. Dùng [CLI
chất lượng hiện có](#quản-lý-chất-lượng-hợp-nhất) để xem danh mục adapter rộng
hơn, phân tích ảnh hưởng, tái sử dụng bằng chứng và dùng fixture tích hợp.
[Benchmark Agent](behavioral-evaluation.md) là tùy chọn với quyền riêng.

### Hồ sơ kiểm chứng sản phẩm

Trong **Kiểm thử** hoặc **Benchmark**, đặt **Hồ sơ sản phẩm** thành tệp
JSON đã review cho worktree và revision chính xác đã chọn. CLI dùng cùng hồ
sơ và engine.

```powershell
./scripts/run-verification.ps1 -Action Discover -Repository $checkout -Revision $commit -ProductProfile $profile
```

Đặt `$profile` thành đường dẫn tuyệt đối trên máy cục bộ. Hồ sơ gắn checkout
và revision sản phẩm, bộ chọn workload đã review, tệp thực thi, hướng dẫn
chủ quản và vị trí phụ thuộc. Review lệnh và điều kiện tiên quyết trong
Preview. Sau khi được phép, truyền fingerprint trả về vào yêu cầu Run hiện
có. Xem trước lại khi hồ sơ hoặc source thay đổi. Giữ kết quả thô và chỉ so
sánh các lượt chạy có workload và môi trường đo tương thích.

Ví dụ, tạo hồ sơ cục bộ cho phép kiểm ranh giới của Interface từ checkout đã
review, commit đầy đủ và đường dẫn Node đã cài.

    @{
        schemaVersion = 1
        repository = $checkout
        revision = $commit
        checks = @(@{
            id = 'npm:check:boundaries'
            adapter = 'npm-node'
            selector = 'check:boundaries'
            executable = $node
            ownerGuide = 'docs/en/contributing/verification.md'
        })
    } | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $profile -Encoding utf8

Các bộ chọn sản phẩm hỗ trợ kiểm thử Cargo, Clippy, script Node trực tiếp,
Vitest, Playwright, ESLint và benchmark bảng linh kiện Interface. Dùng
dependencyRoot cho thư mục phụ thuộc sẵn có khi phép kiểm yêu cầu. Chọn cache
trình duyệt cục bộ đã review qua browserRoot cho Playwright. Bước dò hiển thị
điều kiện còn thiếu. CMake/CTest và RTL dùng engine kiểm chứng hiện có của
chủ quản.

## Context lịch sử và các giao diện kỹ thuật được duy trì

[Snapshot Context đã nhập](../../management/context/project-state.md) là
lịch sử chỉ đọc. Testing đọc snapshot này từ checkout của chính mình khi
tra cứu lịch sử. [Hồ sơ quản trị gốc](https://github.com/cirnetlab/cirnet-context/blob/bbe97ecb7cd8ffd0bc24dd3128b3b34bebb862bf/AGENTS.md)
ghi lại thẩm quyền có hiệu lực tại thời điểm nhập. Việc đổi nguồn chính thức
hoặc chủ quản cần chủ dự án cho phép qua quy trình chuyển giao bên dưới.

### Manifest chuyển đổi và chủ quản hồ sơ đề xuất

[Manifest tệp](../../management/context/migration-manifest.json) ghim commit
Context `bbe97ecb7cd8ffd0bc24dd3128b3b34bebb862bf` và cây
`24f6fc9a9c86f28ba9dba8aac82026272069bf0c`. Đối chiếu cục bộ với baseline
Testing `d1923f3bb8dfb8bb064db469038f4f4355bdc53a` đã kiểm tra đủ 73 tệp
nguồn. Bản nhập gồm 24 tệp vận hành và 22 tệp lịch sử. Gói Git phục hồi giữ
27 tệp chỉ có trong snapshot, gồm kiến trúc, Rules, Skills và Project
Instructions gốc. Các byte của bản nhập khớp nguồn ngoài 103 thay đổi liên
kết liệt kê trong manifest. [Giấy phép Context](../../management/context/LICENSE)

| Hồ sơ | Ánh xạ được giữ và chủ quản sau khi được phép chuyển giao |
| --- | --- |
| Lộ trình, milestone, kế hoạch, tiến độ và lịch sử hiện hành | `management/development-plans.json` của Testing là sổ kế hoạch hiện hành duy nhất. [Lộ trình đã nhập](../../management/context/roadmap.md) và [trạng thái đã nhập](../../management/context/project-state.md) giữ ưu tiên, yêu cầu, phụ thuộc và điểm chặn cũ. |
| Nhiệm vụ cũ còn mở | Các ID ổn định NV-003 và NV-004 giữ IN_REVIEW, NV-005 giữ APPROVED. Các ID tương ứng trong sổ kế hoạch là `nv-003`, `nv-004` và `nv-005`. Hai nhiệm vụ đang review chưa đủ điều kiện thực thi. NV-005 giữ phạm vi đã duyệt. [Hồ sơ đã niêm phong](../../management/context/tasks/README.md) giữ nguyên trạng thái, phê duyệt và bằng chứng gốc. |
| Quyết định và vấn đề | Testing giữ `DEC-001` đến `DEC-011` và các vấn đề mở `ISSUE-001`, `ISSUE-004`, `ISSUE-005` trong [chỉ mục quyết định](../../management/context/decisions.md) và [chỉ mục vấn đề](../../management/context/known-issues.md). Hồ sơ quản trị được áp dụng phải ghi nhận mọi thay thế được phép và giữ lịch sử quyết định trước đó. |
| Hồ sơ lịch sử | `NV-001`, `NV-002`, `NV-006`, `NV-007`, `NV-008`, `NV-009`, `NV-010`, `NV-011`, hai vấn đề đã giải quyết `ISSUE-002` và `ISSUE-003`, cùng [lịch sử theo ngày](../../management/context/archive/changelog.md) nằm trong kho đã niêm phong. Giữ ID, trạng thái, tham chiếu phê duyệt, liên kết bằng chứng và gói Git đã kiểm tra. |
| Thực thi, Rules và bằng chứng | [Task Continuity](task-continuity.md) trong từng worktree chủ quản giữ checkpoint, Task Key và liên kết kho mã. Rules, Skills kỹ thuật và [nguồn kiến trúc](../policies/architecture.md) giữ chủ quản hiện hành. Engine kiểm chứng và chủ dự án sản phẩm giữ bằng chứng của mình. Giữ revision chính xác và công bố giới hạn truy cập bằng chứng cục bộ. |

Đối chiếu tại các revision đã review cho thấy nội dung khớp và sổ kế hoạch
không có xung đột. Bản nhập giữ các hạng mục lộ trình sản phẩm đang hoãn,
phạm vi chưa giải quyết và hồ sơ còn chờ review. Trình đọc lịch sử tra cứu
được ID chính xác, kể cả hồ sơ đã lưu. Chủ dự án cần review ID nguồn, yêu
cầu, phụ thuộc, nghiệm thu còn chờ và bằng chứng trước khi trao thẩm quyền
cho ánh xạ kế nhiệm.

## Đọc và kiểm tra bằng Python

Lõi Rust cũng đọc hồ sơ Markdown đã chuẩn bị và trả kết quả truy vấn dưới
dạng văn bản và JSON.

Chạy từ checkout CIRNET Testing với Python 3.10 trở lên và thư viện chuẩn.

```powershell
python -I -B management/records.py get NV-004
python -I -B management/records.py get DEC-008
python -I -B management/records.py history 2026-12-07
python -I -B management/records.py validate
python -I -B management/records.py validate --verify-import
```

Mỗi ID phân giải đến đúng một hồ sơ. Lệnh kiểm tra đối chiếu vị trí theo vòng đời, liên kết cục bộ và mã băm kho lịch sử. Tùy chọn kiểm tra nhập liệu đối chiếu thêm mã băm ban đầu của hồ sơ đang hoạt động. Các phép kiểm chạy trên cây tệp cục bộ. Dùng gói chuyển đổi đã giữ lại để phục hồi cây nguồn gốc và các đối tượng phục hồi.

## Ranh giới Task Engine

[Task Engine native](../../management/task-engine-poc/Cargo.toml) mở rộng crate Giai đoạn 2 tại đường dẫn hiện có. Engine đọc các đối tượng Git gốc của `management/context/` từ mã commit chính xác gồm 40 ký tự hệ thập lục phân có sẵn cục bộ trong worktree CIRNET Testing được chọn. Engine kiểm tra manifest nhập liệu, giấy phép Context, danh sách tệp và nội dung kho lịch sử đã niêm phong trước khi xác thực hồ sơ và trả kết quả. Trình đọc dùng Git object cục bộ và vô hiệu hóa kết nối tới remote. [Nguồn upstream và thông báo giấy phép](../../management/task-engine-poc/PROVENANCE.md)

| Ranh giới | Hợp đồng |
| --- | --- |
| Lập kế hoạch và tương thích | Lõi mô hình hóa Dự án → Lộ trình → Milestone → Đặc tả → Kế hoạch → Nhiệm vụ, với tham chiếu repository và phụ thuộc tường minh. Mỗi ID CIRNET ổn định có đúng một hồ sơ Markdown. Nhiệm vụ, quyết định và vấn đề đã nhập giữ nguyên vòng đời và nguồn gốc ghi nhận. Các liên kết kế hoạch, repository, phạm vi được phép ghi và phụ thuộc còn thiếu được báo là chưa xác định. |
| Thực thi và nghiệm thu | Task Continuity quản lý tiến độ thực thi. Phê duyệt phạm vi, nộp bằng chứng và nghiệm thu của chủ dự án là các sự kiện riêng. Hồ sơ hoàn thành đã nhập mà thiếu bằng chứng nghiệm thu đã xác minh mang trạng thái `completion-unverified` và không đáp ứng điều kiện phụ thuộc. Công việc tiên quyết bị hủy cần có nhiệm vụ thay thế được phê duyệt tường minh và đã xác minh nghiệm thu. |
| Trạng thái sẵn sàng | Lõi xác thực toàn bộ tập hồ sơ trước khi lọc. Metadata sai, ID trùng, tham chiếu không hợp lệ, tự phụ thuộc và chu trình đều gây lỗi. Nhiệm vụ đủ điều kiện khi đã xác minh phê duyệt phạm vi và thỏa điều kiện nghiệm thu của các công việc tiên quyết, kể cả ở cấp milestone. `next` chọn số thứ tự milestone nhỏ nhất, sau đó chọn mức ưu tiên số nhỏ nhất, rồi chọn ID nhiệm vụ đầu tiên theo thứ tự từ điển. |
| Milestone và công việc đang thực hiện | Tóm tắt milestone thống kê số nhiệm vụ đã nghiệm thu và đang review. Hồ sơ đang thực hiện hiện trạng thái `continuity` và hướng Agent đến checkpoint hiện có. Hồ sơ đang review nằm ngoài lựa chọn công việc mới. |

### CLI native

Chạy từ checkout CIRNET Testing với toolchain Rust được hỗ trợ và
[môi trường artifact đã cấp](distribution.md#dùng-lại-phiên-artifact-của-task).
Các lệnh sau dùng commit mốc Giai đoạn 2 để xem dữ liệu đã nhập trong kho chuẩn bị.

```powershell
$engine = 'management/task-engine-poc/Cargo.toml'
$source = @('--json', '--repo', (Get-Location).Path, '--rev', 'a0ba3a4d7ad0f8928ce0f7d34953fad27f1c1f98')
cargo run --offline --locked --manifest-path $engine -- @source validate
cargo run --offline --locked --manifest-path $engine -- @source explain NV-005
cargo run --offline --locked --manifest-path $engine -- @source context NV-005
cargo run --offline --locked --manifest-path $engine -- @source next
```

Đặt `--json` đầu tiên để nhận kết quả JSON có tính xác định theo `schemaVersion: 1` với `revision`, `authority` và `result`. Bỏ tùy chọn này để nhận định dạng dễ đọc. Mã thoát `0` báo thành công, kể cả khi `next` trả về `null` vì không có nhiệm vụ đủ điều kiện. Mã thoát `2` báo lỗi qua stderr.

Với hồ sơ repository có cấu trúc, đặt `--bind ID PATH` sau `--rev FULL_COMMIT` và trước lệnh truy vấn để kiểm tra liên kết cục bộ. Đường dẫn phải là gốc worktree Git có origin HTTPS và revision HEAD chính xác như trong hồ sơ. Phép kiểm dùng metadata Git cục bộ. Liên kết lịch sử chỉ ghi nguồn gốc và không cấp quyền làm việc hiện tại.

| Lệnh | Kết quả |
| --- | --- |
| `project`, `bindings`, `roadmap`, `milestones`, `specs`, `plans`, `plan ID` | Xem hồ sơ lập kế hoạch, tham chiếu nguồn và liên kết repository. |
| `tasks [--state STATE]`, `task ID`, `record ID`, `ready`, `blocked`, `in-review` | Liệt kê hoặc xem công việc hiện tại và lịch sử. Bộ lọc trạng thái cũng nhận `continuity`, `accepted`, `cancelled` và `completion-unverified`. |
| `explain ID`, `next`, `context ID`, `validate` | Xem phụ thuộc và lý do bị chặn, chọn công việc, lấy tham chiếu thực thi hoặc xác thực kho hồ sơ. |

Xem `plan ID`, chọn bằng `next` rồi lấy `context ID`. Mỗi tham chiếu cung cấp revision, đường dẫn tương đối trong kho, SHA-256 và tên các mục có liên quan nếu có. Dùng `git show "<revision>:management/context/<source.path>"` cho hồ sơ đã commit hoặc mở `generations/<revision>/files/<source.path>` trong fixture. Xác minh mã băm hồ sơ và đọc các mục được nêu để có đầy đủ yêu cầu, ràng buộc, phần loại trừ, tham chiếu kỹ thuật, tiêu chí nghiệm thu và Rules, Skills áp dụng. Kiểm tra liên kết repository, phạm vi được phép ghi, phê duyệt, bằng chứng, điều kiện dừng và checkpoint Task Continuity nếu có trước khi bắt đầu công việc đã được cấp quyền. Bản nhập liệu đã commit còn các liên kết chưa xác định và báo không có nhiệm vụ đủ điều kiện. Trạng thái `staged-read-only` xác định định dạng kết quả lịch sử. Dùng `scripts/development-plan.ps1 -Action Context` với đúng kế hoạch được chủ dự án duyệt để lấy ngữ cảnh hiện hành.

### Giao dịch trên fixture giả lập

Tạo fixture tại đường dẫn mới dạng `fixture-<lowercase-name>` bên dưới thư mục tạm của hệ điều hành, bên ngoài các checkout Git. Kế hoạch kèm theo có hai liên kết repository giả lập. `FIX-DEPENDENT` đủ điều kiện sau khi kết quả hoàn thành của `FIX-PREREQUISITE` được nghiệm thu.

```powershell
$fixture = Join-Path ([IO.Path]::GetTempPath()) ('fixture-' + [guid]::NewGuid().ToString('N'))
cargo run --offline --locked --manifest-path $engine -- --json fixture-init $fixture
cargo run --offline --locked --manifest-path $engine -- --json --fixture $fixture plan FIX-PLAN
cargo run --offline --locked --manifest-path $engine -- --json --fixture $fixture next
cargo run --offline --locked --manifest-path $engine -- --json --fixture $fixture context FIX-PREREQUISITE
```

| Cú pháp sau `--fixture PATH` | Kết quả |
| --- | --- |
| `preview REV (OP PATH EXPECTED_SHA256_OR_NONE INPUT_FILE)+` | Xác thực và hiển thị chính xác thay đổi hồ sơ, mã băm cũ, mã băm mới, tham chiếu hồ sơ bị ảnh hưởng và nội dung biên nhận bắt buộc. |
| `apply REV APPROVAL_ID (OP PATH EXPECTED_SHA256_OR_NONE INPUT_FILE)+` | Xác thực lại cùng yêu cầu và công bố thay đổi bằng biên nhận khớp của chủ fixture. |
| `recover` | Xử lý lần công bố đang chờ hoặc báo xung đột. |

Dùng `create`, `edit` hoặc `transition` cho `OP`. Dùng revision hiện tại của fixture, đường dẫn tương đối trong kho, mã băm hồ sơ dự kiến chính xác (`none` khi tạo mới) và tệp đầu vào UTF-8. Sau khi duyệt đúng bản xem trước, chủ fixture đặt nội dung `requiredOwnerReceiptBytes` qua kênh ngoài CLI tại `owner-approvals/<approval-id>.txt` và giữ nguyên byte LF. Biên nhận ràng buộc định danh fixture và mã băm bản xem trước. ID phê duyệt chỉ dùng để tìm biên nhận đó.

Phê duyệt phạm vi và nghiệm thu fixture dùng hồ sơ riêng trong `receipts/`. Phê duyệt phạm vi ràng buộc chính xác các byte của hồ sơ và mã băm tổng hợp từ các hồ sơ kế hoạch, đặc tả, milestone, lộ trình, dự án và repository áp dụng. Biên nhận nghiệm thu ràng buộc các byte của nhiệm vụ, phạm vi đã duyệt và bằng chứng đã nộp trước đó. Phạm vi đã nghiệm thu là bất biến. Các biện pháp này dựa vào chủ fixture cục bộ đáng tin cậy và các tiến trình phối hợp. Chúng không cung cấp xác thực độc lập người duyệt hay bảo vệ trước chương trình độc hại dùng chung tài khoản hệ điều hành.

Giao dịch dùng khóa hệ điều hành với thời gian chờ hữu hạn, xác thực lại yêu cầu khi đang giữ khóa và ghi lại thao tác, đường dẫn bị ảnh hưởng, mã băm trước và sau cùng tham chiếu phê duyệt. Engine công bố một thế hệ dữ liệu đã niêm phong bằng cách chuyển `CURRENT` nguyên tử trên hệ thống tệp cục bộ của fixture. `recover` kiểm tra `PENDING`, hoàn tất lần công bố hợp lệ đã được cấp quyền hoặc bỏ ý định đang chờ nếu biên nhận bị gỡ trước khi công bố. Trạng thái xung đột hoặc hư hỏng cần được rà soát. Các bảo đảm này áp dụng cho tiến trình đọc, ghi có phối hợp và các thao tác hệ thống tệp cục bộ được hỗ trợ. Khả năng duy trì dữ liệu khi mất điện và công bố vào Context lưu trong Git nằm ngoài phạm vi fixture.

## Thực thi Agent có kiểm soát

Giao diện được duy trì cho fixture cô lập và đánh giá Agent được cấp quyền riêng.

[Bộ điều phối thực thi](../../scripts/task-execution.ps1) dùng kết quả chọn nhiệm vụ và ngữ cảnh thực thi của engine native. `Providers` chỉ dò danh tính và khả năng CLI thật. `Handoff` trả ngữ cảnh chỉ đọc tại commit chính xác. Codex và Claude Code dùng bàn giao Task Continuity cùng loại Agent khi chưa xác minh được giới hạn quyền của provider. Bộ điều phối dựa vào tệp thực thi cục bộ đáng tin cậy. Cờ CLI hoặc mã thoát không xác lập quyền thực thi.

| Thao tác | Kết quả |
| --- | --- |
| `Providers` | Báo độ sẵn có, phiên bản và các cờ CLI đã quan sát. |
| `Handoff` | Đọc ngữ cảnh đã ghim để bàn giao có thẩm quyền trong cùng loại Agent. Dùng `-Repository`, `-Revision` và `-TaskId` nếu cần. |
| `Prepare` cho fixture | Chọn việc đủ điều kiện hoặc checkpoint đang dang dở và mô tả chính xác biên nhận thực thi. |
| `Step` cho fixture | Chạy một bước triển khai hoặc kiểm chứng giả lập có giới hạn. Dùng lại cùng nhiệm vụ Task Continuity khi tiếp tục. |
| `Reconcile -ConfirmStopped` cho fixture | Đối chiếu cùng checkpoint khi chủ fixture xác nhận bước sửa đã dừng và kết quả đúng phạm vi đã có sẵn. |
| `Progress` cho fixture | Khôi phục trạng thái nhiệm vụ, kế hoạch và milestone từ quan sát máy, checkpoint và hồ sơ nghiệm thu riêng. |

Thao tác fixture nhận tệp thực thi `-Engine` đáng tin cậy, thư mục `-Fixture` cách ly, `-BindingsFile` và `-AgentFamily`. Tạo fixture bằng `fixture-init PATH --execution-bases RULES_COMMIT CONSUMER_COMMIT`, với HEAD chính xác của hai repository dùng một lần đặt cạnh fixture dưới thư mục tạm hệ điều hành. JSON liên kết v1 có `schemaVersion: 1` và trường `worktrees` ánh xạ `FIX-RULES` và `FIX-CONSUMER` sang đường dẫn tuyệt đối. Hai origin cục bộ là `https://fixture.invalid/rules` và `https://fixture.invalid/consumer`. Kịch bản kiểm thử có thể chạy lại cung cấp fixture và minh họa biên nhận, phục hồi.

```powershell
./scripts/task-execution.ps1 -Action Providers -AgentFamily codex
./scripts/task-execution.ps1 -Action Progress -Engine $binary -Fixture $fixture -BindingsFile $bindings
./tests/execution/workflow.tests.ps1 -Engine $binary
```

JSON dùng schema phiên bản 1. Thêm `-Human` để xem dạng dễ đọc. Chủ fixture đặt biên nhận chính xác từ `Prepare` bằng thao tác riêng. `Step` đối chiếu biên nhận, mã băm ngữ cảnh, worktree hiện tại và checkpoint trước khi chạy. Bước triển khai và kiểm chứng có một lần chạy mỗi bước. Khi không có kết quả hoặc bị gián đoạn, cần đối chiếu lại. `-Cancel` dừng trước khi khởi chạy. Nếu ngắt đang chạy, cơ chế dọn tiến trình hiện có xử lý việc kết thúc. Fixture và hai worktree dùng khóa cục bộ có thời gian chờ hữu hạn.

Sau triển khai đã quan sát, trạng thái là `verification-pending`. Lệnh `Step` tiếp theo kiểm chứng mà không lặp sửa đổi, rồi dừng ở `awaiting-review`. Chủ fixture dùng giao dịch riêng của Phase 3 để nộp bằng chứng và nghiệm thu điều kiện tiên quyết. Lần gọi tiếp theo mới có thể chọn nhiệm vụ phụ thuộc. Số nhiệm vụ đã kiểm chứng kỹ thuật và đã nghiệm thu được báo riêng. Tự động hóa chỉ ghi các tệp đã chỉ định trong fixture dùng một lần. [Task Continuity và bàn giao](distribution.md#task-continuity) · [Kịch bản fixture](../../tests/execution/workflow.tests.ps1)

## Quản lý chất lượng hợp nhất

[CLI chất lượng](../../scripts/task-quality.ps1) xuất JSON schema phiên bản 1. Lệnh đọc danh mục adapter native và dùng lại lớp kiểm tra Git, Task Continuity, provider và benchmark hiện có. Thêm `-Human` để xem tóm tắt. ID kiểm tra, ID tiêu chí và đường dẫn Git phân biệt hoa thường. Các kiểm tra sắp theo ID, còn từng mục thay đổi Git giữ lớp nguồn và hai đầu đường dẫn khi đổi tên. Bằng chứng, số đo hoặc phạm vi tùy chọn dùng `null` khi thiếu. Yêu cầu bị từ chối trả mã `2` và chẩn đoán `BLOCKED`. Một lần đọc thành công vẫn có thể chứa kết quả `FAIL`, `NOT_RUN` hoặc `BLOCKED`.

| Thao tác | Kết quả |
| --- | --- |
| `Tools` | Danh mục native, phiên bản phát hiện được, điều kiện và lệnh xem trước. |
| `Plan` | Thay đổi, thành phần, kiểm tra bắt buộc, kiểm tra không bị ảnh hưởng và ảnh hưởng chưa rõ. Dùng commit chính xác với `-Baseline` và `-Candidate`. Chỉ thêm `-IncludeWorktree` cho HEAD của candidate. |
| `Normalize` | Đọc kết quả `-Tool` qua `-ArtifactPath` và `-ArtifactSha256`. Giữ danh tính tệp gốc và phân biệt tính nhất quán định dạng với kết quả thực thi đã quan sát. |
| `Applicability` | So sánh đầu vào kỳ vọng và đã ghi trong JSON v1 được ghim. Trả khả năng áp dụng và lý do. |
| `Prepare` / `Execute` | Xem trước hoặc chạy một `-CheckId` giả lập được hỗ trợ. Chủ fixture cung cấp biên nhận chính xác từ bản xem trước bằng thao tác riêng. |
| `Report` | Kết quả của các kiểm tra bắt buộc, quan sát gốc, khả năng áp dụng, trạng thái review và ba miền kiểm thử, benchmark phần mềm và Agent. |

```powershell
./scripts/task-quality.ps1 -Action Tools -Engine $binary -Repository $repo
./scripts/task-quality.ps1 -Action Plan -Repository $repo -Baseline $base -Candidate $head -IncludeWorktree
./scripts/task-quality.ps1 -Action Report -Engine $binary -Repository $repo -Baseline $base -Candidate $head
./tests/quality/workflow.tests.ps1 -Engine $binary
```

Tùy chọn `-RequirementsPath` và `-RequirementsSha256` ghim đối tượng v1 có mảng `requiredChecks`. Mỗi mục có `id` và `criterionIds`. Nghĩa vụ bắt buộc chưa có ánh xạ vẫn hiển thị là còn thiếu. Bản xem trước lệnh của chủ repository không cấp quyền chạy hay loại bỏ phần phạm vi chưa rõ.

`Report` nhận `-TaskId` và `-ManagementRevision` để truy chiếu nhiệm vụ, kế hoạch và milestone đã ghim, và `-ProgressFixture` cùng `-ProgressBindingsFile` để lấy tiến độ Phase 4 hiện có. Có thể đọc claim nghiêm ngặt qua kết quả `report-claim` và checkpoint đã ghim. Dùng `-ClaimCheckId` để liên kết với nghĩa vụ đã biết khi candidate và ánh xạ tiêu chí đã niêm phong cùng khớp. `-SoftwareReportPath` cùng `-SoftwareReportSha256` đọc số đo workload của chủ repository. `-AgentSessionPath` cùng `-AgentManifestSha256` đọc preview hoặc phiên đã ghim. Phiên hoàn tất còn cần `-AgentSummarySha256`, phiên có review độc lập cung cấp `-AgentEvidenceIndexSha256` và `-AgentQualityReportSha256`.

Các giá trị `applicable`, `stale`, `incompatible`, `incomplete` và `unavailable` tách khỏi kết quả kỹ thuật gốc. Muốn dùng lại bằng chứng, phải xác minh đúng phép kiểm, các tiêu chí được bao phủ, đầu vào, công cụ và môi trường. Khi revision nguồn đổi, đầu vào liên quan vẫn có thể tương đương. Nghiệm thu nằm ở hồ sơ quản lý riêng. Báo cáo giữ bằng chứng ở vị trí do chủ sở hữu quản lý và tham chiếu bằng mã băm hoặc danh tính Task Continuity hiện hành.

## Bảng điều khiển Qt

### Mở từ repository trên Windows

Từ thư mục gốc của repository, chạy launcher bằng PowerShell 7.2 trở lên.

~~~powershell
./Start-Dashboard.ps1
~~~

Launcher đối chiếu dấu vân tay mã nguồn Qt và Management Core, kiểm tra hash
của tệp thực thi và các thư viện runtime đã triển khai, rồi mở Dashboard tại
Git HEAD hiện tại. Dùng `-Check` để kiểm tra bản build mà không mở cửa sổ.
Commit ngoài phạm vi hoặc chỉnh tài liệu ngoài các cây mã nguồn native vẫn
có thể dùng lại bản build.

Khi launcher báo thiếu bản build, bản build đã cũ hoặc bị hỏng, dùng
`./Start-Dashboard.ps1 -Build` để chuẩn bị runtime cục bộ mới. Khi build lần
đầu, thêm CMake, Cargo và bộ biên dịch C++ tương ứng với bộ Qt vào PATH.
Nếu CMake cần vị trí Qt, thêm `-QtRoot $qt` với thư mục bộ Qt cục bộ, hoặc
đặt `CIRNET_DASHBOARD_QT_ROOT`. Khi bộ đệm CMake lưu đường dẫn tuyệt đối của
trình biên dịch, launcher thêm thư mục của trình biên dịch vào PATH trong lúc
build rồi khôi phục PATH ban đầu. Bước build dùng `windeployqt` của bộ Qt đã
chọn để triển khai thư viện và plugin nền tảng Windows.

Launcher yêu cầu [root lưu trữ đã cấu hình](distribution.md#lưu-trữ-chung-và-vòng-đời-dữ-liệu).
Launcher cấp phát hoặc dùng lại phiên Dashboard dưới
`<root>/.cirnet-build-output/cirnet-testing/`. `-Build` và `-Check` trả về
workspace và SHA-256 của marker. Dùng lại phiên và bộ Qt ở lần mở tiếp theo.
Nếu đổi trình biên dịch hoặc bộ sinh, cấp phát phiên riêng và chọn phiên đó
bằng `CIRNET_ARTIFACTS_SESSION`.
Dashboard lưu [tùy chọn trong vùng lưu trữ chung](distribution.md#cấu-hình-dashboard)
để có thể thay thế hoặc dọn thư mục build độc lập.

### Build và khởi chạy thủ công

Bảng điều khiển đọc hồ sơ lịch sử từ commit Testing đã ghim và làm mới kế
hoạch đang làm từ sổ Quản lý phát triển cục bộ. Dùng checkout CIRNET Testing
đáng tin cậy, bản build
cirnet-task hiện có và PowerShell 7.2 trở lên. Build với Qt 6.5+ Widgets và
Concurrent, C++20 và CMake 3.22+. Bật kiểm thử khi có thành phần Qt Test.
Áp dụng [môi trường của phiên đã cấp](distribution.md#dùng-lại-phiên-artifact-của-task)
trước khi chạy các lệnh sau.

```powershell
$build = $workspace.paths.cmakeBuild
$log = Join-Path $workspace.paths.logs "qt-$([guid]::NewGuid().ToString('N')).log"
cmake -S desktop -B $build "-DCMAKE_PREFIX_PATH=$qt" -DBUILD_TESTING=ON 2>&1 | Tee-Object -FilePath $log
if ($LASTEXITCODE) { throw 'Qt configure failed.' }
cmake --build $build --config Release 2>&1 | Tee-Object -FilePath $log -Append
if ($LASTEXITCODE) { throw 'Qt build failed.' }
ctest --test-dir $build -C Release --output-on-failure 2>&1 | Tee-Object -FilePath $log -Append
if ($LASTEXITCODE) { throw 'Qt tests failed.' }
./desktop/tests/read-core.tests.ps1 -Engine $binary
& $dashboard --repository $repo --revision $head --engine $binary --pwsh $pwsh
```

Dùng bộ Qt runtime tương ứng với trình biên dịch đã build. Trên Windows, thêm
thư mục bin của Qt vào PATH của phiên làm việc rồi mở cirnet-dashboard.exe từ
thư mục đầu ra. Chọn thư mục Qt, thư mục đầu ra, đường dẫn tệp thực thi và commit
CIRNET Testing chính xác trên máy cục bộ cho các biến trong ví dụ.

Dùng `--verification-storage <path>` để chọn thư mục bằng chứng cục bộ
theo đường dẫn tuyệt đối nằm ngoài worktree Git cho các lượt chạy độc lập.
CLI nhận cùng thư mục qua `-StorageRoot`.

Tổng quan phát triển hiển thị kế hoạch đang làm và kết quả kiểm chứng quan
sát được tại các revision kho mã đã xác minh. Các chỉ số phân biệt dữ liệu
không khả dụng với giá trị bằng không. Tiến độ mốc chỉ tính bằng chứng tiêu chí
hiện hành và còn áp dụng. Tiến độ đã ghi của kế hoạch được hiển thị riêng với
lượt kiểm chứng thực sự đang chạy. Trạng thái nghiệm thu của chủ dự án và
lịch sử đo xuất hiện khi có bằng chứng từ nguồn có thẩm quyền.

Trong Cài đặt, duyệt đến đường dẫn cục bộ đáng tin cậy hoặc điền các mục còn
trống bằng đường dẫn đề xuất. Dùng HEAD hiện tại để điền commit cục bộ chính xác,
sau đó chọn Áp dụng. Cài đặt cũng lưu giao diện sáng hoặc tối, tiếng Anh hoặc
tiếng Việt, cỡ chữ và tùy chọn làm mới màn hình đang mở. Dùng Ctrl+B để thu gọn
thanh bên, Ctrl+F để tìm nhiệm vụ hoặc tài liệu và F5 để làm mới. Nhấp đúp vào
nhiệm vụ hoặc tài liệu để đọc nguồn đã ghim. Dùng Hủy làm mới để dừng yêu cầu
đang chạy. Khi làm mới màn hình thất bại, quan sát trước đó được đánh dấu đã cũ.

**Tiến độ và nhật ký**, **Báo cáo và bằng chứng** và **Lưu trữ** dùng chung
thanh tab rộng bằng vùng nội dung. Nhãn tab giữ chiều rộng theo nội dung và
có thể cuộn khi thiếu chỗ. Dùng phím Trái và Phải khi thanh tab có tiêu điểm.
Chiều cao thanh tab theo Mật độ hiển thị, còn nhãn theo Cỡ chữ giao diện.

Các cột tự động trong bảng Dashboard điều chỉnh theo nội dung và chia nhau
chiều rộng cửa sổ khả dụng. Kéo đường phân cách ở tiêu đề hoặc thân bảng để
đặt và lưu độ rộng cột. Khi mọi cột đang hiện đều có độ rộng đã lưu, một cột
ở cuối bảng sẽ dùng phần còn dư. Độ rộng đã lưu vẫn được áp dụng khi cửa sổ
thay đổi. Nhấp đúp vào đường phân cách để vừa nội dung cột. Nhấp phải vào
tiêu đề hoặc nhấn Alt+C khi bảng có tiêu điểm để chỉnh các cột đang hiện
vừa nội dung hoặc đặt lại độ rộng. Đặt lại giữ thứ tự và trạng thái ẩn của
cột. Khi làm mới, bảng vẫn hiển thị dữ liệu trước đó nếu có.

Mở ô màu nhấn, màu nền hoặc màu chữ để dùng cùng một hộp thoại chọn màu.
Chọn trên bảng màu, thanh sắc độ hoặc các mẫu màu đề xuất. Bạn cũng có thể
nhập mã HEX gồm sáu chữ số. Dấu
tích xác định mẫu trùng với màu đã chọn. Khôi phục mặc định chọn màu của
giao diện hiện tại. Chọn Áp dụng để đổi màu Dashboard và lưu lựa chọn,
hoặc Hủy để bỏ thay đổi.

Hồ sơ JSON cục bộ phiên bản 1 có thể được chọn qua --profile và cung cấp:

- checkpointRoot và checkpointTask để tìm và kiểm chứng checkpoint
  Continuity ở chế độ chỉ đọc. Có thể bỏ liên kết checkout Context đã lỗi thời
  khỏi hồ sơ cũ. Dashboard kiểm tra kho mã qua checkout Testing đã chọn.
- qualityRepository, qualityBaseline và qualityCandidate cho kế hoạch và báo cáo
  chất lượng hiện có. Mặc định dùng checkout CIRNET Testing và snapshot đã chọn cho kho
  mã và candidate. Trường Requirements và Claim đã ghim theo tham số CLI
  chất lượng ở phần trên. ClaimResultPath là đường dẫn tương đối trong kho
  chất lượng đã chọn. Review claim nghiêm ngặt từ checkout chứa trình kiểm
  chứng gốc nếu checkpoint đã ghim đường dẫn đó.
- SoftwareReportPath và SoftwareReportSha256, AgentSessionPath và
  AgentManifestSha256 cùng các trường tùy chọn AgentSummarySha256,
  AgentEvidenceIndexSha256 và AgentQualityReportSha256. Chọn bằng chứng hiện có
  và SHA-256 chính xác. Có thể chọn artifact adapter đã chuẩn hóa qua Tool,
  ArtifactPath và ArtifactSha256 theo hợp đồng chất lượng hiện hành.
- fixture và fixtureBindings dành cho fixture cô lập của engine và các liên kết
  thực thi hiện có. Chọn rõ --fixture cho từng phiên chạy ứng dụng.

Lưu hồ sơ trong vùng lưu trữ cục bộ đã được duyệt. Cầu nối chỉ đọc chấp nhận
danh sách truy vấn cố định và trả JSON có phiên bản, kho mã, revision, chế độ,
hồ sơ và thời điểm quan sát. Task Engine đọc lịch sử và đánh giá điều kiện bắt đầu trong fixture tổng hợp.
Development Management quản lý sổ kế hoạch làm việc. Task Continuity quản lý
trạng thái checkpoint.
Các lệnh thực thi và chất lượng chịu trách nhiệm thăm dò Agent và diễn giải
bằng chứng. Phát hành, nghiệm thu của chủ dự án, tính áp dụng của bằng chứng,
kiểm chứng và tiến độ là các trường nguồn riêng. Bảng điều khiển chỉ lưu tùy
chọn hiển thị và tham số kết nối cục bộ.

Giao diện Qt lịch sử tại commit 52c163e638578bc8f8afe03b3d7bf7e2c0d21b8c là
tham chiếu cho thanh bên, vùng nội dung và thiết lập giao diện. Mã và tài nguyên
trong desktop được viết độc lập cho checkout này.

### Phục hồi tham chiếu checkpoint đã ghim

Các bản gốc [DEC-001](../../management/recovery/context/decisions/dec-001.md),
[DEC-003](../../management/recovery/context/decisions/dec-003.md) và
[DEC-008](../../management/recovery/context/decisions/dec-008.md) được lấy từ
gói Git đã xác minh theo manifest. Task Continuity dùng các tệp này để đối
chiếu các tham chiếu chỉ đọc đã ghim của snapshot nhập, ngay cả khi checkout
Context gốc không có sẵn. Mã băm checkpoint phải khớp chính xác byte gốc hoặc
biểu diễn CRLF cũ trên Windows. Checkpoint vẫn giữ nguyên định danh, revision
và dấu niêm phong. Tham chiếu khác còn thiếu cần phục hồi từ bản sao ngoại
tuyến đã ghi nhận; các kiểm tra Git và quyền của worktree gốc vẫn áp dụng.

## Pilot Phase 7 và các cổng quản trị

Giai đoạn 7 đánh giá cài đặt và phục hồi Windows có giám sát từ gói vận
hành đã review. Fixture và Task Engine hiện có giữ bằng chứng và mô hình
cấp quyền tương ứng. Task Continuity giữ định danh nhiệm vụ và niêm phong
gốc. Kết quả kỹ thuật và nghiệm thu là hai hồ sơ riêng.

Kho GitHub hiện tại là [CIRNET Testing](https://github.com/cirnetlab/cirnet-testing)
(ID `1449897513`). URL cũ chỉ cùng kho mã. Dùng tên và đường dẫn checkout
cục bộ đã xác minh. Việc tìm checkpoint và artifact chấp nhận cả hai origin
và dùng namespace gốc. Hồ sơ lịch sử giữ ID kho và tham chiếu đã ghi.

### Thẩm quyền Development Management

Chủ dự án CIRNETLAB đã cho phép chuyển quyền và phát hành ngày 2026-12-13.
Chuyển giao có hiệu lực từ commit đầu tiên trên master đã phát hành chứa kế hoạch
`development-management-cutover` và quyết định này. Baseline nguồn trước
đợt chuyển giao là 2006baa3957b400553af09c083ebae7a9d0c1f54. Bản nhập Context
đã chốt tại bbe97ecb7cd8ffd0bc24dd3128b3b34bebb862bf. Manifest nhập liệu ghim
cây Git gốc và gói sao lưu.

Testing là nguồn có thẩm quyền duy nhất cho các sự kiện quản lý phát triển mới.
Quyết định này thay thế luồng ghi vào Context gốc đối với các sự kiện đó và giữ
yêu cầu chủ dự án cho phép từng thao tác ghi, phạm vi được duyệt, bằng chứng và
nghiệm thu độc lập. CLI chỉ cho ghi thông thường từ worktree master chính thức
của Testing khi sổ kế hoạch đã được commit. Công việc cục bộ dùng sổ kế hoạch
trong worktree. Agent dùng chung đọc đúng revision master đã phát hành.
Các ID nhiệm vụ, quyết định và nhật ký lịch sử có thể tra trong bản nhập đã
commit. Kho gốc được giữ để đối chiếu nguồn gốc và phục hồi.

Sổ kế hoạch ánh xạ NV-003 và NV-004 vào các bản ghi draft chỉ để review. NV-005
giữ trạng thái approved với phạm vi đã ghim, ưu tiên đo kiểm. Hồ sơ cũ giữ
nguyên trạng thái, nghiệm thu và bằng chứng gốc. Dùng [Project Instructions hiện hành](../../agent-chat.md)
khi trỏ Agent được phép sang Testing. Phiên mới cần xác định đúng revision
đã phát hành, đọc lộ trình, kế hoạch và tiến độ, rồi tra một ID cũ cùng mục lịch
sử theo ngày.

Khi cần hoàn nguyên, tạm dừng ghi kế hoạch thông thường và giữ tất cả revision
Testing cùng các sự kiện đã được cho phép. Đối chiếu mọi thay đổi sau chuyển
giao với chủ dự án trước khi mở lại nguồn quản lý. Kiểm tra lại việc đọc đúng
revision, phục hồi checkpoint và gói Git, cùng cấu hình Agent.

## Lộ trình

Các giai đoạn triển khai toolkit trước đây

1. Nền tảng sạch và lưu trữ Context.
2. Lập kế hoạch và quản lý nhiệm vụ.
3. Thực thi và theo dõi tiến độ Agent.
4. Kiểm thử, benchmark và bằng chứng.
5. Qt Dashboard.
6. Thí điểm và chuyển đổi cuối.


<!-- source: en/docs/development-management.md -->
<!-- source-sha256: 8d6c18c281f7a7c57cc6bdc247fa99690c0884b981528b7b2c49459dee0c200b -->
