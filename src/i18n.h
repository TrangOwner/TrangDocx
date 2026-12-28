#pragma once
#include <QString>

const char *L(const char *vi);  // chuỗi theo ngôn ngữ đang chọn
QString language();             // "en" hoặc "vi"
void setLanguageCode(const QString &code);
