#include "crypto.h"
#include <QInputDialog>
#include <QStatusBar>
#include <QDialogButtonBox>
#include <QFormLayout>
#include "i18n.h"
#include "mainwindow.h"
#include "shapes.h"
#include "ribbon.h"
#include <QDockWidget>
#include <cmath>
#include <QPrintDialog>
#include <QPrinter>
#include <QScopeGuard>
#include <cmath>

static Theme defaultTheme() {
    Theme t;
    const QVariantList v = QSettings().value("theme").toList();
    if (v.size() == 6) {
        t.body = v[0].toString(); t.head = v[1].toString();
        t.size = qBound(6.0, v[2].toDouble(), 72.0); t.spacing = qBound(0.5, v[3].toDouble(), 3.0);
        t.after = qBound(0.0, v[4].toDouble(), 72.0); t.color = v[5].toUInt();
    }
    return t;
}

MainWindow::~MainWindow() {
    // Khung bên còn báo "ẩn" trong lúc cửa sổ đang bị huỷ; lúc đó các phần của cửa sổ không còn dùng được.
    for (QDockWidget *d : findChildren<QDockWidget *>()) d->disconnect(this);
}
MainWindow::MainWindow() {
    ed = new Editor;
    ed->reset(Doc::withTheme(defaultTheme()));
    connect(ed, &Editor::editShape, this, [this] { editShapeText(); });
    connect(ed, &Editor::editNestedTable, this, [this] { editNestedDialog(ed); }, Qt::QueuedConnection);
    connect(ed, &Editor::editSmartArt, this, [this] { editSmartArtDialog(); }, Qt::QueuedConnection);
    connect(ed, &Editor::editChart, this, [this] { editChartDialog(); }, Qt::QueuedConnection);
    connect(ed, &Editor::editEquation, this, [this] { editEquationDialog(); }, Qt::QueuedConnection);
    autoSave = QSettings().value("autosave").toBool();
    buildUi();

    status = new QLabel;
    statusBar()->addWidget(status);
    zoomSlider = new QSlider(Qt::Horizontal);
    zoomSlider->setRange(50, 200);
    zoomSlider->setValue(100);
    zoomSlider->setFixedWidth(140);
    zoomSlider->setFocusPolicy(Qt::NoFocus);
    auto *zl = new QLabel("100%");
    buildStatusButtons();
    statusBar()->addPermanentWidget(zoomSlider);
    statusBar()->addPermanentWidget(zl);
    connect(zoomSlider, &QSlider::valueChanged, this, [this, zl](int z) { zl->setText(QString::number(z) + "%"); ed->setZoom(z / 100.0); });
    connect(ed, &Editor::zoomRequested, this, [this](int z) { zoomSlider->setValue(z); });  // thanh trượt tự chặn 50–200%

    auto key = [this](const QKeySequence &k, std::function<void()> fn) {
        auto *a = new QAction(this);
        a->setShortcut(k);
        connect(a, &QAction::triggered, this, fn);
        addAction(a);
    };
    key(QKeySequence::New, [this] { newDoc(); });
    key(QKeySequence::Open, [this] { openDialog(); });
    key(QKeySequence::Save, [this] { save(); });
    key(Qt::Key_F12, [this] { saveAs(); });
    key(QKeySequence::Print, [this] { print(); });
    key(QKeySequence::Undo, [this] { ed->undo(); });
    key(QKeySequence("Ctrl+Y"), [this] { ed->redo(); });
    key(QKeySequence("Ctrl+Shift+Z"), [this] { ed->redo(); });
    key(QKeySequence::Copy, [this] { ed->copy(); });
    key(QKeySequence::Cut, [this] { ed->cut(); });
    key(QKeySequence::Paste, [this] { ed->paste(); });
    key(QKeySequence::SelectAll, [this] { ed->selectAll(); });
    key(QKeySequence("Ctrl+B"), [this] { bB->click(); });
    key(QKeySequence("Ctrl+I"), [this] { bI->click(); });
    key(QKeySequence("Ctrl+U"), [this] { bU->click(); });
    key(QKeySequence("Ctrl+L"), [this] { bAl[0]->click(); });
    key(QKeySequence("Ctrl+E"), [this] { bAl[1]->click(); });
    key(QKeySequence("Ctrl+R"), [this] { bAl[2]->click(); });
    key(QKeySequence("Ctrl+J"), [this] { bAl[3]->click(); });
    key(QKeySequence("Ctrl+F"), [this] { findDialog(false); });
    key(QKeySequence("Ctrl+H"), [this] { findDialog(true); });
    key(QKeySequence("Ctrl+K"), [this] { insertLink(); });
    key(Qt::Key_Escape, [this] { if (home && !home->isHidden()) home->hide(); else if (reading) readMode(false); else focusMode(false); });

    connect(ed, &Editor::stateChanged, this, [this] { sync(); });
    connect(ed, &Editor::notice, this, [this](const QString &t) { statusBar()->showMessage(t, 4000); });
    connect(ed, &Editor::headerFooterRequested, this, [this] { headerFooter(); });
    connect(ed, &Editor::editNoteRequested, this, [this](int id) { footnoteDialog(id); });
    key(QKeySequence("Ctrl+Alt+F"), [this] { footnoteDialog(); });
    key(QKeySequence("Ctrl+Alt+D"), [this] { footnoteDialog(-1, true); });
    key(Qt::Key_F9, [this] { ed->updateTocs(); });
    connect(ed, &Editor::released, this, [this] {
        if (!brush || !ed->hasSel()) return;
        brush = false;
        bBrush->setChecked(false);
        ed->formatChars([this](CharFmt &f) {  // chỉ chép kiểu chữ, không đụng liên kết, đối tượng, bình luận...
            const CharFmt keep = f;
            f = brushFmt;
            f.link = keep.link; f.fileLink = keep.fileLink; f.hAttrs = keep.hAttrs; f.raw = keep.raw; f.comment = keep.comment;
            f.sdt = keep.sdt; f.rev = keep.rev; f.cellPara = keep.cellPara;
        });
    });
    auto *saver = new QTimer(this);  // tự lưu: chỉ với tệp của TrangDocx đã có tên
    connect(saver, &QTimer::timeout, this, [this] {
        if (autoSave && ed->modified && !path.isEmpty() && !foreign && !QApplication::activeModalWidget()) save();
    });
    saver->start(20000);
    resize(1280, 800);
    ed->setFocus();
    sync();
}

void MainWindow::editPage(std::function<void(PageSetup &)> fn) {
    PageSetup p = ed->doc.page;
    fn(p);
    ed->setPage(p);
    ed->setFocus();
}
void MainWindow::editTheme(std::function<void(Theme &)> fn) {
    Theme t = ed->doc.theme;
    fn(t);
    ed->applyTheme(t);
    ed->setFocus();
}
void MainWindow::buildStatusButtons() {
    qDeleteAll(statusBar()->findChildren<QToolButton *>(QString(), Qt::FindDirectChildrenOnly));
    struct Spec { const char *icon; QString tip, name; std::function<void()> fn; };
    const QList<Spec> specs = {
        {"statusfocus", L("Tập trung"), "view_focus", [this] { focusMode(true); }},
        {"readmode", L("Chế độ đọc"), "view_read", [this] { readMode(true); }},
        {"printlayout", L("Bố cục trang in"), "view_print", [this] { setViewMode(0); }},
        {"weblayout", L("Chế độ web"), "view_web", [this] { setViewMode(1); }},
    };
    int at = 0;
    for (const Spec &s : specs) {
        auto *b = new QToolButton;
        b->setObjectName(s.name);
        b->setIcon(icon(s.icon));
        b->setIconSize({16, 16});
        b->setToolTip(s.tip);
        b->setAccessibleName(s.tip);
        if (s.name == "view_focus") {
            b->setText(s.tip);
            b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        }
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setCheckable(s.name == "view_print" || s.name == "view_web");
        b->setChecked(s.name == "view_print" ? ed->viewMode == 0 : s.name == "view_web" && ed->viewMode == 1);
        connect(b, &QToolButton::clicked, this, [this, fn = s.fn] { fn(); ed->setFocus(); });
        if (zoomSlider && zoomSlider->parentWidget() == statusBar()) statusBar()->insertPermanentWidget(at++, b);
        else statusBar()->addPermanentWidget(b);
    }
}
void MainWindow::insertCallout(bool sidebar) {
    bool ok;
    const QString t = QInputDialog::getMultiLineText(this, sidebar ? L("Khung bên lề") : L("Khung trích dẫn"), L("Nội dung:"), {}, &ok);
    if (!ok || t.trimmed().isEmpty()) return;
    Picture p = newShape(ShTextBox);
    p.text = t;
    p.fill = sidebar ? 0xffdeeaf6 : 0xfff2f2f2;
    p.line = sidebar ? 0xff2e74b5 : 0xff7f7f7f;
    if (sidebar) { p.w = 160; p.h = 260; p.wrap = 1; p.halign = 2; }
    else { p.w = ed->doc.page.textW() * 0.8; p.h = 80; p.wrap = 2; p.halign = 1; }
    ed->insertFloat(p);
    ed->setFocus();
}
void MainWindow::sync() {
    refreshDocks();
    CharFmt c = ed->currentFmt();
    ParaFmt p = ed->currentPara();
    fontBox->blockSignals(true);
    fontBox->setCurrentIndex(fontBox->findText(c.font, Qt::MatchFixedString));
    fontBox->setEditText(c.font);
    fontBox->blockSignals(false);
    sizeBox->setEditText(QLocale().toString(c.size));
    sizeBox->lineEdit()->setCursorPosition(0);
    fontBox->lineEdit()->setCursorPosition(0);
    bB->setChecked(c.bold); bI->setChecked(c.italic); bU->setChecked(c.underline); bS->setChecked(c.strike);
    bSub->setChecked(c.vert < 0); bSup->setChecked(c.vert > 0);
    bBul->setChecked(p.list == 1); bNum->setChecked(p.list == 2); bMulti->setChecked(p.list == 3);
    for (QToolButton *b : std::as_const(arrange)) b->setEnabled(ed->selectedObject());
    if (c.comment > 0 && c.comment <= ed->doc.comments.size())
        statusBar()->showMessage(L("Bình luận của ") + ed->doc.comments[c.comment - 1].author + ": " + ed->doc.comments[c.comment - 1].text, 6000);
    for (int i = 0; i < 4; i++) bAl[i]->setChecked(p.align == i);
    for (int i = 0; i < StyleCount; i++) bStyle[i]->setChecked(p.style == i);
    ribbon->setTabVisible(tableTab, ed->inTable());
    bTrack->setChecked(ed->doc.tracking);
    bLock->setChecked(ed->doc.protection == "readOnly");
    const double cm = 72 / 2.54;
    const QList<QPair<QDoubleSpinBox *, double>> spins = {{spLeft, p.indent / cm}, {spRight, p.indentRight / cm}, {spBefore, p.before}, {spAfter, p.after}};
    for (const auto &x : spins) {
        x.first->blockSignals(true);
        x.first->setValue(x.second);
        x.first->blockSignals(false);
    }
    const QString name = path.isEmpty() ? QString(L("Tài liệu mới")) : QFileInfo(path).fileName();
    fileName->setText(name + (ed->modified ? QString("  •  ") + L("Chưa lưu") : path.isEmpty() ? QString() : QString("  •  ") + L("Đã lưu")));
    fillNavigation();
    status->setText(QString(L("  %1 trang    %2 từ")).arg(ed->pageCount()).arg(ed->wordCount()));
    setWindowTitle((ed->modified ? "• " : "") + name + " — TrangDocx");
}

// ---------- tệp ----------
bool MainWindow::maybeSave() {
    if (!ed->modified) return true;
    QMessageBox box(QMessageBox::Question, "TrangDocx", L("Lưu thay đổi trước khi đóng?"),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.button(QMessageBox::Save)->setText(L("Lưu"));
    box.button(QMessageBox::Discard)->setText(L("Không lưu"));
    box.button(QMessageBox::Cancel)->setText(L("Huỷ"));
    int r = box.exec();
    if (r == QMessageBox::Save) return save();
    return r == QMessageBox::Discard;
}
QString backupDir() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/backup";
}
// Trước lần ghi đè đầu tiên trong phiên, cất một bản của tệp đang có: lỡ có gì sai vẫn lấy lại được.
static void keepBackup(const QString &path, bool secret) {
    static QSet<QString> done;
    const QFileInfo info(path);
    if (!info.isFile() || done.contains(info.absoluteFilePath()) || info.size() > 200 * 1000 * 1000) return;
    if (secret) {  // tài liệu có mật khẩu: không để lại bản không mã hoá
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly) || f.read(2) == "PK") return;
    }
    QDir dir(backupDir());
    if (!dir.mkpath(".")) return;
    const QString copy = dir.filePath(info.completeBaseName().left(80) + " " + QDateTime::currentDateTime().toString("yyyy-MM-dd HH-mm-ss-zzz") + ".docx");
    if (!QFile::copy(path, copy)) return;
    done << info.absoluteFilePath();
    const QFileInfoList all = dir.entryInfoList({"*.docx"}, QDir::Files, QDir::Time);
    for (int i = 40; i < all.size(); i++) QFile::remove(all[i].absoluteFilePath());  // giữ 40 bản mới nhất
}
bool MainWindow::save() {
    ed->commitTyping();
    if (path.isEmpty() || foreign) return saveAs();
    keepBackup(path, !ed->doc.password.isEmpty());
    QString err;
    if (!saveDocx(ed->doc, path, &err)) { QMessageBox::warning(this, L("Không lưu được"), err); return false; }
    ed->modified = false;
    remember(path);
    sync();
    return true;
}
bool MainWindow::saveAs() {
    QString suggest = path.isEmpty() ? QDir::homePath() + "/Tai lieu.docx" : path;
    if (foreign) suggest = QFileInfo(path).path() + "/" + QFileInfo(path).completeBaseName() + " - TrangDocx.docx";
    QString f = QFileDialog::getSaveFileName(this, L("Lưu thành"), suggest, L("Tài liệu Word (*.docx)"));
    if (f.isEmpty()) return false;
    if (!f.endsWith(".docx", Qt::CaseInsensitive)) f += ".docx";
    if (foreign && QFileInfo(f) == QFileInfo(path) &&
        QMessageBox::warning(this, L("Ghi đè tệp gốc?"),
                             L("Tệp gốc do chương trình khác tạo. Ghi đè có thể làm mất nội dung mà TrangDocx không đọc được."),
                             QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return false;
    path = f;
    foreign = false;
    return save();
}
Theme MainWindow::defaultDocTheme() const { return defaultTheme(); }
void MainWindow::showHome(int page) {
    if (!home) home = new Home(this);
    home->showPage(page);
}
void MainWindow::resizeEvent(QResizeEvent *e) {
    QMainWindow::resizeEvent(e);
    if (home && !home->isHidden()) home->setGeometry(rect());
}
void MainWindow::newFrom(const Doc &d) {
    if (!maybeSave()) return;
    readMode(false);
    path.clear();
    foreign = false;
    ed->reset(d);
    ed->setFocus();
}
void MainWindow::openBackups() {
    QDir().mkpath(backupDir());
    const QString f = QFileDialog::getOpenFileName(this, L("Bản sao lưu"), backupDir(), L("Tài liệu Word (*.docx)"));
    if (!f.isEmpty() && maybeSave()) openFile(f);
}
void MainWindow::openRecent(const QString &file) {
    if (maybeSave()) openFile(file);
}
void MainWindow::newDoc() {
    if (!maybeSave()) return;
    readMode(false);
    path.clear();
    foreign = false;
    ed->reset(Doc::withTheme(defaultTheme()));
}
// .doc, .odt, .rtf, .txt: nhờ LibreOffice (nếu máy có) đổi sang .docx
static QString convertToDocx(const QString &f, QTemporaryDir &tmp) {
    QString soffice = QStandardPaths::findExecutable("soffice");
    if (soffice.isEmpty()) soffice = QStandardPaths::findExecutable("libreoffice");
#ifdef Q_OS_WIN
    if (soffice.isEmpty()) soffice = QStandardPaths::findExecutable("soffice", {qEnvironmentVariable("ProgramFiles") + "/LibreOffice/program"});
#endif
    if (soffice.isEmpty()) return {};
    QProcess p;
    const QString profile = "-env:UserInstallation=" + QUrl::fromLocalFile(tmp.filePath("profile")).toString();
    p.start(soffice, {profile, "--headless", "--convert-to", "docx:MS Word 2007 XML", "--outdir", tmp.path(), QFileInfo(f).absoluteFilePath()});
    if (!p.waitForFinished(60000)) { p.kill(); p.waitForFinished(2000); return {}; }
    const QString out = tmp.filePath(QFileInfo(f).completeBaseName() + ".docx");
    return QFile::exists(out) ? out : QString();
}
bool MainWindow::openFile(const QString &f, bool quiet) {
    Doc d;
    QStringList notes;
    bool ours = false;
    QString err, source = f;
    QTemporaryDir tmp;
    static const QStringList other{"doc", "odt", "rtf", "txt", "dot", "wps"};
    if (other.contains(QFileInfo(f).suffix().toLower())) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        source = convertToDocx(f, tmp);
        QApplication::restoreOverrideCursor();
        if (source.isEmpty()) {
            if (!quiet) QMessageBox::warning(this, L("Không mở được"), L("Mở tệp .doc, .odt, .rtf cần có LibreOffice trên máy (sudo apt install libreoffice-writer)."));
            return false;
        }
    }
    if (!loadAsking(d, source, &notes, &ours, &err, quiet)) {
        if (!quiet && !err.isEmpty()) QMessageBox::warning(this, L("Không mở được"), err);
        return false;
    }
    readMode(false);
    path = f;
    foreign = !ours || source != f || QFileInfo(f).suffix().compare("docx", Qt::CaseInsensitive) != 0;  // .docm, .dotx: lưu thành .docx mới
    ed->reset(d);
    remember(f);
    if (!notes.isEmpty() && !quiet)
        QMessageBox::information(this, L("Lưu ý khi mở tệp"),
                                 L("TrangDocx hiển thị chưa đúng hoặc đơn giản hoá các phần sau:\n• ") + notes.join("\n• ") +
                                     L("\n\nĐoạn không sửa được giữ nguyên khi lưu; đoạn đã sửa có thể mất các phần trên. Tệp gốc không bị thay đổi; khi lưu, chương trình sẽ đề nghị tên mới."));
    return true;
}
bool MainWindow::loadAsking(Doc &d, const QString &file, QStringList *notes, bool *ours, QString *err, bool quiet) {
    QString password;
    for (;;) {
        QApplication::setOverrideCursor(Qt::WaitCursor);  // giải mã chạy 100 000 vòng băm
        const bool ok = loadDocx(d, file, notes, ours, err, password);
        QApplication::restoreOverrideCursor();
        if (ok) return true;
        if (quiet) return false;
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly) || f.size() > 200 * 1024 * 1024 || !offcrypto::isEncrypted(f.readAll())) return false;
        bool entered = false;
        const QString ask = password.isEmpty() ? QString(L("Nhập mật khẩu để mở “%1”:")) : QString(L("Sai mật khẩu. Nhập lại để mở “%1”:"));
        password = QInputDialog::getText(this, L("Mật khẩu"), ask.arg(QFileInfo(file).fileName()), QLineEdit::Password, QString(), &entered);
        if (!entered) { if (err) err->clear(); return false; }
    }
}
void MainWindow::passwordDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle(L("Mật khẩu mở tệp"));
    auto *v = new QVBoxLayout(&dlg);
    auto *note = new QLabel(ed->doc.password.isEmpty()
                                ? L("Đặt mật khẩu để mã hoá tệp khi lưu (AES-256, mở được bằng Word 2010 trở đi).\nQuên mật khẩu thì không lấy lại được nội dung.")
                                : L("Tài liệu đang có mật khẩu. Nhập mật khẩu mới, hoặc để trống cả hai ô để bỏ mật khẩu."));
    note->setWordWrap(true);
    v->addWidget(note);
    auto *form = new QFormLayout;
    auto *a = new QLineEdit, *b = new QLineEdit;
    a->setObjectName("pass1");
    b->setObjectName("pass2");
    a->setEchoMode(QLineEdit::Password);
    b->setEchoMode(QLineEdit::Password);
    a->setMaxLength(255);
    b->setMaxLength(255);
    form->addRow(L("Mật khẩu:"), a);
    form->addRow(L("Nhập lại:"), b);
    v->addLayout(form);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Cancel)->setText(L("Huỷ"));
    v->addWidget(box);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(box, &QDialogButtonBox::accepted, &dlg, [&] {
        if (a->text() != b->text()) QMessageBox::warning(&dlg, L("Mật khẩu"), L("Hai lần nhập không giống nhau."));
        else dlg.accept();
    });
    dlg.resize(420, dlg.sizeHint().height());
    if (dlg.exec() != QDialog::Accepted || a->text() == ed->doc.password) return;
    ed->doc.password = a->text();
    ed->modified = true;
    sync();
    statusBar()->showMessage(ed->doc.password.isEmpty() ? L("Đã bỏ mật khẩu. Lưu tệp để áp dụng.") : L("Đã đặt mật khẩu. Lưu tệp để mã hoá."), 8000);
    if (!ed->doc.password.isEmpty() && !path.isEmpty()) offerToRemoveBackups();
}
// Bản sao lưu cũ của tệp này không mã hoá: hỏi có xoá không.
void MainWindow::offerToRemoveBackups() {
    const QString stem = QFileInfo(path).completeBaseName().left(80);
    const QRegularExpression own("^" + QRegularExpression::escape(stem) + " \\d{4}-\\d\\d-\\d\\d \\d\\d-\\d\\d-\\d\\d-\\d{3}\\.docx$");
    QStringList plain;
    const QFileInfoList all = QDir(backupDir()).entryInfoList({"*.docx"}, QDir::Files);
    for (const QFileInfo &fi : all) {
        QFile f(fi.absoluteFilePath());
        if (own.match(fi.fileName()).hasMatch() && f.open(QIODevice::ReadOnly) && f.read(2) == "PK") plain << fi.absoluteFilePath();
    }
    if (plain.isEmpty()) return;
    if (QMessageBox::question(this, L("Bản sao lưu chưa mã hoá"),
                              QString(L("Còn %1 bản sao lưu cũ của tệp này không có mật khẩu. Xoá luôn?")).arg(plain.size()),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
        for (const QString &f : std::as_const(plain)) QFile::remove(f);
}
void MainWindow::openDialog() {
    if (!maybeSave()) return;
    QString f = QFileDialog::getOpenFileName(this, L("Mở"), path.isEmpty() ? QDir::homePath() : QFileInfo(path).path(), L("Tài liệu (*.docx *.docm *.dotx *.dotm *.doc *.odt *.rtf *.txt)"));
    if (!f.isEmpty()) openFile(f);
}
void MainWindow::print() {
    const int view = ed->viewMode;
    ed->setViewMode(0);  // số trang của hộp thoại in tính theo trang in
    const auto restore = qScopeGuard([this, view] { ed->setViewMode(view); });
    QPrinter pr(QPrinter::HighResolution);
    pr.setFullPage(true);
    QPrintDialog d(&pr, this);
    d.setMinMax(1, ed->pageCount());
    d.setOption(QAbstractPrintDialog::PrintPageRange);
    if (!d.exec()) return;
    int from = pr.printRange() == QPrinter::PageRange ? pr.fromPage() : 1;
    int to = pr.printRange() == QPrinter::PageRange ? pr.toPage() : 0;
    if (!ed->render(pr, pr.resolution(), from, to)) QMessageBox::warning(this, L("In"), L("Không in được."));
}
void MainWindow::exportPdfDialog() {
    QString base = path.isEmpty() ? QDir::homePath() + "/Tai lieu" : QFileInfo(path).path() + "/" + QFileInfo(path).completeBaseName();
    QString f = QFileDialog::getSaveFileName(this, L("Xuất PDF"), base + ".pdf", "PDF (*.pdf)");
    if (f.isEmpty()) return;
    if (!f.endsWith(".pdf", Qt::CaseInsensitive)) f += ".pdf";
    if (!ed->exportPdf(f)) QMessageBox::warning(this, L("Xuất PDF"), L("Không ghi được tệp."));
}
void MainWindow::closeEvent(QCloseEvent *e) {
    if (maybeSave()) e->accept();
    else e->ignore();
}

// ---------- hộp thoại ----------
void MainWindow::findDialog(bool replace) {
    if (!findDlg) {
        findDlg = new QDialog(this);
        findDlg->setWindowTitle(L("Tìm và thay thế"));
        auto *f = new QFormLayout(findDlg);
        findEdit = new QLineEdit;
        replEdit = new QLineEdit;
        auto *cs = new QCheckBox(L("Phân biệt hoa thường"));
        auto *row = new QHBoxLayout;
        auto btn = [&](const QString &t, std::function<void()> fn) {
            auto *b = new QPushButton(t);
            b->setAutoDefault(false);
            connect(b, &QPushButton::clicked, this, fn);
            row->addWidget(b);
            return b;
        };
        auto next = [this, cs] { if (!ed->findNext(findEdit->text(), cs->isChecked())) statusBar()->showMessage(L("Không tìm thấy"), 3000); };
        btn(L("Tìm tiếp"), next);
        btn(L("Thay"), [this, cs] { ed->replaceCurrent(findEdit->text(), replEdit->text(), cs->isChecked()); });
        btn(L("Thay tất cả"), [this, cs] {
            int n = ed->replaceAll(findEdit->text(), replEdit->text(), cs->isChecked());
            QMessageBox::information(findDlg, L("Thay thế"), QString(L("Đã thay %1 chỗ.")).arg(n));
        });
        connect(findEdit, &QLineEdit::returnPressed, this, next);
        f->addRow(L("Tìm:"), findEdit);
        f->addRow(L("Thay bằng:"), replEdit);
        f->addRow(cs);
        f->addRow(row);
    }
    findDlg->show();
    findDlg->raise();
    findDlg->activateWindow();
    (replace && !findEdit->text().isEmpty() ? replEdit : findEdit)->setFocus();
}
void MainWindow::headerFooter() {
    QDialog d(this);
    d.setWindowTitle(L("Đầu trang, cuối trang, số trang"));
    auto *f = new QFormLayout(&d);
    auto *h = new QLineEdit(ed->doc.header), *ft = new QLineEdit(ed->doc.footer);
    auto *pn = new QComboBox;
    pn->addItems({L("Không đánh số"), L("Đầu trang"), L("Cuối trang")});
    pn->setCurrentIndex(ed->doc.pageNum);
    auto *df = new QCheckBox(L("Không hiện ở trang đầu"));
    df->setChecked(ed->doc.diffFirst);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    f->addRow(L("Đầu trang:"), h);
    f->addRow(L("Cuối trang:"), ft);
    f->addRow(L("Số trang:"), pn);
    f->addRow(df);
    f->addRow(bb);
    d.setMinimumWidth(420);
    if (d.exec())
        ed->change([&] { ed->doc.header = h->text(); ed->doc.footer = ft->text(); ed->doc.pageNum = pn->currentIndex(); ed->doc.diffFirst = df->isChecked(); });
}
void MainWindow::insertPicture() {
    QString f = QFileDialog::getOpenFileName(this, L("Chèn hình ảnh"), QDir::homePath(), L("Ảnh (*.png *.jpg *.jpeg *.bmp *.gif *.webp)"));
    if (f.isEmpty()) return;
    QFile file(f);
    if (!file.open(QIODevice::ReadOnly)) return;
    QByteArray bytes = file.readAll();
    QImage img = QImage::fromData(bytes);
    QString ext = QFileInfo(f).suffix().toLower();
    if (ext == "jpg") ext = "jpeg";
    if (!ed->insertImage(img, bytes, ext)) QMessageBox::warning(this, L("Hình ảnh"), L("Không đọc được tệp ảnh này."));
}
void MainWindow::insertShape(int kind) { ed->insertFloat(newShape(kind)); ed->setFocus(); }
void MainWindow::insertTextShape(int kind) {
    bool ok;
    const QString t = QInputDialog::getMultiLineText(this, kind == ShWordArt ? "WordArt" : L("Hộp chữ"), L("Nội dung:"), {}, &ok);
    if (!ok || t.trimmed().isEmpty()) return;
    Picture p = newShape(kind);
    p.text = t;
    ed->insertFloat(p);
    ed->setFocus();
}
void MainWindow::editShapeText() {
    if (!ed->selectedObject() || ed->doc.blocks[ed->cur.b].pic.shape < 0) return;
    bool ok;
    const QString t = QInputDialog::getMultiLineText(this, L("Chữ trong hình"), L("Nội dung:"), ed->doc.blocks[ed->cur.b].pic.text, &ok);
    if (ok) ed->change([&] { ed->doc.blocks[ed->cur.b].pic.text = t; });
}
void MainWindow::insertIcon(uint code) {
    QImage img(160, 160, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    QPainter g(&img);
    g.setRenderHint(QPainter::Antialiasing);
    QFont f("DejaVu Sans");
    f.setPixelSize(130);
    g.setFont(f);
    g.setPen(QColor(40, 40, 40));
    g.drawText(img.rect(), Qt::AlignCenter, QString::fromUcs4(reinterpret_cast<const char32_t *>(&code), 1));
    g.end();
    Picture p;
    p.image = img;
    QBuffer buf;
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    p.bytes = buf.data();
    p.w = p.h = 36;
    p.wrap = 4;
    ed->insertFloat(p);
    ed->setFocus();
}
void MainWindow::screenshot() {
    showMinimized();
    QTimer::singleShot(900, this, [this] {
        const QImage img = QGuiApplication::primaryScreen()->grabWindow(0).toImage();
        showMaximized();
        if (img.isNull() || QGuiApplication::platformName().startsWith("wayland"))
            QMessageBox::information(this, L("Chụp màn hình"), L("Wayland không cho ứng dụng tự chụp màn hình.\nHãy chụp bằng phím PrtSc rồi dán (Ctrl+V)."));
        else ed->insertImage(img);
    });
}
void MainWindow::addComment() {
    if (!ed->hasSel()) { statusBar()->showMessage(L("Bôi đen đoạn chữ cần bình luận trước"), 4000); return; }
    bool ok;
    const QString t = QInputDialog::getMultiLineText(this, L("Bình luận mới"), L("Nội dung:"), {}, &ok);
    const QString who = qEnvironmentVariable("USER", L("Tôi"));
    if (ok) ed->addComment(who, t);
    ed->setFocus();
}
void MainWindow::listComments() {
    QDialog d(this);
    d.setWindowTitle(L("Bình luận"));
    d.resize(480, 320);
    auto *v = new QVBoxLayout(&d);
    auto *list = new QListWidget;
    list->setWordWrap(true);
    auto fill = [&] {
        list->clear();
        for (const Comment &c : ed->doc.comments) list->addItem(c.author + ": " + c.text);
    };
    fill();
    auto *del = new QPushButton(L("Xoá bình luận đang chọn"));
    connect(del, &QPushButton::clicked, &d, [&] { ed->removeComment(list->currentRow()); fill(); });
    v->addWidget(list);
    v->addWidget(del);
    d.exec();
}
// Một dòng chữ sạch để hiện trong danh sách chọn: ô chọn không giữ được ký tự xuống dòng hay dấu giữ chỗ.
static QString listLabel(const QString &s, int max) {
    QString out;
    for (QChar c : s) {
        if (c == TOKEN) continue;
        out += c.category() == QChar::Separator_Line || c.category() == QChar::Separator_Paragraph || c.category() == QChar::Other_Control ? QChar(' ') : c;
    }
    return max < 0 ? out : out.left(max);
}
void MainWindow::crossReference() {
    QStringList names;
    QVector<int> blocks;
    for (int b = 0; b < ed->doc.blocks.size(); b++) {
        const Block &bl = ed->doc.blocks[b];
        if (bl.kind != Block::Text || bl.para.text.trimmed().isEmpty()) continue;
        const int st = bl.para.pf.style;
        if (st == H1 || st == H2 || st == H3 || st == H4 || !bl.para.pf.bookmark.isEmpty()) {
            names << QString("%1. %2").arg(names.size() + 1).arg(listLabel(bl.para.text, 80));
            blocks << b;
        }
    }
    if (names.isEmpty()) { QMessageBox::information(this, L("Tham chiếu chéo"), L("Chưa có tiêu đề hay dấu trang nào.")); return; }
    bool ok;
    const QString pick = QInputDialog::getItem(this, L("Tham chiếu chéo"), L("Tham chiếu tới:"), names, 0, false, &ok);
    if (!ok) return;
    if (names.indexOf(pick) < 0) return;
    const int b = blocks[names.indexOf(pick)];
    if (b >= ed->doc.blocks.size() || ed->doc.blocks[b].kind != Block::Text) return;
    // chỉ lấy phần chữ: dấu giữ chỗ của hình, trường, cước chú không chép theo được
    const QString text = listLabel(ed->doc.blocks[b].para.text, -1);
    QString mark = ed->doc.blocks[b].para.pf.bookmark;
    ed->change([&] {
        if (mark.isEmpty()) {
            mark = "_Ref" + QString::number(QDateTime::currentMSecsSinceEpoch() % 1000000000);
            ed->doc.blocks[b].para.pf.bookmark = mark;
        }
    });
    // Vùng đang chọn được thay bằng tham chiếu; không đổi định dạng của cả vùng rồi mới thay (sẽ phá các đối tượng trong đó).
    if (ed->hasSel()) ed->deleteSelection();
    CharFmt f = ed->currentFmt();
    f.raw.clear();
    f.comment = 0;
    f.hAttrs.clear();
    CharFmt plain = f;
    plain.link.clear();
    f.link = "#" + mark;
    ed->formatChars([f](CharFmt &c) { c = f; });
    ed->insertText(text);
    ed->formatChars([plain](CharFmt &c) { c = plain; });
    ed->setFocus();
}
void MainWindow::listObjects() {
    QStringList names;
    QVector<int> blocks;
    const char *kinds[] = {L("Chữ nhật"), L("Elip"), L("Đường thẳng"), L("Mũi tên"), L("Bo góc"), L("Tam giác"), L("Hình thoi"), L("Ngôi sao"), L("Mũi tên hai đầu"), L("Hộp chữ"), "WordArt"};
    for (int b = 0; b < ed->doc.blocks.size(); b++)
        if (ed->doc.blocks[b].kind == Block::Image) {
            const Picture &p = ed->doc.blocks[b].pic;
            names << QString("%1. %2 %3").arg(names.size() + 1).arg(p.shape < 0 || p.shape > 10 ? L("Ảnh") : kinds[p.shape], listLabel(p.text, 30));
            blocks << b;
        }
    if (names.isEmpty()) { statusBar()->showMessage(L("Tài liệu chưa có ảnh hay hình"), 4000); return; }
    bool ok;
    const QString pick = QInputDialog::getItem(this, L("Danh sách đối tượng"), L("Chọn:"), names, 0, false, &ok);
    if (!ok) return;
    if (names.indexOf(pick) < 0) return;
    const Pos p{blocks[names.indexOf(pick)], -1, 0};
    ed->select(p, p);
    ed->setFocus();
}
void MainWindow::fillQuickParts(QMenu *m) {
    m->clear();
    const QStringList parts = QSettings().value("quickparts").toStringList();
    for (const QString &p : parts)
        m->addAction(p.left(40).replace('\n', ' '), this, [this, p] { ed->insertText(p); ed->setFocus(); });
    if (!parts.isEmpty()) m->addSeparator();
    m->addAction(L("Lưu đoạn đang chọn"), this, [this] {
        if (!ed->hasSel()) { statusBar()->showMessage(L("Bôi đen đoạn chữ cần lưu trước"), 4000); return; }
        ed->copy();
        QStringList all = QSettings().value("quickparts").toStringList();
        all.prepend(QGuiApplication::clipboard()->text());
        QSettings().setValue("quickparts", all.mid(0, 20));
    });
    if (!parts.isEmpty()) m->addAction(L("Xoá hết mục đã lưu"), this, [] { QSettings().remove("quickparts"); });
}
void MainWindow::insertLink() {
    bool ok;
    CharFmt cur = ed->currentFmt();
    QString url = QInputDialog::getText(this, L("Liên kết"), L("Địa chỉ (https://…, mailto:…, hoặc #tên-dấu-trang):"), QLineEdit::Normal,
                                        cur.link.isEmpty() ? "https://" : cur.link, &ok).trimmed();
    if (!ok) return;
    if (url == "https://") url.clear();
    if (!ed->hasSel() && !url.isEmpty()) {
        QString text = url;
        Pos a = ed->cur;
        ed->insertText(text);
        ed->select(a, ed->cur);
    }
    ed->formatChars([url](CharFmt &f) { if (f.raw.isEmpty()) {
        f.link = url; f.fileLink = false; f.hAttrs.clear();
        // ghi màu và gạch chân vào chữ: mở bằng Word vẫn ra dáng liên kết
        if (!url.isEmpty() && !f.color) { f.color = 0xff0563c1; f.underline = true; }
        else if (url.isEmpty() && f.color == 0xff0563c1) { f.color = 0; f.underline = false; }
    } });
}
void MainWindow::insertBookmark() {
    QStringList names;
    for (const Block &b : ed->doc.blocks)
        if (b.kind == Block::Text && !b.para.pf.bookmark.isEmpty()) names << b.para.pf.bookmark;
    bool ok;
    QString n = QInputDialog::getItem(this, L("Dấu trang"), L("Tên mới để đặt tại đoạn này, hoặc chọn tên có sẵn để nhảy tới:"),
                                      QStringList{""} + names, 0, true, &ok).trimmed();
    if (!ok || n.isEmpty()) return;
    n.replace(QRegularExpression("\\s+"), "_");
    if (names.contains(n)) ed->gotoBookmark(n);
    else ed->formatParas([n](ParaFmt &f) { f.bookmark = n; });
}
void MainWindow::cover(int design) {
    QDialog d(this);
    d.setWindowTitle(L("Trang bìa"));
    auto *f = new QFormLayout(&d);
    auto *t = new QLineEdit(L("TIÊU ĐỀ")), *s = new QLineEdit(L("Phụ đề")), *a = new QLineEdit(qEnvironmentVariable("USER"));
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    f->addRow(L("Tiêu đề:"), t); f->addRow(L("Phụ đề:"), s); f->addRow(L("Tác giả:"), a); f->addRow(bb);
    d.setMinimumWidth(380);
    if (d.exec()) ed->insertCover(t->text(), s->text(), a->text(), design);
    ed->setFocus();
}
