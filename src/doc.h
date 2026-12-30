// Mô hình tài liệu: danh sách khối (đoạn văn, ảnh, bảng, ngắt trang).
#pragma once
#include <functional>
#include <memory>
#include <QRegularExpression>
#include <QHash>
#include <QMap>
#include <memory>
#include <QtCore>
#include <QtGui>
#include <memory>

constexpr double K = 4.0;  // đơn vị dàn trang trên mỗi point

// Màu nền hiển thị của <w:shd>: hoa văn pctNN, sọc... được pha giữa màu nét và màu nền. 0 = không tô (trắng).
inline QRgb shadeMix(const QString &val, const QString &color, const QString &fill) {
    auto rgb = [](const QString &s, QRgb dflt) {
        bool ok; const uint v = s.toUInt(&ok, 16);
        return ok && s.size() == 6 ? (0xff000000u | v) : dflt;
    };
    if (val.isEmpty() || val == "clear" || val == "nil") return rgb(fill, 0);
    double p = 0.4;
    if (val == "solid") p = 1;
    else if (val.startsWith("pct")) {
        p = val.mid(3).toInt() / 100.0;
        if (val == "pct12" || val == "pct37" || val == "pct62" || val == "pct87") p += 0.005;
    } else if (val.startsWith("thin")) p = 0.22;
    const QRgb bg = rgb(fill, qRgb(255, 255, 255)), fg = rgb(color, qRgb(0, 0, 0));
    p = qBound(0.0, p, 1.0);
    const QRgb mix = qRgb(qRound(qRed(bg) * (1 - p) + qRed(fg) * p), qRound(qGreen(bg) * (1 - p) + qGreen(fg) * p), qRound(qBlue(bg) * (1 - p) + qBlue(fg) * p));
    return mix == qRgb(255, 255, 255) ? 0 : mix;
}
// Như trên, đọc thẳng từ chuỗi XML thuộc tính.
inline QRgb shadeOfXml(const QString &xml) {
    static const QRegularExpression tag("<w:shd\\b[^>]*>"), val("w:val=\"([^\"]*)\""), color("w:color=\"([^\"]*)\""), fill("w:fill=\"([^\"]*)\"");
    const auto m = tag.match(xml);
    if (!m.hasMatch()) return 0;
    const QString t = m.captured(0);
    return shadeMix(val.match(t).captured(1), color.match(t).captured(1), fill.match(t).captured(1));
}

// Chữ chỉ cần xếp từng ký tự (Latinh, Hy Lạp, Kirin, tiếng Việt dựng sẵn, CJK). Chữ Ả Rập, Ấn, Thái,
// dấu rời, emoji ghép thì phải qua bộ dàn hình.
inline bool plainScript(QStringView s) {
    return std::all_of(s.begin(), s.end(), [](QChar ch) {
        const ushort c = ch.unicode();
        return c < 0x0300 || (c >= 0x0370 && c < 0x0590 && !ch.isMark()) || (c >= 0x1E00 && c < 0x2000) ||
               (c >= 0x2000 && c < 0x2C00 && c != 0x200C && c != 0x200D && !ch.isMark()) ||
               (c >= 0x3000 && c < 0x3099) || (c >= 0x309B && c < 0xD7B0) || (c >= 0xF000 && c < 0xF900) || (c >= 0xFF00 && c < 0xFFF0);
    });
}

struct CharFmt {
    QString font = "Times New Roman";
    double size = 13;
    bool bold = false, italic = false, underline = false, strike = false;
    int vert = 0;  // 1 chỉ số trên, -1 chỉ số dưới
    QRgb color = 0, highlight = 0;  // 0 = tự động / không có
    QString link;
    bool fileLink = false;  // liên kết đọc từ tệp: như Word, chỉ có màu và gạch chân nếu kiểu chữ quy định
    bool outline = false, shadow = false;
    int caps = 0;     // 1 chữ hoa, 2 chữ hoa nhỏ (kể cả lấy từ kiểu), chỉ dùng để hiển thị
    bool vanish = false;  // chữ ẩn (w:vanish), chỉ dùng để hiển thị
    int track = 0;        // giãn chữ w:spacing (1/20 point, kể cả lấy từ kiểu), chỉ dùng để hiển thị
    bool kern = false;  // w:kern: Word chỉ co cặp chữ khi bật, chỉ dùng để hiển thị
    int comment = 0;  // 0 không, n = bình luận thứ n
    QString raw;      // phần tử XML giữ nguyên (trường, cước chú, công thức...); chữ chỉ để hiển thị
    QString rExtra;   // thuộc tính w:rPr chương trình chưa hiểu, ghi lại y nguyên
    QString rAttrs;   // thuộc tính mở rộng trên w:r (w14:, w16du:...)
    QString sdt;      // ô điều khiển nội dung bao quanh: số thứ tự \x01 XML của w:sdtPr
    QString rev;      // theo dõi thay đổi: i|d \x01 tác giả \x01 ngày [\x02 lần chèn bên ngoài]
    // Tệp mở từ .docx: giá trị lúc mở \x02 XML định dạng gốc. Thuộc tính chưa đổi thì ghi lại đúng XML này,
    // để định dạng lấy từ kiểu (style) không bị "đóng cứng" vào đoạn chữ.
    QString orig;
    QString hAttrs;   // thuộc tính của w:hyperlink bao quanh (w:history, w:tooltip...)
    int cellPara = 0; // chỉ ở ký tự ngắt đoạn trong ô bảng: định dạng của đoạn đứng sau (1 + chỉ số Doc::cellParas)
    bool operator==(const CharFmt &o) const {
        return font == o.font && size == o.size && bold == o.bold && italic == o.italic &&
               underline == o.underline && strike == o.strike && vert == o.vert &&
               color == o.color && highlight == o.highlight && link == o.link && outline == o.outline && shadow == o.shadow && caps == o.caps && kern == o.kern && vanish == o.vanish && track == o.track && comment == o.comment && raw == o.raw && rExtra == o.rExtra && rAttrs == o.rAttrs && sdt == o.sdt && rev == o.rev &&
               orig == o.orig && hAttrs == o.hAttrs && cellPara == o.cellPara && fileLink == o.fileLink;
    }
};

enum Style { Normal, NoSpacing, H1, H2, H3, Title, H4, Subtitle, Quote, StyleCount };

// Bộ định dạng của tài liệu (tab Thiết kế)
struct Theme {
    QString body = "Times New Roman", head = "Times New Roman";
    double size = 13, spacing = 1.15, after = 8;
    QRgb color = 0xff1f4d78;
};

struct ParaFmt {
    int align = 0;  // 0 trái, 1 giữa, 2 phải, 3 đều
    double indent = 0, firstLine = 0, indentRight = 0;
    double spacing = 1.15, before = 0, after = 8;
    bool keepNext = false, keepLines = false, widow = true;  // chỉ dùng khi dàn trang (XML gốc giữ trong pExtra)
    int lineRule = 0;   // 0: theo hệ số spacing, 1: đúng lineH, 2: ít nhất lineH (pt)
    double lineH = 0;
    int list = 0, level = 0;  // 1 dấu đầu dòng, 2 đánh số, 3 nhiều cấp
    int dropCap = 0;          // số dòng của chữ hoa đầu đoạn
    QRgb shading = 0;
    int border = 0;       // cạnh có viền: 1 trên, 2 dưới, 4 trái, 8 phải
    QRgb borderColor = 0;
    QString bdr;          // w:pBdr gốc
    QString tabs;         // điểm dừng tab "vị trí,kiểu,dẫn;" (pt, tính từ lề cột chữ)
    bool contextual = false;  // không giãn giữa các đoạn cùng kiểu
    int autoGap = 0;          // giãn "tự động" đọc từ tệp (kể cả từ kiểu): 1 trước, 2 sau
    bool hr = false;          // đường kẻ ngang
    bool rtl = false;         // w:bidi: đoạn viết từ phải sang trái (Ả Rập, Do Thái), lề trái/phải soi gương
    QString markRev;          // dấu đoạn được chèn/xoá khi theo dõi thay đổi
    int style = Normal;
    QString bookmark;
    int toc = 0;          // cấp của dòng mục lục (1-3), 0 nếu không phải
    // giữ từ tệp gốc
    QString pStyle;       // mã kiểu gốc
    int pStyleKind = -1;  // kiểu lúc mở, để biết người dùng có đổi kiểu không
    QString numId;        // mã danh sách gốc
    int numList = 0;
    QString pExtra;       // thuộc tính w:pPr chưa hiểu
    QString pAttrs;       // thuộc tính mở rộng trên w:p (w14:paraId...)
    QString sect;         // w:sectPr: đoạn này kết thúc một phân đoạn
    QString orig;         // như CharFmt::orig, cho w:spacing, w:ind, w:jc, w:shd, w:numPr
    QString capXml;       // số dòng \x01 chữ \x01 XML đoạn khung chữ hoa đầu đoạn gốc
};

// Ngắt đoạn bên trong một ô bảng (ô là một Para; Shift+Enter vẫn là QChar::LineSeparator)
inline const QChar PARA_SEP(0x2029);

inline QStringList charValues(const CharFmt &c) {
    auto n = [](qlonglong v) { return QString::number(v); };
    return {c.font, n(c.bold), n(c.italic), n(c.underline), n(c.strike), n(c.outline), n(c.shadow),
            n(quint32(c.color)), QString::number(c.size), n(quint32(c.highlight)), n(c.vert)};
}
inline QStringList paraValues(const ParaFmt &f) {
    auto n = [](double v) { return QString::number(qRound(v * 100)); };
    return {n(f.before) + ' ' + n(f.after) + ' ' + n(f.spacing) + ' ' + n(f.lineRule) + ' ' + n(f.lineH),
            n(f.indent) + ' ' + n(f.firstLine) + ' ' + n(f.indentRight), n(f.align), QString::number(quint32(f.shading)),
            QString::number(f.list) + ' ' + QString::number(f.level) + ' ' + f.numId};
}

struct Laid;  // kết quả dàn dòng, lưu đệm

// Lề và số thứ tự riêng của một đoạn nằm trong ô bảng (tính lúc dàn trang)
struct SegLead {
    int at = 0;                                      // ký tự đầu của đoạn trong chữ của ô
    double left = 0, first = 0, right = 0, back = 0;  // đơn vị dàn trang; back: khoảng từ số đến chữ
    QString label;
    bool operator==(const SegLead &o) const { return at == o.at && left == o.left && first == o.first && right == o.right && back == o.back && label == o.label; }
};

struct Para {
    QString text;
    QVector<int> fmt;  // chỉ số định dạng cho từng ký tự
    int endFmt = 0;    // định dạng dùng khi đoạn rỗng
    ParaFmt pf;
    mutable std::shared_ptr<Laid> cache;
    mutable double lift = 0;  // dàn trang: số/ký hiệu đầu dòng cỡ to hơn chữ làm dòng đầu cao thêm (đơn vị dàn trang)
    mutable quint8 trim = 0;  // dàn trang: đoạn trong ô bỏ khoảng trước (1) / sau (2) vì contextualSpacing
    bool onDark = false;  // đoạn nằm trong ô bảng nền tối: chữ màu tự động là trắng
    double before() const { return trim & 1 ? 0 : pf.before; }
    double after() const { return trim & 2 ? 0 : pf.after; }
    mutable double push = 0;  // dàn trang: chữ dòng đầu lùi thêm khi số/ký hiệu đầu dòng rộng hơn chỗ dành cho nó
    mutable QVector<SegLead> segs;  // chỉ dùng cho đoạn trong ô bảng
    void touch() { cache.reset(); }
    int len() const { return text.size(); }
    void insert(int at, const QString &s, int f) {
        text.insert(at, s);
        fmt.insert(at, s.size(), f);
        touch();
    }
    void remove(int at, int n) {
        text.remove(at, n);
        fmt.remove(at, n);
        touch();
    }
    Para mid(int from, int n) const {
        Para p;
        p.pf = pf;
        p.text = text.mid(from, n);
        p.fmt = fmt.mid(from, n);
        p.endFmt = p.fmt.isEmpty() ? (from > 0 && from <= fmt.size() ? fmt[from - 1] : endFmt) : p.fmt.last();
        return p;
    }
    void append(const Para &o) {
        text += o.text;
        fmt += o.fmt;
        touch();
    }
};

class QPainter;
// Hình vẽ lấy thẳng từ XML của tệp (graphic.h)
struct Graphic {
    std::function<void(QPainter &, const QRectF &)> draw;
    QRgb fill = 0, line = 0;  // giá trị lúc mở: người dùng đổi thì vẽ theo thuộc tính mới
    QString text;
};

struct Picture {
    std::shared_ptr<const Graphic> gfx;
    QString prst;  // tên hình dựng sẵn của Word khi không thuộc các loại có nút riêng
    QByteArray bytes;
    QString ext = "png";
    QImage image;
    double w = 100, h = 100;  // point
    int align = 1;
    int shape = -1;  // -1 là ảnh; xem shapes.h
    QString text;    // chữ trong hình
    QString alt;     // chữ thay thế (cho người dùng trình đọc màn hình)
    QRgb fill = 0, line = 0;
    double rot = 0;
    int halign = -1;  // hình nổi canh theo cột: 0 trái, 1 giữa, 2 phải
    int wrap = 0;  // 0 trong dòng, 1 bao quanh, 2 trên và dưới, 3 sau chữ, 4 trước chữ
    double x = 0, y = 0;  // point, tính từ mép cột và đầu đoạn neo
    int z = 0;
    // Vị trí tính theo trang, lề... (đọc từ tệp): dàn trang đổi ra x, y; người dùng kéo đi thì bỏ.
    // hrel: 0 cột, 1 trang, 2 lề, 3 lề trái, 4 lề phải. vrel: 0 đoạn, 1 trang, 2 lề, 3 lề trên, 4 lề dưới.
    int hrel = 0, vrel = 0, valign = -1;
    double ox = 0, oy = 0, lx = 0, ly = 0;  // độ dời trong tệp; x, y do dàn trang ghi lần cuối
    // XML gốc của hình khi mở từ tệp: ghi lại y nguyên nếu người dùng chưa sửa gì ở hình.
    QString orig, origSig, origRefs;
    QString origText;  // chữ trong hộp lúc mở: chưa sửa thì vẽ đúng định dạng gốc
    QString sig() const {
        return QString("%1 %2 %3 %4 %5 %6 %7 %8 %9").arg(w, 0, 'f', 2).arg(h, 0, 'f', 2).arg(shape).arg(fill).arg(line).arg(rot, 0, 'f', 2)
               .arg(halign).arg(wrap).arg(z) + QString(" %1 %2 %3 ").arg(x, 0, 'f', 2).arg(y, 0, 'f', 2).arg(qHash(bytes)) + text + QChar(1) + alt;
    }
};

// Kiểu ngắt và cách đánh số trang ghi trong một w:sectPr
// Viền trang của một phân đoạn. kind: 0 liền, 1 gạch, 2 chấm, 3 đôi, 4 dày ngoài mảnh trong, 5 mảnh ngoài dày trong
struct PageBorder {
    bool on = false, fromPage = false;
    QRgb color = 0;
    double width = 0.5, space = 24;
    int kind = 0, display = 0;  // display: 0 mọi trang, 1 chỉ trang đầu, 2 trừ trang đầu
    int sides = 15;  // cạnh được khai: 1 trên, 2 trái, 4 dưới, 8 phải
};
inline int pageBorderKind(const QString &v) {
    return v.startsWith("dash") ? 1 : v.startsWith("dot") ? 2 : v == "double" ? 3 : v.startsWith("thinThickThin") ? 3 : v.startsWith("thinThick") ? 4 : v.startsWith("thickThin") ? 5 : 0;
}
inline PageBorder pageBorder(const QString &xml) {
    PageBorder b;
    const int at = xml.indexOf(QLatin1String("<w:pgBorders"));
    const int end = at < 0 ? -1 : xml.indexOf(QLatin1String("</w:pgBorders>"), at);
    if (end < 0) return b;
    const QString all = xml.mid(at, end - at);
    static const QRegularExpression side("<w:(?:top|left|bottom|right|start|end)\\b[^>]*>"), val("\\bw:val=\"(\\w+)\""),
        sz("\\bw:sz=\"(\\d+)\""), space("\\bw:space=\"(\\d+)\""), color("\\bw:color=\"([0-9A-Fa-f]{6})\"");
    for (auto it = side.globalMatch(all); it.hasNext();) {
        const QString tag = it.next().captured(0), v = val.match(tag).captured(1);
        if (v.isEmpty() || v == "nil" || v == "none") continue;
        const int bit = tag.startsWith(QLatin1String("<w:top")) ? 1 : tag.startsWith(QLatin1String("<w:bottom")) ? 4 :
                        tag.startsWith(QLatin1String("<w:left")) || tag.startsWith(QLatin1String("<w:start")) ? 2 : 8;
        b.sides = b.on ? b.sides | bit : bit;
        if (b.on) continue;  // kiểu viền lấy theo cạnh đầu tiên
        b.on = true;
        b.kind = pageBorderKind(v);
        if (const auto m = sz.match(tag); m.hasMatch()) b.width = qBound(0.25, m.captured(1).toDouble() / 8, 12.0);
        if (const auto m = space.match(tag); m.hasMatch()) b.space = qBound(0.0, m.captured(1).toDouble(), 100.0);
        if (const auto m = color.match(tag); m.hasMatch()) b.color = 0xff000000u | m.captured(1).toUInt(nullptr, 16);
    }
    const QString head = all.left(all.indexOf('>'));
    b.fromPage = head.contains(QLatin1String("w:offsetFrom=\"page\""));
    b.display = head.contains(QLatin1String("w:display=\"firstPage\"")) ? 1 : head.contains(QLatin1String("w:display=\"notFirstPage\"")) ? 2 : 0;
    return b;
}

struct SectInfo {
    PageBorder border;
    double gridPitch = 0, gridChar = 0;  // w:docGrid (point): bước lưới dòng; giãn mỗi chữ theo lưới ký tự
    QString type, fmt;
    int start = -1, cols = 1;
    double space = 36;
    double w = 0, h = 0, left = -1, right = -1, top = -1, bottom = -1, headerDist = -1, footerDist = -1;  // point, -1: không ghi
    bool titlePg = false, sep = false;
    bool fixedTop = false, fixedBottom = false;
    QVector<double> colW, colGap;  // cột không đều
    QHash<QString, QString> hf;    // "headerdefault", "footerfirst"... -> mã quan hệ
};
inline SectInfo sectInfo(const QString &xml) {
    static const QRegularExpression type("<w:type\\b[^>]*w:val=\"(\\w+)\""), num("<w:pgNumType\\b[^>]*>"),
        fmt("w:fmt=\"(\\w+)\""), start("w:start=\"(\\d+)\"");
    SectInfo s;
    s.type = type.match(xml).captured(1);
    static const QRegularExpression size("<w:pgSz\\b[^>]*>"), margin("<w:pgMar\\b[^>]*>"), col("<w:col\\b[^>]*>"),
        ref("<w:(header|footer)Reference\\b[^>]*>"), title("<w:titlePg(?![^>]*w:val=\"(0|false)\")[\\s/>]");
    auto twips = [](const QString &tag, const char *name, double fallback) {
        const auto m = QRegularExpression(QString("\\bw:%1=\"(-?[\\d.]+)\"").arg(name)).match(tag);
        return m.hasMatch() ? qBound(-2000.0, m.captured(1).toDouble() / 20, 2000.0) : fallback;
    };
    const QString pg = size.match(xml).captured(0), mg = margin.match(xml).captured(0);
    if (!pg.isEmpty()) { s.w = twips(pg, "w", 0); s.h = twips(pg, "h", 0); }
    if (!mg.isEmpty()) {
        s.left = twips(mg, "left", -1); s.right = twips(mg, "right", -1);
        if (s.left >= 0) s.left += qBound(0.0, twips(mg, "gutter", 0), 400.0);  // lề đóng gáy cộng vào lề trái
        s.fixedTop = twips(mg, "top", 0) < 0; s.fixedBottom = twips(mg, "bottom", 0) < 0;
        s.top = qAbs(twips(mg, "top", -1)); s.bottom = qAbs(twips(mg, "bottom", -1));
        s.headerDist = twips(mg, "header", -1); s.footerDist = twips(mg, "footer", -1);
    }
    s.titlePg = title.match(xml).hasMatch();
    s.border = pageBorder(xml);
    static const QRegularExpression grid("<w:docGrid\\b[^>]*>"), gridType("\\bw:type=\"(\\w+)\""),
        pitch("\\bw:linePitch=\"(\\d+)\""), extra("\\bw:charSpace=\"(-?\\d+)\"");
    const QString dg = grid.match(xml).captured(0);
    const QString kind = gridType.match(dg).captured(1);
    if (kind == "lines" || kind == "linesAndChars" || kind == "snapToChars") {
        s.gridPitch = qBound(0.0, pitch.match(dg).captured(1).toDouble() / 20, 200.0);
        if (kind != "lines") s.gridChar = qBound(-4.0, double(qint32(quint32(extra.match(dg).captured(1).toLongLong()))) / 4096, 20.0);
    }
    for (auto it = ref.globalMatch(xml); it.hasNext();) {
        const auto m = it.next();
        static const QRegularExpression kind("w:type=\"(\\w+)\""), id("r:id=\"([^\"]*)\"");
        s.hf[m.captured(1) + kind.match(m.captured(0)).captured(1)] = id.match(m.captured(0)).captured(1);
    }
    for (auto it = col.globalMatch(xml); it.hasNext();) {
        const QString tag = it.next().captured(0);
        s.colW << qBound(10.0, twips(tag, "w", 100), 2000.0);
        s.colGap << qBound(0.0, twips(tag, "space", 0), 200.0);
    }
    static const QRegularExpression cols("<w:cols\\b[^>]*>"), num2("w:num=\"(\\d+)\""), space("w:space=\"(\\d+)\"");
    const QString cl = cols.match(xml).captured(0);
    if (!cl.isEmpty()) {
        const auto a = num2.match(cl), b = space.match(cl);
        if (a.hasMatch()) s.cols = qBound(1, a.captured(1).toInt(), 45);
        static const QRegularExpression sep("w:sep=\"(1|true|on)\""), equal("w:equalWidth=\"(0|false|off)\"");
        s.sep = sep.match(cl).hasMatch();
        if (equal.match(cl).hasMatch() && !s.colW.isEmpty()) s.cols = qBound(1, int(s.colW.size()), 45);
        else { s.colW.clear(); s.colGap.clear(); }
        if (b.hasMatch()) {  // quá mức Word cho phép (22 inch): tệp ghi nhầm đơn vị EMU
            const double v = b.captured(1).toDouble();
            s.space = qBound(0.0, v > 31680 ? v / 12700 : v / 20, 144.0);
        }
    }
    const QString n = num.match(xml).captured(0);
    s.fmt = fmt.match(n).captured(1);
    const auto m = start.match(n);
    if (m.hasMatch()) s.start = m.captured(1).toInt();
    return s;
}

// Ký tự không bề rộng đại diện cho một phần tử giữ nguyên (dấu trường, dấu trang...)
inline const QChar TOKEN(0x2060);

// Định nghĩa danh sách lấy từ numbering.xml
struct ListLevel { QString fmt = "decimal", text = "%1."; double left = 36, hanging = 18; int start = 1; bool legal = false, legacy = false; int suff = 0, jc = 0;  // legacy: đánh số kiểu Word 6
                   int bold = -1, italic = -1; QRgb color = 0; double size = 0; };  // w:rPr của cấp: định dạng riêng của số  // suff: 0 tab, 1 dấu cách, 2 liền; jc: 0 trái, 1 giữa, 2 phải
struct ListDef {
    QString abs;                  // mã abstractNum: các danh sách chung mã thì đánh số nối tiếp
    QVector<ListLevel> levels;
    QMap<int, int> restart;       // cấp -> số bắt đầu lại
};

// Màu và đường kẻ của kiểu bảng, chỉ dùng để hiển thị
struct TableLook {
    bool header = false;  // có hàng tiêu đề: tô xen kẽ tính từ hàng sau
    bool known = false;
    int valign = 0;               // canh dọc ô do kiểu bảng quy định: 1 giữa, 2 đáy
    float mar[4] = {-1, -1, -1, -1};  // lề ô của kiểu bảng (pt): trên, dưới, trái, phải; -1: không ghi
    QRgb fill = 0, firstRow = 0, firstCol = 0, lastRow = 0, band = 0, line = 0xff000000, headLine = 0;
    double lineW = 0.5, headW = 0;
    int lines = 63;               // 1 trên, 2 dưới, 4 trái, 8 phải, 16 ngang trong, 32 dọc trong
    // đường kẻ trên (1), dưới (2) của các hàng tô xen kẽ (band1Horz), như kiểu "Light List"
    int bandEdges = 0;
    QRgb bandLine = 0xff000000;
    float bandEdgeW = 0.5f;
    bool bandRow(int r) const { return r >= (header ? 1 : 0) && (r - (header ? 1 : 0)) % 2 == 0; }
    int doubles = 0;              // cạnh kẻ đôi, cùng cách đánh bit
    int dashed = 0, dotted = 0;
    // nét riêng của từng cạnh, theo thứ tự bit ở trên
    float sideW[6] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    QRgb sideC[6] = {0xff000000, 0xff000000, 0xff000000, 0xff000000, 0xff000000, 0xff000000};
    // chỗ (pt) mà đường kẻ ngang chiếm thêm trong chiều cao hàng, như Word
    double edgeW(int bit) const { return lines & bit ? sideW[qCountTrailingZeroBits(uint(bit))] * (doubles & bit ? 3 : 1) : 0; }
};

struct Block {
    TableLook look;
    enum Kind { Text, Image, Table, Break } kind = Text;
    Para para;
    Picture pic;
    bool column = false;  // ngắt cột
    static const int AUTO_TAIL = 4;
    int join = 0;  // ngắt nằm giữa một đoạn của tệp: 1 nối với đoạn trước, 2 nối với đoạn sau khi ghi lại
    int rows = 0, cols = 0;
    bool floating() const { return kind == Image && pic.wrap != 0; }
    QVector<Para> cells;
    QVector<double> colFrac;
    QVector<int> span;   // số cột mỗi ô chiếm; 0 = bị ô bên trái che
    QVector<int> vm;     // gộp dọc: 0 không, 1 ô đầu, 2 ô nối tiếp
    QStringList tcExtra; // thuộc tính ô giữ từ tệp gốc
    QStringList trPr;    // thuộc tính hàng (lặp lại hàng tiêu đề...)
    QString tblPr;
    QString gridXml;          // w:tblGrid gốc, dùng lại khi bề rộng cột chưa đổi
    QVector<double> gridFrac;
    bool pbb = false;         // ngắt trang đến từ w:pageBreakBefore của đoạn kế tiếp
    bool pbbStyle = false;    // ... nhưng do kiểu đoạn khai: không ghi vào đoạn
    double gridW = 0;   // tổng bề rộng cột của tệp gốc (pt); 0 = bảng mới
    QString sdt;            // ô điều khiển nội dung cấp khối bao quanh
    QString before, after;  // phần tử ngoài chuẩn w: đứng trước, sau khối trong thân văn bản
    // XML gốc của khối (hoặc nhóm khối); chưa sửa thì ghi lại đúng như cũ
    QString raw;
    int group = 0, groupSize = 0;
    QByteArray sig;
    int hspan(int i) const { return i < span.size() ? span[i] : 1; }
    int vmerge(int i) const { return i < vm.size() ? vm[i] : 0; }
    bool covered(int i) const { return hspan(i) == 0 || vmerge(i) == 2; }  // ô bị ô gộp che
    int lastCell() const { int i = cells.size() - 1; while (i > 0 && covered(i)) i--; return i; }
    void ensureMerge() {
        while (span.size() < cells.size()) span << 1;
        while (vm.size() < cells.size()) vm << 0;
        while (tcExtra.size() < cells.size()) tcExtra << QString();
        while (trPr.size() < rows) trPr << QString();
    }
};

struct HfPart {  // một phần đầu hoặc cuối trang của tệp, dùng để hiển thị đúng theo từng trang
    QVector<Para> paras;
    bool watermark = false;
    bool framed = false;     // chân trang có đoạn trong khung (nổi, không chiếm chỗ như Word):
    QVector<Para> flow;      // chỉ các đoạn ngoài khung mới đẩy thân bài
    std::shared_ptr<const struct Doc> rich;  // có ảnh, bảng, hình: dàn như một tài liệu nhỏ
};

struct PageSetup {
    double w = 595.3, h = 841.9, left = 72, right = 72, top = 72, bottom = 72;  // A4
    double textW() const { return w - left - right; }
    int columns = 1;
    double columnSpace = 36;  // khoảng cách giữa các cột (point), theo w:cols w:space
    double colW() const { return (textW() - columnSpace * (columns - 1)) / columns; }
    bool fixedTop = false, fixedBottom = false;  // lề âm trong tệp: đầu/chân trang cao mấy cũng không đẩy thân bài
    bool lineNumbers = false, border = false;
    bool lineNumbersRun = false;               // số dòng đánh liên tục qua các trang (w:restart="continuous")
    int lineNumberStart = 0, lineNumberBy = 1;  // bắt đầu (w:start) và bước hiện số (w:countBy)
    QRgb borderColor = 0;                      // viền trang: màu, nét (pt), khoảng cách (pt)
    double borderWidth = 0.75, borderSpace = 24;
    bool borderFromPage = true;                // đo từ mép giấy (true) hay từ chữ
    int borderKind = 0;                        // 0 liền, 1 gạch, 2 chấm, 3 đôi
    QRgb color = 0;       // màu trang
    QString watermark;
    double wmWidth = 0, wmHeight = 0, wmTurn = -45;  // khung hình mờ đọc từ tệp (point), 0: tự tính
    QString wmFont;
    QRgb watermarkColor = 0;  // màu (kèm độ trong) đọc từ tệp; 0 = xám mặc định
};

struct StyleDef {  // kiểu đoạn của tệp, đã gộp theo basedOn
    CharFmt chr;
    ParaFmt par;
};

struct Comment {
    QString author, text;
    QString id, raw;  // giữ từ tệp gốc
    QVector<int> with;  // bình luận khác cùng vùng (thường là câu trả lời): mở và đóng cùng bình luận này
};

// phần chủ đề của tệp: thường là theme1.xml nhưng có công cụ đặt tên khác (theme.xml)
inline QByteArray themeOf(const QHash<QString, QByteArray> &z) {
    const auto it = z.constFind(QStringLiteral("word/theme/theme1.xml"));
    if (it != z.cend()) return *it;
    for (auto k = z.cbegin(); k != z.cend(); ++k)
        if (k.key().startsWith(QLatin1String("word/theme/theme")) && k.key().endsWith(QLatin1String(".xml"))) return k.value();
    return {};
}
struct Doc {
    QVector<Comment> comments;
    QVector<CharFmt> formats{CharFmt()};
    QVector<Block> blocks{Block()};
    PageSetup page;
    QString header, footer;
    int pageNum = 0;  // 0 không, 1 đầu trang, 2 cuối trang
    bool diffFirst = false;
    Theme theme;
    QHash<QString, ListDef> lists;              // theo numId
    QHash<QString, QImage> inlineImages;
    // biểu đồ, SmartArt theo mã quan hệ: vẽ vector vào khung (point, gốc ở góc trái trên)
    QHash<QString, std::function<bool(QPainter &, const QSizeF &)>> inlineVectors;        // ảnh nằm giữa dòng chữ, theo mã quan hệ
    QHash<QString, StyleDef> styleDefs;         // theo styleId; rỗng với tài liệu mới
    QVector<ParaFmt> cellParas;                 // đoạn thứ hai trở đi trong ô bảng (xem CharFmt::cellPara)
    QVector<Para> headerParas, footerParas;     // đầu/cuối trang có định dạng (hiển thị); U+E000 số trang, U+E001 tổng trang
    QString headerOrig, footerOrig, watermarkOrig;
    int pageNumOrig = 0;
    QHash<QString, HfPart> hfParts;  // theo mã quan hệ; rỗng với tài liệu mới
    QStringList styleRefs;           // kiểu mà trường STYLEREF trong đầu/cuối trang trỏ tới (U+E100 + thứ tự)
    bool evenOdd = false;
    bool keepBreakSpace = false;  // chế độ tương thích cũ (dưới Word 2013): sau ngắt trang vẫn giữ khoảng trước
    bool shrinkSpaces = false;    // Word 2013+ (chế độ 15): dòng căn đều được ép hẹp dấu cách để vừa thêm một từ
    bool sumSpacing = false;  // tệp kiểu cũ (doNotUseHTMLParagraphAutoSpacing): cộng cả giãn sau lẫn giãn trước
    bool endAtSect = false;  // chú thích cuối đặt ở cuối từng phân đoạn
    bool mirrorMargins = false;  // lề đối xứng: trang chẵn đổi chỗ lề trái, phải
    double headerDist = 35.4, footerDist = 35.4;
    bool tracking = false;                      // đang theo dõi thay đổi
    QString protection;                         // "", readOnly, comments, trackedChanges
    QString password;                           // mật khẩu mở tệp; khác rỗng thì lưu thành tệp mã hoá

    // gói .docx gốc: những phần không đụng tới được chép lại nguyên vẹn
    std::shared_ptr<const QHash<QString, QByteArray>> pkg;
    // Biểu đồ đã sửa hoặc mới chèn, theo mã quan hệ mà đoạn XML trong thân bài trỏ tới. Mỗi mã chỉ ghi một lần
    // (sửa tiếp thì sinh mã mới) nên hoàn tác không cần chép lại bảng này.
    struct ChartPart { QByteArray xml, workbook; QString source; };  // source: mã quan hệ của biểu đồ gốc trong tệp
    QHash<QString, ChartPart> charts;
    struct DiagramPart { QByteArray data, drawing; QString source, drawKey; };
    QHash<QString, DiagramPart> diagrams;  // SmartArt đã sửa, theo mã quan hệ r:dm mới
    // Ảnh mới đặt giữa dòng chữ hoặc trong ô bảng (cùng cách đánh mã như biểu đồ).
    struct MediaPart { QByteArray bytes; QString ext; };
    QHash<QString, MediaPart> media;
    QHash<QString, QString> links;  // mã quan hệ -> địa chỉ, cho liên kết nằm trong XML giữ nguyên
    QString newPartId(const char *kind) const;  // mã quan hệ chưa dùng
    QString rootAttrs, sectRaw;
    QByteArray sectSig;
    QString finalPgNum;           // w:pgNumType của phân đoạn cuối do người dùng đặt
    QString finalType;            // w:type của phân đoạn cuối ("continuous"/"nextPage") do người dùng đặt
    QMap<int, QString> notes;     // cước chú: mã -> chữ
    // định dạng từng đoạn chữ trong cước chú (đậm, nghiêng, cỡ...), chỉ để hiển thị; noteSrc: nội dung lúc đọc
    QMap<int, QVector<QPair<QPair<int, int>, CharFmt>>> noteRuns;
    QMap<int, QString> noteSrc;
    QMap<int, int> noteAlign;  // canh đoạn đầu của cước chú (0 trái, 1 giữa, 2 phải, 3 đều)
    QMap<int, QPair<QString, double>> noteLook;  // phông, cỡ chữ của từng cước chú theo kiểu của tệp (chỉ để hiển thị)
    QMap<int, double> noteSpace;  // khoảng cách trước + sau (pt) của đoạn cước chú
    QMap<int, QString> noteRaw;   // XML gốc của cước chú chưa sửa

    void renumber();  // đánh lại số cước chú và số hình, bảng
    static constexpr int END_NOTE = 1 << 24;  // khoá của chú thích cuối văn bản = mã + END_NOTE
    static int noteId(const QString &raw);    // khoá chú thích trong một phần tử giữ nguyên, -1 nếu không phải
    static Doc withTheme(const Theme &t);
    int intern(const CharFmt &f) {
        int i = formats.indexOf(f);
        if (i >= 0) return i;
        formats.append(f);
        return formats.size() - 1;
    }
    // Luôn có một đoạn văn ở cuối để con trỏ có chỗ đứng.
    void normalize() {
        if (blocks.isEmpty()) blocks.append(Block());
        else if (blocks.last().kind != Block::Text) {  // đoạn thêm cho con trỏ: còn trống thì không ghi vào tệp
            Block tail;
            tail.join = Block::AUTO_TAIL;
            blocks.append(tail);
        }
    }
};

inline const char *styleId(int s) {
    static const char *n[] = {"Normal", "NoSpacing", "Heading1", "Heading2", "Heading3", "Title", "Heading4", "Subtitle", "Quote"};
    return n[s];
}
inline void applyStyle(int s, ParaFmt &p, CharFmt &c, const Theme &t = Theme()) {
    p.style = s;
    p.toc = 0;
    p.spacing = t.spacing; p.lineRule = 0; p.before = 0; p.after = t.after; p.indent = 0; p.firstLine = 0; p.indentRight = 0; p.list = 0; p.align = 0;
    c.font = t.body; c.size = t.size; c.bold = false; c.italic = false; c.color = 0;
    auto heading = [&](double plus, double before) {
        c.font = t.head; c.size = t.size + plus; c.bold = true; c.color = t.color; p.before = before;
    };
    switch (s) {
    case NoSpacing: p.lineRule = 0; p.spacing = 1.0; p.after = 0; break;
    case H1: heading(3, 12); break;
    case H2: heading(1, 8); break;
    case H3: heading(0, 6); c.italic = true; break;
    case H4: heading(0, 4); c.bold = false; c.italic = true; break;
    case Title: c.font = t.head; c.size = t.size + 11; c.bold = true; p.align = 1; break;
    case Subtitle: c.size = t.size + 2; c.italic = true; c.color = qRgb(90, 90, 90); p.align = 1; break;
    case Quote: c.italic = true; c.color = qRgb(64, 64, 64); p.indent = 36; p.indentRight = 36; p.align = 3; break;
    default: break;
    }
}
inline Doc Doc::withTheme(const Theme &t) {
    Doc d;
    d.theme = t;
    CharFmt c;
    applyStyle(Normal, d.blocks[0].para.pf, c, t);
    d.formats[0] = c;
    return d;
}

inline int Doc::noteId(const QString &raw) {
    static const QRegularExpression re("<w:(foot|end)noteReference[^>]*w:id=\"(-?\\d+)\"");
    if (raw.isEmpty() || !raw.contains(QLatin1String("noteReference"))) return -1;
    const auto m = re.match(raw);
    if (!m.hasMatch() || m.captured(2).toInt() < 0) return -1;
    return m.captured(2).toInt() + (m.captured(1) == "end" ? END_NOTE : 0);
}
inline QString romanNumber(int n, bool upper = false) {
    static const int rv[] = {1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1};
    static const char *ro[] = {"m", "cm", "d", "cd", "c", "xc", "l", "xl", "x", "ix", "v", "iv", "i"};
    QString out;
    for (int k = 0, m = qBound(0, n, 3999); k < 13; k++)
        while (m >= rv[k]) { out += ro[k]; m -= rv[k]; }
    return upper ? out.toUpper() : out;
}
inline void Doc::renumber() {
    int note = 0, endNote = 0;
    QHash<QString, int> seq;
    static const QRegularExpression seqRe("\\bSEQ\\s+([^\\s\\\\<]+)");
    int fieldState = 0;  // 1 đã gặp SEQ, 2 đang ở phần kết quả
    bool custom = false;
    QString name, shape;  // shape: kiểu số của \* trong mã trường
    static const QRegularExpression shapeRe("\\\\\\*\\s*(ROMAN|Roman|roman|ALPHABETIC|Alphabetic|alphabetic)\\b");
    auto shaped = [](int n, const QString &kind) {
        if (kind.isEmpty() || n <= 0) return QString::number(n);
        QString s = kind[0].toLower() == 'r' ? romanNumber(n) : QString((n - 1) / 26 + 1, QChar('a' + (n - 1) % 26));
        return kind[0].isUpper() ? s.toUpper() : s.toLower();
    };
    auto walk = [&](Para &p) {
        for (int i = 0; i < p.len();) {
            const CharFmt f = formats[p.fmt[i]];
            int j = i + 1;
            if (p.text[i] != TOKEN)
                while (j < p.len() && p.fmt[j] == p.fmt[i] && p.text[j] != TOKEN) j++;
            QString want;
            if (!f.raw.isEmpty()) {
                const int id = noteId(f.raw);
                if (id >= 0) want = id >= END_NOTE ? romanNumber(++endNote) : QString::number(++note);
                else if (fieldState == 0) { const auto m = seqRe.match(f.raw); if (m.hasMatch() && !f.raw.contains("\\s") && !f.raw.contains("\\r") && !f.raw.contains("\\c") && !f.raw.contains("\\h")) { name = m.captured(1); shape = shapeRe.match(f.raw).captured(1); custom = f.raw.contains("\\#"); fieldState = 1; } }
                else if (fieldState == 1 && f.raw.contains("\"separate\"")) fieldState = 2;
                else if (fieldState == 1 && f.raw.contains("\\#")) custom = true;
                else if (f.raw.contains("\"end\"")) fieldState = 0;
            } else if (fieldState == 2) {
                want = shaped(++seq[name], shape);
                fieldState = 3;
                // chỉ đánh lại số khi kết quả đang có đúng là một con số cùng kiểu; "[0001]" hay định dạng riêng (\#) thì giữ nguyên
                static const QRegularExpression digits("^\\d+$"), letters("^[A-Za-z]+$");
                if (custom || !(shape.isEmpty() ? digits : letters).match(p.text.mid(i, j - i)).hasMatch()) want.clear();
            }
            if (!want.isEmpty() && p.text.mid(i, j - i) != want) {
                const int id = p.fmt[i];
                p.remove(i, j - i);
                p.insert(i, want, id);
                j = i + want.size();
            }
            i = j;
        }
    };
    for (Block &b : blocks) {
        if (b.kind == Block::Text) walk(b.para);
        for (Para &p : b.cells) walk(p);
    }
}

bool saveDocx(const Doc &d, const QString &path, QString *err);
// notes: những thứ trong tệp mà chương trình không giữ lại được
bool loadDocx(Doc &d, const QString &path, QStringList *notes, bool *ours, QString *err, const QString &password = QString());
