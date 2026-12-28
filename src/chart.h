#pragma once
#include <QImage>
#include <QColor>
#include <QDomElement>
#include <QByteArray>
#include <QSizeF>

// Vẽ biểu đồ Word (cột, thanh, đường, vùng, tròn, vành khuyên, phân tán) từ số liệu lưu sẵn trong tệp.
// Trả về ảnh rỗng nếu gặp loại chưa hỗ trợ.
QImage renderChart(const QByteArray &chartXml, const QByteArray &themeXml, const QSizeF &sizePt);
// Vẽ SmartArt từ bản vẽ dự phòng (word/diagrams/drawingN.xml) mà Word lưu kèm.
QImage renderSmartArt(const QByteArray &drawingXml, const QByteArray &themeXml, const QSizeF &sizePt);
// Vẽ thẳng (vector) vào painter đang đặt gốc ở góc trái trên, đơn vị point. false: loại chưa hỗ trợ.
class QPainter;
bool paintChart(QPainter &g, const QByteArray &chartXml, const QByteArray &themeXml, const QSizeF &sizePt);
bool paintSmartArt(QPainter &g, const QByteArray &drawingXml, const QByteArray &themeXml, const QSizeF &sizePt);
// Màu của a:solidFill (hoặc màu đầu của a:gradFill) trong `holder`, tính cả màu theo chủ đề. Không hợp lệ nếu không nói gì.
QColor drawingColor(const QByteArray &themeXml, const QDomElement &holder);
