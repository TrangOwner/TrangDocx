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

    sudo apt install ./trangdocx_0.9.0_amd64.deb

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
- Bảng nổi (có chữ bao quanh) bị đặt như bảng thường
- Chú thích cuối trang dài chưa tách được sang trang sau
- Hàng của bảng lồng cao chưa cắt được qua trang
- Thiếu phông của Microsoft nên phải thay phông, có thể lệch dòng, lệch trang
- Một số hình vẽ, nhóm hình, biểu đồ, định dạng ảnh chưa hỗ trợ
- Khoảng 1/6 số tệp thử còn lệch nặng; hơn 1/5 sai số trang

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

Chuẩn so sánh là OnlyOffice, **không phải Microsoft Word**. Thang điểm tự viết, chấm trên tệp `.docx`
gom từ Internet và không dùng để chỉnh lỗi.

| Mở tệp (4.571 tệp) | TrangDocx | LibreOffice |
|---|---|---|
| Điểm trung bình (0–100) | 79,3 | 76,0 |
| Đúng số trang | 77,5% | 70,9% |
| Gần giống hệt (từ 90 điểm) | 45,5% | 47,4% |
| Lệch nặng (dưới 50 điểm) | 17,0% | 23,7% |
| Không mở được | 6 | 21 |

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
