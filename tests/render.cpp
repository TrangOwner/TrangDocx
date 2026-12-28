// Công cụ kiểm thử: vẽ từng trang của một .docx ra PNG.
#include "mainwindow.h"
void setupApp(QApplication &app);
int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    setupApp(app);
    const QStringList a = app.arguments();
    Doc d; QStringList notes; bool ours; QString err;
    QElapsedTimer t; t.start();
    if (!loadDocx(d, a.value(1), &notes, &ours, &err)) { qWarning("load failed: %s", qPrintable(err)); return 1; }
    Editor ed;
    ed.resize(1000, 800);
    ed.reset(d);
    if (a.size() > 3 && a[3].endsWith(".docx")) {  // ghi lại toàn bộ từ mô hình (không dùng XML gốc của khối)
        const bool one = a.value(4) == "one";  // sửa một chỗ rồi lưu như người dùng thật
        if (a.value(4) == "edit" || one) { ed.doc.tracking = true; ed.select({0, -1, 0}, {0, -1, 0}); ed.insertText("X"); ed.newParagraph(); ed.backspace(false); }
        if (!one) for (Block &b : ed.doc.blocks) { b.raw.clear(); b.group = 0; }
        if (!saveDocx(ed.doc, a[3], &err)) { qWarning("save failed: %s", qPrintable(err)); return 1; }
        return 0;
    }
    printf("pages %d  words %d  ms %lld  notes: %s\n", ed.pageCount(), ed.wordCount(), (long long)t.elapsed(), qPrintable(notes.join(" | ")));
    const int dpi = 60, max = a.value(3, "6").toInt();
    for (int i = 0; i < ed.pageCount() && i < max; i++) {
        QImage img(int(ed.pageSize(i).width() * dpi / 72), int(ed.pageSize(i).height() * dpi / 72), QImage::Format_RGB32);
        img.fill(Qt::white);
        QPainter g(&img);
        g.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        g.scale(dpi / 72.0 / K, dpi / 72.0 / K);
        ed.paintPage(g, i, false);
        g.end();
        img.save(a.value(2) + QString("-%1.png").arg(i + 1, 2, 10, QChar('0')));
    }
}
