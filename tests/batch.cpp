// Công cụ kiểm thử hàng loạt: mở, dàn trang, vẽ, ghi lại toàn bộ, mở lại và so chữ.
#include "mainwindow.h"
void setupApp(QApplication &app);
static QString allText(const Doc &d) {
    QString s;
    for (const Block &b : d.blocks) {
        if (b.kind == Block::Text) s += b.para.text + "\n";
        for (const Para &p : b.cells) s += p.text + "\n";
    }
    s.remove(QChar::LineSeparator);
    s.remove(PARA_SEP);
    s.remove(QChar(0x2060));  // dấu giữ chỗ cho XML giữ nguyên (đánh dấu trang đôi khi đổi thành thuộc tính đoạn)
    s.remove('\n');
    return s;
}
int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    setupApp(app);
    const QStringList a = app.arguments();
    Doc d; QStringList notes; bool ours; QString err;
    QElapsedTimer t; t.start();
    const QString pass = qEnvironmentVariable("TVPASS");
    if (!loadDocx(d, a.value(1), &notes, &ours, &err, pass)) { printf("LOADFAIL %s\n", qPrintable(err)); return 0; }
    const qint64 loadMs = t.restart();
    Editor ed;
    ed.resize(1000, 800);
    ed.reset(d);
    const int pages = ed.pageCount();
    const qint64 layMs = t.restart();
    for (int i = 0; i < pages && i < 8; i++) {
        QImage img(int(ed.pageSize(i).width() * 40 / 72), int(ed.pageSize(i).height() * 40 / 72), QImage::Format_RGB32);
        img.fill(Qt::white);
        QPainter g(&img);
        g.scale(40 / 72.0 / K, 40 / 72.0 / K);
        ed.paintPage(g, i, false);
    }
    const qint64 paintMs = t.restart();
    Doc e = ed.doc;
    if (qEnvironmentVariableIsSet("TVSETPASS")) e.password = qEnvironmentVariable("TVSETPASS");
    for (Block &b : e.blocks) { b.raw.clear(); b.group = 0; }
    if (!saveDocx(e, a.value(2), &err)) { printf("SAVEFAIL %s\n", qPrintable(err)); return 0; }
    Doc f;
    if (!loadDocx(f, a.value(2), &notes, &ours, &err, e.password)) { printf("RELOADFAIL %s\n", qPrintable(err)); return 0; }
    const QString x = allText(ed.doc), y = allText(f);
    int at = 0;
    while (at < x.size() && at < y.size() && x[at] == y[at]) at++;
    if (x != y && qEnvironmentVariableIsSet("TVDIFF"))
        fprintf(stderr, "A[%s]\nB[%s]\n", qPrintable(x.mid(at - 30, 80)), qPrintable(y.mid(at - 30, 80)));
    if (x != y && qEnvironmentVariableIsSet("TVDIFF")) {
        auto raws = [](const Doc &d) {
            QStringList l;
            auto add = [&](const Para &p) { for (int i = 0; i < p.len(); i++) if (p.text[i] == QChar(0x2060)) l << d.formats[p.fmt[i]].raw.left(150); };
            for (const Block &b : d.blocks) { if (b.kind == Block::Text) add(b.para); for (const Para &p : b.cells) add(p); }
            return l;
        };
        QStringList a1 = raws(ed.doc);
        for (const QString &s : raws(f)) a1.removeOne(s);
        for (int i = 0; i < a1.size() && i < 8; i++) fprintf(stderr, "LOST %s\n", qPrintable(a1[i]));
    }
    printf("%s pages=%d load=%lld lay=%lld paint=%lld len=%lld/%lld at=%d\n", x == y ? "OK" : "TEXTDIFF", pages, (long long)loadMs, (long long)layMs, (long long)paintMs,
           (long long)x.size(), (long long)y.size(), x == y ? -1 : at);
}
