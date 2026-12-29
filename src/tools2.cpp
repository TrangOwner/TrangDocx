// Công cụ đợt 4: công thức OMML, thư viện chèn, kiểm tra trợ năng, ngăn bình luận/duyệt sửa đổi, cước chú, ngắt từ.
#include "mathtex.h"
#include "i18n.h"
#include "mainwindow.h"
#include "ribbon.h"
#include "shapes.h"
#include <QtWidgets>
#include <cmath>
#include <hyphen.h>
#include "paths.h"

namespace {

// ---------- LaTeX rút gọn -> OMML ----------
struct Gallery4 { const char *name, *latex; };

QString headerRowXml(const QString &packed, bool on) {
    QString attrs = packed.section(QChar(1), 0, 0), rest = packed.section(QChar(1), 1);
    rest.remove(QRegularExpression("<w:tblHeader[^>]*/>"));
    if (on) {
        if (rest.contains("<w:trPr/>")) rest.replace("<w:trPr/>", "<w:trPr><w:tblHeader/></w:trPr>");
        else if (rest.contains("</w:trPr>")) rest.replace("</w:trPr>", "<w:tblHeader/></w:trPr>");
        else rest += "<w:trPr><w:tblHeader/></w:trPr>";
    }
    return attrs + QChar(1) + rest;
}

double luminance(QRgb c) {
    auto lin = [](int v) { const double x = v / 255.0; return x <= 0.03928 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(qRed(c)) + 0.7152 * lin(qGreen(c)) + 0.0722 * lin(qBlue(c));
}

// Chọn vùng trên ảnh chụp toàn màn hình
class RegionPicker : public QDialog {
public:
    QImage shot;
    QRect pick;
    QPoint from;
    explicit RegionPicker(const QImage &img) : shot(img) {
        setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
        setCursor(Qt::CrossCursor);
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter g(this);
        g.drawImage(rect(), shot);
        g.fillRect(rect(), QColor(0, 0, 0, 70));
        if (!pick.isEmpty()) {
            g.drawImage(pick, shot, QRectF(pick.x() * double(shot.width()) / width(), pick.y() * double(shot.height()) / height(),
                                           pick.width() * double(shot.width()) / width(), pick.height() * double(shot.height()) / height()).toRect());
            g.setPen(QPen(QColor(0, 120, 215), 2));
            g.drawRect(pick);
        }
    }
    void mousePressEvent(QMouseEvent *e) override { from = e->pos(); pick = {}; update(); }
    void mouseMoveEvent(QMouseEvent *e) override { pick = QRect(from, e->pos()).normalized(); update(); }
    void mouseReleaseEvent(QMouseEvent *) override { if (pick.width() > 3 && pick.height() > 3) accept(); else reject(); }
    void keyPressEvent(QKeyEvent *e) override { if (e->key() == Qt::Key_Escape) reject(); }
};

}  // namespace

// ---------- chèn công thức ----------
void MainWindow::insertEquation(const QString &latex) {
    if (latex.trimmed().isEmpty()) return;
    QString xml = latexToOmml(latex);
    const Para *q = ed->paraAt(ed->cur);
    if (q && q->text.isEmpty() && !ed->hasSel()) xml = "<m:oMathPara>" + xml + "</m:oMathPara>";  // đứng riêng một dòng
    CharFmt f = ed->currentFmt();
    f.link.clear();
    f.rev.clear();
    f.orig.clear();
    f.raw = xml;
    QString shown;
    static const QRegularExpression t("<m:t[^>]*>([^<]*)</m:t>");
    auto it = t.globalMatch(xml);
    while (it.hasNext()) shown += it.next().captured(1);
    shown.replace("&lt;", "<").replace("&gt;", ">").replace("&quot;", "\"").replace("&amp;", "&");
    insertRuns({{shown.isEmpty() ? QString(QChar(0x2211)) : shown, f}});
    ed->setFocus();
}
void MainWindow::fillEquationMenu(QMenu *m) {
    const Gallery4 items[] = {
        {L("Diện tích hình tròn"), "A = \\pi r^2"},
        {L("Định lý Pythagore"), "a^2 + b^2 = c^2"},
        {L("Nghiệm phương trình bậc hai"), "x = \\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}"},
        {L("Nhị thức Newton"), "(x+a)^n = \\sum_{k=0}^{n} {\\left( \\frac{n}{k} \\right) x^k a^{n-k}}"},
        {L("Khai triển Taylor"), "e^x = 1 + \\frac{x}{1!} + \\frac{x^2}{2!} + \\frac{x^3}{3!} + \\cdots"},
        {L("Số trung bình"), "\\bar{x} = \\frac{1}{n} \\sum_{i=1}^{n} {x_i}"},
        {L("Độ lệch chuẩn"), "SD = \\sqrt{\\frac{\\sum_{i=1}^{n} {(x_i - \\bar{x})^2}}{n-1}}"},
        {L("Chỉ số khối cơ thể"), "BMI = \\frac{m}{h^2}"},
        {L("Diện tích da (Mosteller)"), "BSA = \\sqrt{\\frac{h \\times w}{3600}}"},
        {L("Độ nhạy"), "Se = \\frac{TP}{TP + FN} \\times 100"},
    };
    for (const Gallery4 &g : items) m->addAction(g.name, this, [this, latex = QString(g.latex)] { insertEquation(latex); });
    m->addSeparator();
    m->addAction(L("Công thức mới..."), this, [this] { equationDialog(); });
}

// ---------- ký hiệu ----------
void MainWindow::symbolDialog() {
    QDialog d(this);
    d.setWindowTitle(L("Ký hiệu"));
    auto *v = new QVBoxLayout(&d);
    auto *group = new QComboBox;
    const QPair<const char *, QString> sets[] = {
        {L("Toán học"), "±×÷=≠≈≡≤≥<>≪≫∞∑∏∫∮∂∇√∛∝∠⊥∥∈∉∋⊂⊃⊆⊇∪∩∅∀∃∧∨¬→←↔⇒⇔↑↓°′″‰‱¼½¾⅓⅔⅛⅜⅝⅞¹²³⁴ⁿ₀₁₂₃ₙµ"},
        {L("Chữ Hy Lạp"), "αβγδεζηθικλμνξοπρστυφχψωΑΒΓΔΕΖΗΘΙΚΛΜΝΞΟΠΡΣΤΥΦΧΨΩ"},
        {L("Dấu câu"), "–—―‘’‚“”„«»‹›…•·‣§¶†‡※‖¡¿©®™℠℗№"},
        {L("Tiền tệ"), "₫$€£¥¢₩₹₽₱฿₺₴₦₲₵₸₮"},
        {L("Mũi tên và hình"), "←↑→↓↔↕↖↗↘↙⇐⇑⇒⇓⇔➔➜➤▲►▼◄■□▪▫●○◆◇★☆✓✔✗✘☐☑☒♠♣♥♦♪♫"},
        {L("Y học"), "⚕℞♀♂⚥±↑↓→≥≤µ°‰×αβγΔ₂⁺⁻✓✗"},
    };
    for (const auto &s : sets) group->addItem(s.first, s.second);
    v->addWidget(group);
    auto *grid = new QListWidget;
    grid->setViewMode(QListView::IconMode);
    grid->setMovement(QListView::Static);
    grid->setResizeMode(QListView::Adjust);
    grid->setGridSize({34, 34});
    QFont f = grid->font();
    f.setPointSize(14);
    grid->setFont(f);
    v->addWidget(grid);
    auto fill = [grid, group] {
        grid->clear();
        for (const QChar &c : group->currentData().toString()) {
            auto *it = new QListWidgetItem(QString(c), grid);
            it->setTextAlignment(Qt::AlignCenter);
            it->setToolTip(QString("U+%1").arg(uint(c.unicode()), 4, 16, QLatin1Char('0')).toUpper());
        }
    };
    connect(group, &QComboBox::currentIndexChanged, &d, fill);
    fill();
    auto *row = new QHBoxLayout;
    auto *code = new QLineEdit;
    code->setPlaceholderText(L("Mã Unicode, ví dụ 2265"));
    row->addWidget(code);
    auto *ins = new QPushButton(L("Chèn"));
    auto *close = new QPushButton(L("Đóng"));
    row->addWidget(ins);
    row->addWidget(close);
    v->addLayout(row);
    auto put = [this, grid, code] {
        bool ok = false;
        const uint u = code->text().trimmed().toUInt(&ok, 16);
        if (ok && u >= 32 && u <= 0x10FFFF && (u < 0xD800 || u > 0xDFFF) && (u < 0xE000 || u > 0xF8FF)) {
            const char32_t c = u;
            ed->insertText(QString::fromUcs4(&c, 1));
            code->clear();
        } else if (grid->currentItem()) ed->insertText(grid->currentItem()->text());
    };
    connect(ins, &QPushButton::clicked, &d, put);
    connect(grid, &QListWidget::itemDoubleClicked, &d, [this](QListWidgetItem *it) { ed->insertText(it->text()); });
    connect(close, &QPushButton::clicked, &d, &QDialog::reject);
    d.resize(470, 360);
    d.exec();
    ed->setFocus();
}

// ---------- ngày giờ ----------
void MainWindow::dateDialog() {
    const QDateTime now = QDateTime::currentDateTime();
    const QList<QPair<QString, QString>> kinds = {  // định dạng Qt, định dạng trường của Word
        {"dd/MM/yyyy", "dd/MM/yyyy"}, {"d/M/yyyy", "d/M/yyyy"}, {"'Ngày' d 'tháng' M 'năm' yyyy", "'Ngày' d 'tháng' M 'năm' yyyy"},
        {"dddd, d MMMM yyyy", "dddd, d MMMM yyyy"}, {"d MMMM yyyy", "d MMMM yyyy"}, {"MMMM d, yyyy", "MMMM d, yyyy"}, {"MM/dd/yyyy", "MM/dd/yyyy"},
        {"yyyy-MM-dd", "yyyy-MM-dd"}, {"dd-MMM-yy", "dd-MMM-yy"}, {"HH:mm", "HH:mm"}, {"HH:mm:ss", "HH:mm:ss"}, {"dd/MM/yyyy HH:mm", "dd/MM/yyyy HH:mm"},
        {"h:mm AP", "h:mm am/pm"}};
    const QLocale en(QLocale::English);
    QDialog d(this);
    d.setWindowTitle(L("Ngày giờ"));
    auto *v = new QVBoxLayout(&d);
    auto *list = new QListWidget;
    for (const auto &k : kinds) list->addItem(k.first.contains("MMM") || k.first.contains("ddd") || k.first.contains("AP") ? en.toString(now, k.first) : now.toString(k.first));
    list->setCurrentRow(0);
    v->addWidget(list);
    auto *field = new QCheckBox(L("Cập nhật tự động (chèn trường DATE của Word)"));
    v->addWidget(field);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Cancel)->setText(L("Huỷ"));
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(list, &QListWidget::itemDoubleClicked, &d, &QDialog::accept);
    v->addWidget(bb);
    d.resize(360, 380);
    if (!d.exec() || list->currentRow() < 0) return;
    const QString text = list->currentItem()->text();
    if (!field->isChecked()) { ed->insertText(text); ed->setFocus(); return; }
    CharFmt plain = ed->currentFmt();
    plain.link.clear();
    plain.raw.clear();
    auto mark = [&](const QString &xml) { CharFmt f = plain; f.raw = "<w:r>" + xml + "</w:r>"; return qMakePair(QString(TOKEN), f); };
    const QString instr = " DATE \\@ \"" + kinds[list->currentRow()].second.toHtmlEscaped().replace("&#39;", "'") + "\" ";
    insertRuns({mark("<w:fldChar w:fldCharType=\"begin\"/>"), mark("<w:instrText xml:space=\"preserve\">" + instr + "</w:instrText>"),
                mark("<w:fldChar w:fldCharType=\"separate\"/>"), {text, plain}, mark("<w:fldChar w:fldCharType=\"end\"/>")});
    ed->setFocus();
}

// ---------- dòng chữ ký ----------
void MainWindow::signatureDialog() {
    QDialog d(this);
    d.setWindowTitle(L("Dòng chữ ký"));
    auto *f = new QFormLayout(&d);
    auto *name = new QLineEdit, *title = new QLineEdit, *note = new QLineEdit(L("(Ký, ghi rõ họ tên)"));
    auto *align = new QComboBox;
    align->addItems({L("Bên phải"), L("Ở giữa"), L("Bên trái")});
    auto *date = new QCheckBox(L("Thêm dòng ngày tháng"));
    date->setChecked(true);
    f->addRow(L("Họ tên người ký:"), name);
    f->addRow(L("Chức danh:"), title);
    f->addRow(L("Ghi chú:"), note);
    f->addRow(L("Vị trí:"), align);
    f->addRow(date);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Cancel)->setText(L("Huỷ"));
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    f->addRow(bb);
    d.setMinimumWidth(420);
    if (!d.exec()) return;
    const int side = align->currentIndex();
    ed->change([&] {
        QVector<Block> add;
        auto line = [&](const QString &text, bool bold, bool italic) {
            Block b;
            b.para.pf = ed->doc.blocks[ed->cur.b].kind == Block::Text ? ed->doc.blocks[ed->cur.b].para.pf : ParaFmt();
            b.para.pf.list = 0; b.para.pf.numId.clear(); b.para.pf.pStyle.clear(); b.para.pf.pExtra.clear(); b.para.pf.pAttrs.clear();
            b.para.pf.sect.clear(); b.para.pf.bookmark.clear(); b.para.pf.orig.clear(); b.para.pf.style = Normal; b.para.pf.toc = 0;
            b.para.pf.align = 1;
            b.para.pf.after = 0;
            b.para.pf.firstLine = 0;
            const double half = ed->doc.page.textW() / 2;
            b.para.pf.indent = side == 0 ? half : 0;
            b.para.pf.indentRight = side == 2 ? half : 0;
            CharFmt c = ed->doc.formats[0];
            c.bold = bold;
            c.italic = italic;
            const int fmt = ed->doc.intern(c);
            b.para.insert(0, text, fmt);
            b.para.endFmt = fmt;
            add << b;
        };
        if (date->isChecked()) line(QDate::currentDate().toString("'........, ngày' dd 'tháng' MM 'năm' yyyy"), false, true);
        if (!title->text().trimmed().isEmpty()) line(title->text().trimmed().toUpper(), true, false);
        if (!note->text().trimmed().isEmpty()) line(note->text().trimmed(), false, true);
        for (int i = 0; i < 3; i++) line(QString(), false, false);
        line(name->text().trimmed().isEmpty() ? QString("..............................") : name->text().trimmed(), true, false);
        int at = ed->doc.blocks[ed->cur.b].kind == Block::Text && ed->doc.blocks[ed->cur.b].para.text.isEmpty() ? ed->cur.b : ed->cur.b + 1;
        for (const Block &b : std::as_const(add)) ed->doc.blocks.insert(at++, b);
        ed->doc.normalize();
        ed->cur = ed->anc = {at - 1, -1, ed->doc.blocks[at - 1].para.len()};
    });
    ed->setFocus();
}

// ---------- chụp màn hình ----------
void MainWindow::screenshotRegion(bool region) {
    showMinimized();
    QTimer::singleShot(900, this, [this, region] {
        QImage img = QGuiApplication::primaryScreen()->grabWindow(0).toImage();
        showMaximized();
        if (img.isNull() || QGuiApplication::platformName().startsWith("wayland")) {
            QMessageBox::information(this, L("Chụp màn hình"), L("Wayland không cho ứng dụng tự chụp màn hình.\nHãy chụp bằng phím PrtSc rồi dán (Ctrl+V)."));
            return;
        }
        if (region) {
            RegionPicker pick(img);
            pick.showFullScreen();
            if (!pick.exec()) return;
            const double kx = double(img.width()) / pick.width(), ky = double(img.height()) / pick.height();
            img = img.copy(QRectF(pick.pick.x() * kx, pick.pick.y() * ky, pick.pick.width() * kx, pick.pick.height() * ky).toRect());
        }
        ed->insertImage(img);
        ed->setFocus();
    });
}

// ---------- cước chú ----------
// vị trí các dấu cước chú (endnote = false) hoặc chú thích cuối văn bản
static QVector<QPair<Pos, int>> notePositions(const Doc &d, bool endnote) {
    QVector<QPair<Pos, int>> out;
    for (int b = 0; b < d.blocks.size(); b++) {
        const Block &bl = d.blocks[b];
        const int n = bl.kind == Block::Table ? bl.cells.size() : bl.kind == Block::Text ? 1 : 0;
        for (int c = 0; c < n; c++) {
            const Para &p = bl.kind == Block::Table ? bl.cells[c] : bl.para;
            for (int i = 0; i < p.len(); i++) {
                const int id = Doc::noteId(d.formats[p.fmt[i]].raw);
                if (id >= 0 && (id >= Doc::END_NOTE) == endnote) out.append({Pos{b, bl.kind == Block::Table ? c : -1, i}, id});
            }
        }
    }
    return out;
}
void MainWindow::noteStep(int dir, bool endnote) {
    const auto at = notePositions(ed->doc, endnote);
    if (at.isEmpty()) { statusBar()->showMessage(endnote ? L("Tài liệu chưa có chú thích cuối văn bản") : L("Tài liệu chưa có cước chú"), 4000); return; }
    const Pos here = qMin(ed->cur, ed->anc);
    int pick = dir > 0 ? 0 : at.size() - 1;
    if (dir > 0) {
        for (int i = 0; i < at.size(); i++)
            if (here < at[i].first) { pick = i; break; }
    } else {
        for (int i = at.size() - 1; i >= 0; i--)
            if (at[i].first < here) { pick = i; break; }
    }
    ed->select(at[pick].first, at[pick].first);
    ed->setFocus();
    statusBar()->showMessage(ed->doc.notes.value(at[pick].second).left(160), 8000);
}
void MainWindow::showNotes() {
    QDialog d(this);
    d.setWindowTitle(L("Danh sách cước chú"));
    d.resize(520, 380);
    auto *v = new QVBoxLayout(&d);
    auto *list = new QListWidget;
    list->setWordWrap(true);
    v->addWidget(list);
    QVector<QPair<Pos, int>> all = notePositions(ed->doc, false) + notePositions(ed->doc, true);
    auto fill = [&] {
        list->clear();
        int foot = 0, end = 0;
        for (const auto &n : std::as_const(all)) {
            const bool e = n.second >= Doc::END_NOTE;
            list->addItem((e ? QString(L("Cuối văn bản %1: ")).arg(romanNumber(++end)) : QString(L("Cước chú %1: ")).arg(++foot)) + ed->doc.notes.value(n.second));
        }
        if (all.isEmpty()) list->addItem(L("Tài liệu chưa có cước chú"));
    };
    fill();
    auto *row = new QHBoxLayout;
    auto *go = new QPushButton(L("Đi tới")), *edit = new QPushButton(L("Sửa..."));
    row->addStretch();
    row->addWidget(go);
    row->addWidget(edit);
    v->addLayout(row);
    auto jump = [&] {
        const int i = list->currentRow();
        if (i < 0 || i >= all.size()) return;
        d.accept();
        ed->select(all[i].first, all[i].first);
    };
    connect(go, &QPushButton::clicked, &d, jump);
    connect(list, &QListWidget::itemDoubleClicked, &d, jump);
    connect(edit, &QPushButton::clicked, &d, [&] {
        const int i = list->currentRow();
        if (i < 0 || i >= all.size()) return;
        footnoteDialog(all[i].second);
        fill();
    });
    d.exec();
    ed->setFocus();
}

// ---------- trợ năng ----------
void MainWindow::accessibilityDialog() {
    struct Issue { QString text; Pos at; int fix; };  // fix: 1 chữ thay thế, 2 hàng tiêu đề
    auto check = [this] {
        QVector<Issue> out;
        const Doc &d = ed->doc;
        int lastLevel = 0, headings = 0, paras = 0, blank = 0;
        for (int b = 0; b < d.blocks.size(); b++) {
            const Block &bl = d.blocks[b];
            if (bl.kind == Block::Image && bl.pic.shape < 0 && bl.pic.alt.trimmed().isEmpty() )
                out.append({L("Ảnh chưa có chữ thay thế"), {b, -1, 0}, 1});
            if (bl.kind == Block::Table && bl.rows > 1 && !bl.trPr.value(0).contains("<w:tblHeader") && !bl.tblPr.contains("w:firstRow=\"1\""))
                out.append({L("Bảng chưa đánh dấu hàng tiêu đề"), {b, 0, 0}, 2});
            if (bl.kind != Block::Text) continue;
            const Para &p = bl.para;
            paras++;
            const int level = p.pf.style == H1 ? 1 : p.pf.style == H2 ? 2 : p.pf.style == H3 ? 3 : p.pf.style == H4 ? 4 : 0;
            if (level && !p.pf.toc) {
                headings++;
                if (level > lastLevel + 1) out.append({QString(L("Tiêu đề nhảy cấp (cấp %1 ngay sau cấp %2): %3")).arg(level).arg(lastLevel).arg(p.text.left(50)), {b, -1, 0}, 0});
                lastLevel = level;
            }
            if (p.text.trimmed().isEmpty() && !p.pf.hr && p.pf.sect.isEmpty()) {
                if (++blank == 3) out.append({L("Nhiều đoạn trống liền nhau (nên dùng khoảng cách đoạn hoặc ngắt trang)"), {b, -1, 0}, 0});
            } else blank = 0;
            for (int i = 0; i < p.len(); i++) {
                const CharFmt &f = d.formats[p.fmt[i]];
                if (!f.color || f.highlight || p.pf.shading || p.text[i].isSpace() || p.text[i] == TOKEN) continue;
                if (1.05 / (luminance(f.color) + 0.05) < 3) {
                    out.append({QString(L("Chữ khó đọc vì tương phản thấp: %1")).arg(p.text.mid(i, 30)), {b, -1, i}, 0});
                    break;
                }
            }
        }
        if (!headings && paras > 30) out.append({L("Tài liệu dài nhưng chưa dùng kiểu Tiêu đề"), {0, -1, 0}, 0});
        return out;
    };
    QDialog d(this);
    d.setWindowTitle(L("Kiểm tra trợ năng"));
    d.resize(560, 380);
    auto *v = new QVBoxLayout(&d);
    auto *summary = new QLabel;
    v->addWidget(summary);
    auto *list = new QListWidget;
    list->setWordWrap(true);
    v->addWidget(list);
    QVector<Issue> issues;
    auto fill = [&] {
        issues = check();
        list->clear();
        for (const Issue &x : std::as_const(issues)) list->addItem(x.text);
        summary->setText(issues.isEmpty() ? QString(L("Không phát hiện vấn đề trợ năng.")) : QString(L("Phát hiện %1 vấn đề.")).arg(issues.size()));
    };
    fill();
    auto *row = new QHBoxLayout;
    auto *go = new QPushButton(L("Đi tới")), *fix = new QPushButton(L("Sửa...")), *close = new QPushButton(L("Đóng"));
    row->addStretch();
    row->addWidget(go);
    row->addWidget(fix);
    row->addWidget(close);
    v->addLayout(row);
    auto jump = [&] {
        const int i = list->currentRow();
        if (i >= 0 && i < issues.size() && issues[i].at.b < ed->doc.blocks.size()) ed->select(issues[i].at, issues[i].at);
    };
    connect(go, &QPushButton::clicked, &d, jump);
    connect(list, &QListWidget::itemDoubleClicked, &d, jump);
    connect(close, &QPushButton::clicked, &d, &QDialog::accept);
    connect(fix, &QPushButton::clicked, &d, [&] {
        const int i = list->currentRow();
        if (i < 0 || i >= issues.size() || ed->readOnly) return;
        const Issue x = issues[i];
        if (x.fix == 1) {
            bool ok;
            const QString alt = QInputDialog::getMultiLineText(&d, L("Chữ thay thế"), L("Mô tả ảnh cho người không nhìn thấy:"), {}, &ok);
            if (ok && !alt.trimmed().isEmpty()) ed->change([&] { ed->doc.blocks[x.at.b].pic.alt = alt.trimmed(); });
        } else if (x.fix == 2) {
            ed->change([&] {
                Block &t = ed->doc.blocks[x.at.b];
                t.ensureMerge();
                t.trPr[0] = headerRowXml(t.trPr[0], true);
            });
        } else jump();
        fill();
    });
    d.exec();
    ed->setFocus();
}

// ---------- ngăn bình luận, ngăn duyệt sửa đổi ----------
namespace {
struct Mark { Pos a, z; QString head, text; };
QVector<Mark> commentMarks(const Doc &d) {
    QVector<Mark> out;
    QHash<int, int> seen;
    for (int b = 0; b < d.blocks.size(); b++) {
        const Block &bl = d.blocks[b];
        const int n = bl.kind == Block::Table ? bl.cells.size() : bl.kind == Block::Text ? 1 : 0;
        for (int c = 0; c < n; c++) {
            const Para &p = bl.kind == Block::Table ? bl.cells[c] : bl.para;
            const int cell = bl.kind == Block::Table ? c : -1;
            for (int i = 0, j; i < p.len(); i = j) {
                const int id = d.formats[p.fmt[i]].comment;
                for (j = i + 1; j < p.len() && d.formats[p.fmt[j]].comment == id; j++) {}
                if (id <= 0 || id > d.comments.size()) continue;
                if (seen.contains(id)) { out[seen[id]].z = {b, cell, j}; continue; }
                seen.insert(id, out.size());
                out.append({{b, cell, i}, {b, cell, j}, d.comments[id - 1].author, d.comments[id - 1].text + "\n“" + p.text.mid(i, qMin(j - i, 60)).remove(TOKEN) + "”"});
            }
        }
    }
    return out;
}
QVector<Mark> revisionMarks(const Doc &d) {
    QVector<Mark> out;
    for (int b = 0; b < d.blocks.size() && out.size() < 2000; b++) {
        const Block &bl = d.blocks[b];
        const int n = bl.kind == Block::Table ? bl.cells.size() : bl.kind == Block::Text ? 1 : 0;
        for (int c = 0; c < n; c++) {
            const Para &p = bl.kind == Block::Table ? bl.cells[c] : bl.para;
            const int cell = bl.kind == Block::Table ? c : -1;
            for (int i = 0, j; i < p.len(); i = j) {
                const QString r = d.formats[p.fmt[i]].rev;
                for (j = i + 1; j < p.len() && d.formats[p.fmt[j]].rev == r; j++) {}
                if (r.isEmpty()) continue;
                out.append({{b, cell, i}, {b, cell, j},
                            (r.startsWith('d') ? QString(L("Đã xoá")) : QString(L("Đã chèn"))) + " — " + r.section(QChar(1), 1, 1),
                            p.text.mid(i, qMin(j - i, 80)).remove(TOKEN)});
            }
            if (bl.kind == Block::Text && !p.pf.markRev.isEmpty()) {
                const Pos z = b + 1 < d.blocks.size() ? Pos{b + 1, d.blocks[b + 1].kind == Block::Table ? 0 : -1, 0} : Pos{b, cell, p.len()};
                out.append({{b, cell, p.len()}, z,
                            (p.pf.markRev.startsWith('d') ? QString(L("Đã xoá dấu đoạn")) : QString(L("Đã thêm đoạn mới"))) + " — " + p.pf.markRev.section(QChar(1), 1, 1),
                            QString()});
            }
        }
    }
    return out;
}
}  // namespace

QDockWidget *MainWindow::makeDock(bool revisions) {
    auto *dock = new QDockWidget(revisions ? L("Ngăn duyệt sửa đổi") : L("Bình luận"), this);
    dock->setObjectName(revisions ? "revisionDock" : "commentDock");
    dock->setFeatures(QDockWidget::DockWidgetClosable);
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(6, 6, 6, 6);
    auto *count = new QLabel;
    count->setObjectName("count");
    v->addWidget(count);
    auto *list = new QListWidget;
    list->setObjectName("items");
    list->setWordWrap(true);
    list->setSpacing(3);
    v->addWidget(list);
    auto *row = new QHBoxLayout;
    auto button = [&](const QString &t, std::function<void()> fn) {
        auto *b = new QPushButton(t);
        b->setFocusPolicy(Qt::NoFocus);
        row->addWidget(b);
        connect(b, &QPushButton::clicked, this, [fn] { fn(); });
    };
    auto go = [this, list, revisions] {
        const auto marks = revisions ? revisionMarks(ed->doc) : commentMarks(ed->doc);
        const int i = list->currentRow();
        if (i >= 0 && i < marks.size()) ed->select(marks[i].a, marks[i].z);
    };
    if (revisions) {
        auto resolve = [this, go, list](bool accept) {
            if (list->currentRow() < 0) return;
            go();
            ed->resolveHere(accept);
        };
        button(L("Chấp nhận"), [resolve] { resolve(true); });
        button(L("Từ chối"), [resolve] { resolve(false); });
    } else {
        button(L("Thêm mới"), [this] { addComment(); });
        button(L("Xoá"), [this, list] {
            const auto marks = commentMarks(ed->doc);
            const int i = list->currentRow();
            if (i < 0 || i >= marks.size() || ed->readOnly) return;
            ed->select(marks[i].a, marks[i].a);
            const Para *p = ed->paraAt(marks[i].a);
            if (p && marks[i].a.o < p->len()) ed->removeComment(ed->doc.formats[p->fmt[marks[i].a.o]].comment - 1);
        });
    }
    v->addLayout(row);
    connect(list, &QListWidget::itemClicked, this, go);
    dock->setWidget(w);
    dock->setMinimumWidth(250);
    addDockWidget(Qt::RightDockWidgetArea, dock);
    return dock;
}
void MainWindow::refreshDocks() {
    for (QDockWidget *dock : {commentDock, revisionDock}) {
        if (!dock || dock->isHidden()) continue;
        auto *list = dock->findChild<QListWidget *>("items");
        auto *count = dock->findChild<QLabel *>("count");
        const bool revisions = dock == revisionDock;
        const auto marks = revisions ? revisionMarks(ed->doc) : commentMarks(ed->doc);
        QStringList texts;
        for (const Mark &m : marks) texts << m.head + (m.text.isEmpty() ? QString() : "\n" + m.text);
        QStringList old;
        for (int i = 0; i < list->count(); i++) old << list->item(i)->text();
        if (old != texts) {
            const int row = list->currentRow();
            list->clear();
            list->addItems(texts);
            list->setCurrentRow(qMin(row, int(texts.size()) - 1));
        }
        count->setText(revisions ? QString(L("%1 thay đổi")).arg(marks.size()) : QString(L("%1 bình luận")).arg(marks.size()));
    }
}
void MainWindow::showComments(bool on) {
    if (!commentDock && !on) return;
    if (!commentDock) {
        commentDock = makeDock(false);
        connect(commentDock, &QDockWidget::visibilityChanged, this, [this] { syncDockButtons(); });
    }
    commentDock->setVisible(on);
    refreshDocks();
}
void MainWindow::showRevisions(bool on) {
    if (!revisionDock && !on) return;
    if (!revisionDock) {
        revisionDock = makeDock(true);
        connect(revisionDock, &QDockWidget::visibilityChanged, this, [this] { syncDockButtons(); });
    }
    revisionDock->setVisible(on);
    refreshDocks();
}
void MainWindow::syncDockButtons() {
    auto set = [this](const char *name, QDockWidget *dock) {
        for (QToolButton *b : ribbon->findChildren<QToolButton *>(name)) {
            QSignalBlocker block(b);
            b->setChecked(dock && !dock->isHidden());
        }
    };
    set("showcomments", commentDock);
    set("reviewpane", revisionDock);
}

// ---------- chế độ xem ----------
void MainWindow::setViewMode(int mode) {
    if (reading) readMode(false);
    ed->setViewMode(mode);
    syncViewButtons();
}
void MainWindow::syncViewButtons() {
    const char *names[] = {"view_print", "view_web", "view_draft"};
    for (int i = 0; i < 3; i++) {
        for (QToolButton *b : ribbon->findChildren<QToolButton *>(names[i])) { QSignalBlocker block(b); b->setChecked(!reading && ed->viewMode == i); }
        for (QToolButton *b : statusBar()->findChildren<QToolButton *>(names[i])) { QSignalBlocker block(b); b->setChecked(!reading && ed->viewMode == i); }
    }
}

// ---------- ngắt từ ----------
// xoá hết dấu gạch tuỳ chọn, hoặc chèn chúng vào các từ tiếng Anh dài
void MainWindow::hyphenate(bool on) {
    HyphenDict *dict = on ? hnj_hyphen_load(QFile::encodeName(dataFile("hyphen", "hyph_en_US.dic")).constData()) : nullptr;
    if (on && !dict) { QMessageBox::information(this, L("Ngắt từ"), L("Chưa cài từ điển ngắt từ (gói hyphen-en-us).")); return; }
    static const QRegularExpression word("(?<![\\p{L}\\x{AD}])[A-Za-z]{6,60}(?![\\p{L}\\x{AD}])");
    int done = 0;
    ed->change([&] {
        auto apply = [&](Para &p) {
            for (int i = p.len() - 1; i >= 0 && !on; i--)
                if (p.text[i] == QChar(0x00AD)) { p.remove(i, 1); done++; }
            if (!on) return;
            QVector<int> at;
            auto it = word.globalMatch(p.text);
            while (it.hasNext()) {
                const auto m = it.next();
                const QByteArray w = m.captured().toLower().toLatin1();
                QByteArray hyphens(w.size() + 5, 0), out(w.size() * 2 + 5, 0);
                char **rep = nullptr;
                int *pos = nullptr, *cut = nullptr;
                if (hnj_hyphen_hyphenate2(dict, w.constData(), w.size(), hyphens.data(), out.data(), &rep, &pos, &cut)) continue;
                for (int k = 1; k < w.size() - 2; k++)
                    if (hyphens[k] & 1) at << m.capturedStart() + k + 1;
                if (rep) for (int k = 0; k < w.size(); k++) free(rep[k]);
                free(rep); free(pos); free(cut);
            }
            for (int i = at.size() - 1; i >= 0; i--) {
                p.insert(at[i], QString(QChar(0x00AD)), p.fmt[at[i] - 1]);
                done++;
            }
        };
        for (Block &b : ed->doc.blocks) {
            if (b.kind == Block::Text && !b.para.pf.toc) apply(b.para);
            for (Para &p : b.cells) apply(p);
        }
        ed->cur = ed->anc = {ed->cur.b, ed->cur.c, 0};
    });
    if (dict) hnj_hyphen_free(dict);
    statusBar()->showMessage(on ? QString(L("Đã thêm %1 chỗ có thể ngắt từ")).arg(done) : QString(L("Đã bỏ %1 dấu ngắt từ")).arg(done), 5000);
    ed->setFocus();
}

// ---------- bảng căn cứ (Table of Authorities) ----------
void MainWindow::markCitation() {
    bool ok;
    QString text = ed->hasSel() ? QString() : QString();
    if (ed->hasSel()) {
        const Pos a = qMin(ed->cur, ed->anc), z = qMax(ed->cur, ed->anc);
        const Para *p = ed->paraAt(a);
        if (p && a.b == z.b && a.c == z.c) text = p->text.mid(a.o, z.o - a.o);
    }
    text = QInputDialog::getText(this, L("Đánh dấu trích dẫn"), L("Căn cứ (văn bản, điều luật, án lệ):"), QLineEdit::Normal, text.remove(TOKEN).left(200), &ok).trimmed();
    text.remove('"').remove('<').remove('>').remove('&').remove('\\');
    if (!ok || text.isEmpty()) return;
    const QStringList cats{L("Án lệ"), L("Văn bản quy phạm pháp luật"), L("Khác")};
    const QString cat = QInputDialog::getItem(this, L("Đánh dấu trích dẫn"), L("Loại:"), cats, 1, false, &ok);
    if (!ok) return;
    const Pos end = qMax(ed->cur, ed->anc);
    ed->select(end, end);
    CharFmt f = ed->currentFmt();
    f.link.clear();
    f.raw = "<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText xml:space=\"preserve\"> TA \\l \"" + text + "\" \\c " +
            QString::number(cats.indexOf(cat) + 1) + " </w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"end\"/></w:r>";
    insertRuns({{QString(TOKEN), f}});
    statusBar()->showMessage(QString(L("Đã đánh dấu: %1")).arg(text), 4000);
}
bool MainWindow::buildAuthorities(bool create) {
    static const QRegularExpression ta("\\bTA\\s+\\\\l\\s+(?:\"|&quot;)(.*?)(?:\"|&quot;)(?:\\s*\\\\s\\s+(?:\"|&quot;).*?(?:\"|&quot;))?\\s*(?:\\\\c\\s+(\\d+))?");
    QMap<int, QMap<QString, QList<int>>> found;
    for (int b = 0; b < ed->doc.blocks.size(); b++) {
        const Block &bl = ed->doc.blocks[b];
        auto scan = [&](const Para &p) {
            for (int i = 0; i < p.len(); i++) {
                if (p.text[i] != TOKEN) continue;
                const auto m = ta.match(ed->doc.formats[p.fmt[i]].raw);
                if (!m.hasMatch()) continue;
                QList<int> &pages = found[m.captured(2).isEmpty() ? 1 : m.captured(2).toInt()][m.captured(1)];
                const int page = ed->pageOfBlock(b) + 1;
                if (!pages.contains(page)) pages << page;
            }
        };
        if (bl.kind == Block::Text) scan(bl.para);
        for (const Para &p : bl.cells) scan(p);
    }
    if (found.isEmpty()) return false;
    int at = -1;
    for (int b = ed->doc.blocks.size() - 1; b >= 0; b--)
        if (ed->doc.blocks[b].kind == Block::Text && ed->doc.blocks[b].para.pf.bookmark.startsWith("_Toa")) {
            ed->doc.blocks.remove(b);
            at = b;
        }
    if (at < 0 && !create) return true;
    if (at < 0) at = qMin(ed->cur.b + 1, int(ed->doc.blocks.size()));
    int n = 0;
    auto add = [&](const QString &text, bool head) {
        Block b;
        CharFmt c;
        applyStyle(head ? H2 : Normal, b.para.pf, c, ed->doc.theme);
        b.para.pf.bookmark = "_Toa" + QString::number(n++);
        if (!head) {
            b.para.pf.after = 2;
            b.para.pf.tabs = QString::number(ed->doc.page.textW(), 'f', 1) + ",right,dot;";
            b.para.pf.indent = 18;
            b.para.pf.firstLine = -18;
        }
        const int f = ed->doc.intern(c);
        b.para.insert(0, text, f);
        b.para.endFmt = f;
        ed->doc.blocks.insert(at++, b);
    };
    const char *cats[] = {L("Án lệ"), L("Văn bản quy phạm pháp luật"), L("Khác")};
    for (auto cat = found.begin(); cat != found.end(); ++cat) {
        add(cats[qBound(1, cat.key(), 3) - 1], true);
        for (auto it = cat.value().begin(); it != cat.value().end(); ++it) {
            QStringList pages;
            for (int p : std::as_const(it.value())) pages << QString::number(p);
            add(it.key() + "\t" + pages.join(", "), false);
        }
    }
    ed->doc.normalize();
    ed->cur = ed->anc = {qMin(at - 1, int(ed->doc.blocks.size()) - 1), -1, 0};
    return true;
}
void MainWindow::insertAuthorities(bool create) {
    bool any = false;
    ed->change([&] { any = buildAuthorities(create); });
    if (!any) QMessageBox::information(this, L("Bảng căn cứ"), L("Chưa đánh dấu trích dẫn nào."));
    ed->setFocus();
}
