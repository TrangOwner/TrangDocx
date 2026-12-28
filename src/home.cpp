// Màn hình Home kiểu Word: Mới (mẫu), Gần đây, Ghim, Mở.
#include "i18n.h"
#include "mainwindow.h"
#include "ribbon.h"

namespace {

// Dựng tài liệu mẫu: mỗi dòng là một đoạn
struct Maker {
    Doc d;
    bool first = true;
    Maker(const Theme &t) : d(Doc::withTheme(t)) {}
    void add(const QString &text, int style = Normal, int align = -1, bool bold = false, double size = 0, double before = -1) {
        Block b;
        CharFmt c;
        applyStyle(style, b.para.pf, c, d.theme);
        if (align >= 0) b.para.pf.align = align;
        if (bold) c.bold = true;
        if (size > 0) c.size = size;
        if (before >= 0) b.para.pf.before = before;
        const int f = d.intern(c);
        b.para.insert(0, text, f);
        b.para.endFmt = f;
        if (first) { d.blocks.clear(); first = false; }
        d.blocks.append(b);
    }
    void bullet(const QString &text) {
        add(text);
        d.blocks.last().para.pf.list = 1;
    }
    void pageBreak() {
        Block b;
        b.kind = Block::Break;
        d.blocks.append(b);
    }
    Doc done() { d.normalize(); return d; }
};

struct Template {
    QString name;
    std::function<Doc(const Theme &)> make;
};

void margins(Doc &d, double t, double b, double l, double r) {
    const double cm = 72 / 2.54;
    d.page.top = t * cm; d.page.bottom = b * cm; d.page.left = l * cm; d.page.right = r * cm;
}

QList<Template> templates() {
    QList<Template> list;
    list.append({L("Tài liệu trống"), [](const Theme &t) { return Doc::withTheme(t); }});
    list.append({L("Trống, không giãn dòng"), [](const Theme &t) {
        Theme x = t; x.spacing = 1.0; x.after = 0; return Doc::withTheme(x); }});
    list.append({L("Luận văn"), [](const Theme &) {
        Maker m({"Times New Roman", "Times New Roman", 14, 1.5, 0, 0xff000000});
        m.add(L("BỘ GIÁO DỤC VÀ ĐÀO TẠO"), Normal, 1, true);
        m.add(L("TÊN CƠ SỞ ĐÀO TẠO"), Normal, 1, true);
        m.add(L("HỌ VÀ TÊN HỌC VIÊN"), Normal, 1, true, 14, 90);
        m.add(L("TÊN ĐỀ TÀI LUẬN VĂN"), Title, 1, true, 18, 60);
        m.add(L("LUẬN VĂN CHUYÊN KHOA CẤP II"), Normal, 1, true, 14, 40);
        m.add(L("Địa danh - Năm"), Normal, 1, false, 14, 220);
        m.pageBreak();
        for (const QString &h : {QString(L("ĐẶT VẤN ĐỀ")), QString(L("CHƯƠNG 1. TỔNG QUAN TÀI LIỆU")), QString(L("CHƯƠNG 2. ĐỐI TƯỢNG VÀ PHƯƠNG PHÁP NGHIÊN CỨU")),
                                 QString(L("CHƯƠNG 3. KẾT QUẢ NGHIÊN CỨU")), QString(L("CHƯƠNG 4. BÀN LUẬN")), QString(L("KẾT LUẬN")), QString(L("TÀI LIỆU THAM KHẢO"))}) {
            m.add(h, H1, 1);
            m.add("");
        }
        Doc d = m.done();
        margins(d, 3.5, 3, 3.5, 2);
        d.pageNum = 2;
        d.diffFirst = true;
        return d; }});
    list.append({L("Công văn hành chính"), [](const Theme &) {
        Maker m({"Times New Roman", "Times New Roman", 14, 1.0, 6, 0xff000000});
        m.add(L("CỘNG HOÀ XÃ HỘI CHỦ NGHĨA VIỆT NAM"), Normal, 1, true, 13);
        m.add(L("Độc lập - Tự do - Hạnh phúc"), Normal, 1, true);
        m.add(L("........, ngày ..... tháng ..... năm ......"), Normal, 2, false, 13, 6);
        m.add(L("TÊN VĂN BẢN"), Normal, 1, true, 14, 24);
        m.add(L("Kính gửi: ................................................"), Normal, 1, false, 14, 12);
        m.add(L("Nội dung văn bản."), Normal, 3, false, 14, 12);
        m.add(L("Trân trọng./."), Normal, 0);
        m.add(L("NGƯỜI LÀM ĐƠN"), Normal, 2, true, 14, 30);
        m.add(L("(Ký, ghi rõ họ tên)"), Normal, 2);
        Doc d = m.done();
        margins(d, 2, 2, 3, 2);
        return d; }});
    list.append({L("Sơ yếu lý lịch"), [](const Theme &) {
        Maker m({"Carlito", "Carlito", 11, 1.1, 4, 0xff2e74b5});
        m.add(L("Họ và tên"), Title, 0);
        m.add(L("Điện thoại  •  Email  •  Địa chỉ"));
        m.add(L("Mục tiêu nghề nghiệp"), H1);
        m.add(L("Mô tả ngắn gọn mục tiêu của bạn."));
        m.add(L("Kinh nghiệm"), H1);
        m.add(L("Chức danh, nơi làm việc"), H3);
        m.bullet(L("Công việc và thành tích chính"));
        m.add(L("Học vấn"), H1);
        m.bullet(L("Bằng cấp, trường, năm"));
        m.add(L("Kỹ năng"), H1);
        m.bullet(L("Ngoại ngữ, tin học"));
        return m.done(); }});
    list.append({L("Báo cáo"), [](const Theme &) {
        Maker m({"Carlito", "Carlito", 12, 1.15, 8, 0xff1f4d78});
        m.add(L("Tên báo cáo"), Title);
        m.add(L("Người thực hiện - ngày tháng"), Subtitle);
        m.add(L("1. Giới thiệu"), H1);
        m.add(L("Nội dung."));
        m.add(L("2. Kết quả"), H1);
        m.add(L("Nội dung."));
        m.add(L("3. Kết luận"), H1);
        m.add(L("Nội dung."));
        return m.done(); }});
    return list;
}

QPixmap thumbnail(const Doc &d, int w) {
    Editor ed;
    ed.resize(900, 700);
    ed.reset(d);
    const double k = w / d.page.w;
    QImage img(w * 2, int(d.page.h * k) * 2, QImage::Format_RGB32);
    img.fill(Qt::white);
    QPainter g(&img);
    g.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    g.save();
    g.scale(2 * k / K, 2 * k / K);
    ed.paintPage(g, 0, false);
    g.restore();
    g.setPen(QPen(QColor(200, 198, 196), 2));
    g.drawRect(img.rect().adjusted(1, 1, -1, -1));
    g.end();
    QPixmap pm = QPixmap::fromImage(img);
    pm.setDevicePixelRatio(2);
    return pm;
}

const char *HOME_STYLE = R"(
Home, QWidget#homebody { background:#faf9f8; }
QWidget#rail { background:#f1f0ef; border-right:1px solid #e1dfdd; }
QToolButton#rail { border:0; border-left:3px solid transparent; background:transparent; padding:9px 4px; color:#242424; font-size:13px; }
QToolButton#rail:hover { background:#e4e3e1; }
QToolButton#rail:checked { border-left:3px solid #185abd; background:white; font-weight:bold; }
QLabel#h1 { font-size:24px; font-weight:bold; color:#201f1e; }
QLabel#h2 { font-size:15px; font-weight:bold; color:#323130; }
QToolButton#card { border:1px solid transparent; border-radius:6px; padding:6px; background:transparent; color:#242424; }
QToolButton#card:hover { border-color:#185abd; background:#eef4fc; }
QToolButton#tab { border:0; border-bottom:3px solid transparent; background:transparent; padding:4px 10px; font-size:13px; }
QToolButton#tab:checked { border-bottom:3px solid #185abd; font-weight:bold; }
QTreeWidget { border:0; background:transparent; }
QTreeWidget::item { height:44px; border-bottom:1px solid #edebe9; color:#242424; }
QTreeWidget::item:hover { background:#f0f0f0; }
QTreeWidget::item:selected { background:#e5eefb; color:#000; }
QHeaderView::section { background:transparent; border:0; border-bottom:1px solid #d1d1d1; padding:4px; color:#605e5c; }
)";

}  // namespace

void MainWindow::remember(const QString &file) {
    QSettings s;
    QStringList r = s.value("recent").toStringList();
    const QString abs = QFileInfo(file).absoluteFilePath();
    r.removeAll(abs);
    r.prepend(abs);
    s.setValue("recent", r.mid(0, 40));
}

Home::Home(MainWindow *w) : QWidget(w), win(w) {
    setObjectName("home");
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(HOME_STYLE);
    setFocusPolicy(Qt::StrongFocus);
    auto *h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(0);
    auto *rail = new QWidget;
    rail->setObjectName("rail");
    rail->setFixedWidth(150);
    auto *rv = new QVBoxLayout(rail);
    rv->setContentsMargins(0, 8, 0, 8);
    rv->setSpacing(1);
    auto item = [&](const QString &name, const QString &glyph, const QString &text) {
        auto *b = new QToolButton;
        b->setObjectName("rail");
        b->setProperty("id", name);
        b->setText("  " + text);
        b->setIcon(icon(glyph));
        b->setIconSize({20, 20});
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setCursor(Qt::PointingHandCursor);
        rv->addWidget(b);
        return b;
    };
    auto *back = new QToolButton;
    back->setObjectName("rail");
    back->setProperty("id", "back");
    back->setText(QString("←  ") + L("Trở lại"));
    back->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(back, &QToolButton::clicked, this, &QWidget::hide);
    rv->addWidget(back);
    nav[0] = item("home", "home", L("Trang chủ"));
    nav[1] = item("new", "new", L("Mới"));
    nav[2] = item("open", "open", L("Mở"));
    for (int i = 0; i < 3; i++) {
        nav[i]->setCheckable(true);
        connect(nav[i], &QToolButton::clicked, this, [this, i] { showPage(i); });
    }
    auto later = [this](QToolButton *b, std::function<void()> fn) {  // đóng Home rồi mới làm (có thể dựng lại giao diện)
        connect(b, &QToolButton::clicked, this, [this, fn] { hide(); QTimer::singleShot(0, win, fn); });
    };
    auto line = [&] {
        auto *l = new QFrame;
        l->setFixedHeight(1);
        l->setStyleSheet("background:#d2d0ce;margin:0 12px");
        rv->addSpacing(4);
        rv->addWidget(l);
        rv->addSpacing(4);
    };
    line();
    later(item("save", "save", L("Lưu")), [w] { w->save(); });
    later(item("saveas", "saveas", L("Lưu thành")), [w] { w->saveAs(); });
    later(item("print", "print", L("In")), [w] { w->print(); });
    later(item("pdf", "pdf", L("Xuất PDF")), [w] { w->exportPdfDialog(); });
    later(item("password", "restrict", L("Mật khẩu")), [w] { w->passwordDialog(); });
    rv->addStretch();
    line();
    later(item("about", "info", L("Giới thiệu")), [w] { w->about(); });
    later(item("options", "gear", L("Cài đặt")), [w] { w->settingsDialog(); });
    h->addWidget(rail);

    pages = new QStackedWidget;
    h->addWidget(pages, 1);
    auto page = [&] {
        auto *area = new QScrollArea;
        area->setFrameShape(QFrame::NoFrame);
        area->setWidgetResizable(true);
        auto *body = new QWidget;
        body->setObjectName("homebody");
        auto *v = new QVBoxLayout(body);
        v->setContentsMargins(36, 24, 36, 24);
        v->setSpacing(12);
        area->setWidget(body);
        pages->addWidget(area);
        return v;
    };
    auto label = [](const QString &text, const char *name) {
        auto *l = new QLabel(text);
        l->setObjectName(name);
        return l;
    };
    const Theme theme = win->defaultDocTheme();
    const QList<Template> all = templates();
    auto card = [&](int i) {
        auto *b = new QToolButton;
        b->setObjectName("card");
        b->setProperty("template", i);
        b->setIcon(QIcon(thumbnail(all[i].make(theme), 108)));
        b->setIconSize({108, 153});
        b->setText(all[i].name);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setFixedSize(150, 190);
        b->setCursor(Qt::PointingHandCursor);
        connect(b, &QToolButton::clicked, this, [this, i] { useTemplate(i); });
        return b;
    };
    // Trang Home
    auto *v = page();
    const int hour = QTime::currentTime().hour();
    v->addWidget(label(hour < 11 ? L("Chào buổi sáng") : hour < 18 ? L("Chào buổi chiều") : L("Chào buổi tối"), "h1"));
    v->addWidget(label(L("Mới"), "h2"));
    auto *row = new QHBoxLayout;
    for (int i = 0; i < 4; i++) row->addWidget(card(i));
    row->addStretch();
    v->addLayout(row);
    auto *more = new QToolButton;
    more->setObjectName("tab");
    more->setText(QString(L("Xem thêm mẫu")) + "  →");
    connect(more, &QToolButton::clicked, this, [this] { showPage(1); });
    v->addWidget(more, 0, Qt::AlignRight);
    auto *bar = new QHBoxLayout;
    auto *group = new QButtonGroup(this);
    for (int i = 0; i < 2; i++) {
        auto *t = new QToolButton;
        t->setObjectName("tab");
        t->setProperty("tab", i);
        t->setText(i ? L("Đã ghim") : L("Gần đây"));
        t->setCheckable(true);
        t->setChecked(i == 0);
        group->addButton(t, i);
        bar->addWidget(t);
    }
    connect(group, &QButtonGroup::idClicked, this, [this](int i) { pinnedTab = i; fill(); });
    bar->addStretch();
    filter = new QLineEdit;
    filter->setPlaceholderText(L("Tìm trong danh sách"));
    filter->setFixedWidth(260);
    connect(filter, &QLineEdit::textChanged, this, [this] { fill(); });
    bar->addWidget(filter);
    v->addLayout(bar);
    auto list = [&] {
        auto *t = new QTreeWidget;
        t->setColumnCount(3);
        t->setHeaderLabels({L("Tên"), L("Ngày sửa"), L("Ghim")});
        t->setRootIsDecorated(false);
        t->setMinimumHeight(260);
        t->header()->setStretchLastSection(false);
        t->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        t->setColumnWidth(1, 150);
        t->setColumnWidth(2, 60);
        t->setIconSize({28, 28});
        connect(t, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *it, int col) {
            const QString file = it->data(0, Qt::UserRole).toString();
            if (col == 2) {
                QSettings s;
                QStringList p = s.value("pinned").toStringList();
                if (!p.removeAll(file)) p.prepend(file);
                s.setValue("pinned", p);
                QTimer::singleShot(0, this, [this] { fill(); });
                return;
            }
            hide();
            QTimer::singleShot(0, win, [w = win, file] { w->openRecent(file); });
        });
        return t;
    };
    recent = list();
    v->addWidget(recent, 1);
    empty = label("", "h2");
    empty->setStyleSheet("font-weight:normal;color:#605e5c;font-size:13px");
    v->addWidget(empty);

    // Trang Mới
    v = page();
    v->addWidget(label(L("Mới"), "h1"));
    auto *grid = new QGridLayout;
    for (int i = 0; i < all.size(); i++) grid->addWidget(card(i), i / 4, i % 4);
    grid->setColumnStretch(4, 1);
    v->addLayout(grid);
    v->addStretch();

    // Trang Mở
    v = page();
    v->addWidget(label(L("Mở"), "h1"));
    auto *browse = new QPushButton(L("Duyệt tệp trên máy..."));
    browse->setObjectName("browse");
    browse->setDefault(true);
    connect(browse, &QPushButton::clicked, this, [this] { hide(); QTimer::singleShot(0, win, [w = win] { w->openDialog(); }); });
    v->addWidget(browse, 0, Qt::AlignLeft);
    auto *backups = new QPushButton(L("Bản sao lưu trước khi ghi đè..."));
    connect(backups, &QPushButton::clicked, this, [this] { hide(); QTimer::singleShot(0, win, [w = win] { w->openBackups(); }); });
    v->addWidget(backups, 0, Qt::AlignLeft);
    v->addWidget(label(L("Gần đây"), "h2"));
    opened = list();
    v->addWidget(opened, 1);
    hide();
}

// Home đóng lại thì con trỏ phải về văn bản, không phải về ô cỡ chữ
void Home::showEvent(QShowEvent *e) {
    QWidget::showEvent(e);
    setFocus();
}
void Home::hideEvent(QHideEvent *e) {
    QWidget::hideEvent(e);
    if (!e->spontaneous()) win->ed->setFocus();
}

void Home::useTemplate(int i) {
    const Doc d = templates()[i].make(win->defaultDocTheme());
    hide();
    QTimer::singleShot(0, win, [w = win, d] { w->newFrom(d); });
}

void Home::fill() {
    const QSettings s;
    const QStringList pins = s.value("pinned").toStringList(), rec = s.value("recent").toStringList();
    auto put = [&](QTreeWidget *t, const QStringList &files) {
        t->clear();
        for (const QString &f : files) {
            const QFileInfo fi(f);
            if (!fi.exists() || (!filter->text().isEmpty() && !fi.fileName().contains(filter->text(), Qt::CaseInsensitive))) continue;
            QString dir = fi.absolutePath();
            if (dir.startsWith(QDir::homePath())) dir = "~" + dir.mid(QDir::homePath().size());
            auto *it = new QTreeWidgetItem(t);
            it->setIcon(0, icon("docfile"));
            it->setText(0, fi.fileName() + "\n" + dir);
            it->setData(0, Qt::UserRole, f);
            it->setText(1, QLocale().toString(fi.lastModified(), "dd/MM/yyyy HH:mm"));
            it->setText(2, pins.contains(f) ? "★" : "☆");
            it->setTextAlignment(2, Qt::AlignCenter);
            it->setToolTip(2, pins.contains(f) ? L("Bỏ ghim") : L("Ghim"));
        }
    };
    put(recent, pinnedTab ? pins : rec);
    put(opened, rec);
    empty->setText(recent->topLevelItemCount() ? QString() : pinnedTab ? QString(L("Chưa ghim tệp nào. Bấm ☆ để ghim.")) : QString(L("Chưa có tệp nào mở gần đây.")));
}

void Home::showPage(int i) {
    for (int k = 0; k < 3; k++) nav[k]->setChecked(k == i);
    pages->setCurrentIndex(i);
    fill();
    setGeometry(win->rect());
    show();
    raise();
    setFocus();
}
