// Vùng soạn thảo: tự dàn trang, con trỏ, vùng chọn, hoàn tác.
#pragma once
#include "doc.h"
#include <QSet>
#include <QtWidgets>
#include <functional>

struct Pos {
    int b = 0, c = -1, o = 0;  // khối, ô bảng (-1 nếu không), vị trí ký tự
    bool operator==(const Pos &x) const { return b == x.b && c == x.c && o == x.o; }
    bool operator!=(const Pos &x) const { return !(*this == x); }
    bool operator<(const Pos &x) const { return std::tie(b, c, o) < std::tie(x.b, x.c, x.o); }
};

struct Laid {
    double capWidth = 0;  // chỗ chừa cho chữ hoa đầu đoạn
    QTextLayout layout;
    double width = -1, height = 0;
    double grid = 0;  // lưới dòng dùng lúc dàn
    QVector<double> tops, heights, spill;  // spill: phần giãn dòng thêm được phép tràn xuống lề dưới (như Word)
    QVector<QPair<int, std::shared_ptr<struct Embed>>> embeds;  // công thức, bảng lồng
};

struct Placed {  // một dòng đã xếp lên trang
    int page, b, c, line;
    double x, y, h, w;  // đơn vị dàn trang, tính từ góc trang
    int rot = 0;        // chữ dọc trong ô: -90 đọc từ dưới lên, 90 từ trên xuống
    double px = 0, py = 0;  // gốc xoay; khi rot khác 0 thì x, y tính trong hệ đã xoay
    double cut0 = 0, cut1 = 0;  // dòng cao hơn trang (bảng lồng): chỉ hiện đoạn [cut0, cut1] tính từ đỉnh dòng
    QTransform turn() const { return rot ? QTransform().translate(px, py).rotate(rot) : QTransform(); }
};
struct PageGeo {  // khổ và lề của từng trang (point)
    double w = 595.3, h = 841.9, left = 72, right = 72, top = 72, bottom = 72, headerDist = 35.4, footerDist = 35.4;
    double textW() const { return w - left - right; }
    int sec = 0;
    bool first = false;  // trang đầu của phân đoạn
    bool fixedTop = false, fixedBottom = false;
};
struct NoteBox {  // một cước chú đặt ở chân trang
    int page, id;
    std::shared_ptr<QTextLayout> text;
    double y, h;
    int from = 0, to = -1;  // cước chú dài chia nhiều trang: chỉ vẽ các dòng [from, to)
    double x = 0;           // lệch ngang so với lề trái: cước chú nằm dưới cột của nó
    int col = -1;           // cột chứa cước chú khi văn bản chia cột (-1: trải cả bề ngang)
};
struct Deco {  // ảnh, ô bảng, ngắt trang, nền đoạn
    int page, b, c;
    QRectF r;
};

QFont qfontFor(const CharFmt &c);

class Editor : public QAbstractScrollArea {
    Q_OBJECT
public:
    void endUndoStep() { lastMerge = 0; }  // lần gõ sau thành một bước hoàn tác riêng
    explicit Editor(QWidget *parent = nullptr);
    Doc doc;
    Pos cur, anc;
    double zoom = 1.0;
    int wheelRest = 0;  // phần lăn chuột chưa đủ một nấc (bàn di chuột)
    bool showMarks = false, modified = false, showGrid = false, readOnly = false, ruler = false;
    int markup = 0;    // 0 mọi đánh dấu, 1 đơn giản, 2 không đánh dấu, 3 bản gốc
    int viewMode = 0;  // 0 bố cục trang in, 1 trang web, 2 bản nháp
    QString author;
    QString authorName() const;
    QString revNow(bool del) const;
    bool hasChanges() const;
    void resolveAll(bool accept);
    bool resolveHere(bool accept);
    bool nextChange(int dir, bool here = false);
    void setMarkup(int mode);
    void setViewMode(int mode);
    int compareWith(const Doc &other);
    QString wordAt(const Pos &p, int *from = nullptr, int *to = nullptr) const;
    void replaceRange(const Pos &a, const Pos &z, const QString &text);

    QVariant inputMethodQuery(Qt::InputMethodQuery) const override;
    void reset(const Doc &d);
    void relayout();
    void setShowMarks(bool on);
    int pageCount() const { return pages; }
    QSizeF pageSize(int i) const { return {geo(i).w, geo(i).h}; }  // khổ trang thứ i (point)
    int wordCount() const;
    bool hasSel() const { return cur != anc; }
    CharFmt currentFmt() const;
    ParaFmt currentPara() const;
    const Para *paraAt(const Pos &p) const;
    Para &editPara(const Pos &p) { return para(p); }  // chỉ dùng bên trong change()
    // công thức ngay tại (hoặc ngay trước) vị trí p; trả về đoạn chữ giữ nó
    bool equationAt(const Pos &p, Pos *from, Pos *to, QString *raw = nullptr) const;
    // đoạn giữ nguyên tại p mà XML khớp điều kiện (biểu đồ, SmartArt, bảng lồng...)
    bool rawAt(const Pos &p, const std::function<bool(const QString &)> &match, Pos *from, Pos *to, QString *raw = nullptr) const;
    bool chartAt(const Pos &p, Pos *from = nullptr, Pos *to = nullptr, QString *raw = nullptr) const {
        return rawAt(p, [](const QString &x) { return x.contains(QLatin1String("<c:chart ")) && x.startsWith(QLatin1String("<w:r")); }, from, to, raw);
    }

    // chỉnh sửa
    void change(std::function<void()> fn, int mergeKind = 0);
    void commitTyping();  // chốt chữ đang gõ dở qua bộ gõ
    void insertText(const QString &s, int mergeKind = 0);
    void newParagraph();
    void deleteSelection();
    void backspace(bool forward, bool word = false);
    void formatChars(std::function<void(CharFmt &)> fn);
    void formatParas(std::function<void(ParaFmt &)> fn);
    void setStyle(int s);
    void clearFormatting();
    void changeCase(int mode);
    void sortParagraphs();
    void insertBlock(const Block &b);
    void insertPageBreak();
    void insertColumnBreak();
    void insertFloat(Picture pic);
    bool selectedObject() const { return doc.blocks[cur.b].kind == Block::Image; }
    void setWrap(int wrap);
    void placeObject(int h, int v);   // h, v: 0 đầu, 1 giữa, 2 cuối, -1 giữ nguyên
    void zOrder(int dir);
    void rotateObject(double deg);
    void addComment(const QString &author, const QString &text);
    void removeComment(int index);
    void insertBlankPage();
    void insertCover(const QString &title, const QString &sub, const QString &author, int design = 0);
    bool removeCover();
    void insertTable(int rows, int cols);
    bool insertImage(const QImage &img, const QByteArray &bytes = {}, const QString &ext = "png");
    bool smartArtAt(const Pos &p, Pos *from = nullptr, Pos *to = nullptr, QString *raw = nullptr) const {
        return rawAt(p, [](const QString &x) { return x.startsWith(QLatin1String("<w:r")) && x.contains(QLatin1String("<dgm:relIds ")); }, from, to, raw);
    }
    void insertIntoCell(const Block &b);  // ảnh hoặc bảng đặt ngay trong ô đang đứng
    bool nestedAt(const Pos &p, Pos *from = nullptr, Pos *to = nullptr, QString *raw = nullptr) const {
        return rawAt(p, [](const QString &x) { return x.startsWith(QLatin1String("</w:p>")) && x.contains(QLatin1String("<w:tbl")); }, from, to, raw);
    }
    bool inlinePictureAt(const Pos &p, Pos *from = nullptr, Pos *to = nullptr, QString *raw = nullptr) const {
        return rawAt(p, [](const QString &x) { return x.startsWith(QLatin1String("<w:r")) && x.contains(QLatin1String("<a:blip ")) && x.contains(QLatin1String("<wp:inline")) && !x.contains(QLatin1String("<wps:")); }, from, to, raw);
    }
    void resizeInline(const Pos &p, double widthPt);
    double cellWidth() const;  // bề rộng chữ của ô đang đứng (point)
    void tableOp(int op);  // 0 thêm hàng,1 thêm cột,2 xoá hàng,3 xoá cột,4 xoá bảng,5 chọn bảng
    bool inTable() const { return doc.blocks[cur.b].kind == Block::Table; }

    // ô gộp
    void mergeCells();
    void splitCell();
    // cước chú
    void insertFootnote(const QString &text, bool endnote = false);
    int footnoteAtCursor() const;
    void editFootnote(int id, const QString &text);
    // chú thích hình/bảng, mục lục
    void insertCaption(const QString &label, const QString &text);
    // caption rỗng: mục lục theo tiêu đề; khác rỗng: danh mục theo nhãn. Tiêu đề rỗng: dùng tên mặc định.
    bool insertToc(const QString &caption = {}, const QString &title = {});
    int updateTocs();                             // số mục lục đã cập nhật
    bool hasToc() const;
    // phân đoạn
    bool insertSectionBreak(bool continuous);
    void removeSectionBreak();
    void setPageNumbering(const QString &fmt, int start);  // start < 1: đánh tiếp
    QString pageLabel(int page) const { return page >= 0 && page < pageLabels.size() ? pageLabels[page] : QString::number(page + 1); }
    int pageOfBlock(int b) const;
    void applyTheme(const Theme &t);
    void setPage(const PageSetup &p);
    void undo();
    void redo();
    void copy();
    void cut();
    void paste();
    void selectAll();
    void select(const Pos &a, const Pos &c);
    bool findNext(const QString &s, bool cs, bool backward = false);
    int replaceAll(const QString &what, const QString &with, bool cs);
    bool replaceCurrent(const QString &what, const QString &with, bool cs);
    void gotoBookmark(const QString &name);

    void paintPage(QPainter &p, int page, bool screen);
    bool render(QPagedPaintDevice &dev, double dpi, int from = 1, int to = 0);
    bool exportPdf(const QString &path);
    void setZoom(double z);
    void ensureVisible();

signals:
    void zoomRequested(int percent);
    void stateChanged();
    void headerFooterRequested();
    void released();
    void editShape();
    void editEquation();
    void editChart();
    void editNestedTable();
    void editSmartArt();
    void editNoteRequested(int id);
    void notice(const QString &text);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    void inputMethodEvent(QInputMethodEvent *) override;
    bool event(QEvent *) override;
    void wheelEvent(QWheelEvent *) override;

private:
    struct Snap { QVector<Block> blocks; QString header, footer; int pageNum; bool diffFirst; Pos cur, anc; PageSetup page; Theme theme; QVector<CharFmt> formats; QVector<Comment> comments; QMap<int, QString> notes, noteRaw; QString finalPgNum, finalType; QVector<ParaFmt> cellParas;
        // Bước đã thu gọn (at >= 0): blocks chỉ giữ các khối cũ tại at, thay cho newCount khối của bản mới hơn liền sau.
        int at = -1, newCount = 0;
        int formatCount = -1;  // >= 0: formats là đoạn đầu của bản mới hơn, chỉ cần nhớ độ dài
        qsizetype bytes = 0; };
    // Ngăn hoàn tác: chỉ bản trên cùng là đầy đủ, các bản dưới chỉ giữ phần khác với bản ngay trên nó,
    // nên giữ được hàng nghìn bước mà bộ nhớ không phình theo cỡ tài liệu.
    class History {
    public:
        void push(const Snap &s);
        Snap takeLast();
        void clear() { list.clear(); total = 0; }
        bool isEmpty() const { return list.isEmpty(); }
        qsizetype count() const { return list.size(); }
        qsizetype used() const { return total; }
    private:
        QList<Snap> list;
        qsizetype total = 0;
    };
    History undoStack, redoStack;
    int lastMerge = 0;
    int pages = 1;
    int typingFmt = -1;
    QString preedit;
    QVector<Placed> lines;
    QVector<Deco> boxes;
    QHash<QString, QString> labels;  // "b" -> số/dấu đầu dòng
    QHash<int, double> labelBack;    // khối -> khoảng từ số đến chữ (danh sách theo tệp gốc)
    QVector<NoteBox> noteBoxes;
    QStringList pageLabels;          // số trang hiển thị (theo phân đoạn)
    QVector<int> pageNumbers;
    QVector<PageGeo> geos;           // khổ từng trang
    QVector<double> pageTops;        // tổng chiều cao các trang đứng trước (point)
    double widest = 595.3;
    QVector<SectInfo> sections;
    double grid = 0, gridChar = 0;  // lưới của phân đoạn đang dàn (đơn vị dàn trang), 0: không có
    QVector<QPair<int, QLineF>> columnRules;               // đường kẻ giữa cột
    QSet<int> blankPages;                                  // trang trắng chèn do ngắt phân đoạn trang chẵn/lẻ
    QHash<int, int> sectStart;                             // phân đoạn -> trang nó bắt đầu
    struct HeadRef { int page; QString style, text, named, number; };
    QVector<HeadRef> headings;                             // cho trường STYLEREF
    PageGeo geo(int page) const { return geos.isEmpty() ? PageGeo() : geos[qBound(0, page, int(geos.size()) - 1)]; }
    PageGeo sectGeo(int sec) const;
    int pageAt(double viewY) const;
    void paintHeaderFooter(QPainter &g, int page, bool screen);
    // Đầu/cuối trang có ảnh, bảng: dàn bằng một Editor phụ; height = chiều cao nội dung (đơn vị dàn trang)
    QString hfMark(ushort mark, int page) const;
    Editor *hfView(const QString &ref, int page, const PageGeo &g, bool header, double *height);
    void paintRichHeaderFooter(QPainter &g, int page);
    QHash<QString, QPair<std::shared_ptr<Editor>, double>> hfViews;
    double contentBottom(int blocks = INT_MAX) const;  // blocks: chỉ tính chừng ấy khối đầu
    double marginTop = -1, marginBottom = -1;  // Editor phụ của đầu/cuối trang: lề thật của trang (point)
    void placeFloating(Picture &p, int page, double column, double columnW, double anchor);
    bool keptHeaders() const { return !doc.hfParts.isEmpty() && doc.header == doc.headerOrig && doc.footer == doc.footerOrig && doc.pageNum == doc.pageNumOrig; }
    QString hfRef(int page, const char *kind) const;
    QVector<Block> makeToc(const QString &instr, const QString &caption);
    void fillTocPages(int from, int count);
    void placeBlocks(const QVector<Block> &blocks, int at);
    int sectionEnd() const;          // khối kết thúc phân đoạn chứa con trỏ, -1 nếu là phân đoạn cuối

    Snap snap() const { return {doc.blocks, doc.header, doc.footer, doc.pageNum, doc.diffFirst, cur, anc, doc.page, doc.theme, doc.formats, doc.comments, doc.notes, doc.noteRaw, doc.finalPgNum, doc.finalType, doc.cellParas}; }
    void restore(const Snap &s);
    Para &para(const Pos &p);
    // kiểu s: theo định nghĩa trong tệp nếu có, không thì theo bộ định dạng của tài liệu
    void styleInto(int s, ParaFmt &p, CharFmt &c) const;
    const ParaFmt &segmentPara(const Para &p, int at) const;  // đoạn trong ô chứa vị trí at
    void formatSegments(Para &p, const std::function<void(ParaFmt &)> &fn);
    bool textual(const Pos &p) const { return doc.blocks[p.b].kind == Block::Text || doc.blocks[p.b].kind == Block::Table; }
    Pos first() const { return {0, doc.blocks[0].kind == Block::Table ? 0 : -1, 0}; }
    Pos lastPos() const;
    bool step(Pos &p, int dir) const;
    void forParas(std::function<void(const Pos &, Para &, int, int)> fn);
    // fit(dòng, cao, x, rộng): chọn chỗ cho dòng khi phải tránh hình
    Laid *lay(Para &p, double width, const std::function<void(int, double, double &, double &, bool &)> &fit = {});
    double scale() const { return zoom * 96.0 / 72.0 / K; }
    QPointF pageOrigin(int page) const;
    Pos hit(const QPointF &viewPos, bool *onBox = nullptr);
    int lineOf(const Pos &p) const;
    QRectF caretRect(const Pos &p) const;
    void moveTo(const Pos &p, bool keep);
    void vertical(int dir, bool keep);
    void updateBars();
    void delRange(Pos a, Pos b, bool keepFloats = false);
    int markDeleted(Para &p, int from, int to);
    void trackDelete(Pos a, Pos z);
    bool deletedAt(const Para &p, int i) const;
    int resolveRange(Para &p, int from, int to, bool accept);
    struct Excl { int page; QRectF r; bool both; bool split = false; };  // split: chữ chảy cả hai bên
    QHash<int, double> anchorY;  // khối nổi -> toạ độ neo (đơn vị dàn trang)
    int drag = 0;                // 0 không, 1 di chuyển, 2 đổi cỡ
    bool dragged = false;
    QPointF dragFrom;
    Picture dragPic;
    QRectF objectRect(int b, int *page = nullptr) const;
    void reanchor();
    void paintObject(QPainter &g, const Deco &d, bool screen, bool selected);
};
