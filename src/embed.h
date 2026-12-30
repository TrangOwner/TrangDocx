// Khối hiển thị nằm trong dòng chữ: công thức toán (OMML) và bảng lồng trong ô.
// Chỉ để xem, XML gốc vẫn được giữ nguyên khi lưu.
#pragma once
#include "doc.h"
#include <QDomElement>
#include <functional>

struct Embed {
    double w = 0, asc = 0, desc = 0;  // đơn vị dàn trang
    std::function<void(QPainter &, QPointF)> draw;  // QPointF: mép trái, đường chân chữ
    // hình neo "không bao chữ" (trong ô bảng...): không chiếm chỗ, đặt theo trang (3), lề (2) hay cột/đoạn (1)
    int hRel = 0, vRel = 0;
    double fx = 0, fy = 0, fh = 0;
    bool behind = false;
    QVector<double> breaks;  // bảng lồng: các mốc (tính từ đỉnh) được phép cắt sang trang
};

// Ảnh của tệp theo mã quan hệ (r:embed)
using ImageSource = std::function<QImage(const QString &)>;
// Biểu đồ, SmartArt theo mã quan hệ: vẽ vector vào khung cỡ cho trước (point)
using VectorSource = std::function<bool(QPainter &, const QString &, const QSizeF &)>;
QImage cropped(const QImage &img, const QDomElement &srcRect);  // a:srcRect: phần nghìn phần trăm cắt từ mỗi cạnh

// Trả về rỗng nếu raw không phải công thức, bảng lồng hay hình trong dòng.
std::shared_ptr<Embed> makeEmbed(const QString &raw, const CharFmt &base, double avail, const ImageSource &images = {}, const VectorSource &vectors = {},
                                 const QHash<QString, StyleDef> *styles = nullptr);
// Chữ có định dạng bên trong hộp chữ, hình khối; vẽ vào khung rect (đơn vị dàn trang). false: không có.
double textBoxFitHeight(const QString &origRun, const CharFmt &base, double width, const QHash<QString, StyleDef> *styles);
// Bề rộng mà hộp chữ tự giãn (a:spAutoFit) theo chiều ngang cần: chữ ngang không ngắt dòng (wrap="none") hoặc chữ dọc
// (khi đó height là chiều cao hộp); 0 nếu hộp rộng cố định.
double textBoxFitWidth(const QString &origRun, const CharFmt &base, double height, const QHash<QString, StyleDef> *styles);
bool drawTextBox(QPainter &g, const QString &origRun, const CharFmt &base, const QRectF &rect, const QHash<QString, StyleDef> *styles = nullptr);
bool isEmbed(const QString &raw);
// Số trang đang vẽ, cho trường PAGE/NUMPAGES nằm trong hộp chữ của đầu/chân trang (0: giữ giá trị lưu trong tệp)
void setFieldPage(int page, int total, const QString &label = QString());  // label: số trang đã theo định dạng của phân đoạn
// Chữ trong w:txbxContent của `shape` (kèm wps:bodyPr), vẽ vào rect.
bool textBoxIn(QPainter &g, const QDomElement &shape, const CharFmt &base, const QRectF &rect, const ImageSource *images = nullptr,
               const QHash<QString, StyleDef> *styles = nullptr);

void setBoxTheme(const QByteArray &theme);  // theme dùng cho hình trong dòng dựng sau đó

// Danh sách đánh số của văn bản, cho chữ trong hộp. Chỉ có hiệu lực trong phạm vi khai báo,
// để không bao giờ giữ con trỏ tới văn bản đã đóng.
const QHash<QString, ListDef> *setBoxLists(const QHash<QString, ListDef> *lists);
struct BoxListScope {
    const QHash<QString, ListDef> *old;
    explicit BoxListScope(const QHash<QString, ListDef> *lists) : old(setBoxLists(lists)) {}
    ~BoxListScope() { setBoxLists(old); }
    BoxListScope(const BoxListScope &) = delete;
};
