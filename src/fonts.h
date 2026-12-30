// Phông tài liệu cần mà máy không có: chọn phông thay cùng kiểu dáng (có chân, không chân, đều chữ).
#pragma once
#include <QByteArray>

// Đọc tên phông trong word/fontTable.xml, styles.xml, document.xml và đăng ký phông thay.
void substituteFonts(const QByteArray &fontTable, const QByteArray &styles, const QByteArray &document);

// Phông thay thế thấp hơn phông gốc thì dòng bị dồn lại: hệ số nhân chiều cao dòng (1 khi không cần).
double lineFactor(const QString &family);
// Phông thế cần thu ngang cho đúng bề rộng phông gốc
void fitWidth(class QFont &f);
