// Ribbon bo tròn kiểu Word: nút, nhóm, các tab, thanh tiêu đề.
#include "i18n.h"
#include "mainwindow.h"
#include "ribbon.h"
#include "shapes.h"

namespace {

const char *STYLE = R"(
QMainWindow, QWidget#top { background:#f3f3f3; }
QTabWidget#ribbon::pane { border:1px solid #d1d1d1; border-radius:8px; background:white; margin:0 8px 6px 8px; top:2px; }
QTabWidget#ribbon QTabBar { background:transparent; }
QTabWidget#ribbon QTabBar::tab { padding:4px 11px; margin:0 1px; border:0; border-bottom:3px solid transparent; background:transparent; color:#242424; }
QTabWidget#ribbon QTabBar::tab:first { margin-left:10px; }
QTabWidget#ribbon QTabBar::tab:hover { background:#e8e8e8; border-radius:4px; }
QTabWidget#ribbon QTabBar::tab:selected { font-weight:bold; border-bottom:3px solid #185abd; }
QTabWidget#ribbon QScrollArea, QTabWidget#ribbon QScrollArea > QWidget > QWidget { background:transparent; }
QTabWidget#ribbon QToolButton { border:1px solid transparent; border-radius:4px; background:transparent; color:#242424; font-size:11px; }
QTabWidget#ribbon QToolButton:hover { background:#ebebeb; }
QTabWidget#ribbon QToolButton:pressed, QTabWidget#ribbon QToolButton:checked { background:#d6d6d6; }
QTabWidget#ribbon QToolButton:disabled { color:#a6a6a6; }
QTabWidget#ribbon QToolButton::menu-indicator { image:none; width:0; }
QTabWidget#ribbon QToolButton[popupMode="1"] { padding-right:11px; }
QTabWidget#ribbon QToolButton[popupMode="1"]::menu-button { border:0; width:11px; background:transparent; }
QTabWidget#ribbon QToolButton[popupMode="1"]::menu-arrow { image:url(:/none); width:7px; height:7px; }
QTabWidget#ribbon QScrollBar:horizontal { height:7px; background:transparent; margin:0 8px; }
QTabWidget#ribbon QScrollBar::handle:horizontal { background:#c4c4c4; border-radius:3px; min-width:40px; }
QTabWidget#ribbon QScrollBar::add-line:horizontal, QTabWidget#ribbon QScrollBar::sub-line:horizontal { width:0; }
QTabWidget#ribbon QScrollBar::add-page:horizontal, QTabWidget#ribbon QScrollBar::sub-page:horizontal { background:transparent; }
QTabWidget#ribbon QLabel { font-size:11px; color:#424242; background:transparent; }
QComboBox, QSpinBox, QDoubleSpinBox, QLineEdit, QPlainTextEdit { border:1px solid #c8c8c8; border-radius:4px; background:white; color:#242424; selection-background-color:#cfe3fc; selection-color:#000; }
QComboBox, QSpinBox, QDoubleSpinBox, QLineEdit { padding:1px 6px; min-height:20px; }
QComboBox:hover, QSpinBox:hover, QDoubleSpinBox:hover, QLineEdit:hover { border-color:#8a8a8a; }
QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QLineEdit:focus, QPlainTextEdit:focus { border-color:#185abd; }
QComboBox { padding:1px 0 1px 5px; }
QComboBox QLineEdit, QSpinBox QLineEdit, QDoubleSpinBox QLineEdit { border:0; padding:0; min-height:0; background:transparent; }
QComboBox::drop-down { subcontrol-origin:border; subcontrol-position:center right; width:18px; border:0; background:transparent; }
QComboBox::down-arrow { image:url(:/chevdown); width:10px; height:10px; }
QComboBox QAbstractItemView { border:1px solid #d1d1d1; background:white; padding:3px; outline:0; selection-background-color:#e5e5e5; selection-color:#000; }
QSpinBox, QDoubleSpinBox { padding-right:18px; }
QSpinBox::up-button, QDoubleSpinBox::up-button { subcontrol-origin:border; subcontrol-position:top right; width:17px; border:0; background:transparent; margin:1px 1px 0 0; }
QSpinBox::down-button, QDoubleSpinBox::down-button { subcontrol-origin:border; subcontrol-position:bottom right; width:17px; border:0; background:transparent; margin:0 1px 1px 0; }
QSpinBox::up-button:hover, QDoubleSpinBox::up-button:hover, QSpinBox::down-button:hover, QDoubleSpinBox::down-button:hover { background:#e5e5e5; }
QSpinBox::up-arrow, QDoubleSpinBox::up-arrow { image:url(:/chevup); width:8px; height:8px; }
QSpinBox::down-arrow, QDoubleSpinBox::down-arrow { image:url(:/chevdown); width:8px; height:8px; }
QMenu { background:white; border:1px solid #d1d1d1; padding:4px; }
QMenu::item { padding:5px 26px 5px 26px; border-radius:4px; color:#242424; }
QMenu::item:selected { background:#ebebeb; }
QMenu::item:disabled { color:#a6a6a6; }
QMenu::separator { height:1px; background:#e0e0e0; margin:4px 6px; }
QMenu::indicator { width:12px; height:12px; left:8px; }
QMenu::right-arrow { image:url(:/chevright); width:10px; height:10px; right:6px; }
QScrollBar:vertical { width:11px; background:transparent; margin:0; }
QScrollBar:horizontal { height:11px; background:transparent; margin:0; }
QScrollBar::handle { background:#c4c4c4; border-radius:3px; margin:2px; }
QScrollBar::handle:vertical { min-height:36px; }
QScrollBar::handle:horizontal { min-width:36px; }
QScrollBar::handle:hover { background:#9e9e9e; }
QScrollBar::add-line, QScrollBar::sub-line { width:0; height:0; }
QScrollBar::add-page, QScrollBar::sub-page { background:transparent; }
QPushButton { border:1px solid #c8c8c8; border-radius:4px; background:white; padding:4px 16px; min-height:18px; color:#242424; }
QPushButton:hover { background:#f0f0f0; }
QPushButton:default { background:#185abd; border-color:#185abd; color:white; }
QSlider::groove:horizontal { height:3px; background:#c4c4c4; border-radius:1px; }
QSlider::handle:horizontal { width:10px; height:10px; margin:-4px 0; border-radius:5px; background:#605e5c; }
QToolButton#gallery { border:1px solid #e1e1e1; border-radius:4px; background:white; }
QTabWidget#ribbon QToolButton#top, QToolButton#top { border:1px solid #c7c7c7; border-radius:5px; background:white; padding:3px 10px; }
QTabWidget#ribbon QToolButton#top:hover { background:#ebebeb; }
QTabWidget#ribbon QToolButton#share, QToolButton#share { border:1px solid #185abd; border-radius:5px; background:#185abd; color:white; padding:3px 12px; font-size:12px; }
QToolButton#top::menu-indicator, QToolButton#share::menu-indicator { image:none; width:0; }
QLineEdit#search { border:1px solid #c7c7c7; border-radius:11px; background:white; padding:4px 14px; }
QToolButton#quick { border:1px solid transparent; border-radius:4px; }
QToolButton#quick:hover { background:#e5e5e5; }
)";

QString wrapLabel(QString t) {  // nhãn dài của nút lớn xuống hai dòng như Word
    if (t.size() <= 9) return t;
    int best = -1;
    for (int i = 0; i < t.size(); i++)
        if (t[i] == ' ' && (best < 0 || qAbs(i - t.size() / 2) < qAbs(best - t.size() / 2))) best = i;
    if (best >= 0) t[best] = '\n';
    return t;
}

QToolButton *button(const QString &kind, const QString &tip, QColor bar = {}) {
    auto *b = new QToolButton;
    b->setIcon(icon(kind, bar));
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    b->setObjectName(kind);
    b->setFocusPolicy(Qt::NoFocus);
    b->setIconSize({18, 18});
    b->setFixedSize(26, 24);
    return b;
}
// Nút lớn: biểu tượng trên, chữ dưới
QToolButton *big(const QString &kind, const QString &text, const QString &name = {}) {
    auto *b = button(kind, text);
    if (!name.isEmpty()) b->setObjectName(name);
    b->setText(wrapLabel(text).replace("&", "&&"));
    b->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    b->setIconSize({32, 32});
    b->setMinimumSize(0, 0);
    b->setMaximumSize(160, 76);
    b->setMinimumHeight(74);
    b->setMinimumWidth(40);
    return b;
}
// Nút nhỏ: biểu tượng + chữ, xếp 3 hàng
QToolButton *small(const QString &kind, const QString &text, const QString &name = {}) {
    auto *b = button(kind, text);
    if (!name.isEmpty()) b->setObjectName(name);
    b->setText(QString(text).replace("&", "&&"));
    b->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setIconSize({16, 16});
    b->setMinimumSize(0, 24);
    b->setMaximumSize(230, 24);
    return b;
}
QMenu *dropMenu(QToolButton *b) {
    auto *m = new QMenu(b);
    b->setMenu(m);
    b->setPopupMode(QToolButton::InstantPopup);
    if (b->toolButtonStyle() == Qt::ToolButtonTextUnderIcon || b->toolButtonStyle() == Qt::ToolButtonTextBesideIcon) b->setText(b->text() + " ▾");
    return m;
}

using Rows = QList<QList<QWidget *>>;

// Một nhóm trên ribbon: các hàng nút, tên nhóm ở dưới, nút mở hộp thoại ở góc
QWidget *group(QHBoxLayout *tab, const QString &name, const Rows &rowList, QToolButton *launcher = nullptr) {
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(3, 3, 3, 1);
    v->setSpacing(1);
    for (const auto &row : rowList) {
        auto *h = new QHBoxLayout;
        h->setSpacing(1);
        for (QWidget *x : row) h->addWidget(x, 0, Qt::AlignTop);
        h->addStretch();
        v->addLayout(h);
    }
    v->addStretch();
    auto *foot = new QHBoxLayout;
    foot->setSpacing(0);
    auto *l = new QLabel(name);
    l->setAlignment(Qt::AlignCenter);
    l->setFixedHeight(15);
    foot->addWidget(l, 1);
    if (launcher) {
        launcher->setFixedSize(14, 14);
        launcher->setIconSize({9, 9});
        foot->addWidget(launcher);
    }
    v->addLayout(foot);
    w->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);  // nhóm ôm sát nút, chỗ thừa dồn về bên phải
    tab->addWidget(w);
    auto *sep = new QFrame;
    sep->setFixedWidth(1);
    sep->setStyleSheet("background:#e0e0e0;margin:6px 0");
    tab->addWidget(sep);
    return w;
}

// Cột "biểu tượng · nhãn · ô số" thẳng hàng như nhóm Thụt lề / Khoảng cách của Word
struct Field { const char *icon; QString text; QWidget *box; };
QWidget *fieldGrid(const QList<Field> &fields) {
    auto *w = new QWidget;
    auto *g = new QGridLayout(w);
    g->setContentsMargins(2, 4, 2, 0);
    g->setHorizontalSpacing(4);
    g->setVerticalSpacing(6);
    for (int r = 0; r < fields.size(); r++) {
        auto *pic = new QLabel;
        pic->setPixmap(icon(fields[r].icon).pixmap(16, 16));
        g->addWidget(pic, r, 0);
        g->addWidget(new QLabel(fields[r].text), r, 1);
        g->addWidget(fields[r].box, r, 2);
    }
    return w;
}

// Trang của một tab: hàng ngang các nhóm, cuộn được khi cửa sổ hẹp
struct Page {
    QScrollArea *area = new QScrollArea;
    QHBoxLayout *h;
    Page() {
        auto *w = new QWidget;
        h = new QHBoxLayout(w);
        h->setContentsMargins(4, 0, 4, 0);
        h->setSpacing(0);
        area->setWidget(w);
        area->setWidgetResizable(true);
        area->setFrameShape(QFrame::NoFrame);
        area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        area->setFocusPolicy(Qt::NoFocus);
    }
    QWidget *done() {
        h->addStretch();
        return area;
    }
};

// Lưới chọn số hàng, cột kiểu Word
class GridPicker : public QWidget {
public:
    std::function<void(int, int)> picked;
    int rows = 0, cols = 0;
    GridPicker() { setMouseTracking(true); setFixedSize(10 * 20 + 8, 8 * 20 + 28); setObjectName("grid"); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter g(this);
        g.drawText(QRect(4, 0, width(), 22), Qt::AlignVCenter, rows ? QString(L("Bảng %1 × %2 (cột × hàng)")).arg(cols).arg(rows) : QString(L("Chèn bảng")));
        for (int r = 0; r < 8; r++)
            for (int c = 0; c < 10; c++) {
                const bool hot = r < rows && c < cols;
                g.setPen(hot ? QColor(230, 130, 30) : QColor(140, 140, 140));
                g.setBrush(hot ? QColor(255, 236, 200) : QColor(Qt::white));
                g.drawRect(5 + c * 20, 25 + r * 20, 15, 15);
            }
    }
    void track(const QPoint &p) {
        cols = qBound(0, (p.x() - 4) / 20 + 1, 10);
        rows = p.y() < 24 ? 0 : qBound(0, (p.y() - 24) / 20 + 1, 8);
        update();
    }
    void mouseMoveEvent(QMouseEvent *e) override { track(e->position().toPoint()); }
    void mouseReleaseEvent(QMouseEvent *e) override {
        track(e->position().toPoint());
        if (rows && cols && picked) picked(rows, cols);
    }
    void leaveEvent(QEvent *) override { rows = cols = 0; update(); }
};

// Thư viện kiểu: chỉ hiện trọn từng ô, không để ô bị cắt nửa
class Gallery : public QScrollArea {
protected:
    void resizeEvent(QResizeEvent *e) override {
        const int full = width(), cell = 85;
        setViewportMargins(0, 0, qMax(0, full - (full + 3) / cell * cell + 3), 0);
        QScrollArea::resizeEvent(e);
    }
};

}  // namespace

// ---------- khung cửa sổ ----------
void MainWindow::buildUi() {
    arrange.clear();
    setLocale(QLocale());
    delete findDlg;
    findDlg = nullptr;
    delete home;
    home = nullptr;
    static QString arrowFile, chevDown, chevUp, chevRight;
    if (arrowFile.isEmpty()) {
        QPixmap pm(7, 7);
        pm.fill(Qt::transparent);
        QPainter g(&pm);
        g.setRenderHint(QPainter::Antialiasing);
        g.setPen(Qt::NoPen);
        g.setBrush(QColor(70, 70, 75));
        g.drawPolygon(QPolygonF({{0.5, 2}, {6.5, 2}, {3.5, 5.5}}));
        g.end();
        static QTemporaryDir tmp;
        arrowFile = tmp.filePath("arrow.png");
        pm.save(arrowFile);
        auto chevron = [&](const QString &name, int turn) {  // mũi tên nét mảnh kiểu Word
            QPixmap c(40, 40);
            c.fill(Qt::transparent);
            QPainter q(&c);
            q.setRenderHint(QPainter::Antialiasing);
            q.translate(20, 20);
            q.rotate(turn);
            q.setPen(QPen(QColor(80, 80, 80), 4.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            q.drawPolyline(QPolygonF({{-12, -6}, {0, 6}, {12, -6}}));
            q.end();
            const QString file = tmp.filePath(name + ".png");
            c.save(file);
            return file;
        };
        chevDown = chevron("down", 0);
        chevUp = chevron("up", 180);
        chevRight = chevron("right", -90);
    }
    setStyleSheet(QString(STYLE).replace("url(:/none)", "url(" + arrowFile + ")").replace("url(:/chevdown)", "url(" + chevDown + ")")
                      .replace("url(:/chevup)", "url(" + chevUp + ")").replace("url(:/chevright)", "url(" + chevRight + ")"));

    ribbon = new QTabWidget;
    ribbon->setObjectName("ribbon");
    ribbon->setFocusPolicy(Qt::NoFocus);
    ribbon->tabBar()->setFocusPolicy(Qt::NoFocus);
    ribbon->tabBar()->setElideMode(Qt::ElideNone);
    ribbon->tabBar()->setExpanding(false);
    ribbon->setDocumentMode(false);
    ribbon->addTab(fileTab(), L("Tệp"));
    ribbon->addTab(homeTab(), L("Trang chủ"));
    ribbon->addTab(insertTab(), L("Chèn"));
    ribbon->addTab(designTab(), L("Thiết kế"));
    ribbon->addTab(layoutTab(), L("Bố cục"));
    ribbon->addTab(referencesTab(), L("Tham chiếu"));
    ribbon->addTab(mailingsTab(), L("Gửi thư"));
    ribbon->addTab(reviewTab(), L("Xem lại"));
    ribbon->addTab(viewTab(), L("Xem"));
    ribbon->addTab(helpTab(), L("Trợ giúp"));
    tableTab = ribbon->addTab(tableToolsTab(), L("Công cụ bảng"));
    ribbon->setTabVisible(tableTab, false);
    ribbon->setCurrentIndex(1);
    ribbon->setFixedHeight(140);
    // bấm "Tệp" mở màn hình Home như Word
    connect(ribbon->tabBar(), &QTabBar::tabBarClicked, this, [this](int i) {
        if (i != 0) return;
        const int back = ribbon->currentIndex() > 0 ? ribbon->currentIndex() : 1;
        QTimer::singleShot(0, this, [this, back] { ribbon->setCurrentIndex(back); showHome(); });
    });

    // Bình luận / Chỉnh sửa / Chia sẻ ở góc phải hàng tab
    auto *corner = new QWidget;
    auto *ch = new QHBoxLayout(corner);
    ch->setContentsMargins(0, 0, 8, 2);
    ch->setSpacing(6);
    auto top = [&](const QString &name, const QString &kind, const QString &text) {
        auto *b = new QToolButton;
        b->setObjectName(name);
        b->setText(text);
        b->setIcon(icon(kind));
        b->setIconSize({14, 14});
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setFocusPolicy(Qt::NoFocus);
        ch->addWidget(b);
        return b;
    };
    auto *com = top("top", "comment", L("Bình luận"));
    connect(com, &QToolButton::clicked, this, [this] { showComments(!commentDock || commentDock->isHidden()); });
    auto *mode = top("top", "pencil", QString(L("Chỉnh sửa")) + " ▾");
    auto *mm = new QMenu(mode);
    auto *e1 = mm->addAction(L("Chỉnh sửa"));
    e1->setCheckable(true);
    e1->setChecked(true);
    mm->addAction(L("Chế độ đọc"), this, [this] { readMode(true); });
    mode->setMenu(mm);
    mode->setPopupMode(QToolButton::InstantPopup);
    auto *share = top("share", "share", QString(L("Chia sẻ")) + " ▾");
    auto *sm = new QMenu(share);
    sm->addAction(L("Lưu thành"), this, [this] { saveAs(); });
    sm->addAction(L("Xuất PDF"), this, [this] { exportPdfDialog(); });
    share->setMenu(sm);
    share->setPopupMode(QToolButton::InstantPopup);
    ribbon->setCornerWidget(corner, Qt::TopRightCorner);

    // thanh tiêu đề: truy cập nhanh, tên tài liệu, ô tìm kiếm
    titleBar = new QWidget;
    titleBar->setObjectName("top");
    auto *th = new QHBoxLayout(titleBar);
    th->setContentsMargins(10, 4, 10, 2);
    th->setSpacing(4);
    auto *autosave = new QToolButton;
    autosave->setObjectName("quick");
    autosave->setCheckable(true);
    autosave->setChecked(autoSave);
    autosave->setFocusPolicy(Qt::NoFocus);
    autosave->setText(QString(L("Tự lưu")) + (autoSave ? "  ●" : "  ○"));
    autosave->setToolTip(L("Tự lưu 20 giây một lần khi tệp đã có tên"));
    connect(autosave, &QToolButton::toggled, this, [this, autosave](bool on) {
        autoSave = on;
        QSettings().setValue("autosave", on);
        autosave->setText(QString(L("Tự lưu")) + (on ? "  ●" : "  ○"));
    });
    th->addWidget(autosave);
    auto quick = [&](const QString &k, const QString &tip, std::function<void()> fn) {
        auto *b = button(k, tip);
        b->setObjectName("quick");
        b->setProperty("kind", k);
        connect(b, &QToolButton::clicked, this, [this, fn] { fn(); ed->setFocus(); });
        th->addWidget(b);
    };
    quick("save", L("Lưu (Ctrl+S)"), [this] { save(); });
    quick("undo", L("Hoàn tác (Ctrl+Z)"), [this] { ed->undo(); });
    quick("redo", L("Làm lại (Ctrl+Y)"), [this] { ed->redo(); });
    fileName = new QLabel;
    fileName->setMinimumWidth(220);
    th->addSpacing(8);
    th->addWidget(fileName);
    th->addStretch(1);
    search = new QLineEdit;
    search->setObjectName("search");
    search->setPlaceholderText(L("Tìm kiếm"));
    search->addAction(icon("find"), QLineEdit::LeadingPosition);
    search->setMaximumWidth(420);
    search->setFocusPolicy(Qt::ClickFocus);
    connect(search, &QLineEdit::returnPressed, this, [this] {
        if (!ed->findNext(search->text(), false)) statusBar()->showMessage(L("Không tìm thấy"), 3000);
    });
    th->addWidget(search, 4);
    th->addStretch(2);

    auto *central = new QWidget;
    central->setObjectName("top");
    auto *v = new QVBoxLayout(central);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    v->addWidget(titleBar);
    v->addWidget(ribbon);
    ed->setParent(this);  // giữ lại trình soạn khi dựng lại giao diện
    if (QWidget *old = takeCentralWidget()) {
        old->hide();
        old->deleteLater();
    }
    v->addWidget(ed, 1);
    ed->show();
    setCentralWidget(central);
    for (QToolButton *b : ribbon->findChildren<QToolButton *>())
        if (b->toolButtonStyle() == Qt::ToolButtonTextUnderIcon && b->maximumHeight() == 76) {
            b->ensurePolished();
            int w = 0;
            for (const QString &line : b->text().split('\n'))
                w = qMax(w, b->fontMetrics().horizontalAdvance(QString(line).replace("&&", "&")));
            b->setMinimumWidth(qMax(40, w + 8));
        }
}

// ---------- Tệp ----------
QWidget *MainWindow::fileTab() {
    Page p;
    auto act = [this](QToolButton *b, std::function<void()> fn) {
        connect(b, &QToolButton::clicked, this, fn);
        return b;
    };
    group(p.h, L("Tài liệu"), {{act(big("new", L("Mới")), [this] { newDoc(); }), act(big("open", L("Mở")), [this] { openDialog(); }),
                              act(big("save", L("Lưu")), [this] { save(); }), act(big("saveas", L("Lưu thành")), [this] { saveAs(); })}});
    group(p.h, L("Xuất bản"), {{act(big("print", L("In")), [this] { print(); }), act(big("pdf", L("Xuất PDF")), [this] { exportPdfDialog(); })}});
    group(p.h, L("Cài đặt"), {{act(big("gear", L("Cài đặt"), "settings"), [this] { settingsDialog(); }),
                              act(big("info", L("Giới thiệu"), "about_file"), [this] { about(); })}});
    return p.done();
}

// ---------- Trang chủ ----------
QWidget *MainWindow::homeTab() {
    Page pg;
    QHBoxLayout *h = pg.h;
    auto on = [this](QToolButton *b, std::function<void()> fn) {
        connect(b, &QToolButton::clicked, this, [this, fn] { fn(); ed->setFocus(); });
        return b;
    };
    auto launch = [&](const QString &name, const QString &tip, std::function<void()> fn) {
        auto *b = button("launcher", tip);
        b->setObjectName(name);
        return on(b, fn);
    };

    auto *paste = on(big("paste", L("Dán")), [this] { ed->paste(); });
    bBrush = button("brush", L("Sao chép định dạng"));
    bBrush->setCheckable(true);
    on(bBrush, [this] { brush = bBrush->isChecked(); if (brush) brushFmt = ed->currentFmt(); });
    auto *clip = new QWidget;
    auto *cv = new QVBoxLayout(clip);
    cv->setContentsMargins(0, 0, 0, 0);
    cv->setSpacing(1);
    cv->addWidget(on(button("cut", L("Cắt")), [this] { ed->cut(); }));
    cv->addWidget(on(button("copy", L("Sao chép")), [this] { ed->copy(); }));
    cv->addWidget(bBrush);
    group(h, L("Bảng tạm"), {{paste, clip}});

    fontBox = new QFontComboBox;
    fontBox->setFixedWidth(150);
    fontBox->setFocusPolicy(Qt::ClickFocus);
    for (const char *n : {"Times New Roman", "Arial", "Calibri"})  // tên phông của Word, hiển thị bằng phông tương đương
        if (fontBox->findText(n) < 0) fontBox->insertItem(0, n);
    connect(fontBox, &QComboBox::textActivated, this, [this](const QString &f) {
        ed->formatChars([f](CharFmt &c) { c.font = f; });
        ed->setFocus();
    });
    sizeBox = new QComboBox;
    sizeBox->setEditable(true);
    sizeBox->setInsertPolicy(QComboBox::NoInsert);
    sizeBox->setFixedWidth(58);
    for (int s : {8, 9, 10, 11, 12, 13, 14, 16, 18, 20, 22, 24, 26, 28, 36, 48, 72}) sizeBox->addItem(QString::number(s));
    auto setSize = [this](const QString &t) {
        bool ok;
        double s = QLocale().toDouble(t, &ok);
        if (!ok) s = t.toDouble(&ok);
        if (ok && s >= 1 && s <= 400) ed->formatChars([s](CharFmt &c) { c.size = qRound(s * 2) / 2.0; });
        ed->setFocus();
    };
    connect(sizeBox, &QComboBox::textActivated, this, setSize);
    auto *grow = on(button("grow", L("Tăng cỡ chữ")), [this] { ed->formatChars([](CharFmt &c) { c.size = qMin(400.0, c.size + (c.size < 12 ? 1 : 2)); }); });
    auto *shrink = on(button("shrink", L("Giảm cỡ chữ")), [this] { ed->formatChars([](CharFmt &c) { c.size = qMax(1.0, c.size - (c.size <= 12 ? 1 : 2)); }); });
    auto *cs = button("case", L("Đổi chữ hoa/thường"));
    auto *cm = dropMenu(cs);
    const char *cases[] = {L("Kiểu câu."), L("chữ thường"), L("CHỮ HOA"), L("Viết Hoa Mỗi Từ"), L("đẢO hOA/tHƯỜNG")};
    for (int i = 0; i < 5; i++) cm->addAction(cases[i], this, [this, i] { ed->changeCase(i); });
    cs->setFixedWidth(30);
    auto *clr = on(button("clear", L("Xoá định dạng")), [this] { ed->clearFormatting(); });

    auto toggle = [&](const QString &k, const QString &tip, std::function<void(CharFmt &, bool)> fn) {
        auto *b = button(k, tip);
        b->setCheckable(true);
        on(b, [this, b, fn] { bool v = b->isChecked(); ed->formatChars([fn, v](CharFmt &c) { fn(c, v); }); });
        return b;
    };
    bB = toggle("B", L("Đậm (Ctrl+B)"), [](CharFmt &c, bool v) { c.bold = v; });
    bI = toggle("I", L("Nghiêng (Ctrl+I)"), [](CharFmt &c, bool v) { c.italic = v; });
    bU = toggle("U", L("Gạch chân (Ctrl+U)"), [](CharFmt &c, bool v) { c.underline = v; });
    bS = toggle("S", L("Gạch ngang"), [](CharFmt &c, bool v) { c.strike = v; });
    bSub = toggle("sub", L("Chỉ số dưới"), [](CharFmt &c, bool v) { c.vert = v ? -1 : 0; });
    bSup = toggle("sup", L("Chỉ số trên"), [](CharFmt &c, bool v) { c.vert = v ? 1 : 0; });

    auto colorButton = [&](const QString &kind, const QString &tip, QColor *store, std::function<void(QRgb)> apply, bool none) {
        auto *b = button(kind, tip, *store);
        b->setPopupMode(QToolButton::MenuButtonPopup);
        b->setFixedWidth(38);
        auto *m = new QMenu(b);
        auto *grid = new QWidget;
        auto *gl = new QGridLayout(grid);
        gl->setSpacing(2);
        const QList<QRgb> pal = {0xff000000, 0xffffffff, 0xffc00000, 0xffff0000, 0xffffc000, 0xffffff00, 0xff92d050,
                                 0xff00b050, 0xff00ffff, 0xff00b0f0, 0xff0070c0, 0xff002060, 0xff7030a0, 0xffff00ff, 0xffd9d9d9};
        auto use = [=](QColor c) {
            *store = c;
            b->setIcon(icon(kind, c));
            apply(c.rgb());
            m->hide();
            ed->setFocus();
        };
        for (int i = 0; i < pal.size(); i++) {
            auto *s = new QToolButton;
            s->setFixedSize(22, 22);
            s->setStyleSheet("background:" + QColor(pal[i]).name() + ";border:1px solid #888;border-radius:0");
            connect(s, &QToolButton::clicked, this, [use, c = pal[i]] { use(QColor(c)); });
            gl->addWidget(s, i / 5, i % 5);
        }
        auto *wa = new QWidgetAction(m);
        wa->setDefaultWidget(grid);
        m->addAction(wa);
        if (none) m->addAction(L("Không màu / Tự động"), this, [this, apply] { apply(0); ed->setFocus(); });
        m->addAction(L("Màu khác..."), this, [this, use, store] {
            QColor c = QColorDialog::getColor(*store, this);
            if (c.isValid()) use(c);
        });
        b->setMenu(m);
        connect(b, &QToolButton::clicked, this, [this, store, apply] { apply(store->rgb()); ed->setFocus(); });
        return b;
    };
    auto *hl = colorButton("hl", L("Tô sáng chữ"), &hlColor, [this](QRgb c) { ed->formatChars([c](CharFmt &f) { f.highlight = c; }); }, true);
    auto *fc = colorButton("color", L("Màu chữ"), &fontColor, [this](QRgb c) { ed->formatChars([c](CharFmt &f) { f.color = c; }); }, true);
    auto *fx = button("effects", L("Hiệu ứng chữ"));
    auto *xm = dropMenu(fx);
    xm->addAction(L("Viền chữ (bật/tắt)"), this, [this] { bool v = !ed->currentFmt().outline; ed->formatChars([v](CharFmt &f) { f.outline = v; }); });
    xm->addAction(L("Bóng chữ (bật/tắt)"), this, [this] { bool v = !ed->currentFmt().shadow; ed->formatChars([v](CharFmt &f) { f.shadow = v; }); });
    group(h, L("Phông chữ"), {{fontBox, sizeBox, grow, shrink, cs, clr}, {bB, bI, bU, bS, bSub, bSup, fx, hl, fc}},
          launch("dlg_font", L("Phông chữ"), [this] { fontDialog(); }));

    bBul = button("bullets", L("Dấu đầu dòng"));
    bNum = button("numbers", L("Đánh số"));
    for (QToolButton *b : {bBul, bNum}) {
        b->setCheckable(true);
        int kind = b == bBul ? 1 : 2;
        on(b, [this, b, kind] { bool v = b->isChecked(); ed->formatParas([v, kind](ParaFmt &f) { f.list = v ? kind : 0; f.indent = 0; f.firstLine = 0; }); });
    }
    bMulti = button("multilevel", L("Danh sách nhiều cấp (Tab để xuống cấp)"));
    bMulti->setCheckable(true);
    on(bMulti, [this] { bool v = bMulti->isChecked(); ed->formatParas([v](ParaFmt &f) { f.list = v ? 3 : 0; f.indent = 0; f.firstLine = 0; }); });
    auto *out = on(button("outdent", L("Giảm thụt lề")), [this] { ed->formatParas([](ParaFmt &f) { if (f.list && f.level) f.level--; else f.indent = qMax(0.0, f.indent - 36); }); });
    auto *in = on(button("indent", L("Tăng thụt lề")), [this] { ed->formatParas([](ParaFmt &f) { if (f.list) f.level = qMin(8, f.level + 1); else f.indent = qMin(300.0, f.indent + 36); }); });
    auto *sort = on(button("sort", L("Sắp xếp đoạn theo A→Z")), [this] { ed->sortParagraphs(); });
    bMarks = button("marks", L("Hiện dấu đoạn"));
    bMarks->setCheckable(true);
    bMarks->setChecked(ed->showMarks);
    on(bMarks, [this] { ed->setShowMarks(bMarks->isChecked()); });
    const char *alk[] = {"left", "center", "right", "justify"};
    const char *alt[] = {L("Căn trái (Ctrl+L)"), L("Căn giữa (Ctrl+E)"), L("Căn phải (Ctrl+R)"), L("Căn đều (Ctrl+J)")};
    for (int i = 0; i < 4; i++) {
        bAl[i] = button(alk[i], alt[i]);
        bAl[i]->setCheckable(true);
        on(bAl[i], [this, i] { ed->formatParas([i](ParaFmt &f) { f.align = i; }); });
    }
    auto *sp = button("spacing", L("Giãn dòng"));
    auto *sm = dropMenu(sp);
    for (double v : {1.0, 1.15, 1.3, 1.5, 2.0, 2.5, 3.0})
        sm->addAction(QString::number(v), this, [this, v] { ed->formatParas([v](ParaFmt &f) { f.spacing = v; f.lineRule = 0; }); });
    sm->addSeparator();
    sm->addAction(L("Thêm/bỏ khoảng trước đoạn"), this, [this] { bool add = ed->currentPara().before == 0; ed->formatParas([add](ParaFmt &f) { f.before = add ? 12 : 0; }); });
    sm->addAction(L("Thêm/bỏ khoảng sau đoạn"), this, [this] { bool add = ed->currentPara().after == 0; ed->formatParas([add](ParaFmt &f) { f.after = add ? 8 : 0; }); });
    sm->addAction(L("Thụt dòng đầu 1,27 cm (bật/tắt)"), this, [this] { bool add = ed->currentPara().firstLine == 0; ed->formatParas([add](ParaFmt &f) { f.firstLine = add ? 36 : 0; }); });
    auto *shade = colorButton("shade", L("Màu nền đoạn"), &shadeColor, [this](QRgb c) { ed->formatParas([c](ParaFmt &f) { f.shading = c; }); }, true);
    auto *bord = on(button("border", L("Viền đoạn (bật/tắt)")), [this] { const int v = ed->currentPara().border ? 0 : 15; ed->formatParas([v](ParaFmt &f) { f.border = v; f.bdr.clear(); }); });
    group(h, L("Đoạn văn"), {{bBul, bNum, bMulti, out, in, sort, bMarks}, {bAl[0], bAl[1], bAl[2], bAl[3], sp, shade, bord}},
          launch("dlg_para", L("Đoạn văn"), [this] { paragraphDialog(); }));

    // thư viện kiểu: ô xem trước, mũi tên cuộn và nút "xem tất cả"
    const char *sn[] = {L("Thường"), L("Không giãn"), L("Tiêu đề 1"), L("Tiêu đề 2"), L("Tiêu đề 3"), L("Tên bài"), L("Tiêu đề 4"), L("Phụ đề"), L("Trích dẫn")};
    auto *strip = new QWidget;
    auto *sl = new QHBoxLayout(strip);
    sl->setContentsMargins(0, 0, 0, 0);
    sl->setSpacing(3);
    QList<QPair<int, QIcon>> previews;
    for (int i : {0, 1, 2, 3, 4, 6, 5, 7, 8}) {
        ParaFmt pf;
        CharFmt cf;
        applyStyle(i, pf, cf);
        QPixmap pm(144, 56);
        pm.fill(Qt::white);
        QPainter g(&pm);
        QFont f("Carlito");
        f.setPixelSize(int(cf.size * 2.1));
        f.setBold(cf.bold);
        f.setItalic(cf.italic);
        g.setFont(f);
        g.setPen(cf.color ? QColor(cf.color) : QColor(Qt::black));
        g.drawText(QRect(4, 0, 140, 56), Qt::AlignVCenter, "AaBbCcDd");
        g.end();
        previews << qMakePair(i, QIcon(pm));
        auto *b = new QToolButton;
        b->setIcon(QIcon(pm));
        b->setIconSize({72, 34});
        b->setText(sn[i]);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setObjectName(styleId(i));
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setFixedSize(82, 70);
        b->setStyleSheet("QToolButton{border:1px solid #e1e1e1;background:white} QToolButton:checked{border:2px solid #185abd;background:white}");
        on(b, [this, i] { ed->setStyle(i); });
        bStyle[i] = b;
        sl->addWidget(b);
    }
    auto *area = new Gallery;
    area->setWidget(strip);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setFixedHeight(72);
    area->setMinimumWidth(167);
    area->setMaximumWidth(strip->sizeHint().width() + 2);
    auto *arrows = new QWidget;
    auto *av = new QVBoxLayout(arrows);
    av->setContentsMargins(0, 0, 0, 0);
    av->setSpacing(1);
    auto arrow = [&](const QString &t, const QString &name) {
        auto *b = new QToolButton;
        b->setText(t);
        b->setObjectName(name);
        b->setFixedSize(16, 23);
        b->setFocusPolicy(Qt::NoFocus);
        av->addWidget(b);
        return b;
    };
    QScrollBar *bar = area->horizontalScrollBar();
    connect(arrow("▴", "gal_prev"), &QToolButton::clicked, this, [bar] { bar->setValue(bar->value() - 85); });
    connect(arrow("▾", "gal_next"), &QToolButton::clicked, this, [bar] { bar->setValue(bar->value() + 85); });
    auto *more = arrow("⌄", "gal_more");
    auto *mm = dropMenu(more);
    for (const auto &x : previews) mm->addAction(x.second, sn[x.first], this, [this, i = x.first] { ed->setStyle(i); });
    auto *gal = new QWidget;
    auto *gh = new QHBoxLayout(gal);
    gh->setContentsMargins(0, 0, 0, 0);
    gh->setSpacing(2);
    gh->addWidget(area, 1);
    gh->addWidget(arrows);
    gh->addStretch(0);
    gal->setMaximumWidth(area->maximumWidth() + 20);
    auto *styles = new QWidget;
    auto *sv = new QVBoxLayout(styles);
    sv->setContentsMargins(3, 3, 3, 1);
    sv->setSpacing(1);
    sv->addWidget(gal);
    sv->addStretch();
    auto *sname = new QLabel(L("Kiểu"));
    sname->setAlignment(Qt::AlignCenter);
    sname->setFixedHeight(15);
    sv->addWidget(sname);
    styles->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    styles->setMaximumWidth(gal->maximumWidth() + 8);
    h->addWidget(styles, 100);
    auto *sep = new QFrame;
    sep->setFixedWidth(1);
    sep->setStyleSheet("background:#e0e0e0;margin:6px 0");
    h->addWidget(sep);

    group(h, L("Chỉnh sửa"), {{on(small("find", L("Tìm")), [this] { findDialog(false); })},
                              {on(small("replace", L("Thay thế")), [this] { findDialog(true); })},
                              {on(small("select", L("Chọn")), [this] { ed->selectAll(); })}});
    h->itemAt(h->count() - 2)->widget()->findChild<QToolButton *>("select")->setToolTip(L("Chọn tất cả (Ctrl+A)"));
    group(h, L("Trình soát"), {{on(big("editor", L("Trình soát")), [this] { spellingDialog(); })}});
    return pg.done();
}

// ---------- Chèn ----------
QWidget *MainWindow::insertTab() {
    Page pg;
    QHBoxLayout *h = pg.h;
    auto on = [this](QToolButton *b, std::function<void()> fn) {
        connect(b, &QToolButton::clicked, this, [this, fn] { fn(); ed->setFocus(); });
        return b;
    };
    auto *cv = small("cover", L("Trang bìa"), "cover");
    auto *cvm = dropMenu(cv);
    const char *designs[] = {L("Đơn giản"), L("Luận văn"), L("Hiện đại"), L("Tối giản")};
    for (int i = 0; i < 4; i++) cvm->addAction(designs[i], this, [this, i] { cover(i); });
    cvm->addSeparator();
    cvm->addAction(L("Xoá trang bìa"), this, [this] { if (!ed->removeCover()) statusBar()->showMessage(L("Tài liệu không có trang bìa do chương trình chèn"), 5000); });
    group(h, L("Trang"), {{cv}, {on(small("blank", L("Trang trống")), [this] { ed->insertBlankPage(); })},
                          {on(small("break", L("Ngắt trang")), [this] { ed->insertPageBreak(); })}});

    auto *table = big("table", L("Bảng"));
    auto *tm = dropMenu(table);
    auto *grid = new GridPicker;
    auto *ga = new QWidgetAction(tm);
    ga->setDefaultWidget(grid);
    tm->addAction(ga);
    grid->picked = [this, tm](int r, int c) { tm->hide(); ed->insertTable(r, c); ed->setFocus(); };
    connect(tm, &QMenu::aboutToShow, grid, [grid] { grid->rows = grid->cols = 0; });
    tm->addSeparator();
    tm->addAction(L("Chèn bảng (nhập số)..."), this, [this] {
        QDialog d(this);
        d.setWindowTitle(L("Chèn bảng"));
        auto *f = new QFormLayout(&d);
        auto *r = new QSpinBox, *c = new QSpinBox;
        r->setRange(1, 200); r->setValue(3);
        c->setRange(1, 20); c->setValue(3);
        auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
        connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
        f->addRow(L("Số hàng:"), r); f->addRow(L("Số cột:"), c); f->addRow(bb);
        if (d.exec()) ed->insertTable(r->value(), c->value());
    });
    auto *del = tm->addAction(icon("tabledel"), L("Xoá bảng đang chọn"), this, [this] { ed->tableOp(4); });
    connect(tm, &QMenu::aboutToShow, del, [this, del] { del->setEnabled(ed->inTable()); });
    group(h, L("Bảng"), {{table}});

    auto *shapes = big("shapes", L("Hình khối"));
    auto *sm = dropMenu(shapes);
    const char *sh[] = {L("Chữ nhật"), L("Elip"), L("Đường thẳng"), L("Mũi tên"), L("Chữ nhật bo góc"), L("Tam giác"), L("Hình thoi"), L("Ngôi sao"), L("Mũi tên hai đầu")};
    for (int i = 0; i < 9; i++) sm->addAction(shapeIcon(i), sh[i], this, [this, i] { insertShape(i); });
    auto *icons = big("icons", L("Biểu tượng"), "icons");
    auto *im = dropMenu(icons);
    const QList<QPair<uint, QString>> ic = {{0x2695, L("Y khoa")}, {0x2665, L("Tim")}, {0x271A, L("Chữ thập")}, {0x260E, L("Điện thoại")}, {0x2709, L("Thư")},
                                            {0x26A0, L("Cảnh báo")}, {0x2714, L("Đúng")}, {0x2716, L("Sai")}, {0x2605, L("Sao")}, {0x2302, L("Nhà")}, {0x2794, L("Mũi tên")}};
    for (const auto &x : ic) im->addAction(QString::fromUcs4(reinterpret_cast<const char32_t *>(&x.first), 1) + "  " + x.second, this, [this, c = x.first] { insertIcon(c); });
    auto column = [](const QList<QWidget *> &items) {
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(1);
        for (QWidget *x : items) v->addWidget(x);
        v->addStretch();
        return w;
    };
    auto *pic = on(big("picture", L("Hình ảnh")), [this] { insertPicture(); });
    auto *shot = big("screenshot", L("Chụp màn hình"), "screenshot");
    auto *shm = dropMenu(shot);
    shm->addAction(L("Toàn màn hình"), this, [this] { screenshotRegion(false); });
    shm->addAction(L("Chọn một vùng..."), this, [this] { screenshotRegion(true); });
    group(h, L("Minh hoạ"), {{pic, shapes, icons, on(big("smartart", "SmartArt"), [this] { smartArtDialog(); }),
                              on(big("chart", L("Biểu đồ"), "chart"), [this] { insertChart(); }), shot}});
    group(h, L("Phương tiện"), {{on(big("video", L("Video trực tuyến")), [this] { videoLink(); })}});
    group(h, L("Liên kết"), {{on(small("link", L("Liên kết")), [this] { insertLink(); })}, {on(small("bookmark", L("Dấu trang")), [this] { insertBookmark(); })},
                             {on(small("crossref", L("Tham chiếu chéo"), "crossref"), [this] { crossReference(); })}});
    group(h, L("Bình luận"), {{on(big("comment", L("Bình luận"), "addcomment"), [this] { addComment(); })}});

    auto *head = small("header", L("Đầu trang")), *foot = small("footer", L("Cuối trang")), *num = small("pagenum", L("Số trang"));
    auto setDoc = [this](std::function<void()> fn) { ed->change(fn); ed->setFocus(); };
    auto *hm = dropMenu(head);
    hm->addAction(L("Sửa đầu trang..."), this, [this] { headerFooter(); });
    hm->addAction(L("Xoá đầu trang"), this, [this, setDoc] { setDoc([this] { ed->doc.header.clear(); }); });
    auto *fm = dropMenu(foot);
    fm->addAction(L("Sửa cuối trang..."), this, [this] { headerFooter(); });
    fm->addAction(L("Xoá cuối trang"), this, [this, setDoc] { setDoc([this] { ed->doc.footer.clear(); }); });
    auto *nm = dropMenu(num);
    const char *where[] = {L("Xoá số trang"), L("Đầu trang"), L("Cuối trang")};
    for (int i : {2, 1, 0}) nm->addAction(where[i], this, [this, setDoc, i] { setDoc([this, i] { ed->doc.pageNum = i; }); });
    nm->addSeparator();
    nm->addAction(L("Định dạng số trang..."), this, [this] { pageNumberDialog(); });
    group(h, L("Đầu và cuối trang"), {{head}, {foot}, {num}});

    auto *textbox = big("textbox", L("Hộp chữ"), "textbox");
    auto *tbm = dropMenu(textbox);
    tbm->addAction(L("Hộp chữ đơn giản..."), this, [this] { insertTextShape(ShTextBox); });
    tbm->addAction(L("Khung trích dẫn..."), this, [this] { insertCallout(false); });
    tbm->addAction(L("Khung bên lề..."), this, [this] { insertCallout(true); });
    auto *qp = small("quickparts", L("Khối soạn sẵn"), "quickparts");
    auto *qm = dropMenu(qp);
    connect(qm, &QMenu::aboutToShow, this, [this, qm] { fillQuickParts(qm); });
    fillQuickParts(qm);
    auto *art = on(small("wordart", "WordArt", "wordart"), [this] { insertTextShape(ShWordArt); });
    auto *dc = small("dropcap", L("Chữ hoa đầu"), "dropcap");
    auto *dm = dropMenu(dc);
    const QPair<int, const char *> caps[] = {{0, L("Không")}, {2, L("2 dòng")}, {3, L("3 dòng")}, {4, L("4 dòng")}};
    for (const auto &c : caps) dm->addAction(c.second, this, [this, n = c.first] { ed->formatParas([n](ParaFmt &f) { f.dropCap = n; }); });
    auto *obj = small("object", L("Đối tượng"), "object");
    auto *om = dropMenu(obj);
    om->addAction(L("Văn bản từ tệp..."), this, [this] { textFromFile(); });
    om->addAction(L("Ảnh từ tệp..."), this, [this] { insertPicture(); });
    group(h, L("Văn bản"), {{textbox, column({qp, art, dc}),
                             column({on(small("signature", L("Dòng chữ ký"), "signature"), [this] { signatureDialog(); }),
                                     on(small("date", L("Ngày giờ"), "date"), [this] { dateDialog(); }), obj})}});
    auto *eq = small("equation", L("Công thức"), "equation");
    fillEquationMenu(dropMenu(eq));
    auto *sym = small("symbol", L("Ký hiệu"), "symbol");
    auto *ym = dropMenu(sym);
    const QString common = "€£¥©®™±≠≤≥÷×∞µαβπΣΩ°→←✓";
    auto *quick = new QWidget;
    auto *qg = new QGridLayout(quick);
    qg->setSpacing(1);
    qg->setContentsMargins(4, 4, 4, 4);
    for (int i = 0; i < common.size(); i++) {
        auto *b = new QToolButton;
        b->setText(common.mid(i, 1));
        b->setFixedSize(28, 28);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QToolButton::clicked, this, [this, ym, c = common.mid(i, 1)] { ym->hide(); ed->insertText(c); ed->setFocus(); });
        qg->addWidget(b, i / 6, i % 6);
    }
    auto *qa = new QWidgetAction(ym);
    qa->setDefaultWidget(quick);
    ym->addAction(qa);
    ym->addSeparator();
    ym->addAction(L("Ký hiệu khác..."), this, [this] { symbolDialog(); });
    group(h, L("Ký hiệu"), {{eq}, {sym}});
    return pg.done();
}

// ---------- Thiết kế ----------
QWidget *MainWindow::designTab() {
    Page pg;
    QHBoxLayout *h = pg.h;
    struct Set { const char *name; Theme t; };
    const Set sets[] = {
        {L("Mặc định"), {"Times New Roman", "Times New Roman", 13, 1.15, 8, 0xff1f4d78}},
        {L("Luận văn"), {"Times New Roman", "Times New Roman", 14, 1.5, 0, 0xff000000}},
        {L("Hành chính"), {"Times New Roman", "Times New Roman", 14, 1.0, 6, 0xff000000}},
        {L("Hiện đại"), {"Calibri", "Calibri", 11, 1.08, 8, 0xff2e74b5}},
        {L("Cổ điển"), {"Cambria", "Cambria", 12, 1.15, 6, 0xff833c0b}},
        {L("Gọn"), {"Arial", "Arial", 11, 1.0, 4, 0xff262626}},
    };
    QList<QWidget *> gallery;
    for (int i = 0; i < 6; i++) {
        const Theme &t = sets[i].t;
        QPixmap pm(140, 100);
        pm.fill(Qt::white);
        QPainter g(&pm);
        QFont f(t.head);
        f.setPixelSize(24);
        f.setBold(true);
        g.setFont(f);
        g.setPen(QColor(t.color));
        g.drawText(6, 28, L("Tiêu đề"));
        f.setFamily(t.body);
        f.setBold(false);
        f.setPixelSize(13);
        g.setFont(f);
        g.setPen(Qt::black);
        for (int r = 0; r < 4; r++) g.drawText(6, 48 + r * int(13 * t.spacing), L("Nội dung văn bản mẫu"));
        g.end();
        auto *b = new QToolButton;
        b->setObjectName("theme" + QString::number(i));
        b->setIcon(QIcon(pm));
        b->setIconSize({70, 50});
        b->setText(sets[i].name);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setFocusPolicy(Qt::NoFocus);
        b->setFixedSize(80, 76);
        b->setStyleSheet("QToolButton{border:1px solid #e1e1e1;background:white} QToolButton:hover{border:2px solid #185abd}");
        connect(b, &QToolButton::clicked, this, [this, t] { ed->applyTheme(t); ed->setFocus(); });
        gallery << b;
    }
    auto *themes = big("themes", L("Chủ đề"));
    auto *thm = dropMenu(themes);
    for (const Set &x : sets) thm->addAction(x.name, this, [this, t = x.t] { ed->applyTheme(t); ed->setFocus(); });
    auto *colors = big("colors", L("Màu"));
    auto *cm = dropMenu(colors);
    const QList<QPair<QString, QRgb>> cs = {{L("Xanh đậm"), 0xff1f4d78}, {L("Đen"), 0xff000000}, {L("Xanh dương"), 0xff2e74b5}, {L("Đỏ nâu"), 0xff833c0b}, {L("Xanh lá"), 0xff385723}, {L("Tím"), 0xff5b2c83}};
    for (const auto &c : cs) {
        QPixmap pm(16, 16);
        pm.fill(QColor(c.second));
        cm->addAction(QIcon(pm), c.first, this, [this, v = c.second] { editTheme([v](Theme &t) { t.color = v; }); });
    }
    auto *fonts = big("fonts", L("Phông"));
    auto *fm = dropMenu(fonts);
    const QList<QPair<QString, QString>> fs = {{"Times New Roman", "Times New Roman"}, {"Arial", "Times New Roman"}, {"Calibri", "Calibri"}, {"Arial", "Arial"}, {"Cambria", "Calibri"}};
    for (const auto &f : fs)
        fm->addAction(f.first + " / " + f.second, this, [this, f] { editTheme([f](Theme &t) { t.head = f.first; t.body = f.second; }); });
    auto *sp = big("spacing", L("Giãn đoạn"), "docspacing");
    auto *pm = dropMenu(sp);
    const struct { const char *n; double line, after; } ps[] = {{L("Không giãn"), 1.0, 0}, {L("Gọn"), 1.0, 4}, {L("Vừa"), 1.15, 8}, {L("Thoáng"), 1.3, 8}, {L("1,5 dòng"), 1.5, 0}, {L("Giãn đôi"), 2.0, 0}};
    for (const auto &p : ps)
        pm->addAction(p.n, this, [this, l = p.line, a = p.after] { editTheme([l, a](Theme &t) { t.spacing = l; t.after = a; }); });
    auto *def = big("check", L("Đặt mặc định"), "setdefault");
    connect(def, &QToolButton::clicked, this, [this] {
        const Theme &t = ed->doc.theme;
        QSettings s;
        s.setValue("theme", QVariantList{t.body, t.head, t.size, t.spacing, t.after, uint(t.color)});
        statusBar()->showMessage(L("Tài liệu mới sẽ dùng bộ định dạng này"), 4000);
    });
    group(h, L("Định dạng tài liệu"), {QList<QWidget *>{themes} + gallery});
    group(h, L("Tuỳ chỉnh"), {{colors, fonts, sp, def}});

    auto *wm = big("watermark", L("Hình mờ"));
    auto *wmm = dropMenu(wm);
    for (const QString &t : {QString(L("BẢN NHÁP")), QString(L("MẬT")), QString(L("LƯU HÀNH NỘI BỘ")), QString(L("KHÔNG SAO CHÉP"))})
        wmm->addAction(t, this, [this, t] { editPage([t](PageSetup &p) { p.watermark = t; }); });
    wmm->addAction(L("Chữ khác..."), this, [this] {
        bool ok;
        QString t = QInputDialog::getText(this, L("Hình mờ"), L("Chữ:"), QLineEdit::Normal, ed->doc.page.watermark, &ok);
        if (ok) editPage([t](PageSetup &p) { p.watermark = t.trimmed(); });
    });
    wmm->addAction(L("Bỏ hình mờ"), this, [this] { editPage([](PageSetup &p) { p.watermark.clear(); }); });
    auto *pc = big("pagecolor", L("Màu trang"));
    auto *pcm = dropMenu(pc);
    const QList<QPair<QString, QRgb>> pcs = {{L("Không màu"), 0}, {L("Kem"), 0xfffdf6e3}, {L("Xanh nhạt"), 0xffe8f4fd}, {L("Lục nhạt"), 0xffeaf6e6}, {L("Xám nhạt"), 0xfff0f0f0}};
    for (const auto &c : pcs) pcm->addAction(c.first, this, [this, v = c.second] { editPage([v](PageSetup &p) { p.color = v; }); });
    auto *pb = big("pageborder", L("Viền trang"));
    connect(pb, &QToolButton::clicked, this, [this] { editPage([](PageSetup &p) { p.border = !p.border; }); });
    group(h, L("Nền trang"), {{wm, pc, pb}});
    return pg.done();
}

// ---------- Bố cục ----------
QWidget *MainWindow::layoutTab() {
    Page pg;
    QHBoxLayout *h = pg.h;
    const double cm = 72 / 2.54;
    auto *mg = big("margins", L("Lề"));
    auto *mm = dropMenu(mg);
    const struct { const char *n; double t, b, l, r; } margins[] = {
        {L("Thường (2,54 cm)"), 2.54, 2.54, 2.54, 2.54}, {L("Hẹp (1,27 cm)"), 1.27, 1.27, 1.27, 1.27},
        {L("Rộng (trái, phải 5,08 cm)"), 2.54, 2.54, 5.08, 5.08}, {L("Hành chính (trên 2, dưới 2, trái 3, phải 2)"), 2, 2, 3, 2},
        {L("Luận văn (trên 3,5, dưới 3, trái 3,5, phải 2)"), 3.5, 3, 3.5, 2}};
    for (const auto &m : margins)
        mm->addAction(m.n, this, [this, m, cm] { editPage([m, cm](PageSetup &p) { p.top = m.t * cm; p.bottom = m.b * cm; p.left = m.l * cm; p.right = m.r * cm; }); });
    mm->addAction(L("Tuỳ chỉnh..."), this, [this] { marginsDialog(); });
    auto *ori = big("orientation", L("Hướng giấy"));
    auto *om = dropMenu(ori);
    for (bool land : {false, true})
        om->addAction(land ? L("Ngang") : L("Dọc"), this, [this, land] { editPage([land](PageSetup &p) { if ((p.w > p.h) != land) std::swap(p.w, p.h); }); });
    auto *sz = big("size", L("Khổ giấy"));
    auto *szm = dropMenu(sz);
    const struct { const char *n; double w, h; } sizes[] = {{L("A4 (21 × 29,7 cm)"), 595.3, 841.9}, {L("A5 (14,8 × 21 cm)"), 419.5, 595.3}, {L("A3 (29,7 × 42 cm)"), 841.9, 1190.6}, {"Letter", 612, 792}, {"Legal", 612, 1008}};
    for (const auto &z : sizes)
        szm->addAction(z.n, this, [this, z] { editPage([z](PageSetup &p) { bool land = p.w > p.h; p.w = land ? z.h : z.w; p.h = land ? z.w : z.h; }); });
    auto *col = big("columns", L("Cột"));
    auto *colm = dropMenu(col);
    const char *cn[] = {L("Một cột"), L("Hai cột"), L("Ba cột")};
    for (int i = 0; i < 3; i++) colm->addAction(cn[i], this, [this, i] { editPage([i](PageSetup &p) { p.columns = i + 1; }); });
    auto *brk = big("break", L("Ngắt trang"), "layoutbreak");
    connect(brk, &QToolButton::clicked, this, [this] { ed->insertPageBreak(); ed->setFocus(); });
    auto *bm = new QMenu(brk);
    bm->addAction(L("Ngắt trang"), this, [this] { ed->insertPageBreak(); });
    bm->addAction(L("Ngắt cột"), this, [this] { ed->insertColumnBreak(); });
    bm->addSeparator();
    bm->addAction(L("Ngắt phân đoạn (trang mới)"), this, [this] { ed->insertSectionBreak(false); });
    bm->addAction(L("Ngắt phân đoạn (liền trang)"), this, [this] { ed->insertSectionBreak(true); });
    bm->addAction(L("Bỏ ngắt phân đoạn"), this, [this] { ed->removeSectionBreak(); });
    brk->setMenu(bm);
    brk->setPopupMode(QToolButton::MenuButtonPopup);
    auto *ln = big("linenum", L("Số dòng"));
    connect(ln, &QToolButton::clicked, this, [this] { editPage([](PageSetup &p) { p.lineNumbers = !p.lineNumbers; }); });
    auto *dlg = button("launcher", L("Lề trang (cm)"));
    dlg->setObjectName("dlg_page");
    connect(dlg, &QToolButton::clicked, this, [this] { marginsDialog(); });
    auto *hy = big("hyphen", L("Ngắt từ"), "hyphen");
    auto *hym = dropMenu(hy);
    hym->addAction(L("Không (bỏ dấu ngắt từ)"), this, [this] { hyphenate(false); });
    hym->addAction(L("Tự động (từ tiếng Anh)"), this, [this] { hyphenate(true); });
    hym->addAction(L("Chèn dấu ngắt tuỳ chọn tại con trỏ"), QKeySequence("Ctrl+-"), this, [this] { ed->insertText(QString(QChar(0x00AD))); ed->setFocus(); });
    group(h, L("Thiết lập trang"), {{mg, ori, sz, col, brk, ln, hy}}, dlg);

    auto spin = [this](const QString &name, const QString &suffix, double max, double step, std::function<void(ParaFmt &, double)> fn) {
        auto *s = new QDoubleSpinBox;
        s->setObjectName(name);
        s->setRange(0, max);
        s->setSingleStep(step);
        s->setDecimals(suffix == " cm" ? 2 : 0);
        s->setSuffix(suffix);
        s->setFixedWidth(96);
        s->setKeyboardTracking(false);
        s->setFocusPolicy(Qt::ClickFocus);
        connect(s, &QDoubleSpinBox::valueChanged, this, [this, fn](double v) { ed->formatParas([fn, v](ParaFmt &f) { fn(f, v); }); });
        return s;
    };
    spLeft = spin("indleft", " cm", 12, 0.25, [cm](ParaFmt &f, double v) { f.indent = v * cm; });
    spRight = spin("indright", " cm", 12, 0.25, [cm](ParaFmt &f, double v) { f.indentRight = v * cm; });
    spBefore = spin("before", " pt", 200, 6, [](ParaFmt &f, double v) { f.before = v; });
    spAfter = spin("after", " pt", 200, 6, [](ParaFmt &f, double v) { f.after = v; });
    group(h, L("Thụt lề đoạn"), {{fieldGrid({{"indent", L("Trái:"), spLeft}, {"outdent", L("Phải:"), spRight}})}});
    group(h, L("Khoảng cách đoạn"), {{fieldGrid({{"spacing", L("Trước:"), spBefore}, {"spacing", L("Sau:"), spAfter}})}});
    arrangeGroup(h);
    return pg.done();
}

QWidget *MainWindow::arrangeGroup(QHBoxLayout *h) {
    auto mk = [this](const QString &kind, const QString &text, const QString &glyph) {
        auto *b = big(glyph, text, "arr_" + kind);
        arrange << b;
        return b;
    };
    auto *pos = mk("margins", L("Vị trí"), "position"), *wrap = mk("columns", L("Ngắt dòng chữ"), "wrap"), *fwd = mk("coladd", L("Lên trước"), "forward"),
         *bwd = mk("coldel", L("Ra sau"), "backward"), *align = mk("center", L("Căn"), "align"), *rot = mk("orientation", L("Xoay"), "rotate");
    auto *pane = big("pane", L("Ngăn đối tượng"), "arr_list");
    auto *pm = dropMenu(pos);
    const char *vn[] = {L("Trên"), L("Giữa"), L("Dưới")}, *hn[] = {L("trái"), L("giữa"), L("phải")};
    for (int v = 0; v < 3; v++)
        for (int x = 0; x < 3; x++) pm->addAction(QString("%1, %2").arg(vn[v], hn[x]), this, [this, x, v] { ed->placeObject(x, v); });
    auto *wm = dropMenu(wrap);
    const char *wn[] = {L("Trong dòng chữ"), L("Bao quanh (vuông)"), L("Trên và dưới"), L("Sau chữ"), L("Trước chữ")};
    for (int i = 0; i < 5; i++) wm->addAction(wn[i], this, [this, i] { ed->setWrap(i); });
    connect(fwd, &QToolButton::clicked, this, [this] { ed->zOrder(1); });
    connect(bwd, &QToolButton::clicked, this, [this] { ed->zOrder(-1); });
    auto *am = dropMenu(align);
    const char *an[] = {L("Căn trái"), L("Căn giữa"), L("Căn phải"), L("Căn trên"), L("Căn giữa theo chiều dọc"), L("Căn dưới")};
    for (int i = 0; i < 6; i++) am->addAction(an[i], this, [this, i] { ed->placeObject(i < 3 ? i : -1, i < 3 ? -1 : i - 3); });
    auto *rm = dropMenu(rot);
    rm->addAction(L("Xoay phải 90°"), this, [this] { ed->rotateObject(90); });
    rm->addAction(L("Xoay trái 90°"), this, [this] { ed->rotateObject(-90); });
    rm->addAction(L("Xoay 180°"), this, [this] { ed->rotateObject(180); });
    connect(pane, &QToolButton::clicked, this, [this] { listObjects(); });
    return group(h, L("Sắp xếp"), {{pos, wrap, fwd, bwd, pane, align, rot}});
}

// ---------- Tham chiếu ----------
QWidget *MainWindow::referencesTab() {
    Page p;
    auto *toc = big("toc", L("Mục lục"), "ref_toc");
    auto *tm = dropMenu(toc);
    tm->addAction(L("Chèn mục lục (Tiêu đề 1–3)"), this, [this] { ed->insertToc(); ed->setFocus(); });
    tm->addAction(L("Cập nhật mục lục và danh mục (F9)"), this, [this] { ed->updateTocs(); ed->setFocus(); });
    auto *upd = small("updatetable", L("Cập nhật"), "ref_update");
    connect(upd, &QToolButton::clicked, this, [this] { ed->updateTocs(); ed->setFocus(); });
    auto *addt = small("addtext", L("Thêm đoạn"), "addtext");
    auto *atm = dropMenu(addt);
    const QPair<int, const char *> levels[] = {{Normal, L("Không hiện trong mục lục")}, {H1, L("Cấp 1")}, {H2, L("Cấp 2")}, {H3, L("Cấp 3")}};
    for (const auto &lv : levels) atm->addAction(lv.second, this, [this, st = lv.first] { ed->setStyle(st); ed->setFocus(); });
    auto stack = [](const QList<QWidget *> &items) {
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(1);
        for (QWidget *x : items) v->addWidget(x);
        v->addStretch();
        return w;
    };
    group(p.h, L("Mục lục"), {{toc, stack({addt, upd})}});
    auto *note = big("note", L("Chú thích cuối trang"), "ref_footnote");
    connect(note, &QToolButton::clicked, this, [this] { footnoteDialog(); });
    auto *endn = small("endnote", L("Chú thích cuối bài"), "ref_endnote");
    connect(endn, &QToolButton::clicked, this, [this] { footnoteDialog(-1, true); });
    auto *nextn = small("nextnote", L("Chú thích kế"), "nextnote");
    auto *nnm = dropMenu(nextn);
    nnm->addAction(L("Cước chú sau"), this, [this] { noteStep(1, false); });
    nnm->addAction(L("Cước chú trước"), this, [this] { noteStep(-1, false); });
    nnm->addAction(L("Chú thích cuối bài sau"), this, [this] { noteStep(1, true); });
    nnm->addAction(L("Chú thích cuối bài trước"), this, [this] { noteStep(-1, true); });
    auto *shown = small("shownotes", L("Xem chú thích"), "shownotes");
    connect(shown, &QToolButton::clicked, this, [this] { showNotes(); });
    group(p.h, L("Cước chú"), {{note, stack({endn, nextn, shown})}});
    auto *look = big("find", L("Tra cứu"), "lookup");
    auto *lk = dropMenu(look);
    const char *sites[] = {"Google", "Wikipedia", "PubMed"};
    for (int i = 0; i < 3; i++) lk->addAction(sites[i], this, [this, i] { openWeb(i + 1); });
    group(p.h, L("Nghiên cứu"), {{look}});
    auto *cite = big("cite", L("Trích dẫn tài liệu"));
    auto *cm = dropMenu(cite);
    connect(cm, &QMenu::aboutToShow, this, [this, cm] { fillCiteMenu(cm); });
    auto *src = small("sources", L("Quản lý nguồn"), "sources");
    connect(src, &QToolButton::clicked, this, [this] { sourcesDialog(); });
    auto *bib = small("biblio", L("Tài liệu tham khảo"), "biblio");
    connect(bib, &QToolButton::clicked, this, [this] { insertBibliography(); ed->setFocus(); });
    auto *styleBox = new QComboBox;
    styleBox->setObjectName("citeStyle");
    styleBox->addItems({"Vancouver", "IEEE", "APA", "Harvard", "MLA", "Chicago"});
    styleBox->setCurrentIndex(qBound(0, QSettings().value("citeStyle", 0).toInt(), 5));
    styleBox->setFocusPolicy(Qt::ClickFocus);
    styleBox->setFixedWidth(104);
    connect(styleBox, &QComboBox::activated, this, [this](int i) { setCiteStyle(i); ed->setFocus(); });
    auto *styleRow = new QWidget;
    auto *sr = new QHBoxLayout(styleRow);
    sr->setContentsMargins(2, 0, 0, 0);
    sr->setSpacing(3);
    auto *stylePic = new QLabel;
    stylePic->setPixmap(icon("citestyle").pixmap(16, 16));
    sr->addWidget(stylePic);
    sr->addWidget(styleBox);
    group(p.h, L("Trích dẫn và tài liệu"), {{cite, stack({src, styleRow, bib})}});
    auto *cross = small("crossref", L("Tham chiếu chéo"), "ref_cross");
    connect(cross, &QToolButton::clicked, this, [this] { crossReference(); });
    auto *caption = big("caption", L("Chú thích hình"), "ref_caption");
    connect(caption, &QToolButton::clicked, this, [this] { captionDialog(); });
    auto *lists = small("tof", L("Danh mục hình"), "ref_lists");
    auto *lm = dropMenu(lists);
    lm->addAction(L("Danh mục bảng"), this, [this] { ed->insertToc("Bảng"); ed->setFocus(); });
    lm->addAction(L("Danh mục hình"), this, [this] { ed->insertToc("Hình"); ed->setFocus(); });
    lm->addAction(L("Nhãn khác..."), this, [this] { otherListDialog(); });
    auto *updf = small("updatetable", L("Cập nhật bảng"), "ref_updatelists");
    connect(updf, &QToolButton::clicked, this, [this] { ed->updateTocs(); ed->setFocus(); });
    group(p.h, L("Chú thích"), {{caption, stack({lists, updf, cross})}});
    auto *mark = big("mark", L("Đánh dấu mục"));
    connect(mark, &QToolButton::clicked, this, [this] { markEntry(); });
    auto *index = small("index", L("Chèn chỉ mục"), "index");
    connect(index, &QToolButton::clicked, this, [this] { insertIndex(); ed->setFocus(); });
    auto *updi = small("updatetable", L("Cập nhật chỉ mục"), "ref_updateindex");
    connect(updi, &QToolButton::clicked, this, [this] { insertIndex(); ed->setFocus(); });
    group(p.h, L("Chỉ mục"), {{mark, stack({index, updi})}});
    auto *markc = big("markcite", L("Đánh dấu căn cứ"), "markcite");
    connect(markc, &QToolButton::clicked, this, [this] { markCitation(); });
    auto *toa = small("toa", L("Bảng căn cứ"), "toa");
    connect(toa, &QToolButton::clicked, this, [this] { insertAuthorities(true); });
    auto *updt = small("updatetable", L("Cập nhật"), "ref_updatetoa");
    connect(updt, &QToolButton::clicked, this, [this] { insertAuthorities(false); });
    group(p.h, L("Bảng căn cứ"), {{markc, stack({toa, updt})}});
    return p.done();
}

// ---------- Gửi thư ----------
QWidget *MainWindow::mailingsTab() {
    Page p;
    auto act = [this](const QString &kind, const QString &text, std::function<void()> fn) {
        auto *b = big(kind, text);
        connect(b, &QToolButton::clicked, this, [fn] { fn(); });
        return b;
    };
    auto fields = [this](const QString &kind, const QString &text, int type) {
        auto *b = big(kind, text);
        auto *m = dropMenu(b);
        connect(m, &QMenu::aboutToShow, this, [this, m, type] { fillFieldMenu(m, type); });
        return b;
    };
    group(p.h, L("Tạo"), {{act("envelope", L("Phong bì"), [this] { envelopeDialog(); }), act("labels", L("Nhãn thư"), [this] { labelsDialog(); })}});
    group(p.h, L("Bắt đầu trộn thư"), {{act("mailmerge", L("Trộn thư"), [this] { loadRecipients(); }),
                                       act("recipients", L("Người nhận"), [this] { loadRecipients(); }),
                                       act("editlist", L("Sửa danh sách"), [this] { editRecipients(); })}});
    group(p.h, L("Viết và chèn trường"), {{fields("address", L("Khối địa chỉ"), 2), fields("greeting", L("Dòng chào"), 1), fields("mergefield", L("Chèn trường"), 0)}});
    group(p.h, L("Xem trước kết quả"), {{act("preview", L("Xem trước kết quả"), [this] { mergePreview(); })}});
    group(p.h, L("Hoàn tất"), {{act("finish", L("Hoàn tất"), [this] { mergeFinish(); })}});
    return p.done();
}

// ---------- Xem lại ----------
QWidget *MainWindow::reviewTab() {
    Page p;
    auto act = [this](const QString &kind, const QString &text, const QString &name, std::function<void()> fn) {
        auto *b = big(kind, text, name);
        connect(b, &QToolButton::clicked, this, [this, fn] { fn(); ed->setFocus(); });
        return b;
    };
    auto *lang = big("language", L("Ngôn ngữ soát lỗi"));
    auto *lm = dropMenu(lang);
    connect(lm, &QMenu::aboutToShow, this, [this, lm] { fillLanguageMenu(lm); });
    group(p.h, L("Soát lỗi"), {{act("spell", L("Chính tả"), "spell", [this] { spellingDialog(); }),
                              act("book", L("Từ đồng nghĩa"), "thesaurus", [this] { thesaurusDialog(); }),
                              act("wordcount", L("Đếm từ"), "wordcount", [this] { wordCountDialog(); })}});
    group(p.h, L("Giọng đọc"), {{act("speaker", L("Đọc to"), "speak", [this] { readAloud(); })}});
    group(p.h, L("Ngôn ngữ"), {{lang}});
    auto *showc = big("showcomments", L("Hiện bình luận"), "showcomments");
    showc->setCheckable(true);
    showc->setChecked(commentDock && !commentDock->isHidden());
    connect(showc, &QToolButton::clicked, this, [this](bool on) { showComments(on); });
    group(p.h, L("Trợ năng"), {{act("access", L("Kiểm tra trợ năng"), "access", [this] { accessibilityDialog(); })}});
    auto del = [this](const QString &kind, const QString &text, const QString &name, std::function<void()> fn) {
        auto *x = small(kind, text, name);
        connect(x, &QToolButton::clicked, this, [this, fn] { fn(); ed->setFocus(); });
        return x;
    };
    auto *nav = new QWidget;
    auto *nv = new QVBoxLayout(nav);
    nv->setContentsMargins(0, 0, 0, 0);
    nv->setSpacing(1);
    nv->addWidget(del("cross", L("Xoá bình luận"), "rev_del", [this] { deleteComment(); }));
    nv->addWidget(del("prevc", L("Bình luận trước"), "rev_prev", [this] { commentStep(-1); }));
    nv->addWidget(del("nextc", L("Bình luận sau"), "rev_next", [this] { commentStep(1); }));
    group(p.h, L("Bình luận"), {{act("newc", L("Thêm mới"), "rev_new", [this] { addComment(); }), nav, showc}});
    auto *track = big("trackchg", L("Theo dõi thay đổi"), "track");
    track->setCheckable(true);
    track->setChecked(ed->doc.tracking);
    connect(track, &QToolButton::clicked, this, [this](bool on) {
        if (!on && ed->doc.protection == "trackedChanges" && protectedByPassword()) { sync(); return; }
        ed->doc.tracking = on;
        ed->modified = true;
        sync();
        ed->setFocus();
    });
    bTrack = track;
    auto *mode = new QComboBox;
    mode->setObjectName("markupMode");
    mode->addItems({L("Mọi đánh dấu"), L("Đánh dấu đơn giản"), L("Không đánh dấu"), L("Bản gốc")});
    mode->setCurrentIndex(ed->markup);
    mode->setFocusPolicy(Qt::ClickFocus);
    mode->setFixedWidth(148);
    connect(mode, &QComboBox::activated, this, [this](int i) { ed->setMarkup(i); ed->setFocus(); });
    auto *sm = small("showmarkup", L("Hiện đánh dấu"), "showmarkup");
    auto *smm = dropMenu(sm);
    auto *a1 = smm->addAction(L("Bình luận"), this, [this](bool on) { showComments(on); });
    auto *a2 = smm->addAction(L("Chèn và xoá"), this, [this, mode](bool on) { ed->setMarkup(on ? 0 : 2); mode->setCurrentIndex(ed->markup); });
    for (QAction *x : {a1, a2}) x->setCheckable(true);
    connect(smm, &QMenu::aboutToShow, this, [this, a1, a2] {
        a1->setChecked(commentDock && !commentDock->isHidden());
        a2->setChecked(ed->markup < 2);
    });
    auto *rp = small("reviewpane", L("Ngăn sửa đổi"), "reviewpane");
    rp->setCheckable(true);
    rp->setChecked(revisionDock && !revisionDock->isHidden());
    connect(rp, &QToolButton::clicked, this, [this](bool on) { showRevisions(on); });
    auto column = [](const QList<QWidget *> &items) {
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(1);
        for (QWidget *x : items) v->addWidget(x);
        v->addStretch();
        return w;
    };
    group(p.h, L("Theo dõi"), {{track, column({mode, sm, rp})}});
    auto decide = [this](const QString &kind, const QString &text, bool accept) {
        auto *b = big(kind, text, kind);
        connect(b, &QToolButton::clicked, this, [this, accept] { ed->resolveHere(accept); ed->setFocus(); });
        auto *m = new QMenu(b);
        m->addAction(accept ? L("Chấp nhận thay đổi này") : L("Từ chối thay đổi này"), this, [this, accept] { ed->resolveHere(accept); });
        m->addAction(accept ? L("Chấp nhận tất cả") : L("Từ chối tất cả"), this, [this, accept] { ed->resolveAll(accept); });
        b->setMenu(m);
        b->setPopupMode(QToolButton::MenuButtonPopup);
        b->setMinimumWidth(64);
        return b;
    };
    group(p.h, L("Thay đổi"), {{decide("accept", L("Chấp nhận"), true), decide("reject", L("Từ chối"), false),
                              act("prevc", L("Thay đổi trước"), "chg_prev", [this] { ed->nextChange(-1); }),
                              act("nextc", L("Thay đổi sau"), "chg_next", [this] { ed->nextChange(1); })}});
    group(p.h, L("So sánh"), {{act("compare", L("So sánh"), "compare", [this] { compareDialog(); })}});
    auto *lock = big("restrict", L("Hạn chế chỉnh sửa"), "restrict");
    lock->setCheckable(true);
    lock->setChecked(ed->doc.protection == "readOnly");
    connect(lock, &QToolButton::clicked, this, [this](bool on) { restrictEditing(on); });
    bLock = lock;
    auto *pwd = big("password", L("Đặt mật khẩu"), "restrict");
    connect(pwd, &QToolButton::clicked, this, [this] { passwordDialog(); });
    group(p.h, L("Bảo vệ"), {{lock, pwd}});

    return p.done();
}

// ---------- Xem ----------
QWidget *MainWindow::viewTab() {
    Page p;
    auto act = [this](QToolButton *b, std::function<void()> fn) {
        connect(b, &QToolButton::clicked, this, [this, fn] { fn(); ed->setFocus(); });
        return b;
    };
    auto view = [this](const QString &kind, const QString &text, const QString &name, int mode) {
        auto *v = big(kind, text, name);
        v->setCheckable(true);
        v->setChecked(ed->viewMode == mode);
        connect(v, &QToolButton::clicked, this, [this, mode] { setViewMode(mode); ed->setFocus(); });
        return v;
    };
    group(p.h, L("Chế độ xem"), {{act(big("readmode", L("Chế độ đọc")), [this] { readMode(true); }), view("printlayout", L("Bố cục trang in"), "view_print", 0),
                                 view("weblayout", L("Chế độ web"), "view_web", 1),
                                 act(big("outline", L("Dàn ý")), [this] { showNavigation(true); }), view("draft", L("Bản nháp"), "view_draft", 2)}});
    group(p.h, L("Tập trung"), {{act(big("focus", L("Tập trung"), "focus"), [this] { focusMode(true); })}});
    auto *nav = small("nav", L("Khung điều hướng"), "navpane");
    nav->setCheckable(true);
    nav->setChecked(navDock && !navDock->isHidden());
    connect(nav, &QToolButton::toggled, this, [this](bool on) { showNavigation(on); });
    auto *ruler = small("ruler", L("Thước kẻ"), "ruler");
    ruler->setCheckable(true);
    ruler->setChecked(ed->ruler);
    connect(ruler, &QToolButton::toggled, this, [this](bool on) { ed->ruler = on; ed->viewport()->update(); });
    auto *gridl = small("table", L("Đường lưới"), "gridlines");
    gridl->setCheckable(true);
    gridl->setChecked(ed->showGrid);
    connect(gridl, &QToolButton::toggled, this, [this](bool on) { ed->showGrid = on; ed->viewport()->update(); });
    group(p.h, L("Hiển thị"), {{ruler}, {gridl}, {nav}});
    group(p.h, L("Thu phóng"), {{act(big("zoom", L("Thu phóng"), "zoomdlg"), [this] {
        bool ok;
        const int z = QInputDialog::getInt(this, L("Thu phóng"), "%", zoomSlider->value(), 50, 200, 10, &ok);
        if (ok) zoomSlider->setValue(z);
    }), act(big("doc100", "100%", "zoom100"), [this] { zoomSlider->setValue(100); }),
        act(big("onepage", L("Một trang"), "onepage"), [this] { fitPage(false); }),
        act(big("pagewidth", L("Vừa bề rộng"), "pagewidth"), [this] { fitPage(true); })}});
    group(p.h, L("Cửa sổ"), {{act(big("window", L("Cửa sổ mới"), "newwindow"), [this] {
        auto *w = new MainWindow;
        w->setAttribute(Qt::WA_DeleteOnClose);
        w->show();
    })}});
    return p.done();
}

// ---------- Trợ giúp ----------
QWidget *MainWindow::helpTab() {
    Page p;
    auto act = [this](QToolButton *b, std::function<void()> fn) {
        connect(b, &QToolButton::clicked, this, fn);
        return b;
    };
    group(p.h, L("Trợ giúp"), {{act(big("keyboard", L("Phím tắt"), "shortcuts"), [this] { shortcutsDialog(); }),
                               act(big("info", L("Giới thiệu"), "about"), [this] { about(); })}});
    return p.done();
}

QWidget *MainWindow::tableToolsTab() {
    Page p;
    auto op = [this](const QString &k, const QString &t, int n) {
        auto *b = big(k, t);
        connect(b, &QToolButton::clicked, this, [this, n] { ed->tableOp(n); ed->setFocus(); });
        return b;
    };
    group(p.h, L("Chọn"), {{op("tablesel", L("Chọn bảng"), 5)}});
    group(p.h, L("Hàng và cột"), {{op("rowadd", L("Thêm hàng"), 0), op("coladd", L("Thêm cột"), 1), op("rowdel", L("Xoá hàng"), 2), op("coldel", L("Xoá cột"), 3)}});
    auto *merge = big("merge", L("Gộp ô"), "tbl_merge");
    connect(merge, &QToolButton::clicked, this, [this] { ed->mergeCells(); ed->setFocus(); });
    auto *split = big("split", L("Tách ô"), "tbl_split");
    connect(split, &QToolButton::clicked, this, [this] { ed->splitCell(); ed->setFocus(); });
    group(p.h, L("Gộp"), {{merge, split}});
    group(p.h, L("Bảng"), {{op("tabledel", L("Xoá bảng"), 4)}});
    return p.done();
}
