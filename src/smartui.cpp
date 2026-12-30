// Cửa sổ sửa SmartArt: mỗi dòng là một mục, Tab để xuống cấp (giống ngăn Văn bản của Word).
#include "mainwindow.h"
#include "editor.h"
#include "i18n.h"
#include "smartart.h"
#include "chart.h"
#include <QtWidgets>

namespace {
class ListText : public QPlainTextEdit {
protected:
    bool event(QEvent *e) override {
        if (e->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(e)->key() == Qt::Key_Backtab) {
            QTextCursor c = textCursor();
            c.movePosition(QTextCursor::StartOfBlock);
            if (c.block().text().startsWith('\t')) c.deleteChar();
            return true;
        }
        return QPlainTextEdit::event(e);
    }
};
// dòng trống thừa ở cuối do người dùng nhấn Enter thì bỏ; mục trống có sẵn thì giữ
QVector<smartart::Item> itemsOf(const QString &text, int had) {
    QVector<smartart::Item> out;
    for (const QString &line : text.split('\n')) {
        int level = 0;
        while (level < line.size() && line[level] == '\t') level++;
        out.append({level, line.mid(level)});
    }
    while (!out.isEmpty() && out.last().text.isEmpty() && out.last().level == 0 && out.size() > qMax(1, had)) out.removeLast();
    return out;
}
}  // namespace

void MainWindow::editSmartArtDialog() {
    Pos from, to;
    QString raw;
    if (ed->readOnly || !ed->smartArtAt(ed->cur, &from, &to, &raw)) return;
    static const QRegularExpression dm("(<dgm:relIds\\b[^>]*?\\br:dm=\")([^\"]+)(\")"), extent("<wp:extent\\b[^>]*\\bcx=\"(\\d+)\"[^>]*\\bcy=\"(\\d+)\"");
    const auto id = dm.match(raw);
    const auto size = extent.match(raw);
    Doc &d = ed->doc;
    Doc::DiagramPart part;
    if (id.hasMatch() && d.diagrams.contains(id.captured(2))) part = d.diagrams[id.captured(2)];
    else if (id.hasMatch() && d.pkg) {
        const QString rels = QString::fromUtf8(d.pkg->value("word/_rels/document.xml.rels"));
        auto pathOf = [&](const QString &rel) {
            const QString r = QRegularExpression("<Relationship\\b[^>]*\\bId=\"" + QRegularExpression::escape(rel) + "\"[^>]*>").match(rels).captured(0);
            const QString t = QRegularExpression("Target=\"([^\"]+)\"").match(r).captured(1);
            return t.isEmpty() ? QString() : t.startsWith('/') ? t.mid(1) : "word/" + t;
        };
        const QString path = pathOf(id.captured(2));
        part.data = d.pkg->value(path);
        part.source = id.captured(2);
        const auto m = QRegularExpression("dataModelExt\\b[^>]*relId=\"([^\"]+)\"").match(QString::fromUtf8(part.data));
        QString drawing = m.hasMatch() ? pathOf(m.captured(1)) : QString();
        if (drawing.isEmpty()) drawing = QString(path).replace("data", "drawing");
        part.drawing = d.pkg->value(drawing);
    }
    const QVector<smartart::Item> items = smartart::read(part.data);
    if (items.isEmpty()) {
        QMessageBox::information(this, "SmartArt", L("TrangDocx chưa sửa được SmartArt này. Nó vẫn được giữ nguyên khi lưu."));
        return;
    }
    const QSizeF points = size.hasMatch() ? QSizeF(size.captured(1).toDouble() / 12700, size.captured(2).toDouble() / 12700) : QSizeF(432, 252);
    const QByteArray theme = d.pkg ? themeOf(*d.pkg) : QByteArray();

    QDialog dlg(this);
    dlg.setObjectName("smartDialog");
    dlg.setWindowTitle(L("Sửa SmartArt"));
    auto *v = new QVBoxLayout(&dlg);
    auto *hint = new QLabel(L("Mỗi dòng là một mục. Tab để xuống cấp, Shift+Tab để lên cấp. Dấu ↵ là xuống dòng trong cùng một mục."));
    hint->setWordWrap(true);
    v->addWidget(hint);
    auto *row = new QHBoxLayout;
    v->addLayout(row, 1);
    auto *text = new ListText;
    text->setObjectName("smartText");
    text->setTabStopDistance(28);
    QStringList lines;
    for (const auto &it : items) lines << QString(it.level, '\t') + it.text;
    const QString start = lines.join('\n');
    text->setPlainText(start);
    row->addWidget(text, 1);
    auto *preview = new QLabel;
    preview->setMinimumSize(360, 240);
    preview->setAlignment(Qt::AlignCenter);
    preview->setStyleSheet("background:white;border:1px solid #ccc");
    row->addWidget(preview, 1);
    auto *note = new QLabel(L("Đã thêm, bớt hoặc đổi cấp mục: hình được vẽ lại đơn giản, không giống hệt bố cục SmartArt gốc."));
    note->setWordWrap(true);
    v->addWidget(note);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Cancel)->setText(L("Huỷ"));
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    v->addWidget(box);

    const QString key = d.newPartId("S"), drawKey = d.newPartId("W");
    Doc::DiagramPart made;
    bool ok = false;
    auto build = [&] {
        made = part;
        made.drawKey = drawKey;
        bool rebuilt = false;
        ok = smartart::write(made.data, made.drawing, itemsOf(text->toPlainText(), int(items.size())), drawKey, points, &rebuilt);
        note->setVisible(rebuilt);
        box->button(QDialogButtonBox::Ok)->setEnabled(ok);
        const QImage img = ok ? renderSmartArt(made.drawing, theme, points) : QImage();
        preview->setPixmap(img.isNull() ? QPixmap() : QPixmap::fromImage(img.scaled(preview->minimumSize(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    };
    connect(text, &QPlainTextEdit::textChanged, &dlg, build);
    build();
    dlg.resize(820, 460);
    text->setFocus();
    if (dlg.exec() != QDialog::Accepted || !ok || text->toPlainText() == start) return;

    raw.replace(id.capturedStart(2), id.capturedLength(2), key);
    d.diagrams.insert(key, made);
    const QImage img = renderSmartArt(made.drawing, theme, points);
    if (!img.isNull()) d.inlineImages.insert(key, img);
    CharFmt f = d.formats[ed->paraAt(from)->fmt[from.o]];
    f.raw = raw;
    ed->change([&] {
        Para *q = &ed->editPara(from);  // phải lấy qua para() (không const) để tách khỏi bản Ctrl+Z đang dùng chung dữ liệu
        const int index = ed->doc.intern(f);
        for (int i = from.o; i < to.o; i++) q->fmt[i] = index;
        q->touch();
        ed->cur = ed->anc = from;
    });
    ed->setFocus();
}
