// Vẽ hình DrawingML lấy thẳng từ XML của tệp: hình khối, nhóm hình, khung vẽ, ảnh, biểu đồ, SmartArt.
// Chỉ để hiển thị và in; khi lưu vẫn dùng XML gốc.
#pragma once
#include "doc.h"
#include <QDomElement>
#include <QPainter>
#include <functional>

struct GraphicSource {
    QByteArray theme;                                  // word/theme/theme1.xml
    std::function<QImage(const QString &)> image;      // ảnh theo mã quan hệ (kể cả ảnh đã vẽ của biểu đồ, SmartArt)
    CharFmt base;                                      // định dạng chữ mặc định của tài liệu
    std::function<bool(QPainter &, const QString &, const QSizeF &)> paint;  // biểu đồ, SmartArt dạng vector
    QHash<QString, StyleDef> styles;  // kiểu đoạn của tệp, cho chữ trong hộp
};
// Có hình vẽ được hay không (hình khối, nhóm, khung vẽ, biểu đồ, SmartArt).
bool canDrawGraphic(const QDomElement &drawing);
// Vẽ nội dung w:drawing vào khung rect (đơn vị dàn trang).
void drawGraphic(QPainter &g, const QDomElement &drawing, const QRectF &rect, const GraphicSource &src);
// Đối tượng giữ sẵn XML để vẽ lại nhiều lần; runXml là <w:r> chứa w:drawing.
std::shared_ptr<const Graphic> makeGraphic(const QString &runXml, const GraphicSource &src);

// ---- Hình kiểu cũ (VML trong w:pict / w:object): hộp chữ, hình khối, đường, nhóm, ảnh ----
struct VmlBox {
    bool floating = false;
    int wrap = 4;  // như Picture::wrap khi nổi
    double x = 0, y = 0, w = 0, h = 0;  // point
    int hrel = 0, vrel = 0, halign = -1, valign = -1, z = 0;  // như Picture
};
// false: không có hình nào vẽ được (đường kẻ ngang, hình mờ bản quyền, đối tượng rỗng).
bool vmlBox(const QDomElement &pict, VmlBox &out);
void drawVml(QPainter &g, const QDomElement &pict, const QRectF &rect, const GraphicSource &src);
std::shared_ptr<const Graphic> makeVml(const QString &runXml, const GraphicSource &src);
