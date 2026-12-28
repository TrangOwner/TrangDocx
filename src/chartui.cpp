#include "mainwindow.h"
#include "chart.h"
#include "chartedit.h"
#include "editor.h"
#include "i18n.h"
#include <QtWidgets>

namespace {
// Bảng số liệu: hàng đầu là tên chuỗi, cột đầu là nhãn. Dán được vùng chép từ Excel.
class DataGrid : public QTableWidget {
public:
    using QTableWidget::QTableWidget;
    QString at(int r, int c) const { return item(r, c) ? item(r, c)->text() : QString(); }
    void put(int r, int c, const QString &t) {
        if (!item(r, c)) setItem(r, c, new QTableWidgetItem);
        item(r, c)->setText(t);
    }
    void paste() {
        QString text = QApplication::clipboard()->text();
        if (text.endsWith('\n')) text.chop(1);
        if (text.isEmpty()) return;
        const QStringList lines = text.split('\n');
        const int r0 = qMax(0, currentRow()), c0 = qMax(0, currentColumn());
        for (int r = 0; r < lines.size() && r0 + r < 501; r++) {
            const QStringList cells = QString(lines[r]).remove('\r').split('\t');
            for (int c = 0; c < cells.size() && c0 + c < 27; c++) {
                if (r0 + r >= rowCount()) setRowCount(r0 + r + 1);
                if (c0 + c >= columnCount()) setColumnCount(c0 + c + 1);
                put(r0 + r, c0 + c, cells[c]);
            }
        }
        lock();
    }
    void lock() {  // ô góc trên trái không dùng
        put(0, 0, QString());
        item(0, 0)->setFlags(Qt::NoItemFlags);
        for (int c = 1; c < columnCount(); c++) {
            if (!item(0, c)) put(0, c, QString());
            QFont f = font();
            f.setBold(true);
            item(0, c)->setFont(f);
        }
    }
protected:
    void keyPressEvent(QKeyEvent *e) override {
        if (e->matches(QKeySequence::Paste)) { paste(); return; }
        if (e->key() == Qt::Key_Delete) {
            for (QTableWidgetItem *i : selectedItems()) i->setText(QString());
            return;
        }
        QTableWidget::keyPressEvent(e);
    }
};

// type < 0: sửa biểu đồ có sẵn (không đổi loại)
bool askChart(QWidget *parent, ChartData &d, int *type) {
    QDialog dlg(parent);
    dlg.setObjectName("chartDialog");
    dlg.setWindowTitle(type ? L("Chèn biểu đồ") : L("Sửa số liệu biểu đồ"));
    auto *v = new QVBoxLayout(&dlg);
    auto *form = new QFormLayout;
    auto *kind = new QComboBox;
    if (type) {
        kind->addItems({L("Cột"), L("Thanh ngang"), L("Đường"), L("Vùng"), L("Tròn"), L("Vành khuyên"), L("Phân tán (X, Y)")});
        form->addRow(L("Loại:"), kind);
    }
    auto *title = new QLineEdit(d.title);
    title->setObjectName("chartTitle");
    form->addRow(L("Tiêu đề:"), title);
    v->addLayout(form);
    auto *grid = new DataGrid(int(d.categories.size()) + 1, int(d.names.size()) + 1);
    grid->setObjectName("chartGrid");
    grid->horizontalHeader()->setVisible(false);
    grid->verticalHeader()->setVisible(false);
    grid->horizontalHeader()->setDefaultSectionSize(110);
    for (int r = 0; r < d.categories.size(); r++) grid->put(r + 1, 0, d.categories[r]);
    for (int s = 0; s < d.names.size(); s++) {
        grid->put(0, s + 1, d.names[s]);
        for (int r = 0; r < d.categories.size(); r++) grid->put(r + 1, s + 1, d.values[s].value(r));
    }
    grid->lock();
    v->addWidget(grid, 1);
    auto *bar = new QHBoxLayout;
    auto button = [&](const QString &text, std::function<void()> fn) {
        auto *b = new QPushButton(text);
        b->setAutoDefault(false);
        QObject::connect(b, &QPushButton::clicked, &dlg, fn);
        bar->addWidget(b);
    };
    button(L("Thêm hàng"), [grid] { if (grid->rowCount() < 501) grid->insertRow(grid->currentRow() > 0 ? grid->currentRow() + 1 : grid->rowCount()); });
    button(L("Xoá hàng"), [grid] { if (grid->rowCount() > 2) grid->removeRow(grid->currentRow() > 0 ? grid->currentRow() : grid->rowCount() - 1); });
    if (!d.pie) {
        button(L("Thêm cột"), [grid] { if (grid->columnCount() < 27) { grid->insertColumn(grid->currentColumn() > 0 ? grid->currentColumn() + 1 : grid->columnCount()); grid->lock(); } });
        button(L("Xoá cột"), [grid] { if (grid->columnCount() > 2) grid->removeColumn(grid->currentColumn() > 0 ? grid->currentColumn() : grid->columnCount() - 1); });
    }
    button(L("Dán từ Excel"), [grid] { grid->paste(); });
    bar->addStretch();
    v->addLayout(bar);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Cancel)->setText(L("Huỷ"));
    QObject::connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    v->addWidget(box);
    dlg.resize(620, 440);
    if (dlg.exec() != QDialog::Accepted) return false;
    ChartData out;
    out.scatter = type ? kind->currentIndex() == 6 : d.scatter;
    out.pie = type ? kind->currentIndex() == 4 || kind->currentIndex() == 5 : d.pie;
    out.title = title->text();
    int rows = grid->rowCount();  // bỏ các hàng trống ở cuối
    auto emptyRow = [&](int r) {
        for (int c = 0; c < grid->columnCount(); c++)
            if (!grid->at(r, c).trimmed().isEmpty()) return false;
        return true;
    };
    while (rows > 1 && emptyRow(rows - 1)) rows--;
    for (int r = 1; r < rows; r++) out.categories << grid->at(r, 0);
    for (int c = 1; c < grid->columnCount(); c++) {
        out.names << grid->at(0, c);
        QStringList column;
        for (int r = 1; r < rows; r++) column << grid->at(r, c).trimmed();
        out.values << column;
    }
    if (type) *type = kind->currentIndex();
    d = out;
    return true;
}
QString chartTarget(const Doc &d, const QString &id) {  // đường dẫn phần biểu đồ trong gói gốc
    if (!d.pkg) return {};
    static const QRegularExpression rel("<Relationship\\b[^>]*>"), ident("\\bId=\"([^\"]*)\""), target("\\bTarget=\"([^\"]*)\"");
    const QString xml = QString::fromUtf8(d.pkg->value("word/_rels/document.xml.rels"));
    for (auto it = rel.globalMatch(xml); it.hasNext();) {
        const QString r = it.next().captured(0);
        if (ident.match(r).captured(1) != id) continue;
        const QString t = target.match(r).captured(1);
        return t.startsWith('/') ? t.mid(1) : "word/" + t;
    }
    return {};
}
QSizeF extentOf(const QString &raw) {
    static const QRegularExpression ext("<wp:extent\\b[^>]*\\bcx=\"(\\d+)\"[^>]*\\bcy=\"(\\d+)\"");
    const auto m = ext.match(raw);
    return m.hasMatch() ? QSizeF(m.captured(1).toDouble() / 12700, m.captured(2).toDouble() / 12700) : QSizeF(432, 252);
}
bool usable(const ChartData &d) {
    for (const QStringList &s : d.values)
        for (const QString &v : s) {
            bool ok;
            QString(v).replace(',', '.').toDouble(&ok);
            if (ok) return true;
        }
    return false;
}
}  // namespace

QString MainWindow::addChart(const QByteArray &xml, const QString &source, const QSizeF &sizePt) {
    Doc &d = ed->doc;
    const QString key = d.newPartId("C");
    ChartData data;
    readChartData(xml, data);
    d.charts.insert(key, {xml, chartWorkbook(data), source});
    QByteArray theme = d.pkg ? d.pkg->value("word/theme/theme1.xml") : QByteArray();
    QImage img = renderChart(xml, theme, sizePt);
    if (img.isNull()) {
        img = QImage(400, 240, QImage::Format_RGB32);
        img.fill(QColor(235, 235, 235));
    }
    d.inlineImages.insert(key, img);
    return key;
}

void MainWindow::insertChart() {
    ChartData data;
    data.categories = {L("Nhóm A"), L("Nhóm B"), L("Nhóm C")};
    data.names = {L("Chuỗi 1")};
    data.values = {{"40", "35", "25"}};
    int type = 0;
    if (ed->readOnly || !askChart(this, data, &type)) return;
    if (!usable(data)) { QMessageBox::warning(this, L("Biểu đồ"), L("Cần ít nhất một số.")); return; }
    const QByteArray xml = newChartXml(type, data);
    const QSizeF size(qMin(432.0, ed->doc.page.colW()), 252);
    const QString key = addChart(xml, QString(), size);
    const QString cx = QString::number(qRound64(size.width() * 12700)), cy = QString::number(qRound64(size.height() * 12700));
    const int n = key.mid(6).toInt();
    CharFmt f = ed->currentFmt();
    f.link.clear();
    f.rev.clear();
    f.orig.clear();
    f.raw = QString("<w:r><w:drawing><wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\"><wp:extent cx=\"%1\" cy=\"%2\"/>"
                    "<wp:docPr id=\"%3\" name=\"Chart %3\"/><wp:cNvGraphicFramePr/><a:graphic xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\">"
                    "<a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/chart\"><c:chart xmlns:c=\"http://schemas.openxmlformats.org/drawingml/2006/chart\" "
                    "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" r:id=\"%4\"/></a:graphicData></a:graphic></wp:inline></w:drawing></w:r>")
                .arg(cx, cy).arg(n).arg(key);
    const Para *q = ed->paraAt(ed->cur);
    if (q && !q->text.isEmpty() && !ed->hasSel()) ed->newParagraph();
    insertRuns({{QString(QChar(0x25A3)), f}});
    ed->setFocus();
}

void MainWindow::editChartDialog() {
    Pos from, to;
    QString raw;
    if (ed->readOnly || !ed->chartAt(ed->cur, &from, &to, &raw)) return;
    static const QRegularExpression ref("<c:chart\\b[^>]*\\br:id=\"([^\"]+)\"");
    const QString id = ref.match(raw).captured(1);
    const bool ours = ed->doc.charts.contains(id);
    const QByteArray xml = ours ? ed->doc.charts.value(id).xml : ed->doc.pkg ? ed->doc.pkg->value(chartTarget(ed->doc, id)) : QByteArray();
    ChartData data;
    if (!readChartData(xml, data)) {
        QMessageBox::information(this, L("Biểu đồ"), L("TrangDocx chưa sửa được loại biểu đồ này. Nó vẫn được giữ nguyên khi lưu."));
        return;
    }
    const ChartData before = data;
    if (!askChart(this, data, nullptr)) return;
    if (data.title == before.title && data.categories == before.categories && data.names == before.names && data.values == before.values) return;
    if (!usable(data)) { QMessageBox::warning(this, L("Biểu đồ"), L("Cần ít nhất một số.")); return; }
    const QByteArray made = writeChartData(xml, data);
    if (made.isEmpty()) return;
    const QString key = addChart(made, ours ? ed->doc.charts.value(id).source : id, extentOf(raw));
    CharFmt f = ed->doc.formats[ed->paraAt(from)->fmt[from.o]];
    const QString text = ed->paraAt(from)->text.mid(from.o, to.o - from.o);
    f.raw.replace("r:id=\"" + id + "\"", "r:id=\"" + key + "\"");
    ed->select(from, to);
    insertRuns({{text, f}});
}
