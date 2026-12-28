#pragma once
#include <QByteArray>
#include <QStringList>
#include <QVector>

// Đọc và sửa số liệu biểu đồ Word (phần word/charts/chartN.xml) cùng bảng tính nhúng đi kèm.
struct ChartData {
    QString title;
    QStringList categories, names;  // nhãn hàng, tên chuỗi số liệu
    QVector<QStringList> values;    // [chuỗi][hàng], để trống nghĩa là không có điểm
    bool scatter = false, pie = false;
};
// false nếu loại biểu đồ này chưa sửa được
bool readChartData(const QByteArray &xml, ChartData &out);
QByteArray writeChartData(const QByteArray &xml, const ChartData &d);
// kiểu: 0 cột, 1 thanh ngang, 2 đường, 3 vùng, 4 tròn, 5 vành khuyên, 6 phân tán
QByteArray newChartXml(int type, const ChartData &d);
QByteArray chartWorkbook(const ChartData &d);  // tệp .xlsx chứa đúng số liệu của biểu đồ
