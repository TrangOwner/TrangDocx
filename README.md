**Có gì mới trong v0.9.4**

Tính năng

Giữ Ctrl và lăn chuột để phóng to, thu nhỏ.

Sửa lệch dòng, lệch trang

Văn bản căn đều của Word 2013 trở lên được ép hẹp dấu cách như Word.

Chân trang có số trang đặt trong khung không còn chiếm mất một dòng của thân bài.

Bớt trang trắng thừa: dấu ngắt trang ngay trước ngắt phần, trang trống sau bảng và khối chữ ký.

Đầu trang có logo bên trái: chữ căn bằng tab không còn bị rớt dòng.

Danh sách đánh số có thụt dòng đầu riêng (hay gặp ở hợp đồng) không còn lệch ra giữa trang.

Bảng

Cột tự nới khi từ bị gãy giữa chừng; hàng tiêu đề lặp lại khi sang cột.

Sửa bảng lồng, ảnh trong ô, kiểu bảng, viền.

Khác

Cước chú có định dạng, cước chú theo từng cột.

Đầu, chân trang có bảng lồng và công thức.

Hình bọc chữ, hình neo nổi, hộp chữ kiểu cũ, ảnh nền trang khi xuất PDF.

Bảng số liệu dưới biểu đồ, trục phụ.

Mục lục theo ngôn ngữ của tệp.

Lỗi còn lại
Chưa vẽ nội dung nhúng kiểu `altChunk`; chưa tự ngắt từ bằng gạch nối.

Văn bản tiếng Trung: lưới dòng, lưới ký tự, ép dấu câu chưa giống Word.

WordArt uốn cong chưa vẽ đúng.

Bảng nổi trong đầu, chân trang; bảng trong cước chú; hàng có bảng lồng không cắt được qua trang.

Phông Aptos phải thay phông nên có thể lệch dòng.

## Có gì mới trong v0.9.3

- Sửa lỗi gõ tiếng Việt trong bảng: chữ bị chép sang ô khác hoặc kẹt không gõ được.
- Sửa lệch dòng trên Windows: chiều cao dòng được đo lại cho gần với Word hơn.
- Soát chính tả nhận cả hai kiểu bỏ dấu (hóa / hoá, thủy / thuỷ).
- Thêm bản thử nghiệm cho Windows.

**Lưu ý về bản Windows:** tôi không chắc bản Windows sẽ giống bản Linux. Bản Windows mới thử nghiệm, chưa được kiểm tra kỹ. Hãy làm việc trên bản sao của tệp quan trọng.

# TrangDocx 0.9.2
=======
## TrangDocx 0.9.2

Bản này tập trung sửa hiển thị: bảng nổi, đầu/chân trang, cước chú, phím Tab, đánh số và hộp chữ.

Trên 4.571 tệp dùng để chỉnh lỗi, lấy OnlyOffice làm mốc (không phải Microsoft Word):

| | 0.9.1 | 0.9.2 |
|---|---|---|
| Điểm trung bình (0–100) | 81,9 | 83,4 |
| Đúng số trang | 84,6% | 87,4% |
| Lệch nặng (dưới 50 điểm) | 7,6% | 5,8% |

Vì các tệp này được dùng để sửa lỗi nên số đo lạc quan hơn thực tế.

*English: experimental native .docx editor for Linux (Debian 13, amd64), only partly compared with Microsoft Word PDF exports. Bug reports in English are welcome.*

# TrangDocx 0.9.0


Trình soạn thảo `.docx` gọn nhẹ cho Linux, giao diện ribbon quen thuộc, tiếng Anh và tiếng Việt.
Viết bằng C++17 và Qt 6, có bộ dàn trang riêng, không dùng nhân trình duyệt.
Ứng dụng không chứa mô hình AI và không tự gọi mạng. Mã nguồn được viết với trợ giúp của AI (Claude).

**Bản thử nghiệm, còn lỗi. Hãy làm việc trên bản sao của tệp quan trọng.**

*English: experimental native .docx editor for Linux (Debian 13, amd64), not yet tested against Microsoft Word.
Bug reports in English are welcome.*

Ribbon TrangDocx

<img width="1280" height="760" alt="preview" src="https://github.com/user-attachments/assets/7bf67be6-d578-4fcd-ba4e-051dc6bddb37" />
<img width="896" height="1330" alt="preview" src="https://github.com/user-attachments/assets/8430444b-75b4-47a7-ac58-01beac1a5261" />

## Cài đặt

Tải tệp `.deb` ở mục **Releases**, rồi chạy:

    sudo apt install ./trangdocx_0.9.2_amd64.deb

## Đã làm được

- Định dạng chữ, đoạn, kiểu, danh sách nhiều cấp, nhiều cột, phân đoạn
- Bảng (gộp, tách ô, bảng lồng), ảnh, hình khối, hộp chữ, WordArt
- Đầu/cuối trang, chú thích cuối trang, mục lục, chú thích hình/bảng, tham chiếu chéo
- Trích dẫn kiểu Vancouver, nhập `.ris`, trộn thư từ `.csv`
- Sửa công thức, biểu đồ, chữ trong SmartArt
- Bình luận, theo dõi thay đổi, so sánh hai bản, soát chính tả Việt và Anh
- Mở/lưu `.docx`, đặt và mở mật khẩu; mở `.doc`, `.odt`, `.rtf` nếu máy có LibreOffice

## Lỗi còn lại

**Hiển thị**
- Lưới ký tự (thu hẹp chữ) của văn bản tiếng Trung chưa áp dụng
- Biểu đồ kiểu mới (treemap, thác nước, phễu...) chưa vẽ được
- Bảng nằm trong khung (`framePr`) chưa nổi đúng chỗ
- Thiếu phông của Microsoft nên phải thay phông, có thể lệch dòng, lệch trang
- Một số hình vẽ, nhóm hình, biểu đồ, định dạng ảnh chưa hỗ trợ
- Trên bộ tệp chưa dùng để chỉnh lỗi: khoảng 1/9 lệch nặng, hơn 1/4 sai số trang

**Lưu, khi sửa một chỗ rồi lưu** (thử 1.112 tệp)
- 4 tệp cấu trúc bất thường bị mất chữ, trong đó 3 tệp mất sạch
- 1 tệp khác mất một dấu trang

**Lưu, khi phải ghi lại cả tệp** (thử 1.112 tệp)
- 10 tệp mất ô điều khiển nội dung
- 9 tệp mất hoặc bị gộp liên kết
- 6 tệp mất chữ (4 trong đó là tệp cấu trúc bất thường)
- 1 tệp mất một hàng bảng
- 1 tệp mất bình luận và một phần dấu theo dõi thay đổi

**Chưa có**
- Macro VBA, tiện ích mở rộng, đọc chính tả, mô hình 3D, nhóm hình, vẽ tay, cộng tác nhiều người
- Sửa biểu đồ bong bóng, cổ phiếu, bề mặt, thác nước, phễu, treemap
- Sửa biểu đồ, SmartArt nằm trong hình nổi; đổi bố cục, kiểu, màu SmartArt
- Thêm hoặc bớt mục SmartArt thì hình được vẽ lại đơn giản hơn bản gốc
- Chú thích đánh số theo chương không tự đánh lại

**Chưa kiểm tra**
- Trên Microsoft Word thật
- Trên bản phân phối khác ngoài Debian 13

## Đã sửa

**0.9.2, hiển thị**
- Số mục và dấu đầu dòng nằm đúng điểm dừng tab, đúng đường chân chữ; thêm một số ký hiệu Wingdings
- Bảng nổi rộng cả trang được ghim đúng chỗ, hai bảng nổi hẹp đứng cạnh nhau
- Hộp chữ và hình: phông theo kiểu ký tự, thụt lề âm, khoảng cách đoạn, bóng đổ, kiểu hình theo chủ đề
- Chân trang giữ đoạn trống ở cuối; lưới dòng của thân bài không còn làm chân trang cao lên
- Khoảng cách đầu đoạn sau ngắt trang theo đúng chế độ tương thích của tệp
- Không còn trang trắng thừa trước hình gần bằng cả trang hoặc sau dấu ngắt trang
- Đánh số tiêu đề theo chương bị sai khi danh sách đặt lại số ở từng mức
- Viền đoạn chiếm đúng chỗ, giữ đúng độ dày khi lấy từ kiểu; số dòng ở lề đếm liên tục, đúng vị trí
- Chữ nâng cao, hạ thấp (`w:position`) không hiện, khiến x² thành "x2"
- Danh sách chép từ web bị giãn gấp đôi
- Bảng lồng khai không viền vẫn kẻ viền, không nằm giữa ô; chữ dọc trong ô nhô ra ngoài
- Dòng căn đều chỉ có địa chỉ web hoặc mã lệnh bị kéo giãn từng chữ cái
- Cụm kiểu "CM/GC", "và/hoặc" bị tách sau dấu "/"
- "Calibri Light" và Verdana bị thay bằng phông lệch bề rộng
- Tệp thừa ký tự rác sau phần nội dung không mở được
- Tiêu đề bắt đầu bằng dấu ngắt trang bị đánh số hai lần
- Hộp chữ mất chữ khi chữ nằm trong thẻ lồng (liên kết, thẻ thông minh, ô điều khiển)
- WordArt kiểu cũ bị vẽ thêm viền và nền đè lên chữ
- Biểu đồ trong tệp do thư viện ngoài (DocX) tạo không hiện
- Cước chú quá to khi tệp không khai cỡ chữ; thiếu khoảng cách giữa các cước chú
- Đoạn thụt treo: phím Tab không nhảy tới mốc thụt, sai vị trí sau khi xuống dòng tay
- Dấu gạch nối không ngắt làm dòng cao vọt
- Hình ở đầu, chân trang được Tab đẩy sang phải lại nằm bên trái
- Đầu trang cao thiếu khoảng cách sau đoạn cuối, làm thân bài lệch lên

**0.9.1, hiển thị**
- Bảng nổi có chữ bao quanh; khung đoạn; viền trang theo từng phân đoạn
- Chú thích cuối trang dài tách được qua trang, đúng phông và cỡ chữ của tệp; hàng bảng lồng cao cắt được qua trang
- Lề đối xứng cho trang chẵn; lưới dòng; khoảng cách đoạn tính theo số dòng
- Đầu/cuối trang: viền đoạn, tab căn giữa và căn phải, số trang ở mục lục
- Ảnh trong nhóm hình kiểu Word cũ bị thu nhỏ thành một chấm; mũi tên bị lật ngược
- Khoảng trắng trong phông SimSun, FangSong, KaiTi, SimHei hẹp hơn Word
- Tiêu đề bị bỏ lại cuối trang khi chuỗi "đi liền đoạn sau" quá dài
- Viền ô đã tắt vẫn hiện; kiểu kế thừa sai loại làm chữ bị đổi cỡ
- Tệp lưu ra bị hỏng XML khi khai báo không gian tên nằm ở thân văn bản

**0.9.0, hiển thị**
- Hình vẽ, ảnh nổi, ảnh TIFF, hình mờ hiện sai hoặc không hiện
- Đầu/cuối trang nhiều đoạn, có bảng, hình bị sai; số trang đặt trong khung bị lệch trái
- Chữ ẩn bị hiện ra
- Mất chữ hoa, chữ hoa nhỏ, giãn chữ lấy từ kiểu
- Hộp chữ thiếu dấu đầu dòng, số thứ tự, tô nền chữ
- Lỗi dàn trang ở bảng cắt qua trang, chiều cao hàng và dòng, tab phải, phân đoạn liên tục
- Thừa trang trắng

**0.9.0, lưu và mở**
- Lưu làm mất kiểu số chú thích hình/bảng, dấu trang trong bảng, ô điều khiển lồng nhau, đối tượng trùng lặp
- Tệp XML hỏng nhẹ không mở được

**Các bản trước**
- 0.8.1: hình khối sai màu theo chủ đề
- 0.7.0: sửa đoạn rồi lưu làm mất dấu trang, ngắt phân đoạn, trả lời bình luận; chổi định dạng làm mất đối tượng;
  sập khi lưu ảnh đang chọn vào Khối soạn sẵn
- 0.6.1: bảng trong trang ngang bị co khi lưu; ô chứa bảng lồng thêm dòng trống
- 0.2.0: không xoá được bảng, không chèn được hình khối

## Kết quả tự kiểm tra

Chuẩn so sánh là OnlyOffice, **không phải Microsoft Word**. Thang điểm tự viết, tệp `.docx` gom từ Internet.

2.000 tệp lấy ngẫu nhiên từ 15.124 tệp **không dùng để chỉnh lỗi** (phần lớn là văn bản pháp luật tiếng Trung,
nên không đại diện cho mọi loại tài liệu):

| Mở tệp | TrangDocx 0.9.1 | TrangDocx 0.9.0 | LibreOffice 24.2 |
|---|---|---|---|
| Điểm trung bình (0–100) | 72,6 | 64,3 | 46,5 |
| Đúng số trang | 72,4% | 49,2% | 23,9% |
| Gần giống hệt (từ 90 điểm) | 28,2% | 23,0% | 1,8% |
| Lệch nặng (dưới 50 điểm) | 11,4% | 41,8% | 68,3% |

4.571 tệp đa ngôn ngữ (**có dùng để chỉnh lỗi** ở bản 0.9.1, nên con số lạc quan hơn thực tế):

| Mở tệp | TrangDocx 0.9.1 | TrangDocx 0.9.0 | LibreOffice 24.2 |
|---|---|---|---|
| Điểm trung bình (0–100) | 81,9 | 79,3 | 76,0 |
| Đúng số trang | 84,6% | 77,5% | 70,9% |
| Gần giống hệt (từ 90 điểm) | 47,0% | 45,5% | 47,4% |
| Lệch nặng (dưới 50 điểm) | 7,6% | 17,0% | 23,7% |

Lưu rồi mở lại, đo ở bản 0.9.0:

| Lưu rồi mở lại (495 tệp) | TrangDocx | LibreOffice |
|---|---|---|
| Sửa một chỗ rồi lưu | 97,1 | 93,7 |
| Ghi lại cả tệp | 96,5 | 93,7 |

## Góp ý, báo lỗi

Mở **Issues**, ghi bản đang dùng, các bước gặp lỗi, kèm ảnh chụp và tệp `.docx` nếu chia sẻ được.
**Đừng đính kèm tệp có thông tin riêng tư**, vì ai cũng xem được Issues.

## Build từ mã nguồn

    sudo apt install g++ cmake pkg-config qt6-base-dev qt6-svg-dev zlib1g-dev libhunspell-dev libhyphen-dev libssl-dev
    sh packaging/build-deb.sh

## Giấy phép

- Mã nguồn: Mozilla Public License 2.0, xem `LICENSE`
- Biểu tượng: Fluent của Microsoft, giấy phép MIT, xem `icons/LICENSE.txt`
- Định nghĩa hình (`geom/`): lấy từ Apache POI, giấy phép Apache 2.0

TrangDocx là dự án độc lập, không liên quan đến Microsoft.

Link VNLF :  https://vietnamlinuxfamily.net/u/ownertrangoffice
