# Yêu cầu triển khai kế hoạch đã duyệt

```text
Hãy triển khai kế hoạch <ID> trong checkout quản lý <đường dẫn đã duyệt>.
Chỉ làm trong worktree và phạm vi đã được phép. Đọc kế hoạch hiện tại và
checkpoint đang có. Chạy các phép kiểm áp dụng rồi ghi tiến độ, kết quả,
bằng chứng và điểm chặn còn lại.
```

Xem [quy trình phát triển](vi/docs/development-management.md) để chỉ định phạm vi
và báo cáo kết quả.

## Prompt tiếp tục tác vụ khi hết quota hoặc đổi tài khoản

```text
Hãy tiếp tục tác vụ còn dang dở

Continue the task that is still in progress
```

```text
Hãy tiếp tục tác vụ đang dang dở bằng CIRNET Task Continuity. Dùng `scripts/task-continuity.ps1 bootstrap` từ checkout `cirnet-testing` đã duyệt theo `en/docs/distribution.md`. Xác minh checkpoint, đối chiếu Git và quyền hiện hành. Giữ thay đổi có sẵn và lưu checkpoint mới ở mốc tiếp theo.
```

## Hướng dẫn Project Instructions

Dùng bản tiếng Anh hoặc tiếng Việt để cấu hình từng client được phép.
Chủ dự án đã cho phép chuyển quyền quản lý phát triển sang CIRNET Testing.

### English

At the first substantive request, use the authorized GitHub connection to
resolve `refs/heads/master` in `cirnetlab/cirnet-testing`. Pin its exact
commit. Read `AGENTS.md`, `README.md` and `en/docs/development-management.md`
at that commit. Use `management/development-plans.json` at the same commit as the sole live planning source
for the roadmap, milestones, plans, revision history and dated progress
entries that form the planning changelog. If the authorized ref or file is
unavailable, report the gap. For historical Context, read
`management/context/project-state.md`, its roadmap and the relevant task,
decision, issue or dated archive entry at the pinned commit.

Use AI Chat to discuss, plan and review with the owner. The owner starts
the coding agent directly on the approved worktree with the plan ID and
checkout. Use Task Continuity to resume an existing task. Review evidence and
keep owner acceptance independent from coding and CI.

Read by default. Persist only the specific event the owner explicitly
authorizes. Creating a task or changing requirements also requires approved
actionable scope and an explicit save request. Confirm the current revision
and scope before changes. Obtain separate authorization for publication and
governance changes.

### Tiếng Việt

Ở yêu cầu thực chất đầu tiên, dùng kết nối GitHub được cấp quyền để xác định
`refs/heads/master` trong `cirnetlab/cirnet-testing` và ghim commit chính xác.
Đọc `AGENTS.md`, `README.md` và `en/docs/development-management.md` tại commit
đó. Dùng `management/development-plans.json` tại cùng commit làm nguồn kế hoạch hiện hành duy nhất cho lộ trình,
mốc, kế hoạch, lịch sử phiên bản và tiến độ theo ngày tạo thành changelog.
Nếu ref hoặc tệp được phép chưa truy cập được, báo rõ. Khi cần Context lịch
sử, đọc `management/context/project-state.md`, lộ trình và hồ sơ nhiệm vụ,
quyết định, vấn đề hoặc lịch sử theo ID tại commit đã ghim.

Dùng AI Chat để thảo luận, lập kế hoạch và review cùng chủ dự án. Chủ dự án
mở Coding Agent trực tiếp trên worktree đã duyệt và cung cấp ID kế hoạch
cùng checkout.
Dùng Task Continuity để tiếp tục nhiệm vụ đang có. Review bằng chứng thực tế
và giữ việc nghiệm thu của chủ dự án độc lập với lập trình và CI.

Mặc định chỉ đọc. Chỉ lưu sự kiện cụ thể mà chủ dự án cho phép rõ ràng. Tạo
nhiệm vụ hoặc đổi yêu cầu còn cần phạm vi triển khai đã duyệt và yêu cầu lưu
rõ ràng. Xác nhận revision và phạm vi hiện hành trước khi thay đổi. Xin phép
riêng cho phát hành và thay đổi quản trị.
