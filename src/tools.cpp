// Cài đặt ngôn ngữ, hộp thoại và các lệnh của tab Xem lại, Xem, Trợ giúp.
#include "i18n.h"
#include "mainwindow.h"

static void installLanguage(const QString &code) {
    static QTranslator tr;
    qApp->removeTranslator(&tr);
    setLanguageCode(code);
    QLocale::setDefault(code == "vi" ? QLocale(QLocale::Vietnamese, QLocale::Vietnam) : QLocale(QLocale::English, QLocale::UnitedStates));
    if (code == "vi" && tr.load("qtbase_vi", QLibraryInfo::path(QLibraryInfo::TranslationsPath))) qApp->installTranslator(&tr);
}

void MainWindow::applySavedLanguage() { installLanguage(QSettings().value("language", "en").toString()); }

void MainWindow::setLanguage(const QString &code) {
    QSettings().setValue("language", code);
    installLanguage(code);
    // gom cửa sổ trước: retranslate() xoá vài hộp thoại nên danh sách cũ sẽ có con trỏ chết
    QList<MainWindow *> windows;
    for (QWidget *w : QApplication::topLevelWidgets())
        if (auto *m = qobject_cast<MainWindow *>(w)) windows << m;
    for (MainWindow *m : windows) m->retranslate();
}

void MainWindow::retranslate() {
    const int tab = ribbon->currentIndex();
    const bool nav = navDock && !navDock->isHidden();
    delete navDock;
    navDock = nullptr;
    const bool comments = commentDock && !commentDock->isHidden(), revisions = revisionDock && !revisionDock->isHidden();
    delete commentDock;
    delete revisionDock;
    commentDock = revisionDock = nullptr;
    buildUi();
    buildStatusButtons();
    ribbon->setCurrentIndex(tab);
    if (nav) showNavigation(true);
    if (comments) showComments(true);
    if (revisions) showRevisions(true);
    sync();
    ed->setFocus();
}

static bool askOk(QDialog &d, QFormLayout *f) {
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    f->addRow(bb);
    return d.exec() == QDialog::Accepted;
}

void MainWindow::settingsDialog() {
    QDialog d(this);
    d.setWindowTitle(L("Cài đặt"));
    auto *f = new QFormLayout(&d);
    auto *lang = new QComboBox;
    lang->setObjectName("language");
    lang->addItem("English", "en");
    lang->addItem("Tiếng Việt", "vi");
    lang->setCurrentIndex(lang->findData(language()));
    f->addRow("Language / Ngôn ngữ:", lang);
    if (askOk(d, f) && lang->currentData().toString() != language()) {
        const QString code = lang->currentData().toString();
        // dựng lại giao diện sau khi nút vừa bấm đã xử lý xong
        QTimer::singleShot(0, this, [this, code] { setLanguage(code); });
    }
}

void MainWindow::marginsDialog() {
    const double cm = 72 / 2.54;
    QDialog d(this);
    d.setWindowTitle(L("Lề trang (cm)"));
    auto *f = new QFormLayout(&d);
    const PageSetup &p = ed->doc.page;
    QList<QDoubleSpinBox *> v;
    const char *names[] = {L("Trên:"), L("Dưới:"), L("Trái:"), L("Phải:")};
    const double now[] = {p.top, p.bottom, p.left, p.right};
    for (int i = 0; i < 4; i++) {
        v << new QDoubleSpinBox;
        v[i]->setRange(0, 8);
        v[i]->setSingleStep(0.25);
        v[i]->setValue(now[i] / cm);
        f->addRow(names[i], v[i]);
    }
    if (askOk(d, f)) editPage([&](PageSetup &q) { q.top = v[0]->value() * cm; q.bottom = v[1]->value() * cm; q.left = v[2]->value() * cm; q.right = v[3]->value() * cm; });
}

void MainWindow::fontDialog() {
    const CharFmt c = ed->currentFmt();
    QFont now(c.font);
    now.setPointSizeF(c.size);
    now.setBold(c.bold);
    now.setItalic(c.italic);
    now.setUnderline(c.underline);
    now.setStrikeOut(c.strike);
    bool ok;
    const QFont f = QFontDialog::getFont(&ok, now, this, L("Phông chữ"), QFontDialog::DontUseNativeDialog);
    if (!ok) return;
    ed->formatChars([&](CharFmt &x) {
        if (f.family() != now.family()) x.font = f.family();
        if (f.pointSizeF() > 0) x.size = f.pointSizeF();
        x.bold = f.bold();
        x.italic = f.italic();
        x.underline = f.underline();
        x.strike = f.strikeOut();
    });
}

void MainWindow::paragraphDialog() {
    const double cm = 72 / 2.54;
    const ParaFmt p = ed->currentPara();
    QDialog d(this);
    d.setWindowTitle(L("Đoạn văn"));
    auto *f = new QFormLayout(&d);
    auto *al = new QComboBox;
    al->addItems({L("Căn trái"), L("Căn giữa"), L("Căn phải"), L("Căn đều")});
    al->setCurrentIndex(p.align);
    f->addRow(L("Căn:"), al);
    auto spin = [&](const QString &label, double lo, double hi, double value, const QString &suffix) {
        auto *s = new QDoubleSpinBox;
        s->setRange(lo, hi);
        s->setValue(value);
        s->setSuffix(suffix);
        s->setSingleStep(suffix == " pt" ? 6 : 0.25);
        f->addRow(label, s);
        return s;
    };
    auto *l = spin(L("Trái:"), 0, 12, p.indent / cm, " cm");
    auto *r = spin(L("Phải:"), 0, 12, p.indentRight / cm, " cm");
    auto *first = spin(L("Dòng đầu:"), -6, 12, p.firstLine / cm, " cm");
    auto *before = spin(L("Trước:"), 0, 200, p.before, " pt");
    auto *after = spin(L("Sau:"), 0, 200, p.after, " pt");
    auto *line = spin(L("Giãn dòng"), 0.5, 3, p.spacing, "");
    if (!askOk(d, f)) return;
    // chỉ đổi ô người dùng đã sửa, để vùng chọn nhiều đoạn không bị san bằng
    const double old[] = {p.indent / cm, p.indentRight / cm, p.firstLine / cm, p.before, p.after, p.spacing};
    QDoubleSpinBox *box[] = {l, r, first, before, after, line};
    bool changed[6];
    for (int i = 0; i < 6; i++) changed[i] = qAbs(box[i]->value() - old[i]) > 0.006;
    ed->formatParas([&](ParaFmt &x) {
        if (al->currentIndex() != p.align) x.align = al->currentIndex();
        if (changed[0]) x.indent = l->value() * cm;
        if (changed[1]) x.indentRight = r->value() * cm;
        if (changed[2]) x.firstLine = first->value() * cm;
        if (changed[3]) x.before = before->value();
        if (changed[4]) x.after = after->value();
        if (changed[5]) x.spacing = line->value();
    });
}

void MainWindow::wordCountDialog() {
    int chars = 0, solid = 0, paras = 0;
    auto count = [&](const Para &p) {
        if (p.text.trimmed().isEmpty()) return;
        paras++;
        for (QChar c : p.text) {
            chars++;
            if (!c.isSpace()) solid++;
        }
    };
    for (const Block &b : ed->doc.blocks) {
        if (b.kind == Block::Text) count(b.para);
        for (const Para &p : b.cells) count(p);
    }
    QMessageBox::information(this, L("Đếm từ"),
        QString(L("Số trang: %1\nSố từ: %2\nSố ký tự (không tính khoảng trắng): %3\nSố ký tự (tính khoảng trắng): %4\nSố đoạn: %5"))
            .arg(ed->pageCount()).arg(ed->wordCount()).arg(solid).arg(chars).arg(paras));
}

// vị trí bắt đầu của từng đoạn chữ có bình luận, theo thứ tự trong tài liệu
static QVector<Pos> commentStarts(const Doc &doc) {
    QVector<Pos> out;
    int last = 0;
    auto scan = [&](const Para &p, int b, int c) {
        for (int i = 0; i < p.len(); i++) {
            const int id = doc.formats[p.fmt[i]].comment;
            if (id && id != last) out << Pos{b, c, i};
            last = id;
        }
    };
    for (int b = 0; b < doc.blocks.size(); b++) {
        const Block &bl = doc.blocks[b];
        if (bl.kind == Block::Text) scan(bl.para, b, -1);
        for (int c = 0; c < bl.cells.size(); c++) scan(bl.cells[c], b, c);
    }
    return out;
}

void MainWindow::commentStep(int dir) {
    const QVector<Pos> at = commentStarts(ed->doc);
    if (at.isEmpty()) {
        statusBar()->showMessage(L("Tài liệu chưa có bình luận"), 3000);
        return;
    }
    const Pos here = qMin(ed->cur, ed->anc);
    int pick = dir > 0 ? 0 : at.size() - 1;
    if (dir > 0) {
        for (int i = 0; i < at.size(); i++)
            if (here < at[i]) { pick = i; break; }
    } else {
        for (int i = at.size() - 1; i >= 0; i--)
            if (at[i] < here) { pick = i; break; }
    }
    ed->select(at[pick], at[pick]);
    const Para *p = ed->paraAt(at[pick]);
    const int id = ed->doc.formats[p->fmt[at[pick].o]].comment;
    if (id > 0 && id <= ed->doc.comments.size())
        statusBar()->showMessage(L("Bình luận của ") + ed->doc.comments[id - 1].author + ": " + ed->doc.comments[id - 1].text, 8000);
}

void MainWindow::deleteComment() {
    int id = ed->currentFmt().comment;
    const Pos at = qMin(ed->cur, ed->anc);
    if (const Para *p = ed->paraAt(at); !id && p && at.o < p->len()) id = ed->doc.formats[p->fmt[at.o]].comment;
    if (!id) {
        statusBar()->showMessage(L("Không có bình luận ở con trỏ"), 3000);
        return;
    }
    ed->removeComment(id - 1);
}

void MainWindow::showNavigation(bool on) {
    if (!navDock) {
        if (!on) return;
        navDock = new QDockWidget(L("Khung điều hướng"), this);
        navDock->setFeatures(QDockWidget::NoDockWidgetFeatures);
        navList = new QListWidget;
        navList->setObjectName("navlist");
        navList->setFocusPolicy(Qt::NoFocus);
        navDock->setWidget(navList);
        navDock->setMinimumWidth(220);
        addDockWidget(Qt::LeftDockWidgetArea, navDock);
        connect(navList, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) {
            const int b = it->data(Qt::UserRole).toInt();
            if (b >= 0 && b < ed->doc.blocks.size()) ed->select({b, -1, 0}, {b, -1, 0});
            ed->setFocus();
        });
    }
    navDock->setVisible(on);
    fillNavigation();
}

void MainWindow::fillNavigation() {
    if (!navDock || navDock->isHidden()) return;
    QList<QPair<int, QString>> items;
    for (int b = 0; b < ed->doc.blocks.size(); b++) {
        const Block &bl = ed->doc.blocks[b];
        if (bl.kind != Block::Text || bl.para.text.trimmed().isEmpty()) continue;
        const int s = bl.para.pf.style;
        const int level = s == H1 ? 0 : s == H2 ? 1 : s == H3 ? 2 : s == H4 ? 3 : -1;
        if (level >= 0) items << qMakePair(b, QString(level * 3, ' ') + bl.para.text.left(120));
    }
    bool same = navList->count() == items.size();
    for (int i = 0; same && i < items.size(); i++)
        same = navList->item(i)->data(Qt::UserRole).toInt() == items[i].first && navList->item(i)->text() == items[i].second;
    if (same) return;
    navList->clear();
    for (const auto &x : items) {
        auto *it = new QListWidgetItem(x.second, navList);
        it->setData(Qt::UserRole, x.first);
    }
}

void MainWindow::fitPage(bool width) {
    const PageSetup &p = ed->doc.page;
    const QSize v = ed->viewport()->size();
    double z = (v.width() - 40) / (p.w * 96 / 72);
    if (!width) z = qMin(z, (v.height() - 24) / (p.h * 96 / 72));
    zoomSlider->setValue(qRound(z * 100));
}

void MainWindow::focusMode(bool on) {
    if (on == focused) return;
    focused = on;
    titleBar->setVisible(!on);
    ribbon->setVisible(!on);
    statusBar()->setVisible(!on);
    if (on) {
        wasMaximized = isMaximized();
        showFullScreen();
    } else if (wasMaximized) showMaximized();
    else showNormal();
}

void MainWindow::shortcutsDialog() {
    const QList<QPair<QString, const char *>> keys = {
        {"Ctrl+N", L("Mới")}, {"Ctrl+O", L("Mở")}, {"Ctrl+S", L("Lưu")}, {"F12", L("Lưu thành")}, {"Ctrl+P", L("In")},
        {"Ctrl+Z / Ctrl+Y", L("Hoàn tác / Làm lại")}, {"Ctrl+X / C / V", L("Cắt / Sao chép / Dán")}, {"Ctrl+A", L("Chọn tất cả")},
        {"Ctrl+B / I / U", L("Đậm / Nghiêng / Gạch chân")}, {"Ctrl+L / E / R / J", L("Căn trái / giữa / phải / đều")},
        {"Ctrl+F / H", L("Tìm / Thay thế")}, {"Ctrl+K", L("Liên kết")}, {"Esc", L("Thoát chế độ tập trung")}};
    QString html = "<table cellpadding=4>";
    for (const auto &k : keys) html += "<tr><td><b>" + k.first + "</b></td><td>" + QString(k.second) + "</td></tr>";
    QMessageBox::information(this, L("Phím tắt"), html + "</table>");
}

void MainWindow::about() {
    QMessageBox::information(this, L("Giới thiệu"), QString(L("TrangDocx %1\nTrình soạn thảo .docx gọn nhẹ, viết bằng C++ và Qt.")).arg(TV_VERSION));
}
