---
name: cirnet-plan-spec-authoring
description: Dùng khi soạn hoặc sửa đặc tả kiến trúc, kế hoạch triển khai hoặc tiêu chí nghiệm thu tương ứng của CIRNET.
---

# Soạn Plan hoặc Spec cho CIRNET

Dùng quy trình này cả khi thiếu Superpowers. Xác định repo sở hữu, phạm vi
đã cấp quyền, yêu cầu đã duyệt và quy tắc CIRNET áp dụng.

1. Với tác vụ thực thi không đơn giản, khởi tạo Task Continuity trước khi sửa.
   Ghi tác vụ gốc và giữ tiêu đề hiện có trong `task.md`. Đặt quyết định
   thiết kế, các bước theo thứ tự và phụ thuộc trong `Plans & Specs`. Ghi
   tệp bị ảnh hưởng, contract, ràng buộc, hành vi mong đợi và trường hợp lỗi.
2. Đặt kết quả kiểm tra được cho mỗi mốc. Với từng tiêu chí nghiệm thu, xác
   định phép kiểm, bài kiểm thử hoặc benchmark áp dụng của chủ sở hữu, kết quả
   mong đợi, bằng chứng bắt buộc, đầu vào và thành phần phụ thuộc liên quan.
   Dùng ánh xạ này để xác định bằng chứng còn áp dụng và phần cần kiểm chứng
   lại sau khi sửa. Ghi việc đã làm, việc còn lại, vướng mắc, bước tiếp theo
   và quan sát trong `progress.md`. Công bố qua Task Continuity. Rà thay đổi
   phạm vi hoặc tiêu chí trước khi áp dụng.
3. Giữ đặc tả và quyết định có giá trị dài hạn tại repo sở hữu, ghim revision
   và hash liên quan. Nếu Superpowers cần đầu vào ổn định, dẫn xuất từ tác vụ
   hiện có bên ngoài snapshot niêm phong và đối chiếu sau thay đổi đã duyệt.

Dùng revision áp dụng trong checkout đã được duyệt.
Task Continuity và Superpowers (`knowledge/vi/docs/distribution.md#task-continuity`) ·
Vòng đời tài liệu (`knowledge/vi/policies/documentation.md#vòng-đời-tài-liệu`)

<!-- source: knowledge/en/skills/cirnet-plan-spec-authoring/SKILL.md -->
<!-- source-sha256: 5f77fde09bc519d55871a390b35678c3bb11b468d81443ab0cb18a2cd9d70555 -->
