// Đọc/ghi Office Open XML (.docx)
#include "crypto.h"
#include "i18n.h"
#include "doc.h"
#include "shapes.h"
#include "graphic.h"
#include "embed.h"
#include "fonts.h"
#include "zip.h"
#include "metafile.h"
#include "chart.h"
#include "repair.h"
#include <QtXml>

static const char *NS =
    "xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
    "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" "
    "xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\" "
    "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" "
    "xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\" "
    "xmlns:wps=\"http://schemas.microsoft.com/office/word/2010/wordprocessingShape\" "
    "xmlns:mc=\"http://schemas.openxmlformats.org/markup-compatibility/2006\"";
static const QString REL = "http://schemas.openxmlformats.org/officeDocument/2006/relationships/";

static QString esc(const QString &s) {
    QString o;
    for (qsizetype i = 0; i < s.size(); i++) {
        const QChar c = s[i];
        // ký tự XML không cho phép (nửa cặp thay thế đứng lẻ, U+FFFE/FFFF...): ghi ra là Word báo tệp hỏng
        if (c.isHighSurrogate()) {
            if (i + 1 < s.size() && s[i + 1].isLowSurrogate()) { o += c; o += s[++i]; }
            continue;
        }
        if (c.isLowSurrogate() || c.unicode() >= 0xFFFE) continue;
        if (c == '&') o += "&amp;";
        else if (c == '<') o += "&lt;";
        else if (c == '>') o += "&gt;";
        else if (c == '"') o += "&quot;";
        else if (c.unicode() < 32 && c != '\t') continue;
        else o += c;
    }
    return o;
}
static QString tw(double pt) { return QString::number(qRound(pt * 20)); }
static QString hex(QRgb c) { return QString("%1").arg(c & 0xffffff, 6, 16, QChar('0')).toUpper(); }

static const QList<QPair<QString, QRgb>> HL = {
    {"yellow", 0xffffff00}, {"green", 0xff00ff00}, {"cyan", 0xff00ffff}, {"magenta", 0xffff00ff},
    {"blue", 0xff0000ff}, {"red", 0xffff0000}, {"lightGray", 0xffc0c0c0}, {"darkYellow", 0xff808000},
    {"darkGray", 0xff808080}, {"darkBlue", 0xff000080}, {"darkRed", 0xff800000}, {"darkGreen", 0xff008000},
    {"darkCyan", 0xff008080}, {"darkMagenta", 0xff800080}, {"black", 0xff000000}, {"white", 0xffffffff}};

// Phần mở rộng của Office đời mới: tiền tố nào dùng trong một phần XML thì phải khai báo ở gốc và
// ghi vào mc:Ignorable, để Office đời cũ bỏ qua thay vì báo tệp hỏng.
static QByteArray declareExtensions(const QByteArray &bytes) {
    static const QPair<const char *, const char *> known[] = {
        {"w14", "http://schemas.microsoft.com/office/word/2010/wordml"},
        {"w15", "http://schemas.microsoft.com/office/word/2012/wordml"},
        {"w16", "http://schemas.microsoft.com/office/word/2018/wordml"},
        {"w16cex", "http://schemas.microsoft.com/office/word/2018/wordml/cex"},
        {"w16cid", "http://schemas.microsoft.com/office/word/2016/wordml/cid"},
        {"w16du", "http://schemas.microsoft.com/office/word/2023/wordml/word16du"},
        {"w16sdtdh", "http://schemas.microsoft.com/office/word/2020/wordml/sdtdatahash"},
        {"w16sdtfl", "http://schemas.microsoft.com/office/word/2024/wordml/sdtformatlock"},
        {"w16se", "http://schemas.microsoft.com/office/word/2015/wordml/symex"},
        {"wp14", "http://schemas.microsoft.com/office/word/2010/wordprocessingDrawing"}};
    QString x = QString::fromUtf8(bytes);
    qsizetype from = 0;
    while ((from = x.indexOf('<', from)) >= 0 && from + 1 < x.size() && (x[from + 1] == '?' || x[from + 1] == '!')) from++;
    const qsizetype end = from < 0 ? -1 : x.indexOf('>', from);
    if (end < 0) return bytes;
    const bool selfClosed = x[end - 1] == '/';
    const qsizetype cut = selfClosed ? end - 1 : end;
    QString root = x.mid(from, cut - from);
    static const QRegularExpression ign("\\smc:Ignorable=\"([^\"]*)\"");
    const auto had = ign.match(root);
    QStringList list = had.captured(1).split(' ', Qt::SkipEmptyParts);
    bool changed = false;
    // không gian tên chuẩn (không thuộc mc:Ignorable) mà đoạn XML giữ nguyên có thể dùng
    static const QPair<const char *, const char *> standard[] = {
        {"m", "http://schemas.openxmlformats.org/officeDocument/2006/math"},
        {"v", "urn:schemas-microsoft-com:vml"},
        {"o", "urn:schemas-microsoft-com:office:office"},
        {"w10", "urn:schemas-microsoft-com:office:word"},
        {"wpg", "http://schemas.microsoft.com/office/word/2010/wordprocessingGroup"},
        {"wpc", "http://schemas.microsoft.com/office/word/2010/wordprocessingCanvas"},
        {"wpi", "http://schemas.microsoft.com/office/word/2010/wordprocessingInk"},
        {"wne", "http://schemas.microsoft.com/office/word/2006/wordml"}};
    for (const auto &k : standard) {
        const QString p = k.first;
        if (root.contains("xmlns:" + p + "=") || (!x.contains("<" + p + ":") && !x.contains(" " + p + ":"))) continue;
        root += " xmlns:" + p + "=\"" + k.second + "\"";
        changed = true;
    }
    for (const auto &k : known) {
        const QString p = k.first;
        const bool declared = root.contains("xmlns:" + p + "=");
        if (!declared && !x.contains("<" + p + ":") && !x.contains(" " + p + ":")) continue;
        if (!declared) { root += " xmlns:" + p + "=\"" + k.second + "\""; changed = true; }
        if (!list.contains(p)) { list << p; changed = true; }
    }
    // tiền tố ghi trong mc:Ignorable mà không khai báo: Word coi là tệp hỏng
    for (qsizetype i = list.size() - 1; i >= 0; i--)
        if (!root.contains("xmlns:" + list[i] + "=")) { list.removeAt(i); changed = true; }
    if (!changed) return bytes;
    root.remove(ign);
    if (!list.isEmpty()) {
        if (!root.contains("xmlns:mc=")) root += " xmlns:mc=\"http://schemas.openxmlformats.org/markup-compatibility/2006\"";
        root += " mc:Ignorable=\"" + list.join(' ') + "\"";
    }
    return (x.left(from) + root + x.mid(cut)).toUtf8();
}

// Ruột của một đoạn vừa ghi (bỏ thẻ mở và w:pPr), kèm thẻ đóng, để nối vào đoạn trước.
static QString paraContent(const QString &p) {
    qsizetype from = p.indexOf("<w:p>"), at = p.indexOf("<w:p ");
    if (from < 0 || (at >= 0 && at < from)) from = at;
    if (from < 0) return p;
    qsizetype i = p.indexOf('>', from) + 1;
    if (p.mid(i, 7) == "<w:pPr>") {
        static const QRegularExpression tag("<w:pPr>|</w:pPr>");
        int depth = 0;
        for (auto it = tag.globalMatch(p, i); it.hasNext();) {
            const auto m = it.next();
            depth += m.captured(0) == "<w:pPr>" ? 1 : -1;
            if (!depth) { i = m.capturedEnd(); break; }
        }
    }
    return p.mid(i);
}
// Vùng bình luận phải đủ đầu, đuôi và đúng một dấu tham chiếu: chép dán, gộp ô hay xoá một phần
// có thể làm lệch, và Word coi tệp như vậy là hỏng.
static QString fixComments(QString body) {
    static const QRegularExpression re("<w:comment(RangeStart|RangeEnd|Reference)\\b[^>]*?\\bw:id=\"(-?\\d+)\"[^>]*?/>");
    static const QRegularExpression para("<w:p(?=[\\s>/])[^>]*?(/?)>|</w:p>");
    struct Seen { qsizetype start = -1, startEnd = -1, end = -1, endEnd = -1; bool ref = false; };
    QMap<QString, Seen> ids;
    QVector<QPair<qsizetype, qsizetype>> cut;  // đoạn cần bỏ
    for (auto it = re.globalMatch(body); it.hasNext();) {
        const auto m = it.next();
        Seen &s = ids[m.captured(2)];
        const QString kind = m.captured(1);
        bool keep = true;
        if (kind == "RangeStart") {
            if ((keep = s.start < 0)) { s.start = m.capturedStart(); s.startEnd = m.capturedEnd(); }
        } else if (kind == "RangeEnd") {
            if ((keep = s.end < 0 && s.start >= 0)) { s.end = m.capturedStart(); s.endEnd = m.capturedEnd(); }
        } else {
            keep = !s.ref;
            s.ref = true;
        }
        if (!keep) cut << qMakePair(m.capturedStart(), m.capturedLength());
    }
    QMap<qsizetype, QString> add;
    for (auto it = ids.cbegin(); it != ids.cend(); ++it) {
        const Seen &s = it.value();
        if (s.start < 0) continue;  // chỉ có dấu tham chiếu (bình luận tại một điểm) là hợp lệ
        const QString ref = "<w:r><w:commentReference w:id=\"" + it.key() + "\"/></w:r>";
        if (s.end >= 0) {
            if (!s.ref) add[s.endEnd] += ref;
            continue;
        }
        qsizetype at = -1;  // đóng vùng ở cuối đoạn chứa dấu mở
        int depth = 0;
        for (auto p = para.globalMatch(body, s.startEnd); p.hasNext() && at < 0;) {
            const auto m = p.next();
            if (m.captured(0) == "</w:p>") { if (depth == 0) at = m.capturedStart(); else depth--; }
            else if (m.captured(1).isEmpty()) depth++;
        }
        if (at < 0) at = s.startEnd;
        add[at] += "<w:commentRangeEnd w:id=\"" + it.key() + "\"/>" + (s.ref ? QString() : ref);
    }
    if (cut.isEmpty() && add.isEmpty()) return body;
    QMap<qsizetype, qsizetype> skip;
    for (const auto &c : std::as_const(cut)) skip[c.first] = c.second;
    QString out;
    qsizetype last = 0;
    auto a = add.cbegin();
    auto k = skip.cbegin();
    while (a != add.cend() || k != skip.cend()) {
        const bool insert = k == skip.cend() || (a != add.cend() && a.key() <= k.key());
        const qsizetype at = insert ? a.key() : k.key();
        if (at > last) { out += body.mid(last, at - last); last = at; }
        if (insert) { out += a.value(); ++a; }
        else { last = qMax(last, at + k.value()); ++k; }
    }
    return out + body.mid(last);
}

// w14:paraId và mã ô điều khiển phải là duy nhất: đoạn bị tách hay dán lại thì bản sau bỏ mã.
static QString uniqueIds(const QString &body) {
    QString out = body;
    auto dedupe = [&](const QString &pattern) {
        const QRegularExpression re(pattern);
        QSet<QString> seen;
        QString next;
        qsizetype last = 0;
        auto it = re.globalMatch(out);
        while (it.hasNext()) {
            const auto m = it.next();
            if (!seen.contains(m.captured(1))) { seen << m.captured(1); continue; }
            next += out.mid(last, m.capturedStart() - last);
            last = m.capturedEnd();
        }
        out = next + out.mid(last);
    };
    dedupe("\\sw14:paraId=\"([^\"]*)\"(?:\\s+w14:textId=\"[^\"]*\")?");
    dedupe("<w:id w:val=\"(-?\\d+)\"\\s*/>(?=(?:(?!</w:sdtPr>).)*</w:sdtPr>)");
    // hình chép dán mang theo mã hình của bản gốc: Word đòi mã không trùng nên đánh số lại bản sau
    static const QRegularExpression shape("(<wp:docPr\\b[^>]*?\\sid=\")(\\d+)(\")");
    quint64 top = 0;
    for (auto it = shape.globalMatch(out); it.hasNext();) top = qMax(top, it.next().captured(2).toULongLong());
    QSet<QString> used;
    QString next;
    qsizetype last = 0;
    for (auto it = shape.globalMatch(out); it.hasNext();) {
        const auto m = it.next();
        if (!used.contains(m.captured(2))) { used << m.captured(2); continue; }
        next += out.mid(last, m.capturedStart(2) - last) + QString::number(++top);
        last = m.capturedEnd(2);
    }
    return next + out.mid(last);
}

// Office đời mới ghi thêm thông tin bình luận vào các phần riêng (w15, w16cid, w16cex).
// Bỏ mục của bình luận đã xoá; phần nào rỗng thì bỏ cả phần lẫn liên kết tới nó.
static void pruneCommentParts(QHash<QString, QByteArray> &old, const QString &comments,
                              const std::function<QString(const char *, const char *)> &partName) {
    auto values = [](const QString &text, const QString &attr) {
        QSet<QString> out;
        auto it = QRegularExpression("\\b" + attr + "=\"([^\"]*)\"").globalMatch(text);
        while (it.hasNext()) out << it.next().captured(1);
        return out;
    };
    auto unlink = [&](const QString &name) {  // bỏ phần cùng khai báo và liên kết của nó
        old.remove(name);
        const QString file = QRegularExpression::escape(name.section('/', -1));
        auto drop = [&](const char *where, const QString &pattern) {
            old[where] = QString::fromUtf8(old.value(where)).remove(QRegularExpression(pattern)).toUtf8();
        };
        drop("[Content_Types].xml", "<Override [^>]*PartName=\"/word/" + file + "\"[^>]*/>");
        drop("word/_rels/document.xml.rels", "<Relationship [^>]*Target=\"(/word/)?" + file + "\"[^>]*/>");
    };
    QSet<QString> alive = values(comments, "w14:paraId"), durable;
    const struct { const char *type, *def, *element, *key; } parts[] = {
        {"commentsExtended", "commentsExtended.xml", "w15:commentEx", "w15:paraId"},
        {"commentsIds", "commentsIds.xml", "w16cid:commentId", "w16cid:paraId"},
        {"commentsExtensible", "commentsExtensible.xml", "w16cex:commentExtensible", "w16cex:durableId"}};
    for (const auto &part : parts) {
        const QString name = partName(part.type, part.def);
        if (!old.contains(name)) continue;
        if (QByteArray(part.type) == "commentsExtensible") alive = durable;
        const QString text = QString::fromUtf8(old.value(name)), el = part.element;
        const QRegularExpression re("<" + el + "\\b[^>]*?/>|<" + el + "\\b[^>]*>.*?</" + el + ">",
                                    QRegularExpression::DotMatchesEverythingOption);
        QString out;
        qsizetype last = 0;
        int left = 0;
        auto it = re.globalMatch(text);
        while (it.hasNext()) {
            const auto m = it.next();
            out += text.mid(last, m.capturedStart() - last);
            last = m.capturedEnd();
            if (!alive.intersects(values(m.captured().section('>', 0, 0), part.key))) continue;
            out += m.captured();
            left++;
            durable.unite(values(m.captured(), "w16cid:durableId"));
        }
        if (left) { old[name] = (out + text.mid(last)).toUtf8(); continue; }
        unlink(name);
    }
    if (comments.isEmpty()) unlink(partName("comments", "comments.xml"));
}

// Dấu trang giữ từ tệp gốc và dấu trang mới có thể trùng số: đánh số lại cho cả tài liệu.
static QString renumberMarks(const QString &body, int next) {
    static const QRegularExpression re("<w:bookmark(Start|End)\\b[^>]*?\\bw:id=\"(-?\\d+)\"[^>]*?(?:/>|>\\s*</w:bookmark(?:Start|End)>)");
    struct Mark { qsizetype from, len, idAt, idLen; bool start; int id; bool paired, drop; };
    QVector<Mark> marks;
    QHash<QString, QVector<int>> open;
    static const QRegularExpression named("\\bw:name=\"([^\"]*)\"");
    QSet<QString> names;  // chép dán đoạn có dấu trang sinh tên trùng: chỉ giữ cái đầu (Word không phân biệt hoa thường)
    for (auto it = re.globalMatch(body); it.hasNext();) {
        const auto m = it.next();
        Mark k{m.capturedStart(), m.capturedLength(), m.capturedStart(2), m.capturedLength(2), m.captured(1) == "Start", 0, false, false};
        const QString old = m.captured(2);
        if (k.start) {
            const QString name = named.match(m.captured(0)).captured(1).toLower();
            k.drop = !name.isEmpty() && names.contains(name);
            names << name;
            k.id = k.drop ? -1 : next++;
            open[old] << marks.size();
        } else if (!open[old].isEmpty()) { Mark &s = marks[open[old].takeLast()]; s.paired = k.paired = true; k.id = s.id; k.drop = s.drop; }
        marks << k;
    }
    QString out;
    qsizetype last = 0;
    for (const Mark &k : std::as_const(marks)) {
        out += body.mid(last, k.from - last);
        last = k.from + k.len;
        if (k.drop || (!k.start && !k.paired)) continue;  // đuôi mồ côi: Word coi là lỗi, bỏ
        out += body.mid(k.from, k.idAt - k.from) + QString::number(k.id) + body.mid(k.idAt + k.idLen, last - k.idAt - k.idLen);
        if (!k.paired) out += "<w:bookmarkEnd w:id=\"" + QString::number(k.id) + "\"/>";  // đầu thiếu đuôi: đóng tại chỗ
    }
    return out + body.mid(last);
}

// Phần tử gốc rỗng viết tắt (<w:footnotes .../>) thành cặp mở/đóng, để còn chèn thêm vào trong
static QString openRoot(QString x, const QString &root) {
    const qsizetype at = x.indexOf("<" + root + " ") >= 0 ? x.indexOf("<" + root + " ") : x.indexOf("<" + root);
    const qsizetype end = at < 0 ? -1 : x.indexOf('>', at);
    if (end > 0 && x[end - 1] == '/') x.replace(end - 1, 2, "></" + root + ">");
    return x;
}
static QString xmlOf(const QDomNode &n) {
    QString out;
    QTextStream ts(&out);
    n.save(ts, -1);
    return out;
}
// Thuộc tính ngoài chuẩn w: (w14:, w16du:, tiền tố lạ...) của một phần tử, để ghi lại y nguyên.
static QString extAttrs(const QDomElement &e) {
    QStringList out;
    const auto map = e.attributes();
    for (int i = 0; i < map.size(); i++) {
        const QDomAttr a = map.item(i).toAttr();
        const QString prefix = a.name().section(':', 0, 0);
        if (!a.name().contains(':') || prefix == "w" || prefix == "r" || prefix == "xml") continue;
        out << " " + a.name() + "=\"" + a.value().toHtmlEscaped() + "\"";
    }
    out.sort();
    return out.join(QString());
}
// Con trực tiếp có tên cần tìm, đi xuyên qua ô điều khiển nội dung; kèm ô điều khiển trong cùng bao quanh.
static QList<QPair<QDomElement, QDomElement>> children(const QDomElement &parent, const QStringList &tags, const QDomElement &sdt = {}) {
    QList<QPair<QDomElement, QDomElement>> out;
    for (auto e = parent.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
        if (tags.contains(e.tagName())) out.append({e, sdt});
        else if (e.tagName() == "w:sdt") out += children(e.firstChildElement("w:sdtContent"), tags, e);
        else if (e.tagName() == "w:customXml") out += children(e, tags, sdt);
    }
    return out;
}
static QString sdtHead(const QDomElement &sdt) {
    QString out;
    for (const char *tag : {"w:sdtPr", "w:sdtEndPr"}) {
        const QDomElement e = sdt.firstChildElement(tag);
        if (!e.isNull()) out += xmlOf(e);
    }
    return out;
}
// Thẻ bọc quanh chữ trong đoạn (lưu chung ở CharFmt::sdt): ô điều khiển nội dung hoặc smartTag.
static QString wrapOpen(const QString &sdt) {
    const QString head = sdt.section(QChar(1), 1);
    return head.startsWith("<w:smartTag") ? head : "<w:sdt>" + head + "<w:sdtContent>";
}
static QString wrapClose(const QString &sdt) {
    const QString head = sdt.section(QChar(1), 1);
    if (!head.startsWith("<w:smartTag")) return QStringLiteral("</w:sdtContent></w:sdt>");
    static const QRegularExpression tag("<w:smartTag[\\s>]");  // smartTag lồng nhau nằm chung một chuỗi mở
    return QStringLiteral("</w:smartTag>").repeated(head.count(tag));
}
// Ô điều khiển nội dung bọc cả hàng hoặc cả ô: nhớ từng lớp (ngoài vào trong) trong thuộc tính hàng/ô.
static QString wrapMarks(const QDomElement &item, const QDomElement &stop, QVector<QDomElement> &ids) {
    QString out;
    for (QDomElement p = item.parentNode().toElement(); !p.isNull() && p != stop; p = p.parentNode().toElement())
        if (p.tagName() == "w:sdt") {
            const QString head = sdtHead(p);
            qsizetype id = ids.indexOf(p) + 1;  // so đúng nút (bộ đọc XML riêng không ghi số dòng, cột)
            if (!id) { ids << p; id = ids.size(); }
            out.prepend("<tv:sdt n=\"" + QString::number(id) + "\">" + head + "</tv:sdt>");
        }
    return out;
}
static const QRegularExpression wrapRe("<tv:sdt n=\"(\\d+)\">(.*?)</tv:sdt>", QRegularExpression::DotMatchesEverythingOption);
// phần giữ nguyên của bảng lồng đứng đầu ô (trước nó không có đoạn nào trong tệp)
static const char *TABLE_FIRST = "</w:p><!--tv:first-->";
// gạch đôi đang bật (w:val="0" là lệnh tắt, không tính)
static const QRegularExpression dsOn("<w:dstrike\\b(?![^>]*w:val=\"(?:0|false|off)\")[^>]*/>");
static bool hasDstrike(const QString &x) { return x.contains(QLatin1String("<w:dstrike")) && x.contains(dsOn); }
static const char *RPR_ORDER = "rStyle rFonts b bCs i iCs caps smallCaps strike dstrike outline shadow emboss imprint noProof snapToGrid vanish webHidden color spacing w kern position sz szCs highlight u effect bdr shd fitText vertAlign rtl cs em lang eastAsianLayout specVanish oMath rPrChange";
static const char *PPR_ORDER = "pStyle keepNext keepLines pageBreakBefore framePr widowControl numPr suppressLineNumbers pBdr shd tabs suppressAutoHyphens kinsoku wordWrap overflowPunct topLinePunct autoSpaceDE autoSpaceDN bidi adjustRightInd snapToGrid spacing ind contextualSpacing mirrorIndents suppressOverlap jc textDirection textAlignment textboxTightWrap outlineLvl divId cnfStyle rPr sectPr pPrChange";
static const char *SECT_ORDER = "headerReference footerReference footnotePr endnotePr type pgSz pgMar paperSrc pgBorders lnNumType pgNumType cols formProt vAlign noEndnote titlePg textDirection bidi rtlGutter docGrid printerSettings sectPrChange";
// Tách một đoạn XML thành các phần tử con cấp một (không cần khai báo namespace).
static QList<QPair<QString, QString>> fragments(const QString &inner) {
    QList<QPair<QString, QString>> out;
    int i = 0;
    while ((i = inner.indexOf('<', i)) >= 0) {
        int n = i + 1;
        while (n < inner.size() && !inner[n].isSpace() && inner[n] != '>' && inner[n] != '/') n++;
        const QString name = inner.mid(i + 1, n - i - 1);
        int gt = inner.indexOf('>', n), end;
        if (gt < 0) break;
        if (inner[gt - 1] == '/') end = gt + 1;
        else {
            int depth = 1, at = gt + 1;
            while (depth && (at = inner.indexOf('<', at)) >= 0) {
                const int close = inner.indexOf('>', at);
                if (close < 0) return out;
                if (inner[at + 1] == '/') depth--;
                else if (inner[close - 1] != '/' && inner[at + 1] != '!' && inner[at + 1] != '?') depth++;
                at = close + 1;
            }
            if (at < 0) break;
            end = at;
        }
        out.append({name, inner.mid(i, end - i)});
        i = end;
    }
    return out;
}
// Ghép các phần tử theo đúng thứ tự lược đồ (Word từ chối tệp sai thứ tự). Phần tử đến sau không đè phần tử trước.
static QString ordered(const QString &inner, const char *order) {
    const QStringList names = QString::fromLatin1(order).split(' ');
    QList<QPair<int, QString>> items;
    QSet<QString> seen;
    for (const auto &f : fragments(inner)) {
        const QString local = f.first.section(':', -1);
        const bool many = local == "headerReference" || local == "footerReference";
        if (!many && seen.contains(f.first)) continue;
        seen << f.first;
        const int at = names.indexOf(local);
        items.append({at < 0 ? names.size() : at, f.second});
    }
    std::stable_sort(items.begin(), items.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    QString out;
    for (const auto &x : items) out += x.second;
    return out;
}
// Sắp lại các phần tử trong một w:sectPr cho đúng lược đồ.
static QString tidySect(const QString &sect) {
    const int head = sect.indexOf('>'), close = sect.lastIndexOf("</w:sectPr>");
    if (head < 0 || close < head) return sect;
    return sect.left(head + 1) + ordered(sect.mid(head + 1, close - head - 1), SECT_ORDER) + "</w:sectPr>";
}
// Dấu bằng nội dung của một khối: nếu không đổi so với lúc mở thì ghi lại XML gốc.
static QByteArray blockSig(const Doc &d, const Block &b) {
    QByteArray out;
    QDataStream s(&out, QIODevice::WriteOnly);
    // chuỗi rỗng và chuỗi chưa gán là một: QDataStream ghi khác nhau làm khối chưa sửa bị ghi lại, mất XML gốc
    auto str = [](const QString &x) { return x.isNull() ? QStringLiteral("") : x; };
    auto para = [&](const Para &p) {
        const ParaFmt &f = p.pf;
        s << str(p.text) << f.align << f.indent << f.firstLine << f.indentRight << f.spacing << f.lineRule << f.lineH << f.before << f.after << f.list << f.level
          << f.dropCap << quint32(f.shading) << f.border << f.style << str(f.bookmark) << f.toc << str(f.sect) << str(f.pAttrs) << str(f.markRev);
        int last = -1;
        for (int i = 0; i < p.len(); i++) {
            if (p.fmt[i] == last) continue;
            last = p.fmt[i];
            const CharFmt &c = d.formats[last];
            s << i << str(c.font) << c.size << c.bold << c.italic << c.underline << c.strike << c.vert << quint32(c.color) << quint32(c.highlight)
              << str(c.link) << c.outline << c.shadow << c.comment << str(c.raw) << str(c.rExtra) << str(c.rAttrs) << str(c.sdt) << str(c.rev) << str(c.hAttrs);
            if (c.cellPara > 0 && c.cellPara <= d.cellParas.size())  // các đoạn sau trong ô bảng
                s << c.cellPara << paraValues(d.cellParas[c.cellPara - 1]) << d.cellParas[c.cellPara - 1].style;
        }
    };
    s << int(b.kind) << b.column << b.rows << b.cols << b.colFrac << b.span << b.vm;
    if (b.kind == Block::Text) para(b.para);
    for (const Para &p : b.cells) para(p);
    if (b.kind == Block::Image) {
        const Picture &p = b.pic;
        s << p.w << p.h << p.align << p.shape << p.text << quint32(p.fill) << quint32(p.line) << p.rot << p.wrap << p.x << p.y << p.z << p.bytes;
    }
    return out;
}
static QByteArray sectSig(const Doc &d) {
    QByteArray out;
    QDataStream s(&out, QIODevice::WriteOnly);
    const PageSetup &p = d.page;
    s << p.w << p.h << p.left << p.right << p.top << p.bottom << p.columns << p.lineNumbers << p.lineNumbersRun << p.lineNumberStart << p.lineNumberBy << p.border << p.watermark
      << d.header << d.footer << d.pageNum << d.diffFirst;
    return out;
}

static QString rPrFull(const CharFmt &c, bool off);
// Tên phần tử -> nhóm thuộc tính trong charValues()
static int charGroup(const QString &name) {
    static const QHash<QString, int> g{{"w:rFonts", 0}, {"w:b", 1}, {"w:bCs", 1}, {"w:i", 2}, {"w:iCs", 2}, {"w:u", 3}, {"w:strike", 4},
        {"w:outline", 5}, {"w:shadow", 6}, {"w:color", 7}, {"w:sz", 8}, {"w:szCs", 8}, {"w:highlight", 9}, {"w:shd", 9}, {"w:vertAlign", 10}};
    return g.value(name, -1);
}
// Chữ lấy từ tệp: thuộc tính chưa đổi giữ đúng XML gốc (kể cả không có gì), chỉ thuộc tính người dùng đổi mới ghi mới.
static QString rPr(const CharFmt &c, bool off = false) {
    if (c.orig.isEmpty()) return rPrFull(c, off);
    const QStringList was = c.orig.section(QChar(2), 0, 0).split(QChar(1)), now = charValues(c);
    if (was.size() != now.size()) return rPrFull(c, off);
    const auto direct = fragments(c.orig.section(QChar(2), 1));
    CharFmt plain = c;
    plain.rExtra = hasDstrike(c.rExtra) ? "<w:dstrike/>" : QString();  // chỉ để rPrFull biết có gạch đôi
    const QString whole = rPrFull(plain, true);
    const auto full = fragments(whole.mid(7, whole.size() - 15));
    QString inner;
    for (const auto &f : direct)
        if (const int g = charGroup(f.first); g >= 0 && was[g] == now[g]) inner += f.second;
    for (const auto &f : full)
        if (const int g = charGroup(f.first); g >= 0 && was[g] != now[g]) inner += f.second;
    if (was[9] != now[9] && !c.highlight) inner += "<w:highlight w:val=\"none\"/>";
    if (was[10] != now[10] && !c.vert) inner += "<w:vertAlign w:val=\"baseline\"/>";
    if (was[4] != now[4] && !c.strike) inner += "<w:strike w:val=\"0\"/>";
    if (was[5] != now[5] && !c.outline) inner += "<w:outline w:val=\"0\"/>";
    if (was[6] != now[6] && !c.shadow) inner += "<w:shadow w:val=\"0\"/>";
    QString extra = c.rExtra;
    if (!c.strike && hasDstrike(extra)) extra.remove(dsOn);
    inner = ordered(inner + extra, RPR_ORDER);
    return inner.isEmpty() ? QString() : "<w:rPr>" + inner + "</w:rPr>";
}
static QString rPrFull(const CharFmt &c, bool off) {
    QString f = esc(c.font), sz = QString::number(qRound(c.size * 2));
    QString x = "<w:rPr><w:rFonts w:ascii=\"" + f + "\" w:hAnsi=\"" + f + "\" w:eastAsia=\"" + f + "\" w:cs=\"" + f + "\"/>";
    QString named;
    for (auto &h : HL) if (h.second == c.highlight) named = h.first;
    // thứ tự phần tử theo lược đồ OOXML
    if (c.bold) x += "<w:b/><w:bCs/>"; else if (off) x += "<w:b w:val=\"0\"/><w:bCs w:val=\"0\"/>";
    if (c.italic) x += "<w:i/><w:iCs/>"; else if (off) x += "<w:i w:val=\"0\"/><w:iCs w:val=\"0\"/>";
    const bool dstrike = hasDstrike(c.rExtra);
    if (c.strike && !dstrike) x += "<w:strike/>";
    if (c.outline) x += "<w:outline/>";
    if (c.shadow) x += "<w:shadow/>";
    if (c.color) x += "<w:color w:val=\"" + hex(c.color) + "\"/>"; else if (off) x += "<w:color w:val=\"auto\"/>";
    x += "<w:sz w:val=\"" + sz + "\"/><w:szCs w:val=\"" + sz + "\"/>";
    if (c.highlight && !named.isEmpty()) x += "<w:highlight w:val=\"" + named + "\"/>";
    if (c.underline) x += "<w:u w:val=\"single\"/>"; else if (off) x += "<w:u w:val=\"none\"/>";
    if (c.highlight && named.isEmpty()) x += "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"" + hex(c.highlight) + "\"/>";
    if (c.vert) x += QString("<w:vertAlign w:val=\"%1\"/>").arg(c.vert > 0 ? "superscript" : "subscript");
    if (!c.rExtra.isEmpty()) {
        QString extra = c.rExtra;
        if (dstrike && !c.strike) extra.remove(dsOn);  // người dùng đã bỏ gạch
        return "<w:rPr>" + ordered(x.mid(7) + extra, RPR_ORDER) + "</w:rPr>";
    }
    return x + "</w:rPr>";
}

namespace {
struct Writer {
    const Doc &d;
    QList<QPair<QString, QByteArray>> media;
    QString rels;
    QHash<QString, QString> linkIds;
    int rid = 10, pic = 0, bm = 0;
    QStringList nums;
    int curNum = 0;
    QHash<int, int> commentLeft;  // bình luận -> số ký tự còn phải ghi
    QSet<int> commentOpen;
    bool multi = false;
    QString ridPrefix = "rId", mediaPrefix = "image";
    int numBase = 0;  // cộng vào mã danh sách của mình để không trùng mã trong tệp gốc
    QSet<QString> marks;  // tên dấu trang đã có sẵn trong phần giữ nguyên
    const QHash<QString, QByteArray> *old = nullptr;  // các phần của tệp gốc
    QHash<QString, QString> oldRels;
    QSet<QString> usedOrig;
    QSet<QPair<const Para *, int>> dropped;  // dấu trường mất cặp, không ghi
    const Para *srcPara = nullptr;           // đoạn đang ghi là bản sao (một phần) của đoạn này, từ vị trí srcOff
    int srcOff = 0;
    const Para *srcBase = nullptr;
    int baseOff = 0;
    bool pageBefore = false;                 // đoạn kế tiếp mang w:pageBreakBefore
    // Ghép begin - separate - end; người dùng xoá mất một nửa thì bỏ cả phần còn lại để tệp không hỏng.
    void checkFields() {
        struct Mark { QPair<const Para *, int> at; int kind; };
        QVector<QVector<Mark>> open;
        auto separated = [](const QVector<Mark> &f) { for (const Mark &m : f) if (m.kind == 2) return true; return false; };
        auto scan = [&](const Para &p) {
            for (int i = 0; i < p.len(); i++) {
                if (p.text[i] != TOKEN) continue;
                const QString &r = d.formats[p.fmt[i]].raw;
                const QPair<const Para *, int> at{&p, i};
                const int begins = r.count("fldCharType=\"begin\"");
                if (begins && begins == r.count("fldCharType=\"end\"")) continue;  // trường trọn vẹn trong một dấu (XE, TA)
                if (begins) open.append({{at, 0}});
                else if (r.contains("fldCharType=\"separate\"")) { if (open.isEmpty() || separated(open.last())) dropped << at; else open.last().append({at, 2}); }
                else if (r.contains("fldCharType=\"end\"")) { if (open.isEmpty()) dropped << at; else open.removeLast(); }
                else if (r.contains("<w:instrText")) {  // mã trường chỉ hợp lệ khi còn một lớp chưa tới phần kết quả
                    if (std::all_of(open.cbegin(), open.cend(), separated)) dropped << at; else open.last().append({at, 1});
                }
            }
        };
        for (const Block &b : d.blocks) {
            if (b.kind == Block::Text) scan(b.para);
            for (const Para &p : b.cells) scan(p);
        }
        for (const auto &f : open) for (const Mark &m : f) dropped << m.at;
    }
    bool touchesDropped(const Block &b) const {
        for (const auto &x : dropped) {
            if (x.first == &b.para) return true;
            for (const Para &p : b.cells) if (x.first == &p) return true;
        }
        return false;
    }

    QString rel(const QString &type, const QString &target, bool ext = false) {
        if (target.startsWith("tv_"))  // đầu/cuối trang do lần lưu trước tạo: dùng lại liên kết cũ
            for (auto it = oldRels.cbegin(); it != oldRels.cend(); ++it)
                if (it.value() == target) return it.key();
        QString id = ridPrefix + QString::number(rid++);
        QString to = target;
        if (ext) {  // Word không mở được tệp có địa chỉ liên kết chứa dấu cách hay ký tự cấm
            QString out;
            for (const QChar c : std::as_const(to))
                if (c.unicode() <= 32 || QString("<>\"{}|^`").contains(c)) out += QString("%%1").arg(uint(c.unicode()), 2, 16, QChar('0')).toUpper();
                else out += c;
            to = out;
        }
        rels += "<Relationship Id=\"" + id + "\" Type=\"" + REL + type + "\" Target=\"" + esc(to) + "\"" +
                (ext ? " TargetMode=\"External\"" : "") + "/>";
        return id;
    }
    int revId = 200000;
    QString revTag(const QString &r, const char *close = "") {
        const QStringList a = r.split(QChar(1));
        const bool move = a.value(3) == "m";
        QString x = QString("<w:%1 w:id=\"%2\" w:author=\"%3\"").arg(a.value(0) == "d" ? (move ? "moveFrom" : "del") : (move ? "moveTo" : "ins")).arg(revId++).arg(esc(a.value(1)));
        if (!a.value(2).isEmpty()) x += " w:date=\"" + esc(a.value(2)) + "\"";
        return x + close + ">";
    }
    QString revOpen(const QString &r) {  // lần chèn bên ngoài đứng trước lần xoá bên trong
        QString x;
        if (r.contains(QChar(2))) x += revTag(r.section(QChar(2), 1));
        return x + revTag(r.section(QChar(2), 0, 0));
    }
    static bool moved(const QString &r) { return r.section(QChar(1), 3, 3) == "m"; }
    static QString revClose(const QString &r) {
        const QString inner = r.section(QChar(2), 0, 0);
        QString x = r.startsWith('d') ? (moved(inner) ? "</w:moveFrom>" : "</w:del>") : (moved(inner) ? "</w:moveTo>" : "</w:ins>");
        if (r.contains(QChar(2))) x += moved(r.section(QChar(2), 1)) ? "</w:moveTo>" : "</w:ins>";
        return x;
    }
    static QString asDeleted(QString x) {
        x.replace("<w:t>", "<w:delText>").replace("<w:t ", "<w:delText ").replace("</w:t>", "</w:delText>")
         .replace("<w:instrText", "<w:delInstrText").replace("</w:instrText>", "</w:delInstrText>");
        return x;
    }
    QString commentId(int n) const {
        return n <= d.comments.size() && !d.comments[n - 1].id.isEmpty() ? d.comments[n - 1].id : QString::number(100000 + n);
    }
    QString commentEnd(int n) const {
        QString x;
        if (n > 0 && n <= d.comments.size())
            for (int m : d.comments[n - 1].with)
                if (commentOpen.contains(m) && !commentLeft.value(m)) x += commentEndOne(m);
        return x + commentEndOne(n);
    }
    QString commentEndOne(int n) const {
        const QString id = commentId(n);
        return "<w:commentRangeEnd w:id=\"" + id + "\"/><w:r><w:commentReference w:id=\"" + id + "\"/></w:r>";
    }
    QString runs(const Para &p) {
        QString lastRaw;
        QString x, openLink, openSdt, openRev;
        auto endRev = [&] { if (!openRev.isEmpty()) x += revClose(openRev); openRev.clear(); };
        int i = 0;
        while (i < p.len()) {
            int j = i + 1;
            while (j < p.len() && p.fmt[j] == p.fmt[i]) j++;
            const CharFmt &c = d.formats[p.fmt[i]];
            if (c.raw.startsWith("</w:p>")) {  // phần giữ nguyên cắt ngang đoạn (bảng lồng...): đóng mọi thẻ đang mở
                endRev();
                if (!openLink.isEmpty()) { x += "</w:hyperlink>"; openLink.clear(); }
                if (!openSdt.isEmpty()) { x += wrapClose(openSdt); openSdt.clear(); }
                for (int k = i; k < j; k++) if (!dropped.contains({srcPara ? srcPara : &p, srcOff + k})) x += c.raw;
                if (c.comment) commentLeft[c.comment] -= j - i;
                lastRaw.clear();
                i = j;
                continue;
            }
            const QString link = c.link.isEmpty() ? QString() : c.link + QChar(1) + c.hAttrs;  // hai liên kết kề nhau cùng địa chỉ vẫn là hai
            if (c.rev != openRev || c.sdt != openSdt || link != openLink) endRev();
            if (c.sdt != openSdt) {
                if (!openLink.isEmpty()) { x += "</w:hyperlink>"; openLink.clear(); }
                if (!openSdt.isEmpty()) x += wrapClose(openSdt);
                openSdt = c.sdt;
                if (!openSdt.isEmpty()) x += wrapOpen(openSdt);
            }
            if (link != openLink) {
                if (!openLink.isEmpty()) x += "</w:hyperlink>";
                openLink = link;
                if (c.link.startsWith('#')) x += "<w:hyperlink w:anchor=\"" + esc(c.link.mid(1)) + "\"" + c.hAttrs + ">";
                else if (!c.link.isEmpty()) {
                    if (!linkIds.contains(c.link)) linkIds[c.link] = rel("hyperlink", c.link, true);
                    x += "<w:hyperlink r:id=\"" + linkIds[c.link] + "\"" + c.hAttrs + ">";
                }
            }
            if (c.comment && !commentOpen.contains(c.comment)) {
                if (c.comment <= d.comments.size())
                    for (int m : d.comments[c.comment - 1].with)
                        if (!commentOpen.contains(m)) { commentOpen << m; x += "<w:commentRangeStart w:id=\"" + commentId(m) + "\"/>"; }
                commentOpen << c.comment;
                x += "<w:commentRangeStart w:id=\"" + commentId(c.comment) + "\"/>";
            }
            if (c.rev != openRev && !c.raw.startsWith("</w:p>")) { openRev = c.rev; if (!openRev.isEmpty()) x += revOpen(openRev); }
            if (!c.raw.isEmpty()) {  // phần giữ nguyên: ghi XML gốc, chữ hiển thị bỏ qua
                const QString raw = c.rev.startsWith('d') && !moved(c.rev.section(QChar(2), 0, 0)) ? asDeleted(c.raw) : c.raw;
                if (p.text[i] == TOKEN) { for (int k = i; k < j; k++) if (!dropped.contains({srcPara ? srcPara : &p, srcOff + k})) x += raw; }
                else if (QString::fromUtf8("▣□*").contains(p.text[i])) { for (int k = i; k < j; k++) x += raw; }
                else if (c.raw != lastRaw) x += raw;
                lastRaw = p.text[i] == TOKEN ? QString() : c.raw;
                if (c.comment && (commentLeft[c.comment] -= j - i) == 0) { endRev(); x += commentEnd(c.comment); }
                i = j;
                continue;
            }
            lastRaw.clear();
            QString props = rPr(c, d.pkg != nullptr);
            if (const int at = props.indexOf(QLatin1String("<w:rPrChange")); at >= 0) {  // dấu chèn/xoá chỉ hợp lệ ở dấu đoạn
                static const QRegularExpression mark("<w:(?:ins|del|moveFrom|moveTo)\\b[^>]*/>");
                QString tail = props.mid(at);
                props = props.left(at) + tail.remove(mark);
            }
            x += "<w:r" + c.rAttrs + ">" + props;
            QString t;
            const QString tn = c.rev.startsWith('d') && !moved(c.rev.section(QChar(2), 0, 0)) ? "w:delText" : "w:t";
            auto flush = [&] { if (!t.isEmpty()) x += "<" + tn + " xml:space=\"preserve\">" + esc(t) + "</" + tn + ">"; t.clear(); };
            for (int k = i; k < j; k++) {
                QChar ch = p.text[k];
                if (ch == '\t') { flush(); x += "<w:tab/>"; }
                else if (ch == QChar::LineSeparator) { flush(); x += "<w:br/>"; }
                else if (ch == QChar(0x00AD)) { flush(); x += "<w:softHyphen/>"; }
                else if (ch == QChar(0x2011)) { flush(); x += "<w:noBreakHyphen/>"; }
                else t += ch;
            }
            flush();
            x += "</w:r>";
            if (c.comment && (commentLeft[c.comment] -= j - i) == 0) { endRev(); x += commentEnd(c.comment); }
            i = j;
        }
        endRev();
        if (!openLink.isEmpty()) x += "</w:hyperlink>";
        if (!openSdt.isEmpty()) x += wrapClose(openSdt);
        return x;
    }
    QString para(const Para &src, const QString &prefix = {}) {
        Para p = src;
        QString cap;
        const QString oldCap = p.pf.capXml.section(QChar(1), 1, 1);
        if (p.pf.dropCap > 1 && !oldCap.isEmpty() && p.pf.capXml.section(QChar(1), 0, 0).toInt() == p.pf.dropCap && p.text.startsWith(oldCap)) {
            cap = p.pf.capXml.section(QChar(1), 2);  // chữ hoa đầu đoạn chưa đổi: giữ đoạn khung gốc
            p.remove(0, oldCap.size());
        } else if (p.pf.dropCap > 1 && p.len() > 1 && !p.pf.list && (p.text[0].isLetterOrNumber() || p.text[0].isPunct()) && d.formats[p.fmt.first()].raw.isEmpty()) {
            // Word tách chữ hoa đầu đoạn thành một đoạn khung; dấu giữ chỗ (hình, trường) và nửa ký tự không tách được
            int n = 1;
            while (n < p.len() && p.text[n].isMark()) n++;  // dấu tiếng Việt dạng tổ hợp đi cùng chữ cái
            CharFmt c = d.formats[p.fmt.first()];
            c.size *= 1.22 * p.pf.spacing * p.pf.dropCap;
            cap = "<w:p><w:pPr><w:keepNext/><w:framePr w:dropCap=\"drop\" w:lines=\"" + QString::number(p.pf.dropCap) +
                  "\" w:wrap=\"around\" w:vAnchor=\"text\" w:hAnchor=\"text\"/></w:pPr><w:r>" + rPr(c) + "<w:t>" + esc(p.text.left(n)) + "</w:t></w:r></w:p>";
            if (d.formats[p.fmt.first()].comment) commentLeft[d.formats[p.fmt.first()].comment]--;
            p.remove(0, n);
        }
        const ParaFmt &f = p.pf;
        // đoạn lấy từ tệp: nhóm thuộc tính chưa đổi giữ đúng XML gốc (hoặc không ghi gì, để theo kiểu)
        const QStringList was = f.orig.isEmpty() ? QStringList() : f.orig.section(QChar(2), 0, 0).split(QChar(1));
        const QStringList now = paraValues(f);
        const auto direct = fragments(f.orig.section(QChar(2), 1));
        auto kept = [&](int group, const char *name, QString &out) {
            if (was.size() != now.size() || was[group] != now[group]) return false;
            for (const auto &d : direct) if (d.first == QLatin1String(name)) out += d.second;
            return true;
        };
        QString x;
        if (pageBefore) { x += "<w:pageBreakBefore/>"; pageBefore = false; }
        if (f.toc) x += QString("<w:pStyle w:val=\"%1\"/>").arg(!f.pStyle.isEmpty() ? f.pStyle : "TOC" + QString::number(f.toc));
        else if (!f.pStyle.isEmpty() && f.style == f.pStyleKind) x += "<w:pStyle w:val=\"" + esc(f.pStyle) + "\"/>";
        else if (f.style != Normal && f.style != f.pStyleKind) x += QString("<w:pStyle w:val=\"%1\"/>").arg(styleId(f.style));
        if (!f.list) curNum = 0;
        if (!kept(4, "w:numPr", x)) {
            if (f.list) {
                QString id = "1";
                if (!f.numId.isEmpty() && f.list == f.numList) id = f.numId;
                else if (f.list == 3) { id = QString::number(numBase + 999); multi = true; }
                else if (f.list == 2) {
                    if (!curNum) { curNum = numBase + 2 + nums.size(); nums << QString::number(curNum); }
                    id = QString::number(curNum);
                } else id = QString::number(numBase + 1);
                x += QString("<w:numPr><w:ilvl w:val=\"%1\"/><w:numId w:val=\"%2\"/></w:numPr>").arg(f.level).arg(id);
            } else if (f.numId == "0" || !was.isEmpty()) x += "<w:numPr><w:ilvl w:val=\"0\"/><w:numId w:val=\"0\"/></w:numPr>";
        }
        if (!f.border && f.bdr.startsWith("<w:pBdr")) {
            static const QRegularExpression drawn("w:val=\"(?!nil\"|none\")");
            if (!f.bdr.contains(drawn)) x += f.bdr;
        }
        if (f.border && !(f.bdr.startsWith("style") && f.style == f.pStyleKind)) {
            if (!f.bdr.isEmpty() && !f.bdr.startsWith("style")) x += f.bdr;
            else {
                x += "<w:pBdr>";
                const QPair<const char *, int> sides[] = {{"top", 1}, {"left", 4}, {"bottom", 2}, {"right", 8}};
                for (const auto &s : sides)
                    if (f.border & s.second)
                        x += QString("<w:%1 w:val=\"single\" w:sz=\"4\" w:space=\"1\" w:color=\"%2\"/>").arg(s.first, f.borderColor ? hex(f.borderColor) : QString("000000"));
                x += "</w:pBdr>";
            }
        }
        if (!kept(3, "w:shd", x)) {
            if (f.shading) x += "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"" + hex(f.shading) + "\"/>";
            else if (!was.isEmpty()) x += "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"auto\"/>";
        }
        if (f.toc && was.isEmpty() && f.tabs.isEmpty() && !f.pExtra.contains("<w:tabs"))
            x += "<w:tabs><w:tab w:val=\"right\" w:leader=\"dot\" w:pos=\"" + tw(d.page.colW()) + "\"/></w:tabs>";
        else if (was.isEmpty() && !f.tabs.isEmpty() && !f.pExtra.contains("<w:tabs")) {  // đoạn mới có điểm dừng tab
            x += "<w:tabs>";
            for (const QString &stop : f.tabs.split(';', Qt::SkipEmptyParts)) {
                const QStringList s = stop.split(',');
                if (s.size() < 3) continue;
                x += "<w:tab w:val=\"" + esc(s[1]) + "\"" + (s[2] == "none" ? QString() : " w:leader=\"" + esc(s[2]) + "\"") +
                     " w:pos=\"" + tw(s[0].toDouble()) + "\"/>";
            }
            x += "</w:tabs>";
        }
        if (!kept(0, "w:spacing", x))
            x += "<w:spacing w:before=\"" + tw(f.before) + "\" w:after=\"" + tw(f.after) + "\" w:line=\"" +
                 (f.lineRule ? tw(f.lineH) : QString::number(qRound(f.spacing * 240))) + "\" w:lineRule=\"" +
                 (f.lineRule == 1 ? "exact" : f.lineRule == 2 ? "atLeast" : "auto") + "\"/>";
        if (!kept(1, "w:ind", x)) {
            if (!f.list)
                x += "<w:ind w:left=\"" + tw(f.indent) + "\" w:right=\"" + tw(f.indentRight) + "\"" +
                     (f.firstLine >= 0 ? " w:firstLine=\"" + tw(f.firstLine) : " w:hanging=\"" + tw(-f.firstLine)) + "\"/>";
            else if (qAbs(f.indent) > 0.05 || f.firstLine != 0) {
                double base = 36 * (f.level + 1), hang = f.list == 3 ? 36 : 18;
                if (!f.numId.isEmpty() && f.list == f.numList && d.lists.contains(f.numId)) {
                    const ListLevel l = d.lists[f.numId].levels.value(f.level);
                    base = l.left; hang = l.hanging;
                }
                if (f.firstLine != 0) hang = -f.firstLine;
                x += "<w:ind w:left=\"" + tw(base + f.indent) + (hang >= 0 ? "\" w:hanging=\"" + tw(hang) : "\" w:firstLine=\"" + tw(-hang)) + "\"/>";
            }
        }
        static const char *al[] = {"left", "center", "right", "both"};
        if (!kept(2, "w:jc", x)) x += QString("<w:jc w:val=\"%1\"/>").arg(al[f.align]);
        QString markPr = rPr(d.formats[p.endFmt]);
        if (!f.markRev.isEmpty()) {
            if (markPr.isEmpty()) markPr = "<w:rPr></w:rPr>";
            markPr.insert(7, revTag(f.markRev.section(QChar(2), 0, 0), "/"));
        }
        x += f.pExtra + markPr + tidySect(f.sect);
        x = ordered(x, PPR_ORDER);
        x = "<w:p" + f.pAttrs + ">" + (x.isEmpty() ? QString() : "<w:pPr>" + x + "</w:pPr>");
        srcPara = srcBase ? srcBase : &src; srcOff = baseOff + src.len() - p.len();
        QString body = prefix + runs(p);
        srcPara = nullptr; srcOff = 0;
        if (!f.bookmark.isEmpty() && !marks.contains(f.bookmark)) {
            int id = 90000 + bm++;
            body = QString("<w:bookmarkStart w:id=\"%1\" w:name=\"%2\"/>").arg(id).arg(esc(f.bookmark)) + body +
                   QString("<w:bookmarkEnd w:id=\"%1\"/>").arg(id);
        }
        // ô mở đầu bằng bảng lồng: thuộc tính đoạn thuộc về đoạn đứng sau bảng, không sinh đoạn rỗng phía trước
        if (const QString first = p.len() ? d.formats[p.fmt.first()].raw : QString();
            first.startsWith(TABLE_FIRST) && first.endsWith("<w:p>") && body.startsWith(first)) {
            const qsizetype skip = QString(TABLE_FIRST).size();
            return cap + first.mid(skip, first.size() - skip - 5) + x + body.mid(first.size()) + "</w:p>";
        }
        return cap + x + body + "</w:p>";
    }
    QString shapeXml(const Picture &p, int n, const QString &cx, const QString &cy) {
        const int k = p.shape;
        auto fillXml = [](QRgb c) { return c ? "<a:solidFill><a:srgbClr val=\"" + hex(c) + "\"/></a:solidFill>" : QString("<a:noFill/>"); };
        QString ends;
        if (k == ShArrow2) ends += "<a:headEnd type=\"triangle\"/>";
        if (k == ShArrow || k == ShArrow2) ends += "<a:tailEnd type=\"triangle\"/>";
        const bool isLine = k == ShLine || k == ShArrow || k == ShArrow2;
        QString x = "<a:graphic><a:graphicData uri=\"http://schemas.microsoft.com/office/word/2010/wordprocessingShape\"><wps:wsp>";
        x += k == ShTextBox || k == ShWordArt ? "<wps:cNvSpPr txBox=\"1\"/>" : "<wps:cNvSpPr/>";
        x += "<wps:spPr><a:xfrm rot=\"" + QString::number(qRound64(p.rot * 60000)) + "\"><a:off x=\"0\" y=\"0\"/><a:ext cx=\"" + cx + "\" cy=\"" + cy + "\"/></a:xfrm>";
        x += QString("<a:prstGeom prst=\"%1\"><a:avLst/></a:prstGeom>").arg(shapePreset(k));
        x += isLine ? QString("<a:noFill/>") : fillXml(p.fill);
        x += "<a:ln w=\"" + QString(isLine ? "19050" : "12700") + "\">" + fillXml(p.line) + ends + "</a:ln></wps:spPr>";
        if (!p.text.isEmpty()) {
            CharFmt c;
            if (k == ShWordArt) {
                QFont wf("Times New Roman");  // cỡ chữ vừa cả chiều cao lẫn bề rộng khung
                wf.setBold(true);
                wf.setPixelSize(100);
                const double natural = qMax(1.0, QFontMetricsF(wf).horizontalAdvance(p.text));
                c.size = qBound(8.0, qMin(p.h * 0.7, (p.w - 18) * 100 / natural), 200.0);
                c.bold = true;
                c.color = 0xff4472c4;
            } else if (p.fill && qGray(p.fill) < 140) c.color = 0xffffffff;
            x += "<wps:txbx><w:txbxContent>";
            const QString kept = p.text == p.origText ? textboxContent(p.orig) : QString();
            if (!kept.isEmpty()) x += kept;  // chữ chưa sửa: giữ định dạng, bảng... trong hộp dù hình đã dời hay đổi cỡ
            else for (const QString &line : p.text.split('\n'))
                x += "<w:p><w:pPr><w:jc w:val=\"center\"/></w:pPr><w:r>" + rPr(c) + "<w:t xml:space=\"preserve\">" + esc(line) + "</w:t></w:r></w:p>";
            x += "</w:txbxContent></wps:txbx>";
        }
        x += "<wps:bodyPr wrap=\"square\" anchor=\"ctr\"/></wps:wsp></a:graphicData></a:graphic>";
        Q_UNUSED(n);
        return x;
    }
    // Nội dung của hộp chữ đầu tiên trong XML gốc (bỏ cặp thẻ bao ngoài).
    static QString textboxContent(const QString &xml) {
        const qsizetype open = xml.indexOf("<w:txbxContent>");
        if (open < 0) return {};
        const qsizetype from = open + 15;
        int depth = 1;
        for (qsizetype at = from; at < xml.size();) {
            const qsizetype a = xml.indexOf("<w:txbxContent>", at), b = xml.indexOf("</w:txbxContent>", at);
            if (b < 0) break;
            if (a >= 0 && a < b) { depth++; at = a + 15; continue; }
            if (!--depth) return xml.mid(from, b - from);
            at = b + 16;
        }
        return {};
    }
    // Một lượt <w:r> chứa ảnh hoặc hình khối, trong dòng hoặc nổi.
    // Hình chưa bị sửa: trả lại nguyên XML gốc (cắt ảnh, viền, bóng, biểu đồ trong hộp chữ...).
    bool original(const Picture &p) {
        if (!old || p.orig.isEmpty() || p.sig() != p.origSig || usedOrig.contains(p.orig) || !sameParts(p)) return false;
        usedOrig.insert(p.orig);
        return true;
    }
    // Các quan hệ mà XML gốc của hình trỏ tới còn nguyên (không phải hình dán từ tệp khác, ảnh chưa thay)
    bool sameParts(const Picture &p) {
        if (!old) return false;
        for (const QString &ref : p.origRefs.split('\n', Qt::SkipEmptyParts)) {  // hình dán từ tệp khác thì không khớp
            const QString id = ref.section('=', 0, 0), target = ref.section('=', 1);
            if (oldRels.value(id) != target) return false;
            const QString path = target.startsWith('/') ? target.mid(1) : "word/" + target;
            if (p.shape < 0 && (p.ext == "png" || p.ext == "jpeg") && target.contains("media/") &&
                p.orig.contains("r:embed=\"" + id + "\"") && !p.orig.contains("svgBlip") && old->value(path) != p.bytes) return false;
        }
        return true;
    }
    // Hình phức hợp (nhóm, biểu đồ nổi...) đã dời hay đổi cỡ: giữ nguyên nội dung, chỉ sửa khung và vị trí
    QString patched(const Picture &p, const QString &cx, const QString &cy) {
        QString x = p.orig;
        if (x.contains("<w:pict")) {  // VML: sửa khung trong style của hình đầu tiên
            static const QRegularExpression style("<v:(?:shape|rect|roundrect|oval|line|group|polyline)\\b[^>]*?\\sstyle=\"([^\"]*)\"");
            const auto m = style.match(x);
            if (!m.hasMatch()) return x;
            QStringList keep;
            static const QSet<QString> mine{"margin-left", "margin-top", "left", "top", "width", "height", "mso-position-horizontal",
                                            "mso-position-vertical", "mso-position-horizontal-relative", "mso-position-vertical-relative"};
            for (const QString &item : m.captured(1).split(';', Qt::SkipEmptyParts))
                if (!mine.contains(item.section(':', 0, 0).trimmed())) keep << item;
            keep << QString("margin-left:%1pt;margin-top:%2pt;width:%3pt;height:%4pt").arg(p.x, 0, 'f', 2).arg(p.y, 0, 'f', 2).arg(p.w, 0, 'f', 2).arg(p.h, 0, 'f', 2);
            x.replace(m.capturedStart(1), m.capturedLength(1), keep.join(';'));
            return x;
        }
        auto first = [&](const QRegularExpression &re, const QString &with) {
            const auto m = re.match(x);
            if (m.hasMatch()) x.replace(m.capturedStart(), m.capturedLength(), with);
        };
        static const QRegularExpression extent("<wp:extent\\b[^>]*/>"), ext("<a:ext cx=\"\\d+\" cy=\"\\d+\"\\s*/>"),
            h("<wp:positionH\\b.*?</wp:positionH>", QRegularExpression::DotMatchesEverythingOption),
            v("<wp:positionV\\b.*?</wp:positionV>", QRegularExpression::DotMatchesEverythingOption);
        first(extent, "<wp:extent cx=\"" + cx + "\" cy=\"" + cy + "\"/>");
        first(ext, "<a:ext cx=\"" + cx + "\" cy=\"" + cy + "\"/>");
        first(h, "<wp:positionH relativeFrom=\"column\"><wp:posOffset>" + QString::number(qRound64(p.x * 12700)) + "</wp:posOffset></wp:positionH>");
        first(v, "<wp:positionV relativeFrom=\"paragraph\"><wp:posOffset>" + QString::number(qRound64(p.y * 12700)) + "</wp:posOffset></wp:positionV>");
        return x;
    }
    QString drawing(const Picture &p) {
        if (original(p)) return p.orig;
        const int n = ++pic;
        const QString cx = QString::number(qRound64(p.w * 12700)), cy = QString::number(qRound64(p.h * 12700));
        QByteArray bytes = p.bytes;
        QString suffix = p.ext;
        if (p.gfx && p.shape < 0 && bytes.isEmpty()) {
            if (!p.orig.isEmpty() && sameParts(p)) return patched(p, cx, cy);
            QBuffer buf;  // sang tệp khác: ghi thành ảnh
            buf.open(QIODevice::WriteOnly);
            p.image.save(&buf, "PNG");
            bytes = buf.data();
            suffix = "png";
        }
        QString graphic;
        if (p.shape < 0) {
            const QString name = mediaPrefix + QString("%1.%2").arg(n).arg(suffix);
            media.append({"word/media/" + name, bytes});
            const QString id = rel("image", "media/" + name);
            graphic = "<a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"><pic:pic>"
                "<pic:nvPicPr><pic:cNvPr id=\"@N\" name=\"@F\"/><pic:cNvPicPr/></pic:nvPicPr>"
                "<pic:blipFill><a:blip r:embed=\"@R\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>"
                "<pic:spPr><a:xfrm rot=\"@T\"><a:off x=\"0\" y=\"0\"/><a:ext cx=\"@X\" cy=\"@Y\"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr>"
                "</pic:pic></a:graphicData></a:graphic>";
            graphic.replace("@N", QString::number(n)).replace("@F", name).replace("@R", id).replace("@X", cx).replace("@Y", cy)
                .replace("@T", QString::number(qRound64(p.rot * 60000)));
            static const QRegularExpression crop("<a:srcRect\\b[^>]*/>");  // giữ phần cắt ảnh khi phải viết lại
            const QString cut = crop.match(p.orig).captured();
            if (!cut.isEmpty()) graphic.replace("<a:stretch>", cut + "<a:stretch>");
        } else graphic = shapeXml(p, n, cx, cy);
        const QString kindName = p.shape == ShWordArt ? "WordArt" : p.shape < 0 ? "Picture" : "Shape";
        const QString docPr = "<wp:docPr id=\"" + QString::number(n) + "\" name=\"" + kindName + " " + QString::number(n) + "\"" +
                              (p.alt.isEmpty() ? QString() : " descr=\"" + esc(p.alt) + "\"") + "/>";
        QString x;
        if (!p.wrap) x = "<wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\"><wp:extent cx=\"" + cx + "\" cy=\"" + cy + "\"/>" + docPr + graphic + "</wp:inline>";
        else {
            x = "<wp:anchor distT=\"0\" distB=\"0\" distL=\"114300\" distR=\"114300\" simplePos=\"0\" relativeHeight=\"" +
                QString::number(251660000 + p.z) + "\" behindDoc=\"" + (p.wrap == 3 ? "1" : "0") +
                "\" locked=\"0\" layoutInCell=\"1\" allowOverlap=\"1\"><wp:simplePos x=\"0\" y=\"0\"/>"
                "<wp:positionH relativeFrom=\"column\"><wp:posOffset>" + QString::number(qRound64(p.x * 12700)) + "</wp:posOffset></wp:positionH>"
                "<wp:positionV relativeFrom=\"paragraph\"><wp:posOffset>" + QString::number(qRound64(p.y * 12700)) + "</wp:posOffset></wp:positionV>"
                "<wp:extent cx=\"" + cx + "\" cy=\"" + cy + "\"/>";
            x += p.wrap == 1 ? "<wp:wrapSquare wrapText=\"largest\"/>" : p.wrap == 2 ? "<wp:wrapTopAndBottom/>" : "<wp:wrapNone/>";
            x += docPr + graphic + "</wp:anchor>";
        }
        x = "<w:drawing>" + x + "</w:drawing>";
        if (p.shape >= 0) x = "<mc:AlternateContent><mc:Choice Requires=\"wps\">" + x + "</mc:Choice></mc:AlternateContent>";
        return "<w:r>" + x + "</w:r>";
    }
    // Một ô bảng có thể gồm nhiều đoạn, ngắt bằng PARA_SEP
    QString cell(const Para &p) {
        if (!p.text.contains(PARA_SEP)) return para(p);
        QString x;
        ParaFmt pf = p.pf;
        for (int from = 0; from <= p.len();) {
            int to = p.text.indexOf(PARA_SEP, from);
            if (to < 0) to = p.len();
            Para seg = p.mid(from, to - from);
            seg.pf = pf;
            if (to < p.len()) {
                CharFmt mark = d.formats[p.fmt[to]];
                if (mark.comment) commentLeft[mark.comment]--;
                if (mark.cellPara > 0 && mark.cellPara <= d.cellParas.size()) pf = d.cellParas[mark.cellPara - 1];
                seg.endFmt = p.fmt[to];
            } else seg.endFmt = p.endFmt;
            srcBase = &p; baseOff = from;
            x += para(seg);
            srcBase = nullptr; baseOff = 0;
            from = to + 1;
        }
        return x;
    }
    QString table(const Block &b) {
        QString pr = b.tblPr;
        if (pr.isEmpty() && !b.gridXml.isEmpty()) pr = "<w:tblPr><w:tblW w:w=\"0\" w:type=\"auto\"/></w:tblPr>";  // bảng của tệp không khai viền
        if (pr.isEmpty()) {
            pr = "<w:tblPr><w:tblW w:w=\"5000\" w:type=\"pct\"/><w:tblBorders>";
            for (const char *s : {"top", "left", "bottom", "right", "insideH", "insideV"})
                pr += QString("<w:%1 w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"000000\"/>").arg(s);
            pr += "</w:tblBorders></w:tblPr>";
        }
        const double total = b.gridW > 0 ? b.gridW : d.page.textW();
        QString x = "<w:tbl>" + pr;
        if (!b.gridXml.isEmpty() && b.colFrac == b.gridFrac) x += b.gridXml;
        else {
            x += "<w:tblGrid>";
            for (double f : b.colFrac) x += "<w:gridCol w:w=\"" + tw(f * total) + "\"/>";
            x += "</w:tblGrid>";
        }
        QStringList openRows, openCells;  // các lớp ô điều khiển đang mở: "số\x01đầu"
        auto wrap = [&x](QStringList &open, QString &props) {
            QStringList want;
            for (auto it = wrapRe.globalMatch(props); it.hasNext();) {
                const auto m = it.next();
                want << m.captured(1) + QChar(1) + m.captured(2);
            }
            props.remove(wrapRe);
            int same = 0;
            while (same < open.size() && same < want.size() && open[same] == want[same]) same++;
            while (open.size() > same) { open.removeLast(); x += "</w:sdtContent></w:sdt>"; }
            for (int i = same; i < want.size(); i++) { open << want[i]; x += "<w:sdt>" + want[i].section(QChar(1), 1) + "<w:sdtContent>"; }
        };
        QString none;
        for (int r = 0; r < b.rows; r++) {
            QString row = b.trPr.value(r);  // thuộc tính của w:tr \x01 w:trPr
            wrap(openRows, row);
            // người dùng gõ vào ô đệm đầu/cuối hàng: nó thành ô thật, bỏ khai báo "hàng bắt đầu muộn / kết thúc sớm"
            for (int c = 0; c < b.cols; c++) {
                const int i = r * b.cols + c;
                if (!b.hspan(i) || !b.tcExtra.value(i).contains("<tv:pad/>") || b.cells[i].text.isEmpty()) continue;
                static const QRegularExpression before("<w:(?:gridBefore|wBefore)\\b[^>]*/>"), after("<w:(?:gridAfter|wAfter)\\b[^>]*/>");
                row.remove(c == 0 ? before : after);
            }
            x += row.contains(QChar(1)) ? "<w:tr" + row.section(QChar(1), 0, 0) + ">" + row.section(QChar(1), 1) : "<w:tr>" + row;
            for (int c = 0; c < b.cols; c++) {
                const int i = r * b.cols + c, n = b.hspan(i);
                if (!n) continue;
                curNum = 0;
                double w = 0;
                for (int k = c; k < qMin(b.cols, c + n); k++) w += b.colFrac[k];
                QString extra = b.tcExtra.value(i), cnf;  // cnfStyle phải đứng trước tcW
                if (extra.contains("<tv:pad/>")) {
                    if (b.cells[i].text.isEmpty()) continue;  // ô đệm cho đủ lưới: tệp gốc không có
                    extra.remove("<tv:pad/>");
                }
                static const QRegularExpression cnfRe("<w:cnfStyle\\b[^>]*/>");
                if (const auto m = cnfRe.match(extra); m.hasMatch()) { cnf = m.captured(); extra.remove(cnfRe); }
                static const QRegularExpression widthRe("<w:tcW\\b[^>]*/>");
                QString width = "<w:tcW w:w=\"" + tw(w * total) + "\" w:type=\"dxa\"/>";
                if (const auto m = widthRe.match(extra); m.hasMatch()) {  // bề rộng gốc khi cột chưa đổi
                    if (b.colFrac == b.gridFrac) width = m.captured();
                    extra.remove(widthRe);
                } else if (!b.gridXml.isEmpty() && b.colFrac == b.gridFrac) width.clear();
                wrap(openCells, extra);
                x += "<w:tc><w:tcPr>" + cnf + width;
                if (n > 1) x += "<w:gridSpan w:val=\"" + QString::number(n) + "\"/>";
                if (b.vmerge(i) == 1) x += "<w:vMerge w:val=\"restart\"/>";
                if (b.vmerge(i) == 2) x += "<w:vMerge/>";
                x += extra + "</w:tcPr>" + cell(b.cells[i]) + "</w:tc>";
            }
            none.clear();
            wrap(openCells, none);
            x += "</w:tr>";
        }
        none.clear();
        wrap(openRows, none);
        return x + "</w:tbl>";
    }
    QString hf(const QString &tag, const QString &text, bool num) {
        QString x = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><w:" + tag + " " + NS + " xmlns:v=\"urn:schemas-microsoft-com:vml\" xmlns:o=\"urn:schemas-microsoft-com:office:office\">";
        x += "<w:p><w:pPr><w:jc w:val=\"center\"/></w:pPr>";
        if (tag == "hdr" && !d.page.watermark.isEmpty())  // hình mờ kiểu Word (VML)
            x += "<w:r><w:pict><v:shapetype id=\"_x0000_t136\" coordsize=\"21600,21600\" o:spt=\"136\" path=\"m@7,l@8,m@5,21600l@6,21600e\"><v:path textpathok=\"t\"/><v:textpath on=\"t\" fitshape=\"t\"/></v:shapetype>"
                 "<v:shape id=\"PowerPlusWaterMarkObject\" type=\"#_x0000_t136\" style=\"position:absolute;margin-left:0;margin-top:0;width:420pt;height:105pt;rotation:315;z-index:-251655168;mso-position-horizontal:center;mso-position-horizontal-relative:margin;mso-position-vertical:center;mso-position-vertical-relative:margin\" fillcolor=\"silver\" stroked=\"f\">"
                 "<v:fill opacity=\".5\"/><v:textpath style=\"font-family:&quot;Times New Roman&quot;;font-size:1pt\" string=\"" + esc(d.page.watermark) + "\"/></v:shape></w:pict></w:r>";
        const QString rp = "<w:rPr><w:sz w:val=\"22\"/></w:rPr>";
        if (!text.isEmpty()) x += "<w:r>" + rp + "<w:t xml:space=\"preserve\">" + esc(text) + (num ? "  " : "") + "</w:t></w:r>";
        if (num) x += "<w:fldSimple w:instr=\" PAGE \"><w:r>" + rp + "<w:t>1</w:t></w:r></w:fldSimple>";
        return x + "</w:p></w:" + tag + ">";
    }
};
}

bool saveDocx(const Doc &d, const QString &path, QString *err) {
    Writer w{d, {}, {}, {}};
    const bool kept = d.pkg != nullptr;  // tệp mở từ .docx: giữ các phần không đụng tới
    QHash<QString, QByteArray> old = kept ? *d.pkg : QHash<QString, QByteArray>();
    if (kept) {
        w.ridPrefix = "rIdTv"; w.mediaPrefix = "tvimage"; w.numBase = 1000; w.old = &old; w.pic = 5000;
        QXmlStreamReader sr(old.value("word/_rels/document.xml.rels"));
        sr.setNamespaceProcessing(false);
        while (!sr.atEnd())
            if (sr.readNext() == QXmlStreamReader::StartElement && sr.qualifiedName() == u"Relationship")
                w.oldRels[sr.attributes().value("Id").toString()] = sr.attributes().value("Target").toString();
        // tệp có thể do chính chương trình lưu trước đó: số mới phải đi tiếp, không đè lên liên kết, ảnh, danh sách đã có
        auto highest = [](const QByteArray &bytes, const QRegularExpression &re, int from) {
            for (auto m = re.globalMatch(QString::fromUtf8(bytes)); m.hasNext();) from = qMax(from, m.next().captured(1).toInt());
            return from;
        };
        static const QRegularExpression ourRel("\\bId=\"rIdTv(\\d{1,8})\""), drawn("<(?:wp:docPr|pic:cNvPr)\\b[^>]*?\\bid=\"(\\d{1,8})\""),
            listId("<w:num\\b[^>]*?\\bw:numId=\"(\\d{1,8})\""), rev("<w:(?:ins|del|moveFrom|moveTo)\\b[^>]*?\\bw:id=\"(\\d{6,8})\""),
            image("^word/media/tvimage(\\d{1,8})\\.");
        int lists = 0;
        for (auto it = old.cbegin(); it != old.cend(); ++it) {
            if (it.key().endsWith(".rels")) w.rid = qMax(w.rid, highest(it.value(), ourRel, 0) + 1);
            if (const auto m = image.match(it.key()); m.hasMatch()) w.pic = qMax(w.pic, m.captured(1).toInt());
            if (!it.key().startsWith("word/") || !it.key().endsWith(".xml") || it.key().contains("/glossary/")) continue;
            w.pic = qMax(w.pic, highest(it.value(), drawn, 0) % 1000000000);
            w.revId = qMax(w.revId, highest(it.value(), rev, 0) + 1);
            if (it.key().contains("numbering")) lists = highest(it.value(), listId, 0);
        }
        if (lists > w.numBase) w.numBase = (lists / 1000 + 1) * 1000;
    }
    auto relsOf = [&](const QByteArray &xmlBytes) {
        QMap<QString, QString> out;  // loại -> đích
        static const QRegularExpression re("<Relationship\\b[^>]*>"), ty("Type=\"([^\"]*)\""), tg("Target=\"([^\"]*)\"");
        auto it = re.globalMatch(QString::fromUtf8(xmlBytes));
        while (it.hasNext()) {
            const QString r = it.next().captured(0);
            out[ty.match(r).captured(1).section('/', -1)] = tg.match(r).captured(1);
        }
        return out;
    };
    const QMap<QString, QString> oldRels = relsOf(old.value("word/_rels/document.xml.rels"));
    auto partName = [&](const char *type, const QString &def) {
        const QString t = oldRels.value(type, def);
        return t.startsWith('/') ? t.mid(1) : "word/" + t;
    };
    auto count = [&](const Para &p) { for (int f : p.fmt) if (d.formats[f].comment) w.commentLeft[d.formats[f].comment]++; };
    for (const Block &b : d.blocks) {
        if (b.kind == Block::Text) count(b.para);
        for (const Para &p : b.cells) count(p);
    }
    w.checkFields();
    for (const Block &b : d.blocks) {
        static const QRegularExpression mark("<w:bookmarkStart\\b[^>]*w:name=\"([^\"]*)\"");
        for (auto it = mark.globalMatch(b.before + b.after); it.hasNext();) w.marks << it.next().captured(1);
        for (const Para *p : [&] { QVector<const Para *> v; if (b.kind == Block::Text) v << &b.para; for (const Para &c : b.cells) v << &c; return v; }())
            for (int f : p->fmt) {
                const QString &r = d.formats[f].raw;
                if (r.contains("bookmarkStart")) { static const QRegularExpression re("w:name=\"([^\"]*)\""); w.marks << re.match(r).captured(1); }
            }
    }
    QString body, floats;  // hình nổi được gắn vào đoạn chữ kế tiếp
    bool glue = false;     // đoạn kế tiếp nối vào đoạn vừa ghi
    qsizetype paraAt = -1; // vị trí đoạn vừa ghi
    QString openSdt, tail;
    auto wrap = [&](const QString &sdt) {  // mở, đóng ô điều khiển cấp khối
        body += tail;
        tail.clear();
        if (sdt == openSdt) return;
        if (!openSdt.isEmpty()) body += "</w:sdtContent></w:sdt>";
        openSdt = sdt;
        if (!sdt.isEmpty()) body += "<w:sdt>" + sdt.section(QChar(1), 1) + "<w:sdtContent>";
    };
    for (int i = 0; i < d.blocks.size(); i++) {
        const Block &b = d.blocks[i];
        if (kept && b.group && !b.raw.isEmpty() && b.raw != "-" && floats.isEmpty() && i + b.groupSize <= d.blocks.size()) {
            bool same = true;
            for (int k = i; k < i + b.groupSize && same; k++) {
                const Block &x = d.blocks[k];
                same = x.group == b.group && x.sig == blockSig(d, x) && !w.touchesDropped(x);
            }
            if (same) { wrap({}); body += b.raw; i += b.groupSize - 1; w.curNum = 0; continue; }
        }
        wrap(b.sdt);
        body += b.before;
        tail = b.after;
        if (b.floating()) { floats += w.drawing(b.pic); continue; }
        if (b.join == Block::AUTO_TAIL && i + 1 == d.blocks.size() && b.para.len() == 0 && floats.isEmpty() &&
            body.endsWith("</w:p>")) continue;
        if (b.kind == Block::Text) {
            if (glue && body.endsWith("</w:p>")) {  // phần sau của đoạn bị ngắt trang cắt đôi
                const QString next = w.para(b.para, floats);
                body.chop(6);
                body += paraContent(next);
                if (!b.para.pf.sect.isEmpty() && paraAt >= 0) {  // ngắt section nằm ở nửa sau: chuyển lên đoạn đã ghép
                    const qsizetype open = body.indexOf('>', paraAt) + 1;
                    if (QStringView(body).mid(open).startsWith(u"<w:pPr>")) {
                        const qsizetype close = body.indexOf("</w:pPr>", open), change = body.indexOf("<w:pPrChange", open);
                        body.insert(change >= 0 && change < close ? change : close, tidySect(b.para.pf.sect));
                    } else body.insert(open, "<w:pPr>" + tidySect(b.para.pf.sect) + "</w:pPr>");
                }
            } else { paraAt = body.size(); body += w.para(b.para, floats); }
            glue = false;
            floats.clear();
            continue;
        }
        glue = false;
        if (b.kind == Block::Break && !b.pbb) {
            const QString run = QString("<w:r><w:br w:type=\"%1\"/></w:r>").arg(b.column ? "column" : "page");
            auto same = [&](int k) {  // hai nửa còn cùng định dạng đoạn thì mới ghép lại
                if (k < 0 || k >= d.blocks.size() || d.blocks[k].kind != Block::Text) return false;
                const ParaFmt &x = d.blocks[k].para.pf;
                return x.orig == b.para.pf.orig && x.style == b.para.pf.style && x.align == b.para.pf.align;
            };
            const bool prev = (b.join & 1) && floats.isEmpty() && body.endsWith("</w:p>") && same(i - 1);
            const bool next = (b.join & 2) && same(i + 1);
            if (prev) {
                body.insert(body.size() - 6, run);
                glue = next;
                continue;
            }
            if (next) {  // ngắt ở đầu đoạn: đi cùng đoạn sau
                floats += run;
                continue;
            }
        }
        if (b.kind == Block::Break && b.pbb && i + 1 < d.blocks.size() && d.blocks[i + 1].kind == Block::Text) { w.pageBefore = !b.pbbStyle; continue; }
        w.curNum = 0;
        if (!floats.isEmpty()) { body += "<w:p>" + floats + "</w:p>"; floats.clear(); }
        if (b.kind == Block::Break && !b.para.pf.orig.isEmpty()) {  // đoạn chỉ có ngắt trang: giữ định dạng của nó
            Para holder;
            holder.pf = b.para.pf;
            holder.endFmt = b.para.endFmt;
            body += w.para(holder, QString("<w:r><w:br w:type=\"%1\"/></w:r>").arg(b.column ? "column" : "page"));
            continue;
        }
        if (b.kind == Block::Image && !b.para.pf.orig.isEmpty()) {  // giữ định dạng của đoạn chứa hình
            Para holder;
            holder.pf = b.para.pf;
            holder.pf.align = b.pic.align;
            holder.endFmt = b.para.endFmt;
            body += w.para(holder, w.drawing(b.pic));
        } else if (b.kind == Block::Image) {
            static const char *al[] = {"left", "center", "right", "both"};
            body += QString("<w:p><w:pPr><w:jc w:val=\"%1\"/></w:pPr>").arg(al[b.pic.align]) + w.drawing(b.pic) + "</w:p>";
        } else if (b.kind == Block::Table) body += w.table(b);
        else body += QString("<w:p><w:r><w:br w:type=\"%1\"/></w:r></w:p>").arg(b.column ? "column" : "page");
    }
    wrap({});
    if (!floats.isEmpty()) body += "<w:p>" + floats + "</w:p>";
    const QString xml = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>";
    const QString ct = "application/vnd.openxmlformats-officedocument.wordprocessingml.";
    QList<QPair<QString, QByteArray>> files;
    QString sect, over;
    auto addHF = [&](const QString &tag, const QString &name, const QString &text, bool num) {
        const QString file = kept ? "tv_" + name : name;
        files.append({"word/" + file, w.hf(tag == "header" ? "hdr" : "ftr", text, num).toUtf8()});
        sect += "<w:" + tag + "Reference w:type=\"default\" r:id=\"" + w.rel(tag, file) + "\"/>";
        if (!old.value("[Content_Types].xml").contains(("PartName=\"/word/" + file + "\"").toUtf8()))
            over += "<Override PartName=\"/word/" + file + "\" ContentType=\"" + ct + tag + "+xml\"/>";
    };
    // phân đoạn cuối chưa đổi thì dùng lại nguyên bản, khỏi tạo thêm phần đầu/cuối trang mà không ai trỏ tới
    const bool keepSect = !d.sectRaw.isEmpty() && d.sectSig == sectSig(d);
    if (!keepSect && (!d.header.isEmpty() || d.pageNum == 1 || !d.page.watermark.isEmpty())) addHF("header", "header1.xml", d.header, d.pageNum == 1);
    if (!keepSect && (!d.footer.isEmpty() || d.pageNum == 2)) addHF("footer", "footer1.xml", d.footer, d.pageNum == 2);
    const PageSetup &p = d.page;
    sect += "<w:pgSz w:w=\"" + tw(p.w) + "\" w:h=\"" + tw(p.h) + "\"/><w:pgMar w:top=\"" + tw(p.top) + "\" w:right=\"" +
            tw(p.right) + "\" w:bottom=\"" + tw(p.bottom) + "\" w:left=\"" + tw(p.left) +
            "\" w:header=\"708\" w:footer=\"708\" w:gutter=\"0\"/>";
    if (p.border) {
        sect += "<w:pgBorders w:offsetFrom=\"page\">";
        for (const char *s : {"top", "left", "bottom", "right"})
            sect += QString("<w:%1 w:val=\"single\" w:sz=\"6\" w:space=\"24\" w:color=\"000000\"/>").arg(s);
        sect += "</w:pgBorders>";
    }
    if (p.lineNumbers) sect += "<w:lnNumType w:countBy=\"" + QString::number(p.lineNumberBy) + (p.lineNumberStart ? "\" w:start=\"" + QString::number(p.lineNumberStart) : QString()) +
                               "\" w:restart=\"" + (p.lineNumbersRun ? "continuous" : "newPage") + "\"/>";
    if (p.columns > 1) sect += "<w:cols w:num=\"" + QString::number(p.columns) + "\" w:space=\"" + QString::number(qRound(p.columnSpace * 20)) + "\"/>";
    if (d.diffFirst) sect += "<w:titlePg/>";
    // phân đoạn cuối: chưa đổi gì thì giữ nguyên, có đổi thì ghép thêm phần gốc còn thiếu
    if (keepSect) sect = d.sectRaw;
    else if (!d.sectRaw.isEmpty()) {
        QString rest;
        for (const auto &f : fragments(d.sectRaw)) {
            const QString n = f.first.section(':', -1);
            if (n == "footnotePr" || n == "endnotePr" || n == "type" || n == "pgNumType" || n == "docGrid" || n == "vAlign" || n == "paperSrc")
                rest += f.second;
        }
        sect += rest;
    }
    if (!d.finalType.isEmpty()) {
        static const QRegularExpression re("<w:type\\b[^>]*/>");
        sect.remove(re);
        sect += "<w:type w:val=\"" + d.finalType + "\"/>";
    }
    if (!d.finalPgNum.isNull()) {
        static const QRegularExpression re("<w:pgNumType[^>]*/>");
        sect.remove(re);
        sect += d.finalPgNum;
    }
    sect = ordered(sect, SECT_ORDER);
    // đổi đầu/cuối trang: các phân đoạn trước đang dùng chung bản cũ thì chuyển sang bản mới
    if (!d.sectRaw.isEmpty() && d.sectSig != sectSig(d)) {
        static const QRegularExpression ref("<w:(header|footer)Reference\\b[^>]*/>"), rid("r:id=\"([^\"]*)\""),
            kind("w:type=\"default\"");
        for (const char *tag : {"header", "footer"}) {
            QString before, after;
            auto find = [&](const QString &xml, QString &out) {
                auto it = ref.globalMatch(xml);
                while (it.hasNext()) {
                    const auto m = it.next();
                    if (m.captured(1) == tag && kind.match(m.captured(0)).hasMatch()) out = m.captured(0);
                }
            };
            find(d.sectRaw, before);
            find(sect, after);
            if (!before.isEmpty()) {
                const QString id = rid.match(before).captured(1);
                const QRegularExpression same("<w:" + QString(tag) + "Reference\\b[^>]*r:id=\"" + QRegularExpression::escape(id) + "\"[^>]*/>");
                body.replace(same, after);
            }
            const int first = body.indexOf("<w:sectPr>");
            if (first >= 0 && !after.isEmpty()) {  // phân đoạn đầu chưa có thì phải khai báo, nếu không Word để trống
                const int close = body.indexOf("</w:sectPr>", first);
                if (!body.mid(first, close - first).contains(QString("<w:") + tag + "Reference")) body.insert(first + 10, after);
            }
        }
    }
    // đoạn ngắt phân đoạn do chương trình chèn dùng chung thiết lập trang hiện tại
    {
        int at = 0;
        while ((at = body.indexOf("<w:sectPr tv=\"", at)) >= 0) {
            const int close = body.indexOf("</w:sectPr>", at), head = body.indexOf('>', at);
            if (close < 0) break;
            QString own = body.mid(head + 1, close - head - 1), base = sect;
            static const QRegularExpression re("<w:pgNumType[^>]*/>");
            base.remove(re);
            static const QRegularExpression type("<w:type\\b[^>]*/>");
            base.remove(type);
            const QString full = "<w:sectPr>" + ordered(own + base, SECT_ORDER);
            body.replace(at, close - at, full);
            at += full.size();
        }
    }

    const QString stylesName = partName("styles", "styles.xml");
    const QString oldStyles = QString::fromUtf8(old.value(stylesName));
    QString styles = xml + "<w:styles " + NS + "><w:docDefaults><w:rPrDefault>" + rPr(d.formats[0]) +
                     "</w:rPrDefault></w:docDefaults>";
    QString added;  // kiểu còn thiếu trong tệp gốc
    auto have = [&](const QString &id) { return oldStyles.contains("w:styleId=\"" + id + "\""); };
    static const char *names[] = {"Normal", "No Spacing", "heading 1", "heading 2", "heading 3", "Title", "heading 4", "Subtitle", "Quote"};
    for (int s = 0; s < StyleCount; s++) {
        ParaFmt pf; CharFmt cf; applyStyle(s, pf, cf, d.theme);
        const int from = styles.size();
        styles += QString("<w:style w:type=\"paragraph\" w:styleId=\"%1\"%2><w:name w:val=\"%3\"/>")
                      .arg(styleId(s), s == 0 && !kept ? " w:default=\"1\"" : "", names[s]);
        const int level = s >= H1 && s <= H3 ? s - H1 : s == H4 ? 3 : -1;
        styles += "<w:pPr>" + QString(level >= 0 ? "<w:keepNext/>" : "") + "<w:spacing w:before=\"" + tw(pf.before) + "\" w:after=\"" +
                  tw(pf.after) + "\" w:line=\"" + QString::number(qRound(pf.spacing * 240)) + "\" w:lineRule=\"auto\"/>" +
                  (level >= 0 ? "<w:outlineLvl w:val=\"" + QString::number(level) + "\"/>" : QString()) + "</w:pPr>";
        styles += rPr(cf) + "</w:style>";
        if (!have(styleId(s))) added += styles.mid(from);
    }
    {
        auto extra = [&](const QString &id, const QString &type, const QString &name, const QString &inner) {
            const QString st = "<w:style w:type=\"" + type + "\" w:styleId=\"" + id + "\"><w:name w:val=\"" + name + "\"/>" + inner + "</w:style>";
            styles += st;
            if (!have(id)) added += st;
        };
        for (int l = 1; l <= 3; l++)
            extra("TOC" + QString::number(l), "paragraph", "toc " + QString::number(l),
                  "<w:basedOn w:val=\"Normal\"/><w:pPr><w:spacing w:after=\"60\"/><w:ind w:left=\"" + QString::number((l - 1) * 220) + "\"/></w:pPr>");
        extra("Caption", "paragraph", "caption", "<w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/>");
        extra("FootnoteText", "paragraph", "footnote text",
              "<w:basedOn w:val=\"Normal\"/><w:pPr><w:spacing w:after=\"0\" w:line=\"240\" w:lineRule=\"auto\"/></w:pPr><w:rPr><w:sz w:val=\"20\"/><w:szCs w:val=\"20\"/></w:rPr>");
        extra("FootnoteReference", "character", "footnote reference", "<w:rPr><w:vertAlign w:val=\"superscript\"/></w:rPr>");
        extra("EndnoteText", "paragraph", "endnote text",
              "<w:basedOn w:val=\"Normal\"/><w:pPr><w:spacing w:after=\"0\" w:line=\"240\" w:lineRule=\"auto\"/></w:pPr><w:rPr><w:sz w:val=\"20\"/><w:szCs w:val=\"20\"/></w:rPr>");
        extra("EndnoteReference", "character", "endnote reference", "<w:rPr><w:vertAlign w:val=\"superscript\"/></w:rPr>");
    }
    styles += "</w:styles>";
    if (kept && !oldStyles.isEmpty()) {
        styles = openRoot(oldStyles, "w:styles");
        styles.replace("</w:styles>", added + "</w:styles>");
    }

    const QString numberingName = partName("numbering", "numbering.xml");
    const int absBase = kept ? 900 : 0;
    QString numbering = xml + "<w:numbering " + NS + ">";
    for (int a = 0; a < 2; a++) {
        numbering += QString("<w:abstractNum w:abstractNumId=\"%1\">").arg(absBase + a);
        for (int l = 0; l < 9; l++) {
            QString fmt = a == 0 ? "bullet" : (l % 3 == 0 ? "decimal" : l % 3 == 1 ? "lowerLetter" : "lowerRoman");
            QString txt = a == 0 ? QString(QChar(l % 2 ? 0x25E6 : 0x2022)) : "%" + QString::number(l + 1) + ".";
            numbering += "<w:lvl w:ilvl=\"" + QString::number(l) + "\"><w:start w:val=\"1\"/><w:numFmt w:val=\"" + fmt +
                         "\"/><w:lvlText w:val=\"" + txt + "\"/><w:pPr><w:ind w:left=\"" + QString::number(720 * (l + 1)) +
                         "\" w:hanging=\"360\"/></w:pPr></w:lvl>";
        }
        numbering += "</w:abstractNum>";
    }
    numbering += QString("<w:abstractNum w:abstractNumId=\"%1\">").arg(absBase + 2);
    for (int l = 0; l < 9; l++) {
        QString txt;
        for (int i = 0; i <= l; i++) txt += "%" + QString::number(i + 1) + ".";
        numbering += "<w:lvl w:ilvl=\"" + QString::number(l) + "\"><w:start w:val=\"1\"/><w:numFmt w:val=\"decimal\"/><w:lvlText w:val=\"" + txt +
                     "\"/><w:pPr><w:ind w:left=\"" + QString::number(720 * (l + 1)) + "\" w:hanging=\"720\"/></w:pPr></w:lvl>";
    }
    numbering += "</w:abstractNum>";
    const int absEnd = numbering.size();
    auto num = [&](const QString &id, int abs, const QString &extra) {
        numbering += "<w:num w:numId=\"" + id + "\"><w:abstractNumId w:val=\"" + QString::number(absBase + abs) + "\"/>" + extra + "</w:num>";
    };
    num(QString::number(w.numBase + 1), 0, {});
    if (w.multi) num(QString::number(w.numBase + 999), 2, {});
    for (const QString &n : w.nums) num(n, 1, "<w:lvlOverride w:ilvl=\"0\"><w:startOverride w:val=\"1\"/></w:lvlOverride>");
    QString oldNum = openRoot(QString::fromUtf8(old.value(numberingName)), "w:numbering");
    if (kept && !oldNum.isEmpty()) {
        const bool used = w.multi || !w.nums.isEmpty() || body.contains("w:numId w:val=\"" + QString::number(w.numBase + 1) + "\"");
        auto tail = [&] {  // w:num mới phải đứng trước w:numIdMacAtCleanup
            const int clean = oldNum.indexOf("<w:numIdMacAtCleanup");
            return clean >= 0 ? clean : oldNum.lastIndexOf("</w:numbering>");
        };
        if (used && !oldNum.contains("w:abstractNumId=\"900\"")) {
            const int head = numbering.indexOf("<w:abstractNum");
            const QString abs = numbering.mid(head, absEnd - head), nums = numbering.mid(absEnd);
            int at = oldNum.indexOf("<w:num ");
            if (at < 0) at = tail();
            oldNum.insert(at, abs);
            oldNum.insert(tail(), nums);
        } else if (used) oldNum.insert(tail(), numbering.mid(absEnd));
        numbering = oldNum;
    } else numbering += "</w:numbering>";
    // cước chú
    QList<int> used;
    for (const Block &b : d.blocks) {
        auto scan = [&](const Para &p) { for (int f : p.fmt) { const int id = Doc::noteId(d.formats[f].raw); if (id >= 0 && !used.contains(id)) used << id; } };
        if (b.kind == Block::Text) scan(b.para);
        for (const Para &p : b.cells) scan(p);
    }
    // một phần cho cước chú, một phần cho chú thích cuối văn bản
    struct Notes { QString kind, style, name, xml; };
    Notes noteParts[2] = {{"footnote", "Footnote", {}, {}}, {"endnote", "Endnote", {}, {}}};
    for (int which = 0; which < 2; which++) {
        Notes &part = noteParts[which];
        const int base = which ? Doc::END_NOTE : 0;
        QList<int> mine;
        for (int id : std::as_const(used)) if (id >= base && id < base + Doc::END_NOTE) mine << id;
        part.name = partName(which ? "endnotes" : "footnotes", which ? "endnotes.xml" : "footnotes.xml");
        if (mine.isEmpty() && !(kept && old.contains(part.name))) continue;
        const QString tag = "w:" + part.kind, root = tag + "s", oldNotes = openRoot(QString::fromUtf8(old.value(part.name)), root);
        QString inner;
        if (!oldNotes.isEmpty()) {
            const QRegularExpression re("<" + tag + "\\b[^>]*w:type=\"[^\"]*\"[^>]*>.*?</" + tag + ">", QRegularExpression::DotMatchesEverythingOption);
            auto it = re.globalMatch(oldNotes);
            while (it.hasNext()) inner += it.next().captured(0);
        } else
            inner = "<" + tag + " w:type=\"separator\" w:id=\"-1\"><w:p><w:r><w:separator/></w:r></w:p></" + tag + ">"
                    "<" + tag + " w:type=\"continuationSeparator\" w:id=\"0\"><w:p><w:r><w:continuationSeparator/></w:r></w:p></" + tag + ">";
        for (int id : std::as_const(mine)) {
            if (d.noteRaw.contains(id)) { inner += d.noteRaw[id]; continue; }
            inner += "<" + tag + " w:id=\"" + QString::number(id - base) + "\">";
            bool first = true;
            for (const QString &line : d.notes.value(id).split('\n')) {
                inner += "<w:p><w:pPr><w:pStyle w:val=\"" + part.style + "Text\"/></w:pPr>";
                if (first) inner += "<w:r><w:rPr><w:rStyle w:val=\"" + part.style + "Reference\"/><w:vertAlign w:val=\"superscript\"/></w:rPr><w:" + part.kind + "Ref/></w:r><w:r><w:t xml:space=\"preserve\"> </w:t></w:r>";
                inner += "<w:r><w:t xml:space=\"preserve\">" + esc(line) + "</w:t></w:r></w:p>";
                first = false;
            }
            inner += "</" + tag + ">";
        }
        if (oldNotes.isEmpty()) part.xml = xml + "<" + root + " " + NS + ">" + inner + "</" + root + ">";
        else {
            const int head = oldNotes.indexOf('>', oldNotes.indexOf("<" + root));
            part.xml = oldNotes.left(head + 1) + inner + "</" + root + ">";
        }
    }
    auto relOnce = [&](const char *type, const QString &file) { if (!oldRels.contains(type)) w.rel(type, file); };
    relOnce("styles", "styles.xml");
    relOnce("numbering", "numbering.xml");
    relOnce("settings", "settings.xml");
    const QString settingsName = partName("settings", "settings.xml");
    // 15 = chế độ của Word 2013, 2016 trở lên; thiếu dòng này Word mở ở "Compatibility Mode"
    const QString compat = "<w:compat><w:compatSetting w:name=\"compatibilityMode\" w:uri=\"http://schemas.microsoft.com/office/word\" w:val=\"15\"/></w:compat>";
    QString review;
    if (d.tracking) review += "<w:trackRevisions/>";
    if (!d.protection.isEmpty()) review += "<w:documentProtection w:edit=\"" + esc(d.protection) + "\" w:enforcement=\"1\"/>";
    if (!kept || old.value(settingsName).isEmpty())
        files.append({settingsName, (xml + "<w:settings " + NS + ">" + (p.color ? "<w:displayBackgroundShape/>" : "") + review + compat + "</w:settings>").toUtf8()});
    else {  // tệp do bản cũ của TrangDocx tạo; tệp của chương trình khác giữ nguyên chế độ của nó
        static const QRegularExpression bare("<w:settings [^>]*>(<w:displayBackgroundShape/>)?</w:settings>");
        QString t = openRoot(QString::fromUtf8(old.value(settingsName)), "w:settings");
        if (bare.match(t).hasMatch()) t.replace("</w:settings>", compat + "</w:settings>");
        // bật/tắt theo dõi thay đổi và hạn chế chỉnh sửa: chỉ sửa khi trạng thái khác tệp gốc
        static const QRegularExpression track("<w:trackRevisions\\b[^>]*/>"), protect("<w:documentProtection\\b[^>]*/>");
        const bool wasTracking = track.match(t).hasMatch() && !track.match(t).captured(0).contains(QRegularExpression("w:val=\"(0|false)\""));
        const QString was = protect.match(t).captured(0);
        static const QRegularExpression edit("w:edit=\"(\\w+)\"");
        const QString wasEdit = was.contains("w:enforcement=\"0\"") ? QString() : edit.match(was).captured(1);
        if (wasTracking != d.tracking || wasEdit != d.protection) {
            t.remove(track);
            t.remove(protect);
            static const QRegularExpression open("<w:settings\\b[^>]*?(/?)>");
            const auto m = open.match(t);
            static const QRegularExpression before("<w:(?:defaultTabStop|characterSpacingControl|compat|rsids|footnotePr|themeFontLang)\\b");
            const auto at = before.match(t);
            if (m.hasMatch()) t.insert(at.hasMatch() ? at.capturedStart() : t.lastIndexOf("</w:settings>"), review);
        }
        old[settingsName] = t.toUtf8();
    }
    QList<QPair<QString, QString>> overrides{{"word/document.xml", ct + "document.main+xml"}, {stylesName, ct + "styles+xml"},
        {numberingName, ct + "numbering+xml"}, {settingsName, ct + "settings+xml"},
        {"docProps/app.xml", "application/vnd.openxmlformats-officedocument.extended-properties+xml"}};
    if (!d.comments.isEmpty()) {
        const QString name = partName("comments", "comments.xml");
        const QString oldC = openRoot(QString::fromUtf8(old.value(name)), "w:comments");
        QString inner;
        for (int i = 0; i < d.comments.size(); i++) {
            const Comment &cm = d.comments[i];
            if (!cm.raw.isEmpty()) { inner += cm.raw; continue; }
            inner += "<w:comment w:id=\"" + w.commentId(i + 1) + "\" w:author=\"" + esc(cm.author) + "\">";
            for (const QString &line : cm.text.split('\n'))
                inner += "<w:p><w:r><w:t xml:space=\"preserve\">" + esc(line) + "</w:t></w:r></w:p>";
            inner += "</w:comment>";
        }
        QString c = xml + "<w:comments " + NS + ">" + inner + "</w:comments>";
        if (!oldC.isEmpty()) {
            const int head = oldC.indexOf('>', oldC.indexOf("<w:comments"));
            c = oldC.left(head + 1) + inner + "</w:comments>";
        }
        files.append({name, c.toUtf8()});
        relOnce("comments", "comments.xml");
        overrides << qMakePair(name, ct + "comments+xml");
    } else if (kept) old.remove(partName("comments", "comments.xml"));
    if (kept) {
        QString live;
        for (const auto &x : files) if (x.first == partName("comments", "comments.xml")) live = QString::fromUtf8(x.second);
        pruneCommentParts(old, live, partName);
    }
    for (const Notes &part : noteParts) {
        if (part.xml.isEmpty()) continue;
        files.append({part.name, part.xml.toUtf8()});
        relOnce(part.kind == "footnote" ? "footnotes" : "endnotes", part.kind + "s.xml");
        overrides << qMakePair(part.name, ct + part.kind + "s+xml");
    }
    bool hasCharts = false;
    {  // biểu đồ sửa hoặc mới chèn
        int n = 0;
        QSet<QString> replaced;
        QStringList keys = d.charts.keys();
        keys.sort();
        for (const QString &key : std::as_const(keys)) {
            if (!body.contains("r:id=\"" + key + "\"")) continue;
            const Doc::ChartPart &part = d.charts[key];
            QString name;
            do name = QString("tvchart%1").arg(++n);
            while (old.contains("word/charts/" + name + ".xml") || old.contains("word/embeddings/" + name + ".xlsx"));
            QString own;  // liên kết của biểu đồ gốc (kiểu, bảng màu...), trừ bảng tính cũ
            const QString from = w.oldRels.value(part.source);
            if (!from.isEmpty()) {
                const QString path = from.startsWith('/') ? from.mid(1) : "word/" + from;
                const QString rels = QString::fromUtf8(old.value(path.section('/', 0, -2) + "/_rels/" + path.section('/', -1) + ".rels"));
                static const QRegularExpression one("<Relationship\\b[^>]*>");
                for (auto it = one.globalMatch(rels); it.hasNext();) {
                    const QString r = it.next().captured(0);
                    if (!r.contains("/package\"") && !r.contains("/oleObject\"") && !r.contains("\"rIdTvData\"")) own += r;
                }
                replaced << part.source;
            }
            own += "<Relationship Id=\"rIdTvData\" Type=\"" + REL + "package\" Target=\"../embeddings/" + name + ".xlsx\"/>";
            files.append({"word/charts/" + name + ".xml", part.xml});
            files.append({"word/charts/_rels/" + name + ".xml.rels", (xml + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">" + own + "</Relationships>").toUtf8()});
            files.append({"word/embeddings/" + name + ".xlsx", part.workbook});
            overrides << qMakePair("word/charts/" + name + ".xml", QString("application/vnd.openxmlformats-officedocument.drawingml.chart+xml"));
            w.rels += "<Relationship Id=\"" + key + "\" Type=\"" + REL + "chart\" Target=\"charts/" + name + ".xml\"/>";
            hasCharts = true;
        }
        // biểu đồ cũ đã được thay: bỏ cả số liệu cũ, không để nó nằm lại trong tệp
        for (const QString &id : std::as_const(replaced)) {
            if (body.contains("\"" + id + "\"")) continue;
            const QString from = w.oldRels.value(id), path = from.startsWith('/') ? from.mid(1) : "word/" + from;
            const QString relsName = path.section('/', 0, -2) + "/_rels/" + path.section('/', -1) + ".rels";
            static const QRegularExpression book("Target=\"\\.\\./embeddings/([^\"/]+)\"");
            const auto m = book.match(QString::fromUtf8(old.value(relsName)));
            if (m.hasMatch()) old.remove("word/embeddings/" + m.captured(1));
            old.remove(path);
            old.remove(relsName);
            QString docRels = QString::fromUtf8(old.value("word/_rels/document.xml.rels"));
            docRels.remove(QRegularExpression("<Relationship\\b[^>]*\\bId=\"" + QRegularExpression::escape(id) + "\"[^>]*/>"));
            old["word/_rels/document.xml.rels"] = docRels.toUtf8();
            QString types = QString::fromUtf8(old.value("[Content_Types].xml"));
            types.remove(QRegularExpression("<Override\\b[^>]*PartName=\"/" + QRegularExpression::escape(path) + "\"[^>]*/>"));
            old["[Content_Types].xml"] = types.toUtf8();
        }
    }
    {  // SmartArt đã sửa
        int n = 0;
        QSet<QString> replaced;
        QStringList keys = d.diagrams.keys();
        keys.sort();
        static const QRegularExpression one("<Relationship\\b[^>]*>"), target("\\bTarget=\"([^\"]*)\""),
            model("dataModelExt\\b[^>]*relId=\"([^\"]+)\"");
        const QString docRelsWas = QString::fromUtf8(old.value("word/_rels/document.xml.rels"));
        auto pathOf = [&](const QString &id) {
            const QString t = w.oldRels.value(id);
            return t.isEmpty() ? QString() : t.startsWith('/') ? t.mid(1) : "word/" + t;
        };
        auto relsName = [](const QString &path) { return path.section('/', 0, -2) + "/_rels/" + path.section('/', -1) + ".rels"; };
        for (const QString &key : std::as_const(keys)) {
            if (!body.contains("r:dm=\"" + key + "\"")) continue;
            const Doc::DiagramPart &part = d.diagrams[key];
            QString no;
            do no = QString::number(++n);
            while (old.contains("word/diagrams/tvdata" + no + ".xml") || old.contains("word/diagrams/tvdrawing" + no + ".xml"));
            const QString data = "word/diagrams/tvdata" + no + ".xml", drawing = "word/diagrams/tvdrawing" + no + ".xml";
            // ảnh dùng trong SmartArt đi theo qua tệp liên kết của phần gốc
            const QString source = pathOf(part.source);
            if (!source.isEmpty()) {
                if (old.contains(relsName(source))) files.append({relsName(data), old.value(relsName(source))});
                const auto m = model.match(QString::fromUtf8(old.value(source)));
                QString was = m.hasMatch() ? pathOf(m.captured(1)) : QString();
                if (was.isEmpty()) was = QString(source).replace("data", "drawing");
                if (old.contains(relsName(was))) files.append({relsName(drawing), old.value(relsName(was))});
                replaced << part.source;
            }
            files.append({data, part.data});
            overrides << qMakePair(data, QString("application/vnd.openxmlformats-officedocument.drawingml.diagramData+xml"));
            w.rels += "<Relationship Id=\"" + key + "\" Type=\"" + REL + "diagramData\" Target=\"diagrams/tvdata" + no + ".xml\"/>";
            if (!part.drawing.isEmpty()) {
                files.append({drawing, part.drawing});
                overrides << qMakePair(drawing, QString("application/vnd.ms-office.drawingml.diagramDrawing+xml"));
                w.rels += "<Relationship Id=\"" + part.drawKey + "\" Type=\"http://schemas.microsoft.com/office/2007/relationships/diagramDrawing\" Target=\"diagrams/tvdrawing" + no + ".xml\"/>";
            }
            hasCharts = true;
        }
        // bỏ dữ liệu và bản vẽ cũ đã được thay
        for (const QString &id : std::as_const(replaced)) {
            if (body.contains("\"" + id + "\"")) continue;
            const QString path = pathOf(id);
            const auto m = model.match(QString::fromUtf8(old.value(path)));
            QString was = m.hasMatch() ? pathOf(m.captured(1)) : QString();
            if (was.isEmpty()) was = QString(path).replace("data", "drawing");
            QString docRels = QString::fromUtf8(old.value("word/_rels/document.xml.rels"));
            QString types = QString::fromUtf8(old.value("[Content_Types].xml"));
            for (const QString &gone : {path, was}) {
                old.remove(gone);
                old.remove(relsName(gone));
                const QString file = QRegularExpression::escape(gone.mid(5));
                docRels.remove(QRegularExpression("<Relationship\\b[^>]*\\bTarget=\"(?:/word/)?" + file + "\"[^>]*/>"));
                types.remove(QRegularExpression("<Override\\b[^>]*PartName=\"/" + QRegularExpression::escape(gone) + "\"[^>]*/>"));
            }
            old["word/_rels/document.xml.rels"] = docRels.toUtf8();
            old["[Content_Types].xml"] = types.toUtf8();
        }
    }
    QSet<QString> mediaKinds;
    {  // ảnh đặt giữa dòng hoặc trong ô bảng
        int n = 0;
        QStringList keys = d.media.keys();
        keys.sort();
        for (const QString &key : std::as_const(keys)) {
            if (!body.contains("r:embed=\"" + key + "\"")) continue;
            const Doc::MediaPart &part = d.media[key];
            const QString ext = part.ext == "jpeg" ? QStringLiteral("jpeg") : QStringLiteral("png");
            QString name;
            do name = QString("tvpic%1.%2").arg(++n).arg(ext);
            while (old.contains("word/media/" + name));
            files.append({"word/media/" + name, part.bytes});
            w.rels += "<Relationship Id=\"" + key + "\" Type=\"" + REL + "image\" Target=\"media/" + name + "\"/>";
            mediaKinds << ext;
        }
    }
    for (auto it = d.links.cbegin(); it != d.links.cend(); ++it)
        if (body.contains("r:id=\"" + it.key() + "\""))
            w.rels += "<Relationship Id=\"" + it.key() + "\" Type=\"" + REL + "hyperlink\" Target=\"" + esc(it.value()) + "\" TargetMode=\"External\"/>";
    QString types = QString::fromUtf8(old.value("[Content_Types].xml"));
    if (types.isEmpty())
        types = xml + "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"></Types>";
    QString extra;
    const QPair<const char *, const char *> defs[] = {{"rels", "application/vnd.openxmlformats-package.relationships+xml"},
        {"xml", "application/xml"}, {"png", "image/png"}, {"jpeg", "image/jpeg"}};
    if (hasCharts && !types.contains("Extension=\"xlsx\"", Qt::CaseInsensitive))
        extra += "<Default Extension=\"xlsx\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet\"/>";
    for (const auto &def : defs)
        if (!types.contains(QString("Extension=\"%1\"").arg(def.first), Qt::CaseInsensitive))
            extra += QString("<Default Extension=\"%1\" ContentType=\"%2\"/>").arg(def.first, def.second);
    for (const auto &o : overrides)
        if (!types.contains("PartName=\"/" + o.first + "\""))
            extra += "<Override PartName=\"/" + o.first + "\" ContentType=\"" + o.second + "\"/>";
    extra += over;
    types.replace("</Types>", extra + "</Types>");
    const QString relsHead = xml + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">";
    files.prepend({"[Content_Types].xml", types.toUtf8()});
    if (old.value("_rels/.rels").isEmpty())
        files.append({"_rels/.rels", (relsHead + "<Relationship Id=\"rId1\" Type=\"" + REL + "officeDocument\" Target=\"word/document.xml\"/>"
                      "<Relationship Id=\"rId2\" Type=\"" + REL + "extended-properties\" Target=\"docProps/app.xml\"/></Relationships>").toUtf8()});
    QString app = QString::fromUtf8(old.value("docProps/app.xml"));
    if (app.contains("</Properties>")) {
        // Giữ tên chương trình gốc (LibreOffice và vài phần mềm dựa vào đó để hiển thị đúng như cũ);
        // dấu riêng của TrangDocx là một chú thích XML, phần mềm khác lưu lại thì tự mất.
        app.remove("<!--TrangDocx-->");
        static const QRegularExpression named("<Application>[^<]+</Application>");
        if (!app.contains(named)) {
            app.remove("<Application/>");
            app.replace("</Properties>", "<Application>TrangDocx</Application></Properties>");
        }
        app.replace("</Properties>", "<!--TrangDocx--></Properties>");
    } else app = xml + "<Properties xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/extended-properties\"><Application>TrangDocx</Application></Properties>";
    files.append({"docProps/app.xml", app.toUtf8()});
    // khai báo namespace: của tệp gốc cộng của mình
    QString attrs = d.rootAttrs;
    {
        static const QRegularExpression re("([\\w:]+)=\"([^\"]*)\"");
        auto it = re.globalMatch(QString::fromUtf8(NS));
        while (it.hasNext()) {
            const auto m = it.next();
            if (!QRegularExpression("(^|\\s)" + m.captured(1) + "\\s*=").match(attrs).hasMatch()) attrs += " " + m.captured(0);
        }
    }
    // đầu/cuối trang, cước chú chép lại có dấu trang riêng: số của thân tài liệu bắt đầu sau chúng
    int firstMark = 0;
    for (auto it = old.cbegin(); it != old.cend(); ++it) {
        if (it.key() == "word/document.xml" || !it.key().startsWith("word/") || !it.key().endsWith(".xml") || it.key().contains("/glossary/")) continue;
        static const QRegularExpression id("<w:bookmarkStart\\b[^>]*?\\bw:id=\"(\\d{1,8})\"");
        for (auto m = id.globalMatch(QString::fromUtf8(it.value())); m.hasNext();) firstMark = qMax(firstMark, m.next().captured(1).toInt() + 1);
    }
    files.append({"word/document.xml", (xml + "<w:document " + attrs.trimmed() + ">" + (p.color ? "<w:background w:color=\"" + hex(p.color) + "\"/>" : QString()) + "<w:body>" + fixComments(uniqueIds(renumberMarks(body, firstMark))) + "<w:sectPr>" + sect + "</w:sectPr></w:body></w:document>").toUtf8()});
    files.append({stylesName, styles.toUtf8()});
    files.append({numberingName, numbering.toUtf8()});
    QString relsXml = QString::fromUtf8(old.value("word/_rels/document.xml.rels"));
    if (relsXml.contains("</Relationships>")) relsXml.replace("</Relationships>", w.rels + "</Relationships>");
    else relsXml = relsHead + w.rels + "</Relationships>";
    files.append({"word/_rels/document.xml.rels", relsXml.toUtf8()});
    files.append(w.media);
    {
        QSet<QString> done;
        for (const auto &x : files) done << x.first;
        QStringList rest = old.keys();
        rest.sort();
        for (const QString &n : rest) if (!done.contains(n)) files.append({n, old.value(n)});
    }
    for (auto &x : files)
        if (x.first.startsWith("word/") && x.first.endsWith(".xml")) {
            // chỉ sắp thẻ với phần UTF-8; phần mã hoá khác (hiếm) chép nguyên
            if (x.second.startsWith("<") || x.second.startsWith("\xEF\xBB\xBF<")) {
                const QString text = QString::fromUtf8(x.second), fixed = repairOoxml(text);
                if (fixed != text) x.second = fixed.toUtf8();
            }
            x.second = declareExtensions(x.second);
        }
    QSaveFile f(path);  // ghi nguyên tử: lỗi giữa chừng không làm hỏng tệp cũ
    if (!f.open(QIODevice::WriteOnly)) { if (err) *err = f.errorString(); return false; }
    repairPackage(files);
    QByteArray out = zip::pack(files);
    if (!d.password.isEmpty()) {
        out = offcrypto::encrypt(out, d.password);
        if (out.isEmpty()) { if (err) *err = L("Không mã hoá được tệp."); return false; }
    }
    f.write(out);
    if (!f.commit()) { if (err) *err = f.errorString(); return false; }
    return true;
}

// ---------------- đọc ----------------
static QDomElement kid(const QDomElement &e, const char *n) { return e.firstChildElement(n); }
static QString val(const QDomElement &e, const char *a = "w:val") { return e.attribute(a); }
static bool on(const QDomElement &e) { QString v = val(e); return v != "0" && v != "false" && v != "none"; }
static double pt(const QString &twips) { return twips.toDouble() / 20.0; }
static QRgb rgb(const QString &raw) {
    const QString s = raw.startsWith('#') ? raw.mid(1) : raw;  // vài công cụ ghi "#FF0000"; OnlyOffice và LibreOffice đều nhận
    bool ok; uint v = s.toUInt(&ok, 16);
    return ok && s.size() == 6 ? (0xff000000u | v) : 0;
}
static QRgb shadeOf(const QDomElement &e) { return shadeMix(e.attribute("w:val"), e.attribute("w:color"), e.attribute("w:fill")); }

namespace {
struct Reader {
    Doc &d;
    QHash<QString, QByteArray> z;
    QSet<QString> notes;
    QHash<QString, QString> rels;
    QHash<QString, QDomElement> styles;
    QHash<QString, int> numKind;
    QDomElement defR, defP;
    QString defStyle, minorFont, majorFont;
    double ptabWidth = 0;  // bề rộng vùng chữ theo sectPr đầu tiên (0: chưa tính, -1: không có)
    QDomDocument docX, styX, numX;
    int depth = 0;
    double linePt = 12;  // một "dòng" của beforeLines/afterLines: bước lưới dòng nếu tài liệu có

    // Dạng Strict ghi số đo kèm đơn vị ("510.30pt", "2.5cm", "50%"): đổi về số như dạng thường.
    static QString measure(const QString &element, const QString &attr, const QString &value) {
        if (!element.startsWith("w:") || !attr.startsWith("w:") || value.size() < 2) return value;
        const QChar last = value.back();
        if (last != 't' && last != 'm' && last != 'n' && last != 'c' && last != 'i' && last != '%') return value;
        static const QSet<QString> lengths{"w:w", "w:h", "w:top", "w:left", "w:right", "w:bottom", "w:start", "w:end", "w:before", "w:after",
                                           "w:line", "w:firstLine", "w:hanging", "w:pos", "w:header", "w:footer", "w:gutter", "w:space"};
        const bool half = element == "w:sz" || element == "w:szCs" || element == "w:kern" || element == "w:position";
        const bool val = attr == "w:val" && (half || element == "w:spacing" || element == "w:trHeight" || element == "w:defaultTabStop");
        if (!val && !lengths.contains(attr)) return value;
        static const QRegularExpression re("^\\s*(-?\\d+(?:\\.\\d+)?)(mm|cm|in|pt|pc|pi|%)$");
        const auto m = re.match(value);
        if (!m.hasMatch()) return value;
        const double n = m.captured(1).toDouble();
        const QString u = m.captured(2);
        if (u == "%") return QString::number(qRound(n * 50));  // tblW kiểu pct: phần năm mươi của 1%
        const double twips = n * (u == "pt" ? 20 : u == "in" ? 1440 : u == "cm" ? 1440 / 2.54 : u == "mm" ? 144 / 2.54 : 240);
        return QString::number(qRound(half ? twips / 10 : twips));
    }
    QString themePart() const {
        if (z.contains("word/theme/theme1.xml")) return QStringLiteral("word/theme/theme1.xml");
        for (auto k = z.cbegin(); k != z.cend(); ++k)
            if (k.key().startsWith(QLatin1String("word/theme/theme")) && k.key().endsWith(QLatin1String(".xml"))) return k.key();
        return QStringLiteral("word/theme/theme1.xml");
    }
    bool parse(QDomDocument &x, const QString &name) {
        QByteArray b = z.value(name);
        if (b.isEmpty() || b.contains("<!DOCTYPE")) return false;
        // tự dựng cây để giữ cả nút chỉ có khoảng trắng
        QXmlStreamReader sr(b);
        sr.setNamespaceProcessing(false);
        x = QDomDocument();
        x.createElement("khoi-tao");  // tạo phần lõi của tài liệu trước khi gắn nút
        QDomNode cur = x;
        int level = 0;
        while (!sr.atEnd()) {
            auto t = sr.readNext();
            if (t == QXmlStreamReader::StartElement) {
                if (++level > 200) return false;
                QDomElement e = x.createElement(sr.qualifiedName().toString());
                const QString tag = e.tagName();
                for (const auto &a : sr.attributes()) {
                    const QString key = a.qualifiedName().toString();
                    e.setAttribute(key, measure(tag, key, a.value().toString()));
                }
                cur.appendChild(e);
                cur = e;
            } else if (t == QXmlStreamReader::EndElement) {
                cur = cur.parentNode();
                if (--level == 0) return true;  // bỏ qua rác nằm sau thẻ gốc
            } else if (t == QXmlStreamReader::Characters && !cur.isDocument())
                cur.appendChild(x.createTextNode(sr.text().toString()));
        }
        if (!sr.hasError()) return true;
        // Tệp thật đôi khi có ký tự điều khiển hoặc byte không phải UTF-8 (OnlyOffice vẫn mở):
        // làm sạch rồi đọc lại một lần. Chỉ đi đường này khi đọc thẳng đã lỗi.
        QByteArray c = z.value(name);
        if (c.startsWith("\xff\xfe") || c.startsWith("\xfe\xff")) return false;
        QString u = QString::fromUtf8(c);
        static const QRegularExpression bad("[\\x{0}-\\x{8}\\x{B}\\x{C}\\x{E}-\\x{1F}\\x{FFFE}\\x{FFFF}]|&#(x0*([0-8bcefBCEF]|1[0-9a-fA-F])|0*([0-8]|1[12456789]|2[0-9]|3[01]));");
        u.remove(bad);
        const QByteArray clean = u.toUtf8();
        if (clean == c) return false;
        z[name] = clean;
        return parse(x, name);
    }
    // Phần chính có thể mang tên khác (word/document2.xml...): đưa về tên chuẩn để đọc và ghi.
    void normalizeMain() {
        if (z.contains("word/document.xml")) return;
        QDomDocument x;
        if (!parse(x, "_rels/.rels")) return;
        for (auto e = kid(x.documentElement(), "Relationship"); !e.isNull(); e = e.nextSiblingElement("Relationship")) {
            if (!e.attribute("Type").endsWith("/officeDocument")) continue;
            QString main = e.attribute("Target");
            if (main.startsWith('/')) main.remove(0, 1);
            if (!main.startsWith("word/") || !z.contains(main)) return;
            const QString rel = "word/_rels/" + main.mid(5) + ".rels";
            const QString target = e.attribute("Target");
            z.insert("word/document.xml", z.take(main));
            if (z.contains(rel)) z.insert("word/_rels/document.xml.rels", z.take(rel));
            // gói được chép lại khi lưu: quan hệ gốc và loại nội dung phải chỉ đúng tên mới
            QString top = QString::fromUtf8(z.value("_rels/.rels"));
            top.replace("Target=\"" + target + "\"", "Target=\"word/document.xml\"").replace("Target='" + target + "'", "Target=\"word/document.xml\"");
            z.insert("_rels/.rels", top.toUtf8());
            QString types = QString::fromUtf8(z.value("[Content_Types].xml"));
            types.replace("\"/" + main + "\"", "\"/word/document.xml\"");
            z.insert("[Content_Types].xml", types.toUtf8());
            return;
        }
    }
    void readRels(const QString &name) {
        QDomDocument x;
        if (!parse(x, name)) return;
        for (auto e = kid(x.documentElement(), "Relationship"); !e.isNull(); e = e.nextSiblingElement("Relationship"))
            rels[e.attribute("Id")] = e.attribute("Target");
    }
    void rProps(const QDomElement &r, CharFmt &c) {
        for (auto e = r.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            QString t = e.tagName();
            if (t == "w:rFonts") {
                QString th = e.attribute("w:asciiTheme");
                if (!th.isEmpty()) { QString f = th.startsWith("major") ? majorFont : minorFont; if (!f.isEmpty()) c.font = f; }
                else if (e.hasAttribute("w:ascii")) c.font = e.attribute("w:ascii");
            } else if (t == "w:b") c.bold = on(e);
            else if (t == "w:i") c.italic = on(e);
            else if (t == "w:u") { if (!val(e).isEmpty()) c.underline = val(e) != "none"; }  // chỉ ghi màu, không ghi kiểu: Word không gạch
            else if (t == "w:strike") c.strike = on(e);
            else if (t == "w:dstrike") { if (on(e)) c.strike = true; c.rExtra += xmlOf(e); }  // val=0: tắt gạch đôi của kiểu, vẫn phải giữ
            else if (t == "w:caps" || t == "w:smallCaps") {
                const int kind = t == "w:caps" ? 1 : 2;
                if (on(e)) c.caps = kind;
                else if (c.caps == kind) c.caps = 0;
                c.rExtra += xmlOf(e);
            }
            else if (t == "w:vanish") { c.vanish = on(e); c.rExtra += xmlOf(e); }
            else if (t == "w:spacing") { c.track = qBound(-400, val(e).toInt(), 2000); c.rExtra += xmlOf(e); }
            else if (t == "w:kern") { c.kern = val(e).toDouble() > 0; c.rExtra += xmlOf(e); }
            else if (t == "w:outline") c.outline = on(e);
            else if (t == "w:shadow") c.shadow = on(e);
            else if (t == "w:color") c.color = rgb(val(e));
            else if (t == "w:sz") c.size = qBound(1.0, val(e).toDouble() / 2, 400.0);
            else if (t == "w:highlight") { c.highlight = 0; for (auto &h : HL) if (h.first == val(e)) c.highlight = h.second; }
            else if (t == "w:shd") { if (shadeOf(e)) c.highlight = shadeOf(e); else c.rExtra += xmlOf(e); }
            else if (t == "w:vertAlign") c.vert = val(e) == "superscript" ? 1 : val(e) == "subscript" ? -1 : 0;
            else if (t != "w:bCs" && t != "w:iCs" && t != "w:szCs" && t != "w:ins" && t != "w:del" && t != "w:moveFrom" && t != "w:moveTo") c.rExtra += xmlOf(e);
        }
    }
    void pProps(const QDomElement &p, ParaFmt &f) {
        for (auto e = p.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            QString t = e.tagName();
            if (t == "w:bidi") { const QString v = e.attribute("w:val", "1"); f.rtl = v != "0" && v != "false" && v != "off"; }
            else if (t == "w:jc") { QString v = val(e); f.align = v == "center" ? 1 : (v == "right" || v == "end") ? 2 : (v == "both" || v == "distribute") ? 3 : 0; }
            else if (t == "w:spacing") {
                if (e.hasAttribute("w:before")) f.before = pt(e.attribute("w:before"));
                if (e.hasAttribute("w:after")) f.after = pt(e.attribute("w:after"));
                // khoảng cách theo số dòng (1/100 dòng): chỉ dùng khi Word không ghi kèm số đo đã tính sẵn
                if (const double n = e.attribute("w:beforeLines").toDouble(); n > 0) f.before = qMin(n, 2000.0) / 100 * linePt;
                if (const double n = e.attribute("w:afterLines").toDouble(); n > 0) f.after = qMin(n, 2000.0) / 100 * linePt;
                // giãn đoạn "tự động" (tài liệu gốc từ web): Word dùng 14 pt
                auto automatic = [&](const char *n) { const QString v = e.attribute(n); return v == "1" || v == "on" || v == "true"; };
                if (automatic("w:beforeAutospacing")) { f.before = 14; f.autoGap |= 1; }
                else if (e.hasAttribute("w:beforeAutospacing")) f.autoGap &= ~1;
                if (automatic("w:afterAutospacing")) { f.after = 14; f.autoGap |= 2; }
                else if (e.hasAttribute("w:afterAutospacing")) f.autoGap &= ~2;
                // đoạn tắt "tự động" do kiểu đặt: trở về khoảng cách thường
                auto off = [&](const char *n) { return e.hasAttribute(n) && !automatic(n); };
                if (off("w:beforeAutospacing") && !e.hasAttribute("w:before") && f.before == 14) f.before = 0;
                if (off("w:afterAutospacing") && !e.hasAttribute("w:after") && f.after == 14) f.after = 0;
                if (e.hasAttribute("w:line")) {
                    // thiếu lineRule thì theo kiểu; số âm nghĩa là "đúng" với giá trị tuyệt đối
                    QString rule = e.attribute("w:lineRule", f.lineRule == 1 ? "exact" : f.lineRule == 2 ? "atLeast" : "auto");
                    double line = e.attribute("w:line").toDouble();
                    if (line < 0) { rule = "exact"; line = -line; }
                    if (rule == "auto") { f.lineRule = 0; f.spacing = qBound(0.5, line / 240, 24.0); }
                    else { f.lineRule = rule == "exact" ? 1 : 2; f.lineH = qBound(1.0, line / 20, 500.0); f.spacing = 1.0; }
                }
            } else if (t == "w:ind") {
                if (e.hasAttribute("w:left")) f.indent = pt(e.attribute("w:left"));
                if (e.hasAttribute("w:start")) f.indent = pt(e.attribute("w:start"));
                if (e.hasAttribute("w:firstLine")) f.firstLine = pt(e.attribute("w:firstLine"));
                if (e.hasAttribute("w:hanging")) f.firstLine = -pt(e.attribute("w:hanging"));
                if (e.hasAttribute("w:right")) f.indentRight = pt(e.attribute("w:right"));
                if (e.hasAttribute("w:end")) f.indentRight = pt(e.attribute("w:end"));
            } else if (t == "w:numPr" && kid(e, "w:numId").isNull()) {
                // chỉ đổi cấp: danh sách vẫn là của kiểu cha
                if (const int lv = val(kid(e, "w:ilvl")).toInt(); lv >= 0 && lv <= 8) f.level = lv;
            } else if (t == "w:numPr") {
                QString id = val(kid(e, "w:numId"));
                const bool off = val(kid(e, "w:ilvl")).toInt() > 8;  // cấp 9 trở lên: Word không đánh số
                if (off) {  // vẫn thụt như cấp đầu của danh sách, chỉ không có số
                    if (d.lists.contains(id)) {
                        const ListLevel l = d.lists[id].levels.value(0);
                        f.indent = l.left;
                        f.firstLine = -l.hanging;
                    }
                    id = "0";
                }
                f.list = id == "0" || id.isEmpty() ? 0 : numKind.value(id, 1);
                f.numId = f.list || id == "0" ? id : QString();  // "0": đoạn huỷ đánh số của kiểu
                f.numList = f.list;
                f.level = qBound(0, val(kid(e, "w:ilvl")).toInt(), 8);
                if (f.list) f.firstLine = 0;
            } else if (t == "w:shd") f.shading = shadeOf(e);
            else if (t == "w:tabs") {
                QStringList stops = f.tabs.split(';', Qt::SkipEmptyParts);
                for (auto s = e.firstChildElement("w:tab"); !s.isNull(); s = s.nextSiblingElement("w:tab")) {
                    const double pos = pt(s.attribute("w:pos"));
                    stops.removeIf([&](const QString &old) { return qAbs(old.section(',', 0, 0).toDouble() - pos) < 0.5; });
                    const QString kind = val(s);
                    if (kind == "clear" || kind == "bar") continue;
                    stops << QString("%1,%2,%3").arg(pos).arg(kind, s.attribute("w:leader", "none"));
                }
                f.tabs = stops.join(';');
            }
            else if (t == "w:pBdr") {
                f.border = 0; f.borderColor = 0; f.bdr = xmlOf(e);
                for (auto s = e.firstChildElement(); !s.isNull(); s = s.nextSiblingElement()) {
                    if (val(s) == "none" || val(s) == "nil") continue;
                    const QString n = s.tagName();
                    f.border |= n == "w:top" ? 1 : n == "w:bottom" ? 2 : (n == "w:left" || n == "w:start") ? 4 : (n == "w:right" || n == "w:end") ? 8 : 0;
                    if (rgb(s.attribute("w:color"))) f.borderColor = rgb(s.attribute("w:color"));
                }
                if (!f.border && e.firstChildElement().isNull()) f.bdr.clear();  // toàn viền "nil" vẫn giữ: đó là lệnh tắt viền của kiểu
            } else if (t == "w:contextualSpacing") f.contextual = on(e);
            else if (t == "w:keepNext") f.keepNext = on(e);
            else if (t == "w:keepLines") f.keepLines = on(e);
            else if (t == "w:widowControl") f.widow = on(e);
        }
    }
    QList<QDomElement> chain(QString id) {
        QList<QDomElement> c;
        const QString own = styles.value(id).attribute("w:type", "paragraph");
        for (int i = 0; i < 20 && styles.contains(id); i++) {
            if (styles[id].attribute("w:type", "paragraph") != own) break;  // basedOn khác loại kiểu: Word bỏ qua
            c.prepend(styles[id]);
            id = val(kid(styles[id], "w:basedOn"));
        }
        return c;
    }
    QHash<QString, int> commentIds;  // w:id -> số thứ tự trong tài liệu
    QSet<QString> rangedComments;    // bình luận có vùng; còn lại là bình luận gắn tại một điểm
    int openComment = 0;
    QVector<int> openComments;               // các vùng bình luận đang mở, lồng nhau
    QVector<QPair<int, int>> sharedComments; // hai bình luận có vùng giao nhau
    void readComments() {
        QDomDocument x;
        if (!parse(x, "word/comments.xml")) return;
        for (auto c = kid(x.documentElement(), "w:comment"); !c.isNull(); c = c.nextSiblingElement("w:comment")) {
            QStringList lines;
            for (auto p = kid(c, "w:p"); !p.isNull(); p = p.nextSiblingElement("w:p")) {
                QString line;
                auto ts = p.elementsByTagName("w:t");
                for (int j = 0; j < ts.size(); j++) line += ts.at(j).toElement().text();
                lines << line;
            }
            d.comments.append({c.attribute("w:author"), lines.join('\n'), c.attribute("w:id"), xmlOf(c)});
            commentIds[c.attribute("w:id")] = d.comments.size();
        }
    }
    void readNotes() {
        readNotes("footnote", 0);
        readNotes("endnote", Doc::END_NOTE);
    }
    void readNotes(const QString &kind, int base) {
        QDomDocument x;
        if (!parse(x, "word/" + kind + "s.xml")) return;
        const QString tag = "w:" + kind;
        for (auto n = x.documentElement().firstChildElement(tag); !n.isNull(); n = n.nextSiblingElement(tag)) {
            if (n.hasAttribute("w:type") && n.attribute("w:type") != "normal") continue;
            QStringList lines;
            QList<QDomElement> paras;  // đoạn có thể bọc trong w:sdt (content control)
            std::function<void(const QDomElement &)> gather = [&](const QDomElement &e) {
                for (auto c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
                    if (c.tagName() == "w:p") paras << c;
                    else if (c.tagName() == "w:sdt" || c.tagName() == "w:sdtContent" || c.tagName() == "w:customXml" || c.tagName() == "w:ins" ||
                             c.tagName() == "w:tbl" || c.tagName() == "w:tr" || c.tagName() == "w:tc") gather(c);  // bảng trong cước chú: ít ra không mất chữ
                }
            };
            gather(n);
            for (const QDomElement &p : std::as_const(paras)) {
                QString line;
                // chữ, tab và ngắt dòng trong cước chú, theo đúng thứ tự
                std::function<void(const QDomElement &)> walk = [&](const QDomElement &e) {
                    for (auto c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
                        const QString t = c.tagName();
                        if (t == "w:t") line += c.text();
                        else if (t == "w:tab") line += '\t';
                        else if ((t == "w:br" && c.attribute("w:type", "textWrapping") == "textWrapping") || t == "w:cr") line += '\n';
                        else if (t != "w:pPr" && t != "w:rPr" && t != "w:del" && t != "mc:Fallback") walk(c);
                    }
                };
                walk(p);
                lines << line;
            }
            const int id = base + n.attribute("w:id").toInt();
            d.notes[id] = lines.join('\n').trimmed();
            d.noteRaw[id] = xmlOf(n);
        }
    }
    void setup() {
        readComments();
        readNotes();
        if (parse(numX, "word/numbering.xml")) {
            QHash<QString, int> abs;
            auto root = numX.documentElement();
            // danh sách theo "kiểu danh sách": abstractNum chỉ trỏ (numStyleLink) tới nơi định nghĩa cấp (styleLink)
            QHash<QString, QDomElement> linked;
            for (auto a = kid(root, "w:abstractNum"); !a.isNull(); a = a.nextSiblingElement("w:abstractNum"))
                if (const QString n = val(kid(a, "w:styleLink")); !n.isEmpty()) linked.insert(n, a);
            auto defining = [&](const QDomElement &a) {
                const QString n = val(kid(a, "w:numStyleLink"));
                return kid(a, "w:lvl").isNull() && linked.contains(n) ? linked.value(n) : a;
            };
            for (auto own = kid(root, "w:abstractNum"); !own.isNull(); own = own.nextSiblingElement("w:abstractNum")) {
                const QDomElement a = defining(own);
                QString f = val(kid(kid(a, "w:lvl"), "w:numFmt"));
                bool nested = false;
                auto second = kid(a, "w:lvl").nextSiblingElement("w:lvl");
                nested = val(kid(second, "w:lvlText")).contains("%1.%2");
                abs[own.attribute("w:abstractNumId")] = f == "bullet" ? 1 : nested ? 3 : 2;
            }
            QHash<QString, QVector<ListLevel>> levels;
            auto readLevel = [&](const QDomElement &lvl, ListLevel &l) {
                if (!kid(lvl, "w:numFmt").isNull()) l.fmt = val(kid(lvl, "w:numFmt"));
                // kiểu số tự đặt ("001, 002, 003, ...") nằm trong mc:Choice
                if (const QDomElement f = kid(kid(kid(lvl, "mc:AlternateContent"), "mc:Choice"), "w:numFmt"); val(f) == "custom")
                    l.fmt = "custom:" + f.attribute("w:format").section(',', 0, 0).trimmed();
                if (!kid(lvl, "w:lvlText").isNull()) l.text = val(kid(lvl, "w:lvlText"));
                if (!kid(lvl, "w:start").isNull()) l.start = val(kid(lvl, "w:start")).toInt();
                if (!kid(lvl, "w:suff").isNull()) l.suff = val(kid(lvl, "w:suff")) == "space" ? 1 : val(kid(lvl, "w:suff")) == "nothing" ? 2 : 0;
                if (!kid(lvl, "w:lvlJc").isNull()) l.jc = val(kid(lvl, "w:lvlJc")) == "center" ? 1 : val(kid(lvl, "w:lvlJc")) == "right" || val(kid(lvl, "w:lvlJc")) == "end" ? 2 : 0;
                const QDomElement rp = kid(lvl, "w:rPr");
                auto flag = [&](const char *tag, int &v) {
                    const QDomElement e = kid(rp, tag);
                    if (!e.isNull()) v = val(e) != "0" && val(e) != "false" && val(e) != "off";
                };
                flag("w:b", l.bold);
                flag("w:i", l.italic);
                if (const QString c = val(kid(rp, "w:color")); c.size() == 6 && QColor::isValidColorName("#" + c)) l.color = QColor::fromString("#" + c).rgb();
                if (const double sz = val(kid(rp, "w:sz")).toDouble(); sz > 0) l.size = qBound(1.0, sz / 2, 400.0);
                if (!kid(lvl, "w:legacy").isNull()) l.legacy = true;
                if (!kid(lvl, "w:isLgl").isNull()) l.legal = val(kid(lvl, "w:isLgl")) != "0" && val(kid(lvl, "w:isLgl")) != "false";
                const QDomElement ind = kid(kid(lvl, "w:pPr"), "w:ind");
                if (ind.hasAttribute("w:left")) l.left = pt(ind.attribute("w:left"));
                if (ind.hasAttribute("w:start")) l.left = pt(ind.attribute("w:start"));
                if (ind.hasAttribute("w:hanging")) l.hanging = pt(ind.attribute("w:hanging"));
                if (ind.hasAttribute("w:firstLine")) l.hanging = -pt(ind.attribute("w:firstLine"));
            };
            for (auto own = kid(root, "w:abstractNum"); !own.isNull(); own = own.nextSiblingElement("w:abstractNum")) {
                const QDomElement a = defining(own);
                QVector<ListLevel> v(9);
                for (int i = 0; i < 9; i++) v[i].left = 36 * (i + 1);
                for (auto lvl = kid(a, "w:lvl"); !lvl.isNull(); lvl = lvl.nextSiblingElement("w:lvl"))
                    readLevel(lvl, v[qBound(0, lvl.attribute("w:ilvl").toInt(), 8)]);
                levels[own.attribute("w:abstractNumId")] = v;
            }
            for (auto n = kid(root, "w:num"); !n.isNull(); n = n.nextSiblingElement("w:num")) {
                const QString id = n.attribute("w:numId"), a = val(kid(n, "w:abstractNumId"));
                numKind[id] = abs.value(a, 1);
                ListDef def;
                def.abs = a;
                def.levels = levels.value(a, QVector<ListLevel>(9));
                for (auto o = kid(n, "w:lvlOverride"); !o.isNull(); o = o.nextSiblingElement("w:lvlOverride")) {
                    const int i = qBound(0, o.attribute("w:ilvl").toInt(), 8);
                    if (!kid(o, "w:lvl").isNull()) readLevel(kid(o, "w:lvl"), def.levels[i]);
                    if (!kid(o, "w:startOverride").isNull()) def.restart[i] = val(kid(o, "w:startOverride")).toInt();
                    else if (o.firstChildElement().isNull()) def.restart[i] = 0;  // lvlOverride rỗng: Word đếm lại từ 0 (đối chiếu PDF của Word)
                }
                d.lists[id] = def;
            }
        }
        QDomDocument th;
        if (parse(th, themePart())) {
            auto f = kid(kid(th.documentElement(), "a:themeElements"), "a:fontScheme");
            majorFont = kid(kid(f, "a:majorFont"), "a:latin").attribute("typeface");
            minorFont = kid(kid(f, "a:minorFont"), "a:latin").attribute("typeface");
        }
        if (parse(styX, "word/styles.xml")) {
            auto root = styX.documentElement();
            auto dd = kid(root, "w:docDefaults");
            defR = kid(kid(dd, "w:rPrDefault"), "w:rPr");
            defP = kid(kid(dd, "w:pPrDefault"), "w:pPr");
            for (auto s = kid(root, "w:style"); !s.isNull(); s = s.nextSiblingElement("w:style")) {
                styles[s.attribute("w:styleId")] = s;
                if (s.attribute("w:type") == "paragraph" && s.attribute("w:default") == "1") defStyle = s.attribute("w:styleId");
            }
            readStyleDefs();
        }
    }
    static QString charOrig(const CharFmt &c, const QDomElement &rpr) {
        QString direct;
        for (auto e = rpr.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            const QString t = e.tagName();
            if (charGroup(t) >= 0 && (t != "w:shd" || shadeOf(e))) direct += xmlOf(e);
        }
        return charValues(c).join(QChar(1)) + QChar(2) + direct;
    }
    static QString paraOrig(const ParaFmt &f, const QDomElement &ppr) {
        QString direct;
        for (const char *tag : {"w:numPr", "w:shd", "w:spacing", "w:ind", "w:jc"})
            if (const QDomElement e = kid(ppr, tag); !e.isNull()) direct += xmlOf(e);
        return paraValues(f).join(QChar(1)) + QChar(2) + direct;
    }
    // Kiểu đoạn của tệp đã gộp theo basedOn: dùng khi người dùng áp kiểu trong trình soạn
    void readStyleDefs() {
        for (auto it = styles.cbegin(); it != styles.cend(); ++it) {
            if (it.value().attribute("w:type") != "paragraph") continue;
            StyleDef s;
            s.par.spacing = 1.0; s.par.after = 0;
            s.chr.font = "Times New Roman"; s.chr.size = 10;
            pProps(defP, s.par);
            rProps(defR, s.chr);
            int outline = -1;
            for (auto &x : chain(it.key())) {
                pProps(kid(x, "w:pPr"), s.par);
                rProps(kid(x, "w:rPr"), s.chr);
                if (const QDomElement o = kid(kid(x, "w:pPr"), "w:outlineLvl"); !o.isNull()) outline = val(o).toInt();
            }
            s.chr.rExtra.clear();
            const QString name = val(kid(it.value(), "w:name")).toLower();
            QString key = it.key();
            static const char *names[] = {"normal", "no spacing", "heading 1", "heading 2", "heading 3", "title", "heading 4", "subtitle", "quote"};
            for (int k = 0; k < StyleCount; k++)
                if (key == styleId(k) || name == names[k]) { key = styleId(k); s.par.style = k; }
            if (s.par.style == Normal && outline >= 0 && outline <= 3) s.par.style = outline == 3 ? int(H4) : H1 + outline;
            s.par.pStyle = it.key() == defStyle ? QString() : it.key();
            s.par.pStyleKind = s.par.style;
            if (s.par.list) { s.par.indent = 0; s.par.firstLine = 0; }
            s.chr.orig = charValues(s.chr).join(QChar(1)) + QChar(2);
            s.par.orig = paraValues(s.par).join(QChar(1)) + QChar(2);
            d.styleDefs.insert(key, s);
            if (key != it.key()) d.styleDefs.insert(it.key(), s);
        }
    }
    static QString revString(bool del, const QDomElement &e) {
        const bool move = e.tagName() == "w:moveFrom" || e.tagName() == "w:moveTo";  // đoạn được dời chỗ, giữ đúng loại
        return QString(del ? "d" : "i") + QChar(1) + e.attribute("w:author") + QChar(1) + e.attribute("w:date") + (move ? QString(QChar(1)) + "m" : QString());
    }
    QList<QDomElement> cellP, cellR;  // w:pPr, w:rPr của kiểu bảng cho ô đang đọc
    // Ảnh mà hình vẽ cần tới (kể cả ảnh dựng từ biểu đồ, SmartArt), giữ riêng cho đối tượng vẽ
    GraphicSource graphicSource(const QDomElement &drawing) {
        GraphicSource src;
        src.theme = themeOf(z);
        QHash<QString, QImage> images;
        const auto blips = drawing.elementsByTagName("a:blip");
        for (int i = 0; i < blips.size(); i++) {
            const QString id = blips.at(i).toElement().attribute("r:embed");
            if (d.inlineImages.contains(id)) images.insert(id, d.inlineImages.value(id));
        }
        const auto charts = drawing.elementsByTagName("c:chart");
        for (int i = 0; i < charts.size(); i++) {
            const QString id = charts.at(i).toElement().attribute("r:id");
            images.insert(id, d.inlineImages.value(id));
        }
        const auto smart = drawing.elementsByTagName("dgm:relIds");
        for (int i = 0; i < smart.size(); i++) {
            const QString id = smart.at(i).toElement().attribute("r:dm");
            images.insert(id, d.inlineImages.value(id));
        }
        const auto vml = drawing.elementsByTagName("v:imagedata");
        for (int i = 0; i < vml.size(); i++) {
            const QDomElement v = vml.at(i).toElement();
            const QString id = v.attribute("r:id", v.attribute("o:relid"));
            if (d.inlineImages.contains(id)) images.insert(id, d.inlineImages.value(id));
        }
        src.image = [images](const QString &id) { return images.value(id); };
        const auto vectors = d.inlineVectors;
        src.paint = [vectors](QPainter &g, const QString &id, const QSizeF &size) {
            const auto draw = vectors.value(id);
            return draw && draw(g, size);
        };
        CharFmt base;
        base.font = "Times New Roman";
        base.size = 10;
        rProps(defR, base);
        base.raw.clear();
        src.base = base;
        src.styles = d.styleDefs;
        src.styles.insert(QString(""), d.styleDefs.value(defStyle.isEmpty() ? QString(styleId(Normal)) : defStyle));
        for (auto it = styles.cbegin(); it != styles.cend(); ++it) {  // kiểu ký tự (Strong...) cho chữ trong hộp
            if (it.value().attribute("w:type") != "character" || src.styles.contains(it.key())) continue;
            StyleDef c;
            c.chr.size = 0;
            for (auto &st : chain(it.key())) rProps(kid(st, "w:rPr"), c.chr);
            src.styles.insert(it.key(), c);
        }
        return src;
    }
    void collectImages(const QDomElement &dr) {
        if (!dr.isNull()) {
            const auto blips = dr.elementsByTagName("a:blip");
            for (int k = 0; k < blips.size(); k++) {
                const QString id = blips.at(k).toElement().attribute("r:embed"), target = rels.value(id);
                if (target.isEmpty()) continue;
                const QImage img = decodeImage(z.value(target.startsWith('/') ? target.mid(1) : "word/" + target));
                if (!img.isNull()) d.inlineImages.insert(id, img);
            }
            const auto charts = dr.elementsByTagName("c:chart");
            const auto ext = dr.elementsByTagName("wp:extent");
            for (int k = 0; k < charts.size() && k < 8 && !ext.isEmpty(); k++) {
                const QString id = charts.at(k).toElement().attribute("r:id"), target = rels.value(id);
                if (target.isEmpty()) continue;
                QDomElement own = ext.at(0).toElement();  // biểu đồ trong hộp chữ: cỡ của chính nó, không phải cỡ hộp
                for (QDomNode n = charts.at(k).parentNode(); !n.isNull(); n = n.parentNode())
                    if (const QString tag = n.toElement().tagName(); tag == "wp:inline" || tag == "wp:anchor") {
                        if (const QDomElement e = kid(n.toElement(), "wp:extent"); !e.isNull()) own = e;
                        break;
                    }
                const QSizeF size(own.attribute("cx").toDouble() / 12700, own.attribute("cy").toDouble() / 12700);
                const QImage img = renderChart(z.value(target.startsWith('/') ? target.mid(1) : "word/" + target),
                       themeOf(z), size);
                if (!img.isNull()) {
                    d.inlineImages.insert(id, img);
                    const QByteArray xml = z.value(target.startsWith('/') ? target.mid(1) : "word/" + target), theme = themeOf(z);
                    d.inlineVectors.insert(id, [xml, theme](QPainter &g, const QSizeF &s) { return paintChart(g, xml, theme, s); });
                }
            }
            const auto smart = dr.elementsByTagName("dgm:relIds");
            for (int k = 0; k < smart.size() && k < 8 && !ext.isEmpty(); k++) {
                const QString id = smart.at(k).toElement().attribute("r:dm"), data = rels.value(id);
                if (data.isEmpty()) continue;
                // phần dữ liệu ghi mã quan hệ của bản vẽ dự phòng
                const QByteArray model = z.value(data.startsWith('/') ? data.mid(1) : "word/" + data);
                static const QRegularExpression rel("dataModelExt\\b[^>]*relId=\"([^\"]+)\"");
                QString target = rels.value(rel.match(QString::fromUtf8(model)).captured(1));
                if (target.isEmpty()) target = QString(data).replace("data", "drawing");
                const QSizeF size(ext.at(0).toElement().attribute("cx").toDouble() / 12700,
                                  ext.at(0).toElement().attribute("cy").toDouble() / 12700);
                const QByteArray xml = z.value(target.startsWith('/') ? target.mid(1) : "word/" + target), theme = themeOf(z);
                const QImage img = renderSmartArt(xml, theme, size);
                if (!img.isNull()) {
                    d.inlineImages.insert(id, img);
                    d.inlineVectors.insert(id, [xml, theme](QPainter &g, const QSizeF &s) { return paintSmartArt(g, xml, theme, s); });
                }
            }
        }
    }
    // Hình VML nổi (hộp chữ, đường, ảnh... của tệp đời cũ): một đối tượng vẽ từ XML gốc
    bool floatingVml(const QDomElement &pict, QList<Block> &out, const QString &run) {
        VmlBox box;
        if (!vmlBox(pict, box) || !box.floating) return false;
        Block b;
        b.kind = Block::Image;
        Picture &p = b.pic;
        const auto made = makeVml(run, graphicSource(pict));
        if (!made) return false;
        p.gfx = made;
        p.ext.clear();
        p.w = qMax(1.0, box.w);
        p.h = qMax(1.0, box.h);
        const double k = qMin(1.5, 1600 / qMax(p.w, p.h));
        QImage img(qMax(1, int(p.w * k)), qMax(1, int(p.h * k)), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        {
            QPainter g(&img);
            g.scale(img.width() / (p.w * ::K), img.height() / (p.h * ::K));
            made->draw(g, QRectF(0, 0, p.w * ::K, p.h * ::K));
        }
        p.image = img;
        p.x = p.ox = box.x;
        p.y = p.oy = box.y;
        p.hrel = box.hrel; p.vrel = box.vrel; p.halign = box.halign; p.valign = box.valign;
        p.wrap = box.wrap;
        p.z = box.z;
        p.orig = run;
        p.origSig = p.sig();
        static const QRegularExpression ref("\\br:(?:embed|id|link|pict)=\"([^\"]*)\"");
        for (auto it = ref.globalMatch(run); it.hasNext();) {
            const QString id = it.next().captured(1);
            p.origRefs += id + '=' + rels.value(id) + '\n';
        }
        out << b;
        return true;
    }
    void picture(const QDomElement &drawing, QList<Block> &out, int align, const QString &run) {
        Block b;
        b.kind = Block::Image;
        auto ext = drawing.elementsByTagName("wp:extent");
        auto wsp = drawing.elementsByTagName("wps:wsp");
        auto blips = drawing.elementsByTagName("a:blip");
        Picture &p = b.pic;
        auto size = [&] {
            if (ext.isEmpty()) return;
            p.w = qBound(1.0, ext.at(0).toElement().attribute("cx").toDouble() / 12700, 2000.0);
            p.h = qBound(1.0, ext.at(0).toElement().attribute("cy").toDouble() / 12700, 2000.0);
        };
        auto xfrm = drawing.elementsByTagName("a:xfrm");
        if (!xfrm.isEmpty()) p.rot = std::fmod(xfrm.at(0).toElement().attribute("rot").toDouble() / 60000, 360.0);
        // nhóm hình, khung vẽ, biểu đồ, SmartArt nổi: vẽ thẳng từ XML, là một đối tượng
        const bool composite = !drawing.elementsByTagName("wpg:wgp").isEmpty() || !drawing.elementsByTagName("wpc:wpc").isEmpty() ||
                               (wsp.isEmpty() && blips.isEmpty());
        if (composite) {
            const auto made = makeGraphic(run, graphicSource(drawing));
            if (!made || ext.isEmpty()) { notes << L("hình vẽ, nhóm hình hoặc biểu đồ"); return; }
            p.gfx = made;
            p.ext.clear();
            p.rot = 0;
            size();
            const double k = qMin(1.5, 1600 / qMax(p.w, p.h));
            QImage img(qMax(1, int(p.w * k)), qMax(1, int(p.h * k)), QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::transparent);
            {
                QPainter g(&img);
                g.scale(img.width() / (p.w * ::K), img.height() / (p.h * ::K));
                made->draw(g, QRectF(0, 0, p.w * ::K, p.h * ::K));
            }
            p.image = img;
        } else if (!wsp.isEmpty()) {
            const QDomElement sp = kid(wsp.at(0).toElement(), "wps:spPr");
            const QString prst = kid(sp, "a:prstGeom").attribute("prst");
            const bool txBox = kid(wsp.at(0).toElement(), "wps:cNvSpPr").attribute("txBox") == "1";
            auto ln = kid(sp, "a:ln");
            const bool head = !kid(ln, "a:headEnd").isNull(), tail = !kid(ln, "a:tailEnd").isNull();
            const QString name = drawing.elementsByTagName("wp:docPr").at(0).toElement().attribute("name");
            if (txBox) p.shape = name.startsWith("WordArt") ? ShWordArt : ShTextBox;
            else if (prst == "line" || prst == "straightConnector1") p.shape = head && tail ? ShArrow2 : head || tail ? ShArrow : ShLine;
            else {
                int k = -1;
                for (int i = 0; i < ShTextBox; i++) if (prst == shapePreset(i)) { k = i; break; }
                if (k < 0) { k = ShPreset; p.prst = prst; }
                p.shape = k;
            }
            const QByteArray theme = themeOf(z);
            auto colorOf = [&](const QDomElement &e) -> QRgb {
                const QColor c = drawingColor(theme, e);
                return c.isValid() ? c.rgb() : 0;
            };
            p.fill = colorOf(sp);
            p.line = colorOf(ln);
            // hình không ghi màu riêng thì lấy theo kiểu của hình (wps:style), như Word
            const QDomElement style = kid(wsp.at(0).toElement(), "wps:style");
            auto styleColor = [&](const char *ref) -> QRgb {
                const QDomElement r = kid(style, ref), c = r.firstChildElement();
                if (c.isNull() || r.attribute("idx", "1") == "0") return 0;
                QDomDocument tmp;
                QDomElement holder = tmp.createElement("h"), solid = tmp.createElement("a:solidFill");
                solid.appendChild(tmp.importNode(c, true));
                holder.appendChild(solid);
                return colorOf(holder);
            };
            auto unsaid = [](const QDomElement &e) {
                return kid(e, "a:noFill").isNull() && kid(e, "a:solidFill").isNull() && kid(e, "a:gradFill").isNull() &&
                       kid(e, "a:blipFill").isNull() && kid(e, "a:pattFill").isNull() && kid(e, "a:grpFill").isNull();
            };
            if (!style.isNull() && unsaid(sp)) p.fill = styleColor("a:fillRef");
            if (!style.isNull() && unsaid(ln)) p.line = styleColor("a:lnRef");
            if (!p.fill && !kid(sp, "a:solidFill").isNull()) notes << L("màu hình theo chủ đề");
            QStringList lines;
            auto ps = wsp.at(0).toElement().elementsByTagName("w:p");
            for (int i = 0; i < ps.size(); i++) {
                QString line;
                auto ts = ps.at(i).toElement().elementsByTagName("w:t");
                for (int j = 0; j < ts.size(); j++) line += ts.at(j).toElement().text();
                lines << line;
            }
            p.text = lines.join('\n');
            p.origText = p.text;
            size();
            if (const auto made = makeGraphic(run, graphicSource(drawing))) {
                auto own = std::make_shared<Graphic>(*made);
                own->fill = p.fill;
                own->line = p.line;
                own->text = p.text;
                p.gfx = own;
            }
        } else {
            if (blips.isEmpty()) { notes << L("hình vẽ, nhóm hình hoặc biểu đồ"); return; }
            QString target = rels.value(blips.at(0).toElement().attribute("r:embed"));
            p.bytes = z.value(target.startsWith('/') ? target.mid(1) : "word/" + target);
            p.image = decodeImage(p.bytes);
            if (p.image.isNull()) { notes << L("ảnh định dạng không hỗ trợ"); return; }
            p.ext = target.section('.', -1).toLower();
            if (p.ext == "jpg") p.ext = "jpeg";
            if (p.ext != "png" && p.ext != "jpeg" && p.ext != "emf" && p.ext != "wmf" && p.ext != "emz" && p.ext != "wmz") {
                QBuffer buf; buf.open(QIODevice::WriteOnly); p.image.save(&buf, "PNG");
                p.bytes = buf.data(); p.ext = "png";
            }
            const bool meta = p.ext == "emf" || p.ext == "wmf" || p.ext == "emz" || p.ext == "wmz";
            const auto crops = drawing.elementsByTagName("a:srcRect");  // byte giữ nguyên, chỉ cắt ảnh hiển thị
            if (!crops.isEmpty()) {
                const int perMeter = p.image.dotsPerMeterX();
                p.image = cropped(p.image, crops.at(0).toElement());
                p.image.setDotsPerMeterX(perMeter);
            }
            const double perPx = meta && p.image.dotsPerMeterX() > 0 ? 72 / (p.image.dotsPerMeterX() * 0.0254) : 0.75;
            p.w = p.image.width() * perPx; p.h = p.image.height() * perPx;
            size();
        }
        p.align = align == 3 ? 0 : align;
        auto anchors = drawing.elementsByTagName("wp:anchor");
        if (!anchors.isEmpty()) {
            const QDomElement a = anchors.at(0).toElement();
            auto position = [&](const char *tag) {  // vị trí có thể bọc trong mc:AlternateContent: lấy nhánh Fallback (số cụ thể)
                QDomElement e = kid(a, tag);
                for (auto alt = a.firstChildElement("mc:AlternateContent"); e.isNull() && !alt.isNull(); alt = alt.nextSiblingElement("mc:AlternateContent")) {
                    e = kid(kid(alt, "mc:Fallback"), tag);
                    if (e.isNull()) e = kid(kid(alt, "mc:Choice"), tag);
                }
                return e;
            };
            auto h = position("wp:positionH"), v = position("wp:positionV");
            p.x = p.ox = kid(h, "wp:posOffset").text().toDouble() / 12700;
            p.y = p.oy = kid(v, "wp:posOffset").text().toDouble() / 12700;
            const QString hr = h.attribute("relativeFrom"), vr = v.attribute("relativeFrom");
            const QString al = kid(h, "wp:align").text(), va = kid(v, "wp:align").text();
            if (!al.isEmpty()) p.halign = al == "center" ? 1 : (al == "right" || al == "outside") ? 2 : 0;
            if (!va.isEmpty()) p.valign = va == "center" ? 1 : (va == "bottom" || va == "outside") ? 2 : 0;
            p.hrel = hr == "page" ? 1 : hr == "margin" ? 2 : hr == "leftMargin" || hr == "insideMargin" ? 3 : hr == "rightMargin" || hr == "outsideMargin" ? 4 : 0;
            p.vrel = vr == "page" ? 1 : vr == "margin" ? 2 : vr == "topMargin" || vr == "insideMargin" ? 3 : vr == "bottomMargin" || vr == "outsideMargin" ? 4 : 0;
            p.wrap = !kid(a, "wp:wrapTopAndBottom").isNull() ? 2 : !kid(a, "wp:wrapNone").isNull() ? (a.attribute("behindDoc") == "1" ? 3 : 4) : 1;
            p.z = int(qBound(qint64(-100000), qint64(a.attribute("relativeHeight").toLongLong()) - 251660000, qint64(100000)));
        }
        p.orig = run;
        {
            const QDomElement prop = drawing.elementsByTagName("wp:docPr").at(0).toElement();
            p.alt = prop.attribute("descr");
        }
        p.origSig = p.sig();
        static const QRegularExpression ref("\\br:(?:embed|id|link|dm|lo|qs|cs|pict)=\"([^\"]*)\"");
        for (auto it = ref.globalMatch(run); it.hasNext();) {
            const QString id = it.next().captured(1);
            p.origRefs += id + '=' + rels.value(id) + '\n';
        }
        out << b;
    }
    // Một <w:p> có thể sinh ra nhiều khối (ảnh, ngắt trang tách đoạn).
    QList<Block> paragraph(const QDomElement &p, bool inCell = false) {
        QList<Block> out;
        ParaFmt pf; pf.spacing = 1.0; pf.after = 0;
        pf.pAttrs = extAttrs(p);
        QString curSdt;
        CharFmt base; base.font = "Times New Roman"; base.size = 10;
        auto ppr = kid(p, "w:pPr");
        QString sid = val(kid(ppr, "w:pStyle"));
        if (sid.isEmpty()) sid = defStyle;
        pProps(defP, pf);
        rProps(defR, base);
        if (inCell) {  // kiểu bảng đứng dưới kiểu đoạn
            for (const QDomElement &e : std::as_const(cellP)) pProps(e, pf);
            for (const QDomElement &e : std::as_const(cellR)) rProps(e, base);
        }
        bool numberedAbove = false;
        for (auto &s : chain(sid)) {
            pProps(kid(s, "w:pPr"), pf);
            rProps(kid(s, "w:rPr"), base);
            const QDomElement id = kid(kid(kid(s, "w:pPr"), "w:numPr"), "w:numId");
            if (id.isNull()) continue;
            // kiểu con tắt đánh số của kiểu cha: lề treo đi theo số cũng bỏ (Word)
            const QDomElement own = kid(kid(s, "w:pPr"), "w:ind");
            if (val(id) == "0" && numberedAbove && !own.hasAttribute("w:hanging") && !own.hasAttribute("w:firstLine")) pf.firstLine = 0;
            numberedAbove = val(id) != "0";
        }
        for (int s = 0; s < StyleCount; s++) if (sid == styleId(s)) pf.style = s;
        int outline = -1;
        for (auto &s : chain(sid)) {
            auto o = kid(kid(s, "w:pPr"), "w:outlineLvl");
            if (!o.isNull()) outline = val(o).toInt();
        }
        if (pf.style == Normal && outline >= 0 && outline <= 3) pf.style = outline == 3 ? int(H4) : H1 + outline;
        if (sid.startsWith("TOC") && sid.size() == 4 && sid[3].isDigit()) pf.toc = qBound(1, sid.mid(3).toInt(), 3);
        if (sid == "TableofFigures") pf.toc = 1;
        if (!pf.toc)  // Word bản địa hoá đặt mã kiểu khác (TM1, Verzeichnis1...): nhận theo tên "toc n"
            for (auto &st : chain(sid)) {
                const QString name = val(kid(st, "w:name")).toLower();
                if (st.attribute("w:styleId") == sid && name.size() == 5 && name.startsWith("toc ") && name[4].isDigit())
                    pf.toc = qBound(1, name.mid(4).toInt(), 3);
            }
        pProps(ppr, pf);
        if (pf.list) {  // lề của danh sách: ghi trên đoạn thì theo đoạn; số do kiểu đặt thì lề của kiểu đó; không thì theo cấp số
            const QDomElement ind = kid(ppr, "w:ind");
            const ListLevel lvl = d.lists.contains(pf.numId) ? d.lists[pf.numId].levels.value(pf.level) : ListLevel();
            const double levelLeft = d.lists.contains(pf.numId) ? lvl.left : 36 * (pf.level + 1);
            double left = levelLeft, hang = 0;
            bool hung = false;  // đoạn (hay kiểu) tự khai lề treo hoặc thụt dòng đầu: đè lên cấp số
            auto take = [&](const QDomElement &e) {
                if (e.hasAttribute("w:left")) left = ::pt(e.attribute("w:left"));
                else if (e.hasAttribute("w:start")) left = ::pt(e.attribute("w:start"));
                if (e.hasAttribute("w:hanging")) { hang = ::pt(e.attribute("w:hanging")); hung = true; }
                else if (e.hasAttribute("w:firstLine")) { hang = -::pt(e.attribute("w:firstLine")); hung = true; }
            };
            if (kid(ppr, "w:numPr").isNull()) {
                bool numbered = false;
                for (auto &s : chain(sid)) {
                    numbered = numbered || !kid(kid(s, "w:pPr"), "w:numPr").isNull();
                    if (numbered) take(kid(kid(s, "w:pPr"), "w:ind"));
                }
            }
            take(ind);
            pf.indent = left - levelLeft;
            // âm: lề treo khác của cấp số; dương: số thụt vào như dòng đầu (0,001 = bỏ hẳn lề treo)
            pf.firstLine = hung && qAbs(hang - lvl.hanging) > 0.5 && (hang > 0 || !lvl.legacy) ? (hang > 0 ? -hang : qMax(0.001, -hang)) : 0;
        }
        {
            const QDomElement mr = kid(ppr, "w:rPr");
            for (const char *tag : {"w:ins", "w:del", "w:moveTo", "w:moveFrom"}) {
                const QDomElement e = kid(mr, tag);
                if (!e.isNull()) pf.markRev = revString(e.tagName() == "w:del" || e.tagName() == "w:moveFrom", e);
            }
        }
        pf.pStyle = val(kid(ppr, "w:pStyle"));
        pf.pStyleKind = pf.style;
        for (auto e = ppr.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            static const QSet<QString> mine{"w:pStyle", "w:numPr", "w:pBdr", "w:shd", "w:spacing", "w:ind", "w:jc", "w:rPr", "w:pageBreakBefore"};
            if (e.tagName() == "w:sectPr") pf.sect = xmlOf(e);
            else if (!mine.contains(e.tagName()) || (e.tagName() == "w:pageBreakBefore" && (inCell || !on(e)))) pf.pExtra += xmlOf(e);
        }
        pf.orig = paraOrig(pf, ppr);
        if ((pf.border || !pf.bdr.isEmpty()) && kid(ppr, "w:pBdr").isNull()) if (!pf.bdr.startsWith("style")) pf.bdr.prepend("style");  // viền đến từ kiểu: không chép thẳng vào đoạn, nhưng giữ độ dày, khoảng cách để dàn trang
        CharFmt mark = base;
        mark.rExtra.clear();
        rProps(kid(ppr, "w:rPr"), mark);
        mark.orig = charOrig(mark, kid(ppr, "w:rPr"));
        Para cur; cur.pf = pf; cur.endFmt = d.intern(mark);
        bool hadOther = false;
        const QString sect = cur.pf.sect;  // ngắt phần thuộc đoạn cuối, không lặp khi đoạn bị tách
        cur.pf.sect.clear();
        int openBreak = -1;  // ngắt trang/cột vừa thêm, chờ xem đoạn còn chữ phía sau không
        auto flush = [&](bool force) {
            if (force || !cur.text.isEmpty()) {
                Block b; b.para = cur; out << b;
                if (openBreak >= 0 && openBreak == out.size() - 2) out[openBreak].join |= 2;
                openBreak = -1;
            }
            cur.text.clear(); cur.fmt.clear(); cur.touch();
        };
        auto lineBreak = [&](bool column) {
            const bool after = !cur.text.isEmpty();
            flush(false);
            Block b; b.kind = Block::Break; b.column = column; b.join = after ? 1 : 0; b.para.pf = cur.pf; b.para.endFmt = cur.endFmt;
            out << b;
            openBreak = out.size() - 1;
        };
        {  // đoạn khai thì theo đoạn, không thì theo chuỗi kiểu
            const QDomElement own = kid(ppr, "w:pageBreakBefore");
            bool fromStyle = false;
            if (own.isNull())
                for (auto &s : chain(sid)) {
                    const QDomElement e = kid(kid(s, "w:pPr"), "w:pageBreakBefore");
                    if (!e.isNull()) fromStyle = on(e);
                }
            if (!inCell && (fromStyle || (!own.isNull() && on(own)))) {
                Block b; b.kind = Block::Break; b.pbb = true; b.pbbStyle = fromStyle; out << b;
            }
        }
        // phần tử giữ nguyên: một ký tự ẩn (hoặc chữ hiển thị) mang XML gốc
        QString curRev;
        auto keep = [&](const QString &xml, const QString &show, CharFmt c) {
            c.raw = xml;
            c.sdt = curSdt;
            c.rev = curRev;
            if (!xml.startsWith("<w:r>") && !xml.startsWith("<w:r ")) c.link.clear();  // đoạn chữ (dấu trường...) trong liên kết thì ở lại trong đó
            c.comment = openComment;
            // hai phần giữ nguyên giống hệt nhau đứng liền (hai ký hiệu ✓✓): phải khác định dạng, không thì lúc ghi bị coi là một
            if (!show.isEmpty() && !cur.fmt.isEmpty() && d.formats[cur.fmt.last()].raw == xml) {
                const qsizetype at = xml.lastIndexOf(QLatin1String("</"));
                c.raw.insert(at < 0 ? xml.size() : at, QLatin1String("<!--tv:2-->"));
            }
            cur.insert(cur.len(), show.isEmpty() ? QString(TOKEN) : show, d.intern(c));
        };
        // dấu trang bao trọn cả đoạn: chỉ cần nhớ tên, lúc ghi tự tạo lại
        QSet<QString> whole;
        {
            auto first = ppr.isNull() ? p.firstChildElement() : ppr.nextSiblingElement();
            auto last = p.lastChildElement();
            if (first.tagName() == "w:bookmarkStart" && last.tagName() == "w:bookmarkEnd" && first.attribute("w:id") == last.attribute("w:id") &&
                first.attribute("w:name") != "_GoBack") {
                cur.pf.bookmark = first.attribute("w:name");
                whole << first.attribute("w:id");
            }
        }
        bool textless = true;  // đoạn không có chữ nào ngoài hình
        int inlineDrawings = 0;  // nhiều hình cùng dòng thì phải giữ trong dòng, tách ra sẽ xếp chồng dọc
        {
            std::function<void(const QDomElement &)> scan = [&](const QDomElement &e) {
                for (auto c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
                    const QString t = c.tagName();
                    if (t == "w:t") textless = textless && c.text().trimmed().isEmpty();
                    else if (t == "w:drawing") inlineDrawings++;
                    else if (t == "w:pict" || t == "w:object") inlineDrawings++;
                    else if (t == "mc:AlternateContent") {  // chỉ đếm hộp chữ cùng dòng: hai hộp đứng cạnh nhau không được xếp chồng
                        for (auto d = kid(c, "mc:Choice").firstChildElement("w:drawing"); !d.isNull(); d = d.nextSiblingElement("w:drawing"))
                            if (!kid(d, "wp:inline").isNull() && !d.elementsByTagName("wps:txbx").isEmpty()) inlineDrawings++;
                    }
                    else if (t == "w:r" || t == "w:hyperlink" || t == "w:ins" || t == "w:smartTag" || t == "w:sdt" || t == "w:sdtContent" || t == "w:fldSimple") scan(c);
                }
            };
            scan(p);
        }
        QString curLink;  // thuộc tính khác của w:hyperlink đang mở
        bool inCode = false;  // đang ở phần mã của trường (giữa begin và separate)
        QVector<bool> codes;  // trường lồng nhau: mỗi lớp còn đang ở phần mã hay đã sang kết quả
        std::function<void(const QDomElement &, const QString &)> walk = [&](const QDomElement &parent, const QString &link) {
            for (auto e = parent.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
                QString t = e.tagName();
                if (t == "w:r") {
                    for (auto in = e.firstChildElement("w:r"); !in.isNull(); in = e.firstChildElement("w:r")) {
                        for (auto g = in.firstChildElement(); !g.isNull();) {
                            const auto next = g.nextSiblingElement();
                            if (g.tagName() != "w:rPr") e.insertBefore(g, in);
                            g = next;
                        }
                        e.removeChild(in);
                    }
                    auto rpr = kid(e, "w:rPr");
                    CharFmt c = base;
                    for (auto &s : chain(val(kid(rpr, "w:rStyle")))) rProps(kid(s, "w:rPr"), c);
                    c.rExtra.clear();  // chỉ giữ thuộc tính ghi trực tiếp trên đoạn chữ
                    rProps(rpr, c);
                    c.orig = charOrig(c, rpr);
                    c.link = link;
                    c.fileLink = !link.isEmpty();
                    c.hAttrs = link.isEmpty() ? QString() : curLink;
                    c.comment = openComment;
                    c.rAttrs = extAttrs(e);
                    c.sdt = curSdt;
                    c.rev = curRev;
                    int f = d.intern(c);
                    const QString head = "<w:r" + c.rAttrs + ">" + (rpr.isNull() ? QString() : xmlOf(rpr));
                    for (auto x = e.firstChildElement(); !x.isNull(); x = x.nextSiblingElement()) {
                        QString n = x.tagName();
                        if (n == "w:rPr" || n == "w:lastRenderedPageBreak") continue;
                        if (n == "w:fldChar") {
                            const QString kind = x.attribute("w:fldCharType");
                            if (kind == "begin") codes.append(true);
                            else if (kind == "separate" && !codes.isEmpty()) codes.last() = false;
                            else if (kind == "end" && !codes.isEmpty()) codes.removeLast();
                            inCode = codes.contains(true);
                        }
                        else if (inCode && (n == "w:br" || n == "w:cr" || n == "w:tab")) {  // nằm trong mã trường: giữ, không hiện
                            keep(head + xmlOf(x) + "</w:r>", QString(), c);
                            continue;
                        }
                        if (n == "w:commentReference") {
                            if (!rangedComments.contains(x.attribute("w:id"))) keep(head + xmlOf(x) + "</w:r>", QString(), c);
                            continue;
                        }
                        if (n == "w:t" || n == "w:delText") {
                            QString s = x.text();
                            // không ghi xml:space="preserve": Word bỏ dấu cách ở đầu và cuối
                            if (x.attribute("xml:space") != "preserve" && x.ownerDocument().documentElement().attribute("xml:space") != "preserve") {
                                auto blank = [](QChar c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
                                int a = 0, z = s.size();
                                while (a < z && blank(s[a])) a++;
                                while (z > a && blank(s[z - 1])) z--;
                                s = s.mid(a, z - a);
                            }
                            // ký tự U+2028/2029 nằm trong chữ: Word không xuống dòng (xuống dòng thật là w:br)
                            cur.insert(cur.len(), s.replace(QChar(0x2028), QChar(0x200B)).replace(QChar(0x2029), QChar(0x200B)), f);
                        }
                        else if (n == "w:ptab") {  // tab căn theo lề (đầu/cuối trang): giữ nguyên thẻ, hiện như một tab có điểm dừng tương ứng
                            const QString al = x.attribute("w:alignment");
                            if (al == "center" || al == "right") {
                                // lúc đọc đoạn chưa biết khổ giấy: lấy từ sectPr đầu tiên của tệp
                                if (ptabWidth == 0) {  // quét cả tệp chỉ một lần: tệp dài có hàng nghìn tab loại này
                                    ptabWidth = -1;
                                    if (const auto sects = docX.elementsByTagName("w:sectPr"); !sects.isEmpty()) {
                                        const QDomElement sp = sects.at(0).toElement(), size = kid(sp, "w:pgSz"), mar = kid(sp, "w:pgMar");
                                        ptabWidth = (size.attribute("w:w").toDouble() - mar.attribute("w:left").toDouble() - mar.attribute("w:right").toDouble()) / 20;
                                    }
                                }
                                const double width = !inHf && ptabWidth > 36 ? ptabWidth : d.page.textW();
                                const bool inner = x.attribute("w:relativeTo") == "indent";
                                const double from = inner ? cur.pf.indent : 0, to = width - (inner ? cur.pf.indentRight : 0);
                                const double at = al == "center" ? (from + to) / 2 : to;
                                QStringList stops = cur.pf.tabs.split(';', Qt::SkipEmptyParts);
                                stops.removeIf([&](const QString &old) { return qAbs(old.section(',', 0, 0).toDouble() - at) < 24; });
                                stops << QString("%1,%2,%3").arg(at).arg(al, x.attribute("w:leader", "none"));
                                std::sort(stops.begin(), stops.end(), [](const QString &a, const QString &b) { return a.section(',', 0, 0).toDouble() < b.section(',', 0, 0).toDouble(); });
                                cur.pf.tabs = stops.join(';');
                            }
                            keep(head + xmlOf(x) + "</w:r>", "\t", c);
                        }
                        else if (n == "w:tab") cur.insert(cur.len(), "\t", f);
                        else if (n == "w:noBreakHyphen") cur.insert(cur.len(), QString(QChar(0x2011)), f);
                        else if (n == "w:softHyphen") cur.insert(cur.len(), QString(QChar(0x00AD)), f);
                        else if (n == "w:br" && inCell && x.hasAttribute("w:type") && x.attribute("w:type") != "textWrapping") {
                            keep(head + xmlOf(x) + "</w:r>", QString(QChar(0x200B)), c);  // ngắt trang/cột trong ô bảng: giữ, không hiện
                        }
                        else if (n == "w:br" && x.attribute("w:type") == "page") {
                            lineBreak(false); hadOther = true;
                        } else if (n == "w:br" && x.attribute("w:type") == "column") {
                            lineBreak(true); hadOther = true;
                        } else if (n == "w:br" || n == "w:cr") cur.insert(cur.len(), QString(QChar::LineSeparator), f);
                        else if (n == "w:drawing" || n == "mc:AlternateContent") {
                            QDomElement dr = n == "w:drawing" ? x : kid(kid(x, "mc:Choice"), "w:drawing");
                            if (n == "mc:AlternateContent" && kid(x, "mc:Choice").attribute("Requires").startsWith("cx")) {  // biểu đồ kiểu 2014: chưa vẽ được, lấy ảnh dự phòng
                                const QDomElement spare = kid(kid(x, "mc:Fallback"), "w:drawing");
                                if (!spare.isNull() && !spare.elementsByTagName("a:blip").isEmpty()) dr = spare;
                            }
                            const bool known = !dr.isNull() && (!dr.elementsByTagName("a:blip").isEmpty() || !dr.elementsByTagName("wps:wsp").isEmpty()) &&
                                               dr.elementsByTagName("wpg:wgp").isEmpty();
                            const bool anchored = !dr.isNull() && !dr.elementsByTagName("wp:anchor").isEmpty();
                            collectImages(dr);
                            const bool floatingGraphic = anchored && !inCell && canDrawGraphic(dr);
                            // hình nằm giữa câu chữ thì giữ trong dòng, không tách đoạn
                            // đầu/chân trang: hình được phím Tab đẩy sang giữa hoặc phải phải nằm trong dòng mới giữ đúng chỗ
                            const bool tabbed = inHf && !anchored && pf.align == 0 && cur.text.contains('\t');
                            if (!floatingGraphic && (!known || inCell || tabbed || (!anchored && (!textless || inlineDrawings > 1 || pf.pExtra.contains(QLatin1String("<w:framePr ")) ||
                                                            // hình nằm trong kết quả một trường (INCLUDEPICTURE...): tách riêng sẽ đẻ thêm hai dòng trống
                                                            !p.elementsByTagName("w:fldChar").isEmpty())))) {
                                keep(head + xmlOf(x) + "</w:r>", QString(QChar(0x25A3)), c);
                                continue;
                            }
                            if (!anchored) {
                                if (cur.text.trimmed().isEmpty()) { cur.text.clear(); cur.fmt.clear(); }  // khoảng trắng quanh hình đứng riêng
                                flush(false);
                            }
                            const int before = out.size();
                            picture(dr, out, pf.align, head + xmlOf(x) + "</w:r>");
                            for (int k = before; k < out.size(); k++) if (out[k].kind == Block::Image) { out[k].para.pf = cur.pf; out[k].para.endFmt = cur.endFmt; }
                            if (out.size() == before) keep(head + xmlOf(x) + "</w:r>", QString(QChar(0x25A3)), c);
                            else if (!anchored) hadOther = true;
                        }
                        else if (n == "w:footnoteReference") {
                            CharFmt r = c; r.vert = 1;
                            keep(head + xmlOf(x) + "</w:r>", "1", r);
                        } else if (n == "w:endnoteReference") {
                            CharFmt r = c; r.vert = 1;
                            keep(head + xmlOf(x) + "</w:r>", "*", r);
                        } else if (n == "w:sym") {
                            bool ok = false;
                            const uint code = x.attribute("w:char").toUInt(&ok, 16);
                            const QString font = x.attribute("w:font");
                            QString shown = ok && code ? symbolText(font, code) : QString(QChar(0x25A1));
                            if (ok && !isSymbolFont(font) && code >= 0xF000 && code <= 0xF0FF) shown = QString(QChar(0x25A1));
                            keep(head + xmlOf(x) + "</w:r>", shown, c);
                        }
                        else if (n == "w:pict" && !x.elementsByTagName("v:rect").isEmpty() && x.elementsByTagName("v:rect").at(0).toElement().attribute("o:hr") == "t") {
                            cur.pf.hr = true;
                            keep(head + xmlOf(x) + "</w:r>", QString(), c);
                        } else if (n == "w:object" || n == "w:pict") {
                            const auto datas = x.elementsByTagName("v:imagedata");
                            for (int k = 0; k < datas.size(); k++) {
                                const QDomElement v = datas.at(k).toElement();
                                const QString id = v.attribute("r:id", v.attribute("o:relid")), target = rels.value(id);
                                if (target.isEmpty()) continue;
                                const QImage img = decodeImage(z.value(target.startsWith('/') ? target.mid(1) : "word/" + target));
                                if (!img.isNull()) d.inlineImages.insert(id, img);
                            }
                            collectImages(x);
                            const int before = out.size();
                            if (!inCell && n == "w:pict" && floatingVml(x, out, head + xmlOf(x) + "</w:r>")) {
                                for (int k = before; k < out.size(); k++) { out[k].para.pf = cur.pf; out[k].para.endFmt = cur.endFmt; }
                                continue;
                            }
                            // hình VML không có gì để vẽ (khung trống, đường dẫn riêng): giữ, không hiện ô ▣
                            VmlBox box;
                            const bool nothing = n == "w:pict" && x.elementsByTagName("v:imagedata").isEmpty() && !vmlBox(x, box);
                            keep(head + xmlOf(x) + "</w:r>", nothing ? QString() : QString(QChar(0x25A3)), c);
                        }
                        else keep(head + xmlOf(x) + "</w:r>", QString(), c);  // fldChar, instrText, ...
                    }
                } else if (t == "w:hyperlink") {
                    QString l = e.hasAttribute("r:id") ? rels.value(e.attribute("r:id"))
                              : e.hasAttribute("w:anchor") ? "#" + e.attribute("w:anchor") : QString();
                    const auto map = e.attributes();
                    curLink.clear();
                    for (int k = 0; k < map.size(); k++) {
                        const QDomAttr a = map.item(k).toAttr();
                        if (a.name() != "r:id" && (a.name() != "w:anchor" || e.hasAttribute("r:id"))) curLink += " " + a.name() + "=\"" + esc(a.value()) + "\"";
                    }
                    walk(e, l);
                    curLink.clear();
                } else if (t == "w:smartTag" && (curSdt.isEmpty() || curSdt.section(QChar(1), 1).startsWith("<w:smartTag"))) {
                    const QString outer = curSdt;
                    QString head = xmlOf(e.cloneNode(false).toElement()).trimmed();
                    if (head.endsWith("/>")) head.replace(head.size() - 2, 2, ">");
                    const QDomElement pr = kid(e, "w:smartTagPr");
                    curSdt = QString::number(++sdts) + QChar(1) + outer.section(QChar(1), 1) + head + (pr.isNull() ? QString() : xmlOf(pr));
                    walk(e, link);
                    curSdt = outer;
                } else if (t == "w:smartTag" || t == "w:dir" || t == "w:bdo") walk(e, link);
                else if (t == "w:ins" || t == "w:moveTo" || t == "w:del" || t == "w:moveFrom") {
                    const QString outer = curRev;
                    const bool del = t == "w:del" || t == "w:moveFrom";
                    curRev = revString(del, e);
                    if (del && outer.startsWith('i')) curRev += QChar(2) + outer;
                    walk(e, link);
                    curRev = outer;
                }
                else if (t == "w:fldSimple") {
                    const QString r = "<w:r><w:fldChar w:fldCharType=\"%1\"/></w:r>";
                    keep(r.arg("begin"), QString(), base);
                    keep("<w:r><w:instrText xml:space=\"preserve\">" + esc(e.attribute("w:instr")) + "</w:instrText></w:r>", QString(), base);
                    keep(r.arg("separate"), QString(), base);
                    walk(e, link);
                    keep(r.arg("end"), QString(), base);
                }
                else if (t == "w:commentRangeStart") {
                    auto next = e.nextSiblingElement();
                    while (next.tagName() == "w:proofErr") next = next.nextSiblingElement();
                    if (next.tagName() == "w:commentRangeEnd" && next.attribute("w:id") == e.attribute("w:id")) continue;  // vùng rỗng: chỉ giữ dấu tham chiếu
                    openComment = commentIds.value(e.attribute("w:id"));
                    rangedComments << e.attribute("w:id");
                    if (openComment) {
                        for (int other : std::as_const(openComments)) sharedComments << qMakePair(other, openComment);
                        openComments << openComment;
                    }
                }
                else if (t == "w:commentRangeEnd") {
                    openComments.removeAll(commentIds.value(e.attribute("w:id")));
                    openComment = openComments.value(openComments.size() - 1);
                }
                else if (t == "w:sdt") {
                    const QString outer = curSdt;
                    curSdt = QString::number(++sdts) + QChar(1) + sdtHead(e);
                    walk(kid(e, "w:sdtContent"), link);
                    curSdt = outer;
                }
                else if (t == "w:bookmarkStart" || t == "w:bookmarkEnd") {
                    if (e.attribute("w:name") == "_GoBack") whole << e.attribute("w:id");  // bỏ cả đầu lẫn cuối
                    if (whole.contains(e.attribute("w:id"))) continue;
                    if (t == "w:bookmarkStart" && cur.pf.bookmark.isEmpty()) cur.pf.bookmark = e.attribute("w:name");  // không đè dấu trang bao cả đoạn
                    keep(xmlOf(e), QString(), base);
                } else if (t == "m:oMath" || t == "m:oMathPara") {
                    QString text;
                    auto ts = e.elementsByTagName("m:t");
                    for (int j = 0; j < ts.size(); j++) text += ts.at(j).toElement().text();
                    CharFmt m = base; m.italic = true;
                    keep(xmlOf(e), text.isEmpty() ? QString(QChar(0x2211)) : text, m);
                } else if (t != "w:pPr" && t != "w:proofErr" && t != "w:smartTagPr") keep(xmlOf(e), QString(), base);
            }
        };
        walk(p, QString());
        cur.pf.sect = sect;
        if (hadOther && sect.isEmpty() && openBreak < 0 && cur.text.trimmed().isEmpty()) { cur.text.clear(); cur.fmt.clear(); }
        flush(!hadOther || !sect.isEmpty());
        return out;
    }
    struct TableStyle {
        QList<QDomElement> p, r;                        // chung cả bảng
        QHash<QString, QList<QDomElement>> condP, condR;  // firstRow, lastRow, firstCol, band1Horz
        bool firstRow = false, lastRow = false, firstCol = false, hband = false;
        TableLook look;
        void cell(int row, int rows, int col, QList<QDomElement> &outP, QList<QDomElement> &outR) const {
            outP = p; outR = r;
            QStringList keys;
            if (hband && !(firstRow && row == 0) && (row - (firstRow ? 1 : 0)) % 2 == 0) keys << "band1Horz";
            if (firstCol && col == 0) keys << "firstCol";
            if (firstRow && row == 0) keys << "firstRow";
            if (lastRow && row == rows - 1) keys << "lastRow";
            for (const QString &k : keys) { outP += condP.value(k); outR += condR.value(k); }
        }
    };
    static QRgb borderColorOf(const QDomElement &e) { const QRgb c = rgb(e.attribute("w:color")); return c ? c : 0xff000000u; }
    void readBorders(const QDomElement &borders, TableLook &look) {
        if (borders.isNull()) return;
        const QPair<const char *, int> sides[] = {{"w:top", 1}, {"w:bottom", 2}, {"w:left", 4}, {"w:right", 8}, {"w:start", 4}, {"w:end", 8}, {"w:insideH", 16}, {"w:insideV", 32}};
        for (const auto &s : sides) {
            const QDomElement e = kid(borders, s.first);
            if (e.isNull()) continue;
            if (val(e) == "none" || val(e) == "nil") { look.lines &= ~s.second; continue; }
            look.lines |= s.second;
            look.line = borderColorOf(e);
            look.lineW = qBound(0.25, e.attribute("w:sz", "4").toDouble() / 8, 6.0);
            const int at = qCountTrailingZeroBits(uint(s.second));
            look.sideW[at] = look.lineW;
            look.sideC[at] = look.line;
            auto mark = [&](int &set, bool on) { set = on ? set | s.second : set & ~s.second; };
            mark(look.doubles, val(e) == "double");
            mark(look.dashed, val(e).startsWith("dash") || val(e).startsWith("dotDash"));
            mark(look.dotted, val(e) == "dotted");
        }
    }
    TableStyle tableStyle(const QDomElement &tblPr) {
        TableStyle out;
        out.look.known = true;
        out.look.lines = 0;
        const QDomElement lk = kid(tblPr, "w:tblLook");
        const uint bits = lk.attribute("w:val", "04A0").toUInt(nullptr, 16);
        auto flag = [&](const char *name, uint bit) { return lk.hasAttribute(name) ? lk.attribute(name) != "0" : (bits & bit) != 0; };
        out.firstRow = flag("w:firstRow", 0x20);
        out.lastRow = flag("w:lastRow", 0x40);
        out.firstCol = flag("w:firstColumn", 0x80);
        out.hband = !flag("w:noHBand", 0x200);
        out.look.header = out.firstRow;
        auto fillOf = [](const QDomElement &tcPr) { return shadeOf(kid(tcPr, "w:shd")); };
        for (auto &s : chain(val(kid(tblPr, "w:tblStyle")))) {
            if (!kid(s, "w:pPr").isNull()) out.p << kid(s, "w:pPr");
            if (!kid(s, "w:rPr").isNull()) out.r << kid(s, "w:rPr");
            readBorders(kid(kid(s, "w:tblPr"), "w:tblBorders"), out.look);
            {
                const QDomElement mar = kid(kid(s, "w:tblPr"), "w:tblCellMar");
                const char *sides[][2] = {{"w:top", "w:top"}, {"w:bottom", "w:bottom"}, {"w:left", "w:start"}, {"w:right", "w:end"}};
                for (int i = 0; i < 4; i++) {
                    QDomElement e = kid(mar, sides[i][0]);
                    if (e.isNull()) e = kid(mar, sides[i][1]);
                    if (!e.isNull() && e.attribute("w:type", "dxa") == "dxa")
                        out.look.mar[i] = float(qBound(0.0, e.attribute("w:w").toDouble() / 20, 72.0));
                }
            }
            if (fillOf(kid(s, "w:tcPr"))) out.look.fill = fillOf(kid(s, "w:tcPr"));
            if (const QString v = val(kid(kid(s, "w:tcPr"), "w:vAlign")); !v.isEmpty()) out.look.valign = v == "center" ? 1 : v == "bottom" ? 2 : 0;
            for (auto c = kid(s, "w:tblStylePr"); !c.isNull(); c = c.nextSiblingElement("w:tblStylePr")) {
                const QString type = c.attribute("w:type");
                if (!kid(c, "w:pPr").isNull()) out.condP[type] << kid(c, "w:pPr");
                if (!kid(c, "w:rPr").isNull()) out.condR[type] << kid(c, "w:rPr");
                const QRgb fill = fillOf(kid(c, "w:tcPr"));
                if (type == "firstRow" && out.firstRow) {
                    if (fill) out.look.firstRow = fill;
                    const QDomElement b = kid(kid(kid(c, "w:tcPr"), "w:tcBorders"), "w:bottom");
                    if (!b.isNull() && val(b) != "nil" && val(b) != "none") { out.look.headLine = borderColorOf(b); out.look.headW = qBound(0.25, b.attribute("w:sz", "4").toDouble() / 8, 6.0); }
                } else if (type == "lastRow" && out.lastRow && fill) out.look.lastRow = fill;
                else if (type == "firstCol" && out.firstCol && fill) out.look.firstCol = fill;
                else if (type == "band1Horz" && out.hband) {
                    if (fill) out.look.band = fill;
                    const QDomElement borders = kid(kid(c, "w:tcPr"), "w:tcBorders");
                    for (int i = 0; i < 2; i++) {
                        const QDomElement b = kid(borders, i ? "w:bottom" : "w:top");
                        if (b.isNull()) continue;
                        if (val(b) == "nil" || val(b) == "none") { out.look.bandEdges &= ~(1 << i); continue; }
                        out.look.bandEdges |= 1 << i;
                        out.look.bandLine = borderColorOf(b);
                        out.look.bandEdgeW = float(qBound(0.25, b.attribute("w:sz", "4").toDouble() / 8, 6.0));
                    }
                }
            }
        }
        readBorders(kid(tblPr, "w:tblBorders"), out.look);
        return out;
    }
    void table(const QDomElement &t) {
        Block b; b.kind = Block::Table;
        struct Cell { Para p; int span = 1, vm = 0; QString extra; };
        QList<QList<Cell>> rows;
        const auto trs = children(t, {"w:tr"});
        const TableStyle ts = tableStyle(kid(t, "w:tblPr"));
        QVector<QDomElement> wrapIds;
        b.look = ts.look;
        int rowNo = -1;
        // dấu trang, vùng ghi chú... nằm thẳng trong w:tbl, w:tr, w:tc: chuyển vào đoạn của ô kế bên để viết lại bảng không làm mất
        QVector<QPair<QDomElement, QPair<QStringList, QStringList>>> cellMarks;  // theo thứ tự ô trong tệp
        qsizetype markAt = 0;
        {
            static const QStringList ranges = {"w:bookmarkStart", "w:bookmarkEnd", "w:commentRangeStart", "w:commentRangeEnd", "w:permStart",
                                               "w:permEnd", "w:moveFromRangeStart", "w:moveFromRangeEnd", "w:moveToRangeStart", "w:moveToRangeEnd"};
            QStringList held;
            bool inCellNow = false, seenPara = false;
            std::function<void(const QDomElement &)> scan = [&](const QDomElement &e) {
                for (auto c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
                    const QString t = c.tagName();
                    if (ranges.contains(t)) {
                        if (!inCellNow) held << xmlOf(c);
                        else (seenPara ? cellMarks.last().second.second : cellMarks.last().second.first) << xmlOf(c);
                    } else if (t == "w:tc") {
                        cellMarks.append({c, {held, {}}});
                        held.clear();
                        inCellNow = true; seenPara = false;
                        scan(c);
                        inCellNow = false;
                    } else if (t == "w:p" || t == "w:tbl") seenPara = true;
                    else if (t == "w:tr" || t == "w:sdt" || t == "w:sdtContent" || t == "w:customXml") scan(c);
                }
            };
            scan(t);
            if (!held.isEmpty() && !cellMarks.isEmpty()) cellMarks.last().second.second << held;
        }
        for (const auto &[tr, rowSdt] : trs) {
            ++rowNo;
            QList<Cell> row;
            // hàng bắt đầu muộn hoặc kết thúc sớm: ô đệm không viền giữ đúng cột
            auto pad = [&](const char *tag) {
                const int n = qBound(0, val(kid(kid(tr, "w:trPr"), tag)).toInt(), 60);
                if (!n) return;
                Cell cell; cell.span = n; cell.extra = "<tv:pad/>";
                row << cell;
                for (int i = 1; i < n; i++) { Cell hidden; hidden.span = 0; row << hidden; }
            };
            pad("w:gridBefore");
            for (const auto &[tc, cellSdt] : children(tr, {"w:tc"})) {
                auto tcpr = kid(tc, "w:tcPr");
                Cell cell; bool first = true, nested = false;
                ts.cell(rowNo, int(trs.size()), row.size(), cellP, cellR);
                for (const auto &[e, inner] : children(tc, {"w:p", "w:tbl"})) {
                    if (e.tagName() == "w:p") {
                        for (Block x : paragraph(e, true)) {
                            if (x.kind != Block::Text) continue;
                            if (!inner.isNull()) {  // ô điều khiển cấp khối trong ô bảng: chuyển thành loại trong dòng
                                const QString sdt = QString::number(++sdts) + QChar(1) + sdtHead(inner);
                                for (int &f : x.para.fmt) {
                                    CharFmt c = d.formats[f];
                                    if (c.sdt.isEmpty()) c.sdt = sdt;
                                    f = d.intern(c);
                                }
                            }
                            if (first) { cell.p = x.para; first = false; }
                            else if (nested) {
                                // đoạn ngay sau bảng lồng: nếu ô mở đầu bằng bảng thì nó là đoạn chính của ô; nếu không,
                                // thuộc tính đoạn của nó đi kèm thẻ <w:p> mở lại sau bảng
                                if (cell.p.len() == 1 && d.formats[cell.p.fmt[0]].raw.startsWith(TABLE_FIRST)) cell.p.pf = x.para.pf;
                                else if (const QDomElement ppr = kid(e, "w:pPr"); !ppr.isNull()) {
                                    CharFmt c = d.formats[cell.p.fmt.last()];
                                    if (c.raw.endsWith("<w:p>")) {
                                        c.raw += xmlOf(ppr);
                                        cell.p.fmt.last() = d.intern(c);
                                    }
                                }
                                cell.p.append(x.para);
                                cell.p.endFmt = x.para.endFmt;
                                nested = false;
                            }
                            else {  // đoạn tiếp theo trong ô: nhớ định dạng riêng của nó ở ký tự ngắt đoạn
                                CharFmt mark = d.formats[cell.p.endFmt];
                                d.cellParas << x.para.pf;
                                mark.cellPara = d.cellParas.size();
                                cell.p.insert(cell.p.len(), QString(PARA_SEP), d.intern(mark));
                                cell.p.append(x.para);
                                cell.p.endFmt = x.para.endFmt;
                            }
                        }
                    } else if (e.tagName() == "w:tbl") {  // bảng lồng: giữ nguyên
                        CharFmt c; c.raw = (first ? QString(TABLE_FIRST) : QStringLiteral("</w:p>")) + xmlOf(e) + "<w:p>";
                        cell.p.insert(cell.p.len(), QString(QChar(0x25A3)), d.intern(c));
                        first = false;
                        nested = true;  // đoạn ngay sau bảng lồng nối thẳng, không thêm ngắt dòng
                    }
                }
                for (auto e = tcpr.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
                    if (e.tagName() == "w:gridSpan") cell.span = qBound(1, val(e).toInt(), 60);
                    else if (e.tagName() == "w:vMerge") cell.vm = val(e) == "restart" ? 1 : 2;
                    else cell.extra += xmlOf(e);
                }
                QPair<QStringList, QStringList> marks;
                for (qsizetype i = markAt; i < cellMarks.size(); i++)
                    if (cellMarks[i].first == tc) { marks = cellMarks[i].second; markAt = i + 1; break; }
                if (!marks.first.isEmpty() || !marks.second.isEmpty()) {
                    auto token = [&](const QString &xml) {
                        CharFmt c = d.formats[cell.p.endFmt];
                        c.raw = xml; c.cellPara = 0; c.sdt.clear(); c.link.clear();
                        return d.intern(c);
                    };
                    int at = cell.p.len() && d.formats[cell.p.fmt[0]].raw.startsWith(TABLE_FIRST) ? -1 : 0;
                    for (const QString &x : marks.first) {
                        cell.p.insert(at < 0 ? cell.p.len() : at, QString(TOKEN), token(x));
                        if (at >= 0) at++;
                    }
                    for (const QString &x : marks.second) cell.p.insert(cell.p.len(), QString(TOKEN), token(x));
                }
                cell.extra += wrapMarks(tc, tr, wrapIds);
                row << cell;
                for (int i = 1; i < cell.span; i++) { Cell hidden; hidden.span = 0; row << hidden; }
            }
            pad("w:gridAfter");
            rows << row;
            auto trpr = kid(tr, "w:trPr"), trex = kid(tr, "w:tblPrEx");
            b.trPr << extAttrs(tr) + QChar(1) + (trex.isNull() ? QString() : xmlOf(trex)) + (trpr.isNull() ? QString() : xmlOf(trpr)) + wrapMarks(tr, t, wrapIds);
        }
        cellP.clear();
        cellR.clear();
        b.rows = rows.size();
        for (auto &r : rows) b.cols = qMax(b.cols, int(r.size()));
        if (!b.rows || !b.cols) return;
        for (auto &r : rows) {
            while (r.size() < b.cols) { Cell empty; empty.extra = "<tv:pad/>"; r << empty; }
            for (auto &c : r) { b.cells << c.p; b.span << c.span; b.vm << c.vm; b.tcExtra << c.extra; }
        }
        auto pr = kid(t, "w:tblPr");
        if (!pr.isNull()) b.tblPr = xmlOf(pr);
        double sum = 0;
        for (auto g = kid(kid(t, "w:tblGrid"), "w:gridCol"); !g.isNull(); g = g.nextSiblingElement("w:gridCol")) {
            b.colFrac << qMax(1.0, g.attribute("w:w").toDouble()); sum += b.colFrac.last();
        }
        if (b.colFrac.size() != b.cols) { b.colFrac = QVector<double>(b.cols, 1.0); sum = b.cols; }
        else if (sum > 1440) b.gridW = sum / 20;
        else if (sum > 300) {
            // bảng hẹp thật (lưới khớp bề rộng ghi ở từng ô của hàng đầu); lưới tí hon không khớp là lưới giả, bỏ qua
            double cells = 0;
            for (auto c = kid(kid(t, "w:tr"), "w:tc"); !c.isNull(); c = c.nextSiblingElement("w:tc")) {
                const auto w = kid(kid(c, "w:tcPr"), "w:tcW");
                if (w.attribute("w:type") == "dxa") cells += w.attribute("w:w").toDouble();
            }
            if (std::abs(cells - sum) < sum * 0.05) b.gridW = sum / 20;
        }
        for (double &f : b.colFrac) f /= sum;
        if (const QDomElement grid = kid(t, "w:tblGrid"); !grid.isNull()) b.gridXml = xmlOf(grid);
        b.gridFrac = b.colFrac;
        d.blocks << b;
    }
    int groups = 0, sdts = 0;
    // gắn XML gốc cho các khối sinh ra từ một phần tử của thân văn bản
    void tag(int from, const QString &raw) {
        groups++;
        for (int i = from; i < d.blocks.size(); i++) {
            d.blocks[i].group = groups;
            d.blocks[i].groupSize = d.blocks.size() - from;
            d.blocks[i].raw = i == from ? raw : QString("-");
        }
    }
    void body(const QDomElement &parent, bool top = true) {
        QString capText, capXml, pending, held;  // held: phần tử ngoài chuẩn w: chờ gắn vào khối kế tiếp
        int capLines = 0, capFmt = -1;
        for (auto e = parent.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            QString t = e.tagName();
            const int before = d.blocks.size();
            if (t == "w:sectPr") continue;
            const QDomElement frame = kid(kid(e, "w:pPr"), "w:framePr");
            if (t == "w:p" && frame.attribute("w:dropCap") == "drop") {
                auto ts = e.elementsByTagName("w:t");
                for (int j = 0; j < ts.size(); j++) capText += ts.at(j).toElement().text();
                capLines = qBound(2, frame.attribute("w:lines", "3").toInt(), 10);
                for (const Block &b : paragraph(e))  // phông và màu riêng của chữ hoa đầu đoạn
                    if (b.kind == Block::Text && !b.para.fmt.isEmpty()) { capFmt = b.para.fmt.first(); break; }
                capXml = xmlOf(e);
                if (top) pending += xmlOf(e);
                continue;
            }
            // Dấu ngắt kiểu (w:specVanish): Word in đoạn sau nối tiếp trên cùng dòng. Gộp hai đoạn làm một,
            // chỗ nối là một ký tự ẩn giữ XML để lúc ghi tách lại y như cũ.
            const QDomElement prior = e.previousSiblingElement();
            const bool joins = t == "w:p" && prior.tagName() == "w:p" && !kid(kid(kid(prior, "w:pPr"), "w:rPr"), "w:specVanish").isNull() &&
                               kid(kid(prior, "w:pPr"), "w:sectPr").isNull() && kid(kid(e, "w:pPr"), "w:sectPr").isNull();
            if (t == "w:p") for (Block b : paragraph(e)) {
                if (capLines && b.kind == Block::Text) {
                    Para &p = b.para;
                    int f = p.fmt.isEmpty() ? p.endFmt : p.fmt.first();
                    if (capFmt >= 0) {  // cỡ chữ giữ theo đoạn: chiều cao chữ hoa tính từ số dòng
                        CharFmt c = d.formats[f];
                        const CharFmt own = d.formats[capFmt];
                        c.font = own.font; c.color = own.color; c.bold = own.bold; c.italic = own.italic;
                        f = d.intern(c);
                        capFmt = -1;
                    }
                    p.text.prepend(capText);
                    p.fmt.insert(0, capText.size(), f);
                    p.pf.dropCap = capLines;
                    p.pf.capXml = QString::number(capLines) + QChar(1) + capText + QChar(1) + capXml;
                    capText.clear();
                    capLines = 0;
                }
                d.blocks << b;
            }
            else if (t == "w:tbl") table(e);
            if (joins && before > 0 && d.blocks.size() > before && d.blocks[before - 1].kind == Block::Text && d.blocks[before].kind == Block::Text) {
                Para &a = d.blocks[before - 1].para;
                const Para next = d.blocks.takeAt(before).para;
                CharFmt c = d.formats[a.endFmt];
                const QDomElement ppr = kid(e, "w:pPr");
                c.raw = "</w:p><w:p>" + (ppr.isNull() ? QString() : xmlOf(ppr));
                a.insert(a.len(), QString(TOKEN), d.intern(c));
                for (int i = 0; i < next.len(); i++) a.insert(a.len(), QString(next.text[i]), next.fmt[i]);
            }
            else if (t == "w:sdt") {
                body(kid(e, "w:sdtContent"), false);
                const QString sdt = QString::number(++sdts) + QChar(1) + sdtHead(e);
                for (int i = before; i < d.blocks.size(); i++) if (d.blocks[i].sdt.isEmpty()) d.blocks[i].sdt = sdt;
            }
            // dấu trang, vùng quyền... nằm giữa hai khối: phải theo khối kế cả khi khối đó được viết lại
            static const QStringList ranges = {"w:bookmarkStart", "w:bookmarkEnd", "w:permStart", "w:permEnd", "w:moveFromRangeStart",
                                               "w:moveFromRangeEnd", "w:moveToRangeStart", "w:moveToRangeEnd", "w:commentRangeStart",
                                               "w:commentRangeEnd"};
            if (d.blocks.size() == before) { if (!t.startsWith("w:") || ranges.contains(t)) held += xmlOf(e); }
            else if (!held.isEmpty()) { d.blocks[before].before.prepend(held); held.clear(); }
            if (!top) continue;
            if (d.blocks.size() == before) pending += xmlOf(e);
            else { tag(before, pending + xmlOf(e)); pending.clear(); }
        }
        if (!held.isEmpty() && !d.blocks.isEmpty()) d.blocks.last().after += held;
        if (top && !pending.isEmpty() && !d.blocks.isEmpty()) {
            const int last = d.blocks.size() - 1;
            if (d.blocks[last].groupSize == 1) d.blocks[last].raw += pending;
        }
    }
    // định dạng chữ trong cước chú: đi đúng thứ tự như lúc lấy chữ, ghi lại đoạn nào đậm, nghiêng...
    void noteRunLooks(int id, const QDomElement &root) {
        QString text;
        QVector<QPair<QPair<int, int>, CharFmt>> runs;
        int paras = 0;
        std::function<void(const QDomElement &, const CharFmt &)> walk = [&](const QDomElement &e, const CharFmt &cur) {
            for (auto c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
                const QString t = c.tagName();
                if (t == "w:p") {
                    if (paras++) text += '\n';
                    CharFmt base;
                    base.font = "Times New Roman";
                    base.size = 10;
                    rProps(defR, base);
                    const QString sid = val(kid(kid(c, "w:pPr"), "w:pStyle"));
                    ParaFmt look;
                    pProps(defP, look);
                    for (auto &st : chain(sid.isEmpty() ? defStyle : sid)) {
                        rProps(kid(st, "w:rPr"), base);
                        pProps(kid(st, "w:pPr"), look);
                    }
                    pProps(kid(c, "w:pPr"), look);
                    if (paras == 1) d.noteAlign[id] = look.align;
                    walk(c, base);
                } else if (t == "w:r") {
                    const QDomElement rpr = kid(c, "w:rPr");
                    CharFmt f = cur;
                    for (auto &st : chain(val(kid(rpr, "w:rStyle")))) rProps(kid(st, "w:rPr"), f);
                    rProps(rpr, f);
                    f.raw.clear();
                    const int from = text.size();
                    walk(c, f);
                    if (text.size() > from) runs.append({{from, int(text.size()) - from}, f});
                } else if (t == "w:t") text += c.text();
                else if (t == "w:tab") text += '\t';
                else if ((t == "w:br" && c.attribute("w:type", "textWrapping") == "textWrapping") || t == "w:cr") text += '\n';
                else if (t != "w:pPr" && t != "w:rPr" && t != "w:del" && t != "mc:Fallback") walk(c, cur);
            }
        };
        walk(root, CharFmt());
        // đọc lại XML làm mất đoạn chỉ có dấu cách: dò từng đoạn chữ trong nội dung đã lấy
        const QString note = d.notes.value(id);
        QVector<QPair<QPair<int, int>, CharFmt>> placed;
        int at = 0;
        for (const auto &r : std::as_const(runs)) {
            const QString piece = text.mid(r.first.first, r.first.second).trimmed();
            if (piece.isEmpty()) continue;
            const int found = note.indexOf(piece, at);
            if (found < 0) return;  // không khớp (bảng trong cước chú...): giữ kiểu chung
            placed.append({{found, int(piece.size())}, r.second});
            at = found + piece.size();
        }
        d.noteRuns[id] = placed;
        d.noteSrc[id] = d.notes.value(id);
    }
    void noteLooks() {  // cỡ chữ cước chú: mặc định → kiểu đoạn → định dạng trực tiếp của chữ đầu tiên
        for (auto it = d.noteRaw.cbegin(); it != d.noteRaw.cend(); ++it) {
            QDomDocument x;
            if (!x.setContent("<x>" + it.value() + "</x>")) continue;
            const auto runs = x.elementsByTagName("w:t");
            if (runs.isEmpty()) continue;
            const QDomElement run = runs.at(0).parentNode().toElement(), para = run.parentNode().toElement();
            CharFmt c;
            c.font = "Times New Roman"; c.size = 10;  // tệp không khai cỡ chữ thì Word dùng 10
            rProps(defR, c);
            const QString sid = val(kid(kid(para, "w:pPr"), "w:pStyle"));
            for (auto &st : chain(sid.isEmpty() ? defStyle : sid)) rProps(kid(st, "w:rPr"), c);
            rProps(kid(run, "w:rPr"), c);
            d.noteLook[it.key()] = {c.font, c.size};
            ParaFmt pf;
            pf.before = pf.after = 0;
            pProps(defP, pf);
            for (auto &st : chain(sid.isEmpty() ? defStyle : sid)) pProps(kid(st, "w:pPr"), pf);
            pProps(kid(para, "w:pPr"), pf);
            d.noteSpace[it.key()] = qBound(0.0, double(pf.before + pf.after), 36.0);
            noteRunLooks(it.key(), x.documentElement());
        }
    }
    void readTheme() {  // suy ra bộ định dạng từ kiểu Normal và Heading 1
        CharFmt body, head;
        ParaFmt pf;
        body.size = 10;  // tệp không ghi cỡ chữ ở đâu cả: Word dùng 10 pt, không phải cỡ mặc định của máy soạn mới
        pf.spacing = 1.0; pf.after = 0;
        pProps(defP, pf); rProps(defR, body);
        for (auto &s : chain(defStyle)) { pProps(kid(s, "w:pPr"), pf); rProps(kid(s, "w:rPr"), body); }
        head = body;
        for (auto &s : chain("Heading1")) rProps(kid(s, "w:rPr"), head);
        d.theme.body = body.font; d.theme.size = body.size; d.theme.spacing = pf.spacing; d.theme.after = pf.after;
        d.theme.head = head.font;
        if (head.color) d.theme.color = head.color;
        d.formats[0] = body;
    }
    struct FieldState {
        int state = 0;  // 1 trong mã trường, 2 trong kết quả
        QChar mark;
        QString instr;
        CharFmt instrFmt;
    };
    QChar markOf(const QString &code) {
        static const QRegularExpression word("^\\s*(\\w+)\\s*(?:\"([^\"]*)\"|([^\\s\\\\]+))?");
        const auto m = word.match(code);
        const QString k = m.captured(1).toUpper();
        if (k == "PAGE") {  // công tắc \* định dạng riêng của trường thắng định dạng số trang của phân đoạn
            static const QRegularExpression as("\\\\\\*\\s*(roman|alphabetic|arabic)\\b", QRegularExpression::CaseInsensitiveOption);
            const QString how = as.match(code).captured(1);
            if (how.compare("arabic", Qt::CaseInsensitive) == 0) return QChar(0xE009);
            if (how.compare("roman", Qt::CaseInsensitive) == 0) return QChar(how == "ROMAN" || how == "Roman" ? 0xE006 : 0xE005);
            if (!how.isEmpty()) return QChar(how == "ALPHABETIC" || how == "Alphabetic" ? 0xE008 : 0xE007);
            return QChar(0xE000);
        }
        if (k == "NUMPAGES") return QChar(0xE001);
        if (k == "SECTION") return QChar(0xE003);
        if (k == "SECTIONPAGES") return QChar(0xE004);
        QString name = m.captured(2) + m.captured(3);
        if (k != "STYLEREF" || name.isEmpty() || d.styleRefs.size() > 200) return QChar();
        // \n, \r, \w: lấy số thứ tự của đề mục chứ không lấy chữ
        static const QRegularExpression numberOnly("\\\\[nrw](\\s|$)");
        if (code.contains(numberOnly)) name += QChar(1);
        if (!d.styleRefs.contains(name)) d.styleRefs << name;
        return QChar(ushort(0xE100 + d.styleRefs.indexOf(name)));
    }
    // Chép đoạn, đổi trường PAGE, NUMPAGES... thành ký tự đại diện
    Para markFields(const Para &src, FieldState &st, bool keepDrawings) {
        Para q;
        q.pf = src.pf;
        CharFmt endF = d.formats[src.endFmt];
        q.endFmt = d.intern(endF);
        for (int i = 0; i < src.len(); i++) {
            CharFmt f = d.formats[src.fmt[i]];
            const QString raw = f.raw;
            // bảng lồng, công thức, hộp chữ cũng phải giữ; riêng hình mờ (v:textpath) vẽ theo đường khác
            const bool drawn = keepDrawings && (raw.contains("<w:drawing") || raw.contains("<v:imagedata") ||
                                                (isEmbed(raw) && !raw.contains("<v:textpath")));
            if (!raw.isEmpty() && !drawn) {
                if (raw.contains("fldCharType=\"begin\"")) { st.state = 1; st.mark = QChar(); st.instr.clear(); st.instrFmt = f; }
                else if (raw.contains("<w:instrText")) {
                    static const QRegularExpression text("<w:instrText[^>]*>([^<]*)<");
                    st.instr += text.match(raw).captured(1).replace("&quot;", "\"").replace("&amp;", "&");
                    st.instrFmt = f;
                } else if (raw.contains("fldCharType=\"separate\"")) {
                    st.state = 2;
                    st.mark = markOf(st.instr);
                    if (!st.mark.isNull()) { f.raw.clear(); q.insert(q.len(), QString(st.mark), d.intern(f)); }
                } else if (raw.contains("fldCharType=\"end\"")) {
                    if (st.state == 1 && !markOf(st.instr).isNull()) { st.instrFmt.raw.clear(); q.insert(q.len(), QString(markOf(st.instr)), d.intern(st.instrFmt)); }
                    st.state = 0;
                }
                // tab căn lề, ký hiệu: vẫn là chữ nhìn thấy ở đầu/cuối trang
                if (!raw.contains("<w:ptab ") && !raw.contains("<w:sym ")) continue;
                f.raw.clear();
                if (st.state == 1) continue;
            }
            if (st.state == 2 && !st.mark.isNull()) continue;
            if (f.rev.startsWith('d')) continue;
            q.insert(q.len(), QString(src.text[i]), d.intern(f));
        }
        return q;
    }
    // Phần có ảnh, bảng, hình: đọc như một tài liệu riêng để dàn trang đầy đủ
    // đoạn đặt trong khung (w:framePr) căn phải hoặc giữa ở đầu, chân trang: hiển thị bằng căn lề đoạn
    static void alignFrames(QDomDocument &x) {
        const auto frames = x.elementsByTagName("w:framePr");
        QList<QDomElement> all;
        for (int i = 0; i < frames.size(); i++) all << frames.at(i).toElement();
        for (const QDomElement &f : std::as_const(all)) {
            const QString side = f.attribute("w:xAlign");
            if (side != "right" && side != "center" && side != "outside") continue;
            QDomElement pPr = f.parentNode().toElement(), jc = pPr.firstChildElement("w:jc");
            if (jc.isNull()) jc = pPr.appendChild(x.createElement("w:jc")).toElement();
            jc.setAttribute("w:val", side == "center" ? "center" : "right");
        }
    }
    bool inHf = false;  // đang đọc đầu/chân trang
    std::shared_ptr<const Doc> hfDoc(const QString &file) {
        const QByteArray raw = z.value("word/" + file);
        // cả đầu/cuối trang nhiều đoạn (dù để trống): chiều cao của nó đẩy thân văn bản
        if (!raw.contains("<w:drawing") && !raw.contains("<w:tbl") && !raw.contains("v:imagedata") && !raw.contains("<v:textbox") &&
            !raw.contains("<w:numPr") &&  // đoạn đánh số: khung xem đầy đủ mới vẽ được số, ký hiệu đầu dòng
            raw.count("</w:p>") + raw.count("<w:p/>") < 3) return nullptr;
        auto out = std::make_shared<Doc>();
        out->page = d.page;
        Reader sub{*out, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
        sub.z = z;
        sub.inHf = true;
        if (!sub.parse(sub.docX, "word/" + file)) return nullptr;
        sub.readRels("word/_rels/" + file + ".rels");
        alignFrames(sub.docX);
        sub.setup();
        out->blocks.clear();
        sub.body(sub.docX.documentElement());
        sub.readTheme();
        if (out->blocks.isEmpty()) return nullptr;
        FieldState st;
        out->styleRefs = d.styleRefs;  // cùng một bảng tên kiểu cho STYLEREF
        for (Block &b : out->blocks) {
            if (b.kind == Block::Table) for (Para &p : b.cells) p = sub.markFields(p, st, true);
            else if (b.kind == Block::Text) b.para = sub.markFields(b.para, st, true);
        }
        d.styleRefs = out->styleRefs;
        // đoạn trong khung neo theo chữ (w:framePr vAnchor="text") nổi đè lên các đoạn trống ngay sau nó
        for (int i = 0, framed = 0; i < out->blocks.size(); i++) {
            const Block &b = out->blocks[i];
            const bool text = b.kind == Block::Text;
            if (text && b.para.pf.pExtra.contains(QLatin1String("<w:framePr ")) && b.para.pf.pExtra.contains(QLatin1String("w:vAnchor=\"text\""))) framed++;
            else if (framed && text && b.para.text.isEmpty() && !b.para.pf.border && !b.para.pf.hr && out->blocks.size() > 1) { out->blocks.removeAt(i--); framed--; }
            else framed = 0;
        }
        return out;
    }
    // Đoạn văn đầu/cuối trang để hiển thị: trường PAGE, NUMPAGES đổi thành ký tự đại diện
    QVector<Para> hfParas(const QString &file, bool foot, HfPart *part = nullptr) {
        QDomDocument x;
        QVector<Para> out;
        if (!parse(x, "word/" + file)) return out;
        alignFrames(x);
        QList<QDomElement> ps;
        std::function<void(const QDomElement &)> find = [&](const QDomElement &e) {
            for (auto c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
                if (c.tagName() == "w:p") ps << c;
                else if (c.tagName() == "w:sdt" || c.tagName() == "w:sdtContent") find(c);
            }
        };
        find(x.documentElement());
        FieldState st;
        const QSet<QString> warned = notes;  // ở đây chỉ lấy chữ, mã ảnh thuộc phần khác nên không tính cảnh báo
        for (const QDomElement &p : std::as_const(ps)) {
            for (const Block &b : paragraph(p)) {
                if (b.kind != Block::Text) continue;
                out << markFields(b.para, st, false);
            }
        }
        notes = warned;
        // chân trang neo theo đáy nên đoạn trống ở cuối vẫn chiếm chỗ (trừ khi cả phần chẳng có gì)
        auto blank = [](const Para &p) { return p.text.trimmed().isEmpty() && !p.pf.border && !p.pf.hr; };
        // đoạn trong khung (w:framePr, số trang kiểu Trung) nổi lên, không chiếm chỗ: đoạn trống theo sau cũng không tính thêm
        const bool framed = std::any_of(out.cbegin(), out.cend(), [](const Para &p) { return p.pf.pExtra.contains(QLatin1String("<w:framePr ")); });
        if (foot && std::all_of(out.cbegin(), out.cend(), blank)) out.clear();
        if (part && foot && framed && !out.isEmpty()) {
            part->framed = true;
            for (const Para &p : std::as_const(out))
                if (!p.pf.pExtra.contains(QLatin1String("<w:framePr ")) || p.pf.dropCap) part->flow << p;
        }
        while (framed && !out.isEmpty() && blank(out.last())) out.removeLast();  // đầu trang: đoạn trống vẫn cao bằng dòng và khoảng cách của nó
        return out;
    }
    QString hfText(const QString &file, bool *num) {
        QDomDocument x;
        if (!parse(x, "word/" + file)) return {};
        auto marks = x.elementsByTagName("v:textpath");
        for (int i = 0; i < marks.size(); i++)
            if (marks.at(i).toElement().hasAttribute("string")) {
                d.page.watermark = marks.at(i).toElement().attribute("string");
                const QDomElement shape = marks.at(i).parentNode().toElement();
                const QString fill = shape.attribute("fillcolor").section(' ', 0, 0);
                QColor c = fill.startsWith('#') || QColor::isValidColorName(fill) ? QColor(fill) : QColor();
                bool ok = false;
                const double opacity = shape.firstChildElement("v:fill").attribute("opacity").toDouble(&ok);
                if (c.isValid() && ok && opacity > 0 && opacity <= 1) { c.setAlphaF(opacity); d.page.watermarkColor = c.rgba(); }
                const QString style = shape.attribute("style");
                auto number = [&](const char *name) {
                    const auto m = QRegularExpression("(?:^|;)\\s*" + QString(name) + "\\s*:\\s*(-?[0-9.]+)(pt|in)?").match(style);
                    return m.hasMatch() ? m.captured(1).toDouble() * (m.captured(2) == "in" ? 72 : 1) : 0.0;
                };
                d.page.wmWidth = qBound(0.0, number("width"), 2000.0);
                d.page.wmHeight = qBound(0.0, number("height"), 2000.0);
                d.page.wmTurn = number("rotation");
                d.page.wmFont = marks.at(i).toElement().attribute("style").section("font-family:", 1).section(';', 0, 0).remove('"').remove('\'');
            }
        bool complex = false;
        auto ins = x.elementsByTagName("w:instrText");
        for (int i = 0; i < ins.size(); i++) if (ins.at(i).toElement().text().contains("PAGE")) *num = complex = true;
        auto fs = x.elementsByTagName("w:fldSimple");
        for (int i = 0; i < fs.size(); i++) if (fs.at(i).toElement().attribute("w:instr").contains("PAGE")) *num = true;
        QString s;
        std::function<void(const QDomElement &)> walk = [&](const QDomElement &e) {
            if (e.tagName() == "w:fldSimple") return;
            if (e.tagName() == "w:t") s += e.text();
            for (auto c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) walk(c);
        };
        walk(x.documentElement());
        s = s.trimmed();
        if (complex) s.remove(QRegularExpression("\\d+$"));
        return s.trimmed();
    }
};
}

// Danh mục gói và tệp quan hệ viết kèm tiền tố (<ns0:Types>...): bỏ tiền tố để chèn thêm mục vào đúng chỗ
static void plainOpc(QHash<QString, QByteArray> &z) {
    for (auto it = z.begin(); it != z.end(); ++it) {
        if (it.key() != "[Content_Types].xml" && !it.key().endsWith(".rels")) continue;
        static const QRegularExpression root("<([A-Za-z_][\\w.-]*):(?:Types|Relationships)[\\s>/]");
        QString x = QString::fromUtf8(it.value());
        const auto m = root.match(x);
        if (!m.hasMatch()) continue;
        const QString p = m.captured(1);
        x.replace("<" + p + ":", "<").replace("</" + p + ":", "</").replace("xmlns:" + p + "=", "xmlns=");
        it.value() = x.toUtf8();
    }
}
// Phần có gốc bọc trong mc:AlternateContent (hiếm): lấy nhánh đầu làm gốc để đọc và chèn thêm được
static void unwrapRoot(QHash<QString, QByteArray> &z) {
    for (auto it = z.begin(); it != z.end(); ++it) {
        if (!it.key().startsWith("word/") || !it.key().endsWith(".xml") || !it.value().left(600).contains("<mc:AlternateContent")) continue;
        QDomDocument x;
        if (!x.setContent(it.value())) continue;
        const QDomElement top = x.documentElement();
        if (top.tagName() != "mc:AlternateContent") continue;
        QDomElement choice = top.firstChildElement("mc:Choice");
        if (choice.isNull()) choice = top.firstChildElement("mc:Fallback");
        QDomElement inner = choice.firstChildElement();
        if (inner.isNull()) continue;
        const auto at = top.attributes();
        for (int i = 0; i < at.size(); i++) {
            const QDomAttr a = at.item(i).toAttr();
            if (!inner.hasAttribute(a.name())) inner.setAttribute(a.name(), a.value());
        }
        QString out;
        QTextStream ts(&out);
        inner.save(ts, -1);
        it.value() = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>" + out.toUtf8();
    }
}
// Tệp từ vài thư viện đặt tiền tố khác Word (ve: thay mc:, ns0: hay không tiền tố thay w:...):
// bộ đọc nhận thẻ theo tên nên đổi về tiền tố quen dùng. Nội dung XML không đổi nghĩa.
static void canonicalPrefixes(QHash<QString, QByteArray> &z) {
    static const std::pair<const char *, const char *> canon[] = {
        {"http://schemas.openxmlformats.org/wordprocessingml/2006/main", "w"},
        {"http://schemas.openxmlformats.org/markup-compatibility/2006", "mc"},
        {"http://schemas.openxmlformats.org/officeDocument/2006/relationships", "r"},
        {"http://schemas.openxmlformats.org/drawingml/2006/main", "a"},
        {"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing", "wp"},
        {"http://schemas.openxmlformats.org/drawingml/2006/picture", "pic"},
        {"http://schemas.openxmlformats.org/officeDocument/2006/math", "m"},
        {"urn:schemas-microsoft-com:vml", "v"},
    };
    static const QRegularExpression decl("\\sxmlns(?::([\\w.-]+))?=\"([^\"]*)\"");
    for (auto it = z.begin(); it != z.end(); ++it) {
        if (!it.key().startsWith("word/") || !it.key().endsWith(".xml")) continue;
        const QString x = QString::fromUtf8(it.value());
        // xét cả khai báo nằm sâu trong thân tệp (có thư viện khai lại ngay trên từng thẻ)
        QHash<QString, QSet<QString>> uris;
        for (auto m = decl.globalMatch(x); m.hasNext();) {
            const auto d = m.next();
            uris[d.captured(1)].insert(d.captured(2));
        }
        QHash<QString, QString> rename;  // tiền tố đang dùng -> tiền tố chuẩn
        for (auto u = uris.cbegin(); u != uris.cend(); ++u) {
            if (u->size() != 1) continue;  // một tiền tố mang hai nghĩa: để nguyên cho an toàn
            const QString uri = *u->cbegin();
            for (const auto &c : canon) {
                if (uri != QLatin1String(c.first) || u.key() == QLatin1String(c.second)) continue;
                const QSet<QString> taken = uris.value(c.second);
                if (taken.isEmpty() || (taken.size() == 1 && taken.contains(uri))) rename.insert(u.key(), c.second);
            }
        }
        if (rename.isEmpty()) continue;
        QString out;
        out.reserve(x.size() + x.size() / 8);
        for (int i = 0, n = x.size(); i < n;) {
            const int lt = x.indexOf('<', i);
            if (lt < 0) { out += QStringView(x).mid(i); break; }
            out += QStringView(x).mid(i, lt - i);
            if (x.mid(lt, 4) == "<!--" || x.mid(lt, 2) == "<?" || x.mid(lt, 2) == "<!") {
                const QString stop = x.mid(lt, 4) == "<!--" ? "-->" : x.mid(lt, 9) == "<![CDATA[" ? "]]>" : ">";
                int e = x.indexOf(stop, lt + 2);
                e = e < 0 ? n : e + stop.size();
                out += QStringView(x).mid(lt, e - lt);
                i = e;
                continue;
            }
            int j = lt + 1;
            out += '<';
            if (j < n && x[j] == '/') { out += '/'; j++; }
            auto name = [&](bool attribute) {  // chép một tên thẻ / thuộc tính, đổi tiền tố
                const int from = j;
                while (j < n && !x[j].isSpace() && x[j] != '>' && x[j] != '/' && x[j] != '=') j++;
                const QString full = x.mid(from, j - from);
                const int colon = full.indexOf(':');
                if (attribute && full == "xmlns") out += rename.contains(QString()) ? "xmlns:" + rename.value(QString()) : full;
                else if (attribute && full.startsWith("xmlns:")) out += rename.contains(full.mid(6)) ? "xmlns:" + rename.value(full.mid(6)) : full;
                else if (colon >= 0) out += rename.contains(full.left(colon)) ? rename.value(full.left(colon)) + full.mid(colon) : full;
                else out += !attribute && rename.contains(QString()) ? rename.value(QString()) + ':' + full : full;
            };
            name(false);
            QSet<QString> declared;  // đổi tiền tố có thể làm một thẻ khai cùng một tên hai lần: bỏ bản sau
            while (j < n && x[j] != '>') {
                if (x[j] == '"' || x[j] == '\'') {
                    const int e = x.indexOf(x[j], j + 1);
                    const int stop = e < 0 ? n : e + 1;
                    out += QStringView(x).mid(j, stop - j);
                    j = stop;
                } else if (x[j].isSpace() || x[j] == '/' || x[j] == '=') out += x[j++];
                else {
                    const qsizetype before = out.size();
                    name(true);
                    const QString attr = out.mid(before);
                    if (!attr.startsWith(QLatin1String("xmlns"))) continue;
                    if (!declared.contains(attr)) { declared.insert(attr); continue; }
                    const int quote = x.indexOf('=', j), from = quote < 0 ? -1 : quote + 1;
                    if (from < 0 || from >= n || (x[from] != '"' && x[from] != '\'')) continue;
                    const int e = x.indexOf(x[from], from + 1);
                    if (e < 0) continue;
                    out.truncate(before);
                    j = e + 1;
                }
            }
            if (j < n) out += x[j++];
            i = j;
        }
        it.value() = out.toUtf8();
    }
}
// Tệp chuẩn "Strict Open XML" dùng tên không gian khác: đổi sang chuẩn thường (Transitional) mà Word nào cũng đọc
static void toTransitional(QHash<QString, QByteArray> &z) {
    bool strict = false;
    for (auto it = z.cbegin(); it != z.cend() && !strict; ++it)
        strict = (it.key().endsWith(".rels") || it.key() == "word/document.xml") && it.value().left(4000).contains("purl.oclc.org/ooxml");
    if (!strict) return;
    static const std::pair<const char *, const char *> map[] = {
        {"http://purl.oclc.org/ooxml/officeDocument/relationships/extendedProperties", "http://schemas.openxmlformats.org/officeDocument/2006/relationships/extended-properties"},
        {"http://purl.oclc.org/ooxml/officeDocument/relationships/customProperties", "http://schemas.openxmlformats.org/officeDocument/2006/relationships/custom-properties"},
        {"http://purl.oclc.org/ooxml/officeDocument/relationships", "http://schemas.openxmlformats.org/officeDocument/2006/relationships"},
        {"http://purl.oclc.org/ooxml/officeDocument/extendedProperties", "http://schemas.openxmlformats.org/officeDocument/2006/extended-properties"},
        {"http://purl.oclc.org/ooxml/officeDocument/customProperties", "http://schemas.openxmlformats.org/officeDocument/2006/custom-properties"},
        {"http://purl.oclc.org/ooxml/officeDocument/", "http://schemas.openxmlformats.org/officeDocument/2006/"},
        {"http://purl.oclc.org/ooxml/wordprocessingml/main", "http://schemas.openxmlformats.org/wordprocessingml/2006/main"},
        {"http://purl.oclc.org/ooxml/drawingml/", "http://schemas.openxmlformats.org/drawingml/2006/"},
        {"http://purl.oclc.org/ooxml/schemaLibrary/main", "http://schemas.openxmlformats.org/schemaLibrary/2006/main"},
    };
    for (auto it = z.begin(); it != z.end(); ++it) {
        if (!it.key().endsWith(".xml") && !it.key().endsWith(".rels")) continue;
        QByteArray &b = it.value();
        if (!b.contains("purl.oclc.org")) continue;
        for (const auto &m : map) b.replace(m.first, m.second);
        b.replace(" w:conformance=\"strict\"", "");
    }
}

bool loadDocx(Doc &out, const QString &path, QStringList *notes, bool *ours, QString *err, const QString &password) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { if (err) *err = f.errorString(); return false; }
    Doc d;
    Reader r{d, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
    d.notes.clear();
    QByteArray bytes = f.size() <= 200 * 1024 * 1024 ? f.readAll() : QByteArray();
    if (offcrypto::isEncrypted(bytes)) {
        QByteArray plain;
        const offcrypto::Result res = offcrypto::decrypt(bytes, password, plain);
        if (res != offcrypto::Ok) {
            if (err) *err = res == offcrypto::BadPassword ? (password.isEmpty() ? L("Tệp được đặt mật khẩu.") : L("Sai mật khẩu."))
                            : res == offcrypto::Unsupported ? L("Tệp dùng kiểu mã hoá TrangDocx chưa hỗ trợ.") : L("Tệp mã hoá bị hỏng.");
            return false;
        }
        bytes = plain;
        d.password = password;
    }
    const bool zipOk = !bytes.isEmpty() && zip::unpack(bytes, r.z);
    if (zipOk) { plainOpc(r.z); toTransitional(r.z); canonicalPrefixes(r.z); r.normalizeMain(); unwrapRoot(r.z); }
    if (!zipOk || !r.parse(r.docX, "word/document.xml")) {
        if (err) *err = L("Tệp không phải .docx hợp lệ.");
        return false;
    }
    const QByteArray appXml = r.z.value("docProps/app.xml");  // TrangVan là tên cũ
    if (ours) *ours = appXml.contains("<Application>TrangDocx</Application>") || appXml.contains("<!--TrangDocx-->") || appXml.contains("<Application>TrangVan</Application>");
    r.readRels("word/_rels/document.xml.rels");
    substituteFonts(r.z.value("word/fontTable.xml"), r.z.value("word/styles.xml"), r.z.value("word/document.xml"));
    {
        static const QRegularExpression grid("<w:docGrid\\b[^>]*w:linePitch=\"(\\d+)\"");
        const QByteArray doc = r.z.value("word/document.xml");
        const qsizetype at = doc.lastIndexOf("<w:docGrid");
        const auto m = grid.match(QString::fromUtf8(at < 0 ? QByteArray() : doc.mid(at, 200)));
        if (m.hasMatch() && doc.mid(at, 200).contains("w:type=")) r.linePt = qBound(6.0, m.captured(1).toDouble() / 20, 60.0);
    }
    r.setup();
    d.blocks.clear();
    const BoxListScope boxScope(&d.lists);  // hộp chữ được vẽ ngay khi đọc
    auto body = kid(r.docX.documentElement(), "w:body");
    for (auto more = body.nextSiblingElement("w:body"); !more.isNull(); more = body.nextSiblingElement("w:body")) {  // tệp hỏng có nhiều w:body: gộp lại, không bỏ nội dung
        const QDomElement last = kid(body, "w:sectPr"), newer = kid(more, "w:sectPr");
        if (!newer.isNull() && !last.isNull()) body.removeChild(last);
        const QDomElement anchor = kid(body, "w:sectPr");
        while (!more.firstChild().isNull()) {
            if (anchor.isNull() || more.firstChild().toElement().tagName() == "w:sectPr") body.appendChild(more.firstChild());
            else body.insertBefore(more.firstChild(), anchor);
        }
        r.docX.documentElement().removeChild(more);
    }
    r.body(body);
    auto s = body.lastChildElement("w:sectPr");  // Word lấy w:sectPr cuối cùng của thân bài
    if (s.isNull()) s = kid(body, "w:sectPr");
    auto sz = kid(s, "w:pgSz"), m = kid(s, "w:pgMar");
    if (!sz.isNull()) { d.page.w = qBound(100.0, pt(sz.attribute("w:w")), 2000.0); d.page.h = qBound(100.0, pt(sz.attribute("w:h")), 2000.0); }
    if (!m.isNull()) {
        // lề âm trong Word nghĩa là "đúng khoảng này": dùng giá trị tuyệt đối
        auto g = [&](const char *a, double missing) {
            if (!m.hasAttribute(a)) return missing;  // thiếu lề: 3cm trái, 1,5cm phải, 2cm trên dưới (như OnlyOffice)
            QString v = m.attribute(a);
            if (v.startsWith('-')) v.remove(0, 1);
            return qBound(0.0, pt(v), 1200.0);
        };
        d.page.left = g(m.hasAttribute("w:start") ? "w:start" : "w:left", 85.05);
        d.page.right = g(m.hasAttribute("w:end") ? "w:end" : "w:right", 42.5);
        d.page.left += qBound(0.0, pt(m.attribute("w:gutter", "0")), 400.0);  // lề đóng gáy cộng vào lề trái
        d.page.top = g("w:top", 56.7); d.page.bottom = g("w:bottom", 56.7);
        d.page.fixedTop = m.attribute("w:top").startsWith('-'); d.page.fixedBottom = m.attribute("w:bottom").startsWith('-');
    }
    if (d.page.textW() < 36 || d.page.h - d.page.top - d.page.bottom < 24) d.page = PageSetup();
    d.diffFirst = !kid(s, "w:titlePg").isNull();
    d.page.columns = qBound(1, val(kid(s, "w:cols"), "w:num").toInt(), 45);
    if (const QString v = kid(s, "w:cols").attribute("w:space"); !v.isEmpty())
        d.page.columnSpace = qBound(0.0, v.toDouble() > 31680 ? v.toDouble() / 12700 : v.toDouble() / 20, 144.0);
    d.page.lineNumbers = !kid(s, "w:lnNumType").isNull() && kid(s, "w:lnNumType").attribute("w:countBy") != "0";
    d.page.lineNumbersRun = kid(s, "w:lnNumType").attribute("w:restart") == "continuous";
    d.page.lineNumberStart = qBound(0, kid(s, "w:lnNumType").attribute("w:start").toInt(), 32767);
    d.page.lineNumberBy = qBound(1, kid(s, "w:lnNumType").attribute("w:countBy", "1").toInt(), 100);
    {
        d.page.border = false;  // w:pgBorders rỗng hoặc chỉ khai "none" thì không có viền
        const QDomElement borders = kid(s, "w:pgBorders");
        for (auto e = borders.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            if (val(e) == "nil" || val(e) == "none" || val(e).isEmpty() || d.page.border) continue;
            d.page.border = true;
            d.page.borderColor = rgb(e.attribute("w:color"));
            d.page.borderWidth = qBound(0.25, e.attribute("w:sz", "4").toDouble() / 8, 12.0);
            d.page.borderSpace = qBound(0.0, e.attribute("w:space", "24").toDouble(), 100.0);
            d.page.borderFromPage = borders.attribute("w:offsetFrom") == "page";
            d.page.borderKind = pageBorderKind(val(e));
        }
    }
    d.page.color = rgb(val(kid(r.docX.documentElement(), "w:background"), "w:color"));
    r.readTheme();
    QList<QDomElement> refs;
    {
        QSet<QString> seen;
        auto take = [&](const QDomElement &sect) {
            for (auto e = sect.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
                const QString key = e.tagName() + e.attribute("w:type");
                if (e.tagName().endsWith("Reference") && !seen.contains(key)) { seen << key; refs << e; }
            }
        };
        take(s);
        const auto all = body.elementsByTagName("w:sectPr");
        for (int i = all.size() - 1; i >= 0; i--) take(all.at(i).toElement());
    }
    // quan hệ ghi đường dẫn tuyệt đối ("/word/footer1.xml", kiểu Open XML SDK) thì đổi về tương đối
    auto part = [](const QString &t) { return t.startsWith(QLatin1String("/word/")) ? t.mid(6) : t; };
    for (const QDomElement &e : refs) {
        bool h = e.tagName() == "w:headerReference", ft = e.tagName() == "w:footerReference";
        if (!h && !ft) continue;
        if (e.attribute("w:type") != "default") continue;  // phần trang đầu, trang chẵn chỉ dùng để hiển thị (hfParts)
        bool num = false;
        QString t = r.hfText(part(r.rels.value(e.attribute("r:id"))), &num);
        (h ? d.header : d.footer) = t;
        (h ? d.headerParas : d.footerParas) = r.hfParas(part(r.rels.value(e.attribute("r:id"))), !h);
        if (num) d.pageNum = h ? 1 : 2;
    }
    {  // mọi phần đầu/cuối trang, để hiển thị đúng theo trang đầu, trang chẵn và từng phân đoạn
        QList<QDomElement> all;
        const auto h = body.elementsByTagName("w:headerReference"), ft = body.elementsByTagName("w:footerReference");
        for (int i = 0; i < h.size(); i++) all << h.at(i).toElement();
        for (int i = 0; i < ft.size(); i++) all << ft.at(i).toElement();
        for (const QDomElement &e : std::as_const(all)) {
            const QString id = e.attribute("r:id"), file = part(r.rels.value(id));
            if (id.isEmpty() || file.isEmpty() || d.hfParts.contains(id) || d.hfParts.size() > 300) continue;
            HfPart part;
            part.paras = r.hfParas(file, e.tagName() == "w:footerReference", &part);
            part.watermark = r.z.value("word/" + file).contains("v:textpath");
            part.rich = r.hfDoc(file);
            d.hfParts.insert(id, part);
        }
    }
    d.headerOrig = d.header;
    d.watermarkOrig = d.page.watermark;
    d.footerOrig = d.footer;
    d.pageNumOrig = d.pageNum;
    if (m.hasAttribute("w:header")) d.headerDist = qBound(0.0, pt(m.attribute("w:header")), 200.0);
    if (m.hasAttribute("w:footer")) d.footerDist = qBound(0.0, pt(m.attribute("w:footer")), 200.0);
    {
        QDomDocument st;
        if (r.parse(st, "word/settings.xml")) {
            const QDomElement mm = kid(st.documentElement(), "w:mirrorMargins");
            d.mirrorMargins = !mm.isNull() && on(mm);
            d.endAtSect = val(kid(kid(st.documentElement(), "w:endnotePr"), "w:pos")) == "sectEnd";
            d.keepBreakSpace = true;
            const QDomElement compat = kid(st.documentElement(), "w:compat");
            for (auto e = compat.firstChildElement("w:compatSetting"); !e.isNull(); e = e.nextSiblingElement("w:compatSetting"))
                if (e.attribute("w:name") == "compatibilityMode") {
                    d.keepBreakSpace = e.attribute("w:val").toInt() < 15;
                    d.shrinkSpaces = !d.keepBreakSpace;
                }
            const QDomElement html = kid(compat, "w:doNotUseHTMLParagraphAutoSpacing");
            d.sumSpacing = !html.isNull() && on(html) && d.keepBreakSpace;  // chỉ chế độ cũ (đã đối chiếu với Word ở chế độ 11)
            d.evenOdd = !kid(st.documentElement(), "w:evenAndOddHeaders").isNull() && on(kid(st.documentElement(), "w:evenAndOddHeaders"));
            const QDomElement tr = kid(st.documentElement(), "w:trackRevisions");
            d.tracking = !tr.isNull() && on(tr);
            const QDomElement pr = kid(st.documentElement(), "w:documentProtection");
            if (!pr.isNull() && pr.attribute("w:enforcement") != "0" && pr.attribute("w:enforcement") != "false") d.protection = pr.attribute("w:edit");
        }
    }
    d.normalize();
    d.pkg = std::make_shared<const QHash<QString, QByteArray>>(r.z);
    {
        static const QRegularExpression re("<w:document\\b([^>]*)>");
        d.rootAttrs = re.match(QString::fromUtf8(r.z.value("word/document.xml"))).captured(1).trimmed();
        if (!d.rootAttrs.isEmpty()) d.rootAttrs.prepend(' ');
        // không gian tên khai ở w:body (không phải gốc): chuyển lên gốc, kẻo lưu ra tiền tố chưa khai báo
        static const QRegularExpression bodyTag("<w:body\\s([^>]*)>"), decl("xmlns:([\\w.-]+)=\"[^\"]*\"");
        const QString onBody = bodyTag.match(QString::fromUtf8(r.z.value("word/document.xml").left(20000))).captured(1);
        for (auto it = decl.globalMatch(onBody); it.hasNext();) {
            const auto m = it.next();
            if (!d.rootAttrs.contains("xmlns:" + m.captured(1) + "=")) d.rootAttrs += ' ' + m.captured(0);
        }
    }
    if (!s.isNull()) {
        const QString x = xmlOf(s);
        const int a = x.indexOf('>'), b = x.lastIndexOf("</w:sectPr>");
        if (b > a) d.sectRaw = x.mid(a + 1, b - a - 1).trimmed();
    }
    r.noteLooks();
    d.renumber();
    if (!r.sharedComments.isEmpty()) {  // vùng không còn chữ riêng (bị vùng khác phủ kín) đi kèm vùng có chữ
        QSet<int> own;
        auto scan = [&](const Para &p) { for (int f : p.fmt) if (d.formats[f].comment) own << d.formats[f].comment; };
        for (const Block &b : d.blocks) {
            if (b.kind == Block::Text) scan(b.para);
            for (const Para &p : b.cells) scan(p);
        }
        QSet<int> attached;
        for (const auto &pair : std::as_const(r.sharedComments)) {
            const int a = pair.first, b = pair.second;
            const int lone = !own.contains(a) ? a : !own.contains(b) ? b : 0, host = lone == a ? b : a;
            if (lone && own.contains(host) && !attached.contains(lone) && host <= d.comments.size()) {
                d.comments[host - 1].with << lone;
                attached << lone;
            }
        }
    }
    d.sectSig = sectSig(d);
    for (Block &b : d.blocks) if (b.group) b.sig = blockSig(d, b);
    if (notes) *notes = QStringList(r.notes.begin(), r.notes.end());
    out = d;
    return true;
}
