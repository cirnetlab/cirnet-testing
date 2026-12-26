# Quyền sở hữu repository và định tuyến kiến trúc

Bảng tra cứu dựa trên [Kiến trúc Ecosystem §4](../../../docs/tai-lieu-kien-tuc-he-thong/cirnetlab-architecture-vi.md).
Dùng bảng để tìm repo sở hữu, rồi xác minh hợp đồng đang dùng, artifact được
chọn và khả năng sẵn có từ checkout đó. Bảng ghi quyền sở hữu và luồng tích hợp
mục tiêu. Khóa trong bảng theo snapshot Ecosystem được ghim. `cirnet-project` là owner EngineeringProject đích theo Ecosystem; `cirnet-project-manager` là thư viện Rust local riêng biệt. Không coi hai repo là alias hay chuyển thẩm quyền server khi chưa có cutover.
Kiểm tra phần đã triển khai trong
[bằng chứng sản phẩm](https://github.com/cirnetlab/cirnet-testing/blob/01c718df3a232698fc48973ab7b4a1ab2664f31e/en/docs/toolkit-verification.md#lab-first-product-evidence).

Mọi dòng dùng `ecosystem`. Sáu repository cốt lõi của Lab-First dùng thêm
`lab-first`. `fpga` áp dụng cho triển khai bo Lab. Chọn thêm kiến trúc liên quan
khi tác vụ vượt một trong các ranh giới đó. Mũi tên chỉ chiều gọi API hoặc trao
đổi dữ liệu, artifact giữa các bên trực tiếp. Xem phạm vi thẩm quyền trong
[chính sách kiến trúc](../policies/architecture.md).

## Ứng dụng

| Repository | Kiến trúc | Phạm vi trách nhiệm | Giao diện và artifact sở hữu | Trao đổi trực tiếp | Ranh giới cần bảo vệ |
| --- | --- | --- | --- | --- | --- |
| `cirnet_web` | `ecosystem` | Trang công khai | Site tĩnh, nội dung đã duyệt, demo có nhãn | Bên xuất bản được duyệt → người đọc công khai | Giữ dữ liệu học viên riêng tư, đáp án giảng viên, bí mật và điều khiển Lab ngoài site. |
| `cirnet-interface` | `ecosystem`, `lab-first` | Lab Workbench trung tâm | Project Explorer, Graphics 2D/3D, Schematic, CircuitGraph, simulation/instrument panels | Project và ứng dụng chủ miền ↔ Lab qua contract; Remote thực thi Lab | Graph sở hữu kết nối; Remote/Hardware cấp quyền; không tự sao chép engine. |
| `cirnet-cad` | `ecosystem` | Thiết kế cơ khí | Geometry, joint, kích thước, khối lượng và model có revision | CAD → EngineeringProject → Lab/Robotics | Không cấp quyền an toàn chuyển động; giữ owner cơ khí. |
| `cirnet-graphics-2d` | `ecosystem` | Render 2D dùng chung | Thư viện render, version và fixture | Lab/CAD và ứng dụng tương thích dùng package | Không sở hữu connectivity hoặc geometry gốc. |
| `cirnet-graphics-3d` | `ecosystem` | Render 3D dùng chung | Thư viện scene/render, version và fixture | Lab/CAD và ứng dụng tương thích dùng package | Không sở hữu connectivity hoặc thiết kế cơ khí. |
| `cirnet-schematic` | `ecosystem` | Editor schematic dùng chung | Component editor có version, API định kiểu | Lab dùng schematic qua contract | Không tự cấp an toàn điện hoặc nhân đôi ngữ nghĩa mạch. |
| `cirnet-models-library` | `ecosystem` | Thư viện model kỹ thuật | Catalog, model, license, revision và provenance | Model package → Lab/CAD/NHSPICE và consumer tương thích | Không công bố capability chưa nghiệm thu. |
| `cirnet-ide` | `ecosystem` | UI sửa mã và làm việc với thiết bị | Trình sửa, UI LSP/debug, terminal, serial monitor, lệnh có kiểu | Blocks hoặc Project → IDE → Toolchains và Devices | Gọi môi trường build đã ghim và adapter thiết bị được phép. Toolchains sở hữu thiết lập compiler. |
| `cirnet-blocks` | `ecosystem` | Lập trình kéo thả ghép nối khối | Editor, AST/IR, kiểm tra kiểu, xuất mã tùy chọn, ánh xạ lỗi | Blocks ↔ Project/IDE/Toolchains qua API | Không tự cấp quyền flash hay thực thi đặc quyền. |
| `cirnet-analyze` | `ecosystem` | Trải nghiệm phân tích | Notebook, đồ thị, job tái lập và phép đo dẫn xuất | Remote, NHSPICE (hoặc worker chuyển tiếp đã chọn) hoặc IoT cùng Numerics → Analyze → Project | Giữ nguyên bằng chứng thô, đơn vị và nguồn gốc. Numerics sở hữu nhân tính toán dùng chung. |
| `cirnet-learn` | `ecosystem` | Trải nghiệm học tập | UI bài học, phản hồi và tiến độ | LMS → Learn, cùng liên kết đến Project và Lab | LMS sở hữu sổ điểm, rubric và quyết định học vụ. Giới hạn nội dung được phép tiết lộ. |
| `cirnet-desktop` | `ecosystem` | Quản lý ứng dụng/package/cập nhật | Manifest, dependency, chữ ký/hash, staging, rollback, bridge native có giới hạn | Desktop cài/mở Lab và ứng dụng; Extensions cung cấp contract package | Không tự cấp quyền native/physical, không nhân đôi engine. |
| `cirnet-app` | `ecosystem` | Trải nghiệm di động và máy tính bảng | Client di động, thông báo, cache offline giới hạn | LMS, Project và IoT → App | Xác minh khả năng di động. Thao tác thiết bị và an toàn thuộc bên sở hữu. |

## Nền tảng và giáo dục

| Repository | Kiến trúc | Phạm vi trách nhiệm | Giao diện và artifact sở hữu | Trao đổi trực tiếp | Ranh giới cần bảo vệ |
| --- | --- | --- | --- | --- | --- |
| `cirnet-platform` | `ecosystem` | Định danh dùng chung và tenant | API IAM và tenant, phiên OIDC, claim theo phạm vi, ngữ cảnh audit | Platform → Project, LMS, Remote và các miền khác sau chuyển giao đã kiểm thử | Miền sở hữu cấp quyền cho tài nguyên, lease, điểm và thao tác vật lý. |
| `cirnet-contracts` | `ecosystem`, `lab-first` | Hợp đồng liên repo chuẩn | Schema có phiên bản, DTO, mô tả API/RPC/NCAP, SDK Rust/TS, fixture tuân thủ | Bên sở hữu miền → Contracts → Interface, Remote, Hardware và bên tiêu thụ đã ghim | Ngữ nghĩa nghiệp vụ thuộc chủ miền. Sinh SDK từ schema chuẩn. |
| `cirnet-project` | `ecosystem` | Owner EngineeringProject đích, revision và ACL sau cutover | API dự án, revision bất biến, tham chiếu artifact và collaboration | Ứng dụng → Project theo contract; dùng Project Manager cho vòng đời local | Giữ thẩm quyền server hiện hành đến khi chuyển giao đã kiểm thử; không đồng nhất thư viện local với quyền server. |
| `cirnet-format-project` | `ecosystem` | Tuần tự hóa dự án để trao đổi | Manifest, codec tài liệu, đồ thị tài nguyên, giao dịch, phục hồi, toàn vẹn gói và chuyển đổi | Project Manager và các bên dùng định dạng độc lập → Format-Project | Kiểm tra giới hạn đường dẫn, kích thước và toàn vẹn. Giữ Format-Project độc lập với Project Manager và engine chuyên ngành. |
| `cirnet-database` | `ecosystem` | Vận hành hạ tầng dữ liệu | Cấp phát, trình chạy di trú, lưu giữ, quy trình khôi phục đã kiểm thử | Database → Remote, LMS, Project và các miền dữ liệu khác | Miền giữ schema và migration nghiệp vụ. Bảo vệ bản sao lưu và khôi phục. |
| `cirnet-lms` | `ecosystem` | Vòng đời học vụ có thẩm quyền | Khóa học, ghi danh, bài tập, bài nộp, rubric, API và sự kiện sổ điểm | Project và Remote cung cấp tham chiếu → LMS → Learn và giảng viên | Giới hạn bản ghi và tiết lộ theo lớp và tenant. Remote giữ điều khiển Lab và bản ghi đo. |

## Lab, mô phỏng và thiết bị đo

| Repository | Kiến trúc | Phạm vi trách nhiệm | Giao diện và artifact sở hữu | Trao đổi trực tiếp | Ranh giới cần bảo vệ |
| --- | --- | --- | --- | --- | --- |
| `cirnet-remote` | `ecosystem`, `lab-first` | Điều phối Lab | API/WS có phân quyền, thí nghiệm, kế hoạch, lease, sự kiện thao tác, metadata bản ghi đo, bộ phát hành Lab | Interface → Remote → Hardware. Remote → client được cấp quyền. | Kiểm quyền thao tác Lab, lease và nội dung tiết lộ. Hardware sở hữu driver, LMS sở hữu điểm, Platform sở hữu định danh chung sau chuyển giao. |
| `cirnet-hardware` | `ecosystem`, `lab-first` | HardwareStation ảo và vật lý | RPC Rust riêng, giám sát worker, khả năng, Stop an toàn, bảo vệ trạm và truyền tải | Remote → Hardware → worker mô phỏng đã chọn hoặc FPGA. Hardware → Remote trạng thái và bản ghi đo. | Giữ RPC trạm ở vùng riêng và cưỡng chế bảo vệ tại chỗ. Xác nhận trạng thái an toàn hoặc cách ly. |
| `cirnet-embedded-hardware` | `ecosystem`, `lab-first`, `fpga` | RTL và vận hành bo trạm Lab | Định tuyến bảo vệ, timing, trigger/capture, SDRAM/CDC, ICD, bitstream và artifact timing/HIL | Driver Hardware ↔ FPGA. FPGA cung cấp artifact bo đã xác minh. | Giữ điều khiển Lab tin cậy, bảo vệ tại chỗ và chỉ định tuyến hạ tầng. API Web, IAM và lịch thuộc bên khác. |
| `cirnet-nhspice` | `ecosystem`, `lab-first` | Owner mô phỏng điện tử đích | ngspice/XSPICE, worker/adapter native, Digital/Analog/Mixed-Signal, model/license/provenance | Hardware giám sát worker pin; Remote chọn release set; Contracts sở hữu schema công khai | Giữ tương thích worker cũ và rollback đến khi qua cổng Lab-First §7.2; không cấp quyền vật lý. |

## Công cụ phát triển, tính toán và mở rộng

| Repository | Kiến trúc | Phạm vi trách nhiệm | Giao diện và artifact sở hữu | Trao đổi trực tiếp | Ranh giới cần bảo vệ |
| --- | --- | --- | --- | --- | --- |
| `cirnet-cli` | `ecosystem` | Trải nghiệm dòng lệnh | Lệnh và binary có phiên bản | CLI → API Project, Toolchains, Devices và Lab tùy tác vụ | Gọi API của miền. Gọi lệnh không làm phát sinh quyền thiết bị hoặc Lab. |
| `cirnet-toolchains` | `ecosystem` | Môi trường build đã ghim | Registry compiler/SDK, adapter/spec build, manifest, đầu ra và log | IDE và CLI với nguồn và profile Devices → Toolchains → artifact build | Giới hạn và cô lập build nguồn chưa tin cậy. Nạp firmware cần quyền thiết bị riêng. |
| `cirnet-devices` | `ecosystem` | Loại thiết bị đích, profile bo và adapter | Danh mục bo, khả năng chân/nguồn, adapter nạp/debug | Profile Devices → Toolchains. IDE và CLI → thao tác Devices. | Kiểm quyền theo thiết bị đích và thao tác. IoT sở hữu các thiết bị trong fleet. Remote sở hữu lease Lab và Hardware sở hữu bảo vệ trạm. |
| `cirnet-numerics` | `ecosystem` | Nhân tính toán khoa học dùng chung | API thư viện, đại số tuyến tính, FFT, thống kê, ODE, độ chính xác và benchmark | Numerics → Analyze, Robotics và job tương thích | Analyze sở hữu trải nghiệm. NHSPICE sở hữu ngữ nghĩa mạch điện tử đích. Bảo toàn đơn vị và độ chính xác. |
| `cirnet-integrations` | `ecosystem` | Adapter nhà cung cấp ngoài | Connector LMS, Git, EDA, dữ liệu có phiên bản và fixture tương thích | Nhà cung cấp ngoài ↔ Integrations ↔ miền CIRNET tương ứng | Giới hạn thông tin xác thực connector và đồng bộ. Miền nội bộ giữ thẩm quyền. |
| `cirnet-extensions` | `ecosystem` | Hợp đồng host và vòng đời tiện ích mở rộng | SDK/ABI, manifest, kiểm gói, chính sách tin cậy, khả năng và sandbox | Người phát hành tiện ích → Extensions → ứng dụng host hỗ trợ | Cưỡng chế quyền tường minh và cách ly. Dịch vụ được bảo vệ giữ thẩm quyền phê duyệt. |

## Miền kỹ thuật nâng cao

| Repository | Kiến trúc | Phạm vi trách nhiệm | Giao diện và artifact sở hữu | Trao đổi trực tiếp | Ranh giới cần bảo vệ |
| --- | --- | --- | --- | --- | --- |
| `cirnet-robotics` | `ecosystem` | Mô hình hóa và điều khiển robot | Model, động học, hợp đồng chuyển động/điều khiển và thí nghiệm, adapter mô phỏng | Numerics và Devices → Robotics → Lab hoặc thiết bị đích được phép | Yêu cầu an toàn chuyển động độc lập. Numerics sở hữu nhân dùng chung và Toolchains sở hữu build. |
| `cirnet-iot` | `ecosystem` | Instance thiết bị và đội thiết bị được quản lý | Cấp phát, vòng đời thông tin xác thực, twin, telemetry, API lệnh và cảnh báo | Thiết bị đã ghi danh ↔ IoT → client App và Analyze được phép | Kiểm lệnh theo tenant và thông tin xác thực. Devices sở hữu danh mục và Hardware sở hữu trạm Lab được bảo vệ. |
| `cirnet-silicon` | `ecosystem` | Luồng ASIC giáo dục | RTL sang ASIC, luồng tổng hợp/STA/EDA/PDK và artifact thiết kế đã xác minh | Project và Toolchains đã ghim → Silicon → tham chiếu của Analyze hoặc LMS | Bảo vệ giấy phép PDK và bằng chứng sign-off. FPGA sở hữu RTL điều khiển Lab. |
| `cirnet-ai` | `ecosystem` | AI Agent runtime và MCP dùng chung | Model adapter, MCP Host/Clients, tool discovery, audit | MCP tool adapter của chủ miền ↔ AI qua API được cấp quyền | Không tự cấp quyền điểm, flash, power, route hoặc an toàn. |

`cirnet-testing` sở hữu chỉ dẫn agent dùng chung, phân phối và kiến trúc chuẩn.
Bản Ecosystem §3 đã ghim ghi các trách nhiệm này dưới tên cũ của repository,
`cirnet-rules`. Tài liệu đó cũng giao lưu trữ độc lập cho `about-cirnetlab`,
cấu hình tổ chức GitHub và metadata tự động hóa cho `.github`. Chủ sở hữu
sản phẩm giữ API sản phẩm và quyền phê duyệt thao tác vật lý.

### Ranh giới triển khai và chuyển tiếp

`cirnet-project-manager` (revision [f8185d6](https://github.com/cirnetlab/cirnet-project-manager/blob/f8185d6cc02cea9835f2b033092de50ac82f0adf/docs/en/architecture/ownership-v0.1.md)) sở hữu EngineeringProject view và vòng đời tài liệu local; Format sở hữu codec/manifest và giao dịch lưu trữ; service hiện hành vẫn có thẩm quyền server. Không nhân đôi ACL hay chuyển quyền ngoài cutover đã duyệt.

`cirnet-cad` sở hữu đích model tham số, geometry, codec và adapter SolidCraft. [Project Format 1.1](https://github.com/cirnetlab/cirnet-format-project/blob/d552c3ae276c97552b46e25bd5e107316987dd8f/docs/en/architecture/cad-container-v1.0.md) hỗ trợ đăng ký tài liệu `.circad`; `.cir3d` sở hữu bố trí/assembly tham chiếu model; giữ legacy opaque assets, chỉ chuyển đổi khi tương thích và được duyệt. Khả năng lưu container không chứng minh CAD Engine hay codec chủ miền đã hoàn tất.

Đối với `cirnet-simulator`, dùng Lab-First §7.2 và bằng chứng worker đã pin chỉ cho parity, tương thích và rollback được phép; NHSPICE là owner đích. Không thêm owner mô phỏng cạnh tranh hay xóa repo cũ khi chưa đủ cổng và quyền.

Để dựng mô hình CAD và kiểm tra tài sản trước khi tích hợp, dùng
[Rule kỹ thuật CAD dùng chung](../rules/cad-engineering.md). Interface sở hữu
hợp đồng tài sản Three.js và quyết định nghiệm thu sản phẩm. Dùng
[Rule giao diện không gian làm việc kỹ thuật](../rules/engineering-workspace-ui.md)
cho việc chọn đối tượng, chỉnh sửa và lưu trạng thái trong workbench tương tác.

<!-- source: knowledge/en/references/architecture-routing.md -->
<!-- source-sha256: 8f7eef4c12a0e4fda764deec6e05e19ec3d648f9b042084d197684767c097033 -->
