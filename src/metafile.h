#pragma once
#include <QImage>
#include <QString>
#include <QHash>

// Ảnh WMF/EMF (công thức MathType/Equation cũ, biểu đồ dán từ Excel...) vẽ lại bằng QPainter.
QImage renderMetafile(const QByteArray &bytes);
// Đọc mọi loại ảnh trong tệp Word: ảnh thường, WMF/EMF và bản nén .wmz/.emz.
QImage decodeImage(const QByteArray &bytes);
// Ký tự của phông Symbol / Wingdings đổi sang Unicode để hiển thị được trên Linux.
QString symbolText(const QString &font, uint code);
bool isSymbolFont(const QString &font);
