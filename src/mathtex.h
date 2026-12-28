#pragma once
#include <QString>

// LaTeX <-> công thức Word (OMML).
QString latexToOmml(const QString &latex);  // trả về <m:oMath>…</m:oMath>

struct MathSource {
    bool ok = false;     // đọc được để sửa
    bool exact = false;  // chuyển qua lại không mất cấu trúc nào
    QString latex;
};
MathSource ommlToLatex(const QString &raw);  // raw: <m:oMath> hoặc <m:oMathPara> một công thức
// Dựng lại công thức cũ từ LaTeX mới, giữ định dạng chữ và căn lề của bản cũ.
QString rebuildOmml(const QString &oldRaw, const QString &latex);
