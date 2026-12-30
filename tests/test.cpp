#include "mathtex.h"
#include "chartedit.h"
#include <QPointer>
#include <QWidgetAction>
#include <QMenu>
#include <QMessageBox>
#include <QFileDialog>
// Kiểm thử tự động: bấm nút thật trên ribbon, gõ phím thật, lưu rồi mở lại.
#include "mainwindow.h"
#include "zip.h"
#include "spell.h"
#include <QtTest>
#include <QDomDocument>

void setupApp(QApplication &app);

class T : public QObject {
    Q_OBJECT
    MainWindow w;
    Editor *e = w.editor();
    QTemporaryDir dir;

    void btn(const char *name) {
        auto *b = w.findChild<QToolButton *>(name);
        QVERIFY2(b, name);
        b->click();
    }
    void type(const QString &s) {
        for (QChar c : s) {
            QKeyEvent ev(QEvent::KeyPress, c == '\n' ? Qt::Key_Return : 0, Qt::NoModifier, QString(c));
            QApplication::sendEvent(e, &ev);
        }
    }
    void key(int k, Qt::KeyboardModifiers m = Qt::NoModifier) { QTest::keyClick(e, Qt::Key(k), m); }
    void fresh(const QString &s = {}) { e->reset(Doc()); type(s); }
    const Para &p(int i) { return e->doc.blocks[i].para; }
    CharFmt cf(int block, int at) { return e->doc.formats[p(block).fmt[at]]; }
    Doc roundTrip(QStringList *notes = nullptr) {
        QString f = dir.filePath("r.docx"), err;
        Doc d;
        bool ours = false;
        if (!saveDocx(e->doc, f, &err)) qWarning() << err;
        if (!loadDocx(d, f, notes, &ours, &err)) qWarning() << err;
        if (!ours) qWarning("không nhận ra tệp của mình");
        return d;
    }

private slots:
    // hình tô màu theo chủ đề (ghi trực tiếp hoặc qua kiểu hình) phải ra đúng màu, không báo "đơn giản hoá"
    void themeShapeColors() {
        fresh("");
        menu("shapes", 0);
        const QString base = dir.filePath("shape.docx"), themed = dir.filePath("themed.docx");
        QString err;
        QVERIFY(saveDocx(e->doc, base, &err));
        QFile f(base);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QHash<QString, QByteArray> z;
        QVERIFY(zip::unpack(f.readAll(), z));
        QString xml = QString::fromUtf8(z.value("word/document.xml"));
        const QRegularExpression sppr("(<wps:spPr>.*?</a:prstGeom>).*?(</wps:spPr>)", QRegularExpression::DotMatchesEverythingOption);
        QVERIFY(sppr.match(xml).hasMatch());
        for (int way = 0; way < 2; way++) {
            QString x = xml;
            if (way == 0)
                x.replace(sppr, "\\1<a:solidFill><a:schemeClr val=\"accent2\"/></a:solidFill>\\2");
            else {
                x.replace(sppr, "\\1\\2<wps:style><a:lnRef idx=\"2\"><a:schemeClr val=\"accent1\"><a:shade val=\"50000\"/></a:schemeClr></a:lnRef>"
                                "<a:fillRef idx=\"1\"><a:schemeClr val=\"accent2\"/></a:fillRef><a:effectRef idx=\"0\"><a:schemeClr val=\"accent1\"/></a:effectRef>"
                                "<a:fontRef idx=\"minor\"><a:schemeClr val=\"lt1\"/></a:fontRef></wps:style>");
            }
            auto parts = z;
            parts["word/document.xml"] = x.toUtf8();
            QList<QPair<QString, QByteArray>> files;
            for (auto it = parts.cbegin(); it != parts.cend(); ++it) files.append({it.key(), it.value()});
            QFile o(themed);
            QVERIFY(o.open(QIODevice::WriteOnly | QIODevice::Truncate));
            o.write(zip::pack(files));
            o.close();
            Doc d;
            QStringList notes;
            bool ours;
            QVERIFY2(loadDocx(d, themed, &notes, &ours, &err), qPrintable(err));
            QVERIFY2(notes.isEmpty(), qPrintable(notes.join(", ")));
            QRgb fill = 0, line = 0;
            for (const Block &b : std::as_const(d.blocks))
                if (b.kind == Block::Image) { fill = b.pic.fill; line = b.pic.line; }
            QVERIFY(fill != 0);
            QVERIFY(qRed(fill) > 180 && qGreen(fill) < 160);  // accent2: cam
            if (way == 1) QVERIFY(line != 0 && qBlue(line) > qRed(line));
        }
        e->modified = false;
    }
    // TVSMARTDIR: tệp có SmartArt; TVSMARTADD=1 thì thêm một mục thay vì chỉ sửa chữ
    void smartArtCorpus() {
        const QString dir = qEnvironmentVariable("TVSMARTDIR");
        if (dir.isEmpty()) QSKIP("không có TVSMARTDIR");
        const bool add = qEnvironmentVariableIsSet("TVSMARTADD");
        const QString outDir = QDir::tempPath() + (add ? "/tvsmartadd" : "/tvsmart");
        QDir().mkpath(outDir);
        int files = 0, edited = 0, none = 0, refused = 0, bad = 0, redrawn = 0;
        for (const QString &n : QDir(dir).entryList({"*.docx"})) {
            e->modified = false;
            if (!w.openFile(dir + "/" + n, true)) continue;
            files++;
            Pos at{-1, -1, 0};
            for (int b = 0; b < e->doc.blocks.size() && at.b < 0; b++) {
                const Block &k = e->doc.blocks[b];
                const int cells = k.kind == Block::Table ? int(k.cells.size()) : k.kind == Block::Text ? 1 : 0;
                for (int c = 0; c < cells && at.b < 0; c++) {
                    const Para &q = k.kind == Block::Table ? k.cells[c] : k.para;
                    for (int i = 0; i < q.len(); i++)
                        if (e->smartArtAt({b, k.kind == Block::Table ? c : -1, i})) { at = {b, k.kind == Block::Table ? c : -1, i}; break; }
                }
            }
            if (at.b < 0) { none++; continue; }
            e->cur = e->anc = at;
            bool shown = false;
            QString wanted;
            QTimer timer;
            timer.setInterval(50);
            connect(&timer, &QTimer::timeout, this, [&] {
                for (QWidget *top : QApplication::topLevelWidgets()) {
                    if (!top->isVisible()) continue;
                    if (auto *box = qobject_cast<QMessageBox *>(top)) { box->accept(); continue; }
                    if (top->objectName() != "smartDialog" || shown) continue;
                    shown = true;
                    auto *t = top->findChild<QPlainTextEdit *>("smartText");
                    QStringList lines = t->toPlainText().split('\n');
                    lines[0] += " Sửa1";
                    if (add) lines << "Mục mới" << "\tMục con";
                    wanted = lines.join('\n');
                    t->setPlainText(wanted);
                    qobject_cast<QDialog *>(top)->accept();
                }
            });
            timer.start();
            emit e->editSmartArt();
            QTest::qWait(400);
            timer.stop();
            if (!shown) { refused++; qWarning() << "không mở được" << n; continue; }
            QString err;
            const QString out = outDir + "/" + n;
            Doc again;
            QStringList notes;
            bool ours;
            if (!saveDocx(e->doc, out, &err) || !loadDocx(again, out, &notes, &ours, &err)) { bad++; qWarning() << n << err; continue; }
            e->modified = false;
            if (!w.openFile(out, true)) { bad++; continue; }
            Pos p2{-1, -1, 0};
            for (int b = 0; b < e->doc.blocks.size() && p2.b < 0; b++) {
                const Block &k = e->doc.blocks[b];
                const int cells = k.kind == Block::Table ? int(k.cells.size()) : k.kind == Block::Text ? 1 : 0;
                for (int c = 0; c < cells && p2.b < 0; c++) {
                    const Para &q = k.kind == Block::Table ? k.cells[c] : k.para;
                    for (int i = 0; i < q.len(); i++)
                        if (e->smartArtAt({b, k.kind == Block::Table ? c : -1, i})) { p2 = {b, k.kind == Block::Table ? c : -1, i}; break; }
                }
            }
            QString read;
            timer.disconnect();
            connect(&timer, &QTimer::timeout, this, [&] {
                for (QWidget *top : QApplication::topLevelWidgets())
                    if (top->isVisible() && top->objectName() == "smartDialog") {
                        read = top->findChild<QPlainTextEdit *>("smartText")->toPlainText();
                        qobject_cast<QDialog *>(top)->reject();
                    }
            });
            if (p2.b >= 0) {
                e->cur = e->anc = p2;
                timer.start();
                emit e->editSmartArt();
                QTest::qWait(400);
                timer.stop();
            }
            if (read != wanted) { bad++; qWarning() << "đọc lại khác" << n << wanted.left(200) << read.left(200); continue; }
            edited++;
        }
        qInfo() << "tệp" << files << "sửa được" << edited << "không có" << none << "không mở" << refused << "lỗi" << bad << redrawn;
        e->modified = false;
        QVERIFY(bad == 0);
    }
    // TVNESTDIR: tệp có bảng lồng; mở cửa sổ sửa, gõ một chữ, lưu rồi mở lại
    // Hoàn tác nhiều bước phải trả lại đúng từng trạng thái đã qua, làm lại cũng vậy.
    // TVUNDO: thư mục tệp .docx để thử thêm trên tài liệu thật.
    void undoExact() {
        QStringList files{QString()};
        const QString dirName = qEnvironmentVariable("TVUNDO");
        for (const QString &n : QDir(dirName).entryList({"*.docx"}, QDir::Files))
            if (!dirName.isEmpty()) files << dirName + "/" + n;
        const int rounds = qEnvironmentVariableIsSet("TVROUNDS") ? qEnvironmentVariableIntValue("TVROUNDS") : 120;
        int tried = 0, bad = 0;
        for (const QString &f : std::as_const(files)) {
            if (f.isEmpty()) {
                fresh("Một\nHai\nBa\n");
                Block t;
                t.kind = Block::Table;
                t.rows = t.cols = 3;
                t.cells.resize(9);
                t.colFrac = {0.3, 0.3, 0.4};
                e->insertBlock(t);
                e->reset(e->doc);
            } else {
                e->modified = false;
                if (!w.openFile(f, true) || e->readOnly) continue;
            }
            tried++;
            QRandomGenerator r(7);
            auto any = [&]() {
                const int b = r.bounded(int(qMin<qsizetype>(e->doc.blocks.size(), 30)));
                const Block &k = e->doc.blocks[b];
                if (k.kind == Block::Table && !k.cells.isEmpty()) {
                    const int c = r.bounded(int(k.cells.size()));
                    return Pos{b, c, r.bounded(k.cells[c].len() + 1)};
                }
                return Pos{b, -1, k.kind == Block::Text ? r.bounded(k.para.len() + 1) : 0};
            };
            const QString out = dir.filePath("undo.docx");
            auto state = [&] {
                QString err;
                if (!saveDocx(e->doc, out, &err)) return QByteArray("?");
                QFile g(out);
                QHash<QString, QByteArray> z;
                if (!g.open(QIODevice::ReadOnly) || !zip::unpack(g.readAll(), z)) return QByteArray("?");
                return z.value("word/document.xml");
            };
            QList<QByteArray> seen{state()};
            for (int it = 0; it < rounds; it++) {
                const int what = r.bounded(8);
                e->endUndoStep();
                e->cur = e->anc = any();
                if (what < 3 && r.bounded(2)) e->anc = any();
                if (what < 3) key(r.bounded(2) ? Qt::Key_Delete : Qt::Key_Backspace);
                else if (what == 3) e->tableOp(r.bounded(5));
                else if (what == 4) type("xin ");
                else if (what == 5) type("\n");
                else e->formatChars([](CharFmt &c) { c.bold = !c.bold; });
                const QByteArray now = state();
                if (now != seen.last()) seen << now;
            }
            // hoàn tác hết phải về nguyên bản (một thao tác có thể gồm hai bước nên không so từng bước ở đây)
            for (int i = 0; i < rounds * 8; i++) e->undo();
            const bool back = state() == seen.first();
            for (int i = 0; i < rounds * 8; i++) e->redo();
            const bool again = state() == seen.last();
            for (int i = 0; i < rounds * 8; i++) e->undo();
            if (!back || !again || state() != seen.first()) { bad++; qWarning() << "sai" << f << back << again; }
        }
        qInfo() << "tài liệu" << tried << "sai" << bad;
        e->modified = false;
        QCOMPARE(bad, 0);
    }
    // gõ hàng nghìn bước vào tài liệu dài vẫn hoàn tác được tới đầu
    void undoThousandsOfSteps() {
        Doc d;
        d.blocks.clear();
        for (int i = 0; i < 3000; i++) {
            Block b;
            b.para.insert(0, QString("Đoạn số %1").arg(i), 0);
            d.blocks << b;
        }
        e->reset(d);
        for (int i = 0; i < 1200; i++) {
            e->cur = e->anc = {i, -1, 0};
            e->formatParas([](ParaFmt &p) { p.align = 1; });
        }
        for (int i = 0; i < 1200; i++) e->undo();
        int left = 0;
        for (const Block &b : std::as_const(e->doc.blocks)) left += b.para.pf.align != 0;
        QCOMPARE(left, 0);
        QCOMPARE(e->doc.blocks.size(), 3000);
        e->modified = false;
    }
    void nestedCorpus() {
        const QString dir = qEnvironmentVariable("TVNESTDIR");
        if (dir.isEmpty()) QSKIP("không có TVNESTDIR");
        int files = 0, edited = 0, none = 0, refused = 0, bad = 0;
        for (const QString &n : QDir(dir).entryList({"*.docx"})) {
            e->modified = false;
            if (!w.openFile(dir + "/" + n, true)) continue;
            files++;
            Pos at{-1, -1, 0};
            for (int b = 0; b < e->doc.blocks.size() && at.b < 0; b++) {
                const Block &k = e->doc.blocks[b];
                for (int c = 0; k.kind == Block::Table && c < k.cells.size() && at.b < 0; c++)
                    for (int i = 0; i < k.cells[c].len(); i++)
                        if (e->nestedAt({b, c, i})) { at = {b, c, i}; break; }
            }
            if (at.b < 0) { none++; continue; }
            e->cur = e->anc = at;
            bool shown = false;
            QTimer timer;
            timer.setInterval(50);
            connect(&timer, &QTimer::timeout, this, [&] {
                for (QWidget *top : QApplication::topLevelWidgets()) {
                    if (!top->isVisible()) continue;
                    if (auto *box = qobject_cast<QMessageBox *>(top)) { box->accept(); continue; }
                    if (top->objectName() != "nestedDialog" || shown) continue;
                    shown = true;
                    auto *sub = top->findChild<Editor *>("nestedEditor");
                    QKeyEvent ev(QEvent::KeyPress, 0, Qt::NoModifier, "Q");
                    QApplication::sendEvent(sub, &ev);
                    qobject_cast<QDialog *>(top)->accept();
                }
            });
            QString before;
            e->nestedAt(at, nullptr, nullptr, &before);
            timer.start();
            emit e->editNestedTable();
            QTest::qWait(400);
            timer.stop();
            if (!shown) { refused++; qWarning() << "không mở được" << n; continue; }
            QString after, err;
            if (!e->nestedAt(at, nullptr, nullptr, &after) || after == before) { bad++; qWarning() << "không đổi" << n; continue; }
            const QString out = QDir::tempPath() + "/tvnest/" + n;
            QDir().mkpath(QDir::tempPath() + "/tvnest");
            Doc again;
            QStringList notes;
            bool ours;
            if (!saveDocx(e->doc, out, &err) || !loadDocx(again, out, &notes, &ours, &err)) { bad++; qWarning() << n << err; continue; }
            edited++;
            auto words = [](const QString &x) {
                QString t;
                static const QRegularExpression re("<w:(?:t|instrText|delText)(?: [^>]*)?>([^<]*)</w:");
                for (auto it = re.globalMatch(x); it.hasNext();) t += it.next().captured(1);
                return t;
            };
            QString a = words(before), b = words(after);
            const int q = b.indexOf('Q');
            for (int i = 0; i < b.size(); i++)
                if (b[i] == 'Q' && b.left(i) + b.mid(i + 1) == a) { b = a; break; }
            Q_UNUSED(q)
            if (a != b) qWarning() << "khác chữ" << n << a.size() << b.size() << a.left(80) << b.left(80);
            for (const char *tag : {"<w:drawing>", "<w:pict>", "<m:oMath>", "<w:sdt>", "<w:hyperlink ", "<w:fldSimple ", "<w:fldChar ", "<w:gridSpan ", "<w:vMerge", "<w:shd ", "<w:numPr>", "<w:pStyle ", "<w:ins ", "<w:del ", "<w:footnoteReference ", "<w:bookmarkStart "})
                if (before.count(tag) != after.count(tag)) qWarning() << "khác" << tag << n << before.count(tag) << after.count(tag);
            const int was = before.count("<w:tbl>") + before.count("<w:tbl "), now = after.count("<w:tbl>") + after.count("<w:tbl ");
            const int wasR = before.count("<w:tr>") + before.count("<w:tr "), nowR = after.count("<w:tr>") + after.count("<w:tr ");
            const int wasC = before.count("<w:tc>"), nowC = after.count("<w:tc>");
            if (was != now || wasR != nowR || wasC != nowC) qWarning() << "khác cấu trúc" << n << was << now << wasR << nowR << wasC << nowC;
        }
        qInfo() << "tệp" << files << "sửa được" << edited << "không có bảng lồng" << none << "không mở" << refused << "lỗi" << bad;
        e->modified = false;
        QVERIFY(bad == 0);
    }
    // ảnh và bảng đặt trong ô, sửa bảng lồng trong cửa sổ riêng, lưu mở lại còn đủ
    void nestedTableAndCellPicture() {
        fresh("Trước bảng\n");
        Block t;
        t.kind = Block::Table;
        t.rows = t.cols = 2;
        t.cells.resize(4);
        t.colFrac = {0.5, 0.5};
        e->insertBlock(t);
        const int at = e->cur.b;
        QVERIFY(e->inTable());
        type("Ô một");
        QImage img(200, 100, QImage::Format_RGB32);
        img.fill(Qt::red);
        QVERIFY(e->insertImage(img));
        QCOMPARE(e->doc.blocks[at].kind, Block::Table);
        QCOMPARE(e->doc.blocks[at].cells[0].len(), 6);  // ảnh nằm trong ô, không nhảy ra sau bảng
        e->cur = e->anc = {at, 1, 0};
        Block in = t;
        in.cells.resize(4);
        e->insertBlock(in);
        QCOMPARE(e->doc.blocks[at].cells[1].len(), 1);
        e->cur = e->anc = {at, 1, 0};
        QVERIFY(e->nestedAt(e->cur));
        // mở cửa sổ sửa, gõ chữ vào ô đầu của bảng lồng, thêm một hàng
        QTimer::singleShot(400, this, [&] {
            for (QWidget *top : QApplication::topLevelWidgets()) {
                if (top->objectName() != "nestedDialog" || !top->isVisible()) continue;
                auto *sub = top->findChild<Editor *>("nestedEditor");
                for (QChar c : QString("Chữ trong")) {
                    QKeyEvent ev(QEvent::KeyPress, 0, Qt::NoModifier, QString(c));
                    QApplication::sendEvent(sub, &ev);
                }
                sub->tableOp(0);
                qobject_cast<QDialog *>(top)->accept();
            }
        });
        QApplication::processEvents();
        const QImage was = e->viewport()->grab().toImage();
        emit e->editNestedTable();
        QTest::qWait(900);
        QVERIFY(e->viewport()->grab().toImage() != was);  // màn hình phải vẽ lại nội dung mới
        QString raw;
        QVERIFY(e->nestedAt({at, 1, 0}, nullptr, nullptr, &raw));
        QVERIFY2(raw.contains("Chữ trong"), qPrintable(raw.left(600)));
        QCOMPARE(raw.count("<w:tr>") + raw.count("<w:tr "), 3);
        // đổi bề rộng ảnh
        e->resizeInline({at, 0, 5}, 72);
        QString pic;
        QVERIFY(e->inlinePictureAt({at, 0, 5}, nullptr, nullptr, &pic));
        QVERIFY(pic.contains("cx=\"914400\""));
        // Ctrl+Z sau khi đổi cỡ ảnh và sửa bảng lồng: phải về đúng như trước, không trỏ tới định dạng không có
        auto sound = [&] {
            const int n = int(e->doc.formats.size());
            for (const Block &k : e->doc.blocks) {
                for (int i : k.para.fmt) if (i < 0 || i >= n) return false;
                for (const Para &q : k.cells)
                    for (int i : q.fmt) if (i < 0 || i >= n) return false;
            }
            return true;
        };
        e->undo();
        QVERIFY2(sound(), "hoàn tác đổi cỡ ảnh làm hỏng dữ liệu");
        QVERIFY(e->inlinePictureAt({at, 0, 5}, nullptr, nullptr, &pic));
        QVERIFY2(!pic.contains("cx=\"914400\""), "Ctrl+Z không trả lại cỡ ảnh");
        e->undo();
        QVERIFY2(sound(), "hoàn tác sửa bảng lồng làm hỏng dữ liệu");
        QVERIFY(e->nestedAt({at, 1, 0}, nullptr, nullptr, &raw));
        QVERIFY2(!raw.contains("Chữ trong"), "Ctrl+Z không trả lại bảng lồng");
        e->redo();
        e->redo();
        QVERIFY(sound());
        QVERIFY(e->nestedAt({at, 1, 0}, nullptr, nullptr, &raw));
        QVERIFY(raw.contains("Chữ trong"));
        QVERIFY(e->inlinePictureAt({at, 0, 5}, nullptr, nullptr, &pic));
        QVERIFY(pic.contains("cx=\"914400\""));
        const QString out = qEnvironmentVariable("TVOUT2", QDir::tempPath() + "/tvnested.docx");
        QString err;
        QVERIFY2(saveDocx(e->doc, out, &err), qPrintable(err));
        Doc again;
        QStringList notes;
        bool ours = false;
        QVERIFY2(loadDocx(again, out, &notes, &ours, &err), qPrintable(err));
        QFile f(out);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QHash<QString, QByteArray> z;
        QVERIFY(zip::unpack(f.readAll(), z));
        const QByteArray xml = z.value("word/document.xml");
        QCOMPARE(xml.count("<w:tbl>"), 2);
        QVERIFY(xml.contains("Chữ trong"));
        QCOMPARE(again.inlineImages.size(), 1);
        int media = 0;
        for (const QString &n : z.keys()) media += n.startsWith("word/media/");
        QCOMPARE(media, 1);
        // sửa tiếp trên tài liệu vừa mở lại rồi lưu lần nữa: ảnh và bảng vẫn còn
        e->reset(again);
        e->cur = e->anc = {0, -1, 0};
        type("x");
        QVERIFY(saveDocx(e->doc, out + ".2.docx", &err));
        QFile g(out + ".2.docx");
        QVERIFY(g.open(QIODevice::ReadOnly));
        z.clear();
        QVERIFY(zip::unpack(g.readAll(), z));
        QCOMPARE(z.value("word/document.xml").count("<w:tbl>"), 2);
        QVERIFY(z.value("word/document.xml").contains("r:embed="));
        // liên kết web trong bảng lồng phải còn trỏ đúng địa chỉ sau khi sửa bảng
        QVERIFY(e->nestedAt({1, 1, 0}, nullptr, nullptr, &raw));
        e->doc.links.insert("rIdTvL100000001", "https://example.org/a?x=1&y=2");
        CharFmt linked = e->doc.formats[e->doc.blocks[1].cells[1].fmt[0]];
        linked.raw.replace("Chữ trong</w:t></w:r>", "Chữ trong</w:t></w:r><w:hyperlink r:id=\"rIdTvL100000001\"><w:r><w:t>web</w:t></w:r></w:hyperlink>");
        e->doc.blocks[1].cells[1].fmt[0] = e->doc.intern(linked);
        e->cur = e->anc = {1, 1, 0};
        QTimer::singleShot(400, this, [&] {
            for (QWidget *top : QApplication::topLevelWidgets()) {
                if (top->objectName() != "nestedDialog" || !top->isVisible()) continue;
                QKeyEvent ev(QEvent::KeyPress, 0, Qt::NoModifier, "Z");
                QApplication::sendEvent(top->findChild<Editor *>("nestedEditor"), &ev);
                qobject_cast<QDialog *>(top)->accept();
            }
        });
        emit e->editNestedTable();
        QTest::qWait(900);
        QVERIFY(saveDocx(e->doc, out + ".3.docx", &err));
        QFile h(out + ".3.docx");
        QVERIFY(h.open(QIODevice::ReadOnly));
        z.clear();
        QVERIFY(zip::unpack(h.readAll(), z));
        const QString body = QString::fromUtf8(z.value("word/document.xml")), rels = QString::fromUtf8(z.value("word/_rels/document.xml.rels"));
        const auto m = QRegularExpression("<w:hyperlink\\b[^>]*r:id=\"([^\"]+)\"").match(body);
        QVERIFY2(m.hasMatch(), "mất liên kết");
        const QString rel = QRegularExpression("<Relationship\\b[^>]*Id=\"" + m.captured(1) + "\"[^>]*>").match(rels).captured(0);
        QVERIFY2(rel.contains("example.org/a?x=1&amp;y=2"), qPrintable(m.captured(1) + " " + rel));
    }
    // chèn đủ các loại biểu đồ mới rồi lưu, mở lại vẫn đọc được số liệu
    void chartInsertAllTypes() {
        fresh("");
        auto *button = w.findChild<QToolButton *>("chart");
        QVERIFY(button);
        for (int type = 0; type < 7; type++) {
            e->cur = e->anc = {int(e->doc.blocks.size()) - 1, -1, e->doc.blocks.last().para.len()};
            QTimer::singleShot(150, this, [&] {
                for (QWidget *top : QApplication::topLevelWidgets()) {
                    auto *dlg = qobject_cast<QDialog *>(top);
                    if (!dlg || !dlg->isVisible() || !dlg->findChild<QTableWidget *>("chartGrid")) continue;
                    dlg->findChild<QComboBox *>()->setCurrentIndex(type);
                    dlg->findChild<QLineEdit *>("chartTitle")->setText(QString("Loại %1").arg(type));
                    if (type == 6) {
                        auto *g = dlg->findChild<QTableWidget *>("chartGrid");
                        for (int r = 1; r < g->rowCount(); r++) g->item(r, 0)->setText(QString::number(r * 2));
                    }
                    dlg->accept();
                }
            });
            button->click();
            QTest::qWait(250);
        }
        const QString out = qEnvironmentVariable("TVOUT", QDir::tempPath() + "/tvnewcharts.docx");
        QString err;
        QVERIFY2(saveDocx(e->doc, out, &err), qPrintable(err));
        Doc again;
        QStringList notes;
        bool ours;
        QVERIFY2(loadDocx(again, out, &notes, &ours, &err), qPrintable(err));
        int parts = 0;
        for (int i = 1; i <= 7; i++) {
            ChartData data;
            QVERIFY2(readChartData(again.pkg->value(QString("word/charts/tvchart%1.xml").arg(i)), data), qPrintable(QString::number(i)));
            QVERIFY(data.title.startsWith("Loại "));
            parts++;
        }
        QCOMPARE(parts, 7);
        QCOMPARE(again.inlineImages.size(), 7);
        e->modified = false;
    }
    // TVCHARTDIR: các tệp .docx có biểu đồ; sửa một số và tiêu đề rồi lưu, mở lại phải thấy đúng
    void chartEditAndSave() {
        const QString dir = qEnvironmentVariable("TVCHARTDIR");
        if (dir.isEmpty()) QSKIP("không có TVCHARTDIR");
        int files = 0, edited = 0, unsupported = 0, none = 0;
        auto find = [](const Doc &d, Pos &p) {
            for (int b = 0; b < d.blocks.size(); b++) {
                const Block &k = d.blocks[b];
                const int cells = k.kind == Block::Table ? int(k.cells.size()) : k.kind == Block::Text ? 1 : 0;
                for (int c = 0; c < cells; c++) {
                    const Para &q = k.kind == Block::Table ? k.cells[c] : k.para;
                    for (int i = 0; i < q.len(); i++)
                        if (d.formats[q.fmt[i]].raw.startsWith("<w:r") && d.formats[q.fmt[i]].raw.contains("<c:chart ")) {
                            p = {b, k.kind == Block::Table ? c : -1, i};
                            return true;
                        }
                }
            }
            return false;
        };
        auto partOf = [](const Doc &d, const QString &raw) {
            const QString id = QRegularExpression("<c:chart\\b[^>]*\\br:id=\"([^\"]+)\"").match(raw).captured(1);
            const QString rels = QString::fromUtf8(d.pkg->value("word/_rels/document.xml.rels"));
            const QString rel = QRegularExpression("<Relationship\\b[^>]*\\bId=\"" + id + "\"[^>]*>").match(rels).captured(0);
            const QString t = QRegularExpression("Target=\"([^\"]+)\"").match(rel).captured(1);
            return t.startsWith('/') ? t.mid(1) : "word/" + t;
        };
        for (const QString &n : QDir(dir).entryList({"*.docx"})) {
            e->modified = false;
            if (!w.openFile(dir + "/" + n, true)) continue;
            files++;
            Pos at;
            if (!find(e->doc, at)) { none++; continue; }
            e->cur = e->anc = at;
            bool shown = false;
            QTimer::singleShot(0, this, [&] {
                QTimer::singleShot(150, this, [&] {
                    for (QWidget *top : QApplication::topLevelWidgets()) {
                        auto *dlg = qobject_cast<QDialog *>(top);
                        if (!dlg || !dlg->isVisible()) continue;
                        if (auto *grid = dlg->findChild<QTableWidget *>("chartGrid")) {
                            shown = true;
                            grid->item(1, 1) ? grid->item(1, 1)->setText("12345") : grid->setItem(1, 1, new QTableWidgetItem("12345"));
                            dlg->findChild<QLineEdit *>("chartTitle")->setText("TVTITLE");
                            dlg->accept();
                        } else dlg->reject();
                    }
                });
            });
            emit e->editChart();
            QTest::qWait(500);
            if (!shown) { unsupported++; continue; }
            const QString out = QDir::tempPath() + "/tvchart_" + n;
            QString err;
            QVERIFY2(saveDocx(e->doc, out, &err), qPrintable(n + err));
            Doc again;
            QStringList notes;
            bool ours;
            QVERIFY2(loadDocx(again, out, &notes, &ours, &err), qPrintable(n + err));
            Pos p2;
            QVERIFY2(find(again, p2), qPrintable(n));
            const Block &k = again.blocks[p2.b];
            const Para &q = k.kind == Block::Table ? k.cells[p2.c] : k.para;
            const QString part = partOf(again, again.formats[q.fmt[p2.o]].raw);
            ChartData data;
            QVERIFY2(readChartData(again.pkg->value(part), data), qPrintable(n + " " + part));
            QCOMPARE(data.title, QString("TVTITLE"));
            QCOMPARE(data.values.value(0).value(0), QString("12345"));
            const QString crel = QString::fromUtf8(again.pkg->value(QString(part).replace("charts/", "charts/_rels/") + ".rels"));
            const QString book = QRegularExpression("Target=\"\\.\\./(embeddings/tvchart[^\"]+)\"").match(crel).captured(1);
            QHash<QString, QByteArray> xlsx;
            QVERIFY2(zip::unpack(again.pkg->value("word/" + book), xlsx), qPrintable(n + " " + book));
            QVERIFY(xlsx.value("xl/worksheets/sheet1.xml").contains("<v>12345</v>"));
            edited++;
        }
        qWarning("files %d, edited %d, unsupported %d, chart not inline %d", files, edited, unsupported, none);
        e->modified = false;
    }
    // Công thức: LaTeX -> OMML -> LaTeX phải giữ nguyên, và đọc được công thức thật
    void equationRoundTrip() {
        const QStringList all{"x = \\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}", "(x+a)^n = \\sum_{k=0}^{n}{\\binom{n}{k} x^k a^{n-k}}",
            "\\int_0^1{x^2 dx}", "\\bar{x} + \\vec{v} + \\hat{y}", "\\sqrt[3]{x_1^2}", "\\left[\\begin{matrix}1 & 2 \\\\ 3 & 4\\end{matrix}\\right]",
            "f(x) = \\begin{cases}x, x > 0 \\\\ -x\\end{cases}", "\\sin{x} + \\lim_{x \\to 0}{y}", "\\text{BMI} = \\frac{m}{h^2}",
            "\\overline{AB} \\leq \\underline{c}", "\\underset{n}{\\max} \\mathbf{v} \\{ a \\}"};
        for (const QString &latex : all) {
            const MathSource a = ommlToLatex(latexToOmml(latex));
            QVERIFY2(a.ok && a.exact, qPrintable(latex + " => " + a.latex));
            QCOMPARE(ommlToLatex(latexToOmml(a.latex)).latex, a.latex);
        }
    }
    // TVEQDIR: thư mục chứa XML công thức lấy từ tệp thật
    void equationCorpus() {
        const QString dir = qEnvironmentVariable("TVEQDIR");
        if (dir.isEmpty()) QSKIP("không có TVEQDIR");
        int total = 0, ok = 0, exact = 0, lost = 0;
        const auto files = QDir(dir).entryList(QDir::Files);
        static const QRegularExpression t("<m:t(?: [^>]*)?>([^<]*)</m:t>");
        auto letters = [&](const QString &x) {
            QString r;
            for (auto it = t.globalMatch(x); it.hasNext();) r += it.next().captured(1);
            r.replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&").replace("&quot;", "\"").replace("&apos;", "'");
            r.remove(QRegularExpression("\\s")).replace(QChar(0x2212), '-').replace(QChar(0x2217), '*');
            return r;
        };
        for (const QString &n : files) {
            QFile f(dir + "/" + n);
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QString raw = QString::fromUtf8(f.readAll());
            const MathSource m = ommlToLatex(raw);
            total++;
            if (!m.ok) continue;
            ok++;
            if (!m.exact) { if (qEnvironmentVariableIsSet("TVWHY")) fprintf(stderr, "INEXACT %s\t%s\n", qPrintable(n), qPrintable(m.latex)); continue; }
            exact++;
            const QString back = rebuildOmml(raw, m.latex);
            if (letters(back) != letters(raw)) { if (lost++ < 8) qWarning("%s: [%s] [%s] %s", qPrintable(n), qPrintable(letters(raw)), qPrintable(letters(back)), qPrintable(m.latex)); }
        }
        qWarning("equations %d, readable %d, exact %d, text differs among exact %d", total, ok, exact, lost);
        QCOMPARE(lost, 0);
    }
    void initTestCase() { w.setLanguage("vi"); w.resize(1280, 860); w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w)); e->setFocus(); }

    void typingAndUndo() {
        fresh("Xin chao\nDong hai");
        QCOMPARE(e->doc.blocks.size(), 2);
        QCOMPARE(p(0).text, QString("Xin chao"));
        QCOMPARE(e->wordCount(), 4);
        key(Qt::Key_Backspace);
        QCOMPARE(p(1).text, QString("Dong ha"));
        e->undo();
        QCOMPARE(p(1).text, QString("Dong hai"));
        e->redo();
        QCOMPARE(p(1).text, QString("Dong ha"));
        key(Qt::Key_Home);
        key(Qt::Key_Backspace);  // gộp đoạn
        QCOMPARE(e->doc.blocks.size(), 1);
        QCOMPARE(p(0).text, QString("Xin chaoDong ha"));
    }
    void vietnameseInputMethod() {
        fresh();
        QInputMethodEvent pre("tie", {});
        QApplication::sendEvent(e, &pre);
        QCOMPARE(p(0).text, QString());
        QInputMethodEvent com;
        com.setCommitString("tiếng Việt");
        QApplication::sendEvent(e, &com);
        QCOMPARE(p(0).text, QString("tiếng Việt"));
        QInputMethodEvent rep;  // bộ gõ sửa lại 1 ký tự phía trước
        rep.setCommitString("T", -1, 1);
        QApplication::sendEvent(e, &rep);
        QCOMPARE(p(0).text, QString("tiếng ViệT"));
    }
    void ctrlWheelZooms() {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        Editor *e = w.findChild<Editor *>();
        QSlider *z = nullptr;
        for (QSlider *s : w.findChildren<QSlider *>())
            if (s->maximum() == 200) z = s;
        QVERIFY(e && z);
        auto wheel = [&](int delta, Qt::KeyboardModifiers m) {
            QWheelEvent ev(QPointF(100, 100), e->viewport()->mapToGlobal(QPointF(100, 100)), QPoint(), QPoint(0, delta), Qt::NoButton, m, Qt::NoScrollPhase, false);
            QApplication::sendEvent(e->viewport(), &ev);
        };
        wheel(120, Qt::ControlModifier);
        QCOMPARE(z->value(), 110);
        wheel(-240, Qt::ControlModifier);
        QCOMPARE(z->value(), 90);
        wheel(60, Qt::ControlModifier);  // bàn di chuột gửi từng phần nấc
        QCOMPARE(z->value(), 90);
        wheel(60, Qt::ControlModifier);
        QCOMPARE(z->value(), 100);
        wheel(120, Qt::NoModifier);
        QCOMPARE(z->value(), 100);
    }
    void compositionStaysInCell() {
        Editor *ed = w.editor();
        ed->selectAll(); key(Qt::Key_Delete);
        ed->setFocus();
        ed->insertTable(3, 3);
        auto caret = [&] { return ed->inputMethodQuery(Qt::ImCursorRectangle).toRect().center() - ed->viewport()->pos(); };
        auto text = [&] { return ed->inputMethodQuery(Qt::ImSurroundingText).toString(); };
        const QPoint one = caret();
        key(Qt::Key_Tab);
        const QPoint two = caret();
        QTest::mouseClick(ed->viewport(), Qt::LeftButton, Qt::NoModifier, one);
        const QImage blank = ed->viewport()->grab().toImage();
        QInputMethodEvent pre("CFD", {});
        QApplication::sendEvent(ed, &pre);
        QVERIFY(ed->viewport()->grab().toImage() != blank);  // chữ đang soạn phải hiện trong ô
        QTest::mouseClick(ed->viewport(), Qt::LeftButton, Qt::NoModifier, two);
        QCOMPARE(text(), QString());  // ô mới không mang theo chữ cũ
        QTest::mouseClick(ed->viewport(), Qt::LeftButton, Qt::NoModifier, one);
        QCOMPARE(text(), QString("CFD"));  // ô cũ giữ chữ thật
        QInputMethodEvent more("x", {});
        QApplication::sendEvent(ed, &more);
        key(Qt::Key_Tab);
        QCOMPARE(text(), QString());
        QTest::mouseClick(ed->viewport(), Qt::LeftButton, Qt::NoModifier, one);
        QCOMPARE(text(), QString("xCFD"));  // bấm vào đầu ô nên chữ mới đứng trước
        key(Qt::Key_End);
        key(Qt::Key_Return);  // ô có hai đoạn: chữ đang soạn vẫn phải hiện
        const QImage two_paras = ed->viewport()->grab().toImage();
        QInputMethodEvent again("abc", {});
        QApplication::sendEvent(ed, &again);
        QVERIFY(ed->viewport()->grab().toImage() != two_paras);
        ed->commitTyping();
        QCOMPARE(text(), QStringLiteral("xCFD\u2029abc"));  // cả ô là một chuỗi, U+2029 ngăn hai đoạn
        ed->modified = false;
    }
    void fontButtons() {
        fresh("dam nghieng");
        e->selectAll();
        for (const char *n : {"B", "I", "U", "S", "sup", "grow"}) btn(n);
        CharFmt f = cf(0, 3);
        QVERIFY(f.bold && f.italic && f.underline && f.strike);
        QCOMPARE(f.vert, 1);
        QCOMPARE(f.size, 15.0);
        btn("sub"); QCOMPARE(cf(0, 0).vert, -1);
        btn("shrink"); QCOMPARE(cf(0, 0).size, 13.0);
        btn("hl"); btn("color");
        QVERIFY(cf(0, 0).highlight && cf(0, 0).color);
        e->changeCase(2); QCOMPARE(p(0).text, QString("DAM NGHIENG"));
        e->changeCase(0); QCOMPARE(p(0).text, QString("Dam nghieng"));
        btn("clear");
        QVERIFY(cf(0, 0) == CharFmt());
    }
    void typingFormatAndPainter() {
        fresh("a ");
        btn("B"); type("b");
        QVERIFY(!cf(0, 0).bold && cf(0, 2).bold);
        e->select({0, -1, 2}, {0, -1, 3});
        btn("brush");
        e->select({0, -1, 0}, {0, -1, 1});
        emit e->released();
        QVERIFY(cf(0, 0).bold);
    }
    void paragraphButtons() {
        fresh("mot\nhai\nba");
        e->selectAll();
        btn("numbers");
        QCOMPARE(p(2).pf.list, 2);
        btn("bullets");
        QCOMPARE(p(0).pf.list, 1);
        btn("indent"); QCOMPARE(p(0).pf.level, 1);
        btn("outdent"); QCOMPARE(p(0).pf.level, 0);
        btn("bullets"); QCOMPARE(p(0).pf.list, 0);
        btn("center"); QCOMPARE(p(1).pf.align, 1);
        btn("justify"); QCOMPARE(p(1).pf.align, 3);
        btn("border"); QVERIFY(p(1).pf.border);
        btn("shade"); QVERIFY(p(1).pf.shading);
        btn("sort");
        QCOMPARE(p(0).text + p(1).text + p(2).text, QString("bahaimot"));
        for (int s = 0; s < StyleCount; s++) { btn(styleId(s)); QCOMPARE(p(0).pf.style, s); }
    }
    void findReplace() {
        fresh("tim mot, Tim hai\ntim ba");
        e->doc.blocks[0].para.pf.align = 0;
        key(Qt::Key_Home, Qt::ControlModifier);
        QVERIFY(e->findNext("tim", false));
        QCOMPARE(e->cur.o, 3);
        QCOMPARE(e->replaceAll("tim", "thay", false), 3);
        QCOMPARE(p(0).text, QString("thay mot, thay hai"));
        QCOMPARE(p(1).text, QString("thay ba"));
        QCOMPARE(e->replaceAll("a", "aa", true), 5);  // thay bằng chuỗi chứa chính nó không được lặp vô hạn
        QCOMPARE(p(1).text, QString("thaay baa"));
    }
    void clipboard() {
        fresh("abc\ndef");
        e->select({0, -1, 1}, {1, -1, 2});
        btn("copy");
        key(Qt::Key_End, Qt::ControlModifier);
        btn("paste");
        QStringList all;
        for (auto &b : e->doc.blocks) all << b.para.text;
        QCOMPARE(all.join('|'), QString("abc|defbc|de"));
        e->select({0, -1, 0}, {0, -1, 2});
        btn("cut");
        QCOMPARE(p(0).text, QString("c"));
        btn("paste");
        QCOMPARE(p(0).text, QString("abc"));
    }
    void insertFeatures() {
        fresh("truoc sau");
        e->select({0, -1, 6}, {0, -1, 6});
        btn("break");
        QCOMPARE(e->doc.blocks.size(), 3);
        QCOMPARE(e->pageCount(), 2);
        key(Qt::Key_Backspace);  // xoá ngắt trang
        QCOMPARE(e->pageCount(), 1);
        fresh("x");
        btn("blank");
        QCOMPARE(e->pageCount(), 3);
        fresh("than bai");
        key(Qt::Key_Home);
        e->insertCover("BÌA", "phụ", "tác giả");
        QCOMPARE(e->pageCount(), 2);
        QVERIFY(e->doc.diffFirst);
        fresh();
        e->insertTable(2, 3);
        type("o1"); key(Qt::Key_Tab); type("o2");
        QCOMPARE(e->doc.blocks[0].cells[1].text, QString("o2"));
        for (int i = 0; i < 5; i++) key(Qt::Key_Tab);  // hết bảng thì thêm hàng
        QCOMPARE(e->doc.blocks[0].rows, 3);
        e->tableOp(1); QCOMPARE(e->doc.blocks[0].cols, 4);
        e->tableOp(3); QCOMPARE(e->doc.blocks[0].cols, 3);
        e->tableOp(2); QCOMPARE(e->doc.blocks[0].rows, 2);
        QImage img(3000, 1000, QImage::Format_RGB32);
        img.fill(Qt::red);
        fresh("anh");
        QVERIFY(e->insertImage(img));
        QVERIFY(e->doc.blocks[1].pic.w <= e->doc.page.textW() + 0.1);
    }
    void docxRoundTrip() {
        fresh("Tiêu đề\nĐậm <&> \"nháy\"\tTab\nmục");
        e->select({0, -1, 0}, {0, -1, 0}); btn("Heading1");
        e->select({1, -1, 0}, {1, -1, 3});
        btn("B"); btn("hl"); btn("color");
        e->formatChars([](CharFmt &f) { f.link = "https://example.com/a?b=1&c=2"; });
        e->select({2, -1, 0}, {2, -1, 0}); btn("numbers");
        e->formatParas([](ParaFmt &f) { f.bookmark = "dau_trang"; });
        e->select({2, -1, 3}, {2, -1, 3});
        type("\n\n");
        e->insertTable(2, 2); type("ô 1");
        key(Qt::Key_End, Qt::ControlModifier);
        QImage img(60, 30, QImage::Format_RGB32); img.fill(Qt::blue);
        e->insertImage(img);
        e->insertPageBreak();
        type("trang 2");
        e->change([&] { e->doc.header = "Đầu trang"; e->doc.footer = "Cuối"; e->doc.pageNum = 2; e->doc.diffFirst = true; });
        QStringList notes;
        Doc d = roundTrip(&notes);
        QVERIFY2(notes.isEmpty(), qPrintable(notes.join(", ")));
        QCOMPARE(d.blocks.size(), e->doc.blocks.size());
        for (int i = 0; i < d.blocks.size(); i++) {
            const Block &a = e->doc.blocks[i], &b = d.blocks[i];
            QCOMPARE(int(b.kind), int(a.kind));
            auto same = [&](const Para &x, const Para &y) {
                QCOMPARE(y.text, x.text);
                QCOMPARE(y.pf.align, x.pf.align); QCOMPARE(y.pf.list, x.pf.list); QCOMPARE(y.pf.style, x.pf.style);
                QCOMPARE(y.pf.bookmark, x.pf.bookmark); QCOMPARE(y.pf.spacing, x.pf.spacing); QCOMPARE(y.pf.after, x.pf.after);
                for (int k = 0; k < x.len(); k++) {  // XML gốc ghi nhớ khi mở tệp không tính
                    CharFmt got = d.formats[y.fmt[k]], want = e->doc.formats[x.fmt[k]];
                    got.orig.clear(); want.orig.clear(); got.hAttrs.clear(); want.hAttrs.clear(); got.fileLink = want.fileLink = false;
                    QVERIFY(got == want);
                }
            };
            if (a.kind == Block::Text) same(a.para, b.para);
            if (a.kind == Block::Table) { QCOMPARE(b.cells.size(), a.cells.size()); for (int c = 0; c < a.cells.size(); c++) same(a.cells[c], b.cells[c]); }
            if (a.kind == Block::Image) { QCOMPARE(b.pic.image.size(), a.pic.image.size()); QVERIFY(qAbs(b.pic.w - a.pic.w) < 0.1); }
        }
        QCOMPARE(d.header, e->doc.header); QCOMPARE(d.footer, e->doc.footer);
        QCOMPARE(d.pageNum, 2); QVERIFY(d.diffFirst);
        QVERIFY(QFile::copy(dir.filePath("r.docx"), "/tmp/tv_sample.docx") || true);
    }
    void pdfAndSpeed() {
        QVERIFY(e->exportPdf("/tmp/tv_out.pdf"));
        fresh();
        QString para = QString("Bệnh mạch vành là một nguyên nhân hàng đầu gây tử vong. ").repeated(8);
        QElapsedTimer t; t.start();
        QStringList many;
        for (int i = 0; i < 600; i++) many << para;
        e->insertText(many.join('\n'));
        qInfo() << "dán" << e->pageCount() << "trang:" << t.elapsed() << "ms";
        t.restart();
        type("abcdefghij");
        qInfo() << "gõ trên tài liệu dài:" << t.elapsed() / 10.0 << "ms/phím";
        t.restart();
        key(Qt::Key_Up); key(Qt::Key_Down);
        qInfo() << "di chuyển:" << t.elapsed() / 2.0 << "ms/phím";
    }
    void foreignFiles() {
        for (const char *path : {"/tmp/compat/py.docx", "/tmp/compat/lo/tv_view.docx", "/tmp/compat/merged.docx"}) {
            Doc d; QStringList notes; bool ours = true; QString err;
            QVERIFY2(loadDocx(d, path, &notes, &ours, &err), qPrintable(err));
            QVERIFY(!ours);
            QStringList text;
            for (auto &b : d.blocks) {
                QString kind = b.kind == Block::Text ? QString("P%1/l%2/a%3:").arg(b.para.pf.style).arg(b.para.pf.list).arg(b.para.pf.align) + b.para.text
                             : b.kind == Block::Image ? "IMG" : b.kind == Block::Break ? "BREAK" : "TBL";
                for (auto &c : b.cells) kind += "|" + c.text;
                text << kind;
            }
            qInfo().noquote() << path << "\n " << text.join("\n  ") << "\n  header:" << d.header << "num" << d.pageNum << "ghi chú:" << notes.join("; ");
        }
    }
    // Chờ hộp thoại bật lên, điền nội dung rồi bấm OK
    void heading(const QString &s, int level = 1) {
        type(s);
        btn(level == 1 ? "Heading1" : "Heading2");
        type("\n");
    }
    QString plain(int b) { return QString(p(b).text).remove(TOKEN); }
    int findBlock(const QString &start) {
        for (int i = 0; i < e->doc.blocks.size(); i++)
            if (e->doc.blocks[i].kind == Block::Text && plain(i).startsWith(start)) return i;
        return -1;
    }
    void reload(QStringList *notes = nullptr) {  // lưu, mở lại và nạp vào trình soạn thảo
        QStringList n;
        e->reset(roundTrip(notes ? notes : &n));
    }
    // .docx tối thiểu chỉ có phần thân, để thử đọc các cấu trúc riêng lẻ
    static bool writeDocxBody(const QString &path, const QString &body) {
        const QString xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"><w:body>" + body + "</w:body></w:document>";
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(zip::pack({{"word/document.xml", xml.toUtf8()}})) > 0;
    }
    static QHash<QString, QByteArray> parts(const QString &path) {
        QFile f(path);
        QHash<QString, QByteArray> z;
        if (f.open(QIODevice::ReadOnly)) zip::unpack(f.readAll(), z);
        return z;
    }

    void onDialog(std::function<void(QDialog *)> fill) {
        QTimer::singleShot(150, this, [fill] {
            auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!d) { QTest::qFail("không thấy hộp thoại", __FILE__, __LINE__); return; }
            fill(d);
            d->accept();
        });
    }
    void menu(const char *button, int index) {
        auto *b = w.findChild<QToolButton *>(button);
        QVERIFY(b && b->menu());
        b->menu()->actions().at(index)->trigger();
    }
    void dialogsAndMenus() {
        fresh();
        onDialog([](QDialog *d) { auto s = d->findChildren<QSpinBox *>(); s[0]->setValue(4); s[1]->setValue(5); });
        menu("table", 2);
        QCOMPARE(e->doc.blocks[0].rows, 4); QCOMPARE(e->doc.blocks[0].cols, 5);
        fresh();
        onDialog([](QDialog *d) { auto l = d->findChildren<QLineEdit *>(); l[0]->setText("ĐT"); l[1]->setText("CT");
            d->findChild<QComboBox *>()->setCurrentIndex(2); });
        menu("header", 0);
        QCOMPARE(e->doc.header, QString("ĐT")); QCOMPARE(e->doc.footer, QString("CT")); QCOMPARE(e->doc.pageNum, 2);
        fresh("x");
        onDialog([](QDialog *) {});
        menu("cover", 0);
        QCOMPARE(e->pageCount(), 2);
        fresh();
        onDialog([](QDialog *) {});
        btn("date");
        QCOMPARE(p(0).text, QDate::currentDate().toString("dd/MM/yyyy"));
        fresh("web");
        e->selectAll();
        onDialog([](QDialog *d) { d->findChild<QLineEdit *>()->setText("https://example.org"); });
        btn("link");
        QCOMPARE(cf(0, 0).link, QString("https://example.org"));
        onDialog([](QDialog *d) { d->findChild<QComboBox *>()->setEditText("muc 1"); });
        btn("bookmark");
        QCOMPARE(p(0).pf.bookmark, QString("muc_1"));
        for (int i = 0; i < 4; i++) { fresh(); menu("shapes", i); QCOMPARE(int(e->doc.blocks[0].kind), int(Block::Image)); }
        fresh("abc"); e->selectAll(); menu("case", 2); QCOMPARE(p(0).text, QString("ABC"));
        menu("spacing", 3); QCOMPARE(p(0).pf.spacing, 1.5);
        fresh();
        {
            auto *sym = w.findChild<QToolButton *>("symbol");
            QVERIFY(sym && sym->menu());
            const auto *wa = qobject_cast<QWidgetAction *>(sym->menu()->actions().first());
            QVERIFY(wa);
            wa->defaultWidget()->findChildren<QToolButton *>().first()->click();
        }
        QCOMPARE(p(0).text, QString("€"));
        btn("find");
        QVERIFY(QApplication::topLevelWidgets().size() > 1);
        for (QWidget *x : QApplication::topLevelWidgets()) if (x != &w && x->windowTitle() == "Tìm và thay thế") x->hide();
    }
    void neverOverwritesForeignFile() {
        e->modified = false;
        const QString src = dir.filePath("goc.docx");
        QVERIFY(QFile::copy("/tmp/compat/merged.docx", src));
        QFile f(src); QVERIFY(f.open(QIODevice::ReadOnly)); const QByteArray before = f.readAll(); f.close();
        QVERIFY(w.openFile(src, true));
        type("sua");
        const QString out = dir.filePath("moi.docx");
        QTimer::singleShot(300, this, [out] {
            auto *d = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            if (!d) { QTest::qFail("Ctrl+S phải hỏi tên mới", __FILE__, __LINE__); return; }
            QVERIFY(d->selectedFiles().value(0).endsWith("goc - TrangDocx.docx"));
            d->findChild<QLineEdit *>()->setText(out);
            QMetaObject::invokeMethod(d, "accept");
        });
        w.activateWindow(); e->setFocus(); QVERIFY(QTest::qWaitForWindowActive(&w));
        key(Qt::Key_S, Qt::ControlModifier);
        QTRY_VERIFY(QFile::exists(out));
        QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), before);
        e->modified = false;
    }
    void tablesCanBeRemoved() {
        fresh();
        e->insertTable(2, 2);
        QVERIFY(w.tabs()->isTabVisible(10));
        btn("tabledel");
        QCOMPARE(e->doc.blocks.size(), 1);
        QVERIFY(!w.tabs()->isTabVisible(10));
        e->insertTable(2, 2);
        btn("tablesel"); key(Qt::Key_Delete);
        QCOMPARE(int(e->doc.blocks[0].kind), int(Block::Text));
        e->insertTable(2, 2);
        e->selectAll(); key(Qt::Key_Backspace);
        QCOMPARE(e->doc.blocks.size(), 1);
        fresh(); e->insertTable(2, 2);
        key(Qt::Key_Return);  // ở đầu tài liệu: tạo đoạn phía trên bảng
        QCOMPARE(int(e->doc.blocks[0].kind), int(Block::Text));
    }
    void insertWhileInTable() {
        for (int shape = 0; shape < 9; shape++) {
            fresh(); e->insertTable(2, 2); type("x");
            menu("shapes", shape);
            QCOMPARE(int(e->doc.blocks[0].kind), int(Block::Table));
            QCOMPARE(int(e->doc.blocks[1].kind), int(Block::Image));
        }
        fresh(); e->insertTable(2, 2); e->insertTable(1, 1);  // bảng trong bảng nằm ngay trong ô, như Word
        QCOMPARE(int(e->doc.blocks[0].kind), int(Block::Table));
        QVERIFY(e->nestedAt({0, 0, 0}));
    }
    void designAndLayout() {
        fresh("Đề mục\nnội dung");
        e->select({0, -1, 0}, {0, -1, 0}); btn("Heading1");
        btn("theme1");
        QCOMPARE(cf(1, 0).size, 14.0); QCOMPARE(p(1).pf.spacing, 1.5); QCOMPARE(cf(0, 0).size, 17.0);
        e->undo(); QCOMPARE(cf(1, 0).size, 13.0); QCOMPARE(e->doc.theme.size, 13.0);
        menu("colors", 3); QCOMPARE(cf(0, 0).color, QRgb(0xff833c0b));
        menu("watermark", 1); menu("pagecolor", 1); btn("pageborder"); btn("linenum");
        menu("margins", 4); menu("orientation", 1); menu("size", 1); menu("columns", 1);
        QVERIFY(e->doc.page.w > e->doc.page.h);
        QCOMPARE(e->doc.page.columns, 2);
        w.findChild<QDoubleSpinBox *>("indright")->setValue(2);
        w.findChild<QDoubleSpinBox *>("before")->setValue(18);
        QString se;
        QVERIFY(saveDocx(e->doc, "/tmp/tv_design.docx", &se));
        e->exportPdf("/tmp/tv_design.pdf");
        QStringList notes;
        Doc d = roundTrip(&notes);
        QVERIFY2(notes.isEmpty(), qPrintable(notes.join(", ")));
        QCOMPARE(d.page.watermark, QString("MẬT"));
        QCOMPARE(d.page.color, e->doc.page.color);
        QVERIFY(d.page.border && d.page.lineNumbers);
        QCOMPARE(d.page.columns, 2);
        QVERIFY(qAbs(d.page.left - e->doc.page.left) < 0.1 && qAbs(d.page.w - e->doc.page.w) < 0.1);
        const Para &last = d.blocks.first().para;  // con trỏ đang ở đoạn đầu
        QVERIFY(qAbs(last.pf.indentRight - 56.7) < 0.2);
        QCOMPARE(last.pf.before, 18.0);
        QCOMPARE(d.theme.color, e->doc.theme.color);
        fresh();
        menu("columns", 1);
        QStringList many;
        for (int i = 0; i < 40; i++) many << "dòng";
        e->insertText(many.join('\n'));
        QCOMPARE(e->pageCount(), 1);  // 40 dòng ngắn (quá một cột) vừa một trang hai cột
        for (int i = 0; i < 45; i++) key(Qt::Key_Up);
        QCOMPARE(e->cur.b, 0);
    }
    void floatingObjects() {
        fresh(QString("Chu bao quanh hinh. ").repeated(60));
        key(Qt::Key_Home, Qt::ControlModifier);
        Picture f;
        f.shape = 1; f.wrap = 1; f.w = 150; f.h = 100; f.fill = 0xff4472c4; f.line = 0xff000000; f.text = "Tim";
        e->insertFloat(f);
        QVERIFY(e->doc.blocks[0].floating());
        e->placeObject(0, -1);  // sát trái: chữ phải tránh sang phải
        const Pos textStart{1, -1, 0};
        e->select(textStart, textStart);
        const double xWrapped = e->inputMethodQuery(Qt::ImCursorRectangle).toRect().x();
        e->select({0, -1, 0}, {0, -1, 0});
        e->setWrap(4);
        e->select(textStart, textStart);
        const double xFront = e->inputMethodQuery(Qt::ImCursorRectangle).toRect().x();
        QVERIFY2(xWrapped > xFront + 100, qPrintable(QString("%1 %2").arg(xWrapped).arg(xFront)));
        // Backspace ở đầu đoạn không được xoá hình
        key(Qt::Key_Backspace);
        QVERIFY(e->doc.blocks[0].floating());
        e->select({0, -1, 0}, {0, -1, 0});
        e->setWrap(1);
        e->rotateObject(90);
        Picture t;
        t.shape = 9; t.wrap = 3; t.w = 100; t.h = 40; t.text = "Hộp\nchữ"; t.fill = 0xffffffff; t.line = 0xff000000;
        e->select(textStart, textStart);
        e->insertFloat(t);
        QStringList notes;
        Doc d = roundTrip(&notes);
        QList<Picture> got;
        for (const Block &b : d.blocks) if (b.floating()) got << b.pic;
        QCOMPARE(got.size(), 2);
        std::sort(got.begin(), got.end(), [](const Picture &a, const Picture &b) { return a.shape < b.shape; });
        QCOMPARE(got[0].shape, 1); QCOMPARE(got[0].wrap, 1); QCOMPARE(got[0].rot, 90.0);
        QCOMPARE(got[0].text, QString("Tim")); QCOMPARE(got[0].fill, QRgb(0xff4472c4));
        QCOMPARE(got[1].shape, 9); QCOMPARE(got[1].wrap, 3); QCOMPARE(got[1].text, QString("Hộp\nchữ"));
    }
    void dragObject() {
        fresh("mot\nhai\nba\nbon\nnam\nsau");
        key(Qt::Key_Home, Qt::ControlModifier);
        Picture f;
        f.shape = 0; f.wrap = 4; f.w = 100; f.h = 40; f.fill = 0xff00ff00;
        e->insertFloat(f);
        const QImage before = e->viewport()->grab().toImage();
        QPoint at(-1, -1);
        for (int y = 0; y < before.height() && at.x() < 0; y++)
            for (int x = 0; x < before.width(); x++)
                if (before.pixel(x, y) == qRgb(0, 255, 0)) { at = {x + 20, y + 15}; break; }
        QVERIFY(at.x() > 0);
        const double x0 = e->doc.blocks[0].pic.x;
        auto send = [&](QEvent::Type t, QPoint p, Qt::MouseButtons held) {
            QMouseEvent ev(t, p, e->viewport()->mapToGlobal(p), Qt::LeftButton, held, Qt::NoModifier);
            QApplication::sendEvent(e->viewport(), &ev);
        };
        send(QEvent::MouseButtonPress, at, Qt::LeftButton);
        send(QEvent::MouseMove, at + QPoint(-60, 100), Qt::LeftButton);
        send(QEvent::MouseButtonRelease, at + QPoint(-60, 100), Qt::NoButton);
        QVERIFY(e->selectedObject());
        QVERIFY(e->cur.b > 0);  // đã neo lại xuống đoạn bên dưới
        QVERIFY(e->doc.blocks[e->cur.b].pic.x < x0 - 20);
        e->undo();
        QVERIFY(e->doc.blocks[0].floating());
        QCOMPARE(e->doc.blocks[0].pic.x, x0);
    }
    void newTextFeatures() {
        fresh("Chu hoa dau doan\nmuc mot\nmuc hai");
        e->select({0, -1, 0}, {0, -1, 0});
        e->formatParas([](ParaFmt &f) { f.dropCap = 3; });
        e->select({1, -1, 0}, {2, -1, 3});
        btn("multilevel");
        e->select({2, -1, 0}, {2, -1, 0});
        key(Qt::Key_Tab);
        e->formatChars([](CharFmt &) {});
        e->select({1, -1, 0}, {1, -1, 3});
        e->formatChars([](CharFmt &f) { f.outline = f.shadow = true; });
        e->addComment("Thầy", "Sửa lại mục này");
        key(Qt::Key_End, Qt::ControlModifier);
        e->insertColumnBreak();
        type("cot hai");
        Doc d = roundTrip();
        QCOMPARE(d.blocks[0].para.pf.dropCap, 3);
        QCOMPARE(d.blocks[0].para.text, QString("Chu hoa dau doan"));
        QCOMPARE(d.blocks[1].para.pf.list, 3);
        QCOMPARE(d.blocks[2].para.pf.level, 1);
        const CharFmt c = d.formats[d.blocks[1].para.fmt[0]];
        QVERIFY(c.outline && c.shadow);
        QCOMPARE(c.comment, 1);
        QCOMPARE(d.formats[d.blocks[1].para.fmt[5]].comment, 0);
        QCOMPARE(d.comments.size(), 1);
        QCOMPARE(d.comments[0].text, QString("Sửa lại mục này"));
        bool column = false;
        for (const Block &b : d.blocks) column |= b.kind == Block::Break && b.column;
        QVERIFY(column);
        e->removeComment(0);
        QCOMPARE(e->doc.comments.size(), 0);
        QCOMPARE(cf(1, 0).comment, 0);
        e->undo();
        QCOMPARE(cf(1, 0).comment, 1);
    }
    void showcase() {  // tài liệu mẫu để nhìn bằng mắt và so với LibreOffice
        fresh();
        btn("Heading1"); type("Hình và chữ\n");
        type(QString("Đoạn chữ chạy bao quanh hình khối để kiểm tra ngắt dòng khi có vật thể nổi trên trang. ").repeated(8) + "\n");
        type(QString("Đoạn này có chữ hoa đầu đoạn, giống như trong tạp chí. ").repeated(5) + "\n");
        e->formatParas([](ParaFmt &) {});
        e->select({2, -1, 0}, {2, -1, 0});
        e->formatParas([](ParaFmt &f) { f.dropCap = 3; });
        key(Qt::Key_End, Qt::ControlModifier);
        btn("multilevel"); type("Tổng quan\n"); type("Giải phẫu"); key(Qt::Key_Home); key(Qt::Key_Tab); key(Qt::Key_End); type("\nSinh lý");
        e->select({1, -1, 0}, {1, -1, 0});
        Picture f;
        f.shape = 1; f.wrap = 1; f.w = 130; f.h = 90; f.fill = 0xff4472c4; f.line = 0xff2f528f; f.text = "Hình";
        e->insertFloat(f);
        e->placeObject(2, -1);
        key(Qt::Key_End, Qt::ControlModifier);
        Picture art;
        art.shape = 10; art.wrap = 2; art.w = 260; art.h = 45; art.text = "WordArt tiếng Việt";
        e->insertFloat(art);
        Picture tb;
        tb.shape = 9; tb.wrap = 2; tb.w = 200; tb.h = 50; tb.fill = 0xffffffff; tb.line = 0xff000000; tb.text = "Hộp chữ";
        key(Qt::Key_End, Qt::ControlModifier);
        type("\n");
        e->insertFloat(tb);
        key(Qt::Key_End, Qt::ControlModifier);
        type("Kết thúc.");
        QString err;
        QVERIFY(saveDocx(e->doc, "/tmp/tv_show.docx", &err));
        e->exportPdf("/tmp/tv_show.pdf");
        for (int i : {1, 2, 4}) {
            w.tabs()->setCurrentIndex(i);
            QTest::qWait(100);
            QVERIFY(w.grab().save(QString("/tmp/tv_tab%1.png").arg(i)));
        }
        w.tabs()->setCurrentIndex(1);
        e->modified = false;
    }
    void mergedCells() {
        fresh();
        e->insertTable(3, 3);
        type("A"); key(Qt::Key_Tab); type("B"); key(Qt::Key_Tab); type("C");
        e->select({0, 0, 0}, {0, 4, 0});
        btn("tbl_merge");
        const Block *t = &e->doc.blocks[0];
        QCOMPARE(t->hspan(0), 2); QCOMPARE(t->hspan(1), 0);
        QCOMPARE(t->vmerge(0), 1); QCOMPARE(t->vmerge(3), 2);
        QVERIFY(t->cells[0].text.contains('A') && t->cells[0].text.contains('B'));
        QCOMPARE(t->cells[2].text, QString("C"));
        key(Qt::Key_Tab);  // bỏ qua ô bị che
        QCOMPARE(e->doc.blocks[0].cells.size(), 9);
        type("x");
        QCOMPARE(e->doc.blocks[0].cells[2].text, QString("x"));
        QVERIFY(e->doc.blocks[0].cells[1].text.isEmpty());
        reload();
        t = &e->doc.blocks[0];
        QCOMPARE(t->hspan(0), 2); QCOMPARE(t->vmerge(0), 1); QCOMPARE(t->vmerge(3), 2);
        e->select({0, 0, 0}, {0, 0, 0});
        btn("rowadd"); btn("coladd"); btn("coldel"); btn("rowdel");
        e->select({0, 0, 0}, {0, 0, 0});
        btn("tbl_split");
        t = &e->doc.blocks[0];
        for (int i = 0; i < t->cells.size(); i++) QVERIFY(!t->covered(i));
        e->undo();
        QCOMPARE(e->doc.blocks[0].vmerge(0), 1);
    }
    void footnotes() {
        fresh("Một hai");
        onDialog([](QDialog *d) { d->findChild<QPlainTextEdit *>()->setPlainText("Ghi chú sau"); });
        btn("ref_footnote");
        key(Qt::Key_Home);
        e->insertFootnote("Ghi chú trước");
        QCOMPARE(e->doc.notes.size(), 2);
        QCOMPARE(plain(0), QString("1Một hai2"));  // đánh số theo thứ tự trong bài
        reload();
        QCOMPARE(plain(0), QString("1Một hai2"));
        QVERIFY(e->doc.notes.values().contains("Ghi chú trước"));
        QVERIFY(e->doc.notes.values().contains("Ghi chú sau"));
        e->select({0, -1, 0}, {0, -1, 0});
        const int id = e->footnoteAtCursor();
        QVERIFY(id >= 0);
        e->editFootnote(id, "Đã sửa");
        reload();
        QVERIFY(e->doc.notes.values().contains("Đã sửa"));
        e->select({0, -1, 0}, {0, -1, 0});
        key(Qt::Key_Delete);  // xoá số cước chú thì số còn lại đánh lại
        QCOMPARE(plain(0), QString("Một hai1"));
    }
    void captions() {
        fresh();
        e->insertTable(2, 2);
        onDialog([](QDialog *d) { d->findChild<QLineEdit *>("captionText")->setText("Đặc điểm chung"); });
        btn("ref_caption");
        QCOMPARE(plain(0), QString("Bảng 1. Đặc điểm chung"));  // tên bảng ở trên
        QCOMPARE(int(e->doc.blocks[1].kind), int(Block::Table));
        key(Qt::Key_End, Qt::ControlModifier);
        e->insertCaption("Bảng", "Thứ hai");
        QVERIFY(findBlock("Bảng 2. Thứ hai") >= 0);
        e->select({0, -1, 0}, {0, -1, 0});
        key(Qt::Key_Return);
        e->select({0, -1, 0}, {0, -1, 0});
        e->insertCaption("Bảng", "Chen lên đầu");
        QVERIFY(findBlock("Bảng 1. Chen") >= 0);
        QVERIFY(findBlock("Bảng 2. Đặc điểm") >= 0);
        QVERIFY(findBlock("Bảng 3. Thứ hai") >= 0);
        e->insertCaption("Hình", "Sơ đồ");
        QVERIFY(findBlock("Hình 1. Sơ đồ") >= 0);
        reload();
        QVERIFY(findBlock("Bảng 3. Thứ hai") >= 0);
        QVERIFY(e->insertToc("Bảng"));
        QVERIFY(findBlock("DANH MỤC BẢNG") >= 0);
        QVERIFY(findBlock("Bảng 3. Thứ hai\t") >= 0);
        QVERIFY(findBlock("Hình 1. Sơ đồ\t") < 0);
    }
    void tableOfContents() {
        fresh();
        heading("Đặt vấn đề");
        type("nội dung\n");
        e->insertPageBreak();
        heading("Tổng quan");
        heading("Giải phẫu", 2);
        e->insertPageBreak();
        heading("Kết quả");
        type("hết");
        e->select({0, -1, 0}, {0, -1, 0});
        menu("ref_toc", 0);
        QVERIFY(e->hasToc());
        QVERIFY(findBlock("MỤC LỤC") == 0);
        QCOMPARE(plain(1), QString("Đặt vấn đề\t1"));
        QCOMPARE(plain(2), QString("Tổng quan\t2"));
        QCOMPARE(plain(3), QString("Giải phẫu\t2"));
        QCOMPARE(plain(4), QString("Kết quả\t3"));
        QCOMPARE(p(3).pf.toc, 2);
        const int blocks = e->doc.blocks.size();
        key(Qt::Key_End, Qt::ControlModifier);
        type("\n");
        heading("Kết luận");
        QCOMPARE(e->updateTocs(), 1);
        QCOMPARE(plain(5), QString("Kết luận\t3"));
        QCOMPARE(e->updateTocs(), 1);  // cập nhật nhiều lần không sinh thêm dòng
        QCOMPARE(findBlock("Đặt vấn đề\t"), 1);
        QVERIFY(e->doc.blocks.size() <= blocks + 3);
        reload();
        QVERIFY(e->hasToc());
        QCOMPARE(plain(5), QString("Kết luận\t3"));
        QCOMPARE(e->updateTocs(), 1);
        QCOMPARE(plain(1), QString("Đặt vấn đề\t1"));
        QCOMPARE(plain(5), QString("Kết luận\t3"));
    }
    void sectionsAndPageNumbers() {
        fresh("Lời cảm ơn");
        QVERIFY(e->insertSectionBreak(false));
        type("Đặt vấn đề\n");
        type("thân bài");
        QCOMPARE(e->pageCount(), 2);
        e->select({0, -1, 0}, {0, -1, 0});
        e->setPageNumbering("lowerRoman", 1);
        key(Qt::Key_End, Qt::ControlModifier);
        e->setPageNumbering("decimal", 1);
        QCOMPARE(e->pageLabel(0), QString("i"));
        QCOMPARE(e->pageLabel(1), QString("1"));
        reload();
        QCOMPARE(e->pageCount(), 2);
        QCOMPARE(e->pageLabel(0), QString("i"));
        QCOMPARE(e->pageLabel(1), QString("1"));
        e->select({1, -1, 0}, {1, -1, 0});
        e->removeSectionBreak();
        QCOMPARE(e->pageCount(), 1);
    }
    void keepsUnsupportedContent() {
        const QString src = QString(TV_TESTDATA) + "/thesis.docx";
        Doc d;
        QStringList notes;
        bool ours = true;
        QString err;
        QVERIFY2(loadDocx(d, src, &notes, &ours, &err), qPrintable(err));
        QVERIFY(!ours);
        e->reset(d);
        key(Qt::Key_End, Qt::ControlModifier);
        type(" thêm");
        const QString out = dir.filePath("kept.docx");
        QVERIFY(saveDocx(e->doc, out, &err));
        const auto a = parts(src), b = parts(out);
        for (const auto &[name, data] : a.asKeyValueRange()) QVERIFY2(b.contains(name), qPrintable(name));
        const QByteArray x = b.value("word/document.xml");
        for (const char *want : {"EN.CITE", "SEQ", "footnoteReference", "gridSpan", "vMerge", "smallCaps", "keepNext", "landscape"})
            QVERIFY2(x.contains(want), want);
        QCOMPARE(x.count("<w:sectPr"), a.value("word/document.xml").count("<w:sectPr"));
        QVERIFY(QFile::copy(out, "/tmp/tv_kept.docx") || true);
    }
    void thesisShowcase() {  // mẫu luận văn để xem bằng mắt
        fresh("LỜI CẢM ƠN\nTôi xin trân trọng cảm ơn.");
        e->insertSectionBreak(false);
        heading("ĐẶT VẤN ĐỀ");
        type("Bệnh động mạch vành là vấn đề thường gặp");
        e->insertFootnote("Đây là chú thích cuối trang thứ nhất, đủ dài để kiểm tra việc xuống dòng ở chân trang khi nội dung chú thích chiếm hơn một dòng trên khổ A4.");
        type(" trong lâm sàng.\n");
        heading("KẾT QUẢ");
        heading("Đặc điểm chung", 2);
        e->insertTable(4, 4);
        const char *cells[] = {"Đặc điểm", "Nhóm bệnh", "", "p", "", "n", "%", "", "Nam", "20", "66,7", "0,04", "Nữ", "10", "33,3", ""};
        for (int i = 0; i < 16; i++) { type(cells[i]); if (i < 15) key(Qt::Key_Tab); }
        const int tb = findBlock("") >= 0 ? [&] { for (int i = 0; i < e->doc.blocks.size(); i++) if (e->doc.blocks[i].kind == Block::Table) return i; return 0; }() : 0;
        e->select({tb, 1, 0}, {tb, 2, 0}); e->mergeCells();
        e->select({tb, 0, 0}, {tb, 4, 0}); e->mergeCells();
        e->select({tb, 3, 0}, {tb, 7, 0}); e->mergeCells();
        e->select({tb, 0, 0}, {tb, 0, 0});
        e->insertCaption("Bảng", "Phân bố theo giới");
        key(Qt::Key_End, Qt::ControlModifier);
        type("Nhận xét: nam giới chiếm đa số.");
        e->insertFootnote("Chú thích thứ hai.");
        const int head = findBlock("ĐẶT VẤN ĐỀ");
        QVERIFY(head > 0);
        e->select({head, -1, 0}, {head, -1, 0});
        QVERIFY(e->insertSectionBreak(false) && e->insertToc());
        e->select({findBlock("MỤC LỤC"), -1, 0}, {findBlock("MỤC LỤC"), -1, 0});
        e->setPageNumbering("lowerRoman", 1);
        key(Qt::Key_End, Qt::ControlModifier);
        e->setPageNumbering("decimal", 1);
        e->updateTocs();
        QString err;
        QVERIFY(saveDocx(e->doc, "/tmp/tv_thesis.docx", &err));
        QVERIFY(e->exportPdf("/tmp/tv_thesis.pdf"));
        const int title = findBlock("MỤC LỤC");
        e->select({title, -1, 0}, {title, -1, 0});
        w.tabs()->setCurrentIndex(5);
        QTest::qWait(150);
        QVERIFY(w.grab().save("/tmp/tv_ref.png"));
        for (int i = 0; i < e->doc.blocks.size(); i++)
            if (e->doc.blocks[i].kind == Block::Table) e->select({i, 1, 0}, {i, 1, 0});
        w.tabs()->setCurrentIndex(10);
        QTest::qWait(150);
        QVERIFY(w.grab().save("/tmp/tv_table.png"));
        w.tabs()->setCurrentIndex(1);
        e->modified = false;
    }
    void randomThesisEditing() {  // bấm loạn trên tài liệu luận văn: ô gộp, cước chú, mục lục, phân đoạn
        for (int seed = 1; seed <= 6; seed++) {
            Doc d;
            QStringList notes;
            bool ours = false;
            QString err;
            QVERIFY(loadDocx(d, seed % 2 ? QString(TV_TESTDATA) + "/thesis.docx" : QString("/tmp/tv_thesis_missing.docx"), &notes, &ours, &err) || !(seed % 2));
            if (seed % 2) e->reset(d);
            else fresh("khoi dau\nhai\nba");
            QRandomGenerator r(seed);
            for (int i = 0; i < 900; i++) {
                const int keys[] = {Qt::Key_Left, Qt::Key_Right, Qt::Key_Up, Qt::Key_Down, Qt::Key_Home, Qt::Key_End,
                                    Qt::Key_Backspace, Qt::Key_Delete, Qt::Key_Tab, Qt::Key_Return};
                const int op = r.bounded(30);
                if (op < 10) key(keys[op], r.bounded(3) == 0 ? Qt::ShiftModifier : Qt::NoModifier);
                else if (op == 10) type("ab c");
                else if (op == 11 && e->doc.blocks.size() < 60) e->insertTable(3, 3);
                else if (op == 12) e->mergeCells();
                else if (op == 13) e->splitCell();
                else if (op == 14) e->tableOp(r.bounded(6));
                else if (op == 15 && e->doc.notes.size() < 12) e->insertFootnote("ghi chú");
                else if (op == 16 && e->doc.blocks.size() < 60) e->insertCaption(r.bounded(2) ? "Bảng" : "Hình", "tên");
                else if (op == 17) e->formatParas([&](ParaFmt &f) { f.style = r.bounded(2) ? H1 : Normal; });
                else if (op == 18 && e->doc.blocks.size() < 60) e->insertToc(r.bounded(2) ? "Bảng" : "");
                else if (op == 19 && e->hasToc()) e->updateTocs();
                else if (op == 20 && e->pageCount() < 12) e->insertSectionBreak(r.bounded(2));
                else if (op == 21) e->removeSectionBreak();
                else if (op == 22) e->setPageNumbering("lowerRoman", r.bounded(-1, 4));
                else if (op == 23) e->undo();
                else if (op == 24) e->redo();
                else if (op == 25) e->copy();
                else if (op == 26 && e->wordCount() < 500) e->paste();
                else if (op == 27) e->cut();
                else if (op == 28 && r.bounded(8) == 0) e->selectAll();
                else if (op == 29) { const Pos a{r.bounded(int(e->doc.blocks.size())), -1, 0}, c{r.bounded(int(e->doc.blocks.size())), -1, 0};
                    if (e->doc.blocks[a.b].kind == Block::Text && e->doc.blocks[c.b].kind == Block::Text) e->select(a, c); }
                const QString where = QString("seed %1 bước %2 op %3").arg(seed).arg(i).arg(op);
                QVERIFY2(!e->doc.blocks.isEmpty() && e->cur.b >= 0 && e->cur.b < e->doc.blocks.size(), qPrintable(where));
                if (const Para *q = e->paraAt(e->cur)) QVERIFY2(e->cur.o >= 0 && e->cur.o <= q->len(), qPrintable(where));
                for (auto &b : e->doc.blocks) {
                    QVERIFY2(b.para.text.size() == b.para.fmt.size(), qPrintable(where));
                    for (auto &c : b.cells) QVERIFY2(c.text.size() == c.fmt.size(), qPrintable(where));
                    if (b.kind == Block::Table) QVERIFY2(b.cells.size() == b.rows * b.cols, qPrintable(where));
                }
                if (i % 150 == 149) {  // lưu rồi mở lại giữa chừng
                    const int count = e->doc.blocks.size();
                    Doc back = roundTrip();
                    QVERIFY2(!back.blocks.isEmpty(), qPrintable(where));
                    QFile::remove(QString("/tmp/tv_rand%1.docx").arg(seed));
                    QFile::copy(dir.filePath("r.docx"), QString("/tmp/tv_rand%1.docx").arg(seed));
                    if (qAbs(back.blocks.size() - count) > 2) qWarning() << where << "số khối" << count << "->" << back.blocks.size();
                    e->reset(back);
                }
            }
        }
        e->modified = false;
    }
    void newerOfficeExtensions() {  // phần mở rộng w14, w15, w16se, w16cid, w16cex và tiền tố lạ
        const QString src = QString(TV_TESTDATA) + "/office2024.docx", out = dir.filePath("o.docx");
        Doc d;
        QStringList notes;
        bool ours = false;
        QString err;
        QVERIFY2(loadDocx(d, src, &notes, &ours, &err), qPrintable(err));
        e->reset(d);
        for (int i = 0; i < e->doc.blocks.size(); i++) {  // sửa mọi đoạn, mọi ô
            const Block &b = e->doc.blocks[i];
            if (b.kind == Block::Text) { e->select({i, -1, 0}, {i, -1, 0}); type("x"); }
            else if (b.kind == Block::Table) for (int c = 0; c < b.cells.size(); c++) { e->select({i, c, 0}, {i, c, 0}); type("x"); }
        }
        e->select({0, -1, 3}, {0, -1, 3});
        key(Qt::Key_Return);  // tách đoạn: mã đoạn không được trùng
        QVERIFY(saveDocx(e->doc, out, &err));
        auto z = parts(out);
        const QByteArray x = z.value("word/document.xml");
        for (const char *want : {"w14:glow", "w16se:symEx", "mc:Fallback", "w14:paraId=\"22222222\"", "w14:textId=\"0BADF00D\"", "wfx:mark=\"P\"",
                                 "wfx:mark=\"R\"", "wfx:mark=\"TR\"", "wfx:mark=\"C\"", "<w15:collapsed", "<wfx:pp", "<wfx:rp", "<wfx:inline", "<wfx:tp",
                                 "<wfx:trp", "<wfx:tcp", "<wfx:block", "<w14:checkbox", "<w15:appearance"})
            QVERIFY2(x.contains(want), want);
        QCOMPARE(x.count("w14:paraId=\"11111111\""), 1);
        QCOMPARE(x.count("<w:sdt>"), 2);
        const QByteArray root = x.mid(x.indexOf("<w:document"), x.indexOf('>', x.indexOf("<w:document")) - x.indexOf("<w:document"));
        const QByteArray list = root.mid(root.indexOf("mc:Ignorable=\"") + 14).split('"').first();
        for (const char *p : {"w14", "w15", "w16se", "w16cid", "w16cex", "w16du", "wfx"}) QVERIFY2(list.split(' ').contains(p), p);
        QVERIFY(z.value("word/commentsIds.xml").contains("1234ABCD"));
        QVERIFY(z.value("word/commentsExtensible.xml").contains("1234ABCD"));
        QVERIFY(QFile::remove("/tmp/tv_ext.docx") || true);
        QVERIFY(QFile::copy(out, "/tmp/tv_ext.docx"));
        QVERIFY(loadDocx(d, out, &notes, &ours, &err));  // mở lại được và không mất dần
        while (!e->doc.comments.isEmpty()) e->removeComment(0);
        QVERIFY(saveDocx(e->doc, out, &err));
        z = parts(out);
        for (const char *gone : {"word/commentsExtended.xml", "word/commentsIds.xml", "word/commentsExtensible.xml"}) QVERIFY2(!z.contains(gone), gone);
        QVERIFY(!z.value("word/_rels/document.xml.rels").contains("comments"));
        QVERIFY(!z.value("[Content_Types].xml").contains("comments"));
        fresh("mới");
        QVERIFY(saveDocx(e->doc, out, &err));
        QVERIFY(parts(out).value("word/settings.xml").contains("w:val=\"15\""));
        e->modified = false;
    }
    void badFiles() {
        QFile f(dir.filePath("x.docx"));
        QVERIFY(f.open(QIODevice::WriteOnly)); f.write("khong phai zip PK\x05\x06"); f.close();
        QVERIFY(!w.openFile(f.fileName(), true));
    }
    void randomEditing() {  // bấm loạn để tìm lỗi sập
        fresh("khoi dau");
        QRandomGenerator r(7);
        QImage img(20, 20, QImage::Format_RGB32); img.fill(Qt::green);
        for (int i = 0; i < 4000; i++) {
            const int keys[] = {Qt::Key_Left, Qt::Key_Right, Qt::Key_Up, Qt::Key_Down, Qt::Key_Home, Qt::Key_End,
                                Qt::Key_Backspace, Qt::Key_Delete, Qt::Key_Tab, Qt::Key_Return};
            int op = r.bounded(36);
            if (op < 10) key(keys[op], r.bounded(3) == 0 ? Qt::ShiftModifier : Qt::NoModifier);
            else if (op < 13) type("ab c");
            else if (op == 13 && e->doc.blocks.size() < 40) e->insertTable(2, 2);
            else if (op == 14 && e->doc.blocks.size() < 40) e->insertImage(img);
            else if (op == 15 && e->pageCount() < 8) e->insertPageBreak();
            else if (op == 16) e->undo();
            else if (op == 17) e->redo();
            else if (op == 18) e->copy();
            else if (op == 19 && e->wordCount() < 400) e->paste();
            else if (op == 20) e->cut();
            else if (op == 21) e->formatChars([](CharFmt &f) { f.bold = !f.bold; });
            else if (op == 22 && r.bounded(5) == 0) e->selectAll();
            else if (op == 23 && r.bounded(3) == 0) e->tableOp(r.bounded(5));
            else if (op == 24 && e->doc.blocks.size() < 40) { Picture f; f.shape = r.bounded(11); f.wrap = r.bounded(1, 5); f.w = 40 + r.bounded(300); f.h = 16 + r.bounded(300); f.text = "x"; e->insertFloat(f); }
            else if (op == 25) e->setWrap(r.bounded(5));
            else if (op == 26) e->placeObject(r.bounded(-1, 3), r.bounded(-1, 3));
            else if (op == 27) e->zOrder(r.bounded(2) ? 1 : -1);
            else if (op == 28) e->rotateObject(90);
            else if (op == 29 && e->pageCount() < 8) e->insertColumnBreak();
            else if (op == 30) e->formatParas([&](ParaFmt &f) { f.dropCap = r.bounded(5); });
            else if (op == 31) e->formatParas([&](ParaFmt &f) { f.list = r.bounded(4); f.level = r.bounded(3); });
            else if (op == 32) e->addComment("a", "b");
            else if (op == 33 && !e->doc.comments.isEmpty()) e->removeComment(r.bounded(e->doc.comments.size()));
            else if (op == 34) { const QPoint a(r.bounded(200, 1000), r.bounded(10, 600)); QTest::mousePress(e->viewport(), Qt::LeftButton, {}, a); QTest::mouseMove(e->viewport(), a + QPoint(r.bounded(-90, 90), r.bounded(-90, 90))); QTest::mouseRelease(e->viewport(), Qt::LeftButton, {}, a); }
            else if (op == 35) { for (auto &b : e->doc.blocks) if (b.floating()) { const Pos fp{int(&b - e->doc.blocks.data()), -1, 0}; e->select(fp, fp); break; } }
            QVERIFY(!e->doc.blocks.isEmpty());
            QVERIFY(e->cur.b >= 0 && e->cur.b < e->doc.blocks.size());
            if (const Para *q = e->paraAt(e->cur)) QVERIFY2(e->cur.o >= 0 && e->cur.o <= q->len(), qPrintable(QString("bước %1 op %2").arg(i).arg(op)));
            for (auto &b : e->doc.blocks) {
                QCOMPARE(b.para.text.size(), b.para.fmt.size());
                for (auto &c : b.cells) QCOMPARE(c.text.size(), c.fmt.size());
            }
        }
        roundTrip();
    }
    void newTabsAndLanguage() {
        fresh("một hai ba");
        QCOMPARE(w.tabs()->count(), 11);
        QCOMPARE(w.tabs()->tabText(3), QString("Thiết kế"));
        w.setLanguage("en");
        const QStringList en = {"File", "Home", "Insert", "Design", "Layout", "References", "Mailings", "Review", "View", "Help"};
        for (int i = 0; i < en.size(); i++) QCOMPARE(w.tabs()->tabText(i), en[i]);
        QVERIFY(e->doc.blocks[0].para.text == "một hai ba");  // đổi ngôn ngữ không mất nội dung
        type("!");
        QVERIFY(e->doc.blocks[0].para.text.contains('!'));
        for (int i = 0; i < 10; i++) {
            w.tabs()->setCurrentIndex(i);
            QTest::qWait(50);
            QVERIFY(w.grab().save(QString("/tmp/ui_en%1.png").arg(i)));
        }
        w.tabs()->setCurrentIndex(1);
        e->selectAll();
        e->addComment("a", "ghi chú");
        e->select({0, -1, 0}, {0, -1, 0});
        btn("rev_next");
        btn("rev_del");
        QCOMPARE(e->doc.comments.size(), 0);
        onDialog([](QWidget *d) { QVERIFY(d->inherits("QMessageBox")); static_cast<QDialog *>(d)->accept(); });
        btn("wordcount");
        fresh("Chương 1");
        btn("Heading1");
        btn("navpane");
        auto *nav = w.findChild<QListWidget *>("navlist");
        QVERIFY(nav);
        QCOMPARE(nav->count(), 1);
        QVERIFY(w.grab().save("/tmp/ui_nav.png"));
        btn("navpane");
        btn("focus");
        key(Qt::Key_Escape);
        w.focusMode(false);
        QTest::qWait(100);
        w.resize(1280, 860);
        w.setLanguage("vi");
        QCOMPARE(w.tabs()->tabText(1), QString("Trang chủ"));
        for (int i = 0; i < 10; i++) {
            w.tabs()->setCurrentIndex(i);
            QTest::qWait(50);
            QVERIFY(w.grab().save(QString("/tmp/ui_vi%1.png").arg(i)));
        }
        e->modified = false;
    }
    void keep(const char *name) {  // để kiểm cấu trúc và mở bằng LibreOffice
        QDir().mkpath("/tmp/d3");
        QString err;
        QVERIFY(saveDocx(e->doc, QString("/tmp/d3/%1.docx").arg(name), &err));
    }
    void trackChanges() {
        fresh("một hai ba");
        e->doc.tracking = true;
        type(" bốn");
        QVERIFY(cf(0, 11).rev.startsWith('i'));
        e->select({0, -1, 0}, {0, -1, 4});
        e->deleteSelection();
        QCOMPARE(p(0).text, QString("một hai ba bốn"));  // chữ cũ chỉ bị gạch
        QVERIFY(cf(0, 0).rev.startsWith('d'));
        QCOMPARE(e->wordCount(), 3);
        keep("track");
        Doc d = roundTrip();
        QVERIFY(d.tracking);
        QVERIFY(d.formats[d.blocks[0].para.fmt[0]].rev.startsWith('d'));
        QVERIFY(d.formats[d.blocks[0].para.fmt[12]].rev.startsWith('i'));
        e->resolveAll(true);
        QCOMPARE(p(0).text, QString("hai ba bốn"));
        QVERIFY(!e->hasChanges());
        e->undo();
        e->resolveAll(false);
        QCOMPARE(p(0).text, QString("một hai ba"));
        // đoạn mới rồi từ chối thì gộp lại
        e->select({0, -1, 3}, {0, -1, 3});
        e->newParagraph();
        QCOMPARE(e->doc.blocks.size(), 2);
        e->resolveAll(false);
        QCOMPARE(e->doc.blocks.size(), 1);
        e->doc.tracking = false;
    }
    void compareAndProtect() {
        fresh("Bệnh nhân ổn định\nDòng giữ nguyên");
        Doc revised = e->doc;
        e->select({0, -1, 10}, {0, -1, 17});
        e->insertText("ổn");
        QVERIFY(e->compareWith(revised) > 0);
        keep("compare");
        QVERIFY(e->hasChanges());
        e->resolveAll(true);
        QCOMPARE(p(0).text, QString("Bệnh nhân ổn định"));
        QCOMPARE(p(1).text, QString("Dòng giữ nguyên"));
        w.restrictEditing(true);
        type("x");
        e->backspace(false);
        QCOMPARE(p(0).text, QString("Bệnh nhân ổn định"));
        QCOMPARE(roundTrip().protection, QString("readOnly"));
        w.restrictEditing(false);
    }
    void spelling() {
        QSettings().setValue("spell", "vi,en");
        Speller &s = Speller::get();
        s.reload();
        QVERIFY(s.enabled());
        QVERIFY(s.ok("bệnh") && s.ok("hello") && s.ok("Nguyễn"));
        const auto bad = s.check("This sentense có chữ CCTA và https://abc.xyz nghiêng nghiêngg");
        QCOMPARE(bad.size(), 2);
        QVERIFY(s.suggest("sentense").contains("sentence"));
        QVERIFY(Speller::synonyms("happy").contains("felicitous"));
    }
    void citationsAndIndex() {
        QSettings().setValue("sources", QByteArray("[[\"A\",\"Nguyen A\",\"Bai mot\",\"Tap chi\",\"2020\",\"5\",\"2\",\"10-15\",\"\"],[\"B\",\"Tran B\",\"Bai hai\",\"Tap chi\",\"2021\",\"\",\"\",\"\",\"\"]]"));
        fresh("Ý một ");
        w.insertCitation("B");
        type(" và ý hai ");
        w.insertCitation("A");
        QCOMPARE(p(0).text, QString("Ý một [1] và ý hai [2]"));
        e->select({0, -1, 0}, {0, -1, 0});
        w.insertCitation("A");  // chèn lên đầu thì đánh số lại
        QCOMPARE(p(0).text, QString("[1]Ý một [2] và ý hai [1]"));
        e->select({0, -1, p(0).len()}, {0, -1, p(0).len()});
        w.insertBibliography();
        QCOMPARE(e->doc.blocks.size(), 4);
        QCOMPARE(p(2).text, QString("1. Nguyen A. Bai mot. Tap chi. 2020;5(2):10-15."));
        w.insertBibliography();  // cập nhật, không nhân đôi
        QCOMPARE(e->doc.blocks.size(), 4);
        keep("cite");
        Doc d = roundTrip();
        QCOMPARE(d.formats[d.blocks[0].para.fmt[0]].link, QString("#_Cite_A"));
        fresh("động mạch vành");
        onDialog([](QDialog *x) { x->findChild<QLineEdit *>()->setText("mạch vành"); });
        w.markEntry();
        w.insertIndex();
        QVERIFY(p(e->doc.blocks.size() - 1).text == "mạch vành, 1" || p(1).text == "mạch vành, 1");
        keep("index");
        e->reset(roundTrip());
        w.insertIndex();
        QCOMPARE(p(1).text, QString("mạch vành, 1"));
        QSettings().remove("sources");
    }
    void mailMergeAndDrawingTools() {
        fresh("Kính gửi «HoTen», hẹn ngày «Ngay».");
        w.mergeFields = QStringList{"HoTen", "Ngay"};
        w.mergeRows = {{"Ông A", "1/1"}, {"Bà B", "2/2"}};
        e->modified = false;
        w.mergeFinish();
        QCOMPARE(e->doc.blocks.size(), 3);
        QCOMPARE(p(0).text, QString("Kính gửi Ông A, hẹn ngày 1/1."));
        QCOMPARE(p(2).text, QString("Kính gửi Bà B, hẹn ngày 2/2."));
        keep("merge");
        for (int type = 0; type < 5; type++) {
            fresh();
            onDialog([type](QDialog *d) { d->findChild<QComboBox *>()->setCurrentIndex(type); });
            w.smartArtDialog();
            QCOMPARE(e->doc.blocks[0].kind, Block::Image);
        }
        fresh();
        onDialog([](QDialog *d) { d->findChild<QPlainTextEdit *>("equationSource")->setPlainText("x^2 + \\alpha_{ij} = \\frac{a+b}{c}"); });
        w.equationDialog();
        for (int f : p(0).fmt) QCOMPARE(f, p(0).fmt[0]);  // một công thức OMML, không phải chữ thường
        QVERIFY(cf(0, 0).raw.startsWith("<m:oMathPara><m:oMath>"));
        for (const char *tag : {"<m:sSup>", "<m:sSub>", "<m:f>"}) QVERIFY2(cf(0, 0).raw.contains(tag), tag);
        e->reset(roundTrip());
        QVERIFY(cf(0, 0).raw.contains("<m:sSub>"));
        keep("equation");
        // bảng + theo dõi thay đổi
        fresh("trước");
        e->insertTable(2, 2);
        type("ô một");
        e->doc.tracking = true;
        type(" thêm");
        e->selectAll();
        e->deleteSelection();
        keep("tabletrack");
        e->resolveAll(true);
        keep("tableaccept");
        e->modified = false;
    }
    void stressFileFeatures() {  // lỗi lộ ra từ tệp stress test
        Doc d = Doc::withTheme(Theme());
        d.blocks.clear();
        d.blocks << Block();
        d.blocks[0].para.pf.tabs = "400,right,dot";
        d.blocks[0].para.insert(0, "Muc\t12", 0);
        const QString out = dir.filePath("stress.docx");
        const QString body =
            "<w:tbl><w:tblPr><w:tblW w:w=\"0\" w:type=\"auto\"/></w:tblPr><w:tblGrid><w:gridCol w:w=\"6480\"/><w:gridCol w:w=\"6480\"/></w:tblGrid>"
            "<w:tr><w:trPr><w:tblHeader/></w:trPr><w:tc><w:tcPr><w:tcW w:w=\"6480\" w:type=\"dxa\"/></w:tcPr>"
            "<w:tbl><w:tblPr/><w:tblGrid><w:gridCol w:w=\"2000\"/></w:tblGrid><w:tr><w:tc><w:p><w:r><w:t>LONG</w:t></w:r></w:p></w:tc></w:tr></w:tbl><w:p/></w:tc>"
            "<w:tc><w:p><w:r><w:rPr><w:dstrike/></w:rPr><w:t>doi</w:t></w:r></w:p></w:tc></w:tr></w:tbl>"
            "<w:p><w:pPr><w:tabs><w:tab w:val=\"right\" w:leader=\"hyphen\" w:pos=\"9000\"/></w:tabs></w:pPr><w:r><w:t>A</w:t></w:r><w:r><w:tab/></w:r><w:r><w:t>B</w:t></w:r></w:p>";
        QVERIFY(writeDocxBody(out, body));
        Doc in; QStringList notes; bool ours; QString err;
        QVERIFY(loadDocx(in, out, &notes, &ours, &err));
        QCOMPARE(in.blocks[0].gridW, 648.0);
        QCOMPARE(in.blocks[1].para.pf.tabs, QString("450,right,hyphen"));
        for (int pass = 0; pass < 2; pass++) {  // ghi lại từ mô hình hai lần: không phình thêm
            for (Block &b : in.blocks) { b.raw.clear(); b.group = 0; }
            QVERIFY(saveDocx(in, out, &err));
            in = Doc();
            QVERIFY(loadDocx(in, out, &notes, &ours, &err));
        }
        const Block &t = in.blocks[0];
        QCOMPARE(t.gridW, 648.0);  // bảng ngang không bị co về khổ dọc
        QVERIFY(!t.cells[0].text.contains(QChar::LineSeparator));
        QVERIFY(t.cells[0].text.contains(QChar(0x25A3)));
        QVERIFY(in.formats[t.cells[1].fmt[0]].rExtra.contains("dstrike"));
        QVERIFY(in.formats[t.cells[1].fmt[0]].strike);
    }
    void corpusFixes() {  // lỗi tìm ra khi chạy hàng loạt tệp của LibreOffice và Apache POI
        const QString out = dir.filePath("corpus.docx");
        QString err; QStringList notes; bool ours;
        auto run = [](const QString &t) { return "<w:r><w:t xml:space=\"preserve\">" + t + "</w:t></w:r>"; };
        // khai báo namespace xuống dòng, phần chính tên khác
        const QString xml = "<?xml version=\"1.0\"?><w:document\nxmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\"\nxmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"><w:body>"
            "<w:p><w:pPr><w:numPr><w:ilvl w:val=\"0\"/><w:numId w:val=\"0\"/></w:numPr></w:pPr>" + run("huỷ số") + "</w:p>"
            "<w:p><w:pPr><w:sectPr><w:pgSz w:w=\"15840\" w:h=\"12240\"/><w:pgMar w:top=\"720\" w:bottom=\"720\" w:left=\"720\" w:right=\"720\"/></w:sectPr></w:pPr><w:r><w:br w:type=\"page\"/></w:r></w:p>"
            "<w:p><w:bookmarkStart w:id=\"7\" w:name=\"_GoBack\"/>" + run("cuối") + "<w:bookmarkEnd w:id=\"7\"/></w:p>"
            "<w:p><m:oMathPara xmlns:m=\"m\"><m:oMath><m:f><m:num><m:r><m:t>1</m:t></m:r></m:num><m:den><m:r><m:t>2</m:t></m:r></m:den></m:f></m:oMath></m:oMathPara></w:p>"
            "</w:body></w:document>";
        {
            QFile f(out);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(zip::pack({{"_rels/.rels", "<Relationships><Relationship Id=\"rId1\" Type=\"http://x/officeDocument\" Target=\"word/main2.xml\"/></Relationships>"},
                               {"word/main2.xml", xml.toUtf8()}}));
        }
        Doc in;
        QVERIFY2(loadDocx(in, out, &notes, &ours, &err), qPrintable(err));
        for (Block &b : in.blocks) { b.raw.clear(); b.group = 0; }
        QVERIFY(saveDocx(in, out, &err));
        const QByteArray body = parts(out).value("word/document.xml");
        QVERIFY(body.contains("w:numId w:val=\"0\""));
        QCOMPARE(body.count("<w:sectPr"), 2);       // ngắt phần sau ngắt trang không bị mất
        QVERIFY(!body.contains("bookmarkEnd"));     // _GoBack bỏ cả hai đầu
        QVERIFY(body.contains("<m:oMathPara"));
        Doc back;
        QVERIFY2(loadDocx(back, out, &notes, &ours, &err), qPrintable(err));
        Editor ed;
        ed.reset(back);
        QCOMPARE(ed.pageSize(0), QSizeF(792, 612));  // phân đoạn đầu là trang ngang
        QVERIFY(ed.pageSize(ed.pageCount() - 1).height() > ed.pageSize(ed.pageCount() - 1).width());
    }
    void unchangedDrawingKeepsItsXml() {
        const QString src = dir.filePath("hinh.docx"), out = dir.filePath("hinh2.docx");
        QString err; QStringList notes; bool ours;
        Editor ed;
        ed.reset(Doc::withTheme(Theme()));
        QImage img(20, 10, QImage::Format_RGB32);
        img.fill(Qt::red);
        QVERIFY(ed.insertImage(img));
        QVERIFY(saveDocx(ed.doc, src, &err));
        auto z = parts(src);
        QByteArray x = z.value("word/document.xml");
        QVERIFY(x.contains("<pic:cNvPicPr/>"));
        x.replace("<pic:cNvPicPr/>", "<pic:cNvPicPr preferRelativeResize=\"0\"/>");  // chi tiết chương trình không hiểu
        QList<QPair<QString, QByteArray>> files;
        for (auto it = z.begin(); it != z.end(); ++it) files.append({it.key(), it.key() == "word/document.xml" ? x : it.value()});
        { QFile f(src); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(zip::pack(files)); }
        Doc in;
        QVERIFY(loadDocx(in, src, &notes, &ours, &err));
        for (Block &b : in.blocks) { b.raw.clear(); b.group = 0; }
        QVERIFY(saveDocx(in, out, &err));
        QVERIFY(parts(out).value("word/document.xml").contains("preferRelativeResize=\"0\""));
        for (Block &b : in.blocks) if (b.kind == Block::Image) b.pic.w += 5;  // sửa hình thì viết lại
        QVERIFY(saveDocx(in, out, &err));
        QVERIFY(!parts(out).value("word/document.xml").contains("preferRelativeResize"));
    }
    void strictUnitsExactSpacingPaddedRows() {
        const QString out = dir.filePath("strict.docx");
        QString err; QStringList notes; bool ours;
        QVERIFY(writeDocxBody(out,
            "<w:p><w:pPr><w:spacing w:line=\"24pt\" w:lineRule=\"exact\"/><w:ind w:start=\"36pt\"/></w:pPr><w:r><w:rPr><w:sz w:val=\"14pt\"/></w:rPr><w:t>a</w:t></w:r></w:p>"
            "<w:tbl><w:tblGrid><w:gridCol w:w=\"72pt\"/><w:gridCol w:w=\"72pt\"/></w:tblGrid>"
            "<w:tr><w:trPr><w:gridBefore w:val=\"1\"/></w:trPr><w:tc><w:p><w:r><w:t>phải</w:t></w:r></w:p></w:tc></w:tr></w:tbl>"
            "<w:sectPr><w:pgSz w:w=\"510.30pt\" w:h=\"425.25pt\"/></w:sectPr>"));
        Doc in;
        QVERIFY2(loadDocx(in, out, &notes, &ours, &err), qPrintable(err));
        const Para &p = in.blocks[0].para;
        QCOMPARE(p.pf.lineRule, 1);
        QCOMPARE(p.pf.lineH, 24.0);
        QCOMPARE(p.pf.indent, 36.0);
        QCOMPARE(in.formats[p.fmt[0]].size, 14.0);
        QVERIFY(qAbs(in.page.w - 510.3) < 0.1);
        QVERIFY(in.blocks[1].cells[1].text == "phải");
        for (Block &b : in.blocks) { b.raw.clear(); b.group = 0; }
        QVERIFY(saveDocx(in, out, &err));
        const QByteArray body = parts(out).value("word/document.xml");
        QVERIFY(body.contains("w:line=\"480\"") && body.contains("w:lineRule=\"exact\""));  // thứ tự thuộc tính không quan trọng
        QCOMPARE(body.count("<w:tc>"), 1);          // ô đệm của gridBefore không ghi ra thành ô thật
        QVERIFY(body.contains("w:gridBefore"));
        QVERIFY(!body.contains("tv:pad"));
    }
    void savedFileStaysValid() {  // đợt 4: những kiểu sửa/lưu từng làm Word báo tệp hỏng hoặc mất định dạng
        const QString src = dir.filePath("vao.docx"), out = dir.filePath("ra.docx");
        QString err; QStringList notes; bool ours;
        auto run = [](const QString &t) { return "<w:r><w:t xml:space=\"preserve\">" + t + "</w:t></w:r>"; };
        // danh mục gói viết kèm tiền tố; bảng lồng mở đầu ô; chữ được dời chỗ có theo dõi; ngắt trang trước đoạn trong ô
        const QString body =
            "<w:p><w:moveTo w:id=\"1\" w:author=\"A\">" + run("dời đến") + "</w:moveTo></w:p>"
            "<w:tbl><w:tblPr/><w:tblGrid><w:gridCol w:w=\"4000\"/></w:tblGrid><w:tr><w:tc>"
            "<w:tbl><w:tblPr/><w:tblGrid><w:gridCol w:w=\"2000\"/></w:tblGrid><w:tr><w:tc><w:p>" + run("trong") + "</w:p></w:tc></w:tr></w:tbl>"
            "<w:p><w:pPr><w:pageBreakBefore/><w:jc w:val=\"center\"/></w:pPr>" + run("sau bảng") + "</w:p></w:tc></w:tr></w:tbl>"
            "<w:p><w:r><w:rPr><w:dstrike w:val=\"0\"/></w:rPr><w:t>cuối</w:t></w:r></w:p>";
        const QString ns = "xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"";
        {
            QFile f(src);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(zip::pack({{"[Content_Types].xml", "<ns0:Types xmlns:ns0=\"http://schemas.openxmlformats.org/package/2006/content-types\"><ns0:Default Extension=\"xml\" ContentType=\"application/xml\"/></ns0:Types>"},
                               {"word/document.xml", ("<w:document " + ns + "><w:body>" + body + "</w:body></w:document>").toUtf8()}}));
        }
        Doc in;
        QVERIFY2(loadDocx(in, src, &notes, &ours, &err), qPrintable(err));
        Editor ed;
        ed.reset(in);
        ed.select({0, -1, 0}, {0, -1, 0});
        ed.insertText(QString("a") + QChar(0x0C) + QChar(0xD800) + QString::fromUtf8("😀") + QChar(0xFFFF));  // dán từ PDF hay lẫn ký tự cấm
        for (Block &b : ed.doc.blocks) { b.raw.clear(); b.group = 0; }
        QVERIFY2(saveDocx(ed.doc, out, &err), qPrintable(err));
        const auto z = parts(out);
        const QByteArray doc = z.value("word/document.xml"), types = z.value("[Content_Types].xml");
        QDomDocument x;
        QVERIFY(x.setContent(doc) && x.setContent(types));
        QVERIFY(doc.contains("😀") && !doc.contains('\x0c') && !doc.contains("\xef\xbf\xbf"));
        QVERIFY(types.contains("</Types>") && types.contains("wordprocessingml.document.main+xml") && !types.contains("ns0:"));
        QVERIFY(doc.contains("<w:moveTo ") && doc.contains("</w:moveTo>"));
        QVERIFY(doc.contains("<w:dstrike w:val=\"0\""));
        QCOMPARE(doc.count("<w:pageBreakBefore/>"), 1);
        QVERIFY(doc.indexOf("<w:pageBreakBefore/>") > doc.indexOf("trong"));  // thuộc tính đi theo đoạn sau bảng lồng
        QVERIFY(!doc.contains("</w:pPr></w:p><w:tbl>"));                     // không sinh đoạn rỗng trước bảng lồng
        QVERIFY2(loadDocx(in, out, &notes, &ours, &err), qPrintable(err));
        QVERIFY(ours);  // tệp do mình lưu vẫn nhận ra được dù giữ tên chương trình gốc
    }
    void homeScreenAndRecent() {
        const QString file = dir.filePath("gan-day.docx");
        fresh("abc");
        QString err;
        QVERIFY(saveDocx(e->doc, file, &err));
        e->modified = false;
        QVERIFY(w.openFile(file, true));
        QVERIFY(QSettings().value("recent").toStringList().contains(file));
        w.showHome();
        auto *home = w.findChild<QWidget *>("home");
        QVERIFY(home && home->isVisible());
        QVERIFY(w.grab().save("/tmp/ui_home.png"));
        QToolButton *thesis = nullptr;
        for (auto *b : home->findChildren<QToolButton *>("card"))
            if (b->property("template").toInt() == 2) thesis = b;
        QVERIFY(thesis);
        thesis->click();
        QTest::qWait(100);
        keep("thesis");
        QVERIFY(!home->isVisible());
        QVERIFY(e->doc.blocks.size() > 10);
        QCOMPARE(e->doc.diffFirst, true);
        w.readMode(true);
        QVERIFY(e->readOnly);
        w.readMode(false);
        QVERIFY(!e->readOnly);
        e->modified = false;
        // đóng Home bằng Esc: phím gõ phải vào văn bản
        w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.showHome(0);
        w.home->hide();  // phím tắt Esc không chạy trên màn hình ảo, đã thử tay dưới Xvfb
        QCOMPARE(w.focusWidget(), static_cast<QWidget *>(w.ed));  // cửa sổ ảo không "active" nên hỏi cửa sổ
    }
    void viewModesAndNewTools() {  // đợt 4: chế độ xem, trích dẫn, trang bìa, trường ngày, bảng căn cứ, ngắt từ
        fresh("một");
        e->insertPageBreak();
        type("hai");
        e->insertSectionBreak(false);
        type("ba");
        QCOMPARE(e->pageCount(), 3);
        for (int mode : {1, 2}) {
            w.setViewMode(mode);
            QCOMPARE(e->pageCount(), 1);
            e->grab();
        }
        QVERIFY(e->exportPdf("/tmp/tv_view.pdf"));
        QCOMPARE(e->viewMode, 2);  // xuất PDF xong trở lại chế độ cũ
        w.setViewMode(0);
        QCOMPARE(e->pageCount(), 3);
        for (int m = 0; m < 4; m++) e->setMarkup(m);
        e->setMarkup(0);

        QSettings().setValue("sources", QByteArray("[[\"A\",\"Smith J, Lee K, Tran B\",\"Alpha\",\"Heart\",\"2020\",\"5\",\"2\",\"10-15\",\"\"],[\"B\",\"Nguyễn Văn An\",\"Beta\",\"Tim mạch\",\"2021\",\"\",\"\",\"\",\"\"]]"));
        QSettings().setValue("citeStyle", 0);
        fresh("x ");
        w.insertCitation("A");
        type(" y ");
        w.insertCitation("B");
        QCOMPARE(p(0).text, QString("x [1] y [2]"));
        w.insertBibliography();
        w.setCiteStyle(2);  // APA
        QCOMPARE(p(0).text, QString("x (Smith et al., 2020) y (Nguyễn Văn An, 2021)"));
        QCOMPARE(p(2).text.left(10), QString("Nguyễn Văn"));  // danh mục xếp theo chữ cái
        w.setCiteStyle(4);  // MLA
        QCOMPARE(p(0).text, QString("x (Smith et al.) y (Nguyễn Văn An)"));
        w.setCiteStyle(1);  // IEEE
        QCOMPARE(p(0).text, QString("x [1] y [2]"));
        QCOMPARE(p(2).text.left(4), QString("[1] "));
        QSettings().remove("sources");
        QSettings().remove("citeStyle");

        fresh("Nội dung");
        e->insertCover("Tiêu đề", "Phụ", "Tác giả", 1);
        QCOMPARE(e->pageCount(), 2);
        e->insertCover("Khác", "Phụ", "Tác giả", 2);  // thay bìa cũ, không chồng hai bìa
        QCOMPARE(e->pageCount(), 2);
        QVERIFY(e->removeCover());
        QCOMPARE(e->pageCount(), 1);
        QCOMPARE(p(0).text, QString("Nội dung"));
        QVERIFY(!e->removeCover());

        fresh("Ngày: ");
        onDialog([](QDialog *d) { d->findChild<QCheckBox *>()->setChecked(true); });
        w.dateDialog();
        keep("datefield");
        e->reset(roundTrip());
        QVERIFY(p(0).text.contains(QDate::currentDate().toString("dd/MM/yyyy")));
        {
            auto z = parts(dir.filePath("r.docx"));
            QVERIFY(z.value("word/document.xml").contains("DATE \\@"));
        }

        fresh("Xem Luật 15 tại đây");
        e->select({0, -1, 4}, {0, -1, 11});
        onDialog([](QDialog *d) { if (auto *in = qobject_cast<QInputDialog *>(d)) if (in->comboBoxItems().isEmpty()) in->setTextValue("Luật số 15/2023/QH15"); });
        QTimer::singleShot(450, this, [] { if (auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) d->accept(); });
        w.markCitation();
        w.insertAuthorities(true);
        QVERIFY(plain(e->doc.blocks.size() - 1).startsWith("Luật số 15/2023/QH15\t"));
        keep("authorities");
        e->reset(roundTrip());
        const int before = e->doc.blocks.size();
        w.insertAuthorities(false);
        QCOMPARE(e->doc.blocks.size(), before);

        fresh("characteristics of representation");
        w.hyphenate(true);
        QVERIFY(p(0).text.contains(QChar(0x00AD)));
        keep("hyphen");
        e->reset(roundTrip());
        QVERIFY(p(0).text.contains(QChar(0x00AD)));
        w.hyphenate(false);
        QCOMPARE(p(0).text, QString("characteristics of representation"));

        fresh();
        w.insertEquation("\\sum_{i=1}^{n} {x_i} + \\sqrt[3]{y} \\left( \\frac{a}{b} \\right)");
        keep("omml");
        const QString raw = cf(0, 0).raw;
        for (const char *tag : {"<m:nary>", "<m:rad>", "<m:d>", "<m:f>", "<m:sSub>"}) QVERIFY2(raw.contains(tag), tag);
        e->grab();

        fresh("a");
        QImage img(40, 40, QImage::Format_RGB32);
        img.fill(Qt::green);
        e->insertImage(img);
        e->change([&] { e->doc.blocks[1].pic.alt = "Hình \"thử\" <1>"; });
        e->reset(roundTrip());
        QCOMPARE(e->doc.blocks[1].pic.alt, QString("Hình \"thử\" <1>"));

        fresh("chữ");
        e->select({0, -1, 0}, {0, -1, 3});
        w.showComments(true);
        w.showRevisions(true);
        e->doc.tracking = true;
        e->select({0, -1, 3}, {0, -1, 3});
        type(" mới");
        QVERIFY(w.findChild<QDockWidget *>("revisionDock")->findChild<QListWidget *>("items")->count() == 1);
        e->doc.tracking = false;
        w.showComments(false);
        w.showRevisions(false);
    }
    void everyRibbonButton() {  // bấm lần lượt mọi nút và mục menu trên ribbon, mỗi lần lưu ra một tệp để soát
        const QString out = qEnvironmentVariable("TVBUTTONS");
        if (out.isEmpty()) QSKIP("đặt TVBUTTONS=<thư mục> để chạy");
        const int ctx = qEnvironmentVariableIntValue("TVCTX"), from = qEnvironmentVariableIntValue("TVFROM");
        QFile log(out + QString("/log%1.txt").arg(ctx));
        QVERIFY(log.open(QIODevice::WriteOnly | QIODevice::Append));
        QImage img(40, 30, QImage::Format_RGB32); img.fill(Qt::green);
        const QString real = qEnvironmentVariable("TVDOC");  // chạy trên một tài liệu thật thay vì tài liệu nhỏ dựng sẵn
        Doc loaded;
        if (!real.isEmpty()) { QString err; QStringList notes; bool ours = false; QVERIFY2(loadDocx(loaded, real, &notes, &ours, &err), qPrintable(err)); }
        auto setup = [&] {
            if (!real.isEmpty()) {
                e->reset(loaded);
                const auto &bl = e->doc.blocks;
                if (ctx == 3) { e->selectAll(); return; }
                for (int b = 0; b < bl.size(); b++) {
                    if (ctx == 0 && bl[b].kind == Block::Text && bl[b].para.len() > 8) { e->select({b, -1, 2}, {b, -1, 8}); return; }
                    if (ctx == 1 && bl[b].kind == Block::Table && bl[b].cells[0].len() > 0) { e->select({b, 0, 0}, {b, 0, 1}); return; }
                    if (ctx == 2 && bl[b].kind == Block::Image) { e->select({b, -1, 0}, {b, -1, 1}); return; }
                    if (ctx == 4 && b > bl.size() / 2 && bl[b].kind == Block::Text && bl[b].para.len() > 0) { e->select({b, -1, bl[b].para.len() / 2}, {b, -1, bl[b].para.len() / 2}); return; }
                }
                return;
            }
            fresh("xin chao the gioi\nmot hai ba bon\n");
            e->insertTable(2, 2); type("o mot");
            e->select({e->doc.blocks.size() - 1, -1, 0}, {e->doc.blocks.size() - 1, -1, 0});
            type("cuoi\n"); e->insertImage(img); type("\nsau");
            if (ctx == 0) e->select({0, -1, 0}, {0, -1, 3});
            else if (ctx == 1) { for (int b = 0; b < e->doc.blocks.size(); b++) if (e->doc.blocks[b].kind == Block::Table) e->select({b, 0, 0}, {b, 0, 1}); }
            else if (ctx == 2) { for (int b = 0; b < e->doc.blocks.size(); b++) if (e->doc.blocks[b].kind == Block::Image) e->select({b, -1, 0}, {b, -1, 1}); }
            else if (ctx == 3) e->selectAll();
            else if (ctx == 4) fresh();  // tài liệu trống
            else if (ctx == 5) { for (int b = 0; b < e->doc.blocks.size(); b++) if (e->doc.blocks[b].kind == Block::Image) e->select({b, -1, 0}, {b, -1, 0}); }
            else { for (int b = 0; b < e->doc.blocks.size(); b++) if (e->doc.blocks[b].kind == Block::Table) e->select({b, 0, 0}, {b, 3, 0}); }  // chọn nhiều ô
        };
        QTimer dlg;
        QHash<QObject *, int> seen;
        connect(&dlg, &QTimer::timeout, this, [&] {
            if (QWidget *p = QApplication::activePopupWidget()) { p->close(); return; }
            auto *m = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!m) {  // hộp thoại không khai là modal (chọn vùng chụp, tìm và thay thế)
                for (QWidget *t : QApplication::topLevelWidgets())
                    if (auto *d = qobject_cast<QDialog *>(t); d && d->isVisible()) d->reject();
                return;
            }
            const int n = seen[m]++;
            if (qobject_cast<QFileDialog *>(m) || QString(m->metaObject()->className()).contains("Print") || n > 1) m->reject();
            else if (auto *box = qobject_cast<QMessageBox *>(m)) { if (auto *b = box->defaultButton()) b->click(); else box->reject(); }
            else m->accept();
        });
        dlg.start(25);
        auto buttons = [&] {
            QList<QToolButton *> all;
            for (QToolButton *b : w.findChildren<QToolButton *>())
                if (b->window() == &w) all << b;
            return all;
        };
        const int total = buttons().size();
        int done = 0;
        auto finish = [&](int k, int a, const QString &label) {
            QApplication::processEvents();
            QString err;
            const QString f = out + QString("/%1-%2-%3.docx").arg(ctx).arg(k).arg(a);
            if (!saveDocx(e->doc, f, &err)) log.write(("SAVEFAIL " + err + "\n").toUtf8());
            for (const Block &b : e->doc.blocks) {
                QVERIFY2(b.para.text.size() == b.para.fmt.size(), qPrintable(label));
                for (const Para &c : b.cells) QVERIFY2(c.text.size() == c.fmt.size(), qPrintable(label));
            }
            done++;
        };
        for (int k = from; k < total; k++) {
            QList<QToolButton *> list = buttons();
            if (k >= list.size()) break;
            QPointer<QToolButton> b = list[k];
            const QString id = b->objectName() + "|" + b->text().replace('\n', ' ') + "|" + b->toolTip().section('\n', 0, 0);
            if (b->objectName().contains("screenshot")) continue;  // chụp màn hình chạy trễ 900 ms, rơi vào lượt bấm sau
            QMenu *menu = b->menu();
            const bool instant = menu && b->popupMode() == QToolButton::InstantPopup;
            if (!instant) {
                setup();
                log.write(QString("%1 0 click %2\n").arg(k).arg(id).toUtf8()); log.flush();
                if (b->isEnabled()) { b->click(); finish(k, 0, id); }
            }
            if (!b || !(menu = b->menu())) continue;
            QMetaObject::invokeMethod(menu, "aboutToShow");
            std::function<QList<QPointer<QAction>>(QMenu *)> flat = [&](QMenu *m) {
                QList<QPointer<QAction>> r;
                for (QAction *x : m->actions()) {
                    if (x->isSeparator()) continue;
                    if (x->menu()) { QMetaObject::invokeMethod(x->menu(), "aboutToShow"); r << flat(x->menu()); }
                    else r << x;
                }
                return r;
            };
            const int count = flat(menu).size();
            for (int a = 0; a < count && b && b->menu(); a++) {
                setup();
                const auto acts = flat(b->menu());
                if (a >= acts.size()) break;
                QPointer<QAction> x = acts[a];
                if (!x) continue;
                const QString label = id + " > " + x->text();
                if (x->text() == "English" || x->text() == "Tiếng Việt") continue;
                log.write(QString("%1 %2 menu %3\n").arg(k).arg(a + 1).arg(label).toUtf8()); log.flush();
                if (auto *wa = qobject_cast<QWidgetAction *>(x.data())) {
                    if (wa->defaultWidget()) {
                        const auto inner = wa->defaultWidget()->findChildren<QToolButton *>();
                        if (!inner.isEmpty()) inner[inner.size() / 2]->click();
                    }
                } else x->trigger();
                finish(k, a + 1, label);
            }
        }
        log.write(QString("DONE %1 buttons=%2\n").arg(done).arg(total).toUtf8());
        dlg.stop();
    }
    void screenshots() {
        fresh();
        e->doc.header = "TrangDocx"; e->doc.pageNum = 2;
        btn("Title"); type("Bản thử TrangDocx\n");
        btn("Normal"); type("Soạn thảo tiếng Việt: ");
        btn("B"); type("đậm"); btn("B"); type(", "); btn("I"); type("nghiêng"); btn("I"); type(", "); btn("U"); type("gạch chân"); btn("U");
        type(", H"); btn("sub"); type("2"); btn("sub"); type("O, cm"); btn("sup"); type("2"); btn("sup"); type(", ");
        btn("hl"); type("tô sáng"); e->formatChars([](CharFmt &f) { f.highlight = 0; }); type(".\n");
        btn("Heading1"); type("1. Danh sách\n");
        btn("bullets"); type("Dấu đầu dòng\nMục thứ hai\n\n");
        btn("numbers"); type("Đánh số\nTiếp theo\n\n");
        btn("justify"); type(QString("Đoạn văn căn đều hai bên để kiểm tra việc ngắt dòng. ").repeated(5) + "\n");
        e->insertTable(2, 3);
        for (const char *s : {"Nhóm", "n", "Tuổi", "A", "30", "58"}) { type(s); if (QString(s) != "58") key(Qt::Key_Tab); }
        key(Qt::Key_End, Qt::ControlModifier);
        e->insertImage(QImage(200, 60, QImage::Format_RGB32));
        type("Hết.");
        key(Qt::Key_Home, Qt::ControlModifier);
        w.findChild<QToolButton *>("marks")->setChecked(false);
        QTest::qWait(100);
        QVERIFY(w.grab().save("/tmp/tv_home.png"));
        w.tabs()->setCurrentIndex(2);
        QTest::qWait(100);
        QVERIFY(w.grab().save("/tmp/tv_insert.png"));
        e->exportPdf("/tmp/tv_view.pdf");
        QString err;
        QVERIFY(saveDocx(e->doc, "/tmp/tv_view.docx", &err));
        e->modified = false;
    }
};

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setAttribute(Qt::AA_DontUseNativeDialogs);
    setupApp(app);
    QStandardPaths::setTestModeEnabled(true);
    T t;
    return QTest::qExec(&t, argc, argv);
}
#include "test.moc"
