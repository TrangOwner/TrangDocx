// Sửa SmartArt: đọc các mục từ data.xml, sửa chữ tại chỗ; khi thêm bớt mục thì dựng lại quan hệ và vẽ lại hình đơn giản.
#pragma once
#include <QByteArray>
#include <QSizeF>
#include <QString>
#include <QVector>

namespace smartart {
struct Item {
    int level = 0;
    QString text;  // nhiều đoạn trong một mục nối bằng ↵
};
QVector<Item> read(const QByteArray &data);  // rỗng nếu không đọc được
// rebuilt: true khi bản vẽ phải dựng lại nên chỉ gần đúng so với bố cục gốc
bool write(QByteArray &data, QByteArray &drawing, const QVector<Item> &items, const QString &drawingRelId, const QSizeF &sizePt, bool *rebuilt);
}
