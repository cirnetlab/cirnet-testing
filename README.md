# CIRNET DevKit

Modular, configuration-driven software development management toolkit.
Bộ công cụ quản lý phát triển phần mềm theo mô-đun, tùy biến bằng cấu hình.

[English](knowledge/en/README.md) · [Tiếng Việt](knowledge/vi/README.md) · [Changelog](CHANGELOG.md)

Plan CIRNET development, review actual progress, and run independent engineering
tests and benchmarks. Start with the [owner and Agent workflow](knowledge/en/docs/development-management.md) and the [shared Rules and Skills](knowledge/en/README.md).

Lập kế hoạch phát triển CIRNET, xem tiến độ thực tế và chạy kiểm thử, benchmark
kỹ thuật độc lập. Bắt đầu với [quy trình cho chủ dự án và Agent](knowledge/vi/docs/development-management.md) cùng [Rules và Skills dùng chung](knowledge/vi/README.md).

| Task / Nhiệm vụ | English | Tiếng Việt |
| --- | --- | --- |
| Read the task and choose relevant context / Đọc nhiệm vụ và chọn context | [Context](knowledge/en/docs/context.md) | [Context](knowledge/vi/docs/context.md) |
| Find the architecture and repository owner / Tìm kiến trúc và repo sở hữu | [Policy](knowledge/en/policies/architecture.md) · [Routing](knowledge/en/references/architecture-routing.md) | [Chính sách](knowledge/vi/policies/architecture.md) · [Định tuyến](knowledge/vi/references/architecture-routing.md) |
| Implement and verify within scope / Triển khai và kiểm chứng trong phạm vi | [Skills](knowledge/en/skills/README.md) · [Testing](knowledge/en/rules/testing.md) | [Skills](knowledge/vi/skills/README.md) · [Kiểm thử](knowledge/vi/rules/testing.md) |
| Set up an Agent / Thiết lập Agent | [Setup](knowledge/en/docs/setup.md) · [Distribution](knowledge/en/docs/distribution.md) | [Thiết lập](knowledge/vi/docs/setup.md) · [Phân phối](knowledge/vi/docs/distribution.md) |
| Plan, review progress and run checks / Lập kế hoạch, xem tiến độ và chạy phép kiểm | [Development management](knowledge/en/docs/development-management.md) | [Quản lý phát triển](knowledge/vi/docs/development-management.md) |

Apply the [allocated artifact environment](knowledge/en/docs/distribution.md#reuse-a-tasks-artifact-session)
to run the core toolkit checks offline. / Áp dụng
[môi trường artifact đã cấp](knowledge/vi/docs/distribution.md#dùng-lại-phiên-artifact-của-task)
để chạy các phép kiểm cốt lõi ở chế độ offline.

```powershell
./scripts/check-changed-docs.ps1
if ($LASTEXITCODE) { throw 'Documentation check failed.' }
$log = Join-Path $workspace.paths.logs "cargo-test-$([guid]::NewGuid().ToString('N')).log"
cargo test --offline --locked 2>&1 | Tee-Object -FilePath $log
if ($LASTEXITCODE) { throw 'Toolkit tests failed.' }
```

## Historical evidence / Bằng chứng lịch sử

The [Candidate benchmark](knowledge/en/docs/behavioral-evaluation.md) verifies selected
scenarios in one session. Historical comparisons can be reproduced from their
pinned revisions. / [Benchmark Candidate](knowledge/vi/docs/behavioral-evaluation.md)
kiểm chứng các ca đã chọn trong một phiên. Các phép so sánh lịch sử có thể
được tái lập từ revision đã pin.

[Historical Governance branch](https://github.com/cirnetlab/cirnet-testing/tree/646afa38516bbfd276b0aecb7a138ab427df5fa9)
· [Read pinned sources locally](knowledge/en/docs/development-management.md#resolve-local-references)
· [Đọc nguồn đã ghim tại máy](knowledge/vi/docs/development-management.md#phân-giải-tham-chiếu-cục-bộ)

[License](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.md)
