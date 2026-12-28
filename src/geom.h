// Đường bao hình khối theo DrawingML: 187 hình dựng sẵn và hình tự vẽ (a:custGeom),
// tính theo đúng công thức trong tệp định nghĩa của chuẩn ECMA-376.
#pragma once
#include <QDomElement>
#include <QPainterPath>
#include <QRectF>
#include <QVector>

struct GeomPath {
    QPainterPath path;
    int fill = 1;  // 0 không tô, 1 tô, 2 sáng hơn, 3 sáng nhẹ, 4 tối hơn, 5 tối nhẹ
    bool stroke = true;
};
// spPr chứa a:prstGeom hoặc a:custGeom; emuW/emuH: cỡ thật của hình; r: khung cần vẽ.
// textRect (nếu có): vùng đặt chữ bên trong hình.
QVector<GeomPath> shapeGeometry(const QDomElement &spPr, double emuW, double emuH, const QRectF &r, QRectF *textRect = nullptr);
// Hình dựng sẵn theo tên, dùng thông số mặc định.
QVector<GeomPath> presetGeometry(const QString &prst, const QRectF &r);
