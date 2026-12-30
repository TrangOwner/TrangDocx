#include <numeric>
#include <QRandomGenerator>
#include "spell.h"
#include <climits>
#include "i18n.h"
#include "editor.h"
#include <QFontDatabase>
#include "fonts.h"
#include "shapes.h"
#include "embed.h"
#include "metafile.h"
#include <QFile>
#include <QPdfWriter>

static const double GAP = 18;  // khoảng cách giữa các trang (px)
static const double CELLPAD = 5.4 * K;
static const char *MIME = "application/x-trangdocx";
static QVector<Block> clipBlocks;
static QVector<CharFmt> clipFormats;
static QString clipToken;
static QMap<int, QString> clipNotes, clipNoteRaw;
static const void *clipPkg = nullptr;

// Chữ thật của đoạn (bỏ các ký tự ẩn)
static QString visible(const Para &p) { return QString(p.text).remove(TOKEN); }

// Số đọc bằng chữ tiếng Anh (cardinalText / ordinalText của Word) và tiếng Việt (vietnameseCounting)
static QString englishWords(int n) {
    static const char *ones[] = {"", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten",
                                 "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"};
    static const char *tens[] = {"", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"};
    if (n < 20) return ones[n];
    if (n < 100) return QString(tens[n / 10]) + (n % 10 ? "-" + QString(ones[n % 10]) : QString());
    if (n < 1000) return QString(ones[n / 100]) + " hundred" + (n % 100 ? " " + englishWords(n % 100) : QString());
    if (n < 1000000) return englishWords(n / 1000) + " thousand" + (n % 1000 ? " " + englishWords(n % 1000) : QString());
    return QString::number(n);
}
static QString vietWords(int n) {
    static const char *d[] = {"", "một", "hai", "ba", "bốn", "năm", "sáu", "bảy", "tám", "chín"};
    if (n < 10) return d[n];
    if (n < 100) {
        const int t = n / 10, u = n % 10;
        QString s = t == 1 ? QString("mười") : QString(d[t]) + " mươi";
        if (u == 1 && t > 1) s += " mốt";
        else if (u == 5) s += " lăm";
        else if (u) s += QString(" ") + d[u];
        return s;
    }
    if (n < 1000) return QString(d[n / 100]) + " trăm" + (n % 100 == 0 ? QString() : n % 100 < 10 ? QString(" linh ") + d[n % 100] : " " + vietWords(n % 100));
    return QString::number(n);
}

static QString numberText(int n, const QString &fmt) {
    if (fmt == "none") return QString();
    if (fmt == "ordinal" && n >= 0) {
        const int u = n % 10, t = n % 100;
        return QString::number(n) + (u == 1 && t != 11 ? "st" : u == 2 && t != 12 ? "nd" : u == 3 && t != 13 ? "rd" : "th");
    }
    if ((fmt == "cardinalText" || fmt == "ordinalText") && n > 0 && n < 1000000) {
        QString w = englishWords(n);
        if (fmt == "ordinalText") {
            const int cut = qMax(w.lastIndexOf(' '), w.lastIndexOf('-')) + 1;
            QString last = w.mid(cut);
            static const QHash<QString, QString> odd{{"one", "first"}, {"two", "second"}, {"three", "third"}, {"five", "fifth"},
                                                     {"eight", "eighth"}, {"nine", "ninth"}, {"twelve", "twelfth"}};
            last = odd.value(last, last.endsWith('y') ? last.chopped(1) + "ieth" : last + "th");
            w = w.left(cut) + last;
        }
        w[0] = w[0].toUpper();
        return w;
    }
    if (fmt == "vietnameseCounting" && n > 0 && n < 1000) return vietWords(n);
    if (fmt == "hex" && n >= 0) return QString::number(n, 16).toUpper();
    if (fmt == "numberInDash") return "- " + QString::number(n) + " -";
    if (fmt == "chicago" && n > 0) return QString((n - 1) / 4 + 1, QString("*†‡§").at((n - 1) % 4));
    if (fmt.startsWith("decimalEnclosedCircle") && n > 0 && n <= 20) return QString(QChar(0x2460 + n - 1));
    if (fmt == "decimalEnclosedParen" && n > 0 && n <= 20) return QString(QChar(0x2474 + n - 1));
    if (fmt == "decimalEnclosedFullstop" && n > 0 && n <= 20) return QString(QChar(0x2488 + n - 1));
    if (fmt == "lowerLetter" || fmt == "upperLetter") {
        const QString s = n > 0 ? QString((n - 1) / 26 + 1, QChar('a' + (n - 1) % 26)) : QString::number(n);
        return fmt == "upperLetter" ? s.toUpper() : s;
    }
    if (fmt == "lowerRoman" || fmt == "upperRoman") {
        static const int rv[] = {1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1};
        static const char *ro[] = {"m", "cm", "d", "cd", "c", "xc", "l", "xl", "x", "ix", "v", "iv", "i"};
        QString s;
        for (int k = 0, m = qBound(0, n, 3999); k < 13; k++) while (m >= rv[k]) { s += ro[k]; m -= rv[k]; }
        return fmt == "upperRoman" ? s.toUpper() : s;
    }
    if (fmt == "decimalZero" && n >= 0 && n < 10) return "0" + QString::number(n);
    if (fmt.startsWith("custom:0") && n >= 0) return QString::number(n).rightJustified(fmt.size() - 7, QLatin1Char('0'));
    // số chữ Hán (Trung, Đài, Nhật) và can chi
    if (fmt == "ideographTraditional" && n > 0 && n <= 10) return QString(QStringLiteral("甲乙丙丁戊己庚辛壬癸").at(n - 1));
    if (fmt == "ideographZodiac" && n > 0 && n <= 12) return QString(QStringLiteral("子丑寅卯辰巳午未申酉戌亥").at(n - 1));
    const bool legal = fmt == "chineseLegalSimplified";
    if (n > 0 && n < 10000 && (legal || fmt == "chineseCounting" || fmt == "chineseCountingThousand" || fmt == "japaneseCounting" ||
                               fmt == "taiwaneseCounting" || fmt == "taiwaneseCountingThousand")) {
        const QString digit = legal ? QStringLiteral("零壹贰叁肆伍陆柒捌玖") : QStringLiteral("〇一二三四五六七八九");
        const QString unit = legal ? QStringLiteral("拾佰仟") : QStringLiteral("十百千");
        QString out;
        bool gap = false;
        for (int k = 3, scale = 1000; k >= 0; k--, scale /= 10) {
            const int d = n / scale % 10;
            if (!d) { gap = !out.isEmpty(); continue; }
            if (gap && fmt != "japaneseCounting") out += legal ? QStringLiteral("零") : QStringLiteral("〇");
            gap = false;
            if (!(d == 1 && k == 1 && out.isEmpty() && !legal)) out += digit.at(d);  // mười một là 十一, không phải 一十一
            if (k) out += unit.at(k - 1);
        }
        return out;
    }
    return QString::number(n);
}

QFont qfontFor(const CharFmt &c) {
    QFont f(c.font);
    fitWidth(f);
    f.setPixelSize(qMax(1, qRound(c.size * K)));
    f.setBold(c.bold);
    f.setItalic(c.italic);
    f.setUnderline(c.underline);
    f.setStrikeOut(c.strike);
    f.setHintingPreference(QFont::PreferNoHinting);
    // phông "Black/Heavy" bị thay: phông thế không có nét rất đậm, dùng chữ đậm và nới ngang như bản gốc
    if ((c.font.endsWith(QLatin1String(" Black"), Qt::CaseInsensitive) || c.font.endsWith(QLatin1String(" Heavy"), Qt::CaseInsensitive)) &&
        !QFont::substitutes(c.font).isEmpty()) {
        f.setBold(true);
        if (c.font.compare(QLatin1String("Arial Black"), Qt::CaseInsensitive) == 0) f.setStretch(114);
    }
    return f;
}

static QTextCharFormat qfmt(const CharFmt &c) {
    QTextCharFormat t;
    t.setFont(qfontFor(c));
    const bool linked = !c.link.isEmpty() && !c.fileLink;  // liên kết người dùng vừa chèn
    QRgb col = c.color ? c.color : (linked ? qRgb(5, 99, 193) : qRgb(0, 0, 0));
    t.setForeground(QColor(col));
    if (linked) t.setFontUnderline(true);
    if (c.outline) { t.setTextOutline(QPen(QColor(col), 0.45 * K)); t.setForeground(QColor(Qt::white)); }
    if (c.vert) t.setVerticalAlignment(c.vert > 0 ? QTextCharFormat::AlignSuperScript : QTextCharFormat::AlignSubScript);
    // w:position: nâng (hoặc hạ) chữ tính bằng nửa point, giữ nguyên cỡ chữ
    if (const qsizetype at = c.rExtra.indexOf(QLatin1String("<w:position ")); at >= 0 && !c.vert) {
        const double half = c.rExtra.mid(at, 40).section('"', 1, 1).toDouble();
        const double height = QFontMetricsF(t.font()).height();
        if (half != 0 && height > 0) t.setBaselineOffset(qBound(-100.0, half / 2 * K / height * 100, 100.0));
    }
    if (c.track) {
        t.setFontLetterSpacingType(QFont::AbsoluteSpacing);
        t.setFontLetterSpacing(c.track / 20.0 * K);
    }
    if (c.caps) t.setFontCapitalization(c.caps == 1 ? QFont::AllUppercase : QFont::SmallCaps);
    if (!c.rExtra.isEmpty()) {  // chữ hoa nhỏ, chữ hoa, giãn chữ đọc từ tệp
        static const QRegularExpression small("<w:smallCaps(?![^>]*w:val=\"(0|false)\")"), caps("<w:caps(?![^>]*w:val=\"(0|false)\")"),
            space("<w:spacing [^>]*w:val=\"(-?\\d+)\"");
        if (c.rExtra.contains(small)) t.setFontCapitalization(QFont::SmallCaps);
        if (c.rExtra.contains(caps)) t.setFontCapitalization(QFont::AllUppercase);
        if (const auto m = space.match(c.rExtra); m.hasMatch()) {
            t.setFontLetterSpacingType(QFont::AbsoluteSpacing);
            t.setFontLetterSpacing(m.captured(1).toDouble() / 20 * K);
        }
    }
    return t;
}

// phông chữ Hán đơn cách của Word (SimSun, FangSong...): khoảng trắng rộng đúng nửa ô chữ; trả phần phải nới thêm
static double cjkSpaceExtra(const CharFmt &c) {
    static const QRegularExpression halfWidth(QStringLiteral("^(SimSun|NSimSun|SimHei|FangSong|KaiTi|仿宋|宋体|新宋体|黑体|楷体|MS Mincho|MS Gothic|ＭＳ 明朝|ＭＳ ゴシック)(_GB2312)?$"));
    if (!halfWidth.match(c.font).hasMatch()) return 0;
    const QFont own = qfontFor(c);
    return qMax(0.0, own.pixelSize() * 0.5 - QFontMetricsF(own).horizontalAdvance(QLatin1Char(' ')));
}

Editor::Editor(QWidget *parent) : QAbstractScrollArea(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_InputMethodEnabled);
    viewport()->setAttribute(Qt::WA_InputMethodEnabled);
    viewport()->setCursor(Qt::IBeamCursor);
    relayout();
}

namespace { double borderRoom(const ParaFmt &f, int sides); void joinBorders(QVector<Para> &paras);
// Các đoạn liền nhau khai viền/nền giống hệt nhau chung một khung (như Word)
bool sameParaBox(const Doc &doc, int a, int b) {
    if (a < 0 || b >= doc.blocks.size()) return false;
    const Block &x = doc.blocks[a], &y = doc.blocks[b];
    if (x.kind != Block::Text || y.kind != Block::Text || !x.para.pf.sect.isEmpty()) return false;
    const ParaFmt &m = x.para.pf, &n = y.para.pf;
    return (m.border || m.shading) && m.border == n.border && m.borderColor == n.borderColor && m.shading == n.shading &&
           m.bdr == n.bdr && m.indent == n.indent && m.indentRight == n.indentRight;
}
}  // đường kẻ đoạn ở đầu, chân trang
static CharFmt noteFormat(const Doc &doc, int id, CharFmt cf) {
    if (const auto it = doc.noteLook.constFind(id); it != doc.noteLook.cend()) {
        if (!it->first.isEmpty()) cf.font = it->first;
        if (it->second > 0) cf.size = it->second;
    }
    return cf;
}
void Editor::reset(const Doc &d) {
    doc = d;
    doc.normalize();
    readOnly = doc.protection == "readOnly" || doc.protection == "comments" || doc.protection == "forms";
    if (doc.protection == "trackedChanges") doc.tracking = true;
    cur = anc = first();
    undoStack.clear();
    redoStack.clear();
    modified = false;
    typingFmt = -1;
    lastMerge = 0;
    relayout();
    verticalScrollBar()->setValue(0);
    viewport()->update();
    emit stateChanged();
}

// ---------- truy cập ----------
Para &Editor::para(const Pos &p) {
    Block &b = doc.blocks[p.b];
    return b.kind == Block::Table ? b.cells[qBound(0, p.c, b.cells.size() - 1)] : b.para;
}
const Para *Editor::paraAt(const Pos &p) const {
    const Block &b = doc.blocks[p.b];
    if (b.kind == Block::Table) return &b.cells[qBound(0, p.c, b.cells.size() - 1)];
    return b.kind == Block::Text ? &b.para : nullptr;
}
bool Editor::rawAt(const Pos &p, const std::function<bool(const QString &)> &match, Pos *from, Pos *to, QString *raw) const {
    const Para *q = paraAt(p);
    if (!q) return false;
    for (const int at : {p.o, p.o - 1}) {
        if (at < 0 || at >= q->len()) continue;
        const int f = q->fmt[at];
        if (doc.formats[f].raw.isEmpty() || !match(doc.formats[f].raw)) continue;
        int a = at, z = at + 1;
        while (a > 0 && q->fmt[a - 1] == f) a--;
        while (z < q->len() && q->fmt[z] == f) z++;
        if (from) { *from = p; from->o = a; }
        if (to) { *to = p; to->o = z; }
        if (raw) *raw = doc.formats[f].raw;
        return true;
    }
    return false;
}
bool Editor::equationAt(const Pos &p, Pos *from, Pos *to, QString *raw) const {
    return rawAt(p, [](const QString &x) { return x.startsWith(QLatin1String("<m:oMath")); }, from, to, raw);
}
Pos Editor::lastPos() const {
    int b = doc.blocks.size() - 1;
    return {b, -1, doc.blocks[b].para.len()};
}

// Ghi chú "đã đổi định dạng" thuộc về chữ cũ, chữ mới gõ không mang theo.
static void dropFormatChange(CharFmt &f) {
    if (!f.rExtra.contains(QLatin1String("w:rPrChange"))) return;
    static const QRegularExpression change("<w:rPrChange\\b[^>]*/>|<w:rPrChange\\b[^>]*>.*?</w:rPrChange>",
                                           QRegularExpression::DotMatchesEverythingOption);
    f.rExtra.remove(change);
}

CharFmt Editor::currentFmt() const {
    const QString tracked = doc.tracking ? revNow(false) : QString();
    if (typingFmt >= 0) { CharFmt f = doc.formats[typingFmt]; f.raw.clear(); f.rev = tracked; f.cellPara = 0; if (doc.tracking) dropFormatChange(f); return f; }
    Pos p = qMin(cur, anc);
    const Para *q = paraAt(p);
    if (!q) return CharFmt();
    if (q->text.isEmpty()) { CharFmt f = doc.formats[q->endFmt]; f.rev = tracked; f.cellPara = 0; dropFormatChange(f); return f; }
    int i = qBound(0, hasSel() ? p.o : p.o - 1, q->len() - 1);
    // chữ mới không được mang theo trường, cước chú của ký tự bên cạnh
    int at = i;
    while (at >= 0 && !doc.formats[q->fmt[at]].raw.isEmpty()) at--;
    if (at < 0) { at = i; while (at < q->len() && !doc.formats[q->fmt[at]].raw.isEmpty()) at++; }
    CharFmt f = doc.formats[at < q->len() ? q->fmt[at] : q->endFmt];
    f.raw.clear();
    f.cellPara = 0;
    f.rev = tracked;
    if (!hasSel()) dropFormatChange(f);
    if (!hasSel()) f.link.clear();
    // gõ ở mép ô điều khiển nội dung thì không chui vào trong ô
    if (!hasSel() && !f.sdt.isEmpty() && (p.o <= 0 || p.o >= q->len() || doc.formats[q->fmt[p.o - 1]].sdt != doc.formats[q->fmt[p.o]].sdt))
        f.sdt.clear();
    return f;
}
ParaFmt Editor::currentPara() const {
    const Para *q = paraAt(cur);
    return q ? q->pf : ParaFmt();
}
int Editor::wordCount() const {
    int n = 0;
    static const QRegularExpression ws("\\s+");
    auto count = [&](const Para &p) {
        QString s;
        for (int i = 0; i < p.len(); i++) if (p.text[i] != TOKEN && !deletedAt(p, i)) s += p.text[i];
        n += s.split(ws, Qt::SkipEmptyParts).size();
    };
    for (const Block &b : doc.blocks) {
        if (b.kind == Block::Text) count(b.para);
        for (const Para &p : b.cells) count(p);
    }
    return n;
}

// ---------- hoàn tác ----------
// ---------- ngăn hoàn tác ----------
// So mọi trường được lưu trong tệp hoặc người dùng đổi được; các trường chỉ do dàn trang ghi (cache, lift, trim...)
// bỏ qua. THÊM TRƯỜNG MỚI vào Block, Para, ParaFmt, Picture, TableLook thì phải thêm ở đây, nếu không hoàn tác sẽ sót.
static bool sameParaFmt(const ParaFmt &a, const ParaFmt &b) {
#define EQ(f) a.f == b.f
    return EQ(align) && EQ(indent) && EQ(firstLine) && EQ(indentRight) && EQ(spacing) && EQ(before) && EQ(after) && EQ(keepNext) &&
           EQ(keepLines) && EQ(widow) && EQ(lineRule) && EQ(lineH) && EQ(list) && EQ(level) && EQ(dropCap) && EQ(shading) && EQ(border) &&
           EQ(borderColor) && EQ(bdr) && EQ(tabs) && EQ(contextual) && EQ(autoGap) && EQ(hr) && EQ(rtl) && EQ(markRev) && EQ(style) &&
           EQ(bookmark) && EQ(toc) && EQ(pStyle) && EQ(pStyleKind) && EQ(numId) && EQ(numList) && EQ(pExtra) && EQ(pAttrs) && EQ(sect) &&
           EQ(orig) && EQ(capXml);
}
static bool samePara(const Para &a, const Para &b) {
    return EQ(text) && EQ(fmt) && EQ(endFmt) && EQ(onDark) && sameParaFmt(a.pf, b.pf);
}
static bool sameLook(const TableLook &a, const TableLook &b) {
    return EQ(header) && EQ(known) && EQ(valign) && std::equal(a.mar, a.mar + 4, b.mar) && EQ(fill) && EQ(firstRow) && EQ(firstCol) &&
           EQ(lastRow) && EQ(band) && EQ(line) && EQ(headLine) && EQ(lineW) && EQ(headW) && EQ(lines) && EQ(bandEdges) && EQ(bandLine) &&
           EQ(bandEdgeW) && EQ(doubles) && EQ(dashed) && EQ(dotted) && std::equal(a.sideW, a.sideW + 6, b.sideW) &&
           std::equal(a.sideC, a.sideC + 6, b.sideC);
}
static bool samePicture(const Picture &a, const Picture &b) {
    return EQ(gfx) && EQ(prst) && EQ(bytes) && EQ(ext) && a.image.cacheKey() == b.image.cacheKey() && EQ(w) && EQ(h) && EQ(align) &&
           EQ(shape) && EQ(text) && EQ(alt) && EQ(fill) && EQ(line) && EQ(rot) && EQ(halign) && EQ(wrap) && EQ(x) && EQ(y) && EQ(z) &&
           EQ(hrel) && EQ(vrel) && EQ(valign) && EQ(ox) && EQ(oy) && EQ(lx) && EQ(ly) && EQ(orig) && EQ(origSig) && EQ(origRefs) && EQ(origText);
}
static bool sameBlock(const Block &a, const Block &b) {
    if (!(EQ(kind) && EQ(column) && EQ(join) && EQ(rows) && EQ(cols) && a.cells.size() == b.cells.size())) return false;
    if (!(samePara(a.para, b.para) && samePicture(a.pic, b.pic) && sameLook(a.look, b.look))) return false;
    for (qsizetype i = 0; i < a.cells.size(); i++)
        if (!samePara(a.cells[i], b.cells[i])) return false;
    return EQ(colFrac) && EQ(span) && EQ(vm) && EQ(tcExtra) && EQ(trPr) && EQ(tblPr) && EQ(gridXml) && EQ(gridFrac) && EQ(pbb) &&
           EQ(pbbStyle) && EQ(gridW) && EQ(sdt) && EQ(before) && EQ(after) && EQ(raw) && EQ(group) && EQ(groupSize) && EQ(sig);
#undef EQ
}

void Editor::History::push(const Snap &s) {
    if (!list.isEmpty()) {  // thu gọn bản đang trên cùng so với bản mới
        Snap &o = list.last();
        const qsizetype n = o.blocks.size(), m = s.blocks.size(), most = qMin(n, m);
        qsizetype head = 0, tail = 0;
        while (head < most && sameBlock(o.blocks[head], s.blocks[head])) head++;
        while (tail < most - head && sameBlock(o.blocks[n - 1 - tail], s.blocks[m - 1 - tail])) tail++;
        o.at = int(head);
        o.newCount = int(m - head - tail);
        o.blocks = o.blocks.mid(head, n - head - tail);
        o.blocks.squeeze();
        o.bytes = sizeof(Snap);
        auto weigh = [&](Para &p) {
            p.cache.reset();  // kết quả dàn dòng tốn bộ nhớ, dàn lại được
            o.bytes += sizeof(Para) + p.text.size() * 6;
        };
        for (Block &k : o.blocks) {
            o.bytes += sizeof(Block) + k.raw.size() * 2;
            weigh(k.para);
            for (Para &p : k.cells) weigh(p);
        }
        if (o.formats.size() <= s.formats.size() && std::equal(o.formats.cbegin(), o.formats.cend(), s.formats.cbegin())) {
            o.formatCount = int(o.formats.size());
            o.formats = {};
        } else o.bytes += o.formats.size() * qsizetype(sizeof(CharFmt));
        if (o.comments.constData() != s.comments.constData()) o.bytes += o.comments.size() * qsizetype(sizeof(Comment) + 200);
        if (o.cellParas.constData() != s.cellParas.constData()) o.bytes += o.cellParas.size() * qsizetype(sizeof(ParaFmt));
        total += o.bytes;
    }
    list.append(s);
    while (list.size() > 1 && (total > (qsizetype(200) << 20) || list.size() > 20000)) total -= list.takeFirst().bytes;
}

Editor::Snap Editor::History::takeLast() {
    Snap s = list.takeLast();
    if (!list.isEmpty()) {  // dựng lại bản đầy đủ cho bản bên dưới
        Snap &o = list.last();
        total -= o.bytes;
        o.bytes = 0;
        QVector<Block> all;
        all.reserve(s.blocks.size() - o.newCount + o.blocks.size());
        for (qsizetype i = 0; i < o.at; i++) all.append(s.blocks[i]);
        all += o.blocks;
        for (qsizetype i = o.at + o.newCount; i < s.blocks.size(); i++) all.append(s.blocks[i]);
        o.blocks = all;
        o.at = -1;
        if (o.formatCount < 0)  // định dạng đã bị sửa tại chỗ (đổi chủ đề...): bỏ kết quả dàn dòng cũ
            for (Block &k : o.blocks) {
                k.para.cache.reset();
                for (Para &p : k.cells) p.cache.reset();
            }
        if (o.formatCount >= 0) o.formats = s.formats.mid(0, o.formatCount);
        o.formatCount = -1;
    }
    return s;
}

void Editor::change(std::function<void()> fn, int mergeKind) {
    if (readOnly) { emit notice(L("Tài liệu đang ở chế độ chỉ đọc")); return; }
    if (!(mergeKind && mergeKind == lastMerge)) {
        undoStack.push(snap());
    }
    lastMerge = mergeKind;
    redoStack.clear();
    fn();
    doc.normalize();
    doc.renumber();
    modified = true;
    relayout();
    ensureVisible();
    viewport()->update();
    emit stateChanged();
}
void Editor::restore(const Snap &s) {
    doc.blocks = s.blocks; doc.header = s.header; doc.footer = s.footer;
    doc.pageNum = s.pageNum; doc.diffFirst = s.diffFirst; cur = s.cur; anc = s.anc;
    doc.page = s.page; doc.theme = s.theme; doc.formats = s.formats; doc.comments = s.comments;
    doc.notes = s.notes; doc.noteRaw = s.noteRaw; doc.finalPgNum = s.finalPgNum; doc.finalType = s.finalType; doc.cellParas = s.cellParas;
    modified = true;
    lastMerge = 0;
    typingFmt = -1;
    relayout();
    ensureVisible();
    viewport()->update();
    emit stateChanged();
}
void Editor::undo() {
    if (readOnly || undoStack.isEmpty()) return;
    redoStack.push(snap());
    restore(undoStack.takeLast());
}
void Editor::redo() {
    if (redoStack.isEmpty()) return;
    undoStack.push(snap());
    restore(redoStack.takeLast());
}

// Vị trí nằm trong phần mã của một trường (giữa begin và separate/end) thì đẩy ra trước trường: chữ gõ hay dán vào đó
// sẽ thành một phần của mã.
static int outOfFieldCode(const Doc &d, const Para &p, int at) {
    QVector<QPair<int, bool>> open;  // vị trí begin trong đoạn, đã tới phần kết quả chưa
    for (int i = 0; i < qMin(at, p.len()); i++) {
        if (p.text[i] != TOKEN) continue;
        const QString &r = d.formats[p.fmt[i]].raw;
        const int begins = r.count(QLatin1String("fldCharType=\"begin\"")), ends = r.count(QLatin1String("fldCharType=\"end\""));
        for (int k = 0; k < begins - ends; k++) open.append({i, r.contains(QLatin1String("fldCharType=\"separate\""))});
        if (!begins && r.contains(QLatin1String("fldCharType=\"separate\"")) && !open.isEmpty()) open.last().second = true;
        for (int k = 0; k < ends - begins && !open.isEmpty(); k++) open.removeLast();
    }
    for (const auto &f : open) if (!f.second) return f.first;
    return at;
}

// ---------- di chuyển ----------
// Ký tự i và i+1 cùng thuộc một phần giữ nguyên (không tách được)
static bool sameUnit(const Doc &d, const Para &p, int i) {
    return i >= 0 && i + 1 < p.len() && p.text[i] != TOKEN && p.text[i + 1] != TOKEN && p.fmt[i] == p.fmt[i + 1] &&
           !d.formats[p.fmt[i]].raw.isEmpty();
}
bool Editor::step(Pos &p, int dir) const {
    const Para *q = paraAt(p);
    if (q) {
        int o = p.o;
        while (dir > 0 ? (o < q->len() && q->text[o] == TOKEN) : (o > 0 && q->text[o - 1] == TOKEN)) o += dir;
        if (dir > 0 ? o < q->len() : o > 0) {
            o += dir;
            if (o > 0 && o < q->len() && q->text[o].isLowSurrogate()) o += dir;
            while (sameUnit(doc, *q, o - 1)) o += dir;
            p.o = o;
            return true;
        }
    }
    const Block &b = doc.blocks[p.b];
    if (b.kind == Block::Table) {
        int c = p.c + dir;
        while (c >= 0 && c < b.cells.size() && b.covered(c)) c += dir;
        if (c >= 0 && c < b.cells.size()) {
            p.c = c;
            p.o = dir > 0 ? 0 : b.cells[c].len();
            return true;
        }
    }
    int nb = p.b + dir;
    while (nb >= 0 && nb < doc.blocks.size() && doc.blocks[nb].floating()) nb += dir;
    if (nb < 0 || nb >= doc.blocks.size()) return false;
    const Block &n = doc.blocks[nb];
    p.b = nb;
    p.c = n.kind == Block::Table ? (dir > 0 ? 0 : n.lastCell()) : -1;
    const Para *m = paraAt(p);
    p.o = (dir > 0 || !m) ? 0 : m->len();
    return true;
}
void Editor::moveTo(const Pos &p, bool keep) {
    cur = p;
    if (!keep) anc = p;
    typingFmt = -1;
    lastMerge = 0;
    ensureVisible();
    viewport()->update();
    emit stateChanged();
}
void Editor::select(const Pos &a, const Pos &c) {
    anc = a;
    moveTo(c, true);
}
void Editor::selectAll() {
    Pos a = first();
    select(a, lastPos());
}

// ---------- sửa văn bản ----------
void Editor::delRange(Pos a, Pos z, bool keepFloats) {
    if (keepFloats) {  // gộp đoạn bằng Backspace/Delete không được làm mất hình nổi nằm giữa
        QVector<Block> kept;
        for (int b = z.b - 1; b > a.b; b--)
            if (doc.blocks[b].floating()) { kept.prepend(doc.blocks[b]); doc.blocks.remove(b); z.b--; }
        delRange(a, z);
        for (int i = 0; i < kept.size(); i++) doc.blocks.insert(cur.b + i, kept[i]);
        cur.b += kept.size();
        anc = cur;
        return;
    }
    if (const Para *q = paraAt(a)) while (a.o > 0 && sameUnit(doc, *q, a.o - 1)) a.o--;
    if (const Para *q = paraAt(z)) while (sameUnit(doc, *q, z.o - 1)) z.o++;
    if (doc.tracking && textual(a) && textual(z)) { trackDelete(a, z); return; }
    if (a.b == z.b && a.c == z.c) {
        if (textual(a)) para(a).remove(a.o, z.o - a.o);
        else doc.blocks.remove(a.b);
        cur = anc = a;
        if (a.b >= doc.blocks.size()) { doc.normalize(); cur = anc = lastPos(); }
        return;
    }
    Block &A = doc.blocks[a.b];
    if (a.b == z.b) {  // nhiều ô trong một bảng: chỉ xoá chữ
        for (int c = a.c; c <= z.c; c++) {
            Para &p = A.cells[c];
            int from = c == a.c ? a.o : 0, to = c == z.c ? z.o : p.len();
            p.remove(from, to - from);
        }
        cur = anc = a;
        return;
    }
    Block &Z = doc.blocks[z.b];
    bool merge = A.kind == Block::Text && Z.kind == Block::Text;
    Para tail;
    if (merge) tail = Z.para.mid(z.o, Z.para.len() - z.o);
    int removeFrom = a.b + 1, removeTo = z.b - 1;
    if (A.kind == Block::Text) A.para.remove(a.o, A.para.len() - a.o);
    else if (A.kind == Block::Table && a.c == 0 && a.o == 0) removeFrom = a.b;    // chọn trọn bảng -> xoá bảng
    else if (A.kind == Block::Table) {
        for (int c = a.c; c < A.cells.size(); c++) A.cells[c].remove(c == a.c ? a.o : 0, A.cells[c].len() - (c == a.c ? a.o : 0));
    } else removeFrom = a.b;
    if (merge) { A.para.append(tail); A.para.pf.sect = Z.para.pf.sect; removeTo = z.b; }
    else if (Z.kind == Block::Text) Z.para.remove(0, z.o);
    else if (Z.kind == Block::Table && !(z.c >= Z.lastCell() && z.o == Z.cells[Z.lastCell()].len())) {
        for (int c = 0; c <= z.c; c++) Z.cells[c].remove(0, c == z.c ? z.o : Z.cells[c].len());
    } else removeTo = z.b;  // ảnh, ngắt trang hoặc bảng được chọn trọn
    if (removeTo >= removeFrom) doc.blocks.remove(removeFrom, removeTo - removeFrom + 1);
    doc.normalize();
    if (removeFrom == a.b) {
        int b = qMin(a.b, doc.blocks.size() - 1);
        a = {b, doc.blocks[b].kind == Block::Table ? 0 : -1, 0};
    }
    cur = anc = a;
}
void Editor::deleteSelection() {
    if (!hasSel()) return;
    change([&] { delRange(qMin(cur, anc), qMax(cur, anc)); });
}
void Editor::insertText(const QString &s, int mergeKind) {
    int f = typingFmt;
    change([&] {
        CharFmt cf = currentFmt();
        if (hasSel()) delRange(qMin(cur, anc), qMax(cur, anc));
        if (!textual(cur) && doc.blocks[cur.b].floating()) {  // đang chọn hình nổi: gõ vào đoạn neo
            while (cur.b + 1 < doc.blocks.size() && doc.blocks[cur.b].floating()) cur.b++;
            cur.c = doc.blocks[cur.b].kind == Block::Table ? 0 : -1;
            cur.o = 0;
        }
        if (!textual(cur)) {
            doc.blocks.insert(cur.b + 1, Block());
            cur = {cur.b + 1, -1, 0};
        }
        Para &p = para(cur);
        CharFmt use = f >= 0 ? doc.formats[f] : cf;
        use.raw.clear();
        use.rev = cf.rev;
        int id = doc.intern(use);
        QString t = s;
        t.replace("\r\n", "\n").replace('\r', '\n').remove(TOKEN);
        {  // không chen vào giữa một phần giữ nguyên, không gõ lấn vào kết quả trường
            const Para &q = para(cur);
            while (sameUnit(doc, q, cur.o - 1)) cur.o++;
            while (cur.o < q.len() && q.text[cur.o] == TOKEN && doc.formats[q.fmt[cur.o]].raw.contains("fldCharType=\"end\"")) cur.o++;
            cur.o = outOfFieldCode(doc, q, cur.o);
        }
        const QStringList parts = t.split('\n');
        for (int i = 0; i < parts.size(); i++) {
            if (i) {
                if (cur.c >= 0) { para(cur).insert(cur.o, QString(QChar::LineSeparator), id); cur.o++; }
                else {
                    Block nb;
                    nb.para = para(cur).mid(cur.o, para(cur).len() - cur.o);
                    nb.para.pf.bookmark.clear();
                    para(cur).remove(cur.o, para(cur).len() - cur.o);
                    para(cur).endFmt = id;
                    para(cur).pf.sect.clear();
                    doc.blocks.insert(cur.b + 1, nb);
                    cur = {cur.b + 1, -1, 0};
                }
            }
            para(cur).insert(cur.o, parts[i], id);
            cur.o += parts[i].size();
        }
        Q_UNUSED(p);
        anc = cur;
    }, mergeKind);
    typingFmt = f;
}
void Editor::newParagraph() {
    change([&] {
        if (hasSel()) delRange(qMin(cur, anc), qMax(cur, anc));
        if (!textual(cur)) {
            doc.blocks.insert(cur.b + 1, Block());
            cur = anc = {cur.b + 1, -1, 0};
            return;
        }
        int f = doc.intern(currentFmt());
        if (cur.b == 0 && cur.c == 0 && cur.o == 0 && inTable()) {
            doc.blocks.insert(0, Block());
            cur = anc = {0, -1, 0};
            return;
        }
        if (cur.c >= 0) {  // đoạn mới trong ô bảng
            Para &cp = para(cur);
            CharFmt mark = doc.formats[f];
            doc.cellParas << segmentPara(cp, cur.o);
            mark.cellPara = doc.cellParas.size();
            cp.insert(cur.o, QString(PARA_SEP), doc.intern(mark));
            cur.o++;
            anc = cur;
            return;
        }
        Para &p = doc.blocks[cur.b].para;
        if (p.pf.list && p.text.isEmpty()) {  // Enter ở mục rỗng: thoát danh sách
            if (p.pf.level) p.pf.level--; else p.pf.list = 0;
            p.touch();
            return;
        }
        Block nb;
        nb.sdt = doc.blocks[cur.b].sdt;  // xuống dòng trong ô điều khiển thì vẫn ở trong
        nb.para = p.mid(cur.o, p.len() - cur.o);
        nb.para.pf.bookmark.clear();
        nb.para.pf.dropCap = 0;
        bool atEnd = true;
        for (int i = cur.o; i < p.len(); i++) if (p.text[i] != TOKEN) atEnd = false;
        p.remove(cur.o, p.len() - cur.o);
        p.endFmt = f;
        p.pf.sect.clear();
        if (nb.para.text.isEmpty()) nb.para.endFmt = f;
        if (atEnd) nb.para.pf.toc = 0;
        if (atEnd && p.pf.style >= H1) {  // sau tiêu đề là đoạn thường
            CharFmt c = doc.formats[f];
            styleInto(Normal, nb.para.pf, c);
            nb.para.endFmt = doc.intern(c);
        }
        if (doc.tracking) doc.blocks[cur.b].para.pf.markRev = revNow(false);
        doc.blocks.insert(cur.b + 1, nb);
        cur = anc = {cur.b + 1, -1, 0};
    });
    typingFmt = -1;
}
void Editor::backspace(bool forward, bool word) {
    if (hasSel()) {
        Pos a = qMin(cur, anc), z = qMax(cur, anc);
        const Block &t = doc.blocks[a.b];
        if (a.b == z.b && t.kind == Block::Table && a.c == 0 && a.o == 0 && z.c >= t.lastCell() && z.o == t.cells[t.lastCell()].len())
            tableOp(4);  // chọn cả bảng rồi xoá
        else deleteSelection();
        return;
    }
    const Para *q = paraAt(cur);
    if (q) {  // đi qua các ký tự ẩn để xoá đúng chữ nhìn thấy
        while (forward ? (cur.o < q->len() && q->text[cur.o] == TOKEN) : (cur.o > 0 && q->text[cur.o - 1] == TOKEN)) cur.o += forward ? 1 : -1;
        if (doc.tracking) while (deletedAt(*q, forward ? cur.o : cur.o - 1)) cur.o += forward ? 1 : -1;
        anc = cur;
    }
    if (!forward && cur.o == 0 && q) {
        if (cur.c < 0 && (q->pf.list || q->pf.indent > 0 || q->pf.firstLine > 0)) {
            change([&] {
                Para &p = para(cur);
                if (p.pf.list) p.pf.list = 0;
                else if (p.pf.firstLine > 0) p.pf.firstLine = 0;
                else p.pf.indent = qMax(0.0, p.pf.indent - 36);
                p.touch();
            });
            return;
        }
        if (cur.c >= 0) return;
    }
    if (forward && q && cur.c >= 0 && cur.o == q->len()) return;
    if (!q) {  // đang đứng ở ảnh / ngắt trang
        change([&] {
            doc.blocks.remove(cur.b);
            doc.normalize();
            int b = qMin(cur.b, doc.blocks.size() - 1);
            cur = anc = {b, doc.blocks[b].kind == Block::Table ? 0 : -1, 0};
        });
        return;
    }
    Pos other = cur;
    if (word && q->len()) {
        int o = cur.o, d = forward ? 1 : -1;
        auto at = [&](int i) { return q->text[forward ? i : i - 1]; };
        while ((forward ? o < q->len() : o > 0) && at(o).isSpace()) o += d;
        while ((forward ? o < q->len() : o > 0) && !at(o).isSpace()) o += d;
        other.o = o;
    }
    if (other == cur && !step(other, forward ? 1 : -1)) return;
    Pos a = qMin(cur, other), z = qMax(cur, other);
    if (a.b != z.b) {
        const Block &A = doc.blocks[a.b], &Z = doc.blocks[z.b];
        if (A.kind == Block::Table || Z.kind == Block::Table) {  // không xoá xuyên bảng
            const Block &here = doc.blocks[cur.b];
            if (here.kind == Block::Text && here.para.text.isEmpty() && cur.b + 1 < doc.blocks.size())
                change([&] { doc.blocks.remove(cur.b); cur = anc = other.b > cur.b ? Pos{other.b - 1, other.c, other.o} : other; });
            else moveTo(other, false);
            return;
        }
        if (A.kind != Block::Text || Z.kind != Block::Text) {
            int victim = doc.blocks[other.b].kind != Block::Text ? other.b : cur.b;
            change([&] {
                doc.blocks.remove(victim);
                if (cur.b > victim) cur.b--;
                doc.normalize();
                anc = cur;
                if (cur.b >= doc.blocks.size()) cur = anc = lastPos();
            });
            return;
        }
    }
    change([&] { delRange(a, z, true); }, word ? 0 : (forward ? 3 : 2));
}

// ---------- định dạng ----------
void Editor::forParas(std::function<void(const Pos &, Para &, int, int)> fn) {
    Pos a = qMin(cur, anc), z = qMax(cur, anc);
    for (int b = a.b; b <= z.b; b++) {
        Block &bl = doc.blocks[b];
        if (bl.kind == Block::Text) {
            fn({b, -1, 0}, bl.para, b == a.b ? a.o : 0, b == z.b ? z.o : bl.para.len());
        } else if (bl.kind == Block::Table) {
            int c0 = b == a.b ? a.c : 0, c1 = b == z.b ? z.c : bl.cells.size() - 1;
            for (int c = c0; c <= c1; c++)
                fn({b, c, 0}, bl.cells[c], (b == a.b && c == a.c) ? a.o : 0, (b == z.b && c == z.c) ? z.o : bl.cells[c].len());
        }
    }
}
void Editor::formatChars(std::function<void(CharFmt &)> fn) {
    if (!hasSel()) {  // áp cho chữ sắp gõ
        CharFmt f = currentFmt();
        fn(f);
        const Para *q = paraAt(cur);
        if (q && q->text.isEmpty()) change([&] { para(cur).endFmt = doc.intern(f); para(cur).touch(); });
        typingFmt = doc.intern(f);
        emit stateChanged();
        return;
    }
    change([&] {
        forParas([&](const Pos &, Para &p, int from, int to) {
            for (int i = from; i < to; i++) {
                CharFmt f = doc.formats[p.fmt[i]];
                fn(f);
                p.fmt[i] = doc.intern(f);
            }
            if (to == p.len()) {
                CharFmt f = doc.formats[p.endFmt];
                fn(f);
                p.endFmt = doc.intern(f);
            }
            p.touch();
        });
    });
}
const ParaFmt &Editor::segmentPara(const Para &p, int at) const {
    for (int i = qMin(at, p.len()) - 1; i >= 0; i--)
        if (p.text[i] == PARA_SEP) {
            const int n = doc.formats[p.fmt[i]].cellPara;
            if (n > 0 && n <= doc.cellParas.size()) return doc.cellParas[n - 1];
            break;
        }
    return p.pf;
}
void Editor::formatSegments(Para &p, const std::function<void(ParaFmt &)> &fn) {
    fn(p.pf);
    for (int i = 0; i < p.len(); i++) {
        if (p.text[i] != PARA_SEP) continue;
        CharFmt c = doc.formats[p.fmt[i]];
        if (c.cellPara <= 0 || c.cellPara > doc.cellParas.size()) continue;
        ParaFmt q = doc.cellParas[c.cellPara - 1];
        fn(q);
        doc.cellParas << q;  // bản mới: bản cũ còn dùng cho hoàn tác
        c.cellPara = doc.cellParas.size();
        p.fmt[i] = doc.intern(c);
    }
    p.touch();
}
void Editor::formatParas(std::function<void(ParaFmt &)> fn) {
    change([&] { forParas([&](const Pos &, Para &p, int, int) { formatSegments(p, fn); }); });
}
void Editor::styleInto(int s, ParaFmt &p, CharFmt &c) const {
    const auto def = doc.styleDefs.constFind(styleId(s));
    if (def == doc.styleDefs.constEnd()) { applyStyle(s, p, c, doc.theme); return; }
    const ParaFmt old = p;
    p = def->par;
    p.style = s;
    p.pStyleKind = s;
    p.bookmark = old.bookmark; p.sect = old.sect; p.pAttrs = old.pAttrs; p.markRev = old.markRev;
    c = def->chr;
}
void Editor::setStyle(int s) {
    change([&] {
        forParas([&](const Pos &, Para &p, int, int) {
            // chữ đậm, nghiêng... người dùng tự đặt khác với kiểu cũ thì giữ (như Word)
            const auto oldDef = doc.styleDefs.constFind(p.pf.pStyle.isEmpty() ? QString("Normal") : p.pf.pStyle);
            ParaFmt was;
            CharFmt wasChar;
            if (oldDef != doc.styleDefs.constEnd()) wasChar = oldDef->chr;
            else applyStyle(p.pf.style, was, wasChar, doc.theme);
            ParaFmt np = p.pf;
            CharFmt styled;
            styleInto(s, np, styled);
            const bool fromFile = doc.styleDefs.contains(styleId(s));
            auto conv = [&](int id) {
                const CharFmt f = doc.formats[id];
                CharFmt n;
                if (fromFile) {
                    n = styled;
                    n.link = f.link; n.fileLink = f.fileLink; n.comment = f.comment; n.raw = f.raw; n.sdt = f.sdt; n.rev = f.rev;
                    n.rAttrs = f.rAttrs; n.rExtra = f.rExtra; n.hAttrs = f.hAttrs; n.cellPara = f.cellPara;
                    if (f.bold != wasChar.bold) n.bold = f.bold;
                    if (f.italic != wasChar.italic) n.italic = f.italic;
                    if (f.underline != wasChar.underline) n.underline = f.underline;
                    if (f.strike != wasChar.strike) n.strike = f.strike;
                    if (f.highlight != wasChar.highlight) n.highlight = f.highlight;
                    if (f.vert != wasChar.vert) n.vert = f.vert;
                } else {
                    n = f;
                    ParaFmt tmp;
                    applyStyle(s, tmp, n, doc.theme);
                    n.orig.clear();
                }
                return doc.intern(n);
            };
            formatSegments(p, [&](ParaFmt &q) {
                CharFmt unused;
                styleInto(s, q, unused);
            });
            for (int &id : p.fmt) id = conv(id);
            p.endFmt = conv(p.endFmt);
            p.touch();
        });
    });
    typingFmt = -1;
}
void Editor::clearFormatting() {
    change([&] {
        forParas([&](const Pos &, Para &p, int from, int to) {
            if (!hasSel()) { from = 0; to = p.len(); }
            CharFmt normal;
            ParaFmt base = p.pf;
            styleInto(Normal, base, normal);
            int plain = doc.intern(normal);
            for (int i = from; i < to; i++) {
                const CharFmt old = doc.formats[p.fmt[i]];
                CharFmt n = normal;  // như Word: giữ liên kết, bình luận, ô điều khiển, dấu sửa
                n.raw = old.raw;
                n.cellPara = old.cellPara;
                n.link = old.link; n.fileLink = old.fileLink; n.hAttrs = old.hAttrs; n.comment = old.comment; n.sdt = old.sdt; n.rev = old.rev;
                if (!old.raw.isEmpty()) n.vert = old.vert;
                p.fmt[i] = doc.intern(n);
            }
            if (from == 0 && to == p.len()) {
                p.endFmt = plain;
                const QString bm = p.pf.bookmark, sect = p.pf.sect;
                p.pf = base;
                p.pf.bookmark = bm;
                p.pf.sect = sect;
            }
            p.touch();
        });
    });
    typingFmt = -1;
}
void Editor::changeCase(int mode) {  // 0 Câu, 1 thường, 2 HOA, 3 Mỗi Từ, 4 đẢO
    if (!hasSel()) return;
    change([&] {
        forParas([&](const Pos &, Para &p, int from, int to) {
            bool start = true;
            for (int i = 0; i < to; i++) {
                QChar ch = p.text[i];
                if (i >= from) {
                    QChar n = ch;
                    if (mode == 0) n = start ? ch.toUpper() : ch.toLower();
                    else if (mode == 1) n = ch.toLower();
                    else if (mode == 2) n = ch.toUpper();
                    else if (mode == 3) n = (i == 0 || p.text[i - 1].isSpace() || p.text[i - 1] == '(') ? ch.toUpper() : ch.toLower();
                    else n = ch.isUpper() ? ch.toLower() : ch.toUpper();
                    p.text[i] = n;
                }
                if (ch.isLetterOrNumber()) start = false;
                else if (ch == '.' || ch == '!' || ch == '?') start = true;
            }
            p.touch();
        });
    });
}
void Editor::sortParagraphs() {
    Pos a = qMin(cur, anc), z = qMax(cur, anc);
    if (a.b == z.b) return;
    for (int b = a.b; b <= z.b; b++)
        if (doc.blocks[b].kind != Block::Text) return;
    change([&] {
        QCollator col(QLocale(QLocale::Vietnamese, QLocale::Vietnam));
        col.setNumericMode(true);
        std::stable_sort(doc.blocks.begin() + a.b, doc.blocks.begin() + z.b + 1,
                         [&](const Block &x, const Block &y) { return col.compare(x.para.text, y.para.text) < 0; });
        anc = {a.b, -1, 0};
        cur = {z.b, -1, doc.blocks[z.b].para.len()};
    });
}

// ---------- chèn ----------
void Editor::insertBlock(const Block &b) {
    if (inTable() && (b.kind == Block::Table || (b.kind == Block::Image && b.pic.shape < 0 && b.pic.wrap == 0))) {
        insertIntoCell(b);
        return;
    }
    change([&] {
        if (hasSel()) delRange(qMin(cur, anc), qMax(cur, anc));
        int at = cur.b + 1;
        if (inTable()) {
            emit notice(L("Đã chèn ngay sau bảng"));
            if (b.kind == Block::Table) doc.blocks.insert(at++, Block());
        } else if (doc.blocks[cur.b].kind == Block::Text) {
            Para &p = doc.blocks[cur.b].para;
            if (cur.o == 0) at = cur.b;
            else if (cur.o < p.len()) {
                Block rest;
                rest.para = p.mid(cur.o, p.len() - cur.o);
                p.remove(cur.o, p.len() - cur.o);
                p.pf.sect.clear();
                doc.blocks.insert(cur.b + 1, rest);
            }
        }
        doc.blocks.insert(at, b);
        if (b.kind == Block::Table) cur = {at, 0, 0};
        else {
            if (at + 1 >= doc.blocks.size() || doc.blocks[at + 1].kind != Block::Text) {
                Block n;
                doc.blocks.insert(at + 1, n);
            }
            cur = {at + 1, -1, 0};
        }
        anc = cur;
    });
}
void Editor::insertPageBreak() {
    Block b;
    b.kind = Block::Break;
    insertBlock(b);
}
void Editor::insertColumnBreak() {
    Block b;
    b.kind = Block::Break;
    b.column = true;
    insertBlock(b);
}
void Editor::insertFloat(Picture pic) {
    change([&] {
        if (hasSel()) delRange(qMin(cur, anc), qMax(cur, anc));
        // neo vào đoạn đang đứng; trong bảng thì neo ngay sau bảng
        int at = doc.blocks[cur.b].kind == Block::Text ? cur.b : cur.b + 1;
        if (inTable()) emit notice(L("Đã đặt hình ngay sau bảng"));
        Block b;
        b.kind = Block::Image;
        b.pic = pic;
        for (const Block &o : doc.blocks) if (o.floating()) b.pic.z = qMax(b.pic.z, o.pic.z + 1);
        b.pic.x = qMax(0.0, (doc.page.colW() - pic.w) / 2);
        doc.blocks.insert(at, b);
        if (at + 1 >= doc.blocks.size()) doc.blocks.append(Block());
        cur = anc = {at, -1, 0};
    });
}
QRectF Editor::objectRect(int b, int *page) const {
    for (const Deco &d : boxes)
        if (d.b == b && doc.blocks[b].kind == Block::Image) {
            if (page) *page = d.page;
            return d.r;
        }
    return {};
}
// Neo hình vào đoạn nằm ngay tại mép trên của nó (giống Word), giữ nguyên vị trí trên trang.
void Editor::reanchor() {
    if (!selectedObject() || !doc.blocks[cur.b].floating()) return;
    int page = 0;
    const QRectF r = objectRect(cur.b, &page);
    if (r.isNull()) return;
    int target = -1;
    double targetY = 0;
    for (const Placed &l : lines) {
        if (l.page != page || l.c >= 0 || l.line != 0 || doc.blocks[l.b].kind != Block::Text) continue;
        if (target < 0 || l.y <= r.top() + 1) { target = l.b; targetY = l.y; }
    }
    if (target < 0) return;
    const Block moved = doc.blocks[cur.b];
    doc.blocks.remove(cur.b);
    if (cur.b < target) target--;
    doc.blocks.insert(target, moved);
    doc.blocks[target].pic.y = (r.top() - targetY) / K;
    cur = anc = {target, -1, 0};
    relayout();
}
void Editor::setWrap(int wrap) {
    if (!selectedObject()) return;
    change([&] {
        const QRectF r = objectRect(cur.b);
        Picture &p = doc.blocks[cur.b].pic;
        if (p.wrap == 0 && wrap != 0 && !r.isNull()) {
            p.x = qMax(0.0, r.left() / K - doc.page.left);
            p.y = 0;
        }
        p.wrap = wrap;
    });
}
void Editor::placeObject(int h, int v) {
    if (!selectedObject()) return;
    if (!doc.blocks[cur.b].floating()) setWrap(1);
    change([&] {
        Picture &p = doc.blocks[cur.b].pic;
        if (h >= 0) p.x = h * (doc.page.colW() - p.w) / 2;
        if (v >= 0) {
            relayout();
            const double target = doc.page.top + v * (doc.page.h - doc.page.top - doc.page.bottom - p.h) / 2;
            p.y += target - objectRect(cur.b).top() / K;
            relayout();
            reanchor();
        }
    });
}
void Editor::zOrder(int dir) {
    if (!selectedObject() || !doc.blocks[cur.b].floating()) return;
    change([&] {
        int lo = 0, hi = 0;
        for (const Block &o : doc.blocks) if (o.floating()) { lo = qMin(lo, o.pic.z); hi = qMax(hi, o.pic.z); }
        doc.blocks[cur.b].pic.z = dir > 0 ? hi + 1 : lo - 1;
    });
}
void Editor::rotateObject(double deg) {
    if (!selectedObject()) return;
    change([&] { Picture &p = doc.blocks[cur.b].pic; p.rot = std::fmod(p.rot + deg + 360.0, 360.0); });
}
void Editor::addComment(const QString &author, const QString &text) {
    if (!hasSel() || text.trimmed().isEmpty()) return;
    const int id = doc.comments.size() + 1;
    change([&] {
        doc.comments.append({author, text});
        forParas([&](const Pos &, Para &p, int from, int to) {
            for (int i = from; i < to; i++) {
                CharFmt f = doc.formats[p.fmt[i]];
                f.comment = id;
                p.fmt[i] = doc.intern(f);
            }
            p.touch();
        });
    });
}
void Editor::removeComment(int index) {
    if (index < 0 || index >= doc.comments.size()) return;
    change([&] {
        // câu trả lời đi kèm (cùng vùng) được giữ lại: một câu nhận vùng, các câu còn lại đi theo nó
        QVector<int> rest = doc.comments[index].with;
        rest.removeAll(index + 1);
        const int heir = rest.isEmpty() ? 0 : rest.takeFirst();
        if (heir && heir <= doc.comments.size()) doc.comments[heir - 1].with += rest;
        doc.comments.remove(index);
        for (Comment &c : doc.comments) {
            c.with.removeAll(index + 1);
            for (int &m : c.with) if (m > index + 1) m--;
        }
        QVector<int> map(doc.formats.size());
        const int n = doc.formats.size();
        for (int i = 0; i < n; i++) {
            CharFmt f = doc.formats[i];
            if (f.comment == index + 1) f.comment = heir > index + 1 ? heir - 1 : heir;
            else if (f.comment > index + 1) f.comment--;
            map[i] = i;
            if (f.comment != doc.formats[i].comment) map[i] = doc.intern(f);
        }
        auto fix = [&](Para &p) {
            for (int &id : p.fmt) if (id < n) id = map[id];
            if (p.endFmt < n) p.endFmt = map[p.endFmt];
            p.touch();
        };
        for (Block &b : doc.blocks) { fix(b.para); for (Para &p : b.cells) fix(p); }
    });
    typingFmt = -1;
}
void Editor::insertBlankPage() {
    if (inTable()) { emit notice(L("Đặt con trỏ ngoài bảng để chèn trang trống")); return; }
    change([&] {
        if (hasSel()) delRange(qMin(cur, anc), qMax(cur, anc));
        Block br;
        br.kind = Block::Break;
        int at = cur.b;
        if (doc.blocks[cur.b].kind == Block::Text) {
            Para &p = doc.blocks[cur.b].para;
            Block rest;
            rest.para = p.mid(cur.o, p.len() - cur.o);
            p.remove(cur.o, p.len() - cur.o);
            p.pf.sect.clear();
            at = cur.b + 1;
            doc.blocks.insert(at, br);
            doc.blocks.insert(at + 1, Block());
            doc.blocks.insert(at + 2, br);
            doc.blocks.insert(at + 3, rest);
            cur = anc = {at + 3, -1, 0};
        } else {
            doc.blocks.insert(at, br);
            doc.blocks.insert(at, Block());
            doc.blocks.insert(at, br);
        }
    });
}
// Trang bìa: đoạn đầu mang dấu trang _Cover để xoá lại được
void Editor::insertCover(const QString &title, const QString &sub, const QString &author, int design) {
    removeCover();
    change([&] {
        auto mk = [&](const QString &t, double size, bool bold, double before, int align = 1, QRgb color = 0, double after = 0) {
            Block b;
            CharFmt c;
            c.size = size;
            c.bold = bold;
            c.color = color;
            int f = doc.intern(c);
            b.para.pf.align = align;
            b.para.pf.before = before;
            b.para.pf.after = after;
            b.para.endFmt = f;
            b.para.insert(0, t, f);
            return b;
        };
        const QString year = QDate::currentDate().toString("yyyy");
        QVector<Block> cover;
        if (design == 1) {  // luận văn
            cover << mk("BỘ ............................", 13, true, 0) << mk("TRƯỜNG / HỌC VIỆN ............................", 14, true, 4)
                  << mk("———————", 12, false, 0) << mk(author.toUpper(), 14, true, 70) << mk(title.toUpper(), 18, true, 60)
                  << mk(sub, 14, false, 24) << mk("LUẬN VĂN ............................", 14, true, 40)
                  << mk("HÀ NỘI – " + year, 13, true, 210);
        } else if (design == 2) {  // hiện đại: dải màu bên trái
            cover << mk(title, 36, true, 120, 0, 0xff1f4e79) << mk(sub, 18, false, 12, 0, 0xff2e74b5) << mk(author, 14, false, 300, 2)
                  << mk(year, 14, true, 6, 2, 0xff1f4e79);
            cover[0].para.pf.border = 4;
            cover[0].para.pf.borderColor = 0xff2e74b5;
            cover[1].para.pf.border = 4;
            cover[1].para.pf.borderColor = 0xff2e74b5;
        } else if (design == 3) {  // tối giản
            cover << mk(title, 28, false, 260, 0) << mk(sub, 14, false, 10, 0, 0xff595959) << mk(author + " · " + year, 12, false, 260, 0, 0xff595959);
            cover[1].para.pf.border = 2;
            cover[1].para.pf.borderColor = 0xff808080;
        } else {
            cover << mk(title, 26, true, 180) << mk(sub, 16, false, 24) << mk(author, 14, false, 220)
                  << mk(QDate::currentDate().toString(L("'Năm' yyyy")), 13, false, 120);
        }
        cover[0].para.pf.bookmark = "_Cover";
        Block br;
        br.kind = Block::Break;
        cover << br;
        for (int i = 0; i < cover.size(); i++) doc.blocks.insert(i, cover[i]);
        doc.diffFirst = true;
        cur.b += cover.size();
        anc = cur;
    });
}
bool Editor::removeCover() {
    if (doc.blocks.isEmpty() || doc.blocks[0].kind != Block::Text || doc.blocks[0].para.pf.bookmark != "_Cover") return false;
    int end = -1;
    for (int b = 0; b < doc.blocks.size() && b < 30 && end < 0; b++)
        if (doc.blocks[b].kind == Block::Break) end = b;
    if (end < 0) return false;
    change([&] {
        doc.blocks.remove(0, end + 1);
        doc.diffFirst = false;
        doc.normalize();
        cur = anc = first();
    });
    return true;
}
void Editor::insertTable(int rows, int cols) {
    if (rows < 1 || cols < 1) return;
    Block b;
    b.kind = Block::Table;
    b.rows = rows;
    b.cols = cols;
    Para cell;
    CharFmt c = currentFmt();
    c.link.clear();
    cell.endFmt = doc.intern(c);
    cell.pf.after = 0;
    cell.pf.spacing = 1.0;
    b.cells = QVector<Para>(rows * cols, cell);
    b.colFrac = QVector<double>(cols, 1.0 / cols);
    insertBlock(b);
}
bool Editor::insertImage(const QImage &img, const QByteArray &bytes, const QString &ext) {
    if (img.isNull()) return false;
    Block b;
    b.kind = Block::Image;
    b.pic.image = img;
    if (!bytes.isEmpty() && (ext == "png" || ext == "jpeg")) { b.pic.bytes = bytes; b.pic.ext = ext; }
    else {
        QBuffer buf;
        buf.open(QIODevice::WriteOnly);
        img.save(&buf, "PNG");
        b.pic.bytes = buf.data();
        b.pic.ext = "png";
    }
    double w = img.width() * 0.75, h = img.height() * 0.75;
    double maxW = doc.page.colW(), maxH = doc.page.h - doc.page.top - doc.page.bottom - 20;
    double s = qMin(1.0, qMin(maxW / w, maxH / h));
    b.pic.w = w * s;
    b.pic.h = h * s;
    insertBlock(b);
    return true;
}
double Editor::cellWidth() const {
    const Block &t = doc.blocks[cur.b];
    if (t.kind != Block::Table || t.cols <= 0) return doc.page.colW();
    const double whole = t.gridW > 0 ? t.gridW : doc.page.colW();
    double frac = 0;
    for (int i = 0, c = cur.c % t.cols; i < qMax(1, t.hspan(cur.c)) && c + i < t.cols; i++)
        frac += c + i < t.colFrac.size() ? t.colFrac[c + i] : 1.0 / t.cols;
    return qMax(24.0, whole * frac - 10.8);  // trừ lề trong của ô
}
// Ảnh và bảng trong ô là phần XML nằm giữa dòng chữ của ô, giống như khi mở từ tệp Word.
void Editor::insertIntoCell(const Block &b) {
    if (!inTable() || readOnly) return;
    const double room = cellWidth();
    change([&] {
        if (hasSel()) delRange(qMin(cur, anc), qMax(cur, anc));
        if (!inTable()) return;
        Para &p = doc.blocks[cur.b].cells[cur.c];
        CharFmt f = currentFmt();
        f.link.clear();
        f.orig.clear();
        f.sdt.clear();
        f.comment = 0;
        f.cellPara = 0;
        f.rev = doc.tracking ? revNow(false) : QString();
        if (b.kind == Block::Image) {
            double w = b.pic.w, h = b.pic.h;
            if (w > room) { h *= room / w; w = room; }
            const QString id = doc.newPartId("M");
            doc.media.insert(id, {b.pic.bytes, b.pic.ext});
            doc.inlineImages.insert(id, b.pic.image);
            const QString cx = QString::number(qRound64(w * 12700)), cy = QString::number(qRound64(h * 12700)), n = id.mid(6);
            f.raw = "<w:r><w:drawing><wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\"><wp:extent cx=\"" + cx + "\" cy=\"" + cy + "\"/>"
                    "<wp:docPr id=\"" + n + "\" name=\"Picture " + n + "\"/><wp:cNvGraphicFramePr/><a:graphic xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\">"
                    "<a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"><pic:pic xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
                    "<pic:nvPicPr><pic:cNvPr id=\"" + n + "\" name=\"image\"/><pic:cNvPicPr/></pic:nvPicPr><pic:blipFill><a:blip xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" r:embed=\"" + id + "\"/>"
                    "<a:stretch><a:fillRect/></a:stretch></pic:blipFill><pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"" + cx + "\" cy=\"" + cy + "\"/></a:xfrm>"
                    "<a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr></pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r>";
        } else {
            const int cols = qMax(1, b.cols), rows = qMax(1, b.rows);
            const int whole = int(room * 20), one = whole / cols;
            QString x = "<w:tbl><w:tblPr><w:tblW w:w=\"" + QString::number(one * cols) + "\" w:type=\"dxa\"/><w:tblBorders>";
            for (const char *side : {"top", "left", "bottom", "right", "insideH", "insideV"})
                x += QString("<w:%1 w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>").arg(side);
            x += "</w:tblBorders><w:tblLayout w:type=\"fixed\"/></w:tblPr><w:tblGrid>";
            for (int c = 0; c < cols; c++) x += "<w:gridCol w:w=\"" + QString::number(one) + "\"/>";
            x += "</w:tblGrid>";
            for (int r = 0; r < rows; r++) {
                x += "<w:tr>";
                for (int c = 0; c < cols; c++) x += "<w:tc><w:tcPr><w:tcW w:w=\"" + QString::number(one) + "\" w:type=\"dxa\"/></w:tcPr><w:p/></w:tc>";
                x += "</w:tr>";
            }
            f.raw = (p.len() == 0 ? QStringLiteral("</w:p><!--tv:first-->") : QStringLiteral("</w:p>")) + x + "</w:tbl><w:p>";
        }
        p.insert(cur.o, QString(QChar(0x25A3)), doc.intern(f));
        cur.o++;
        anc = cur;
    });
}
void Editor::resizeInline(const Pos &at, double widthPt) {
    Pos from, to;
    QString raw;
    if (readOnly || !inlinePictureAt(at, &from, &to, &raw)) return;
    static const QRegularExpression extent("<wp:extent\\b[^>]*\\bcx=\"(\\d+)\"[^>]*\\bcy=\"(\\d+)\"[^>]*/>");
    const auto m = extent.match(raw);
    if (!m.hasMatch() || m.captured(1).toDouble() <= 0) return;
    const double k = widthPt * 12700 / m.captured(1).toDouble();
    const QString cx = QString::number(qRound64(widthPt * 12700)), cy = QString::number(qRound64(m.captured(2).toDouble() * k));
    raw.replace(m.capturedStart(), m.capturedLength(), "<wp:extent cx=\"" + cx + "\" cy=\"" + cy + "\"/>");
    static const QRegularExpression inner("<a:ext cx=\"\\d+\" cy=\"\\d+\"\\s*/>");
    raw.replace(inner, "<a:ext cx=\"" + cx + "\" cy=\"" + cy + "\"/>");
    change([&] {
        Para *q = &para(from);  // phải lấy qua para() (không const) để tách khỏi bản Ctrl+Z đang dùng chung dữ liệu
        CharFmt f = doc.formats[q->fmt[from.o]];
        f.raw = raw;
        const int made = doc.intern(f);
        for (int i = from.o; i < to.o; i++) q->fmt[i] = made;
        q->touch();
    });
}
void Editor::tableOp(int op) {
    if (doc.blocks[cur.b].kind != Block::Table) return;
    change([&] {
        Block &t = doc.blocks[cur.b];
        t.ensureMerge();
        const int r = cur.c / t.cols, c = cur.c % t.cols;
        Para empty;
        empty.pf = t.cells[cur.c].pf;
        empty.pf.sect.clear();
        empty.pf.bookmark.clear();
        const CharFmt ef = doc.formats[t.cells[cur.c].endFmt];
        CharFmt plain = ef;
        plain.raw.clear();
        empty.endFmt = doc.intern(plain);
        auto insertCell = [&](int at, int span, int vm, const QString &extra) {
            t.cells.insert(at, empty);
            t.span.insert(at, span);
            t.vm.insert(at, vm);
            static const QRegularExpression control("<tv:sdt n=.*?</tv:sdt>", QRegularExpression::DotMatchesEverythingOption);
            t.tcExtra.insert(at, QString(extra).remove("<tv:pad/>").remove(control));  // ô mới không chép ô điều khiển nội dung
        };
        auto removeCell = [&](int at) {
            t.cells.remove(at);
            t.span.remove(at);
            t.vm.remove(at);
            t.tcExtra.removeAt(at);
        };
        if (op == 0) {  // hàng mới dưới hàng hiện tại; ô đang gộp dọc qua đây thì kéo dài thêm
            QVector<int> span, vm;
            QStringList extra;
            for (int i = 0; i < t.cols; i++) {
                const int below = (r + 1) * t.cols + i;
                const bool inMerge = r + 1 < t.rows && t.vm[below] == 2;
                span << (inMerge ? t.span[below] : t.span[r * t.cols + i]);
                vm << (inMerge ? 2 : 0);
                extra << t.tcExtra[r * t.cols + i];
            }
            for (int i = 0; i < t.cols; i++) insertCell((r + 1) * t.cols + i, span[i], vm[i], extra[i]);
            static const QRegularExpression ragged("<w:(?:gridBefore|gridAfter|wBefore|wAfter)\\b[^>]*/>");
            t.trPr.insert(r + 1, QString(t.trPr[r]).remove("<w:tblHeader/>").remove(ragged));
            t.rows++;
            cur.c = (r + 1) * t.cols + c;
            while (cur.c < t.cells.size() - 1 && t.covered(cur.c)) cur.c++;
        } else if (op == 1) {  // cột mới bên phải ô hiện tại
            const int at = c + qMax(1, t.span[cur.c]);  // vị trí chèn
            for (int i = t.rows - 1; i >= 0; i--) {
                const int row = i * t.cols;
                if (at < t.cols && t.span[row + at] == 0) {  // nằm giữa một ô gộp ngang
                    int m = at - 1;
                    while (m > 0 && t.span[row + m] == 0) m--;
                    t.span[row + m]++;
                    insertCell(row + at, 0, 0, {});
                } else insertCell(row + at, 1, 0, t.tcExtra[row + at - 1]);
            }
            t.cols++;
            t.colFrac = QVector<double>(t.cols, 1.0 / t.cols);
            cur.c = r * t.cols + at;
        } else if (op == 2 && t.rows > 1) {
            for (int i = 0; i < t.cols; i++) {  // ô đầu của vùng gộp dọc bị xoá: chuyển xuống hàng dưới
                const int me = r * t.cols + i, below = me + t.cols;
                if (t.vm[me] == 1 && r + 1 < t.rows && t.vm[below] == 2) {
                    const bool more = r + 2 < t.rows && t.vm[below + t.cols] == 2;
                    t.cells[below] = t.cells[me];
                    t.vm[below] = more ? 1 : 0;
                }
            }
            for (int i = 0; i < t.cols; i++) removeCell(r * t.cols);
            t.trPr.removeAt(r);
            t.rows--;
            cur.c = qMin(r, t.rows - 1) * t.cols + c;
            while (cur.c > 0 && t.covered(cur.c)) cur.c--;
        } else if (op == 3 && t.cols > 1) {
            for (int i = t.rows - 1; i >= 0; i--) {
                const int row = i * t.cols;
                if (t.span[row + c] == 0) {
                    int m = c - 1;
                    while (m > 0 && t.span[row + m] == 0) m--;
                    t.span[row + m]--;
                } else if (t.span[row + c] > 1 && c + 1 < t.cols) {
                    t.cells[row + c + 1] = t.cells[row + c];
                    t.span[row + c + 1] = t.span[row + c] - 1;
                    t.vm[row + c + 1] = t.vm[row + c];
                    t.tcExtra[row + c + 1] = t.tcExtra[row + c];
                }
                removeCell(row + c);
            }
            t.cols--;
            t.colFrac = QVector<double>(t.cols, 1.0 / t.cols);
            cur.c = r * t.cols + qMin(c, t.cols - 1);
            while (cur.c > 0 && t.covered(cur.c)) cur.c--;
        } else if (op == 5) {
            anc = {cur.b, 0, 0};
            cur = {cur.b, t.lastCell(), t.cells[t.lastCell()].len()};
            return;
        } else if (op == 4) {
            doc.blocks.remove(cur.b);
            doc.normalize();
            int b = qMin(cur.b, doc.blocks.size() - 1);
            cur = {b, doc.blocks[b].kind == Block::Table ? 0 : -1, 0};
        }
        cur.o = 0;
        anc = cur;
    });
}

// ---------- thiết kế, bố cục ----------
void Editor::applyTheme(const Theme &t) {
    change([&] {
        const Theme old = doc.theme;
        auto para = [&](Para &p) {
            ParaFmt was, now;
            CharFmt wc, nc;
            applyStyle(p.pf.style, was, wc, old);
            applyStyle(p.pf.style, now, nc, t);
            auto conv = [&](int id) {  // chỉ đổi những gì còn đúng theo kiểu cũ
                CharFmt f = doc.formats[id];
                if (f.font == wc.font) f.font = nc.font;
                if (f.size == wc.size) f.size = nc.size;
                if (f.color == wc.color) f.color = nc.color;
                return doc.intern(f);
            };
            for (int &id : p.fmt) id = conv(id);
            p.endFmt = conv(p.endFmt);
            if (p.pf.spacing == was.spacing) p.pf.spacing = now.spacing;
            if (p.pf.after == was.after) p.pf.after = now.after;
            p.touch();
        };
        for (Block &b : doc.blocks) {
            if (b.kind == Block::Text) para(b.para);
            for (Para &p : b.cells) para(p);
        }
        doc.theme = t;
        CharFmt body;
        ParaFmt tmp;
        applyStyle(Normal, tmp, body, t);
        doc.formats[0] = body;
    });
    typingFmt = -1;
}
void Editor::setPage(const PageSetup &p) {
    if (p.colW() < 72 || p.h - p.top - p.bottom < 72) { emit notice(L("Lề quá lớn so với khổ giấy")); return; }
    change([&] { doc.page = p; });
}

// ---------- bảng tạm ----------
void Editor::copy() {
    Pos a = qMin(cur, anc), z = qMax(cur, anc);
    if (a == z) {
        const Block &b = doc.blocks[cur.b];
        if (b.kind == Block::Image) QGuiApplication::clipboard()->setImage(b.pic.image);
        return;
    }
    QVector<Block> out;
    QStringList plain;
    if (a.b == z.b && a.c == z.c && paraAt(a)) {
        Block b;
        b.para = paraAt(a)->mid(a.o, z.o - a.o);
        out << b;
        plain << b.para.text;
    } else {
        for (int i = a.b; i <= z.b; i++) {
            Block b = doc.blocks[i];
            if (b.kind == Block::Text) {
                int from = i == a.b ? a.o : 0, to = i == z.b ? z.o : b.para.len();
                b.para = b.para.mid(from, to - from);
                plain << b.para.text;
            } else if (b.kind == Block::Table) {
                QStringList cells;
                for (const Para &p : b.cells) cells << p.text;
                plain << cells.join('\t');
            }
            out << b;
        }
    }
    clipBlocks = out;
    clipFormats = doc.formats;
    clipNotes = doc.notes;
    clipNoteRaw = doc.noteRaw;
    clipPkg = doc.pkg.get();
    clipToken = QUuid::createUuid().toString();
    auto *m = new QMimeData;
    QString text = plain.join('\n');
    text.replace(QChar::LineSeparator, '\n').replace(PARA_SEP, QChar('\n')).remove(TOKEN);
    m->setText(text);
    if (out.size() == 1 && out[0].kind == Block::Image) m->setImageData(out[0].pic.image);
    m->setData(MIME, clipToken.toUtf8());
    QGuiApplication::clipboard()->setMimeData(m);
}
void Editor::cut() {
    if (!hasSel()) {
        if (doc.blocks[cur.b].kind == Block::Image) { copy(); backspace(true); }
        return;
    }
    copy();
    deleteSelection();
}
void Editor::paste() {
    const QMimeData *m = QGuiApplication::clipboard()->mimeData();
    if (!m) return;
    if (m->data(MIME) == clipToken.toUtf8() && !clipToken.isEmpty()) {
        change([&] {
            if (hasSel()) delRange(qMin(cur, anc), qMax(cur, anc));
            if (textual(cur)) cur.o = outOfFieldCode(doc, para(cur), cur.o);
            QVector<Block> in = clipBlocks;
            const bool same = clipPkg == doc.pkg.get();  // cùng tệp gốc thì liên kết trong phần giữ nguyên còn đúng
            QSet<int> usedNotes;
            auto scan = [&](const Para &p) { for (int f : p.fmt) usedNotes << Doc::noteId(doc.formats[f].raw); };
            for (const Block &b : doc.blocks) { scan(b.para); for (const Para &p : b.cells) scan(p); }
            const QString pasted = doc.tracking ? revNow(false) : QString();
            auto convert = [&](CharFmt cf) {
                cf.rev = pasted;
                if (cf.comment > doc.comments.size()) cf.comment = 0;
                if (!same) {  // phần mở rộng của tệp khác có thể dùng tiền tố tệp này không khai báo
                    cf.rAttrs.clear();
                    cf.sdt.clear();
                    static const QRegularExpression foreign("<(?!/|w:)");
                    if (cf.rExtra.contains(foreign)) cf.rExtra.clear();
                }
                const int note = Doc::noteId(cf.raw);
                if (note >= 0 && (!same || usedNotes.contains(note))) {  // cước chú dán thêm lần nữa: tạo bản riêng
                    const int base = note >= Doc::END_NOTE ? Doc::END_NOTE : 0;
                    int id = base + 1;
                    for (int k : doc.notes.keys()) if (k >= base && k < base + Doc::END_NOTE) id = qMax(id, k);
                    for (int k : usedNotes) if (k >= base && k < base + Doc::END_NOTE) id = qMax(id, k);
                    id++;
                    doc.notes[id] = clipNotes.value(note);
                    usedNotes << id;
                    cf.raw.replace("w:id=\"" + QString::number(note % Doc::END_NOTE) + "\"", "w:id=\"" + QString::number(id % Doc::END_NOTE) + "\"");
                } else if (note >= 0) {
                    usedNotes << note;
                    if (clipNotes.contains(note)) doc.notes[note] = clipNotes[note];
                    if (clipNoteRaw.contains(note)) doc.noteRaw[note] = clipNoteRaw[note];
                } else if (!same && cf.raw.contains(" r:")) cf.raw.clear();
                if (!same) cf.rExtra.clear();
                return doc.intern(cf);
            };
            auto remap = [&](Para &p) {
                for (int i = p.len() - 1; i >= 0; i--) {  // dấu trang không nhân đôi
                    const QString &raw = clipFormats[p.fmt[i]].raw;
                    if ((p.text[i] == TOKEN && (raw.contains("w:bookmark") || raw.isEmpty())) || clipFormats[p.fmt[i]].rev.startsWith('d')) p.remove(i, 1);
                }
                for (int &f : p.fmt) f = convert(clipFormats[f]);
                p.endFmt = convert(clipFormats[p.endFmt]);
                p.pf.sect.clear();
                p.pf.bookmark.clear();
                p.pf.markRev.clear();
                if (!same) { p.pf.numId.clear(); p.pf.pStyle.clear(); p.pf.pExtra.clear(); p.pf.pAttrs.clear(); }
                p.touch();
            };
            for (Block &b : in) {
                b.raw.clear();
                b.group = 0;
                b.sig.clear();
                if (!same) { b.tblPr.clear(); b.tcExtra.clear(); b.trPr.clear(); b.sdt.clear(); b.before.clear(); b.after.clear(); }
                remap(b.para);
                for (Para &p : b.cells) remap(p);
            }
            bool inlineOnly = in.size() == 1 && in[0].kind == Block::Text;
            if (cur.c >= 0 || inlineOnly) {
                if (!textual(cur)) { doc.blocks.insert(cur.b + 1, Block()); cur = {cur.b + 1, -1, 0}; }
                for (const Block &b : in) {
                    if (b.kind != Block::Text) continue;
                    Para &p = para(cur);
                    p.text.insert(cur.o, b.para.text);
                    for (int i = 0; i < b.para.len(); i++) p.fmt.insert(cur.o + i, b.para.fmt[i]);
                    p.touch();
                    cur.o += b.para.len();
                }
            } else {
                if (doc.blocks[cur.b].kind != Block::Text) { doc.blocks.insert(cur.b + 1, Block()); cur = {cur.b + 1, -1, 0}; }
                const int start = cur.b;
                Para orig = doc.blocks[start].para;
                Para head = orig.mid(0, cur.o), tail = orig.mid(cur.o, orig.len() - cur.o);
                head.pf.sect.clear();
                if (in.first().kind == Block::Text) {
                    ParaFmt pf = head.text.isEmpty() ? in.first().para.pf : head.pf;
                    head.append(in.first().para);
                    head.pf = pf;
                    in.first().para = head;
                } else if (!head.text.isEmpty()) {
                    Block h; h.para = head; in.prepend(h);
                }
                const int last = in.size() - 1;
                if (in[last].kind == Block::Text) {
                    int o = in[last].para.len();
                    in[last].para.append(tail);
                    cur = {start + last, -1, o};
                } else {
                    Block t;
                    t.para = tail;
                    in << t;
                    cur = {start + last + 1, -1, 0};
                }
                doc.blocks.remove(start);
                for (int i = 0; i < in.size(); i++) doc.blocks.insert(start + i, in[i]);
            }
            anc = cur;
        });
    } else if (m->hasImage()) {
        insertImage(qvariant_cast<QImage>(m->imageData()));
    } else if (m->hasText()) {
        insertText(m->text());
    }
}

// ---------- tìm & thay ----------
// Tìm trong chữ nhìn thấy, trả về các đoạn [đầu, cuối) theo vị trí thật
static QVector<QPair<int, int>> findIn(const QString &text, const QString &what, Qt::CaseSensitivity cs) {
    QString plain;
    QVector<int> at;
    for (int i = 0; i < text.size(); i++)
        if (text[i] != TOKEN) { plain += text[i]; at << i; }
    QVector<QPair<int, int>> out;
    for (int i = plain.indexOf(what, 0, cs); i >= 0; i = plain.indexOf(what, i + what.size(), cs))
        out.append({at[i], at[i + what.size() - 1] + 1});
    return out;
}
bool Editor::findNext(const QString &s, bool cs, bool backward) {
    if (s.isEmpty()) return false;
    auto mode = cs ? Qt::CaseSensitive : Qt::CaseInsensitive;
    QVector<QPair<Pos, Pos>> all;
    for (int b = 0; b < doc.blocks.size(); b++) {
        const Block &bl = doc.blocks[b];
        int n = bl.kind == Block::Text ? 1 : bl.kind == Block::Table ? bl.cells.size() : 0;
        for (int c = 0; c < n; c++) {
            const Para &p = bl.kind == Block::Text ? bl.para : bl.cells[c];
            const int cell = bl.kind == Block::Table ? c : -1;
            for (const auto &m : findIn(p.text, s, mode)) all.append({Pos{b, cell, m.first}, Pos{b, cell, m.second}});
        }
    }
    if (all.isEmpty()) return false;
    Pos from = backward ? qMin(cur, anc) : qMax(cur, anc);
    auto found = backward ? all.last() : all.first();
    if (backward) { for (int i = all.size() - 1; i >= 0; i--) if (all[i].first < from) { found = all[i]; break; } }
    else { for (const auto &p : all) if (!(p.first < from)) { found = p; break; } }
    select(found.first, found.second);
    return true;
}
bool Editor::replaceCurrent(const QString &what, const QString &with, bool cs) {
    Pos a = qMin(cur, anc), z = qMax(cur, anc);
    const Para *p = paraAt(a);
    if (p && a.b == z.b && a.c == z.c &&
        QString::compare(p->text.mid(a.o, z.o - a.o).remove(TOKEN), what, cs ? Qt::CaseSensitive : Qt::CaseInsensitive) == 0) {
        if (with.isEmpty()) deleteSelection();
        else insertText(with);
    }
    return findNext(what, cs);
}
int Editor::replaceAll(const QString &what, const QString &with, bool cs) {
    if (what.isEmpty()) return 0;
    auto mode = cs ? Qt::CaseSensitive : Qt::CaseInsensitive;
    int n = 0;
    auto run = [&](Para &p) {
        const auto hits = findIn(p.text, what, mode);
        for (int k = hits.size() - 1; k >= 0; k--) {
            const int i = hits[k].first;
            CharFmt f = doc.formats[p.fmt[i]];
            if (!f.raw.isEmpty()) continue;  // số cước chú, công thức...: không thay
            const int id = p.fmt[i];
            p.remove(i, hits[k].second - i);
            p.insert(i, with, id);
            n++;
        }
    };
    change([&] {
        for (Block &b : doc.blocks) {
            if (b.kind == Block::Text) run(b.para);
            for (Para &p : b.cells) run(p);
        }
        cur = anc = first();
    });
    return n;
}
void Editor::gotoBookmark(const QString &name) {
    for (int b = 0; b < doc.blocks.size(); b++)
        if (doc.blocks[b].kind == Block::Text && doc.blocks[b].para.pf.bookmark == name) {
            moveTo({b, -1, 0}, false);
            return;
        }
}

// ---------- dàn trang ----------
namespace {
struct TabStop { double pos; QString kind, leader; };
QList<TabStop> tabStops(const ParaFmt &f) {
    QList<TabStop> out;
    for (const QString &s : f.tabs.split(';', Qt::SkipEmptyParts))
        out << TabStop{s.section(',', 0, 0).toDouble(), s.section(',', 1, 1), s.section(',', 2, 2)};
    std::sort(out.begin(), out.end(), [](const TabStop &a, const TabStop &b) { return a.pos < b.pos; });
    return out;
}
// lề trong ô: mặc định của Word, rồi w:tblCellMar của bảng, rồi w:tcMar của ô
struct CellPad { double l = CELLPAD, r = CELLPAD, t = 0, b = 0; };
CellPad cellPad(const Block &bl, int i) {
    // gọi cho mọi ô mỗi lần dàn trang: nhớ kết quả theo cặp thuộc tính bảng và ô
    static QHash<std::pair<QString, QString>, CellPad> seen;
    const float *mar = bl.look.mar;
    const std::pair<QString, QString> key{QString("%1,%2,%3,%4|").arg(mar[0]).arg(mar[1]).arg(mar[2]).arg(mar[3]) + bl.tblPr,
                                          bl.tcExtra.value(i)};
    if (const auto it = seen.constFind(key); it != seen.cend()) return *it;
    CellPad p;
    if (mar[0] >= 0) p.t = mar[0] * K;
    if (mar[1] >= 0) p.b = mar[1] * K;
    if (mar[2] >= 0) p.l = mar[2] * K;
    if (mar[3] >= 0) p.r = mar[3] * K;
    auto read = [&](const QString &xml, const char *tag) {
        const int from = xml.indexOf(QString("<w:%1>").arg(tag)), to = xml.indexOf(QString("</w:%1>").arg(tag));
        if (from < 0 || to < from) return;
        const QString part = xml.mid(from, to - from);
        static const QRegularExpression re("<w:(top|bottom|left|right|start|end)\\b[^>]*?\\bw:w=\"(\\d+)\"");
        for (auto it = re.globalMatch(part); it.hasNext();) {
            const auto m = it.next();
            const QString side = m.captured(1);
            const double v = qMin(72.0, m.captured(2).toDouble() / 20) * K;
            (side == "top" ? p.t : side == "bottom" ? p.b : side == "left" || side == "start" ? p.l : p.r) = v;
        }
    };
    read(key.first, "tblCellMar");
    read(key.second, "tcMar");
    if (seen.size() > 50000) seen.clear();
    seen.insert(key, p);
    return p;
}
// đường dẫn (chấm, gạch, kẻ liền) lấp khoảng trống của mỗi ký tự tab trên một dòng
std::shared_ptr<QTextLayout> noteLayout(QString text, const QFont &font, double width, double &height, int mark = 0,
                                        const Doc *doc = nullptr, int id = -1) {
    auto t = std::make_shared<QTextLayout>(text.replace('\n', QChar::LineSeparator), font);
    QList<QTextLayout::FormatRange> formats;
    if (mark > 0) {  // số chú thích viết trên dòng như trong bài
        QTextCharFormat up;
        up.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
        formats.append({0, mark, up});
    }
    // chữ đậm, nghiêng, cỡ riêng trong cước chú như tệp ghi (chỉ khi nội dung chưa bị sửa)
    if (doc && doc->noteSrc.contains(id) && doc->noteSrc.value(id) == doc->notes.value(id))
        for (const auto &r : doc->noteRuns.value(id)) {
            const CharFmt &c = r.second;
            const int from = mark + 1 + qMax(0, r.first.first), to = qMin(int(text.size()), mark + 1 + r.first.first + r.first.second);
            if (to <= from || c.vanish) continue;
            QTextCharFormat f;
            QFont face = qfontFor(c);
            f.setFont(face);
            if (c.vert) f.setVerticalAlignment(c.vert > 0 ? QTextCharFormat::AlignSuperScript : QTextCharFormat::AlignSubScript);
            if (c.color) f.setForeground(QColor(c.color));
            if (c.highlight) f.setBackground(QColor(c.highlight));
            formats.append({from, to - from, f});
        }
    if (!formats.isEmpty()) t->setFormats(formats);
    QTextOption o;
    o.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    o.setUseDesignMetrics(true);
    const int align = doc ? doc->noteAlign.value(id) : 0;
    o.setAlignment(align == 1 ? Qt::AlignHCenter : align == 2 ? Qt::AlignRight : align == 3 ? Qt::AlignJustify : Qt::AlignLeft);
    t->setTextOption(o);
    height = 0;
    t->beginLayout();
    for (;;) {
        QTextLine line = t->createLine();
        if (!line.isValid()) break;
        line.setLineWidth(width);
        line.setPosition(QPointF(0, height));
        height += line.height();
    }
    t->endLayout();
    return t;
}
void drawLeaders(QPainter &g, const Para &p, const QTextLine &tl, const QPointF &at, const QFont &font) {
    const auto stops = tabStops(p.pf);
    if (stops.isEmpty() && !p.pf.toc) return;
    const int end = tl.textStart() + tl.textLength();
    for (int i = p.text.indexOf('\t', tl.textStart()); i >= 0 && i < end; i = p.text.indexOf('\t', i + 1)) {
        const double x1 = tl.cursorToX(i), x2 = tl.cursorToX(i + 1);
        QString leader = stops.isEmpty() ? QString("dot") : QString("none");
        for (const TabStop &s : stops)
            if ((s.pos - p.pf.indent) * K > x1 + 0.5) { leader = s.leader; break; }
        if (leader == "none" || x2 - x1 < 5 * K) continue;
        const double y = at.y() + tl.y() + tl.ascent();
        g.save();
        if (leader == "underscore" || leader == "heavy") {
            g.setPen(QPen(Qt::black, (leader == "heavy" ? 1.4 : 0.55) * K, Qt::SolidLine, Qt::FlatCap));
            g.drawLine(QPointF(at.x() + x1 + K, y + K), QPointF(at.x() + x2 - K, y + K));
        } else {  // như Word: lặp ký tự của phông đang dùng, canh theo cùng một lưới để các dòng thẳng cột
            const QString unit = leader == "hyphen" ? QString("-") : leader == "middleDot" ? QString(QChar(0x00B7)) : QString(".");
            QFont f = font;
            f.setBold(false);
            f.setUnderline(false);
            f.setStrikeOut(false);
            g.setFont(f);
            g.setPen(Qt::black);
            const double step = qMax(1.0, QFontMetricsF(f, g.device()).horizontalAdvance(unit));
            const double from = std::ceil((at.x() + x1 + K) / step) * step, to = at.x() + x2 - K;
            const int n = qBound(0, int((to - from) / step), 2000);
            if (n) g.drawText(QPointF(from, y), unit.repeated(n));
        }
        g.restore();
    }
}
}
// màu nền của một ô: theo kiểu bảng rồi tới nền khai riêng của ô
static QRgb cellFill(const Block &bl, int idx) {
    const TableLook &k = bl.look;
    const int r = idx / qMax(1, bl.cols), c = idx % qMax(1, bl.cols);
    QRgb bg = 0;
    if (k.known) {
        bg = k.fill;
        if (k.band && r >= (k.header ? 1 : 0) && (r - (k.header ? 1 : 0)) % 2 == 0) bg = k.band;
        if (k.firstCol && c == 0) bg = k.firstCol;
        if (k.firstRow && r == 0) bg = k.firstRow;
        if (k.lastRow && r == bl.rows - 1) bg = k.lastRow;
    }
    const QString extra = bl.tcExtra.value(idx);
    if (extra.contains("<w:shd"))
        if (const QRgb own = shadeOfXml(extra)) bg = own;
    return bg;
}

// chữ Hán cực hiếm dùng làm ký tự giữ chỗ cho hình trong dòng (phải là chữ Hán để được ngắt dòng hai bên)
static constexpr ushort KEEPER = 0x4DB5;

Laid *Editor::lay(Para &p, double width, const std::function<void(int, double, double &, double &, bool &)> &fit) {
    const bool cap = p.pf.dropCap > 1 && p.len() > 1 && !p.pf.list && (p.text[0].isLetterOrNumber() || p.text[0].isPunct()) && doc.formats[p.fmt.first()].raw.isEmpty();
    const bool pre = !preedit.isEmpty() && &p == &para(cur);
    if (!fit && !cap && !pre && p.cache && p.cache->width == width) return p.cache.get();
    auto l = std::make_shared<Laid>();
    l->width = fit || cap || pre ? -1 : width;  // phụ thuộc vị trí (hoặc có chữ đang soạn) thì không dùng lại
    CharFmt base = doc.formats[p.fmt.isEmpty() ? p.endFmt : p.fmt.first()];
    QTextLayout &t = l->layout;
    // ký tự giữ chỗ (U+2060) nhiều phông không có, Qt sẽ mượn phông khác cao hơn làm dãn dòng: đổi sang U+200D
    if (p.text.contains(PARA_SEP) || p.text.contains(TOKEN))
        t.setText(QString(p.text).replace(PARA_SEP, QChar::LineSeparator).replace(TOKEN, QChar(0x200B)));
    else t.setText(p.text);
    t.setFont(qfontFor(base));
    QTextOption opt;
    static const Qt::Alignment al[] = {Qt::AlignLeft, Qt::AlignHCenter, Qt::AlignRight, Qt::AlignJustify};
    opt.setAlignment(al[p.pf.align]);
    if (p.pf.rtl) {  // "trái" của đoạn phải-sang-trái là mép phải
        static const Qt::Alignment mirrored[] = {Qt::AlignRight, Qt::AlignHCenter, Qt::AlignLeft, Qt::AlignJustify};
        opt.setTextDirection(Qt::RightToLeft);
        opt.setAlignment(mirrored[p.pf.align] | Qt::AlignAbsolute);
    }
    opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    opt.setUseDesignMetrics(true);
    opt.setTabStopDistance(36 * K);
    // Qt đo điểm dừng từ đầu dòng; dòng đầu có thể lùi vào/thò ra so với lề trái của đoạn
    const double lead = p.pf.list ? p.push : p.pf.firstLine * K;
    double over = 0;  // điểm dừng phải nằm quá thụt phải (mục lục): Word vẫn đưa số trang ra tới đó
    if (p.pf.indentRight > 0 && p.text.contains('\t'))
        for (const TabStop &s : tabStops(p.pf))
            if (s.kind == "right" || s.kind == "end") over = qBound(over, s.pos * K - p.pf.indent * K - width, p.pf.indentRight * K);
    // đoạn thụt treo không đặt tab riêng: Word cho tab đầu nhảy thẳng tới mốc thụt trái, không dừng ở các mốc mặc định phía trước
    if (const auto stops = tabStops(p.pf); !stops.isEmpty() || (lead < 0 && !p.pf.list && !p.pf.toc && p.text.contains('\t'))) {
        QList<QTextOption::Tab> tabs;
        bool atIndent = false;
        for (const TabStop &s : stops) {
            const double at = qMin(s.pos * K - p.pf.indent * K - lead, width - lead - 1 + (s.kind == "right" || s.kind == "end" ? over : 0));
            if (at <= 0) continue;
            atIndent = atIndent || qAbs(at + lead) < 2 * K;
            const auto type = s.kind == "right" || s.kind == "end" ? QTextOption::RightTab : s.kind == "center" ? QTextOption::CenterTab
                              : s.kind == "decimal" ? QTextOption::DelimiterTab : QTextOption::LeftTab;
            tabs << QTextOption::Tab(at, type, s.kind == "decimal" ? QChar('.') : QChar());
        }
        if (lead < 0 && !p.pf.list && !atIndent) {   // thụt treo: lề trái của đoạn cũng là một điểm dừng
            auto it = std::find_if(tabs.begin(), tabs.end(), [&](const QTextOption::Tab &x) { return x.position > -lead; });
            tabs.insert(it, QTextOption::Tab(-lead, QTextOption::LeftTab));
        }
        // thụt treo có ngắt dòng tay rồi tab: dòng sau bắt đầu ở lề trái, Word lấy mốc mặc định kế tiếp chứ không
        // dùng lại mốc của dòng đầu. Qt chỉ có một bộ mốc cho cả đoạn nên chỉ sửa khi dòng đầu đã đi quá mốc đó.
        const int br = p.text.indexOf(QChar(QChar::LineSeparator)), first = p.text.indexOf('\t');
        if (lead < 0 && !p.pf.list && first > 0 && br > first && p.text.indexOf('\t', br) > 0) {
            const double used = QFontMetricsF(qfontFor(base)).horizontalAdvance(p.text.left(first));
            const double next = (std::ceil((p.pf.indent + 0.5) / 36.0) * 36 - p.pf.indent) * K;
            if (next < used) {
                tabs.removeIf([&](const QTextOption::Tab &x) { return x.position <= used; });
                tabs.prepend(QTextOption::Tab(next, QTextOption::LeftTab));
            }
        }
        opt.setTabs(tabs);
    } else if (p.pf.toc) opt.setTabs({QTextOption::Tab(width - 1, QTextOption::RightTab)});
    t.setTextOption(opt);
    QList<QTextLayout::FormatRange> ranges;
    QString mapped;  // chữ phông Symbol/Wingdings hiển thị bằng ký tự Unicode (cùng độ dài)
    const bool simple = plainScript(p.text);
    for (int i = 0, j; i < p.len(); i = j) {
        for (j = i + 1; j < p.len() && p.fmt[j] == p.fmt[i]; j++) {}
        CharFmt f = doc.formats[p.fmt[i]];
        const bool contents = p.pf.toc || p.pf.pStyle.startsWith("TOC", Qt::CaseInsensitive);
        if (contents && (!f.link.isEmpty() || f.orig.contains("w:val=\"Hyperlink\""))) {  // Word không tô mục lục kiểu liên kết
            f.color = 0;
            f.underline = false;
            f.link.clear();
        }
        if (f.link.startsWith("#_Cite_") || f.link.startsWith("#_Toc")) f.link.clear();
        if (isSymbolFont(f.font)) {
            if (mapped.isNull()) mapped = t.text();
            for (int k = i; k < j && k < mapped.size(); k++)
                if (mapped[k].unicode() >= 0x20 && !mapped[k].isSurrogate() && p.text[k] != TOKEN) mapped[k] = symbolText(f.font, mapped[k].unicode())[0];
            f.font = "DejaVu Sans";
        }
        QTextCharFormat shown = qfmt(f);
        // Word không co cặp chữ, không nối chữ (ti, fi) khi chưa bật w:kern. Chữ có dấu rời (tiếng Việt tổ hợp),
        // Ả Rập, Thái... vẫn phải qua bộ dàn hình.
        if (!f.kern && simple) {
            QFont plain = shown.font();
            plain.setStyleStrategy(QFont::PreferNoShaping);
            shown.setFont(plain);
        } else if (simple && shown.fontLetterSpacing() == 0) {
            // có co cặp chữ thì vẫn không nối chữ: chữ nối (ft, ti) không chép, không tìm được trong PDF xuất ra.
            // Qt tắt nối chữ khi giãn chữ khác 0; 1/64 px không thấy được bằng mắt.
            shown.setFontLetterSpacingType(QFont::AbsoluteSpacing);
            shown.setFontLetterSpacing(1.0 / 64);
        }
        if (f.vanish && showMarks) {  // đang bật ¶: hiện chữ ẩn với gạch chấm, như Word
            shown.setUnderlineStyle(QTextCharFormat::DotLine);
        } else if (f.vanish) {  // chữ ẩn: không chiếm chỗ
            QFont gone = shown.font();
            gone.setPixelSize(1);
            shown.setFont(gone);
            shown.setFontLetterSpacing(0);
            shown.setForeground(QColor(0, 0, 0, 0));
            shown.clearBackground();
            shown.setFontUnderline(false);
            shown.setFontStrikeOut(false);
        }
        // màu chữ "tự động" đổi sang trắng trên nền tối, như Word
        if (!f.color && !f.outline && !(f.vanish && !showMarks))
            {
                const QRgb under = f.highlight ? f.highlight : p.pf.shading;
                if (under ? qGray(under) < 80 : p.onDark) shown.setForeground(QColor(Qt::white));
            }
        if (!f.rev.isEmpty()) {
            const bool del = f.rev.startsWith('d');
            if (markup == 0) {
                static const QRgb palette[] = {0xffc00000, 0xff0b61c4, 0xff0e7c3a, 0xff7030a0, 0xffb35c00};
                const QColor c(palette[qHash(f.rev.section(QChar(1), 1, 1), 0) % 5]);
                shown.setForeground(c);
                if (del) shown.setFontStrikeOut(true);
                else shown.setFontUnderline(true);
            } else if (markup == 3 ? !del : del) {  // bản cuối ẩn chữ đã xoá, bản gốc ẩn chữ mới chèn
                QFont tiny = qfontFor(f);
                tiny.setPixelSize(1);
                tiny.setLetterSpacing(QFont::PercentageSpacing, 1);
                shown.setFont(tiny);
                shown.setForeground(QColor(0, 0, 0, 0));
            }
        }
        if (gridChar != 0 && grid > 0) {  // lưới ký tự của trang: mỗi chữ rộng/hẹp thêm một chút
            const double base = shown.fontLetterSpacingType() == QFont::AbsoluteSpacing ? shown.fontLetterSpacing() : 0;
            shown.setFontLetterSpacingType(QFont::AbsoluteSpacing);
            shown.setFontLetterSpacing(base + gridChar);
        }
        if (const double extra = f.vanish ? 0 : cjkSpaceExtra(f); extra > 0 && QStringView(p.text).mid(i, j - i).contains(u' ')) {
            QTextCharFormat wide = shown;  // tách riêng khoảng trắng để nới
            wide.setFontLetterSpacingType(QFont::AbsoluteSpacing);
            wide.setFontLetterSpacing((shown.fontLetterSpacingType() == QFont::AbsoluteSpacing ? shown.fontLetterSpacing() : 0) + extra);
            for (int from = i, to; from < j; from = to) {
                const bool space = p.text[from] == u' ';
                for (to = from + 1; to < j && (p.text[to] == u' ') == space; to++) {}
                ranges.append({from, to - from, space ? wide : shown});
            }
        } else {
            ranges.append({i, j - i, shown});
        }
        // phông logo / ký hiệu riêng không cài trên máy (mã F000-F0FF): để trống như OnlyOffice, không vẽ ô vuông
        if (!isSymbolFont(f.font) && std::any_of(p.text.cbegin() + i, p.text.cbegin() + j, [](QChar c) { return c.unicode() >= 0xF000 && c.unicode() <= 0xF0FF; }) &&
            !QFontDatabase::hasFamily(f.font)) {
            QTextCharFormat none = shown;
            none.setForeground(QColor(0, 0, 0, 0));
            ranges.append({i, j - i, none});
        }
        // Qt bỏ qua kiểu chữ hoa đặt trên từng đoạn định dạng: tự đổi chữ (cùng độ dài), chữ hoa nhỏ thì thu cỡ
        const auto caps = shown.fontCapitalization();
        if (caps == QFont::SmallCaps || caps == QFont::AllUppercase) {
            if (mapped.isNull()) mapped = t.text();
            QTextCharFormat low = shown;
            QFont small = shown.font();
            small.setCapitalization(QFont::MixedCase);
            small.setPixelSize(qMax(1, qRound(small.pixelSize() * 0.8)));
            low.setFont(small);
            for (int k = i, from = -1; k <= j && k <= mapped.size(); k++) {
                const bool lower = k < j && k < mapped.size() && mapped[k].isLower() && mapped[k].toUpper() != mapped[k];
                if (lower) {
                    mapped[k] = mapped[k].toUpper();
                    if (from < 0) from = k;
                } else if (from >= 0) {
                    if (caps == QFont::SmallCaps) ranges.append({from, k - from, low});
                    from = -1;
                }
            }
        }
    }
    if (pre) {  // chữ đang gõ qua bộ gõ (IBus/Fcitx)
        t.setPreeditArea(cur.o, preedit);
        for (auto &r : ranges) {
            if (r.start >= cur.o) r.start += preedit.size();
            else if (r.start + r.length > cur.o) r.length += preedit.size();
        }
        CharFmt f = currentFmt();
        f.underline = true;
        ranges.append({cur.o, int(preedit.size()), qfmt(f)});
    }
    if (cap) {  // ẩn chữ đầu trong dòng, vẽ riêng cỡ lớn
        QTextCharFormat hide;
        QFont tiny = qfontFor(base);
        tiny.setPixelSize(1);
        hide.setFont(tiny);
        hide.setForeground(QColor(0, 0, 0, 0));
        ranges.append({0, 1, hide});
        QFont big = qfontFor(base);
        big.setPixelSize(int(base.size * K * 1.22 * p.pf.spacing * p.pf.dropCap));
        l->capWidth = QFontMetricsF(big).horizontalAdvance(p.text.at(0)) + 3 * K;
    }
    // công thức, bảng lồng: ký tự đầu giữ chỗ đúng bề rộng khối, phần chữ thô còn lại ẩn đi
    l->embeds.clear();
    bool onlyMath = !p.text.isEmpty();
    for (int i = 0, j; i < p.len(); i = j) {
        for (j = i + 1; j < p.len() && p.fmt[j] == p.fmt[i]; j++) {}
        const CharFmt &f = doc.formats[p.fmt[i]];
        onlyMath = onlyMath && f.raw.startsWith("<m:oMath");  // đoạn chỉ có công thức: Word canh giữa
        if (pre || !isEmbed(f.raw)) continue;
        setBoxTheme(doc.pkg ? themeOf(*doc.pkg) : QByteArray());
        auto e = makeEmbed(f.raw, f, width - 2 * K, [this](const QString &id) { return doc.inlineImages.value(id); },
                           [this](QPainter &g, const QString &id, const QSizeF &size) {
                               const auto draw = doc.inlineVectors.value(id);
                               return draw && draw(g, size);
                           }, &doc.styleDefs);
        if (!e) continue;
        // đoạn trống đứng ngay trước bảng lồng nhập chung dòng với bảng: chừa lại chiều cao của đoạn trống đó
        if (f.raw.startsWith("</w:p><w:tbl>") && (i == 0 || p.text[i - 1] == PARA_SEP)) {
            const ParaFmt &empty = segmentPara(p, i);
            const QFontMetricsF m(qfontFor(doc.formats[p.endFmt]));
            auto moved = std::make_shared<Embed>(*e);
            moved->asc += (m.ascent() + m.descent() + qMax(0.0, m.leading())) * (empty.lineRule == 0 ? empty.spacing : 1) + empty.after * K;
            e = moved;
        }
        // hình neo "chữ ở trên và dưới" đứng một mình trong đoạn (thường gặp trong ô bảng): Word đặt hình cách
        // đầu đoạn đúng độ lệch đã ghi, dòng chữ (trống) của đoạn nằm dưới hình
        if (f.raw.startsWith("<w:r") && f.raw.contains("<wp:anchor") && f.raw.contains("<wp:wrapTopAndBottom") && !e->hRel) {
            static const QRegularExpression down("<wp:positionV relativeFrom=\"(?:paragraph|line)\">\\s*<wp:posOffset>(\\d+)</wp:posOffset>");
            const auto at = down.match(f.raw);
            bool alone = at.hasMatch();
            for (int k = i - 1; alone && k >= 0 && p.text[k] != PARA_SEP; k--) alone = p.text[k].isSpace();
            int end = j;
            for (; alone && end < p.len() && p.text[end] != PARA_SEP; end++) alone = p.text[end].isSpace();
            if (alone) {
                const QFontMetricsF m(qfontFor(doc.formats[end < p.len() ? p.fmt[end] : p.endFmt]));
                auto moved = std::make_shared<Embed>(*e);
                moved->asc += qMin(at.captured(1).toDouble() / 12700, 1000.0) * K;
                moved->desc = qMax(moved->desc, m.ascent() + m.descent() + qMax(0.0, m.leading()));
                e = moved;
            }
        }
        QTextCharFormat hide;
        QFont tiny = qfontFor(f);
        tiny.setPixelSize(1);
        hide.setFont(tiny);
        hide.setForeground(QColor(0, 0, 0, 0));
        hide.setFontStrikeOut(false);
        hide.setFontUnderline(false);
        if (j > i + 1) ranges.append({i + 1, j - i - 1, hide});
        QTextCharFormat hold = hide;
        QFont own = qfontFor(f);
        own.setItalic(false);
        hold.setFont(own);
        hold.setFontLetterSpacingType(QFont::AbsoluteSpacing);
        // chữ Hán giữ chỗ (ẩn) cho phép ngắt dòng ngay trước và sau khối, như Word
        QChar keeper = p.text.at(i);
        if (keeper == QChar(0x25A3)) {
            keeper = QChar(KEEPER);
            if (mapped.isNull()) mapped = t.text();
            if (i < mapped.size()) mapped[i] = keeper;
        }
        hold.setFontLetterSpacing(e->w - QFontMetricsF(own).horizontalAdvance(keeper));
        ranges.append({i, 1, hold});
        l->embeds.append({i, e});
    }
    if (onlyMath && p.pf.align == 0) { opt.setAlignment(Qt::AlignHCenter); t.setTextOption(opt); }
    const bool several = p.text.contains(PARA_SEP);
    bool mixed = false;  // các đoạn trong ô căn khác nhau: tự đặt vị trí từng dòng
    if (several)
        for (int i = 0; i < p.len(); i++)
            if (p.text[i] == PARA_SEP && segmentPara(p, i + 1).align != p.pf.align) mixed = true;
    if (mixed) { opt.setAlignment(Qt::AlignLeft); t.setTextOption(opt); }
    // gạch nối không ngắt: nhiều phông thay thế không có ký tự này, mượn phông khác làm dòng cao vọt; vẽ bằng gạch nối thường
    if (p.text.contains(QChar(0x2011))) {
        if (mapped.isNull()) mapped = t.text();
        mapped.replace(QChar(0x2011), QLatin1Char('-'));
    }
    if (!mapped.isNull()) t.setText(mapped);
    t.setFormats(ranges);
    double first = p.pf.list ? p.push : p.pf.firstLine * K;
    // Word 2013+ ép dấu cách hẹp đi tối đa chừng 1/5 để dòng căn đều nhét thêm được một từ (căn đều dãn lại
    // cho đầy dòng). Đoạn vừa trên một dòng thì giữ nguyên dấu cách.
    if (doc.shrinkSpaces && p.pf.align == 3 && p.text.contains(u' ')) {
        t.beginLayout();
        QTextLine one = t.createLine();
        bool wraps = false;
        if (one.isValid()) {
            one.setLineWidth(1e7);
            wraps = one.textLength() < p.len() || one.naturalTextWidth() > width - first;
        }
        t.endLayout();
        if (wraps) {
            for (QTextLayout::FormatRange &r : ranges)
                r.format.setFontWordSpacing(-0.2 * QFontMetricsF(r.format.font()).horizontalAdvance(u' '));
            t.setFormats(ranges);
        }
    }
    double y = 0;
    // Dung sai 0,25 pt: Word không xuống dòng vì sai số làm tròn. Chữ nghiêng: Qt trừ thêm phần chìa ra của
    // chữ cuối (right bearing) khi ngắt dòng, Word thì không, nên bù lại theo cỡ chữ.
    double slack = 0.25 * K;
    for (int i = 0, last = -1; i < p.len(); i++)
        if (p.fmt[i] != last) {
            last = p.fmt[i];
            const CharFmt &c = doc.formats[last];
            if (c.italic) slack = qMax(slack, (0.25 + 0.14 * c.size) * K);
        }
    // Điểm dừng phải đo từ đầu dòng đầu. Nếu tab cuối rơi xuống dòng sau (mục lục dài hai dòng) mà dòng
    // đầu thụt khác các dòng sau, đo lại theo dòng sau để số trang không bị đẩy xuống dòng mới.
    if (const qsizetype last = p.text.lastIndexOf('\t'); first != 0 && last > 0 && !opt.tabs().isEmpty()) {
        t.beginLayout();
        int at = -1;
        for (int i = 0;; i++) {
            QTextLine line = t.createLine();
            if (!line.isValid()) break;
            line.setLineWidth(qMax(20.0, width - (i == 0 ? first : 0)) + slack);
            if (line.textStart() < last) at = i;
        }
        t.endLayout();
        if (at > 0) {
            QList<QTextOption::Tab> tabs = opt.tabs();
            for (QTextOption::Tab &x : tabs)
                if (x.type == QTextOption::RightTab) x.position = qMin(x.position + first, width - 1 + over);
            opt = t.textOption();
            opt.setTabs(tabs);
            t.setTextOption(opt);
        }
    }
    double held = 0;  // chiều cao nửa trái đang chờ nửa phải (chảy hai bên hình)
    t.beginLayout();
    for (int i = 0;; i++) {
        QTextLine line = t.createLine();
        if (!line.isValid()) break;
        line.setLeadingIncluded(true);  // Word tính cả khoảng hở dòng của phông (Times New Roman: 1,15)
        double x = i == 0 ? first : 0;
        if (cap && i < p.pf.dropCap) x = l->capWidth;
        double w = qMax(20.0, width - x) + slack;
        if (!p.segs.isEmpty()) {   // trong ô: mỗi đoạn có lề và thụt đầu dòng riêng
            int s = 0;
            while (s + 1 < p.segs.size() && p.segs[s + 1].at <= line.textStart()) s++;
            const SegLead &g = p.segs[s];
            x = g.left + (line.textStart() == g.at ? g.first : 0) + (cap && i < p.pf.dropCap ? l->capWidth : 0);
            w = qMax(20.0, width - x - g.right) + slack;
        }
        line.setLineWidth(w);
        // "và/hoặc", "CM/GC": không tách sau dấu "/". Địa chỉ web thì Word vẫn ngắt sau "/" nên để nguyên.
        auto keepSlash = [&] {
            const int from = line.textStart(), end = from + line.textLength();
            // dòng căn đều mà không có dấu cách nào (địa chỉ web, mã lệnh): Word để nguyên, không kéo giãn từng chữ
            if (p.pf.align == 3 && end > from + 1 && end < p.len()) {
                bool plain = true;
                for (int c = from; c < end && plain; c++) plain = !p.text[c].isSpace() && p.text[c].unicode() < 0x0590;
                if (plain) line.setNumColumns(end - from, qMin(w, line.naturalTextWidth()));
            }
            const bool glued = end > from && end < p.len() && p.text[end - 1] == QChar(0x2011);  // không được ngắt sau gạch nối không ngắt
            if (end <= from || end >= p.len() || (p.text[end - 1] != '/' && !glued) || p.text[end].isSpace() || p.text[end].unicode() >= 0x2E80) return;
            for (int c = end - 2; c > from; c--)
                if (p.text[c] == ' ' || p.text[c] == '\t') {
                    const QString word = p.text.mid(c + 1, end - c - 1);
                    if (glued || (!word.contains(QLatin1String("://")) && !word.contains(QLatin1String("www.")))) line.setNumColumns(c + 1 - from, w);
                    return;
                }
        };
        if (over > 0)
            if (const qsizetype tab = p.text.lastIndexOf('\t'); tab >= line.textStart() && tab <= line.textStart() + line.textLength()) {
                line.setLineWidth(w + over);
                if (line.textStart() + line.textLength() < p.len()) line.setLineWidth(w);  // phần sau tab vẫn không vừa: như cũ
                else w += over;
            }
        keepSlash();
        double up = 0, down = 0;  // khối cao hơn dòng chữ thì dòng giãn ra
        auto grow = [&] {
            up = down = 0;
            for (const auto &e : l->embeds)
                if (e.first >= line.textStart() && e.first < line.textStart() + line.textLength()) {
                    up = qMax(up, e.second->asc - line.ascent());
                    down = qMax(down, e.second->desc - line.descent());
                }
        };
        const ParaFmt &lf = several ? segmentPara(p, line.textStart()) : p.pf;  // giãn dòng theo từng đoạn trong ô
        bool beside = false;  // nửa trái của một hàng chảy hai bên hình: dòng sau đứng cùng độ cao
        if (fit) {
            grow();
            // chiều cao báo cho chỗ chảy vòng phải bằng chiều cao dòng sẽ đặt: tính cả phông thế và "giãn tối thiểu"
            double factor = 0;
            for (int c = line.textStart(), end = line.textStart() + line.textLength(), last = -1; c < end && c < p.len(); c++)
                if (p.fmt[c] != last) { last = p.fmt[c]; factor = qMax(factor, lineFactor(doc.formats[last].font)); }
            if (factor == 0) factor = lineFactor(doc.formats[p.endFmt].font);
            double tall = (line.ascent() + line.descent() + qMax(0.0, line.leading())) * factor * lf.spacing + up + down;
            if (lf.lineRule == 2) tall = qMax(tall, lf.lineH * K);
            fit(i, lf.lineRule == 1 && l->embeds.isEmpty() ? lf.lineH * K : tall, x, w, beside);
            w += slack;  // chỗ chảy vòng trả bề rộng trần: thêm lại dung sai, không thì dòng vừa khít bị xuống dòng
            line.setLineWidth(w);
            keepSlash();
        }
        grow();
        // chiều cao thật của dòng (không làm tròn lên như QTextLine::height) để số dòng mỗi trang khớp Word
        double natural = line.ascent() + line.descent() + qMax(0.0, line.leading());
        {   // dấu cách, tab cỡ lớn hơn chữ trên dòng không làm dòng cao thêm (theo OnlyOffice, LibreOffice)
            int inkFmt = -1, blankFmt = -1;
            double ink = 0, blank = 0;
            for (int c = line.textStart(), end = line.textStart() + line.textLength(); c < end && c < p.len(); c++) {
                const QChar ch = p.text.at(c);
                if (ch == TOKEN || ch == QChar::LineSeparator) continue;
                const bool space = ch == ' ' || ch == '\t';
                int &seen = space ? blankFmt : inkFmt;
                if (seen == p.fmt[c]) continue;
                seen = p.fmt[c];
                const QFontMetricsF m(qfontFor(doc.formats[seen]));
                double &most = space ? blank : ink;
                most = qMax(most, m.ascent() + m.descent() + qMax(0.0, m.leading()));
            }
            if (ink > 0 && blank > ink + 0.5) natural *= ink / blank;
        }
        if (line.textLength() > 0 && !showMarks) {
            bool hidden = true;
            for (int c = line.textStart(), end = line.textStart() + line.textLength(); c < end && c < p.len() && hidden; c++)
                hidden = doc.formats[p.fmt[c]].vanish;
            if (hidden) {
                const CharFmt &mark = doc.formats[p.endFmt];
                const QFontMetricsF m(qfontFor(mark));
                natural = mark.vanish ? 0 : m.ascent() + m.descent() + qMax(0.0, m.leading());
            }
        }
        if (several && (line.textStart() == 0 || p.text[line.textStart() - 1] == PARA_SEP) &&
            (line.textLength() == 0 ? line.textStart() >= p.len() : line.textLength() == 1 && line.textStart() < p.len() && p.text[line.textStart()] == PARA_SEP)) {
            // đoạn trống trong ô cao theo dấu đoạn của chính nó, không theo phông của đoạn đầu ô
            const QFontMetricsF m(qfontFor(doc.formats[line.textStart() < p.len() ? p.fmt[line.textStart()] : p.endFmt]));
            natural = m.ascent() + m.descent() + qMax(0.0, m.leading());
        }
        double taller = 0;  // phông thay thế: giữ chiều cao dòng của phông gốc
        double factor = 0;
        for (int c = line.textStart(), end = line.textStart() + line.textLength(), last = -1; c < end && c < p.len(); c++)
            if (p.fmt[c] != last) { last = p.fmt[c]; factor = qMax(factor, lineFactor(doc.formats[last].font)); }
        if (factor == 0) factor = lineFactor(doc.formats[p.endFmt].font);
        if (factor != 1) { taller = natural * (factor - 1) * 0.75; natural *= factor; }
        const double raise = l->tops.isEmpty() && lf.lineRule != 1 ? p.lift : 0.0;  // ký hiệu đầu dòng cỡ to
        // dãn dòng nhiều lần chỉ nhân phần chữ, phần nhãn đẩy cao thêm thì cộng nguyên
        double h = natural * lf.spacing + raise + up + down;
        double shift = up + taller + raise;
        natural += raise;
        if (grid > 0 && lf.lineRule != 1 && natural > 0 && up == 0 && down == 0) {  // dòng bắt vào lưới của phân đoạn (w:docGrid)
            // phông chữ Hán thay thế (Noto, 1,45) cao hơn phông Word (SimSun, FangSong: 1,3): tính số ô theo Word
            double need = natural;
            bool cjk = false;
            double word = 0;
            for (int c = line.textStart(), end = line.textStart() + line.textLength(); c <= end && c < p.len() + 1; c++) {
                const bool mark = c >= p.len();
                if (mark && word > 0) break;
                if (!mark && c == end) break;
                const CharFmt &cf = doc.formats[mark ? p.endFmt : p.fmt[c]];
                const ushort u = mark ? 0 : p.text.at(c).unicode();
                if (u == ' ' || u == '\t' || u == TOKEN.unicode()) continue;
                const bool wide = (u >= 0x2E80 && u <= 0x9FFF) || (u >= 0xF900 && u <= 0xFAFF) || (u >= 0xFF00 && u <= 0xFF60);
                const bool named = !cf.font.isEmpty() && cf.font.at(0).unicode() >= 0x2E80;
                cjk = cjk || wide || named || cf.font.contains(QLatin1String("sun"), Qt::CaseInsensitive);
                const bool yahei = cf.font.contains(QStringLiteral("雅黑")) || cf.orig.contains(QStringLiteral("雅黑")) || cf.orig.contains(QLatin1String("YaHei"));
                word = qMax(word, cf.size * K * (yahei ? 1.72 : 1.3));
            }
            if (cjk && word > 0) need = qMin(natural, word);
            const double cells = qMax(1.0, std::ceil(need / grid - 0.04));
            h = cells * grid * lf.spacing;
            shift = taller + qMax(0.0, cells * grid - natural) / 2;
        }
        if (lf.lineRule == 1 && l->embeds.isEmpty()) {  // giãn dòng đúng số pt
            h = lf.lineH * K;
            shift = (h - natural) * 0.8;
        } else if (lf.lineRule == 2) h = qMax(h, lf.lineH * K);
        if (several) {
            const int at = line.textStart();
            const ParaFmt &seg = segmentPara(p, at);
            if (at > 0 && at <= p.len() && p.text[at - 1] == PARA_SEP) {  // khoảng cách giữa hai đoạn trong ô
                const ParaFmt &prev = segmentPara(p, at - 1);
                const bool same = prev.pStyle == seg.pStyle;  // contextualSpacing: cùng kiểu thì bỏ khoảng cách
                const double gap = qMax(same && prev.contextual ? 0.0 : prev.after, same && seg.contextual ? 0.0 : seg.before) * K;  // Word lấy số lớn hơn, không cộng dồn
                y += gap;
                if (!l->heights.isEmpty()) l->heights.last() += gap;
            }
            if (mixed && (seg.align == 1 || seg.align == 2)) x += qMax(0.0, w - line.naturalTextWidth()) / (seg.align == 1 ? 2 : 1);
        }
        // phải-sang-trái: thụt đầu nằm bên phải, thụt cuối bên trái (nơi gọi đã cộng thụt trái)
        line.setPosition(QPointF(p.pf.rtl ? (p.pf.indentRight - p.pf.indent) * K : x, y + shift));
        l->tops << y;
        l->heights << h;
        l->spill << (p.pf.lineRule == 0 && p.pf.spacing > 1 ? h - natural - up - down : 0.0);
        if (beside) held = h;
        else { y += qMax(h, held); held = 0; }
    }
    y += held;  // đoạn kết thúc ngay ở nửa trái
    t.endLayout();
    l->height = y;
    l->grid = grid;
    p.cache = l;
    return l.get();
}

static void tableFrame(const Block &b, double avail, double pageW, double &w, double &dx);
// định dạng của số thứ tự: dấu đoạn, rồi w:rPr của cấp danh sách đè lên
static CharFmt labelFormat(const Doc &doc, const ParaFmt &pf, int fmtIndex) {
    CharFmt f = doc.formats[fmtIndex];
    f.underline = f.strike = false;
    const auto def = doc.lists.constFind(pf.numId);
    if (pf.list && pf.list == pf.numList && def != doc.lists.constEnd()) {
        const ListLevel l = def->levels.value(pf.level);
        if (l.bold >= 0) f.bold = l.bold;
        if (l.italic >= 0) f.italic = l.italic;
        if (l.color) f.color = l.color;
        if (l.size > 0) f.size = l.size;
    }
    return f;
}

void Editor::relayout() {
    const BoxListScope boxScope(&doc.lists);
    setBoxTheme(doc.pkg ? themeOf(*doc.pkg) : QByteArray());  // phông theme trong hộp chữ
    hfViews.clear();
    lines.clear();
    boxes.clear();
    labels.clear();
    const PageSetup &ps = doc.page;
    columnRules.clear();
    blankPages.clear();
    sectStart.clear();
    headings.clear();
    geos.clear();
    // các phân đoạn: w:sectPr của từng phân đoạn, phần cuối lấy từ thiết lập chung
    QVector<SectInfo> &sects = sections;
    sects.clear();
    for (const Block &bl : doc.blocks)
        if (bl.kind == Block::Text && !bl.para.pf.sect.isEmpty()) sects << sectInfo(bl.para.pf.sect);
    {
        SectInfo last = sectInfo(doc.sectRaw);
        if (!doc.finalType.isEmpty()) last.type = doc.finalType;
        if (!doc.finalPgNum.isNull()) { const SectInfo n = sectInfo(doc.finalPgNum); last.fmt = n.fmt; last.start = n.start; }
        sects << last;
    }
    PageGeo sg = sectGeo(0);
    double top = sg.top * K, bottom = (sg.h - sg.bottom) * K;
    // đầu trang, chân trang cao hơn lề thì đẩy thân bài (như Word)
    QHash<QString, double> hfHeights;
    QHash<int, double> bottoms;  // đáy thân bài thật của từng trang (chân trang cao đẩy lên), để đặt cước chú
    QVector<Excl> excl;
    auto fitHeaders = [&](int pageIndex) {
        if (viewMode || !keptHeaders()) return;
        const PageGeo &g = geos[pageIndex];
        for (const char *kind : {"header", "footer"}) {
            const QString ref = hfRef(pageIndex, kind);
            if (ref.isEmpty()) continue;
            if (doc.hfParts.value(ref).rich) {
                double h = 0;
                Editor *view = hfView(ref, pageIndex, g, kind[0] == 'h', &h);
                // hình bọc chữ neo trong đầu trang mà thò xuống thân bài: thân bài tránh nó, như Word
                if (view && kind[0] == 'h')
                    for (const Deco &bx : std::as_const(view->boxes)) {
                        const Block &o = view->doc.blocks[bx.b];
                        if (bx.page == 0 && bx.c == -1 && o.floating() && (o.pic.wrap == 1 || o.pic.wrap == 2) && bx.r.bottom() > g.top * K + 2 * K)
                            excl.append({pageIndex, bx.r.adjusted(-8 * K, -2 * K, 8 * K, 2 * K), o.pic.wrap == 2});
                    }
                if (h <= 0) continue;
                if (kind[0] == 'h') { if (!g.fixedTop) top = qMax(top, qMin(g.headerDist * K + h, g.h * 0.45 * K)); }
                else if (!g.fixedBottom) bottom = qMin(bottom, qMax((g.h - g.footerDist) * K - h, g.h * 0.55 * K));
                continue;
            }
            const bool framed = doc.hfParts.value(ref).framed;
            if (framed && doc.hfParts.value(ref).flow.isEmpty()) continue;
            const QString key = ref + ':' + QString::number(qRound(g.textW()));
            if (!hfHeights.contains(key)) {
                double h = 0;
                QVector<Para> paras = framed ? doc.hfParts.value(ref).flow : doc.hfParts.value(ref).paras;
                joinBorders(paras);
                // dấu đoạn cuối bị ẩn (ô số trang của Word): không cộng khoảng cách sau
                if (!paras.isEmpty() && doc.formats[paras.last().endFmt].vanish) paras.last().pf.after = 0;
                // đầu, chân trang đo không theo lưới dòng: theo lưới thì chân trang dãn dòng trên văn bản chữ Hán cao quá, mất một dòng mỗi trang
                const auto saved = std::make_pair(grid, gridChar);
                grid = gridChar = 0;
                for (Para &p : paras) {
                    p.cache.reset();
                    h += lay(p, g.textW() * K)->height + (p.pf.before + p.pf.after) * K + borderRoom(p.pf, 3);
                }
                std::tie(grid, gridChar) = saved;
                if (paras.isEmpty()) h = QFontMetricsF(qfontFor(doc.formats[0])).lineSpacing();  // phần chỉ có đoạn trống
                hfHeights[key] = h;  // đoạn trống vẫn chiếm chỗ, như Word
            }
            const double h = hfHeights.value(key);
            if (h <= 0) continue;
            if (kind[0] == 'h') { if (!g.fixedTop) top = qMax(top, qMin(g.headerDist * K + h, g.h * 0.45 * K)); }
            else if (!g.fixedBottom) bottom = qMin(bottom, qMax((g.h - g.footerDist) * K - h, g.h * 0.55 * K));
        }
        bottoms[pageIndex] = bottom;
    };
    double width = sg.textW() * K, gap = 36 * K;
    int ncol = viewMode ? 1 : ps.columns;
    int page = 0, col = 0;
    double y = top, colTop = top, colBottom = bottom, secMax = top;
    QVector<double> colX{0}, colW{width};  // vị trí và bề rộng từng cột của phân đoạn
    bool uneven = false, rule = false;
    sg.first = true;
    geos << sg;
    fitHeaders(0);
    y = colTop = secMax = top;
    colBottom = bottom;
    // sang trang mới: khổ giấy theo phân đoạn đang dàn
    auto turnPage = [&](bool firstOfSection) {
        page++;
        col = 0;
        width = colW[0];
        top = sg.top * K;
        bottom = (sg.h - sg.bottom) * K;
        PageGeo next = sg;
        next.first = firstOfSection;
        if (doc.mirrorMargins && !viewMode && page % 2 == 1) std::swap(next.left, next.right);
        geos << next;
        fitHeaders(geos.size() - 1);
    };
    // lề bên trái của một trang (lề đối xứng: trang chẵn lấy lề phải)
    auto marginLeft = [&](int at) { return doc.mirrorMargins && !viewMode && at % 2 == 1 ? sg.right : sg.left; };
    auto closeColumns = [&](double end) {  // đường kẻ giữa các cột của phần vừa dàn trên trang này
        if (!rule || ncol < 2 || end <= colTop) return;
        for (int i = 0; i + 1 < ncol && i < col; i++) {  // Word chỉ kẻ tới cột cuối có chữ
            const double x = marginLeft(page) * K + (colX[i] + colW[i] + colX[i + 1]) / 2;
            columnRules.append({page, QLineF(x, colTop, x, end)});
        }
    };
    int counters[9] = {}, multi[9] = {};
    QHash<QString, QVector<int>> numbering;  // abstractNum -> số đếm từng cấp
    QSet<QString> restarted;
    labelBack.clear();
    anchorY.clear();
    auto leftX = [&] { return marginLeft(page) * K + colX[col]; };
    noteBoxes.clear();
    QHash<int, double> reserved;  // chỗ dành cho cước chú ở chân mỗi trang
    // văn bản chia cột: cước chú nằm dưới cột có chỉ số của nó (wide: phần trải cả bề ngang, inCol: phần riêng từng cột)
    QHash<int, double> wide, inCol;
    const double noteGap = 10 * K;
    double balance = 0;  // chiều cao còn lại của phân đoạn đang cân cột
    double topPad = 0;  // khoảng trước đoạn đã cộng ở đầu trang: chưa có gì đứng trên nên không ngắt vì nó
    auto held = [&](int at, int c) {  // chỗ cước chú đã chiếm ở chân cột c của trang at
        return ncol > 1 && !viewMode ? wide.value(at) + inCol.value(at * 64 + c) : reserved.value(at);
    };
    auto hold = [&](int at, int c, double h) {
        if (ncol > 1 && !viewMode) {
            double &mine = inCol[at * 64 + c];
            mine += h;
            reserved[at] = qMax(reserved.value(at), wide.value(at) + mine);
        } else {
            wide[at] += h;
            reserved[at] += h;
        }
    };
    auto need = [&](double h) {
        double limit = bottom - held(page, col);
        if (col < ncol - 1) limit = qMin(limit, colBottom);  // cột cuối được dài hơn khi cân cột
        if (y + h > limit + 0.5 && y > colTop + topPad + 0.5) {
            secMax = qMax(secMax, y);
            if (++col >= ncol) {
                closeColumns(secMax);
                if (balance > 0) balance -= ncol * (bottom - colTop);
                turnPage(false);
                colTop = top; secMax = top;
                colBottom = balance > 0 ? qMin(bottom, top + balance / ncol + 14 * K) : bottom;
            }
            width = colW[col];
            y = colTop;
        }
    };
    // cước chú nằm trong đoạn chữ [from, to)
    using Refs = QVector<QPair<int, QString>>;
    auto refs = [&](const Para &p, int from, int to) {
        Refs out;
        for (int i = from; i < qMin(to, p.len()); i++) {
            if (i > 0 && p.fmt[i - 1] == p.fmt[i]) continue;
            const int id = Doc::noteId(doc.formats[p.fmt[i]].raw);
            if (id < 0 || id >= Doc::END_NOTE) continue;
            int j = i + 1;
            while (j < p.len() && p.fmt[j] == p.fmt[i]) j++;
            out.append({id, p.text.mid(i, j - i)});
        }
        return out;
    };
    // chừa chỗ cho nội dung cao h cùng các cước chú của nó; move: được phép sang trang
    auto place = [&](double h, const Refs &list, bool move) {
        if (list.isEmpty()) { if (move) need(h); return; }
        CharFmt cf = doc.formats[0];
        cf.size = 10;
        cf.bold = cf.italic = cf.underline = false;
        cf.vert = 0;
        cf.color = 0;
        QVector<NoteBox> made;
        double total = 0;
        const bool cols = ncol > 1 && !viewMode;
        for (const auto &r : list) {
            double ny = 0;
            auto t = noteLayout(r.second + " " + QString(doc.notes.value(r.first)), qfontFor(noteFormat(doc, r.first, cf)), cols ? colW[col] : sg.textW() * K, ny, int(r.second.size()), &doc, r.first);
            ny += doc.noteSpace.value(r.first) * K;
            made.append({0, r.first, t, 0, ny});
            if (cols) { made.last().x = colX[col]; made.last().col = col; }
            total += ny;
        }
        // Cước chú dài không vừa chỗ còn lại: như Word, giữ dòng chữ ở trang này, cước chú viết tiếp sang trang sau
        // (dòng đã xếp sẵn — cột không đều, chữ tránh hình — thì h là phần nó còn lấn dưới y)
        if (!viewMode && marginTop < 0) {
            const bool longOne = std::any_of(made.cbegin(), made.cend(), [](const NoteBox &n) { return n.text->lineCount() >= 4; });
            const double gap = held(page, col) > 0 ? 0 : noteGap;
            if (longOne && y + h + total + gap > bottom - held(page, col) + 0.5) {
                // cần chỗ cho dòng chữ, các cước chú ngắn đứng trước và hai dòng đầu của cước chú dài
                double least = 0;
                for (const NoteBox &n : std::as_const(made)) {
                    if (n.text->lineCount() < 4) { least += n.h; continue; }
                    least += n.text->lineAt(0).height() + n.text->lineAt(1).height();
                    break;
                }
                if (move) need(h + least + (held(page, col) > 0 ? 0 : noteGap));
                double room = bottom - held(page, col) - y - h - (held(page, col) > 0 ? 0 : noteGap);
                if (total > room + 0.5) {
                    int on = page, c = col;
                    for (const NoteBox &n : std::as_const(made)) {
                        const QTextLayout &t = *n.text;
                        const int count = t.lineCount();
                        for (int from = 0; from < count;) {
                            NoteBox part = n;
                            part.page = on;
                            part.from = from;
                            if (ncol > 1) { part.x = colX[c]; part.col = c; }
                            double used = 0;
                            while (from < count && used + t.lineAt(from).height() <= room + 0.5) used += t.lineAt(from++).height();
                            if (from > part.from) {
                                part.to = from;
                                part.h = used;
                                hold(on, c, used + (held(on, c) > 0 ? 0 : noteGap));
                                room -= used;
                                noteBoxes << part;
                            }
                            if (from < count) {
                                if (ncol > 1 && c + 1 < ncol) c++;  // viết tiếp sang cột sau, hết cột thì sang trang
                                else { on++; c = 0; }
                                room = qMax((bottom - top) * (ncol > 1 ? 1.0 : 0.85) - held(on, c) - (ncol > 1 ? noteGap : 0.0), t.lineAt(from).height());
                            }
                        }
                    }
                    return;
                }
            }
        }
        if (move) need(h + total + (held(page, col) > 0 ? 0 : noteGap));
        for (NoteBox &n : made) {
            n.page = page;
            if (n.col >= 0) { n.col = col; n.x = colX[col]; }  // dòng vừa bị đẩy sang cột khác thì cước chú đi theo
            noteBoxes << n;
        }
        hold(page, col, total + (held(page, col) > 0 ? 0 : noteGap));
    };
    int sec = 0;
    // phân đoạn s có bắt đầu trang mới không: ngắt "liên tục" mà đổi khổ giấy hay chiều giấy thì Word vẫn sang trang
    auto opensPage = [&](int s) {
        if (sects[s].type != "continuous") return true;
        if (s <= 0) return false;
        const PageGeo a = sectGeo(s - 1), z = sectGeo(s);
        return qAbs(a.w - z.w) > 2 || qAbs(a.h - z.h) > 2;
    };
    // vào phân đoạn mới: số cột riêng; kết thúc bằng ngắt liên tục thì cân các cột
    auto startSection = [&](int from) {
        if (sec >= 0 && sec < sects.size()) sectStart.insert(sec, page);
        const bool last = sec >= sects.size() - 1;
        const SectInfo &info = sects[qBound(0, sec, int(sects.size()) - 1)];
        const PageGeo next = sectGeo(sec);  // lề trái phải theo phân đoạn, khổ giấy đổi khi sang trang
        sg.sec = next.sec;
        sg.left = next.left;
        sg.right = next.right;
        // phân đoạn liên tục: lề trên dưới, khổ giấy mới áp dụng từ trang sau (turnPage đọc từ sg)
        sg.top = next.top;
        sg.bottom = next.bottom;
        sg.headerDist = next.headerDist;
        sg.footerDist = next.footerDist;
        sg.w = next.w;
        sg.h = next.h;
        ncol = viewMode ? 1 : last ? ps.columns : info.cols;
        gap = (last ? ps.columnSpace : info.space) * K;
        width = qMax(12.0 * K, (sg.textW() * K - gap * (ncol - 1)) / ncol);
        colX.clear();
        colW.clear();
        uneven = ncol > 1 && info.colW.size() == ncol && (!last || ncol == info.cols);
        for (int i = 0; i < ncol; i++) {
            if (uneven) {
                colX << (i ? colX[i - 1] + colW[i - 1] + info.colGap[i - 1] * K : 0);
                colW << info.colW[i] * K;
            } else {
                colX << i * (width + gap);
                colW << width;
            }
        }
        rule = info.sep;
        width = colW[0];
        col = 0;
        if (!viewMode && ncol > 1 && y > top + 0.5 && bottom - y < 14 * K) {  // hết chỗ cho một dòng: cả phần cột sang trang sau
            turnPage(false);
            y = top;
        }
        // một cột: đỉnh cột vẫn là đỉnh trang, để bảng ngay sau chỗ đổi phần liên tục vẫn sang trang được
        secMax = y;
        colTop = ncol > 1 ? y : top;
        colBottom = bottom;
        balance = 0;
        if (ncol < 2 || last || sects[sec + 1].type != "continuous") return;
        double total = 0;
        for (int i = from; i < doc.blocks.size(); i++) {
            Block &x = doc.blocks[i];
            if (x.kind == Block::Text) {
                Laid *l = lay(x.para, qMax(40.0, width - x.para.pf.indent * K));
                total += l->height + (x.para.pf.before + x.para.pf.after) * K;
                if (!x.para.pf.sect.isEmpty()) break;
            } else if (x.kind == Block::Break) return;  // có ngắt cột thì theo ngắt cột
            else if (x.kind == Block::Table && !x.tblPr.contains(QLatin1String("<w:tblpPr"))) {  // bỏ sót bảng thì cột đầu chỉ chứa vài hàng, cả bảng dồn sang cột sau
                const int cols = x.rows > 0 ? x.cells.size() / x.rows : 0;
                for (int r = 0; r < x.rows; r++) {
                    double rowH = 0;
                    for (int c = 0; c < cols; c++) {
                        Para &cell = x.cells[r * cols + c];
                        if (x.covered(r * cols + c) || c >= x.colFrac.size()) continue;
                        rowH = qMax(rowH, lay(cell, qMax(40.0, x.colFrac[c] * width - 10.8 * K))->height);
                    }
                    total += rowH;
                }
            }
        }
        balance = total;
        colBottom = qMin(bottom, y + total / ncol + 14 * K);
    };
    startSection(0);
    QString frameTag;  // khung đoạn (w:framePr) đang mở: các đoạn liền nhau cùng khung xếp chồng trong đó
    double frameY = 0;
    int framePage = -1, frameAfter = -2;  // khối đứng cuối khung
    int floatPage = -1, floatCol = -1;  // bảng nổi vừa đặt: bảng, ảnh theo sau không được đè lên
    double floatBottom = 0, floatLeft = 0, floatRight = 0;
    double lastAfter = 0;  // khoảng sau của đoạn liền trước: Word lấy số lớn hơn giữa "sau" và "trước"
    QVector<int> blockSec(doc.blocks.size(), 0);
    int chainFree = -1;  // đến khối này thì bỏ luật "đi liền đoạn sau" (chuỗi quá dài)
    // Số thứ tự / dấu đầu dòng của một đoạn: dùng chung cho đoạn thân bài và đoạn trong ô bảng
    auto number = [&](const ParaFmt &pf, int fmtIndex, double &ind, double &push, QString &label, double &back) {
        const bool defined = pf.list && pf.list == pf.numList && doc.lists.contains(pf.numId);
        if (defined) {
            const ListDef &def = doc.lists[pf.numId];
            QVector<int> &count = numbering[def.abs];
            if (count.isEmpty()) count = QVector<int>(9, INT_MIN);
            const int lv = pf.level;
            for (auto it = def.restart.begin(); it != def.restart.end(); ++it) {
                const QString key = pf.numId + ":" + QString::number(it.key());
                // mức đặt lại chỉ có hiệu lực khi chính cấp đó xuất hiện: mục con không xoá bộ đếm của cấp cha
                if (it.key() == lv && !restarted.contains(key)) { restarted << key; count[it.key()] = it.value() - 1; }
            }
            const ListLevel l = def.levels.value(lv);
            count[lv] = count[lv] == INT_MIN ? l.start : count[lv] + 1;
            // cấp trên chưa có đoạn nào nhưng số của nó đã hiện trong nhãn: Word coi như đã đếm, đoạn cấp đó sau này là số kế tiếp
            for (int i = 0; i < lv; i++) if (count[i] == INT_MIN) count[i] = def.levels.value(i).start;
            for (int i = lv + 1; i < 9; i++) count[i] = INT_MIN;
            ind += l.left * K;
            QString s;
            if (l.fmt == "bullet") {
                const uint ch = l.text.isEmpty() ? 0x2022 : l.text.at(0).unicode();
                s = QString(QChar(ch == 0xF0B7 ? 0x2022 : ch == 0xF0A7 ? 0x25AA : ch == 0xF0D8 ? 0x27A2 : ch == 0xF071 ? 0x2751 : ch == 0xF06E ? 0x25A0 : ch == 0xF06F || ch == 0xF0A8 ? 0x25A1 : ch == 0xF0E0 ? 0x2192 : ch == 0xF0FE ? 0x2612 : ch == 0xF0FC ? 0x2713 : ch == 0xF076 ? 0x2756
                                  : ch == 'o' ? 0x25E6 : (ch >= 0xF000 && ch <= 0xF0FF) ? 0x2022 : ch));
            } else if (l.fmt != "none") {
                s = l.text;
                for (int i = 8; i >= 0; i--) {
                    const QString mark = QLatin1Char('%') + QString::number(i + 1);
                    if (!s.contains(mark)) continue;
                    const ListLevel x = def.levels.value(i);
                    const int n = count[i] == INT_MIN ? x.start : count[i];
                    // isLgl: đánh số kiểu văn bản pháp luật, mọi cấp đều viết bằng số thường
                    s.replace(mark, numberText(n, l.legal && x.fmt != "decimalZero" && !x.fmt.startsWith("custom:0") ? QString("decimal") : x.fmt));
                }
            }
            label = s;
            // Vị trí số theo căn lề của cấp; chữ bắt đầu ở mốc lề treo, nếu số quá dài thì nhảy tới mốc tab kế tiếp
            const CharFmt lf = labelFormat(doc, pf, fmtIndex);
            const QFont lfont = qfontFor(lf);
            const QFontMetricsF fm(lfont);
            static QHash<QString, double> widths;  // đo bề rộng nhãn số khá đắt, nhiều đoạn trùng nhãn
            if (widths.size() > 20000) widths.clear();
            const QString wkey = lf.font + QChar(1) + s + QChar(1) + QChar(ushort(lfont.pixelSize())) + QChar(ushort('a' + lf.bold + 2 * lf.italic));
            auto cached = widths.constFind(wkey);
            if (cached == widths.constEnd()) cached = widths.insert(wkey, fm.horizontalAdvance(s));
            const double wide = *cached;
            const double at = ind - (pf.firstLine != 0 ? -pf.firstLine : l.hanging) * K - (l.jc == 2 ? wide : l.jc == 1 ? wide / 2 : 0.0);  // tính từ lề trái của trang
            const double end = at + wide;
            double text = ind;
            if (l.suff) text = end + (l.suff == 1 ? fm.horizontalAdvance(' ') : 0.0);
            else if (end > ind - 0.5) {
                text = (std::floor((end + 1) / (36 * K)) + 1) * 36 * K;
                for (const TabStop &ts : tabStops(pf))
                    if (ts.pos * K > end + 1) { text = qMin(text, ts.pos * K); break; }
            } else if (pf.firstLine <= 0) {  // điểm dừng tab đứng trước lề treo thì Word dừng ở đó
                for (const TabStop &ts : tabStops(pf))
                    if (ts.pos * K > end + 1) { if (ts.pos * K < ind - 0.5) text = ts.pos * K; break; }
            }
            push = text - ind;
            back = ind - at;
        } else if (pf.list == 3) {
            ind += 36 * (pf.level + 1) * K;
            back = (pf.list == 3 ? 36 : 18) * K;
            for (int i = pf.level + 1; i < 9; i++) multi[i] = 0;
            multi[pf.level]++;
            QString s;
            for (int i = 0; i <= pf.level; i++) s += QString::number(qMax(1, multi[i])) + ".";
            label = s;
        } else if (pf.list) {
            ind += 36 * (pf.level + 1) * K;
            back = (pf.list == 3 ? 36 : 18) * K;
            if (pf.list == 2) {
                for (int i = pf.level + 1; i < 9; i++) counters[i] = 0;
                int n = ++counters[pf.level];
                QString s = QString::number(n);
                if (pf.level % 3 == 1) s = QString(QChar('a' + (n - 1) % 26));
                if (pf.level % 3 == 2) {
                    static const char *ro[] = {"x", "ix", "v", "iv", "i"};
                    static const int rv[] = {10, 9, 5, 4, 1};
                    s.clear();
                    for (int i = 0, m = n; i < 5; i++) while (m >= rv[i]) { s += ro[i]; m -= rv[i]; }
                }
                label = s + ".";
            } else label = QString(QChar(pf.level % 2 ? 0x25E6 : 0x2022));
        } else std::fill(std::begin(counters), std::end(counters), 0);
    };
    // chú thích cuối của các đoạn [from, to): xếp nối sau đoạn cuối, sang trang khi hết chỗ
    int endsFrom = 0;
    auto emitEnds = [&](int from, int to) {
        QVector<QPair<int, QString>> ends;
        auto collect = [&](const Para &p) {
            for (int i = 0; i < p.len(); i++) {
                if (i > 0 && p.fmt[i - 1] == p.fmt[i]) continue;
                const int id = Doc::noteId(doc.formats[p.fmt[i]].raw);
                if (id < Doc::END_NOTE) continue;
                int j = i + 1;
                while (j < p.len() && p.fmt[j] == p.fmt[i]) j++;
                ends.append({id, p.text.mid(i, j - i)});
            }
        };
        for (int at = from; at < to && at < doc.blocks.size(); at++) {
            const Block &b = doc.blocks[at];
            if (b.kind == Block::Text) collect(b.para);
            for (const Para &p : b.cells) collect(p);
        }
        if (ends.isEmpty()) return;
        double ey = qMax(y, secMax) + noteGap;
        CharFmt cf = doc.formats[0];
        cf.size = 10;
        cf.bold = cf.italic = cf.underline = false;
        cf.vert = 0;
        cf.color = 0;
        for (const auto &r : std::as_const(ends)) {
            double h = 0;
            auto t = noteLayout(r.second + " " + QString(doc.notes.value(r.first)), qfontFor(noteFormat(doc, r.first, cf)), sg.textW() * K, h, int(r.second.size()), &doc, r.first);
            h += doc.noteSpace.value(r.first) * K;
            // chú thích cuối dài hơn chỗ còn lại: viết hết chỗ này rồi sang trang sau tiếp, như Word
            if (ey + h > bottom - reserved.value(page) && t->lineCount() >= 4 && !viewMode) {
                for (int at = 0, count = t->lineCount(); at < count;) {
                    NoteBox part{page, r.first, t, ey, 0};
                    part.from = at;
                    double used = 0;
                    while (at < count && ey + used + t->lineAt(at).height() <= bottom - reserved.value(page) + 0.5)
                        used += t->lineAt(at++).height();
                    if (at > part.from) {
                        part.to = at;
                        part.h = used;
                        noteBoxes << part;
                        ey += used;
                    }
                    if (at < count) {
                        if (at == part.from && ey <= top + noteGap + 0.5) break;  // một dòng cũng không vừa trang
                        turnPage(false);
                        ey = top + noteGap;
                    }
                }
                continue;
            }
            if (ey + h > bottom - reserved.value(page)) {
                turnPage(false);
                ey = top + noteGap;
            }
            noteBoxes.append({page, r.first, t, ey, h});
            ey += h;
        }
        y = secMax = ey;
    };
    for (int b = 0; b < doc.blocks.size(); b++) {
        Block &bl = doc.blocks[b];
        blockSec[b] = sec;
        if (bl.kind != Block::Text && bl.kind != Block::Image && !bl.floating()) lastAfter = 0;
        if (bl.kind != Block::Text && !bl.floating()) std::fill(std::begin(counters), std::end(counters), 0);
        if (bl.floating()) {
            const double w = bl.pic.w * K;
            double h = bl.pic.h * K;
            if (bl.pic.shape >= 0 && !bl.pic.rot && bl.pic.text == bl.pic.origText) {
                // hộp "tự giãn theo chữ": cao thêm cho đủ chữ; cỡ lưu trong tệp dư quá nhiều (tệp sinh từ mẫu) thì co lại như Word
                const double fit = qMin(textBoxFitHeight(bl.pic.orig, doc.formats[0], w, &doc.styleDefs), geo(page).h * K);
                if (fit > 0 && fit < 0.7 * h) h = fit;
                else if (marginTop < 0) h = qMax(h, fit);
            }
            // hình neo theo đoạn: đoạn chứa nó phải sang trang thì hình đi theo, không nằm lại cuối trang trước
            if (bl.pic.vrel == 0 && !viewMode && marginTop < 0 && (b == 0 || !doc.blocks[b - 1].floating())) {
                int n = b + 1;
                while (n < doc.blocks.size() && doc.blocks[n].floating()) n++;
                if (n < doc.blocks.size() && doc.blocks[n].kind == Block::Text) {
                    Para &next = doc.blocks[n].para;
                    Laid *nl = lay(next, qMax(40.0, width - (next.pf.indent + next.pf.indentRight) * K));
                    const int count = nl->tops.size();
                    const int first = next.pf.keepLines || (next.pf.widow && count <= 3) ? count : qMin(count, next.pf.widow ? 2 : 1);
                    if (first > 0) need(qMax(0.0, next.pf.before * K - (doc.sumSpacing ? 0.0 : lastAfter)) + nl->tops[first - 1] + nl->heights[first - 1] - nl->spill.value(first - 1));
                }
            }
            placeFloating(bl.pic, page, leftX(), width, y);
            // hình rộng cả cột neo theo đoạn mà thò khỏi tờ giấy: Word đưa cả đoạn neo sang trang, không đẩy hình đè lên chữ
            if (!viewMode && marginTop < 0 && bl.pic.vrel == 0 && (bl.pic.wrap == 1 || bl.pic.wrap == 2) && w >= 0.9 * width &&
                bl.pic.y >= -1 && bl.pic.y * K <= h && h <= bottom - top && y + bl.pic.y * K + h > geo(page).h * K) {  // đặt tít xa dưới đoạn neo thì Word chỉ đẩy hình lên cho vừa trang
                need(bl.pic.y * K + h);
                placeFloating(bl.pic, page, leftX(), width, y);
            }
            double grow = 0, shift = 0;  // hộp chữ không ngắt dòng tự giãn ngang: Word nới bề rộng, giữ mép đang canh
            if (bl.pic.shape >= 0 && !bl.pic.rot && bl.pic.text == bl.pic.origText) {
                const double fit = qMin(textBoxFitWidth(bl.pic.orig, doc.formats[0], h, &doc.styleDefs), geo(page).w * K);
                // chữ dọc tự giãn thì hộp co lại được, chữ ngang chỉ nới thêm
                if (fit > 0) grow = bl.pic.orig.contains(QLatin1String("vert=\"")) && !bl.pic.orig.contains(QLatin1String("vert=\"horz\"")) ? fit - w : qMax(0.0, fit - w);
                shift = bl.pic.halign == 2 ? grow : bl.pic.halign == 1 ? grow / 2 : 0;
            }
            // hình không bọc chữ được thò ra ngoài mép giấy như tệp ghi (Word cắt ở mép), chỉ giữ lại một phần để còn bấm được
            const bool loose = bl.pic.wrap != 1 && bl.pic.wrap != 2 && marginTop < 0;
            const double x = loose ? qBound(qMin(0.0, 18 * K - w), leftX() + bl.pic.x * K, qMax(0.0, geo(page).w * K - 18 * K))
                                   : qBound(0.0, leftX() + bl.pic.x * K, qMax(0.0, geo(page).w * K - w));
            // đầu, chân trang: hộp chữ cao mà chữ ít được thò ra ngoài mép giấy như Word, không đẩy ngược lên
            const double fy = marginTop >= 0 ? qMax(0.0, y + bl.pic.y * K)
                              : loose ? qBound(qMin(0.0, 18 * K - h), y + bl.pic.y * K, qMax(0.0, geo(page).h * K - 18 * K))
                                      : qBound(0.0, y + bl.pic.y * K, qMax(0.0, geo(page).h * K - h));
            anchorY[b] = y;
            boxes.append({page, b, -1, QRectF(x - shift, fy, w + grow, h)});
            if (bl.pic.wrap == 1 || bl.pic.wrap == 2)
                excl.append({page, QRectF(x, fy, w, h).adjusted(-8 * K, -2 * K, 8 * K, 2 * K), bl.pic.wrap == 2,
                             bl.pic.orig.contains(QLatin1String("wrapText=\"bothSides\""))});
        } else if (bl.kind == Block::Break) {
            // đoạn riêng chỉ có dấu ngắt trang mà cuối trang không còn đủ một dòng: Word đẩy nó sang trang sau rồi mới ngắt
            // (dấu trang đứng trước dấu ngắt làm đoạn bị tách đôi: nửa trước chỉ có dấu vô hình, vẫn là đoạn chỉ có ngắt trang)
            const bool alone = !(bl.join & 3) || ((bl.join & 3) == 1 && b > 0 && doc.blocks[b - 1].kind == Block::Text &&
                                                  doc.blocks[b - 1].para.text.count(TOKEN) == doc.blocks[b - 1].para.len());
            if (!viewMode && !bl.column && !bl.pbb && alone && y > top + 0.5) {
                const Laid *mark = lay(bl.para, width);
                if (mark->tops.size() && y + mark->height - mark->spill.value(mark->spill.size() - 1) > bottom - reserved.value(page) + K) {
                    closeColumns(secMax);
                    turnPage(false);
                    y = colTop = secMax = top;
                    colBottom = bottom;
                }
            }
            boxes.append({page, b, -1, QRectF(leftX(), qMin(y, bottom - 12 * K), width, 12 * K)});
            secMax = qMax(secMax, y);
            // "Ngắt trang trước" ở đoạn đầu văn bản hoặc ngay sau ngắt phần sang trang: Word không chèn trang trắng
            bool already = false;
            if (bl.pbb) {
                int p = b - 1;
                while (p >= 0 && doc.blocks[p].floating()) p--;
                already = p < 0 || (y <= top + 0.5 && col == 0 && doc.blocks[p].kind == Block::Text && !doc.blocks[p].para.pf.sect.isEmpty());
                // ngắt trang tay rồi tới tiêu đề "ngắt trang trước": Word chỉ sang một trang
                already = already || (p >= 0 && y <= top + 0.5 && col == 0 && doc.blocks[p].kind == Block::Break && !doc.blocks[p].column);
            }
            // ngắt trang nằm chung đoạn với ngắt phân đoạn sang trang: chỉ sang một trang, không để trang trắng
            if (!bl.column && (bl.join & 3) && b + 1 < doc.blocks.size() && doc.blocks[b + 1].kind == Block::Text) {
                const Para &n = doc.blocks[b + 1].para;
                already = already || (n.len() == 0 && !n.pf.sect.isEmpty() && sec + 1 < sects.size() && sects[sec + 1].type != "continuous");
            }
            if (bl.column && col + 1 < ncol) { width = colW[++col]; y = colTop; }
            else if (already) {}
            else if (viewMode) y += 16 * K;
            else { closeColumns(secMax); turnPage(false); y = colTop = secMax = top; colBottom = bottom; }
        } else if (bl.kind == Block::Image) {
            double w = bl.pic.w * K, h = bl.pic.h * K;
            // hình trong tệp rộng hơn lề: Word giữ nguyên cỡ, tràn sang lề phải (không quá mép giấy)
            const double wmax = viewMode || bl.pic.orig.isEmpty() ? width : qMax(width, geo(page).w * K - leftX());
            if (w > wmax) { h *= wmax / w; w = wmax; }
            if (h > bottom - top) { w *= (bottom - top) / h; h = bottom - top; }
            if (floatPage == page && floatCol == col && y < floatBottom) y = floatBottom;
            double with = h;  // đoạn chứa hình đặt "đi liền đoạn sau": chừa chỗ cho chú thích ngay dưới
            if (bl.para.pf.keepNext && !viewMode && b + 1 < doc.blocks.size() && doc.blocks[b + 1].kind == Block::Text) {
                Para &next = doc.blocks[b + 1].para;
                Laid *nl = lay(next, width);
                const int count = nl->tops.size();
                const int first = next.pf.keepLines || (next.pf.widow && count <= 3) ? count : qMin(count, next.pf.widow ? 2 : 1);
                if (first > 0) with += bl.para.pf.after * K + next.pf.before * K + nl->tops[first - 1] + nl->heights[first - 1] - nl->spill.value(first - 1);
            }
            // đoạn chỉ có hình: khoảng trước, sau và giãn dòng theo đoạn chứa nó, như Word
            const double lead = y > colTop + 0.5 ? qMax(0.0, bl.para.pf.before * K - (doc.sumSpacing ? 0.0 : lastAfter)) : 0.0;
            double extra = 0;
            if (bl.para.pf.lineRule == 0 && bl.para.pf.spacing > 1 && bl.para.endFmt >= 0 && bl.para.endFmt < doc.formats.size()) {
                const QFontMetricsF m(qfontFor(doc.formats[bl.para.endFmt]));
                extra = (bl.para.pf.spacing - 1) * (m.ascent() + m.descent() + qMax(0.0, m.leading()));
            }
            // phân đoạn có lưới dòng: dòng chứa hình chiếm trọn số ô, hình nằm giữa
            const double pitch = !viewMode && sec < sects.size() ? sects[sec].gridPitch * K : 0.0;
            const double cell = pitch > 0 && bl.para.pf.lineRule != 1 && !bl.para.pf.pExtra.contains(QLatin1String("<w:snapToGrid w:val=\"0\"")) ? std::ceil(h / pitch - 0.04) * pitch - h : 0.0;
            if (cell > 0) extra = cell / 2;
            need((with <= bottom - top ? with : h) + lead + qMax(0.0, cell));
            double x = leftX() + (bl.pic.align == 1 ? qMax(0.0, width - w) / 2 : bl.pic.align == 2 ? qMax(0.0, width - w) : 0);
            if (y > colTop + 0.5) y += lead;
            if (cell > 0) y += cell / 2;
            boxes.append({page, b, -1, QRectF(x, y, w, h)});
            lastAfter = bl.para.pf.after * K;
            y += h + extra + lastAfter;
        } else if (bl.kind == Block::Table) {
            const int cols = bl.cols;
            for (int idx = 0; idx < bl.cells.size(); idx++) {
                if (bl.covered(idx)) continue;
                Para &c = bl.cells[idx];
                QVector<SegLead> segs;
                bool needed = false;
                for (int at = 0;;) {
                    const ParaFmt &pf = segmentPara(c, at);
                    double ind = pf.indent * K, push = 0, back = -1e9;
                    SegLead g;
                    g.at = at;
                    const int mark = c.text.indexOf(PARA_SEP, at);
                    number(pf, mark >= 0 ? c.fmt[mark] : c.endFmt, ind, push, g.label, back);
                    g.left = ind - c.pf.indent * K;
                    g.first = pf.list ? push : pf.firstLine * K;
                    g.right = qMax(0.0, pf.indentRight * K);
                    g.back = back > -1e8 ? back : 0;
                    needed = needed || pf.list || g.left != 0 || g.right != 0 || (at > 0 && g.first != segs.first().first);
                    segs << g;
                    const int sep = c.text.indexOf(PARA_SEP, at);
                    if (sep < 0) break;
                    at = sep + 1;
                }
                if (!needed) segs.clear();
                if (segs != c.segs) { c.segs = segs; c.touch(); }
            }
            double tw = width, dx = 0;  // bề rộng và độ lùi của bảng như tệp ghi
            tableFrame(bl, width, geo(page).w * K, tw, dx);
            const double beside = y;  // chỗ neo trước khi né bảng nổi đứng trước
            const bool stacked = floatPage == page && floatCol == col && y < floatBottom;
            if (stacked) y = floatBottom;
            // Bảng nổi (w:tblpPr) hẹp hơn cột chữ: đặt tại chỗ ghi trong tệp, chữ theo sau chảy vòng quanh
            bool floats = false, pinnedLow = false;
            double flowY = y, under = 0;
            double gapL = 0, gapR = 0;
            const int floatOn = page, floatIn = col;
            if (const qsizetype at = bl.tblPr.indexOf(QLatin1String("<w:tblpPr ")); at >= 0 && !viewMode) {
                const QString tag = bl.tblPr.mid(at, bl.tblPr.indexOf('>', at) - at);
                auto attr = [&](const char *name) {
                    const qsizetype v = tag.indexOf(QLatin1String(name));
                    if (v < 0) return QString();
                    const qsizetype from = v + qstrlen(name);
                    return tag.mid(from, tag.indexOf('"', from) - from);
                };
                const QString horz = attr("w:horzAnchor=\""), vert = attr("w:vertAnchor=\""), xs = attr("w:tblpXSpec=\"");
                // nhiều cột mà bảng neo theo lề hoặc trang: đo so với cả vùng chữ, không phải một cột
                const bool wide = ncol > 1 && (horz == "margin" || horz == "page");
                const bool narrow = tw < (wide ? geo(page).textW() * K : width) - 36 * K;
                // bảng rộng hết cột neo theo trang: chỉ đặt tuyệt đối khi chỗ neo nằm dưới dòng chữ hiện tại (khối chân bìa...)
                const double pinned = (vert == "page" ? 0.0 : top) + attr("w:tblpY=\"").toDouble() / 20 * K;
                // bảng hẹp neo theo trang/lề ở thấp hơn chỗ đang dàn cũng đặt đúng chỗ ghi trong tệp
                const bool low = (vert == "page" || vert == "margin") && attr("w:tblpYSpec=\"").isEmpty() && pinned > y + 36 * K &&
                                 pinned < bottom - 18 * K;
                // bảng nổi "đặt ở trên cùng lề" ngay đầu trang (khối bìa): vẫn canh ngang như tệp ghi
                const bool atTop = vert != "page" && attr("w:tblpYSpec=\"") == "top" && (xs == "right" || xs == "center") && y <= top + 30 * K &&
                                   (b == 0 || (doc.blocks[b - 1].kind == Block::Text && doc.blocks[b - 1].para.len() == 0));
                if (atTop && narrow) y = top;
                if (low || (narrow && (atTop || vert == "text" || (vert.isEmpty() && attr("w:tblpYSpec=\"").isEmpty() && attr("w:tblpY=\"").toDouble() < 400)))) {
                    floats = true;
                    pinnedLow = low;
                    const double from = horz == "page" ? -leftX() : wide ? -colX[col] : 0;
                    const double span = horz == "page" ? geo(page).w * K : wide ? geo(page).textW() * K : width;
                    double at_x = from + attr("w:tblpX=\"").toDouble() / 20 * K;
                    if (xs == "right" || xs == "outside") at_x = from + span - tw;
                    else if (xs == "center") at_x = from + (span - tw) / 2;
                    else if (xs == "left" || xs == "inside") at_x = from;
                    dx = qBound(-leftX(), at_x, qMax(-leftX(), geo(page).w * K - leftX() - tw));
                    // hai bảng nổi cùng chỗ neo mà không đè nhau theo chiều ngang thì đứng cạnh nhau, như Word
                    if (stacked && !low && (dx >= floatRight - 1 || dx + tw <= floatLeft + 1)) { under = floatBottom; y = flowY = beside; }
                    floatLeft = dx;
                    floatRight = dx + tw;
                    gapL = attr("w:leftFromText=\"").toDouble() / 20 * K;
                    gapR = attr("w:rightFromText=\"").toDouble() / 20 * K;
                    y = low ? pinned : qMax(qMin(y, 18.0 * K), y + qBound(-500.0, attr("w:tblpY=\"").toDouble() / 20, 500.0) * K);
                }
            }
            // bảng nổi rộng hết cột ở đầu trang với tblpY âm: nhích lên vào lề như tệp ghi
            if (!floats && !viewMode && y <= top + 1 && !bl.tblPr.contains(QLatin1String("w:vertAnchor=\"page\""))) {
                if (const qsizetype at = bl.tblPr.indexOf(QLatin1String("w:tblpY=\"-")); at >= 0)
                    y = qMax(18.0 * K, y + qMax(-500.0, bl.tblPr.mid(at + 9, 8).section('"', 0, 0).toDouble() / 20) * K);
            }
            double floatTop = y;
            const QVector<double> *widths = &bl.colFrac;
            auto cellW = [&](int i) {
                double w = 0;
                for (int k = i % cols; k < qMin(cols, i % cols + bl.hspan(i)); k++) w += (*widths)[k];
                return w * tw;
            };
            auto mergeEnd = [&](int i) {  // hàng cuối của ô gộp dọc
                int r = i / cols;
                if (bl.vmerge(i) == 1)
                    while (r + 1 < bl.rows && bl.vmerge((r + 1) * cols + i % cols) == 2) r++;
                return r;
            };
            // lề, hướng chữ và căn dọc của từng ô: đọc một lần cho cả bảng (bảng dài gọi lại rất nhiều lần)
            QVector<CellPad> pads(bl.cells.size());
            QVector<short> turns(bl.cells.size(), 0), aligns(bl.cells.size(), 0);
            for (int i = 0; i < bl.cells.size(); i++) {
                pads[i] = cellPad(bl, i);
                aligns[i] = bl.look.valign;
                const QString x = bl.tcExtra.value(i);
                if (x.isEmpty()) continue;
                if (const qsizetype at = x.indexOf(QLatin1String("<w:textDirection ")); at >= 0) {
                    const QString v = x.mid(at, 50).section('"', 1, 1);
                    turns[i] = v == "btLr" ? -90 : v == "tbRl" || v == "tbRlV" ? 90 : 0;
                }
                if (const qsizetype at = x.indexOf(QLatin1String("<w:vAlign w:val=\"")); at >= 0) {
                    const QStringView v = QStringView(x).mid(at + 17, 8);
                    aligns[i] = v.startsWith(QLatin1String("center")) ? 1 : v.startsWith(QLatin1String("bottom")) ? 2 : 0;
                }
            }
            auto turned = [&](int i) { return int(turns[i]); };  // -90 từ dưới lên, 90 từ trên xuống
            // bảng tự co giãn: cột hẹp hơn từ dài nhất (hoặc ô cấm xuống dòng) thì Word nới cột đó, thu cột còn thừa chỗ
            QVector<double> frac = bl.colFrac;
            if (!viewMode && bl.rows > 0 && cols > 1 && frac.size() >= cols && bl.cells.size() <= 1500 && !bl.tblPr.contains(QLatin1String("w:type=\"fixed\""))) {
                auto wordish = [](QChar c) { return c.isLetterOrNumber() && c.unicode() < 0x2E80; };
                auto room = [&](int i) { return frac[i % cols] * tw - pads[i].l - pads[i].r - bl.cells[i].pf.indent * K; };
                QVector<int> tight;  // ô đang bị bẻ giữa từ, hoặc cấm xuống dòng mà vẫn xuống dòng
                for (int i = 0; i < bl.cells.size(); i++) {
                    if (bl.covered(i) || bl.hspan(i) != 1 || turns[i]) continue;
                    Para &p = bl.cells[i];
                    Laid *l = lay(p, qMax(20.0, room(i)));
                    const bool noWrap = bl.tcExtra.value(i).contains(QLatin1String("<w:noWrap/>"));
                    for (int n = 1; n < l->layout.lineCount(); n++) {
                        const int at = l->layout.lineAt(n).textStart();
                        if (at <= 0 || at >= p.len()) continue;
                        if ((noWrap && p.text[at - 1] != PARA_SEP && p.text[at - 1] != QChar(0x2028)) || (wordish(p.text[at - 1]) && wordish(p.text[at]))) {
                            tight << i;
                            break;
                        }
                    }
                }
                if (!tight.isEmpty()) {
                    QVector<double> full(cols, 0), word(cols, 0);  // bề rộng cả đoạn và từ dài nhất của mỗi cột (kể lề ô)
                    for (int i = 0; i < bl.cells.size(); i++) {
                        if (bl.covered(i) || bl.hspan(i) != 1 || turns[i]) continue;
                        Para &p = bl.cells[i];
                        const int c = i % cols;
                        const double pad = pads[i].l + pads[i].r + (p.pf.indent + p.pf.indentRight) * K + 1;
                        const bool noWrap = bl.tcExtra.value(i).contains(QLatin1String("<w:noWrap/>"));
                        Laid *l = lay(p, 20000);
                        for (int n = 0; n < l->layout.lineCount(); n++) {
                            const QTextLine line = l->layout.lineAt(n);
                            full[c] = qMax(full[c], line.naturalTextWidth() + pad);
                            const int end = line.textStart() + line.textLength();
                            for (int at = line.textStart(), from = at; at <= end; at++) {
                                if (at < end && at < p.len() && !p.text[at].isSpace() && p.text[at] != PARA_SEP) continue;
                                if (at > from) word[c] = qMax(word[c], qAbs(line.cursorToX(at) - line.cursorToX(from)) + pad);
                                from = at + 1;
                            }
                            if (noWrap) word[c] = qMax(word[c], line.naturalTextWidth() + pad);
                        }
                        p.cache.reset();
                    }
                    // chỉ lấy chỗ trống thật của các cột khác, không ép cột nào phải xuống thêm dòng (đối chiếu số trang Word ghi)
                    double deficit = 0, spare = 0;
                    for (int c = 0; c < cols; c++) {
                        const double w = frac[c] * tw;
                        if (w < word[c]) deficit += word[c] - w;
                        else spare += qMax(0.0, w - qMax(full[c], word[c]));
                    }
                    if (deficit > 0 && deficit <= spare) {
                        for (int c = 0; c < cols; c++) {
                            const double w = frac[c] * tw;
                            if (w < word[c]) frac[c] = word[c] / tw;
                            else frac[c] = (w - deficit * qMax(0.0, w - qMax(full[c], word[c])) / spare) / tw;
                        }
                    }
                }
            }
            widths = &frac;
            QVector<double> rowH(bl.rows, 0), cellH(bl.cells.size(), 0);
            for (int i = 0; i < bl.cells.size(); i++) {
                if (bl.covered(i)) continue;
                Para &p = bl.cells[i];
                const CellPad pad = pads[i];
                {
                    const QRgb bg = cellFill(bl, i);
                    const bool dark = bg && qGray(bg) < 80;
                    if (p.onDark != dark) { p.onDark = dark; p.touch(); }
                }
                // contextualSpacing trong ô một đoạn: Word so với đoạn cùng cột ở hàng trên/dưới, cùng kiểu thì bỏ khoảng cách
                p.trim = 0;
                if (p.pf.contextual && p.segs.isEmpty()) {
                    auto same = [&](int j) {
                        return j >= 0 && j < bl.cells.size() && !bl.covered(j) && bl.cells[j].pf.pStyle == p.pf.pStyle && bl.cells[j].pf.style == p.pf.style;
                    };
                    p.trim = (same(i - cols) ? 1 : 0) | (same(i + cols) ? 2 : 0);
                }
                // giãn đoạn "tự động" (chép từ web) không tính ở đầu và cuối ô, như Word
                if (p.pf.before == 14 && p.pf.orig.contains(QLatin1String("beforeAutospacing"))) p.trim |= 1;
                if (p.pf.after == 14 && p.segs.isEmpty() && !p.text.contains(PARA_SEP) && p.pf.orig.contains(QLatin1String("afterAutospacing"))) p.trim |= 2;
                if (turned(i)) {  // chữ dọc: ô cao vừa đủ cho một dòng, tối đa 110pt
                    Laid *l = lay(p, 2000 * K);
                    double along = 0;  // đoạn dài nhất trong ô, không chỉ dòng đầu
                    for (int n = 0; n < l->layout.lineCount(); n++) along = qMax(along, l->layout.lineAt(n).naturalTextWidth());
                    cellH[i] = qMin(along + 4 * K + qMax(0.0, p.pf.indent * K), 110 * K) + pad.t + pad.b;
                } else {
                    Laid *l = lay(p, qMax(20.0, cellW(i) - pad.l - pad.r - p.pf.indent * K));
                    cellH[i] = l->height + (p.before() + (p.segs.isEmpty() && !p.text.contains(PARA_SEP) ? p.after() : segmentPara(p, p.len()).after)) * K + pad.t + pad.b;
                }
                // ô đệm (gridBefore/gridAfter) không phải ô thật: không làm hàng cao thêm
                const bool filler = bl.cells[i].text.isEmpty() && bl.tcExtra.value(i).contains(QLatin1String("<tv:pad/>"));
                if (bl.vmerge(i) != 1 && !filler) rowH[i / cols] = qMax(rowH[i / cols], cellH[i]);
            }
            for (int r = 0; r < bl.rows; r++)
                if (rowH[r] <= 0) rowH[r] = doc.formats[bl.cells[r * cols].endFmt].size * K * 1.3;
            QSet<int> exactRows;
            for (int r = 0; r < bl.rows; r++) {  // chiều cao hàng ghi trong tệp
                const QString tr = bl.trPr.value(r);
                const int at = tr.indexOf("<w:trHeight ");
                if (at < 0) continue;
                static const QRegularExpression v("w:val=\"(\\d+)\"");
                const double set = qMin(700.0, v.match(tr.mid(at, 80)).captured(1).toDouble() / 20) * K;
                const bool exact = set > 0 && tr.mid(at, 80).section('>', 0, 0).contains("w:hRule=\"exact\"");
                // "tối thiểu": Word tính cho phần nội dung, lề trên dưới của ô cộng thêm vào; "đúng bằng": nội dung dư bị cắt
                double padT = 0, padB = 0;
                for (int c = 0; c < cols; c++) {
                    if (bl.covered(r * cols + c)) continue;
                    padT = qMax(padT, pads[r * cols + c].t);
                    padB = qMax(padB, pads[r * cols + c].b);
                }
                rowH[r] = exact ? set : qMax(rowH[r], set > 0 ? set + padT + padB : 0.0);
                if (exact) exactRows << r;
            }
            // Word cộng độ dày đường kẻ ngang vào chiều cao hàng: cạnh trên của mỗi hàng, hàng cuối thêm cạnh dưới
            auto edgeH = [&](int i, bool top, int bit) {
                const QString &x = bl.tcExtra.at(i);
                if (const qsizetype from = x.indexOf(QLatin1String("<w:tcBorders>")); from >= 0) {
                    const QString own = x.mid(from, x.indexOf(QLatin1String("</w:tcBorders>")) - from);
                    const qsizetype at = own.indexOf(QLatin1String(top ? "<w:top " : "<w:bottom "));
                    if (at >= 0) {
                        const QString e = own.mid(at, own.indexOf('>', at) - at);
                        const QString kind = e.section("w:val=\"", 1).section('"', 0, 0);
                        if (kind == "nil" || kind == "none") return 0.0;
                        const double w = qBound(0.25, e.section("w:sz=\"", 1).section('"', 0, 0).toDouble() / 8, 6.0);
                        return kind == "double" ? 3 * w : w;
                    }
                }
                const int r = i / qMax(1, cols);
                const bool band = (bl.look.bandEdges & (top ? 1 : 2) && bl.look.bandRow(r)) ||
                                  (top && bl.look.bandEdges & 2 && r > 0 && bl.look.bandRow(r - 1));
                return qMax(bl.look.edgeW(bit), band ? double(bl.look.bandEdgeW) : 0.0);
            };
            for (int r = 0; r < bl.rows; r++) {
                if (exactRows.contains(r)) continue;
                double top = 0, bottomEdge = 0;
                for (int c = 0; c < cols; c++) {
                    const int i = r * cols + c;
                    if (i >= bl.tcExtra.size() || bl.covered(i)) continue;
                    if (bl.vmerge(i) != 2) top = qMax(top, edgeH(i, true, r == 0 ? 1 : 16));
                    if (r == bl.rows - 1) bottomEdge = qMax(bottomEdge, edgeH(i, false, 2));
                }
                rowH[r] += (top + bottomEdge) * K;
            }
            for (int i = 0; i < bl.cells.size(); i++) {
                if (bl.vmerge(i) != 1) continue;
                const int last = mergeEnd(i);
                double total = 0;
                for (int r = i / cols; r <= last; r++) total += rowH[r];
                // ô gộp dọc cao hơn: nới hàng cuối không cố định; mọi hàng đều "cao cố định" thì Word cắt bớt chữ
                int grow = last;
                while (grow >= i / cols && exactRows.contains(grow)) grow--;
                if (cellH[i] > total && grow >= i / cols) rowH[grow] += cellH[i] - total;
            }
            // bảng nổi đặt sát đáy (w:tblpYSpec="bottom", khối tác giả trên trang bìa): chữ sau vẫn chảy từ chỗ neo
            if (!floats && !viewMode && bl.tblPr.contains(QLatin1String("w:tblpYSpec=\"bottom\"")) && !bl.tblPr.contains(QLatin1String("w:vertAnchor=\"text\""))) {
                double total = 0;
                for (double h : std::as_const(rowH)) total += h;
                if (const double at = bottom - reserved.value(page) - total; at > y + 18 * K) {
                    flowY = y;
                    y = floatTop = at;
                    floats = pinnedLow = true;
                }
            }
            auto rowRefs = [&](int r) {
                Refs out;
                for (int c = 0; c < cols; c++) out += refs(bl.cells[r * cols + c], 0, bl.cells[r * cols + c].len());
                return out;
            };
            int headRows = 0;  // hàng tiêu đề lặp lại ở đầu trang sau
            static const QRegularExpression headOn("<w:tblHeader\\b(?![^>]*w:val=\"(?:0|false|off)\")");
            while (headRows < bl.rows - 1 && bl.trPr.value(headRows).contains(headOn)) headRows++;
            const int marked = headRows;
            {  // đánh dấu gần cả bảng là "hàng tiêu đề" thì không trang nào lặp nổi: Word bỏ qua
                double headH = 0;
                for (int r = 0; r < headRows; r++) headH += rowH[r];
                if (headH > (bottom - top) / 2) headRows = 0;
            }
            auto emitRow = [&](int k) {
                double x = leftX() + dx;
                for (int c = 0; c < cols; c++) {
                    const int idx = k * cols + c;
                    const double colW = frac[c] * tw;
                    if (!bl.covered(idx)) {
                        Para &p = bl.cells[idx];
                        const double cw = cellW(idx);
                        double h = 0;
                        for (int m = k; m <= mergeEnd(idx); m++) h += rowH[m];
                        h = qMin(h, qMax(rowH[k], bottom - y));
                        Laid *l = p.cache.get();
                        const CellPad pad = pads[idx];
                        boxes.append({page, b, idx, QRectF(x, y, cw, h)});
                        const double free = qMax(0.0, h - cellH[idx]);  // căn dọc trong ô
                        const double down = aligns[idx] == 1 ? free / 2 : aligns[idx] == 2 ? free : 0;
                        if (const int rot = turned(idx)) {  // dàn theo chiều cao ô rồi xoay
                            const double ind = p.pf.indent * K;  // thụt lề tính dọc theo dòng chữ xoay
                            const double along = qMax(20.0, h - pad.t - pad.b - ind);
                            l = lay(p, along);
                            const double room = qMax(0.0, cw - pad.l - pad.r - l->height);
                            const double off = aligns[idx] == 1 ? room / 2 : aligns[idx] == 2 ? room : 0;
                            for (int i = 0; i < l->tops.size(); i++)
                                lines.append({page, b, idx, i, (rot < 0 ? pad.b : pad.t) + ind, (rot < 0 ? pad.l : pad.r) + off + l->tops[i], l->heights[i], along,
                                              rot, rot < 0 ? x : x + cw, rot < 0 ? y + h : y});
                        } else
                        for (int i = 0; i < l->tops.size(); i++) {
                            const double top = pad.t + down + p.before() * K + l->tops[i];
                            if (i && top + l->heights[i] * 0.5 > h && exactRows.contains(k)) break;  // hàng cao cố định: phần dư không hiện
                            lines.append({page, b, idx, i, x + pad.l + p.pf.indent * K, y + top, l->heights[i], cw - pad.l - pad.r});
                        }
                    }
                    x += colW;
                }
                y += rowH[k];
            };
            // Hàng cao hơn chỗ còn lại được cắt sang trang sau như Word (trừ khi "không cho tách hàng")
            auto splitRow = [&](int r) {
                struct Part { int idx; Laid *l; CellPad pad; double x, cw; int next; double done = 0, cut = 0; };
                QVector<Part> parts;
                double x = leftX() + dx;
                for (int c = 0; c < cols; c++) {
                    const int idx = r * cols + c;
                    if (!bl.covered(idx)) {
                        Para &p = bl.cells[idx];
                        const CellPad pad = pads[idx];
                        parts.append({idx, lay(p, qMax(20.0, cellW(idx) - pad.l - pad.r - p.pf.indent * K)), pad, x, cellW(idx), 0});
                    }
                    x += frac[c] * tw;
                }
                bool first = true;
                for (int guard = 0; guard < 2000; guard++) {
                    double limit = bottom - reserved.value(page);
                    if (col < ncol - 1) limit = qMin(limit, colBottom);
                    const double avail = limit - y;
                    bool done = true, moved = false;
                    double used = 0;
                    QVector<int> upto;
                    for (Part &q : parts) {
                        q.cut = 0;
                        const Para &pf = bl.cells[q.idx];
                        const int n = q.l->tops.size();
                        const double base = q.pad.t + (first ? pf.before() * K : 0), off = q.next < n ? q.l->tops[q.next] + q.done : 0;
                        int k = q.next;
                        while (k < n && base + q.l->tops[k] - off + q.l->heights[k] - q.l->spill.value(k) + q.pad.b <= avail + 0.5) k++;
                        // dòng chứa bảng lồng cao hơn cả trang: cắt theo hàng của bảng lồng, như Word
                        if (k < n && (q.l->heights[k] > bottom - top || !q.l->embeds.isEmpty()))
                            for (const auto &e : std::as_const(q.l->embeds)) {
                                const QTextLine tl = q.l->layout.lineAt(k);
                                if (e.first < tl.textStart() || e.first >= tl.textStart() + tl.textLength() || e.second->breaks.isEmpty()) continue;
                                const double from = k == q.next ? q.done : 0, start = base + q.l->tops[k] - off + from;
                                const double room = avail - start - q.pad.b;
                                if (room < 40 * K) break;
                                double cut = 0;
                                for (double at : std::as_const(e.second->breaks))
                                    if (at > from + 1 && at <= from + room) cut = qMax(cut, at);
                                // bảng lồng vừa một trang thì chỉ cắt đúng ranh giới hàng, không cắt ngang chữ
                                if (cut == 0 && q.l->heights[k] <= bottom - top) break;
                                q.cut = cut > 0 ? cut : from + room;
                                moved = true;
                                used = qMax(used, start + q.cut - from + q.pad.b);
                                break;
                            }
                        if (q.cut == 0 && k == q.next && k < n && y <= colTop + 0.5) k++;  // một dòng cao hơn cả trang
                        if (k > q.next && q.cut == 0) {
                            moved = true;
                            used = qMax(used, base + q.l->tops[k - 1] - off + q.l->heights[k - 1] + q.pad.b + pf.after() * K);
                        }
                        done = done && k >= n;
                        upto << k;
                    }
                    const double segH = done ? qMax(used, first ? rowH[r] : 0.0) : avail;
                    for (int i = 0; i < parts.size(); i++) {
                        Part &q = parts[i];
                        const Para &pf = bl.cells[q.idx];
                        const double base = q.pad.t + (first ? pf.before() * K : 0), off = q.next < q.l->tops.size() ? q.l->tops[q.next] + q.done : 0;
                        boxes.append({page, b, q.idx, QRectF(q.x, y, q.cw, segH)});
                        const int last = upto[i] + (q.cut > 0 ? 1 : 0);
                        for (int k = q.next; k < last; k++) {
                            lines.append({page, b, q.idx, k, q.x + q.pad.l + pf.pf.indent * K, y + base + q.l->tops[k] - off, q.l->heights[k],
                                          q.cw - q.pad.l - q.pad.r});
                            const bool cutHere = q.cut > 0 && k == upto[i];
                            if (cutHere || (k == q.next && q.done > 0)) {
                                lines.last().cut0 = k == q.next ? q.done : 0;
                                lines.last().cut1 = cutHere ? q.cut : q.l->heights[k];
                            }
                        }
                        q.done = q.cut > 0 ? q.cut : (upto[i] > q.next ? 0 : q.done);
                        q.next = upto[i];
                    }
                    y += segH;
                    if (done || (!moved && y <= colTop + 0.5)) break;
                    const int before = page, beforeCol = col;
                    need(1e9);
                    if (page == before && col == beforeCol) break;
                    if ((page != before || col != beforeCol) && r >= headRows)
                        for (int t = 0; t < headRows; t++) emitRow(t);
                    first = false;
                }
            };
            auto splittable = [&](int r) {
                const QString tr = bl.trPr.value(r);
                if (tr.contains("<w:cantSplit") || tr.contains("w:hRule=\"exact\"")) return false;
                double limit = bottom - reserved.value(page);
                if (col < ncol - 1) limit = qMin(limit, colBottom);
                if (y + rowH[r] <= limit + 0.5) return false;
                for (int c = 0; c < cols; c++) {
                    const int idx = r * cols + c;
                    if (turned(idx) || bl.vmerge(idx)) return false;
                }
                if (rowH[r] > bottom - top) {  // không trang nào chứa nổi
                    if (!tr.contains("<w:trHeight")) return true;
                    for (int c = 0; c < cols; c++) {  // cao chỉ vì chiều cao đặt sẵn, chữ ít: Word dời cả hàng sang trang mới
                        const int idx = r * cols + c;
                        if (bl.covered(idx)) continue;
                        Para &p = bl.cells[idx];
                        if (lay(p, qMax(20.0, cellW(idx) - pads[idx].l - pads[idx].r - p.pf.indent * K))->height > (bottom - top) / 2) return true;
                    }
                    return false;
                }
                // còn đủ chỗ cho ít nhất hai dòng của mỗi ô có chữ thì mới cắt
                bool overflows = false;  // chữ vừa chỗ còn lại, chỉ chiều cao đặt sẵn không vừa: Word dời cả hàng
                for (int c = 0; c < cols; c++) {
                    const int idx = r * cols + c;
                    if (bl.covered(idx)) continue;
                    Para &p = bl.cells[idx];
                    Laid *l = lay(p, qMax(20.0, cellW(idx) - pads[idx].l - pads[idx].r - p.pf.indent * K));
                    const int need2 = qMin(2, int(l->tops.size()));
                    if (need2 && y + pads[idx].t + p.before() * K + l->tops[need2 - 1] + l->heights[need2 - 1] + pads[idx].b > limit) {
                        // ô mở đầu bằng bảng lồng: còn chỗ cho vài hàng của bảng trong thì vẫn cắt được
                        bool inner = false;
                        for (const auto &e : std::as_const(l->embeds)) {
                            const QTextLine tl = l->layout.lineAt(0);
                            if (e.first >= tl.textStart() + tl.textLength()) continue;
                            const double room = limit - y - pads[idx].t - p.before() * K - pads[idx].b;
                            for (double at : std::as_const(e.second->breaks)) inner = inner || (at > 1 && at <= room && room >= 40 * K);
                        }
                        if (!inner) return false;
                    }
                    overflows = overflows || y + pads[idx].t + p.before() * K + l->height + pads[idx].b > limit;
                }
                return overflows;
            };
            // bảng thường gặp hình nổi bọc chữ chiếm chỗ: lùi xuống dưới hình như Word
            if (!floats && !viewMode && bl.rows > 0) {
                for (int guard = 0; guard < 20; guard++) {
                    const Excl *hit = nullptr;
                    for (const Excl &e : excl)
                        if (e.page == page && e.r.top() < y + rowH[0] && e.r.bottom() > y && e.r.left() + 18 * K < leftX() + dx + tw &&
                            e.r.right() - 18 * K > leftX() + dx && e.r.bottom() + rowH[0] <= bottom) { hit = &e; break; }
                    if (!hit) break;
                    y = hit->r.bottom();
                }
            }
            // nhiều cột: bảng nổi không cắt sang cột khi còn nằm gọn trong tờ giấy, chấp nhận thò xuống lề dưới
            const double keptBottom = bottom;
            if (floats && ncol > 1) {
                const double total = std::accumulate(rowH.begin(), rowH.end(), 0.0);
                if (y + total > bottom && y + total <= geo(page).h * K - 18 * K) bottom = y + total + reserved.value(page) + 1;
            }
            // mọi hàng đều đánh dấu tiêu đề mà không đủ chỗ còn lại: Word đưa cả bảng sang đầu trang mới
            if (!floats && !viewMode && bl.rows > 1 && y > top + 0.5 && std::accumulate(rowH.begin(), rowH.end(), 0.0) > bottom - y &&
                std::all_of(bl.trPr.begin(), bl.trPr.end(), [&](const QString &t) { return t.contains(headOn); }) && bl.trPr.size() >= bl.rows)
                place(bottom - top, {}, true);
            for (int r = 0; r < bl.rows;) {
                int end = r;  // các hàng dính nhau vì gộp dọc đi cùng một trang
                for (int k = r; k <= end; k++)
                    for (int c = 0; c < cols; c++) end = qMax(end, mergeEnd(k * cols + c));
                // hàng "giữ cùng đoạn sau" đi cùng hàng kế (cả bảng khi mọi hàng đều đặt), nếu cả nhóm vừa một trang
                int kept = end;
                double keptH = 0;
                for (int k = r; k <= kept; k++) keptH += rowH[k];
                while (kept < bl.rows - 1 && bl.cells[kept * cols].pf.keepNext && keptH <= bottom - top) {
                    keptH += rowH[++kept];
                    for (int c = 0; c < cols; c++)
                        while (kept < mergeEnd(kept * cols + c)) keptH += rowH[++kept];
                }
                double follow = 0;  // hàng cuối cũng "giữ cùng": đoạn ngay sau bảng phải ở cùng trang
                if (kept == bl.rows - 1 && bl.cells[kept * cols].pf.keepNext && b + 1 < doc.blocks.size() && doc.blocks[b + 1].kind == Block::Text)
                    follow = doc.formats[doc.blocks[b + 1].para.endFmt].size * K * 1.3;
                const bool together = kept > end && keptH + follow <= bottom - top;
                if (together) end = kept;
                double groupH = together ? follow : 0;
                Refs groupRefs;
                for (int k = r; k <= end; k++) { groupH += rowH[k]; groupRefs += rowRefs(k); }
                // hàng mang dấu tiêu đề chỉ bị cắt khi cao hơn cả trang
                if (end == r && r >= headRows && (r >= marked || rowH[r] > bottom - top) && splittable(r)) {
                    place(0, groupRefs, false);
                    splitRow(r);
                    r++;
                    continue;
                }
                // nhóm "giữ cùng" mà hàng cuối chứa bảng lồng: phần đầu nhóm vẫn ở trang này, hàng cuối được cắt như Word
                if (together && end > r && end >= headRows && y + groupH > bottom - reserved.value(page)) {
                    bool nested = false;
                    for (int c = 0; c < cols; c++) {
                        const int idx = end * cols + c;
                        if (bl.covered(idx)) continue;
                        Para &p = bl.cells[idx];
                        nested = nested || !lay(p, qMax(20.0, cellW(idx) - pads[idx].l - pads[idx].r - p.pf.indent * K))->embeds.isEmpty();
                    }
                    const double lead = groupH - rowH[end] - follow;
                    const double keep = y;
                    y += lead;
                    const bool cut = nested && splittable(end);
                    y = keep;
                    if (cut) {
                        for (int k = r; k < end; k++) emitRow(k);
                        splitRow(end);
                        r = end + 1;
                        continue;
                    }
                }
                const bool whole = groupH <= bottom - top;
                for (int k = r; k <= end; k++) {
                    const int before = page, beforeCol = col;
                    const double h = whole ? groupH : rowH[k];
                    if (!whole || k == r) place(h, whole ? groupRefs : rowRefs(k), true);
                    if ((page != before || col != beforeCol) && r >= headRows)  // sang cột mới cũng lặp hàng tiêu đề
                        for (int t = 0; t < headRows; t++) emitRow(t);
                    emitRow(k);
                }
                r = end + 1;
            }
            bottom = keptBottom;
            if (floats && page == floatOn && col == floatIn) {  // vừa trong một trang: chữ sau quay lại đầu bảng mà chảy vòng
                excl.append({page, QRectF(leftX() + dx - gapL, floatTop, tw + gapL + gapR, y - floatTop), false});
                if (!pinnedLow) {  // bảng ghim dưới thấp không đẩy bảng nổi đứng sau
                    floatPage = page;
                    floatCol = col;
                    floatBottom = qMax(y, under);
                }
                secMax = qMax(secMax, y);
                y = flowY;
            }
        } else {
            Para &p = bl.para;
            grid = gridChar = 0;
            if (!viewMode && sec < sects.size() && !p.pf.pExtra.contains(QLatin1String("<w:snapToGrid w:val=\"0\""))) {
                grid = sects[sec].gridPitch * K;
                // lưới ký tự (charSpace) chưa áp dụng: chưa có PDF từ Word để đối chiếu, áp theo suy đoán làm lệch chỗ ngắt dòng
                gridChar = 0;
            }
            if (p.cache && p.cache->grid != grid) p.touch();
            double ind = p.pf.indent * K;
            double push = 0, back = -1e9;  // âm: số thụt sâu hơn chỗ chữ bắt đầu
            QString label;
            // đoạn mở đầu bằng ngắt trang nhưng có dấu trang đứng trước: nửa vô hình phía trước không được đánh số, không chiếm dòng
            const bool hollow = !showMarks && p.len() > 0 && p.pf.sect.isEmpty() && b + 1 < doc.blocks.size() && doc.blocks[b + 1].kind == Block::Break &&
                                !doc.blocks[b + 1].column && (doc.blocks[b + 1].join & 1) && p.text.count(TOKEN) == p.len();
            if (!hollow) number(p.pf, p.endFmt, ind, push, label, back);
            if (p.pf.list && !hollow) {
                labels[QString::number(b)] = label;
                if (back > -1e8) labelBack[b] = back;
            }
            if (std::abs(p.push - push) > 0.01) { p.push = push; p.touch(); }
            double lift = 0;
            if (p.pf.list && !label.isEmpty()) {
                const CharFmt &body = doc.formats[p.fmt.isEmpty() ? p.endFmt : p.fmt.first()];
                const CharFmt mark = labelFormat(doc, p.pf, p.endFmt);
                double text = body.size;  // cỡ lớn nhất trong đoạn: chữ to sẵn thì nhãn không đẩy dòng cao thêm
                for (int f : p.fmt) text = qMax(text, double(doc.formats[f].size));
                if (mark.size > text) {
                    const bool wing = mark.font.contains(QLatin1String("Wingdings")), symbol = mark.font == QLatin1String("Symbol");
                    lift = qMax(0.0, mark.size * (wing ? 1.11 : symbol ? 1.22 : 1.15) - text * 1.15) * 0.75 * K;  // đo trên PDF của Word
                }
            }
            if (std::abs(p.lift - lift) > 0.01) { p.lift = lift; p.touch(); }
            const double pw = qMax(40.0, width - ind - p.pf.indentRight * K);
            // Đoạn đặt trong khung (w:framePr có bề rộng): nằm riêng tại chỗ ghi, chữ theo sau chảy vòng quanh
            if (const qsizetype at = p.pf.pExtra.indexOf(QLatin1String("<w:framePr ")); at >= 0 && !viewMode) {
                const QString tag = p.pf.pExtra.mid(at, p.pf.pExtra.indexOf('>', at) - at);
                auto attr = [&](const char *name) {
                    const qsizetype v = tag.indexOf(QLatin1String(name));
                    if (v < 0) return QString();
                    const qsizetype from = v + qstrlen(name);
                    return tag.mid(from, tag.indexOf('"', from) - from);
                };
                const double fw = attr("w:w=\"").toDouble() / 20 * K;
                const QString wrap = attr("w:wrap=\""), vert = attr("w:vAnchor=\"");
                // khung đặt sát đáy trang (w:yAlign="bottom"): nằm ở chân vùng chữ, chữ theo sau không bị đẩy
                if (fw <= 0 && attr("w:yAlign=\"") == "bottom" && p.len() > 0) {
                    const Laid *fl = lay(p, width);
                    const double fy = bottom - reserved.value(page) - fl->height;
                    if (fy > y) {
                        for (int i = 0; i < fl->tops.size(); i++)
                            lines.append({page, b, -1, i, leftX() + ind, fy + fl->tops[i], fl->heights[i], width - ind});
                        continue;
                    }
                }
                // khung không ghi bề rộng, không bọc chữ, canh phải hoặc giữa (số trang): nằm đè trên dòng kế, không chiếm chỗ
                if (const QString side = attr("w:xAlign=\""); fw <= 0 && wrap == "none" && vert == "text" &&
                    (side == "right" || side == "center" || side == "outside") && p.len() > 0) {
                    const Laid *fl = lay(p, width);
                    if (fl->tops.size() == 1 && y + fl->height <= bottom + 1) {
                        const double nat = fl->layout.lineAt(0).naturalTextWidth() + 2;
                        // chữ trong đoạn có thể đã tự canh giữa/phải: trừ phần đó đi để khung nằm đúng mép ghi
                        const double x = (side == "center" ? (width - nat) / 2 : width - nat) - fl->layout.lineAt(0).naturalTextRect().x();
                        const double fy = y + qBound(0.0, attr("w:y=\"").toDouble() / 20, 500.0) * K;
                        lines.append({page, b, -1, 0, leftX() + x, fy + fl->tops[0], fl->heights[0], nat});
                        continue;
                    }
                }
                // khung neo theo trang có ghi toạ độ (logo, ô địa chỉ): đặt đúng chỗ đó, chữ tránh ra
                if (vert == "page" && !attr("w:y=\"").isEmpty() && attr("w:yAlign=\"").isEmpty() && attr("w:xAlign=\"").isEmpty() &&
                    !tag.contains(QLatin1String("w:dropCap=")) && wrap != "none" && p.len() > 0) {
                    double bw = fw;
                    if (bw <= 0) {  // không ghi bề rộng: rộng bằng dòng dài nhất
                        const Laid *nat = lay(p, width);
                        for (int i = 0; i < nat->layout.lineCount(); i++) bw = qMax(bw, double(nat->layout.lineAt(i).naturalTextWidth()) + ind + 2);
                    }
                    const double from = attr("w:hAnchor=\"") == "page" ? -leftX() : 0;
                    const double x = qBound(-leftX(), from + attr("w:x=\"").toDouble() / 20 * K, qMax(-leftX(), geo(page).w * K - leftX() - bw));
                    const bool same = frameTag == tag && framePage == page && frameAfter == b - 1;
                    const double start = same ? frameY : attr("w:y=\"").toDouble() / 20 * K;
                    Laid *fl = lay(p, qMax(20.0, bw - ind - p.pf.indentRight * K));
                    if (bw > 0 && bw < width - 36 * K && start >= 0 && start + fl->height <= geo(page).h * K) {
                        const double fy = start + p.pf.before * K;
                        if (p.pf.shading || p.pf.border) boxes.append({page, b, -2, QRectF(leftX() + x + ind, fy, bw - ind, fl->height)});
                        for (int i = 0; i < fl->tops.size(); i++)
                            lines.append({page, b, -1, i, leftX() + x + ind, fy + fl->tops[i], fl->heights[i], bw - ind});
                        const double gx = attr("w:hSpace=\"").toDouble() / 20 * K, gy = attr("w:vSpace=\"").toDouble() / 20 * K;
                        frameTag = tag; framePage = page; frameAfter = b; frameY = fy + fl->height + p.pf.after * K;
                        excl.append({page, QRectF(leftX() + x - gx, start - gy, bw + 2 * gx, frameY - start + 2 * gy), wrap == "notBeside"});
                        continue;
                    }
                }
                if (!tag.contains(QLatin1String("w:dropCap=")) && fw > 36 * K && fw < width - 72 * K && wrap != "none" &&
                    vert != "page" && vert != "margin" && attr("w:yAlign=\"").isEmpty()) {
                    const QString horz = attr("w:hAnchor=\""), xs = attr("w:xAlign=\"");
                    const double from = horz == "page" ? -leftX() : 0, span = horz == "page" ? geo(page).w * K : width;
                    double x = from + attr("w:x=\"").toDouble() / 20 * K;
                    if (xs == "right" || xs == "outside") x = from + span - fw;
                    else if (xs == "center") x = from + (span - fw) / 2;
                    else if (xs == "left" || xs == "inside") x = from;
                    x = qBound(-leftX(), x, qMax(-leftX(), geo(page).w * K - leftX() - fw));
                    const bool same = frameTag == tag && framePage == page && frameAfter == b - 1;
                    double fy = same ? frameY : y + qBound(0.0, attr("w:y=\"").toDouble() / 20, 500.0) * K;
                    Laid *fl = lay(p, qMax(20.0, fw - ind - p.pf.indentRight * K));
                    if (fy + fl->height <= bottom + 1) {
                        const double start = fy;
                        fy += p.pf.before * K;
                        if (p.pf.shading || p.pf.border) boxes.append({page, b, -2, QRectF(leftX() + x + ind, fy, fw - ind, fl->height)});
                        for (int i = 0; i < fl->tops.size(); i++)
                            lines.append({page, b, -1, i, leftX() + x + ind, fy + fl->tops[i], fl->heights[i], fw - ind});
                        fy += fl->height + p.pf.after * K;
                        const double gx = attr("w:hSpace=\"").toDouble() / 20 * K, gy = attr("w:vSpace=\"").toDouble() / 20 * K;
                        excl.append({page, QRectF(leftX() + x - gx, start - gy, fw + 2 * gx, fy - start + 2 * gy), wrap == "notBeside"});
                        frameTag = tag; framePage = page; frameAfter = b; frameY = fy;
                        secMax = qMax(secMax, fy);
                        continue;
                    }
                }
            }
            // contextualSpacing: hai đoạn cùng kiểu đứng liền nhau thì bỏ khoảng cách giữa chúng
            auto sameStyle = [&](int other) {
                if (other < 0 || other >= doc.blocks.size() || doc.blocks[other].kind != Block::Text) return false;
                const ParaFmt &o = doc.blocks[other].para.pf;
                return o.style == p.pf.style && o.pStyle == p.pf.pStyle;
            };
            // giãn đoạn "tự động" (chép từ web): giữa hai mục của cùng một danh sách thì Word không chừa khoảng nào
            auto sameList = [&](int other) {
                if (!p.pf.list || other < 0 || other >= doc.blocks.size() || doc.blocks[other].kind != Block::Text) return false;
                const ParaFmt &o = doc.blocks[other].para.pf;
                // mục kề bên cũng "tự động", hoặc tự ghi không chừa khoảng (w:after="0")
                return o.list && o.numId == p.pf.numId && (o.autoGap || o.orig.contains(QLatin1String("Autospacing")) || (other < b && o.orig.contains(QLatin1String("w:after=\"0\""))));
            };
            // đoạn đầu văn bản: giãn "tự động" bị bỏ kể cả khi khai trong kiểu (tệp xuất từ HTML)
            const bool glueUp = p.pf.before == 14 && (p.pf.autoGap & 1) && (b == 0 || sameList(b - 1));
            const bool glueDown = p.pf.after == 14 && (p.pf.autoGap & 2) && sameList(b + 1);
            // đoạn ẩn hoàn toàn (kể cả dấu đoạn) thì không để lại khoảng trống nào
            bool gone = !showMarks && doc.formats[p.endFmt].vanish;
            for (int i = 0; i < p.len() && gone; i++) gone = doc.formats[p.fmt[i]].vanish;
            // đoạn chỉ có ngắt trang kèm dấu trang (không chữ): phần còn lại sau chỗ ngắt không chiếm dòng nào
            const bool rest = !showMarks && b > 0 && p.len() > 0 && doc.blocks[b - 1].kind == Block::Break && (doc.blocks[b - 1].join & 3) == 2 &&
                              p.pf.sect.isEmpty() && p.text.count(TOKEN) == p.len();
            if (rest || hollow) gone = true;
            // đoạn trống chỉ mang ngắt phần liên tục đứng sau bảng hay đoạn văn: Word không chừa dòng cho nó
            const bool sectGap = !showMarks && b > 0 && (doc.blocks[b - 1].kind == Block::Table ||
                                     (doc.blocks[b - 1].kind == Block::Text && doc.blocks[b - 1].para.pf.sect.isEmpty() && !p.pf.list && !p.pf.border)) &&
                                 !p.pf.sect.isEmpty() && sec + 1 < sects.size() && sects[sec + 1].type == "continuous" && !opensPage(sec + 1) && std::all_of(p.text.cbegin(), p.text.cend(), [](QChar c) { return c == TOKEN; }) &&
                                 std::none_of(p.fmt.cbegin(), p.fmt.cend(), [&](int f) { return !doc.formats[f].raw.isEmpty(); });
            if (sectGap) gone = true;
            const double restY = y;
            // Word bỏ khoảng trước ở đầu trang khi chữ tự tràn sang và (từ Word 2013) sau ngắt trang tay; đầu văn bản hay đầu phân đoạn thì giữ
            int before = b - 1;  // hình nổi neo vào đoạn này đứng thành khối riêng phía trước: không tính
            while (before >= 0 && doc.blocks[before].floating()) before--;
            const bool broken = before < 0 || (doc.blocks[before].kind == Block::Break && (before == 0 || doc.keepBreakSpace)) ||
                                (doc.blocks[before].kind == Block::Text && !doc.blocks[before].para.pf.sect.isEmpty());
            topPad = 0;
            if (!gone && (y > colTop + 0.5 || broken) && !(p.pf.contextual && b > 0 && sameStyle(b - 1))) {
                const bool atTop = y <= colTop + 0.5;
                y += qMax(0.0, (glueUp ? 0.0 : p.pf.before) * K - (doc.sumSpacing ? 0.0 : lastAfter));
                if (atTop) topPad = y - colTop;
            }
            bool wrapping = false;
            for (const Excl &e : excl) if (e.page >= page) wrapping = true;
            if (uneven) wrapping = true;
            struct Slot { int page, col; double y, w; };
            QVector<Slot> slots_;
            std::function<void(int, double, double &, double &, bool &)> fit;
            struct { bool on = false; double x = 0, w = 0, h = 0; } other;  // nửa phải đang chờ của hàng hiện tại
            if (wrapping) fit = [&](int, double h, double &x, double &w, bool &beside) {
                if (other.on) {
                    x = other.x;
                    w = other.w;
                    other.on = false;
                    slots_.append({page, col, y, uneven ? qMax(40.0, width - ind - p.pf.indentRight * K) : pw});
                    y += qMax(h, other.h);
                    return;
                }
                const double x0 = x;
                for (int guard = 0; guard < 50; guard++) {
                    need(h);
                    const double room = uneven ? qMax(40.0, width - ind - p.pf.indentRight * K) : pw;
                    const double L = leftX() + ind + x0, R = leftX() + ind + room;
                    const Excl *hit = nullptr;
                    for (const Excl &e : excl)
                        if (e.page == page && e.r.top() < y + h && e.r.bottom() > y && e.r.left() < R && e.r.right() > L) { hit = &e; break; }
                    x = x0;
                    w = qMax(20.0, room - x0);
                    if (!hit) break;
                    const double before = hit->r.left() - L, after = R - hit->r.right();
                    // Word đo điểm dừng tab từ lề đoạn, không từ mép hình: đoạn mở đầu bằng hai tab (chữ dồn sang phải,
                    // đầu trang có logo bên trái) giữ nguyên bề rộng, nếu thu hẹp thì tab đẩy chữ rớt dòng.
                    if (before <= 1 && hit->r.right() - L < 0.45 * (R - L) && p.text.count(u'\t') >= 2) {
                        int tabs = 0, at = 0;
                        while (at < p.text.size() && p.text[at].isSpace()) tabs += p.text[at++] == u'\t';
                        if (tabs >= 2) break;
                    }
                    // wrapText="bothSides": hai bên đều đủ rộng thì một hàng có hai đoạn chữ
                    if (!hit->both && hit->split && qMin(before, after) >= 50 * K && !p.text.trimmed().isEmpty() &&
                        std::none_of(excl.cbegin(), excl.cend(), [&](const Excl &e) {
                            return &e != hit && e.page == page && e.r.top() < y + h && e.r.bottom() > y && e.r.left() < R && e.r.right() > L;
                        })) {
                        w = before;
                        other.on = beside = true;
                        other.x = x0 + hit->r.right() - L;
                        other.w = after;
                        other.h = h;
                        slots_.append({page, col, y, uneven ? qMax(40.0, width - ind - p.pf.indentRight * K) : pw});
                        return;
                    }
                    // đoạn rỗng chỉ cần một khe nhỏ là đứng được cạnh khung, như Word
                    if (!hit->both && qMax(before, after) >= (p.text.trimmed().isEmpty() ? 18 * K : 72 * K)) {  // chảy bên rộng hơn
                        if (after > before) x = x0 + hit->r.right() - L;
                        w = qMax(before, after);
                        break;
                    }
                    y = hit->r.bottom();
                }
                slots_.append({page, col, y, uneven ? qMax(40.0, width - ind - p.pf.indentRight * K) : pw});
                y += h;
            };
            // viền trên, dưới của đoạn (hay của cả nhóm đoạn cùng khung) chiếm chỗ: khoảng cách tới chữ cộng bề dày nét
            const double roomTop = gone || sameParaBox(doc, b - 1, b) ? 0 : borderRoom(p.pf, 1);
            const double roomBottom = gone || sameParaBox(doc, b, b + 1) ? 0 : borderRoom(p.pf, 2);
            if (wrapping) y += roomTop;  // chảy vòng: chỗ cho viền phải chừa trước khi xếp từng dòng
            Laid *l = lay(p, pw, fit);
            if (other.on) { y += other.h; other.on = false; }  // đoạn kết thúc ngay ở nửa trái
            double segTop = -1;
            int segPage = page, segCol = col;
            auto closeSeg = [&](double end) {
                // đoạn trống chỉ mang ngắt phần: Word không vẽ khung, nền của nó
                if (segTop >= 0 && (p.pf.shading || p.pf.border) && !(!showMarks && !p.pf.sect.isEmpty() && p.len() == 0))
                {
                    double out = qMin(0.0, p.pf.firstLine * K);  // dòng đầu treo ra trái: khung ôm cả nó (kể cả số của danh sách)
                    if (p.pf.list && p.pf.list == p.pf.numList && p.pf.firstLine == 0) {
                        const auto def = doc.lists.constFind(p.pf.numId);
                        if (def != doc.lists.constEnd()) out = -qMax(0.0, double(def->levels.value(p.pf.level).hanging)) * K;
                    }
                    boxes.append({segPage, b, -2, QRectF(marginLeft(segPage) * K + colX[qMin(segCol, ncol - 1)] + ind + out, segTop, (uneven ? colW[qMin(segCol, ncol - 1)] - ind : pw) - out, end - segTop)});
                }
            };
            double prevEnd = y;
            const int rows = l->tops.size();
            auto sum = [](const Laid *x, int from, int n) {
                double h = 0;
                for (int i = from; i < from + n && i < x->heights.size(); i++) h += x->heights[i];
                return h - x->spill.value(qMin(from + n, int(x->heights.size())) - 1);
            };
            // (dấu trang, mốc ghi chú... chỉ là ký tự giữ chỗ vô hình nên đoạn vẫn coi là rỗng)
                    const bool nothing = std::all_of(p.text.cbegin(), p.text.cend(), [](QChar c) { return c == TOKEN; }) &&
                                         std::none_of(p.fmt.cbegin(), p.fmt.cend(), [&](int f) {
                                             const QString &raw = doc.formats[f].raw;
                                             return raw.contains("<w:drawing") || raw.contains("<w:pict") || raw.contains("oMath") || raw.contains("<w:object");
                                         });
            // đi liền đoạn sau (keepNext, tiêu đề): cần chỗ cho đoạn này và phần đầu của đoạn kế tiếp
            // kiểu tiêu đề đọc từ tệp đã mang sẵn keepNext (kể cả khi tệp tắt đi); chỉ tiêu đề của riêng ứng dụng mới ép
            auto heading = [this](const ParaFmt &f) {
                return f.keepNext || (f.style >= H1 && f.style <= H4 && !doc.styleDefs.contains(f.pStyle));
            };
            if (!wrapping && !(nothing && !p.pf.sect.isEmpty()) && ((heading(p.pf) && b > chainFree) || p.pf.keepLines)) {  // đoạn rỗng mang ngắt phân đoạn không kéo gì theo
                double h = l->height + roomTop + roomBottom;
                double tail = l->spill.value(l->spill.size() - 1);
                const ParaFmt *last = &p.pf;
                const double room = bottom - top;
                for (int k = b + 1; b > chainFree && k < doc.blocks.size() && h - tail <= room && heading(*last) && last->sect.isEmpty(); k++) {
                    Block &nb = doc.blocks[k];
                    if (nb.kind == Block::Break) break;  // trước ngắt trang thì không có gì để đi liền
                    if (nb.kind == Block::Table) {
                        // bảng: đi liền với hàng đầu; các hàng cùng đặt "giữ cùng đoạn sau" thì đi liền cả nhóm (khối chữ ký)
                        const int nc = nb.colFrac.size();
                        double group = 0;
                        for (int r = 0; r < nb.rows && nc && group <= room; r++) {
                            double row = 0;
                            for (int c = 0; c < nc; c++) {
                                const int i = r * nc + c;
                                if (i >= nb.cells.size() || nb.covered(i) || nb.vmerge(i) != 1) continue;
                                Para &cp = nb.cells[i];
                                row = qMax(row, lay(cp, qMax(20.0, nb.colFrac[c] * pw - 10 * K))->height + (cp.before() + cp.after()) * K);
                            }
                            group += row + 3 * K;
                            if (r * nc >= nb.cells.size() || !nb.cells[r * nc].pf.keepNext) break;
                        }
                        h += qMax(group, 20 * K);
                        break;
                    }
                    if (nb.kind == Block::Image && !nb.floating()) { h += qMin(nb.pic.h * K, room); break; }
                    if (nb.kind != Block::Text) { h += 34 * K; break; }
                    Laid *next = lay(nb.para, pw);
                    const int count = next->tops.size();
                    const bool whole = heading(nb.para.pf) || nb.para.pf.keepLines || (nb.para.pf.widow && count <= 3);
                    h += ((last->contextual && last->pStyle == nb.para.pf.pStyle ? 0 : last->after) + nb.para.pf.before) * K
                         + (whole ? next->height : sum(next, 0, nb.para.pf.widow ? 2 : 1));
                    tail = whole ? next->spill.value(next->spill.size() - 1) : 0.0;
                    last = &nb.para.pf;
                    if (!whole) break;
                }
                h -= tail;
                if (h <= room) need(h);
                else {
                    // chuỗi "đi liền đoạn sau" dài hơn một trang: Word đưa đầu chuỗi sang trang mới rồi ngắt bình thường
                    if (b > chainFree && heading(p.pf) && y - colTop > room / 2) need(room);  // đầu chuỗi ở nửa trên trang thì thôi, kẻo đẻ trang trắng
                    for (chainFree = b; chainFree + 1 < doc.blocks.size() && doc.blocks[chainFree + 1].kind == Block::Text &&
                                        heading(doc.blocks[chainFree + 1].para.pf); chainFree++) {}
                    if (p.pf.keepLines && l->height < room) need(l->height - l->spill.value(l->spill.size() - 1));
                }
                l = lay(p, pw);
            }
            for (int i = 0; i < l->tops.size(); i++) {
                // không để một dòng trơ ở cuối trang hay đầu trang (widow/orphan)
                if (!wrapping && !rest && !sectGap && p.pf.widow && rows > 1) {
                    if (i == 0) need(sum(l, 0, rows <= 3 ? rows : 2) + roomTop);
                    else if (i == rows - 2 && rows >= 4) need(sum(l, i, 2));
                }
                if (i == 0 && roomTop > 0 && !wrapping) {  // chỗ cho viền ở đầu trang tính như khoảng trước: không vì nó mà ngắt thêm trang
                    need(sum(l, 0, 1) + roomTop);
                    const bool atTop = y <= colTop + topPad + 0.5;
                    y += roomTop;
                    if (atTop) topPad = y - colTop;
                }
                Slot at;
                const QTextLine tl = l->layout.lineAt(i);
                const Refs notes = refs(p, tl.textStart(), tl.textStart() + tl.textLength());
                if (wrapping) { at = slots_.value(i, {page, col, y, pw}); place(qMax(0.0, at.y + l->heights[i] - y), notes, false); }
                else {
                    // đoạn rỗng chỉ mang ngắt phân đoạn sang trang: Word cho nó lấn lề dưới, không đẻ thêm trang trắng
                    // đoạn không chiếm chỗ (y được trả lại ngay sau) thì cũng không được gây sang trang
                    const bool hanging = rest || sectGap || (nothing && !p.pf.sect.isEmpty() && sec + 1 < sects.size() && opensPage(sec + 1));
                    place(hanging ? 0 : l->heights[i] - l->spill.value(i), notes, !hanging);
                    at = {page, col, y, pw};
                    y += l->heights[i];
                }
                if ((at.page != segPage || at.col != segCol) && segTop >= 0) { closeSeg(prevEnd); segTop = -1; }
                if (segTop < 0) { segTop = at.y; segPage = at.page; segCol = at.col; }
                lines.append({at.page, b, -1, i, marginLeft(at.page) * K + colX[qMin(at.col, ncol - 1)] + ind, at.y, l->heights[i], at.w});
                prevEnd = at.y + l->heights[i];
            }
            closeSeg(y);
            y += roomBottom;
            {  // tiêu đề trên trang, cho trường STYLEREF
                QString style = p.pf.style >= H1 && p.pf.style <= H3 ? "heading" + QString::number(p.pf.style - H1 + 1)
                                : p.pf.style == H4 ? QString("heading4") : p.pf.style == Title ? QString("title") : p.pf.pStyle.toLower();
                if (!doc.styleRefs.isEmpty() && !style.isEmpty() && !p.text.isEmpty() && !slots_.isEmpty() + !lines.isEmpty()) {
                    QString text;
                    for (int i = 0; i < p.len(); i++)
                        if (doc.formats[p.fmt[i]].raw.isEmpty() && !doc.formats[p.fmt[i]].rev.startsWith('d')) text += p.text[i];
                    headings.append({lines.isEmpty() ? page : lines.last().page, style, text, p.pf.pStyle.toLower(), p.pf.list ? label : QString()});
                }
            }
            if (rest || sectGap) y = restY;
            if (!gone) {
                lastAfter = glueDown || (p.pf.contextual && sameStyle(b + 1)) ? 0 : p.pf.after * K;
                y += lastAfter;
            }
            grid = gridChar = 0;
            if (!p.pf.sect.isEmpty()) {  // hết phân đoạn
                y = qMax(y, secMax);
                closeColumns(y);
                if (doc.endAtSect && !viewMode) { emitEnds(endsFrom, b + 1); endsFrom = b + 1; }
                sec++;
                if (!viewMode && sec < sects.size() && opensPage(sec) && b + 1 < doc.blocks.size()) {
                    sg = sectGeo(sec);
                    // đoạn ngắt phần để trống ngay sau dấu ngắt trang: Word không đẻ thêm trang, phần mới dùng luôn trang đó
                    if (p.text.isEmpty() && !p.pf.list && !p.pf.border && b > 0 && doc.blocks[b - 1].kind == Block::Break && !doc.blocks[b - 1].pbb && doc.blocks[b - 1].join == 0 && page > 0 &&
                        geos.size() == page + 1 && sects[sec].type != QLatin1String("evenPage") && sects[sec].type != QLatin1String("oddPage")) {
                        geos.removeLast();
                        page--;
                    }
                    turnPage(true);
                    const QString &kind = sects[sec].type;  // trang chẵn/lẻ: chèn thêm một trang trắng nếu cần
                    // tài liệu có đầu trang chẵn lẻ riêng (hoặc lề đối xứng): số trang lẻ phải nằm ở mặt lẻ của giấy
                    const bool side = (doc.evenOdd || doc.mirrorMargins) && sects[sec].start >= 0 && sects[sec].start % 2 != (page + 1) % 2;
                    const int shift = sects[0].type == "evenPage" && sects[0].start < 0;  // tài liệu đánh số từ trang 2
                    if (kind == "evenPage" ? (page + 1 + shift) % 2 != 0 : kind == "oddPage" ? (page + 1 + shift) % 2 == 0 : side) {
                        blankPages.insert(page);  // trang chèn cho đúng chẵn/lẻ: Word để trắng hẳn
                        turnPage(true);
                    }
                    y = top;
                }
                startSection(b + 1);
            }
        }
    }
    // Placed.y là đỉnh dòng; đổi sang gốc đoạn khi vẽ: y - tops[line]
    closeColumns(qMax(y, secMax));
    {   // phần còn lại của cước chú dài cần thêm trang
        int last = page;
        for (const NoteBox &n : std::as_const(noteBoxes)) last = qMax(last, n.page);
        if (page < last) {
            while (page < last) turnPage(false);
            y = secMax = bottom - reserved.value(page);
        }
    }
    emitEnds(endsFrom, doc.blocks.size());
    pages = page + 1;
    if (viewMode) {
        double end = qMax(y, secMax) + reserved.value(0) + noteGap;
        for (const Deco &d : std::as_const(boxes)) end = qMax(end, d.r.bottom());
        geos[0].h = qMax(end / K + geos[0].bottom, viewport()->height() / (K * scale()));
        pages = 1;
    }
    pageTops.clear();
    widest = 0;
    {
        double total = 0;
        for (const PageGeo &pg : std::as_const(geos)) { pageTops << total; total += pg.h; widest = qMax(widest, pg.w); }
        pageTops << total;
    }
    {
        QHash<int, double> at;
        for (NoteBox &n : noteBoxes) {
            if (n.id >= Doc::END_NOTE) continue;  // đã có vị trí
            const int key = n.page * 64 + n.col + 1;
            if (!at.contains(key)) at[key] = bottoms.value(n.page, (geo(n.page).h - geo(n.page).bottom) * K) - (n.col >= 0 ? inCol.value(n.page * 64 + n.col) : reserved.value(n.page)) + noteGap;
            n.y = at[key];
            at[key] += n.h;
        }
        pageLabels.clear();
        pageNumbers.clear();
        int number = 0, before = -1;
        for (int i = 0; i < pages; i++) {
            const int si = geo(i).sec;
            const SectInfo &info = sects[qBound(0, si, int(sects.size()) - 1)];
            // trang trắng chèn cho đúng chẵn/lẻ không ăn mất số bắt đầu lại của phân đoạn mới
            if (blankPages.contains(i) && si != before && info.start >= 0) { pageLabels << QString(); pageNumbers << number; continue; }
            // phân đoạn liên tục bắt đầu giữa trang thì lệnh đánh lại số của nó không áp dụng cho trang sau
            const bool restart = si != before && info.start >= 0 && (info.type != "continuous" || sectStart.value(si, i) == i);
            number = restart ? info.start : number + 1;
            // tài liệu mở đầu bằng phân đoạn "trang chẵn": Word đánh số trang đầu là 2
            if (i == 0 && !restart && info.type == "evenPage") number = 2;
            before = si;
            const QString label = info.fmt.isEmpty() || info.fmt == "none" ? QString::number(number) : numberText(number, info.fmt);
            pageLabels << label;
            pageNumbers << number;
        }
    }
    updateBars();
}

PageGeo Editor::sectGeo(int sec) const {
    const PageSetup &ps = doc.page;
    PageGeo g{ps.w, ps.h, ps.left, ps.right, ps.top, ps.bottom, doc.headerDist, doc.footerDist};
    g.sec = sec;
    g.fixedTop = ps.fixedTop;
    g.fixedBottom = ps.fixedBottom;
    if (viewMode) {  // trang web, bản nháp: một trang dài liền mạch
        if (viewMode == 1) {
            g.w = qMax(240.0, (viewport()->width() - 2 * GAP) / (K * scale()));
            g.left = g.right = 24;
        }
        g.h = 1e6;
        g.top = g.bottom = 24;
        g.headerDist = g.footerDist = 0;
        return g;
    }
    if (sec < 0 || sec >= sections.size() - 1) return g;  // phân đoạn cuối theo thiết lập trang
    const SectInfo &s = sections[sec];
    if (s.w >= 100 && s.h >= 100) { g.w = s.w; g.h = s.h; }
    if (s.left >= 0 && s.right >= 0) { g.left = s.left; g.right = s.right; }
    if (s.top >= 0 && s.bottom >= 0) { g.top = s.top; g.bottom = s.bottom; g.fixedTop = s.fixedTop; g.fixedBottom = s.fixedBottom; }
    if (g.textW() < 36 || g.h - g.top - g.bottom < 24) { g.left = g.right = g.top = g.bottom = qMin(72.0, g.w / 6); }
    if (s.headerDist >= 0) g.headerDist = qMin(s.headerDist, 200.0);
    if (s.footerDist >= 0) g.footerDist = qMin(s.footerDist, 200.0);
    return g;
}

// ---------- hiển thị ----------
QPointF Editor::pageOrigin(int page) const {
    const PageGeo pg = geo(page);
    const double all = widest * K * scale();
    double x = qMax(GAP, (viewport()->width() - all) / 2) + (all - pg.w * K * scale()) / 2 - horizontalScrollBar()->value();
    double y = GAP * (page + 1) + pageTops.value(page) * K * scale() - verticalScrollBar()->value();
    return {x, y};
}
int Editor::pageAt(double viewY) const {
    const double y = viewY + verticalScrollBar()->value() - GAP / 2;
    for (int i = 0; i < pages; i++)
        if (y < GAP * (i + 1) + pageTops.value(i + 1) * K * scale()) return i;
    return pages - 1;
}
void Editor::updateBars() {
    double pw = widest * K * scale();
    verticalScrollBar()->setRange(0, qMax(0, int(pageTops.value(pages) * K * scale() + GAP * (pages + 1) - viewport()->height())));
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setSingleStep(40);
    horizontalScrollBar()->setRange(0, qMax(0, int(pw + 2 * GAP - viewport()->width())));
    horizontalScrollBar()->setPageStep(viewport()->width());
}
void Editor::resizeEvent(QResizeEvent *) {
    if (viewMode == 1) relayout();
    updateBars();
}
void Editor::setViewMode(int mode) {
    if (mode == viewMode) return;
    viewMode = mode;
    for (Block &b : doc.blocks) {
        b.para.touch();
        for (Para &p : b.cells) p.touch();
    }
    relayout();
    updateBars();
    ensureVisible();
    viewport()->update();
    emit stateChanged();
}
void Editor::setShowMarks(bool on) {
    if (on == showMarks) return;
    showMarks = on;
    bool hidden = false;  // chỉ dàn trang lại khi văn bản có chữ ẩn
    for (const CharFmt &f : std::as_const(doc.formats)) hidden = hidden || f.vanish;
    if (hidden) {
        for (Block &b : doc.blocks) {
            b.para.touch();
            for (Para &p : b.cells) p.touch();
        }
        relayout();
        updateBars();
    }
    viewport()->update();
}
void Editor::setZoom(double z) {
    zoom = qBound(0.25, z, 4.0);
    if (viewMode == 1) relayout();
    updateBars();
    ensureVisible();
    viewport()->update();
    emit stateChanged();
}

// Ctrl + lăn chuột: mỗi nấc 10%, giữ nguyên chỗ đang nằm dưới con trỏ chuột
void Editor::wheelEvent(QWheelEvent *e) {
    if (!(e->modifiers() & Qt::ControlModifier)) {
        wheelRest = 0;
        QAbstractScrollArea::wheelEvent(e);
        return;
    }
    e->accept();
    wheelRest += e->angleDelta().y();
    const int steps = wheelRest / 120;
    if (!steps) return;
    wheelRest -= steps * 120;
    const QPointF at = e->position();
    const double old = scale();
    const double x = (horizontalScrollBar()->value() + at.x()) / old, y = (verticalScrollBar()->value() + at.y()) / old;
    emit zoomRequested(qRound(zoom * 100) + steps * 10);
    horizontalScrollBar()->setValue(qRound(x * scale() - at.x()));
    verticalScrollBar()->setValue(qRound(y * scale() - at.y()));
}

// phần đầu/cuối trang đang dùng cho trang này: trang đầu, trang chẵn hay mặc định, thiếu thì theo phân đoạn trước
QString Editor::hfRef(int page, const char *kind) const {
    const PageGeo pg = geo(page);
    const bool title = pg.sec < sections.size() - 1 ? sections[pg.sec].titlePg : doc.diffFirst;
    const QString type = pg.first && title ? "first" : doc.evenOdd && pageNumbers.value(page) % 2 == 0 ? "even" : "default";
    for (int i = qMin(pg.sec, int(sections.size()) - 1); i >= 0; i--) {
        const QString id = sections[i].hf.value(kind + type);
        if (!id.isEmpty()) return id;
    }
    return {};
}

QString Editor::hfMark(ushort mark, int page) const {
    const PageGeo pg = geo(page);
    if (mark == 0xE000) return pageLabel(page);
    if (mark >= 0xE005 && mark <= 0xE009) {
        const char *as[] = {"lowerRoman", "upperRoman", "lowerLetter", "upperLetter", "decimal"};
        return numberText(page < pageNumbers.size() ? pageNumbers[page] : page + 1, as[mark - 0xE005]);
    }
    if (mark == 0xE001) return QString::number(pages);
    if (mark == 0xE003) return QString::number(pg.sec + 1);
    if (mark == 0xE004) {
        // số trang mà phân đoạn này chạm tới: ngắt liên tục thì trang chung tính cho cả hai, như Word
        const int from = sectStart.value(pg.sec, 0);
        int to = geos.size() - 1;
        if (pg.sec + 1 < sections.size() && sectStart.contains(pg.sec + 1))
            to = sectStart.value(pg.sec + 1) - (sections[pg.sec + 1].type == "continuous" ? 0 : 1);
        return QString::number(qMax(1, to - from + 1));
    }
    if (mark < 0xE100) return {};
    // STYLEREF: tiêu đề đầu tiên trên trang, không có thì lấy tiêu đề gần nhất phía trước
    QString want = doc.styleRefs.value(mark - 0xE100).toLower().remove(' '), n;
    const bool numberOnly = want.endsWith(QChar(1));
    if (numberOnly) want.chop(1);
    if (want.size() == 1 && want[0].isDigit()) want.prepend("heading");
    for (const HeadRef &h : headings) {
        if ((h.style != want && h.named != want) || h.page > page) continue;
        n = numberOnly ? h.number : h.text;
        if (numberOnly) while (n.endsWith('.')) n.chop(1);
        if (h.page == page) break;
    }
    return n;
}

void Editor::placeFloating(Picture &p, int page, double column, double columnW, double anchor) {
    if (p.halign < 0 && p.valign < 0 && !p.hrel && !p.vrel) return;
    const bool first = p.lx == 0 && p.ly == 0;
    if (!first && (std::fabs(p.x - p.lx) > 0.01 || std::fabs(p.y - p.ly) > 0.01)) {  // người dùng đã dời hình
        p.halign = p.valign = -1;
        p.hrel = p.vrel = 0;
        return;
    }
    const PageGeo g = geo(page);
    const double top = marginTop >= 0 ? marginTop : g.top, bottom = marginBottom >= 0 ? marginBottom : g.bottom;
    const bool clean = p.sig() == p.origSig;
    double from = column / K, span = columnW / K;
    if (p.hrel == 1) from = 0, span = g.w;
    else if (p.hrel == 2) from = g.left, span = g.textW();
    else if (p.hrel == 3) from = 0, span = g.left;
    else if (p.hrel == 4) from = g.w - g.right, span = g.right;
    const double x = p.halign < 0 ? from + p.ox : from + (span - p.w) * (p.halign == 0 ? 0 : p.halign == 1 ? 0.5 : 1);
    double vfrom = anchor / K, vspan = 0;
    if (p.vrel == 1) vfrom = 0, vspan = g.h;
    else if (p.vrel == 2) vfrom = top, vspan = g.h - top - bottom;
    else if (p.vrel == 3) vfrom = 0, vspan = top;
    else if (p.vrel == 4) vfrom = g.h - bottom, vspan = bottom;
    const double y = p.valign < 0 ? vfrom + p.oy : vfrom + (vspan - p.h) * (p.valign == 0 ? 0 : p.valign == 1 ? 0.5 : 1);
    p.x = p.lx = x - column / K;
    p.y = p.ly = y - anchor / K;
    if (p.lx == 0 && p.ly == 0) p.lx = p.x = 0.001;
    if (clean) p.origSig = p.sig();  // toạ độ tính lại không phải là người dùng sửa
}

// Khung bảng theo w:tblPr và lưới cột: bảng Word giữ bề rộng riêng (hẹp hơn hay lấn ra lề), thụt lề, canh giữa.
static void tableFrame(const Block &b, double avail, double pageW, double &w, double &dx) {
    w = avail;
    dx = 0;
    auto attr = [&](const char *element, const char *name) {
        const int at = b.tblPr.indexOf(QLatin1String(element));
        if (at < 0) return QString();
        const QString tag = b.tblPr.mid(at, b.tblPr.indexOf('>', at) - at);
        const int v = tag.indexOf(QLatin1String(name));
        if (v < 0) return QString();
        const int from = v + int(qstrlen(name));
        return tag.mid(from, tag.indexOf('"', from) - from);
    };
    const QString type = attr("<w:tblW ", "w:type=\""), value = attr("<w:tblW ", "w:w=\"");
    if (type == "pct") {
        const double pct = value.endsWith('%') ? value.chopped(1).toDouble() / 100 : value.toDouble() / 5000;
        if (pct > 0.05) w = avail * qMin(pct, 1.5);
    } else if (b.gridW > 0) w = b.gridW * K;
    else if (type == "dxa" && value.toDouble() > 1440) w = value.toDouble() / 20 * K;
    // bảng cột cố định rộng hơn tờ giấy: Word giữ nguyên bề rộng, phần thừa thò ra ngoài
    const bool fixed = attr("<w:tblLayout ", "w:type=\"") == "fixed";
    // lưới hẹp đã được xác nhận (khớp bề rộng ô) thì vẽ hẹp đúng như tệp ghi, Word không ép rộng ra
    w = qBound(qMin((b.gridW > 0 ? 12.0 : 72.0) * K, avail), w, fixed ? 2 * qMax(avail, pageW) : qMax(avail, pageW));
    const QString jc = attr("<w:jc ", "w:val=\"");
    if (jc == "center") dx = (avail - w) / 2;
    else if (jc == "right" || jc == "end") dx = avail - w;
    else if (attr("<w:tblInd ", "w:type=\"") != "pct") dx = qBound(-72.0, attr("<w:tblInd ", "w:w=\"").toDouble() / 20, 500.0) * K;
}

namespace {
struct BorderSide {
    QRgb color = 0;
    double width = 0.75, space = 3;  // point
    int kind = 0;
};
struct ParaBorder { BorderSide side[4]; };  // trên, dưới, trái, phải
// Mỗi cạnh một kiểu nét, bề dày, khoảng cách và màu riêng (w:pBdr)
ParaBorder paraBorder(const ParaFmt &f) {
    ParaBorder out;
    for (BorderSide &s : out.side) s.color = f.borderColor;
    if (!f.bdr.contains(QLatin1String("<w:pBdr"))) return out;
    static const QRegularExpression tag("<w:(top|bottom|left|start|right|end)\\b[^>]*>"), val("\\bw:val=\"(\\w+)\""),
        sz("\\bw:sz=\"(\\d+)\""), space("\\bw:space=\"(\\d+)\""), color("\\bw:color=\"([0-9A-Fa-f]{6}|auto)\"");
    for (auto it = tag.globalMatch(f.bdr); it.hasNext();) {
        const auto m = it.next();
        const QString n = m.captured(1), t = m.captured(0);
        BorderSide &s = out.side[n == "top" ? 0 : n == "bottom" ? 1 : n == "left" || n == "start" ? 2 : 3];
        s.kind = pageBorderKind(val.match(t).captured(1));
        if (s.kind > 3) s.kind = 3;
        if (const auto x = sz.match(t); x.hasMatch()) s.width = qBound(0.25, x.captured(1).toDouble() / 8, 12.0);
        if (const auto x = space.match(t); x.hasMatch()) s.space = qBound(0.0, x.captured(1).toDouble(), 31.0);
        if (const auto x = color.match(t); x.hasMatch()) s.color = x.captured(1) == "auto" ? 0 : 0xff000000u | x.captured(1).toUInt(nullptr, 16);
    }
    return out;
}
void joinBorders(QVector<Para> &paras) {  // các đoạn liền nhau cùng viền là một khung: chỉ kẻ trên đoạn đầu, dưới đoạn cuối
    for (int i = 0; i + 1 < paras.size(); i++) {
        const ParaFmt &a = paras[i].pf, &b = paras[i + 1].pf;
        if (a.bdr.isEmpty() || a.bdr != b.bdr || a.indent != b.indent || a.indentRight != b.indentRight) continue;
        paras[i].pf.border &= ~2;
        paras[i + 1].pf.border &= ~1;
    }
}
double borderRoom(const ParaFmt &f, int sides) {  // khoảng cách tới chữ cộng bề dày nét: trên (1), dưới (2)
    if (!(f.border & sides)) return 0;
    const ParaBorder pb = paraBorder(f);
    double out = 0;
    for (int i = 0; i < 2; i++)
        if (f.border & sides & (1 << i)) out += (pb.side[i].space + pb.side[i].width) * K;
    return out;
}
}

double Editor::contentBottom(int blocks) const {
    double bottom = 0;
    for (const Placed &l : lines)
        if (l.page == 0 && !l.rot && l.b < blocks) bottom = qMax(bottom, l.y + l.h);
    for (const Deco &d : boxes) {
        if (d.page != 0 || d.b < 0 || d.b >= qMin(blocks, int(doc.blocks.size()))) continue;
        const Block &b = doc.blocks[d.b];
        if (b.kind == Block::Image && b.pic.wrap != 0 && b.pic.wrap != 2) continue;
        bottom = qMax(bottom, d.r.bottom());
    }
    return bottom;
}

Editor *Editor::hfView(const QString &ref, int page, const PageGeo &g, bool header, double *height) {
    const auto it = doc.hfParts.constFind(ref);
    if (it == doc.hfParts.constEnd() || !it->rich) return nullptr;
    // giá trị các trường trên trang này (số trang...) làm khoá, để trang nào giống thì dùng chung
    QString values;
    auto each = [&](Doc &d, const std::function<void(Para &)> &fn) {
        for (Block &b : d.blocks) {
            if (b.kind == Block::Table) for (Para &p : b.cells) fn(p);
            else if (b.kind == Block::Text) fn(b.para);
        }
    };
    for (const Block &b : it->rich->blocks) {
        auto scan = [&](const Para &p) {
            for (const QChar c : p.text)
                if (c.unicode() >= 0xE000 && c.unicode() <= 0xE1FF) values += hfMark(c.unicode(), page) + QChar(1);
        };
        if (b.kind == Block::Table) for (const Para &p : b.cells) scan(p);
        else if (b.kind == Block::Text) scan(b.para);
    }
    const QString key = QString("%1|%2|%3|%4|%5|%6|").arg(ref).arg(g.w).arg(g.h).arg(g.left).arg(g.right).arg(header) + values;
    auto found = hfViews.constFind(key);
    if (found == hfViews.constEnd()) {
        if (hfViews.size() > 120) hfViews.clear();
        Doc d = *it->rich;
        each(d, [&](Para &p) {
            for (int i = p.len() - 1; i >= 0; i--) {
                const ushort mark = p.text[i].unicode();
                if (mark < 0xE000 || mark > 0xE1FF) continue;
                const QString n = hfMark(mark, page);
                const int f = p.fmt[i];
                p.remove(i, 1);
                p.insert(i, n, f);
            }
            p.cache.reset();
        });
        d.page = doc.page;
        d.page.w = g.w; d.page.h = g.h; d.page.left = g.left; d.page.right = g.right;
        d.page.top = g.headerDist; d.page.bottom = 0;
        d.page.columns = 1; d.page.color = 0; d.page.watermark.clear(); d.page.border = d.page.lineNumbers = false;
        auto view = std::make_shared<Editor>();
        view->marginTop = g.top;
        view->marginBottom = g.bottom;
        view->reset(d);
        // không tính đoạn trống mà trình soạn tự thêm sau ảnh, bảng ở cuối
        double h = qMax(0.0, view->contentBottom(d.blocks.size()) - g.headerDist * K);
        // Word tính cả khoảng cách sau đoạn cuối vào chiều cao đầu/chân trang
        if (!d.blocks.isEmpty() && d.blocks.last().kind != Block::Table && !d.blocks.last().floating()) h += qBound(0.0, double(d.blocks.last().para.pf.after), 72.0) * K;
        if (!header && h > 0) {  // chân trang: đáy nội dung cách mép dưới đúng khoảng footerDist
            d.page.top = qMax(0.0, g.h - g.footerDist - h / K);
            view->reset(d);
        }
        found = hfViews.insert(key, {view, h});
    }
    if (height) *height = found->second;
    return found->first.get();
}

void Editor::paintRichHeaderFooter(QPainter &g, int page) {
    if (viewMode || !keptHeaders()) return;
    const PageGeo pg = geo(page);
    for (const bool header : {true, false}) {
        double h = 0;
        if (Editor *view = hfView(hfRef(page, header ? "header" : "footer"), page, pg, header, &h)) {
            g.save();
            setFieldPage(page < pageNumbers.size() ? pageNumbers[page] : page + 1, pageCount(), pageLabel(page));
            view->paintPage(g, 0, false);
            setFieldPage(0, 0);
            g.restore();
        }
    }
}

void Editor::paintPage(QPainter &g, int page, bool screen) {
    const BoxListScope boxScope(&doc.lists);
    const PageSetup &ps = doc.page;
    const PageGeo pg = geo(page);
    const Pos a = qMin(cur, anc), z = qMax(cur, anc);
    const bool sel = screen && a != z;
    const QColor selColor(100, 150, 230, 90);
    auto covered = [&](int b, int c) { Pos p{b, c, 0}; return sel && !(p < a) && p < z; };
    if (!blankPages.contains(page)) paintRichHeaderFooter(g, page);
    // hình mờ nằm trong đầu trang: trang dùng đầu trang không có hình mờ thì không vẽ
    const bool marked = !keptHeaders() || doc.hfParts.value(hfRef(page, "header")).watermark;
    if (!ps.watermark.isEmpty() && marked && ps.wmWidth > 10 && ps.wmHeight > 10 && ps.watermark == doc.watermarkOrig) {
        // hình mờ của tệp: chữ kéo giãn vừa khung, xoay như khung (Word: fitshape)
        QFont f(ps.wmFont.isEmpty() ? QString("Liberation Serif") : ps.wmFont);
        f.setPixelSize(100);
        QPainterPath text;
        text.addText(0, 0, f, ps.watermark.left(200));
        const QRectF b = text.boundingRect();
        if (b.width() > 1 && b.height() > 1) {
            g.save();
            g.translate(pg.w * K / 2, pg.h * K / 2);
            g.rotate(ps.wmTurn);
            g.scale(ps.wmWidth * K / b.width(), ps.wmHeight * K / b.height());
            g.translate(-b.center());
            g.fillPath(text, ps.watermarkColor ? QColor::fromRgba(ps.watermarkColor) : QColor(160, 160, 160, 80));
            g.restore();
        }
    } else if (!ps.watermark.isEmpty() && marked) {
        g.save();
        QFont f("Liberation Serif");
        f.setBold(true);
        f.setPixelSize(400);
        double natural = QFontMetricsF(f).horizontalAdvance(ps.watermark);
        double k = qMin(420.0, pg.w * 0.95) * K / qMax(1.0, natural);  // cùng bề rộng như khung hình mờ trong .docx
        g.translate(pg.w * K / 2, pg.h * K / 2);
        g.rotate(-45);
        g.scale(k, k);
        g.setFont(f);
        g.setPen(ps.watermarkColor ? QColor::fromRgba(ps.watermarkColor) : QColor(160, 160, 160, 80));
        g.drawText(QPointF(-natural / 2, 140), ps.watermark);
        g.restore();
    }
    PageBorder edge;  // phân đoạn cuối lấy từ thiết lập chung (người dùng sửa được), phân đoạn trước lấy từ XML của nó
    if (pg.sec >= 0 && pg.sec < sections.size() - 1) edge = sections[pg.sec].border;
    else if (ps.border) {
        const PageBorder raw = pageBorder(doc.sectRaw);
        edge = {true, ps.borderFromPage, ps.borderColor, ps.borderWidth, ps.borderSpace, ps.borderKind, raw.display, raw.on ? raw.sides : 15};
    }
    const bool firstOfSect = page == 0 || geo(page - 1).sec != pg.sec;
    if (edge.on && !(edge.display == 1 && !firstOfSect) && !(edge.display == 2 && firstOfSect)) {
        const QColor ink = edge.color ? QColor(edge.color) : QColor(Qt::black);
        const double s = edge.space;  // đo từ mép giấy, hoặc nới ra từ khung chữ
        const QRectF pt = edge.fromPage ? QRectF(s, s, pg.w - 2 * s, pg.h - 2 * s)
                                        : QRectF(pg.left - s, pg.top - s, pg.textW() + 2 * s, pg.h - pg.top - pg.bottom + 2 * s);
        const QRectF r(pt.x() * K, pt.y() * K, pt.width() * K, pt.height() * K);
        g.setBrush(Qt::NoBrush);
        auto ring = [&](double inset, double width) {  // một vòng viền, mép ngoài cách khung inset (point)
            QPen pen(ink, width * K, edge.kind == 1 ? Qt::DashLine : edge.kind == 2 ? Qt::DotLine : Qt::SolidLine);
            pen.setJoinStyle(Qt::MiterJoin);
            g.setPen(pen);
            const double d = (inset + width / 2) * K;
            const QRectF q = r.adjusted(d, d, -d, -d);
            if (edge.sides == 15) { g.drawRect(q); return; }
            if (edge.sides & 1) g.drawLine(q.topLeft(), q.topRight());
            if (edge.sides & 2) g.drawLine(q.topLeft(), q.bottomLeft());
            if (edge.sides & 4) g.drawLine(q.bottomLeft(), q.bottomRight());
            if (edge.sides & 8) g.drawLine(q.topRight(), q.bottomRight());
        };
        const double w = edge.width;
        if (edge.kind == 3) { ring(0, w); ring(2 * w, w); }
        else if (edge.kind == 4) { ring(0, w); ring(w + 0.75, 0.75); }
        else if (edge.kind == 5) { ring(0, 0.75); ring(1.5, w); }
        else ring(edge.fromPage ? 0 : -w, w);
    }
    g.setPen(QPen(Qt::black, 0.5 * K));
    for (const auto &rule : std::as_const(columnRules))
        if (rule.first == page) g.drawLine(rule.second);
    int lineNo = ps.lineNumberStart;
    if (ps.lineNumbers && ps.lineNumbersRun)  // đánh liên tục: cộng số dòng của các trang trước
        for (const Placed &pl : lines) lineNo += pl.page < page && pl.c < 0;

    QVector<const Deco *> back, front;
    for (const Deco &bx : boxes)
        if (bx.page == page && doc.blocks[bx.b].floating()) (doc.blocks[bx.b].pic.wrap == 3 ? back : front) << &bx;
    auto byZ = [&](const Deco *x, const Deco *y) { return doc.blocks[x->b].pic.z < doc.blocks[y->b].pic.z; };
    std::stable_sort(back.begin(), back.end(), byZ);
    std::stable_sort(front.begin(), front.end(), byZ);
    for (const Deco *d : back) paintObject(g, *d, screen, screen && !sel && cur.b == d->b);

    // tô nền mọi ô trước rồi mới kẻ: nền ô hàng dưới không được đè mất đường kẻ của hàng trên
    for (const Deco &bx : boxes) {
        if (bx.page != page || bx.c < 0) continue;
        const Block &bl = doc.blocks[bx.b];
        if (bl.floating() || bl.kind != Block::Table || bl.tcExtra.value(bx.c).contains("<tv:pad/>")) continue;
        if (const QRgb bg = cellFill(bl, bx.c)) g.fillRect(bx.r, QColor(bg));
    }
    for (const Deco &bx : boxes) {
        if (bx.page != page) continue;
        const Block &bl = doc.blocks[bx.b];
        if (bl.floating()) continue;
        if (bx.c == -2) {
            auto joined = [&](int x, int y) { return sameParaBox(doc, x, y); };
            QRectF box = bx.r;
            bool fromPrev = false, toNext = false;
            if (bl.para.pf.border || bl.para.pf.shading)
                for (const Deco &o : boxes) {
                    if (o.page != page || o.c != -2 || qAbs(o.r.left() - bx.r.left()) > 1) continue;
                    if (o.b == bx.b - 1 && joined(bx.b - 1, bx.b) && o.r.top() < bx.r.top()) { box.setTop(o.r.bottom()); fromPrev = true; }
                    if (o.b == bx.b + 1 && joined(bx.b, bx.b + 1) && o.r.top() > bx.r.top()) toNext = true;
                }
            const double up = fromPrev ? 0 : borderRoom(bl.para.pf, 1), down = toNext ? 0 : borderRoom(bl.para.pf, 2);
            box.adjust(0, -up, 0, down);
            if (bl.para.pf.shading) g.fillRect(box, QColor(bl.para.pf.shading));
            if (const int sides = bl.para.pf.border) {
                const ParaBorder pb = paraBorder(bl.para.pf);
                const QRectF r = box.adjusted(0, fromPrev || up > 0 ? (fromPrev ? 1.5 * K : 0) : -1.5 * K, 0, down > 0 ? 0 : 1.5 * K);
                const double xl = r.left() - ((sides & 4) ? pb.side[2].space * K + pb.side[2].width * K / 2 : 0);
                const double xr = r.right() + ((sides & 8) ? pb.side[3].space * K + pb.side[3].width * K / 2 : 0);
                // một cạnh: from -> to, "ra ngoài" theo hướng out (viền đôi vẽ thêm một nét phía ngoài)
                auto edge = [&](const BorderSide &sd, QPointF from, QPointF to, QPointF out) {
                    QPen pen(sd.color ? QColor(sd.color) : QColor(Qt::black), sd.width * K,
                             sd.kind == 1 ? Qt::DashLine : sd.kind == 2 ? Qt::DotLine : Qt::SolidLine, Qt::FlatCap);
                    g.setPen(pen);
                    g.drawLine(from, to);
                    if (sd.kind == 3) g.drawLine(from + out * (2 * sd.width * K), to + out * (2 * sd.width * K));
                };
                if ((sides & 1) && !fromPrev) edge(pb.side[0], {xl, r.top()}, {xr, r.top()}, {0, -1});
                if ((sides & 2) && !toNext) edge(pb.side[1], {xl, r.bottom()}, {xr, r.bottom()}, {0, 1});
                if (fromPrev && bl.para.pf.bdr.contains("w:between")) edge(pb.side[0], {xl, r.top()}, {xr, r.top()}, {0, -1});
                if (sides & 4) edge(pb.side[2], {xl, r.top()}, {xl, r.bottom()}, {-1, 0});
                if (sides & 8) edge(pb.side[3], {xr, r.top()}, {xr, r.bottom()}, {1, 0});
            }
        } else if (bl.kind == Block::Image) {
            paintObject(g, bx, screen, screen && !sel && cur.b == bx.b);
            if (covered(bx.b, -1)) g.fillRect(bx.r, selColor);
        } else if (bl.kind == Block::Table && !bl.tcExtra.value(bx.c).contains("<tv:pad/>")) {
            const QString extra = bl.tcExtra.value(bx.c);
            const TableLook &k = bl.look;
            const int r = bx.c / qMax(1, bl.cols), c = bx.c % qMax(1, bl.cols);
            const int lastRow = r + [&] { int n = 0; while (bl.vmerge(bx.c) == 1 && r + n + 1 < bl.rows && bl.vmerge(bx.c + (n + 1) * bl.cols) == 2) n++; return n; }();
            const int lastCol = c + qMax(1, bl.hspan(bx.c)) - 1;
            const QRgb bg = cellFill(bl, bx.c);
            const int bits[4] = {r == 0 ? 1 : 16, lastRow == bl.rows - 1 ? 2 : 16, c == 0 ? 4 : 32, lastCol == bl.cols - 1 ? 8 : 32};
            bool sides[4] = {bool(k.lines & bits[0]), bool(k.lines & bits[1]), bool(k.lines & bits[2]), bool(k.lines & bits[3])};
            const bool banded[2] = {!sides[0] && k.bandEdges & 1 && k.bandRow(r), !sides[1] && k.bandEdges & 2 && k.bandRow(lastRow)};
            sides[0] |= banded[0];
            sides[1] |= banded[1];
            if (const int from = extra.indexOf("<w:tcBorders>"); from >= 0) {  // ô ghi "nil"/"none": tắt đường kẻ của bảng ở cạnh đó
                const QString own = extra.mid(from, extra.indexOf("</w:tcBorders>") - from);
                static const QRegularExpression off("<w:(top|bottom|left|right|start|end)\\b[^>]*w:val=\"(?:nil|none)\"");
                for (auto it = off.globalMatch(own); it.hasNext();) {
                    const QString name = it.next().captured(1);
                    sides[name == "top" ? 0 : name == "bottom" ? 1 : name == "left" || name == "start" ? 2 : 3] = false;
                }
            }
            auto stroke = [&g](const QLineF &e, bool twice) {
                if (!twice) { g.drawLine(e); return; }
                const double d = g.pen().widthF();
                const QPointF off = e.dy() == 0 ? QPointF(0, d) : QPointF(d, 0);
                g.drawLine(e.translated(-off));
                g.drawLine(e.translated(off));
            };
            const QLineF edges[4] = {{bx.r.topLeft(), bx.r.topRight()}, {bx.r.bottomLeft(), bx.r.bottomRight()},
                                     {bx.r.topLeft(), bx.r.bottomLeft()}, {bx.r.topRight(), bx.r.bottomRight()}};
            for (int i = 0; i < 4; i++) {
                const int at = qCountTrailingZeroBits(uint(bits[i]));
                if (sides[i] && i < 2 && banded[i]) g.setPen(QPen(QColor(k.bandLine), k.bandEdgeW * K, Qt::SolidLine, Qt::FlatCap));
                else if (sides[i]) g.setPen(QPen(QColor(k.sideC[at]), k.sideW[at] * K,
                                            k.dashed & bits[i] ? Qt::DashLine : k.dotted & bits[i] ? Qt::DotLine : Qt::SolidLine, Qt::FlatCap));
                else if (screen && showGrid) g.setPen(QPen(QColor(150, 170, 210), 0.5 * K, Qt::DashLine));
                else continue;
                stroke(edges[i], sides[i] && (k.doubles & bits[i]));
            }
            if (k.headLine && r == 0) { g.setPen(QPen(QColor(k.headLine), k.headW * K)); g.drawLine(edges[1]); }
            if (const int from = extra.indexOf("<w:tcBorders>"); from >= 0) {
                const QString own = extra.mid(from, extra.indexOf("</w:tcBorders>") - from);
                static const QRegularExpression side("<w:(top|bottom|left|right|start|end|tl2br|tr2bl)\\b([^>]*)>"),
                    val("w:val=\"(\\w+)\""), sz("w:sz=\"(\\d+)\""), color("w:color=\"([0-9A-Fa-f]{6})\"");
                for (auto it = side.globalMatch(own); it.hasNext();) {
                    const auto m = it.next();
                    const QString name = m.captured(1), attrs = m.captured(2), kind = val.match(attrs).captured(1);
                    if (kind == "nil" || kind == "none" || kind.isEmpty()) continue;
                    const auto c = color.match(attrs);
                    g.setPen(QPen(c.hasMatch() ? QColor("#" + c.captured(1)) : QColor(Qt::black), qBound(0.25, sz.match(attrs).captured(1).toDouble() / 8, 6.0) * K));
                    if (name == "tl2br") g.drawLine(bx.r.topLeft(), bx.r.bottomRight());
                    else if (name == "tr2bl") g.drawLine(bx.r.topRight(), bx.r.bottomLeft());
                    else stroke(edges[name == "top" ? 0 : name == "bottom" ? 1 : name == "left" || name == "start" ? 2 : 3], kind == "double");
                }
            }
        } else if (bl.kind == Block::Break && screen && (showMarks || cur.b == bx.b)) {
            QFont f("Liberation Sans");
            f.setPixelSize(int(9 * K));
            g.setFont(f);
            g.setPen(cur.b == bx.b ? QColor(40, 110, 220) : QColor(130, 130, 130));
            g.drawText(bx.r, Qt::AlignCenter, bl.column ? L("······ Ngắt cột ······") : L("············ Ngắt trang ············"));
        }
    }
    // hình neo trong ô bảng: góc trên trái theo trang, lề hoặc đoạn chứa nó
    auto floatAt = [&](const Embed &e, const QPointF &origin, double before) {
        const double x = e.fx + (e.hRel == 3 ? 0 : e.hRel == 2 ? pg.left * K : origin.x());
        // "theo đoạn" tính từ đỉnh đoạn, kể cả khoảng cách trước đoạn
        const double y = e.fy + (e.vRel == 3 ? 0 : e.vRel == 2 ? pg.top * K : origin.y() - before);
        return QPointF(x, y + e.fh);
    };
    for (const Placed &pl : lines) {  // hình nằm sau chữ: vẽ trước mọi dòng
        if (pl.page != page) continue;
        const Para *p = paraAt({pl.b, pl.c, 0});
        Laid *l = p->cache.get();
        if (!l || l->embeds.isEmpty() || pl.line >= l->layout.lineCount()) continue;
        const QTextLine tl = l->layout.lineAt(pl.line);
        for (const auto &e : l->embeds)
            if (e.second->hRel && e.second->behind && e.first >= tl.textStart() && e.first < tl.textStart() + tl.textLength()) {
                g.save();
                e.second->draw(g, floatAt(*e.second, QPointF(pl.x, pl.y - l->tops[pl.line]), p->pf.before * K));
                g.restore();
            }
    }
    for (const Placed &pl : lines) {
        if (pl.page != page) continue;
        const Para *p = paraAt({pl.b, pl.c, 0});
        Laid *l = p->cache.get();
        if (!l || pl.line >= l->layout.lineCount()) continue;
        QTextLine tl = l->layout.lineAt(pl.line);
        QPointF origin(pl.x, pl.y - l->tops[pl.line]);
        struct Turned {  // chữ dọc trong ô
            QPainter &g;
            bool on;
            Turned(QPainter &g, const Placed &pl) : g(g), on(pl.rot) { if (on) { g.save(); g.setTransform(pl.turn(), true); } }
            ~Turned() { if (on) g.restore(); }
        } turned(g, pl);
        struct Cut {  // phần của dòng rất cao thuộc trang này
            QPainter &g;
            bool on;
            Cut(QPainter &g, const Placed &pl) : g(g), on(pl.cut1 > 0) {
                if (on) { g.save(); g.setClipRect(QRectF(pl.x - 2000, pl.y + pl.cut0 - 1, 6000 + pl.w, pl.cut1 - pl.cut0 + 2), Qt::IntersectClip); }
            }
            ~Cut() { if (on) g.restore(); }
        } cutting(g, pl);
        if (ps.lineNumbers && pl.c < 0 && ++lineNo % ps.lineNumberBy == 0) {
            CharFmt f = doc.formats[0];  // Word dùng phông mặc định của văn bản cho số dòng
            f.bold = f.italic = f.underline = false;
            f.vert = 0;
            g.setFont(qfontFor(f));
            g.setPen(Qt::black);
            // số nằm thẳng cột ngoài lề, không lùi theo thụt đầu dòng của đoạn
            const double edge = ps.columns > 1 || page >= geos.size() ? pl.x : geos[page].left * K;
            const QString number = QString::number(lineNo);  // Word đặt số cùng đường chân chữ với dòng
            g.drawText(QPointF(edge - 18 * K - QFontMetricsF(g.font()).horizontalAdvance(number), origin.y() + tl.y() + tl.ascent()), number);
        }
        int ls = tl.textStart(), le = ls + tl.textLength();
        auto span = [&](int from, int to, const QColor &col) {
            from = qMax(from, ls);
            to = qMin(to, le);
            if (from >= to) return;
            double x1 = tl.cursorToX(from), x2 = tl.cursorToX(to);
            g.fillRect(QRectF(origin.x() + qMin(x1, x2), pl.y, qAbs(x2 - x1), pl.h), col);
        };
        for (int i = ls, j; i < le && i < p->len(); i = j) {
            for (j = i + 1; j < le && j < p->len() && p->fmt[j] == p->fmt[i]; j++) {}
            const CharFmt &f = doc.formats[p->fmt[i]];
            if (f.highlight) span(i, j, QColor(f.highlight));
            else if (f.comment && screen) span(i, j, QColor(255, 196, 120, 110));
            if (f.shadow) {  // bóng chữ
                const int from = qMax(i, ls), to = qMin(j, le);
                if (from < to) {
                    g.setFont(qfontFor(f));
                    g.setPen(QColor(120, 120, 120, 150));
                    g.drawText(QPointF(origin.x() + tl.cursorToX(from) + 1.1 * K, pl.y + tl.ascent() + 1.1 * K), p->text.mid(from, to - from));
                }
            }
        }
        // viền chữ (w:bdr): các đoạn chữ liền nhau cùng viền chung một khung
        static const QRegularExpression framed("<w:bdr\\b(?![^>]*w:val=\"(nil|none)\")[^>]*>"), ink("w:color=\"([0-9A-Fa-f]{6})\"");
        for (int i = ls, j; i < le && i < p->len(); i = j) {
            const QString first = framed.match(doc.formats[p->fmt[i]].rExtra).captured(0);
            for (j = i + 1; j < le && j < p->len() && framed.match(doc.formats[p->fmt[j]].rExtra).captured(0) == first; j++) {}
            if (first.isEmpty()) continue;
            const double x1 = tl.cursorToX(i), x2 = tl.cursorToX(qMin(j, le));
            const auto c = ink.match(first);
            g.setPen(QPen(c.hasMatch() ? QColor("#" + c.captured(1)) : QColor(Qt::black), 0.5 * K));
            g.setBrush(Qt::NoBrush);
            g.drawRect(QRectF(origin.x() + qMin(x1, x2), pl.y, qAbs(x2 - x1), pl.h - l->spill.value(pl.line)));
        }
        if (markup < 2) {  // gạch đứng ở lề cho dòng có thay đổi
            bool changed = pl.line == l->tops.size() - 1 && !p->pf.markRev.isEmpty();
            for (int i = ls; i < le && i < p->len() && !changed; i++) changed = !doc.formats[p->fmt[i]].rev.isEmpty();
            if (changed) g.fillRect(QRectF((pg.left - 14) * K, pl.y, 1.2 * K, pl.h), markup == 1 ? QColor(192, 0, 0) : QColor(90, 90, 90));
        }
        g.setPen(Qt::black);
        tl.draw(&g, origin);
        for (const auto &e : l->embeds)
            if (e.first >= ls && e.first < le && !(e.second->hRel && e.second->behind)) {
                g.save();
                e.second->draw(g, e.second->hRel ? floatAt(*e.second, origin, p->pf.before * K) : QPointF(origin.x() + tl.cursorToX(e.first), origin.y() + tl.y() + tl.ascent()));
                g.restore();
            }
        if (screen && !readOnly && Speller::get().enabled()) {  // gạch lượn sóng đỏ dưới từ sai
            for (const auto &w : Speller::get().check(p->text.mid(ls, le - ls))) {
                const int from = ls + w.first, to = from + w.second;
                if (deletedAt(*p, from)) continue;
                const double x1 = origin.x() + tl.cursorToX(from), x2 = origin.x() + tl.cursorToX(to), y = pl.y + tl.ascent() + 2.2 * K;
                QPainterPath wave(QPointF(x1, y));
                const double step = 2.0 * K;
                bool up = true;
                for (double x = x1; x < x2 - 0.5; x += step, up = !up) wave.quadTo(QPointF(x + step / 2, y + (up ? -1.3 : 1.3) * K), QPointF(qMin(x + step, x2), y));
                g.strokePath(wave, QPen(QColor(215, 30, 30), 0.55 * K));
            }
        }
        if (p->pf.hr && pl.line == 0) {
            g.setPen(QPen(QColor(160, 160, 160), 1.2 * K));
            const double yy = pl.y + pl.h / 2;
            g.drawLine(QPointF(pl.x, yy), QPointF(pl.x + pl.w, yy));
        }
        if (p->text.contains('\t')) drawLeaders(g, *p, tl, origin, qfontFor(doc.formats[p->fmt.value(p->text.indexOf('\t'), p->endFmt)]));
        if (screen && pl.c < 0 && !p->pf.sect.isEmpty() && pl.line == l->tops.size() - 1 && (showMarks || cur.b == pl.b)) {
            QFont f("Liberation Sans");
            f.setPixelSize(int(8 * K));
            g.setFont(f);
            g.setPen(QColor(40, 110, 220));
            g.drawText(QPointF(origin.x() + tl.cursorToX(le) + 10 * K, pl.y + tl.ascent()), L("····· Ngắt phân đoạn ·····"));
        }
        if (pl.line == 0 && l->capWidth > 0) {
            CharFmt f = doc.formats[p->fmt.first()];
            QFont big = qfontFor(f);
            big.setPixelSize(int(f.size * K * 1.22 * p->pf.spacing * p->pf.dropCap));
            g.setFont(big);
            g.setPen(f.color ? QColor(f.color) : QColor(Qt::black));
            const int n = qMin<int>(p->pf.dropCap, l->tops.size());
            g.drawText(QPointF(pl.x, pl.y + tl.ascent() + (n - 1) * pl.h), p->text.left(1));
        }
        if (sel) {
            Pos start{pl.b, pl.c, 0};
            int from = (start.b == a.b && start.c == a.c) ? a.o : 0;
            int to = (start.b == z.b && start.c == z.c) ? z.o : p->len() + 1;
            Pos s0{pl.b, pl.c, 0};
            bool inside = !(s0 < Pos{a.b, a.c, 0}) && !(Pos{z.b, z.c, 0} < s0);
            if (inside) {
                span(from, to, selColor);
                if (to > p->len() && pl.line == l->tops.size() - 1)
                    g.fillRect(QRectF(origin.x() + tl.cursorToX(le), pl.y, 4 * K, pl.h), selColor);
            }
        }
        if (pl.line == 0 && pl.c < 0 && p->pf.list) {
            CharFmt f = labelFormat(doc, p->pf, p->endFmt);   // Word định dạng số theo dấu đoạn
            if (labels.value(QString::number(pl.b)) == QString(QChar(0x2022))) f.font = "DejaVu Sans";  // chấm tròn cỡ như Word
            g.setFont(qfontFor(f));
            g.setPen(f.color ? QColor(f.color) : QColor(Qt::black));
            // số nằm cùng đường chân chữ với dòng (giãn dòng đúng số pt làm chữ lệch khỏi đỉnh dòng)
            // đoạn canh giữa hay canh phải: số đi liền với chữ chứ không đứng lại ở lề
            const double moved = p->text.isRightToLeft() ? 0.0 : qMax(0.0, tl.naturalTextRect().x() - tl.x());
            g.drawText(QPointF(pl.x + moved - labelBack.value(pl.b, (p->pf.list == 3 ? 36 : 18) * K), pl.y + tl.y() - l->tops.value(pl.line) + tl.ascent()), labels.value(QString::number(pl.b)));
        }
        if (pl.c >= 0 && !p->segs.isEmpty())
            for (const SegLead &seg : std::as_const(p->segs)) {
                if (seg.at != tl.textStart() || seg.label.isEmpty()) continue;
                const int sep = p->text.indexOf(PARA_SEP, seg.at);   // Word định dạng số theo dấu đoạn
                CharFmt f = labelFormat(doc, segmentPara(*p, seg.at), sep >= 0 ? p->fmt[sep] : p->endFmt);
                if (seg.label == QString(QChar(0x2022))) f.font = "DejaVu Sans";
                g.setFont(qfontFor(f));
                g.setPen(f.color ? QColor(f.color) : QColor(Qt::black));
                g.drawText(QPointF(origin.x() + tl.x() + (p->text.isRightToLeft() ? 0.0 : qMax(0.0, tl.naturalTextRect().x() - tl.x())) - seg.first - seg.back, pl.y + tl.ascent()), seg.label);
                break;
            }
        if (screen && showMarks && pl.line == l->tops.size() - 1) {
            g.setFont(qfontFor(doc.formats[p->endFmt]));
            g.setPen(QColor(100, 120, 200));
            g.drawText(QPointF(origin.x() + tl.cursorToX(le) + K, pl.y + tl.ascent()), QString(QChar(0x00B6)));
        }
    }
    for (const Deco *d : front) paintObject(g, *d, screen, screen && !sel && cur.b == d->b);
    QSet<int> ruled;  // cước chú và chú thích cuối (mỗi cột) có đường kẻ ngăn riêng
    for (const NoteBox &n : noteBoxes) {
        if (n.page != page) continue;
        const double nx = pg.left * K + n.x;
        if (const int key = (n.col + 1) * 2 + (n.id >= Doc::END_NOTE); !ruled.contains(key)) {
            g.setPen(QPen(Qt::black, 0.5 * K));
            g.drawLine(QPointF(nx, n.y - 4 * K), QPointF(nx + 144 * K, n.y - 4 * K));
            ruled.insert(key);
        }
        g.setPen(Qt::black);
        if (n.to < 0) n.text->draw(&g, QPointF(nx, n.y));
        else
            for (int i = n.from; i < n.to && i < n.text->lineCount(); i++)
                n.text->lineAt(i).draw(&g, QPointF(nx, n.y - n.text->lineAt(n.from).y()));
    }
    if (!blankPages.contains(page)) paintHeaderFooter(g, page, screen);
}

void Editor::paintHeaderFooter(QPainter &g, int page, bool screen) {
    if (viewMode) return;
    const PageSetup &ps = doc.page;
    const PageGeo pg = geo(page);
    const bool kept = keptHeaders();
    if (kept || !(doc.diffFirst && page == 0)) {
        CharFmt c;
        c.size = 11;
        g.setFont(qfontFor(c));
        g.setPen(screen ? QColor(90, 90, 90) : QColor(Qt::black));
        auto draw = [&](const QString &text, bool num, double y) {
            QString s = text;
            if (num) s += (s.isEmpty() ? "" : "  ") + pageLabel(page);
            if (!s.isEmpty()) g.drawText(QRectF(pg.left * K, y * K, pg.textW() * K, 40 * K), Qt::AlignHCenter | Qt::TextWordWrap, s);
        };
        // đầu/cuối trang của tệp mở vào, chưa sửa: vẽ đúng định dạng gốc
        auto styled = [&](const QVector<Para> &paras, bool header, bool floating = false) {
            QVector<Para> copy = paras;
            joinBorders(copy);
            if (!copy.isEmpty() && doc.formats[copy.last().endFmt].vanish) copy.last().pf.after = 0;
            double total = 0;
            for (Para &p : copy) {
                for (int i = p.len() - 1; i >= 0; i--) {
                    const ushort mark = p.text[i].unicode();
                    if (mark < 0xE000 || mark > 0xE1FF) continue;
                    const QString n = hfMark(mark, page);
                    const int f = p.fmt[i];
                    p.remove(i, 1);
                    p.insert(i, n, f);
                }
                if (p.pf.align == 1 || p.pf.align == 2)  // dấu cách cuối dòng không tính khi căn giữa, căn phải
                    while (p.len() > 0 && (p.text[p.len() - 1] == ' ' || p.text[p.len() - 1] == QChar::Nbsp) && doc.formats[p.fmt[p.len() - 1]].raw.isEmpty()) p.remove(p.len() - 1, 1);
                p.cache.reset();
                total += lay(p, pg.textW() * K)->height + (p.pf.before + p.pf.after) * K + borderRoom(p.pf, 3);
            }
            double y = header ? pg.headerDist * K : (pg.h - pg.footerDist) * K - (floating ? 0 : total);
            for (Para &p : copy) {
                y += p.pf.before * K + borderRoom(p.pf, 1);
                Laid *l = p.cache.get();
                l->layout.draw(&g, QPointF((pg.left + p.pf.indent) * K, y));
                for (int i = 0; i < l->layout.lineCount(); i++) drawLeaders(g, p, l->layout.lineAt(i), QPointF((pg.left + p.pf.indent) * K, y), l->layout.font());
                if (p.pf.hr) g.drawLine(QPointF(pg.left * K, y + l->height / 2), QPointF((pg.left + pg.textW()) * K, y + l->height / 2));
                if (p.pf.border & 3) {  // đường kẻ trên, dưới đúng màu, độ đậm và kiểu nét
                    const ParaBorder pb = paraBorder(p.pf);
                    const QPen keep = g.pen();
                    for (int i = 0; i < 2; i++) {
                        if (!(p.pf.border & (1 << i))) continue;
                        const BorderSide &sd = pb.side[i];
                        const double at = i ? y + l->height + sd.space * K : y - sd.space * K, out = i ? 1 : -1;
                        g.setPen(QPen(sd.color ? QColor(sd.color) : QColor(Qt::black), sd.width * K,
                                      sd.kind == 1 ? Qt::DashLine : sd.kind == 2 ? Qt::DotLine : Qt::SolidLine, Qt::FlatCap));
                        g.drawLine(QPointF(pg.left * K, at), QPointF((pg.left + pg.textW()) * K, at));
                        if (sd.kind == 3) g.drawLine(QPointF(pg.left * K, at + out * 2 * sd.width * K), QPointF((pg.left + pg.textW()) * K, at + out * 2 * sd.width * K));
                    }
                    g.setPen(keep);
                }
                y += l->height + p.pf.after * K + borderRoom(p.pf, 2);
            }
        };
        if (kept) {  // tệp mở vào, chưa sửa đầu/cuối trang: đúng phần của từng trang
            const HfPart top = doc.hfParts.value(hfRef(page, "header")), foot = doc.hfParts.value(hfRef(page, "footer"));
            if (!top.rich) styled(top.paras, true);  // phần có ảnh, bảng đã vẽ trước thân bài
            if (!foot.rich) styled(foot.paras, false, foot.framed && foot.flow.isEmpty());
            return;
        }
        const bool keptNum = doc.pageNum == doc.pageNumOrig;
        if (!doc.headerParas.isEmpty() && doc.header == doc.headerOrig && keptNum) styled(doc.headerParas, true);
        else draw(doc.header, doc.pageNum == 1, qMax(6.0, pg.top / 2 - 9));
        if (!doc.footerParas.isEmpty() && doc.footer == doc.footerOrig && keptNum) styled(doc.footerParas, false);
        else draw(doc.footer, doc.pageNum == 2, pg.h - qMax(24.0, pg.bottom / 2 + 9));
    }
}

void Editor::paintObject(QPainter &g, const Deco &d, bool screen, bool selected) {
    const Picture &p = doc.blocks[d.b].pic;
    // hộp còn nguyên như trong tệp: bộ vẽ từ XML lo cả khung (viền dày, bóng đổ) lẫn chữ
    const bool asRead = p.gfx && p.fill == p.gfx->fill && p.line == p.gfx->line && p.text == p.gfx->text;
    if (!asRead && p.shape >= 0 && !p.orig.isEmpty() && p.text == p.origText && p.orig.contains("<w:txbxContent")) {
        Picture frame = p;
        frame.text.clear();
        drawPicture(g, frame, d.r);
        g.save();
        if (p.rot) {  // chữ trong hộp xoay theo hộp (hình mờ chéo kiểu DrawingML)
            g.translate(d.r.center());
            g.rotate(p.rot);
            g.translate(-d.r.center());
        }
        drawTextBox(g, p.orig, doc.formats[0], d.r, &doc.styleDefs);
        g.restore();
    } else drawPicture(g, p, d.r);
    if (!screen || !selected) return;
    g.save();
    g.setPen(QPen(QColor(40, 110, 220), 1.2 * K));
    g.setBrush(Qt::NoBrush);
    g.drawRect(d.r);
    g.setBrush(Qt::white);
    const double h = 3.5 * K;
    for (const QPointF &c : {d.r.topLeft(), d.r.topRight(), d.r.bottomLeft(), d.r.bottomRight()})
        g.drawRect(QRectF(c - QPointF(h, h), QSizeF(2 * h, 2 * h)));
    g.restore();
}

void Editor::paintEvent(QPaintEvent *) {
    QPainter g(viewport());
    g.fillRect(viewport()->rect(), QColor(225, 227, 230));
    g.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    for (int i = 0; i < pages; i++) {
        const double pw = geo(i).w * K * scale(), ph = geo(i).h * K * scale();
        QPointF o = pageOrigin(i);
        if (o.y() > viewport()->height() || o.y() + ph < 0) continue;
        g.fillRect(QRectF(o, QSizeF(pw, ph)), doc.page.color ? QColor(doc.page.color) : QColor(Qt::white));
        g.save();
        g.translate(o);
        g.scale(scale(), scale());
        paintPage(g, i, true);
        g.restore();
    }
    if (hasFocus() && !hasSel()) {
        QRectF r = caretRect(cur);
        if (!r.isNull()) g.fillRect(r, Qt::black);
    }
    if (ruler) {  // thước ngang theo cm, mép xám là lề trang
        const int here = lineOf(cur);
        const int at = here < 0 ? 0 : lines[here].page;
        const PageGeo pg = geo(at);
        const double s = scale() * K, x0 = pageOrigin(at).x(), cm = 72 / 2.54 * s;
        g.fillRect(QRectF(0, 0, viewport()->width(), 20), QColor(243, 243, 243));
        g.fillRect(QRectF(x0, 3, pg.w * s, 14), QColor(200, 200, 200));
        g.fillRect(QRectF(x0 + pg.left * s, 3, pg.textW() * s, 14), Qt::white);
        g.setPen(QColor(90, 90, 90));
        QFont f("Liberation Sans");
        f.setPixelSize(9);
        g.setFont(f);
        const double zero = x0 + pg.left * s;
        for (int i = -int((zero - x0) / cm * 4); zero + i * cm / 4 <= x0 + pg.w * s; i++) {
            const double x = zero + i * cm / 4;
            if (i % 4 == 0) g.drawText(QRectF(x - 12, 3, 24, 14), Qt::AlignCenter, QString::number(qAbs(i / 4)));
            else g.drawLine(QPointF(x, i % 2 ? 9 : 7), QPointF(x, i % 2 ? 11 : 13));
        }
    }
}

bool Editor::render(QPagedPaintDevice &dev, double dpi, int from, int to) {
    if (viewMode) {  // in và xuất PDF luôn theo bố cục trang in
        const int was = viewMode;
        setViewMode(0);
        const bool ok = render(dev, dpi, from, to);
        setViewMode(was);
        return ok;
    }
    from = qBound(1, from, pages);
    to = to < 1 ? pages : qBound(from, to, pages);
    auto size = [&](int i) {  // khổ riêng từng trang (trang ngang nằm giữa tài liệu dọc)
        const QPageSize paper(QSizeF(geo(i).w, geo(i).h), QPageSize::Point, QString(), QPageSize::ExactMatch);
        // bỏ lề trước: trang rất thấp còn lề mặc định thì Qt từ chối khổ giấy, in ra A4
        dev.setPageMargins(QMarginsF(0, 0, 0, 0));
        dev.setPageSize(paper);
        dev.setPageMargins(QMarginsF(0, 0, 0, 0));
    };
    size(from - 1);
    QPainter g;
    if (!g.begin(&dev)) return false;
    for (int i = from - 1; i < to; i++) {
        if (i > from - 1) { size(i); dev.newPage(); }
        g.save();
        g.scale(dpi / 72.0 / K, dpi / 72.0 / K);
        // xuất PDF giữ màu nền trang (như OnlyOffice); in ra giấy thì không
        if (doc.page.color && dynamic_cast<QPdfWriter *>(&dev)) g.fillRect(QRectF(0, 0, geo(i).w * K, geo(i).h * K), QColor(doc.page.color));
        paintPage(g, i, false);
        g.restore();
    }
    return g.end();
}
// Phông CJK dùng chung một hình cho bộ thủ (⼈ U+2F08) và chữ thường (人 U+4EBA); Qt ghi mã nhỏ nhất vào bảng chữ
// của PDF nên chép, tìm "人民" trong tệp xuất ra bị sai. Sửa lại tại chỗ (mã mới dài đúng bằng mã cũ).
static void unifyRadicals(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadWrite)) return;
    QByteArray all = f.readAll();
    static const QString pairs = QString::fromUtf8("⺂乛⺃乚⺅亻⺉刂⺋㔾⺎兀⺏尣⺐尢⺒巳⺓幺⺔彑⺕彐⺖忄⺘扌⺙攵⺛旡⺞歺⺟母⺠民⺡氵⺣灬⺤爫⺦丬⺨犭⺫罒⺭礻⺯糹⺰纟⺱罓⺲罒⺳㓁⺹耂⺺肀⺾艹⺿艹⻁虎⻂衤⻃覀⻄西⻅见⻆角⻈讠⻉贝⻋车⻌辶⻍辶⻎辶⻐钅⻑長⻒镸⻓长⻔门⻖阝⻘青⻙韦⻚页⻛风⻜飞⻝食⻟飠⻠饣⻢马⻣骨⻤鬼⻥鱼⻦鸟⻧卤⻨麦⻩黄⻪黾⻫斉⻬齐⻭歯⻮齿⻯竜⻰龙⻱龜⻲亀⻳龟");
    bool changed = false;
    static const QRegularExpression single("\\A<[0-9A-Fa-f]{4}> <[0-9A-Fa-f]{4}> <");
    for (qsizetype at = 0; (at = all.indexOf("beginbfrange", at)) >= 0;) {
        const qsizetype end = all.indexOf("endbfrange", at);
        if (end < 0) break;
        bool inside = false;  // chỉ sửa mã đích (trong [...] hoặc cột thứ ba), không đụng số hiệu hình
        for (qsizetype i = at; i + 5 < end; i++) {
            if (all[i] == '[') inside = true;
            else if (all[i] == ']') inside = false;
            if (all[i] != '<' || all[i + 5] != '>') continue;
            // dạng "<đầu> <cuối> <mã>": mã đích đứng sau đúng hai số hiệu trên cùng dòng
            if (!inside && !(i >= 14 && single.match(QString::fromLatin1(all.mid(i - 14, 15))).hasMatch())) continue;
            bool ok;
            const ushort u = all.mid(i + 1, 4).toUShort(&ok, 16);
            if (!ok || (u != KEEPER && (u < 0x2E80 || u > 0x2FD5))) continue;
            ushort to = 0;
            if (u == KEEPER) to = ' ';  // ký tự giữ chỗ (ẩn) của hình: tìm, chép từ PDF chỉ thấy dấu cách
            else if (u >= 0x2F00) {  // bộ thủ Khang Hy có sẵn phân rã tương thích
                const QString n = QString(QChar(u)).normalized(QString::NormalizationForm_KC);
                if (n.size() == 1) to = n[0].unicode();
            } else
                for (qsizetype k = 0; k + 1 < pairs.size(); k += 2)
                    if (pairs[k].unicode() == u) to = pairs[k + 1].unicode();
            if (!to || to == u) continue;
            all.replace(i + 1, 4, QByteArray::number(to, 16).rightJustified(4, '0').toUpper());
            changed = true;
        }
        at = end;
    }
    if (changed && f.seek(0)) f.write(all);
}
bool Editor::exportPdf(const QString &path) {
    {
        QPdfWriter w(path);
        w.setResolution(1200);
        if (!render(w, 1200)) return false;
    }  // đóng tệp rồi mới sửa bảng chữ
    unifyRadicals(path);
    return true;
}

// ---------- con trỏ ----------
int Editor::lineOf(const Pos &p) const {
    int last = -1;
    for (int i = 0; i < lines.size(); i++) {
        const Placed &l = lines[i];
        if (l.b != p.b || l.c != p.c) continue;
        const Para *q = paraAt(p);
        QTextLine tl = q->cache->layout.lineAt(l.line);
        last = i;
        if (p.o < tl.textStart() + tl.textLength()) return i;
    }
    return last;
}
QRectF Editor::caretRect(const Pos &p) const {
    int i = lineOf(p);
    if (i < 0) return {};
    const Placed &pl = lines[i];
    const Para *q = paraAt(p);
    QTextLine tl = q->cache->layout.lineAt(pl.line);
    int o = p.o + (p == cur ? preedit.size() : 0);
    double x = pl.x + tl.cursorToX(o);
    QPointF org = pageOrigin(pl.page);
    double s = scale();
    if (pl.rot) {
        const QRectF r = pl.turn().mapRect(QRectF(x, pl.y, K, tl.height()));
        return QRectF(org + r.topLeft() * s, r.size() * s);
    }
    return QRectF(org.x() + x * s, org.y() + pl.y * s, qMax(1.0, zoom * 1.3), tl.height() * s);
}
void Editor::ensureVisible() {
    QRectF r = caretRect(cur);
    if (r.isNull()) {
        for (const Deco &b : boxes)
            if (b.b == cur.b) {
                QPointF o = pageOrigin(b.page);
                r = QRectF(o + b.r.topLeft() * scale(), b.r.size() * scale());
                break;
            }
    }
    if (r.isNull()) return;
    QScrollBar *v = verticalScrollBar(), *h = horizontalScrollBar();
    if (r.top() < 4) v->setValue(v->value() + int(r.top()) - 30);
    else if (r.bottom() > viewport()->height() - 4) v->setValue(v->value() + int(r.bottom() - viewport()->height()) + 30);
    if (r.left() < 0) h->setValue(h->value() + int(r.left()) - 30);
    else if (r.right() > viewport()->width()) h->setValue(h->value() + int(r.right() - viewport()->width()) + 30);
    updateMicroFocus();
}
Pos Editor::hit(const QPointF &v, bool *onBox) {
    const int page = pageAt(v.y());
    QPointF u = (v - pageOrigin(page)) / scale();
    if (onBox) *onBox = false;
    const Deco *top = nullptr;  // hình nổi trên cùng tại điểm bấm
    for (const Deco &b : boxes) {
        if (b.page != page || !doc.blocks[b.b].floating() || !b.r.contains(u)) continue;
        const Picture &pc = doc.blocks[b.b].pic;
        bool onText = false;
        if (pc.wrap == 3)
            for (const Placed &l : lines) if (l.page == page && QRectF(l.x, l.y, l.w, l.h).contains(u)) onText = true;
        if (!onText && (!top || pc.z >= doc.blocks[top->b].pic.z)) top = &b;
    }
    if (top) {
        if (onBox) *onBox = true;
        return {top->b, -1, 0};
    }
    for (const Deco &b : boxes) {
        if (b.page != page || !b.r.contains(u) || doc.blocks[b.b].floating()) continue;
        if (doc.blocks[b.b].kind == Block::Image || doc.blocks[b.b].kind == Block::Break) {
            if (onBox) *onBox = true;
            return {b.b, -1, 0};
        }
    }
    int cell = -1, cellB = -1;
    for (const Deco &b : boxes)
        if (b.page == page && b.c >= 0 && b.r.contains(u)) { cell = b.c; cellB = b.b; }
    int best = -1;
    double bd = 1e18;
    for (int i = 0; i < lines.size(); i++) {
        const Placed &l = lines[i];
        if (l.page != page || (cell >= 0 && (l.b != cellB || l.c != cell))) continue;
        const QPointF at = l.rot ? l.turn().inverted().map(u) : u;
        double d = at.y() < l.y ? l.y - at.y() : at.y() > l.y + l.h ? at.y() - l.y - l.h : 0;
        d = d * 1000 + (at.x() < l.x ? l.x - at.x() : at.x() > l.x + l.w ? at.x() - l.x - l.w : 0);
        if (d <= bd) {  // chữ chảy hai bên hình: hai đoạn cùng độ cao, chọn đoạn gần điểm bấm
            const QTextLine t = para({l.b, l.c, 0}).cache->layout.lineAt(l.line);
            const double from = l.x + t.x(), to = from + t.width(), dx = at.x() < from ? from - at.x() : at.x() > to ? at.x() - to : 0;
            d += dx * 1e-4;
        }
        if (d < bd) { bd = d; best = i; }
    }
    if (best < 0) {
        for (const Deco &b : boxes)
            if (b.page == page) return {b.b, b.c >= 0 ? b.c : -1, 0};
        return cur;
    }
    const Placed &l = lines[best];
    Para &p = para({l.b, l.c, 0});
    QTextLine tl = p.cache->layout.lineAt(l.line);
    int o = tl.xToCursor((l.rot ? l.turn().inverted().map(u).x() : u.x()) - l.x);
    if (l.line < p.cache->tops.size() - 1 && o >= tl.textStart() + tl.textLength()) o = tl.textStart() + tl.textLength() - 1;
    return {l.b, l.c, qBound(0, o, p.len())};
}
void Editor::vertical(int dir, bool keep) {
    int i = lineOf(cur);
    if (i < 0) {
        Pos p = cur;
        if (step(p, dir)) moveTo(p, keep);
        return;
    }
    QRectF r = caretRect(cur);
    const Placed &pl = lines[i];
    if (doc.page.columns > 1 && pl.c < 0 && i + dir >= 0 && i + dir < lines.size() && lines[i + dir].c < 0) {
        const Placed &n = lines[i + dir];  // nhiều cột: đi theo thứ tự đọc
        const Para *q = paraAt({n.b, -1, 0});
        double x = (r.left() - pageOrigin(pl.page).x()) / scale() - pl.x;
        QTextLine tl = q->cache->layout.lineAt(n.line);
        moveTo({n.b, -1, qBound(0, tl.xToCursor(x), q->len())}, keep);
        return;
    }
    double y = dir < 0 ? r.top() - 3 : pageOrigin(pl.page).y() + (pl.y + pl.h) * scale() + 3;
    Pos start = cur;
    for (int k = 0; k < 60; k++) {
        Pos p = hit(QPointF(r.left(), y));
        int j = lineOf(p);
        bool moved = j < 0 ? (dir > 0 ? start.b < p.b : p.b < start.b)
                           : (dir > 0 ? (lines[j].page > pl.page || (lines[j].page == pl.page && lines[j].y > pl.y + 1))
                                      : (lines[j].page < pl.page || (lines[j].page == pl.page && lines[j].y < pl.y - 1)));
        if (moved) { moveTo(p, keep); return; }
        y += dir * 12 * zoom;
    }
    moveTo(dir < 0 ? first() : lastPos(), keep);
}

// ---------- sự kiện ----------
// Chốt chữ còn đang soạn trong bộ gõ ngay tại chỗ con trỏ. Qt trên Windows không làm gì khi gọi commit(),
// nếu không tự chốt thì chữ dở sẽ đi theo con trỏ sang đoạn/ô khác.
void Editor::commitTyping() {
    if (preedit.isEmpty()) return;
    QGuiApplication::inputMethod()->commit();  // IBus, Fcitx
    if (!preedit.isEmpty()) QGuiApplication::inputMethod()->reset();  // Windows: gửi chữ về rồi huỷ lượt gõ
    if (preedit.isEmpty()) return;
    const QString text = preedit;
    preedit.clear();
    if (paraAt(cur)) {
        para(cur).touch();
        insertText(text, 1);
    }
}
bool Editor::event(QEvent *e) {
    if (e->type() == QEvent::FocusOut) commitTyping();
    else if (e->type() == QEvent::ShortcutOverride && (static_cast<QKeyEvent *>(e)->modifiers() & Qt::ControlModifier)) {
        const int key = static_cast<QKeyEvent *>(e)->key();
        if (key != Qt::Key_Control && key != Qt::Key_Shift && key != Qt::Key_Alt && key != Qt::Key_AltGr && key != Qt::Key_Meta) commitTyping();
    }
    if (e->type() == QEvent::KeyPress) {
        auto *k = static_cast<QKeyEvent *>(e);
        if (k->key() == Qt::Key_Tab || k->key() == Qt::Key_Backtab) { keyPressEvent(k); return true; }
    }
    return QAbstractScrollArea::event(e);
}
void Editor::keyPressEvent(QKeyEvent *e) {
    switch (e->key()) {  // phím bổ trợ không chốt chữ: giữ Shift để gõ chữ hoa giữa từ
    case Qt::Key_Shift: case Qt::Key_Control: case Qt::Key_Alt: case Qt::Key_AltGr: case Qt::Key_Meta: case Qt::Key_CapsLock: case Qt::Key_unknown: case 0: break;
    default: commitTyping();
    }
    const bool shift = e->modifiers() & Qt::ShiftModifier;
    const bool ctrl = e->modifiers() & Qt::ControlModifier;
    const Para *q = paraAt(cur);
    Pos p = cur;
    switch (e->key()) {
    case Qt::Key_Left:
    case Qt::Key_Right: {
        int d = e->key() == Qt::Key_Left ? -1 : 1;
        if (hasSel() && !shift) { moveTo(d < 0 ? qMin(cur, anc) : qMax(cur, anc), false); return; }
        if (ctrl && q && (d < 0 ? p.o > 0 : p.o < q->len())) {
            auto at = [&](int i) { return q->text[d > 0 ? i : i - 1]; };
            while ((d > 0 ? p.o < q->len() : p.o > 0) && at(p.o).isSpace()) p.o += d;
            while ((d > 0 ? p.o < q->len() : p.o > 0) && !at(p.o).isSpace()) p.o += d;
        } else step(p, d);
        moveTo(p, shift);
        return;
    }
    case Qt::Key_Up: vertical(-1, shift); return;
    case Qt::Key_Down: vertical(1, shift); return;
    case Qt::Key_PageUp:
    case Qt::Key_PageDown: {
        int d = e->key() == Qt::Key_PageUp ? -1 : 1;
        QRectF r = caretRect(cur);
        verticalScrollBar()->setValue(verticalScrollBar()->value() + d * viewport()->height());
        moveTo(hit(r.isNull() ? QPointF(viewport()->width() / 2.0, 50) : r.center()), shift);
        return;
    }
    case Qt::Key_Home:
    case Qt::Key_End: {
        bool home = e->key() == Qt::Key_Home;
        if (ctrl) { moveTo(home ? first() : lastPos(), shift); return; }
        int i = lineOf(cur);
        if (i >= 0) {
            QTextLine tl = q->cache->layout.lineAt(lines[i].line);
            int end = tl.textStart() + tl.textLength();
            if (lines[i].line < q->cache->tops.size() - 1) end--;
            p.o = home ? tl.textStart() : end;
            moveTo(p, shift);
        }
        return;
    }
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (ctrl) insertPageBreak();
        else if (shift && q) insertText(QString(QChar::LineSeparator));
        else newParagraph();
        return;
    case Qt::Key_Backspace: backspace(false, ctrl); return;
    case Qt::Key_Delete: backspace(true, ctrl); return;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: {
        bool back = e->key() == Qt::Key_Backtab || shift;
        if (cur.c >= 0) {
            const Block &t = doc.blocks[cur.b];
            const int d = back ? -1 : 1;
            int c = cur.c + d;
            while (c >= 0 && c < t.cells.size() && t.covered(c)) c += d;  // bỏ qua ô bị ô gộp che
            if (c >= t.cells.size()) { tableOp(0); c = doc.blocks[cur.b].cells.size() - doc.blocks[cur.b].cols; }
            if (c < 0) c = cur.c;
            anc = {cur.b, c, 0};
            moveTo({cur.b, c, doc.blocks[cur.b].cells[c].len()}, true);
        } else if (q && q->pf.list && (cur.o == 0 || hasSel())) {
            formatParas([&](ParaFmt &f) { f.level = qBound(0, f.level + (back ? -1 : 1), 8); });
        } else if (!back) insertText("\t", 1);
        return;
    }
    default: break;
    }
    const QString t = e->text();
    if (!ctrl && !t.isEmpty() && t[0].isPrint()) insertText(t, t[0].isSpace() ? 0 : 1);
    else QAbstractScrollArea::keyPressEvent(e);
}
void Editor::inputMethodEvent(QInputMethodEvent *e) {
    if (hasSel() && (!e->commitString().isEmpty() || !e->preeditString().isEmpty())) deleteSelection();
    if (paraAt(cur)) para(cur).touch();
    preedit.clear();
    if (!e->commitString().isEmpty() || e->replacementLength()) {
        if (e->replacementLength() && paraAt(cur)) {
            int from = qBound(0, cur.o + e->replacementStart(), paraAt(cur)->len());
            int to = qBound(from, from + e->replacementLength(), paraAt(cur)->len());
            cur.o = to;
            anc = cur;
            anc.o = from;
        }
        if (!e->commitString().isEmpty()) insertText(e->commitString(), 1);
        else deleteSelection();
    }
    if (paraAt(cur)) {
        preedit = e->preeditString();
        para(cur).touch();
    }
    relayout();
    ensureVisible();
    viewport()->update();
    e->accept();
}
QVariant Editor::inputMethodQuery(Qt::InputMethodQuery q) const {
    const Para *p = paraAt(cur);
    switch (q) {
    case Qt::ImEnabled: return true;
    case Qt::ImCursorRectangle: return caretRect(cur).translated(viewport()->pos()).toRect();
    case Qt::ImSurroundingText: return p ? p->text : QString();
    case Qt::ImCursorPosition: return cur.o;
    case Qt::ImAnchorPosition: return anc.b == cur.b && anc.c == cur.c ? anc.o : cur.o;
    default: return QAbstractScrollArea::inputMethodQuery(q);
    }
}
void Editor::mousePressEvent(QMouseEvent *e) {
    if (e->button() == Qt::MiddleButton) return;
    drag = 0;
    dragged = false;
    if (e->button() == Qt::LeftButton && !readOnly && selectedObject() && !hasSel()) {  // ô vuông góc dưới phải: đổi cỡ
        int page = 0;
        const QRectF r = objectRect(cur.b, &page);
        const QPointF corner = pageOrigin(page) + r.bottomRight() * scale();
        if (!r.isNull() && QLineF(corner, e->position()).length() < 10) {
            drag = 2;
            dragFrom = e->position();
            dragPic = doc.blocks[cur.b].pic;
            return;
        }
    }
    commitTyping();  // chốt chữ đang gõ dở trước khi con trỏ đi chỗ khác
    Pos p = hit(e->position());
    if (e->button() == Qt::RightButton && hasSel() && !(p < qMin(cur, anc)) && !(qMax(cur, anc) < p)) return;
    moveTo(p, e->modifiers() & Qt::ShiftModifier);
    if (e->button() == Qt::LeftButton && !readOnly && selectedObject() && !hasSel()) {
        drag = 1;
        dragFrom = e->position();
        dragPic = doc.blocks[cur.b].pic;
    }
}
void Editor::mouseMoveEvent(QMouseEvent *e) {
    if (!(e->buttons() & Qt::LeftButton)) return;
    if (drag) {
        const QPointF d = (e->position() - dragFrom) / scale() / K;
        if (!dragged && (e->position() - dragFrom).manhattanLength() < 4) return;
        if (drag == 1 && dragPic.wrap == 0) return;  // ảnh trong dòng: đổi L("Ngắt dòng chữ") rồi mới kéo
        if (!dragged) { undoStack.push(snap()); redoStack.clear(); lastMerge = 0; dragged = true; }
        Picture &p = doc.blocks[cur.b].pic;
        if (drag == 1) {
            p.x = dragPic.x + d.x();
            p.y = dragPic.y + d.y();
        } else {
            p.w = qBound(8.0, dragPic.w + d.x(), doc.page.textW());
            const bool keep = p.shape < 0 && !(e->modifiers() & Qt::ShiftModifier);
            p.h = keep ? p.w * dragPic.h / dragPic.w : qBound(8.0, dragPic.h + d.y(), doc.page.h - doc.page.top - doc.page.bottom);
        }
        modified = true;
        relayout();
        viewport()->update();
        emit stateChanged();
        return;
    }
    moveTo(hit(e->position()), true);
}
void Editor::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton) return;
    if (drag) {
        if (dragged && drag == 1) { reanchor(); viewport()->update(); emit stateChanged(); }
        drag = 0;
        if (dragged) return;
    }
    if ((e->modifiers() & Qt::ControlModifier) && !hasSel()) {
        const Para *q = paraAt(cur);
        if (q && q->len()) {
            QString link = doc.formats[q->fmt[qMin(cur.o, q->len() - 1)]].link;
            QString scheme = QUrl(link).scheme().toLower();
            if (link.startsWith('#')) gotoBookmark(link.mid(1));
            else if (scheme == "http" || scheme == "https" || scheme == "mailto") QDesktopServices::openUrl(QUrl(link));
        }
    }
    emit released();
}
void Editor::mouseDoubleClickEvent(QMouseEvent *e) {
    double s = scale();
    for (int i = 0; i < pages; i++) {
        double y = (e->position().y() - pageOrigin(i).y()) / s / K;
        if ((y >= 0 && y < geo(i).top) || (y > geo(i).h - geo(i).bottom && y <= geo(i).h)) {
            emit headerFooterRequested();
            return;
        }
    }
    for (const NoteBox &n : noteBoxes) {
        const QPointF u = (e->position() - pageOrigin(n.page)) / s;
        if (QRectF(geo(n.page).left * K + n.x, n.y, geo(n.page).textW() * K - n.x, n.h).contains(u)) { emit editNoteRequested(n.id); return; }
    }
    if (selectedObject() && doc.blocks[cur.b].pic.shape >= 0) { drag = 0; emit editShape(); return; }
    if (!readOnly && equationAt(cur, nullptr, nullptr)) { emit editEquation(); return; }
    if (!readOnly && chartAt(cur)) { emit editChart(); return; }
    if (!readOnly && smartArtAt(cur)) { emit editSmartArt(); return; }
    if (!readOnly && nestedAt(cur)) { emit editNestedTable(); return; }
    const Para *q = paraAt(cur);
    if (!q) return;
    int a = cur.o, z = cur.o;
    auto word = [&](int i) { return q->text[i].isLetterOrNumber() || q->text[i].isMark(); };
    while (a > 0 && word(a - 1)) a--;
    while (z < q->len() && word(z)) z++;
    Pos pa = cur, pz = cur;
    pa.o = a;
    pz.o = z;
    select(pa, pz);
}
QString Editor::wordAt(const Pos &p, int *from, int *to) const {
    const Para *q = paraAt(p);
    if (!q) return {};
    auto letter = [&](int i) { return q->text[i].isLetter() || q->text[i].isMark() || q->text[i] == '\'' || q->text[i] == QChar(0x2019) || q->text[i] == QChar(0x00AD); };
    int a = qMin(p.o, q->len()), z = a;
    while (a > 0 && letter(a - 1)) a--;
    while (z < q->len() && letter(z)) z++;
    if (from) *from = a;
    if (to) *to = z;
    return q->text.mid(a, z - a);
}
void Editor::replaceRange(const Pos &a, const Pos &z, const QString &text) {
    select(a, z);
    insertText(text);
}
void Editor::contextMenuEvent(QContextMenuEvent *e) {
    QMenu m(this);
    if (!hasSel() && !readOnly && Speller::get().enabled()) {
        int from = 0, to = 0;
        const QString word = wordAt(cur, &from, &to);
        if (!word.isEmpty() && !Speller::get().check(word).isEmpty()) {
            Pos a = cur, z = cur;
            a.o = from;
            z.o = to;
            const QStringList s = Speller::get().suggest(word);
            for (const QString &x : s) {
                auto *act = m.addAction(x, this, [this, a, z, x] { replaceRange(a, z, x); });
                QFont f = act->font();
                f.setBold(true);
                act->setFont(f);
            }
            if (s.isEmpty()) m.addAction(L("(Không có gợi ý)"))->setEnabled(false);
            m.addAction(L("Bỏ qua"), this, [this, word] { Speller::get().ignore(word); viewport()->update(); });
            m.addAction(L("Thêm vào từ điển"), this, [this, word] { Speller::get().add(word); viewport()->update(); });
            m.addSeparator();
        }
    }
    m.addAction(L("Cắt"), this, [this] { cut(); });
    m.addAction(L("Sao chép"), this, [this] { copy(); });
    m.addAction(L("Dán"), this, [this] { paste(); });
    const Block &b = doc.blocks[cur.b];
    if (b.kind == Block::Table) {
        m.addSeparator();
        const char *names[] = {L("Thêm hàng bên dưới"), L("Thêm cột bên phải"), L("Xoá hàng"), L("Xoá cột"), L("Xoá bảng")};
        for (int i = 0; i < 5; i++) m.addAction(names[i], this, [this, i] { tableOp(i); });
        if (anc.b == cur.b && anc.c != cur.c) m.addAction(L("Gộp ô"), this, [this] { mergeCells(); });
        if (b.hspan(cur.c) > 1 || b.vmerge(cur.c) == 1) m.addAction(L("Tách ô"), this, [this] { splitCell(); });
    }
    if (!readOnly && equationAt(cur, nullptr, nullptr)) m.addAction(L("Sửa công thức..."), this, [this] { emit editEquation(); });
    if (!readOnly && chartAt(cur)) m.addAction(L("Sửa số liệu biểu đồ..."), this, [this] { emit editChart(); });
    if (!readOnly && smartArtAt(cur)) m.addAction(L("Sửa SmartArt..."), this, [this] { emit editSmartArt(); });
    if (!readOnly && nestedAt(cur)) m.addAction(L("Sửa bảng lồng..."), this, [this] { emit editNestedTable(); });
    if (!readOnly && inlinePictureAt(cur)) m.addAction(L("Đổi chiều rộng ảnh trong dòng..."), this, [this] {
        bool ok;
        const double cm = QInputDialog::getDouble(this, L("Kích thước ảnh"), L("Chiều rộng (cm):"), 4, 0.3, doc.page.textW() / 28.3465, 1, &ok);
        if (ok) resizeInline(cur, cm * 28.3465);
    });
    const int note = footnoteAtCursor();
    if (note >= 0) m.addAction(note >= Doc::END_NOTE ? L("Sửa chú thích cuối văn bản...") : L("Sửa chú thích cuối trang..."), this, [this, note] { emit editNoteRequested(note); });
    if (hasToc()) m.addAction(L("Cập nhật mục lục"), this, [this] { updateTocs(); });
    if (b.kind == Block::Text && !b.para.pf.sect.isEmpty()) m.addAction(L("Bỏ ngắt phân đoạn"), this, [this] { removeSectionBreak(); });
    if (b.kind == Block::Image) {
        m.addSeparator();
        m.addAction(L("Chữ thay thế..."), this, [this] {
            bool ok;
            const QString alt = QInputDialog::getMultiLineText(this, L("Chữ thay thế"), L("Mô tả ảnh cho người không nhìn thấy:"), doc.blocks[cur.b].pic.alt, &ok);
            if (ok && alt.trimmed() != doc.blocks[cur.b].pic.alt) change([&] { doc.blocks[cur.b].pic.alt = alt.trimmed(); });
        });
        m.addAction(L("Đổi chiều rộng ảnh..."), this, [this] {
            const Picture &pc = doc.blocks[cur.b].pic;
            bool ok;
            double cm = QInputDialog::getDouble(this, L("Kích thước ảnh"), L("Chiều rộng (cm):"), pc.w / 28.3465, 0.5,
                                                doc.page.textW() / 28.3465, 1, &ok);
            if (ok) change([&] {
                Picture &p = doc.blocks[cur.b].pic;
                double w = cm * 28.3465;
                p.h *= w / p.w;
                p.w = w;
            });
        });
        auto *wm = m.addMenu(L("Ngắt dòng chữ"));
        const char *wn[] = {L("Trong dòng chữ"), L("Bao quanh (vuông)"), L("Trên và dưới"), L("Sau chữ"), L("Trước chữ")};
        for (int i = 0; i < 5; i++) wm->addAction(wn[i], this, [this, i] { setWrap(i); });
        if (b.pic.shape >= 0) {
            m.addAction(L("Sửa chữ trong hình..."), this, [this] { emit editShape(); });
            for (bool fill : {true, false})
                m.addAction(fill ? L("Màu tô...") : L("Màu viền..."), this, [this, fill] {
                    const Picture &p = doc.blocks[cur.b].pic;
                    const QColor c = QColorDialog::getColor(QColor(fill ? p.fill : p.line), this);
                    if (c.isValid()) change([&] { (fill ? doc.blocks[cur.b].pic.fill : doc.blocks[cur.b].pic.line) = c.rgb(); });
                });
        }
        const char *al[] = {L("Căn trái"), L("Căn giữa"), L("Căn phải")};
        for (int i = 0; i < 3; i++) m.addAction(al[i], this, [this, i] {
            if (doc.blocks[cur.b].floating()) placeObject(i, -1);
            else change([&] { doc.blocks[cur.b].pic.align = i; });
        });
        m.addAction(L("Xoá ảnh"), this, [this] { anc = cur; backspace(true); });
    }
    m.exec(e->globalPos());
}

QString Doc::newPartId(const char *kind) const {
    const QByteArray rels = pkg ? pkg->value("word/_rels/document.xml.rels") : QByteArray();
    QString id;
    do id = QString("rIdTv") + kind + QString::number(QRandomGenerator::global()->bounded(100000000, 1000000000));
    while (charts.contains(id) || media.contains(id) || links.contains(id) || diagrams.contains(id) || rels.contains(("\"" + id + "\"").toUtf8()));
    return id;
}
