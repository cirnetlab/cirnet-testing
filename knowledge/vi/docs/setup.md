# Thiết lập Agent

**Agent** là tên gọi chung trong tài liệu CIRNET cho Codex, Claude Code và
Antigravity. Cài bundle cục bộ đã rà soát cho Agent đang dùng. Giữ chỉ dẫn
cục bộ áp dụng cho kho mã sản phẩm. Baseline tiếng Anh dùng được độc lập và có thể cài riêng từng
[Skill](../skills/README.md).
Bản Việt dành cho dịch và review. Xem [nạp context](context.md) để chọn phần đọc.

## Cài từ bundle local đã giải nén

Dùng PowerShell 7 và script trong checkout toolkit đã review. Đặt `$bundle`
là thư mục đã giải nén chứa `bundle.json` và đặt `$agent` theo giá trị
trình cài đặt dành cho Agent đang dùng (`Codex`, `Claude` hoặc `Antigravity`).
Lệnh đầu xem trước đường dẫn chính xác. Rà soát các đường dẫn trước khi cài.

```powershell
./scripts/install.ps1 -Source $bundle -Agent $agent
./scripts/install.ps1 -Source $bundle -Agent $agent -Apply
./scripts/verify-install.ps1 -Source $bundle -Agent $agent
```

Trường `defaultSkills` trong gói đã xác minh quyết định lựa chọn mặc định.
Định dạng 1 giữ lựa chọn cũ. Dùng cùng danh sách khi xem trước, cài và kiểm tra.
Xem trước và `-Apply -WhatIf` giữ nguyên đích. Dùng `-HomeRoot` và `-CodexHome`
nếu cần cài cô lập. Truyền `-Skills @()` để chỉ cài hướng dẫn chung và adapter.

`-Skills` xác định toàn bộ danh sách được chọn. Để giữ các Skill mặc định
và thêm Task Continuity, soạn Plan/Spec và đánh giá Single Candidate, dùng
cùng danh sách khi xem trước, cài đặt và xác minh.

```powershell
$manifest = (./scripts/package.ps1 -Verify -Source $bundle).Manifest
$skills = @(
    $manifest.defaultSkills
    'cirnet-task-continuity', 'cirnet-plan-spec-authoring', 'cirnet-candidate-evaluation'
) | Sort-Object -Unique
./scripts/install.ps1 -Source $bundle -Agent $agent -Skills $skills
./scripts/install.ps1 -Source $bundle -Agent $agent -Skills $skills -Apply
./scripts/verify-install.ps1 -Source $bundle -Agent $agent -Skills $skills
```

Khi khởi tạo repo, thay đổi cấu trúc đáng kể hoặc làm tài liệu, giữ các Skill
mặc định và thêm tên `cirnet-repository-structure` và
`cirnet-documentation-sync` cần dùng vào `$skills` nếu muốn Agent tự khám
phá. Dùng cùng mảng khi xem trước, cài đặt và xác minh. Nếu Skill cần dùng
chưa được cài, đọc định nghĩa tiếng Anh trong `knowledge/en/skills/` ở checkout đã
được duyệt. Cấp cho phiên quyền đọc checkout đó để tra Rules và các chính
sách chuẩn ngay cả khi đã cài nội dung Skill.

Để cài Skill giao diện không gian làm việc kỹ thuật cùng bộ mặc định, đưa
các tên mặc định và `cirnet-engineering-workspace-ui` vào `$skills` rồi dùng
cùng các lệnh trên. Cung cấp cho phiên Agent đường dẫn và quyền đọc một
checkout `cirnet-devkit` đã duyệt. Bundle cung cấp nội dung Skill. Rule UI
chuẩn tại `knowledge/en/rules/engineering-workspace-ui.md` nằm trong checkout, nên cần
quyền đọc nguồn đó để áp dụng Skill.

### Cấu hình khám phá tri thức

Gói định dạng 3 hỗ trợ Skill của dự án có tên hợp lệ. Trình cài đặt được
quản lý chỉ ghi Skill có tiền tố `cirnet-`. Đọc các Skill khác từ checkout
đã duyệt và chỉ chọn Skill thuộc phạm vi quản lý để cài đặt.

Sửa `profiles/default/knowledge.tsv` để đổi hồ sơ mặc định. Để dùng hồ sơ khác,
thêm `profiles/<id>/knowledge.tsv` và chọn `--profile <id>` trong `check-docs`,
`-KnowledgeProfile <id>` khi đóng gói hoặc `knowledgeProfile` trong hồ sơ JSON
hiện có của Dashboard. Dashboard đọc commit đã chọn. Commit tài liệu mới để
thư viện tham chiếu của revision đó hiển thị chúng.

Hồ sơ phân cách bằng tab bắt đầu bằng `version` và `1`, tiếp theo là dòng
`languages` có thư mục nguồn và thư mục dịch tùy chọn. DevKit cần cả hai.
Dự án có thể dùng một thư mục với `--product --profile <id>`.
Mỗi dòng `kind` khai báo ID danh mục và đường dẫn tương đối từ các thư mục
ngôn ngữ. Dòng `default-skill` chọn một Skill được cài theo tên. Manifest
bundle ghi tập Skill cài mặc định. Skill vẫn phải có metadata `SKILL.md` hợp
lệ.

Chọn `default` cho checkout đang chọn hoặc `cirnetlab` để khai báo liên kết
registry và thêm Skill cấu trúc kho, đồng bộ tài liệu. Dòng `workspace` tùy
chọn khai báo cách chọn kho, Toolchains, phân giải theo revision ghim và workflow
trong thư mục đã cấu hình. Khai báo ít nhất hai dòng `stage` khác nhau theo thứ
tự. Với tham số kho, revision và engine như thường lệ, chạy
`desktop/read-core.ps1 -Query Workspace -Record prepare` để xem ID blob workflow
và bước tiếp theo. Truy vấn không thay đổi trạng thái quản lý. Nó liệt kê đường
dẫn và ID đối tượng Git của hook, không cấp quyền. Chỉ chạy phép kiểm qua trình
chạy đã được cấp quyền với đầu vào, phạm vi và thời hạn đã rà soát.

Để dùng Storage được quản lý trong checkout ngoài CIRNET, chủ sở hữu có thể
chạy `git config --local cirnet.storageIdentity origin-v1` trong checkout đó.
DevKit dùng chính xác origin HTTPS đã cấu hình cục bộ để tạo namespace.
Dùng origin không chứa thông tin xác thực và giữ nguyên cách viết khi chuyển
worktree. Đổi origin sẽ đổi namespace. Cài đặt cục bộ không cấp quyền với
worktree khác và không đổi các ID CIRNET hiện có.

| Agent | Đích baseline user | Thư mục skill user |
| --- | --- | --- |
| Codex | `$CODEX_HOME/AGENTS.md` hoặc `~/.codex/AGENTS.md` | `~/.agents/skills/` |
| Claude Code | `~/.claude/CLAUDE.md` import `@cirnet/AGENTS.md` | `~/.claude/skills/` |
| Antigravity | `~/.gemini/AGENTS.md` | `~/.gemini/config/skills/` |

Với Codex, `-CodexHome` rõ ràng được ưu tiên. Khi truyền `-HomeRoot`,
mặc định dùng `.codex` bên trong và tách home test hoặc home tùy chọn khỏi
`CODEX_HOME` môi trường. Nếu thiếu cả hai, script dùng override môi trường
hoặc đích mặc định. `AGENTS.override.md` không rỗng của Codex được ưu tiên.
Xem [chỉ dẫn Codex](https://developers.openai.com/codex/guides/agents-md)
và [skill Codex](https://developers.openai.com/codex/skills).

Claude giải import managed tương đối từ file chứa import. Kiểm tra discovery
theo version và surface thực tế. Xem [import Claude](https://code.claude.com/docs/en/memory)
và [skill Claude](https://code.claude.com/docs/en/skills).

Với Antigravity, kiểm tra discovery và thứ tự ưu tiên của App, CLI hoặc IDE.
Tài liệu dẫn mô tả đích user ở trên và ranh giới discovery workspace.
Đọc chỉ dẫn lồng nhau FPGA rõ ràng nếu surface đã chọn không tự nạp.
Xem [quy tắc Antigravity](https://antigravity.google/docs/rules/)
và [skill Antigravity](https://antigravity.google/docs/skills?app=antigravity).

Xác định home trong môi trường Agent chạy, kể cả WSL, container và phiên remote.
Với project scope, cùng owner điều chỉnh [mẫu chỉ dẫn local](../templates/AGENTS.md)
và dùng quy ước skill project theo version Agent.

## Thiết lập Project lập kế hoạch

Trong chỉ dẫn ChatGPT Project, nêu nguồn quản lý và lộ trình hoặc kế hoạch do
chủ dự án duyệt, rồi thêm các tệp tham chiếu đã duyệt có liên quan. Dùng Chat
để trao đổi yêu cầu và soạn kế hoạch. Chủ dự án duyệt và lưu bản đã chọn bằng
Dashboard hoặc CLI.

Mở Agent riêng trong worktree triển khai được phép. Cung cấp đường dẫn
checkout quản lý, ID kế hoạch, phạm vi được phép và checkpoint hiện có. Xem
[quy trình phát triển](development-management.md) để dùng CLI và hồ sơ bằng chứng.

## Đọc checkout local được cho phép

Yêu cầu Agent đọc `AGENTS.md` root của checkout local rồi đọc chỉ dẫn áp dụng
của repo đích. Cung cấp path và quyền đọc khi cần. Chọn rõ một skill tiếng Anh
nếu hữu ích. Lặp yêu cầu ở phiên mới chưa có baseline cấu hình.

Với công việc dùng Task Continuity trên Agent được hỗ trợ, cung cấp cho phiên
checkout toolkit đã duyệt, worktree sở hữu, Task ID và vị trí checkpoint. Xem
[thiết lập và lệnh Task Continuity](distribution.md#task-continuity) để xem các loại Agent được hỗ trợ,
chọn kho cục bộ được Git bỏ qua và khôi phục công việc sau gián đoạn.

## Kiểm tra discovery thực tế

Xác minh file kiểm tra đích được chọn, nội dung managed, reference và xung đột
user scope đã biết. Các nguồn khác như plugin và project override cần review
trong Agent thực tế. Discovery native và hành vi task có kết quả riêng.
Mở phiên mới trên surface thực tế của Agent,
xác nhận discovery baseline và skill, rồi thử phần chỉ đọc của task có phạm vi.

| Agent | Quan sát thủ công |
| --- | --- |
| Codex | Kiểm tra chuỗi chỉ dẫn và metadata skill trong CLI/App/IDE thực tế. Thử override và scope lồng nhau trong fixture. |
| Claude Code | Xác nhận một import giải được và skill đã chọn có mặt trong project dự kiến. |
| Antigravity | Xác nhận rule user và Skills ở surface đã chọn, yêu cầu context lồng nhau liên quan nếu cần. |

Với mỗi Agent, chọn một Skill liên quan, kiểm tra quy tắc cục bộ và lồng
nhau, rồi ghi riêng kết quả xác minh tệp, khám phá native và hành vi tác vụ
cùng môi trường và phiên bản Agent đã thử. Ghi NOT_RUN cho phép kiểm chưa chạy.
Xem [phân phối](distribution.md) để cập nhật và khôi phục.

Dùng [plugin Superpowers chính thức](https://github.com/obra/superpowers) qua cơ chế khám phá gốc của Agent khi phù hợp. Xem [hướng dẫn tích hợp](distribution.md#dùng-superpowers-với-task-continuity) về workflow tùy chọn, quyền sở hữu checkpoint và cách thực thi cục bộ tương thích.

## Checkpoint quy trình và công cụ cục bộ

Để ghi giai đoạn khi đã có quyền lưu Task Continuity, thêm
`-WorkflowProfile default -WorkflowRevision <HEAD-ban-đầu> -WorkflowStage specify`.
Khi cập nhật, cung cấp `-ExpectedCheckpointId` đã kiểm tra. Có thể giữ nguyên
hoặc tiến một bước. Khi tiếp tục, xem dấu mốc trong Progress. Hồ sơ hoặc
revision khác không thể thay thế quy trình đã ghim. Giai đoạn không cấp quyền chạy.

Để bổ sung công cụ chỉ phục vụ phát hiện, tạo `.cirnet/environment-tools.json`
tại gốc checkout đã chọn và nhấn **Quét lại** trong Môi trường. Ví dụ,

    {"schemaVersion":1,"tools":[{"id":"demo","program":"demo","name":"Demo","path":"bin/demo","minimumVersion":"1.2","dependencies":["cargo"]}]}

Dùng mã chữ thường duy nhất. Phụ thuộc tùy chọn phải trỏ đến mã đã khai báo trước.
Đường dẫn nằm trong checkout. Xác minh phiên bản bên ngoài. Cấu hình sai sẽ
hiện cảnh báo và danh mục tích hợp. Cấu hình không được khai báo lệnh hoặc
adapter Testing.

Thuộc tính JSON tùy chọn `workspaceIdentity` của Dashboard ràng buộc `repository`,
`managementOwner` và `storageNamespace` với cùng định danh cục bộ đã chọn.
Dùng mã kho chính thức hoặc `repo-` cộng SHA-256 chữ thường của origin HTTPS
chính xác khi đã bật tùy chọn này. Sai định danh sẽ chặn truy vấn. Cấu hình này
không cấp quyền sửa hoặc công bố sổ quản lý.

<!-- source: knowledge/en/docs/setup.md -->
<!-- source-sha256: 74b6ad98b4ed024cf35f2095ea76d4b5ae4f916d355634a6ac0a79c0f8924ea3 -->
