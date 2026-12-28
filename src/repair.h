#pragma once
#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>

// Sắp lại thẻ con theo đúng thứ tự của lược đồ OOXML và bù thuộc tính bắt buộc, để Word không
// báo tệp hỏng. Tài liệu đã đúng chuẩn thì giữ nguyên từng byte.
QString repairOoxml(const QString &xml);

// Dọn gói .docx trước khi ghi: quan hệ gãy, mục thư mục, loại nội dung còn thiếu.
void repairPackage(QList<QPair<QString, QByteArray>> &files);
