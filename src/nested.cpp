// Sửa bảng lồng: mở riêng bảng đó thành một tài liệu nhỏ (cùng kiểu, cùng ảnh), sửa xong ghép XML trở lại ô.
#include "mainwindow.h"
#include "editor.h"
#include "i18n.h"
#include "zip.h"
#include <QtWidgets>

namespace {
QString readPart(const QString &file, const QString &name) {
    QFile f(file);
    QHash<QString, QByteArray> z;
    if (!f.open(QIODevice::ReadOnly) || !zip::unpack(f.readAll(), z)) return {};
    return QString::fromUtf8(z.value(name));
}
// từ thẻ <w:tbl đầu tiên tới </w:tbl> cuối cùng
QString tables(const QString &xml) {
    static const QRegularExpression open("<w:tbl[\\s>]");
    const int a = xml.indexOf(open), b = xml.lastIndexOf(QLatin1String("</w:tbl>"));
    return a < 0 || b < a ? QString() : xml.mid(a, b + 8 - a);
}
bool makeTableDoc(const Doc &host, const QString &table, const QTemporaryDir &tmp, Doc &out) {
    Doc shell = host;
    shell.password.clear();
    Block only;
    CharFmt f;
    f.raw = "</w:p><!--tv:first-->" + table + "<w:p>";
    only.para.insert(0, QString(QChar(0x25A3)), shell.intern(f));
    shell.blocks = {only};
    const QString first = tmp.filePath("shell.docx"), second = tmp.filePath("table.docx");
    QString err;
    if (!saveDocx(shell, first, &err)) return false;
    QFile in(first);
    QHash<QString, QByteArray> z;
    if (!in.open(QIODevice::ReadOnly) || !zip::unpack(in.readAll(), z)) return false;
    QString xml = QString::fromUtf8(z.value("word/document.xml"));
    const int body = xml.indexOf("<w:body>"), sect = xml.lastIndexOf("<w:sectPr"), end = xml.lastIndexOf("</w:body>");
    const QString inner = tables(xml);
    if (body < 0 || sect < body || end < sect || inner.isEmpty()) return false;
    xml = xml.left(body + 8) + inner + "<w:p/>" + xml.mid(sect);
    z.insert("word/document.xml", xml.toUtf8());
    QList<QPair<QString, QByteArray>> files;
    QStringList names = z.keys();
    names.sort();
    for (const QString &n : std::as_const(names)) files.append({n, z.value(n)});
    QFile o(second);
    if (!o.open(QIODevice::WriteOnly) || o.write(zip::pack(files)) < 0) return false;
    o.close();
    QStringList notes;
    bool ours;
    if (!loadDocx(out, second, &notes, &ours, &err)) return false;
    return !out.blocks.isEmpty() && out.blocks[0].kind == Block::Table;
}
}  // namespace

void MainWindow::editNestedDialog(Editor *host) {
    Pos from, to;
    QString raw;
    if (host->readOnly || !host->nestedAt(host->cur, &from, &to, &raw)) return;
    const QString table = tables(raw);
    QTemporaryDir tmp;
    Doc inner;
    if (table.isEmpty() || !tmp.isValid() || !makeTableDoc(host->doc, table, tmp, inner)) {
        QMessageBox::information(this, L("Bảng lồng"), L("TrangDocx chưa sửa được bảng lồng này. Nó vẫn được giữ nguyên khi lưu."));
        return;
    }
    QDialog dlg(host->window());
    dlg.setObjectName("nestedDialog");
    dlg.setWindowTitle(L("Sửa bảng lồng"));
    auto *v = new QVBoxLayout(&dlg);
    auto *bar = new QToolBar;
    v->addWidget(bar);
    auto *sub = new Editor;
    sub->setObjectName("nestedEditor");
    v->addWidget(sub, 1);
    sub->reset(inner);
    sub->setViewMode(1);
    auto action = [&](const QString &text, const QKeySequence &key, std::function<void()> fn) {
        QAction *a = bar->addAction(text, sub, [fn, sub] { fn(); sub->setFocus(); });
        a->setShortcut(key);
    };
    action(L("Đậm"), QKeySequence::Bold, [sub] { const bool on = !sub->currentFmt().bold; sub->formatChars([on](CharFmt &f) { f.bold = on; }); });
    action(L("Nghiêng"), QKeySequence::Italic, [sub] { const bool on = !sub->currentFmt().italic; sub->formatChars([on](CharFmt &f) { f.italic = on; }); });
    action(L("Gạch chân"), QKeySequence::Underline, [sub] { const bool on = !sub->currentFmt().underline; sub->formatChars([on](CharFmt &f) { f.underline = on; }); });
    action(L("Trái"), QKeySequence("Ctrl+L"), [sub] { sub->formatParas([](ParaFmt &p) { p.align = 0; }); });
    action(L("Giữa"), QKeySequence("Ctrl+E"), [sub] { sub->formatParas([](ParaFmt &p) { p.align = 1; }); });
    action(L("Phải"), QKeySequence("Ctrl+R"), [sub] { sub->formatParas([](ParaFmt &p) { p.align = 2; }); });
    bar->addSeparator();
    const char *ops[] = {L("Thêm hàng"), L("Thêm cột"), L("Xoá hàng"), L("Xoá cột")};
    for (int i = 0; i < 4; i++) action(ops[i], {}, [sub, i] { sub->tableOp(i); });
    action(L("Gộp ô"), {}, [sub] { sub->mergeCells(); });
    action(L("Tách ô"), {}, [sub] { sub->splitCell(); });
    action(L("Ảnh..."), {}, [this, sub] {
        const QString file = QFileDialog::getOpenFileName(this, L("Chèn ảnh"), QDir::homePath(), L("Ảnh (*.png *.jpg *.jpeg *.bmp *.gif)"));
        QFile f(file);
        if (file.isEmpty() || !f.open(QIODevice::ReadOnly) || f.size() > 50000000) return;
        const QByteArray bytes = f.readAll();
        const QString ext = QFileInfo(file).suffix().toLower();
        sub->insertImage(QImage::fromData(bytes), bytes, ext == "jpg" ? QStringLiteral("jpeg") : ext);
    });
    connect(sub, &Editor::editNestedTable, sub, [this, sub] { editNestedDialog(sub); }, Qt::QueuedConnection);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Cancel)->setText(L("Huỷ"));
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    v->addWidget(box);
    dlg.resize(820, 520);
    sub->setFocus();
    if (dlg.exec() != QDialog::Accepted || !sub->modified) return;

    QString err;
    const QString out = tmp.filePath("edited.docx");
    Doc done = sub->doc;
    done.password.clear();
    if (!saveDocx(done, out, &err)) { QMessageBox::warning(this, L("Bảng lồng"), err); return; }
    const QString xml = readPart(out, "word/document.xml");
    QString made = tables(xml.mid(xml.indexOf("<w:body>")));
    // liên kết web được đánh mã lại: mã của bản tạm không có trong tài liệu chính
    const QString rels = readPart(out, "word/_rels/document.xml.rels");
    static const QRegularExpression link("(<w:hyperlink\\b[^>]*?\\br:id=\")([^\"]+)(\")"), target("\\bTarget=\"([^\"]*)\"");
    QHash<QString, QString> renamed;
    QString swapped;
    qsizetype last = 0;
    for (auto it = link.globalMatch(made); it.hasNext();) {
        const auto m = it.next();
        QString &id = renamed[m.captured(2)];
        if (id.isEmpty()) {
            const QRegularExpression rel("<Relationship\\b[^>]*\\bId=\"" + QRegularExpression::escape(m.captured(2)) + "\"[^>]*>");
            QString url = target.match(rel.match(rels).captured(0)).captured(1);
            url.replace("&lt;", "<").replace("&gt;", ">").replace("&quot;", "\"").replace("&apos;", "'").replace("&amp;", "&");
            if (url.isEmpty()) { id = m.captured(2); continue; }
            id = host->doc.newPartId("L");
            host->doc.links.insert(id, url);
        }
        swapped += made.mid(last, m.capturedStart(2) - last) + id;
        last = m.capturedEnd(2);
    }
    made = swapped + made.mid(last);
    // ảnh và biểu đồ thêm trong cửa sổ này đi theo sang tài liệu chính
    for (auto it = done.media.cbegin(); it != done.media.cend(); ++it) host->doc.media.insert(it.key(), it.value());
    for (auto it = done.charts.cbegin(); it != done.charts.cend(); ++it) host->doc.charts.insert(it.key(), it.value());
    for (auto it = done.inlineImages.cbegin(); it != done.inlineImages.cend(); ++it)
        if (!host->doc.inlineImages.contains(it.key())) host->doc.inlineImages.insert(it.key(), it.value());
    CharFmt f = host->doc.formats[host->paraAt(from)->fmt[from.o]];
    const QString before = raw.left(raw.indexOf(table)), after = raw.mid(raw.indexOf(table) + table.size());
    f.raw = made.isEmpty() ? QString() : before + made + after;  // xoá hết bảng thì bỏ luôn
    const QString text = host->paraAt(from)->text.mid(from.o, to.o - from.o);
    host->change([&] {
        Para *q = &host->editPara(from);  // phải lấy qua para() (không const) để tách khỏi bản Ctrl+Z đang dùng chung dữ liệu
        if (f.raw.isEmpty()) q->remove(from.o, to.o - from.o);
        else {
            const int index = host->doc.intern(f);
            for (int i = from.o; i < to.o; i++) q->fmt[i] = index;
            q->touch();  // không có lệnh này thì màn hình vẫn vẽ bảng cũ
        }
        host->cur = host->anc = from;
    });
    host->setFocus();
}
