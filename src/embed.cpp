#include "embed.h"
#include "fonts.h"
#include "xmlparse.h"
#include "graphic.h"
#include <QDomDocument>
#include <QPainter>
#include <QPainterPath>
#include <QTextLayout>

namespace {

using Box = Embed;

QDomElement kid(const QDomElement &e, const char *tag) { return e.firstChildElement(QLatin1String(tag)); }
QString val(const QDomElement &e, const char *fallback = "") { return e.attribute("m:val", e.attribute("w:val", fallback)); }

// ---------- công thức ----------
struct MathStyle {
    double size;  // point
    QColor color = Qt::black;
    MathStyle script() const { MathStyle s = *this; s.size = qMax(size * 0.7, 5.5); return s; }
    QFont font(bool italic) const {
        QFont f("Cambria Math");
        f.setFamilies({"Cambria Math", "Liberation Serif", "DejaVu Serif", "DejaVu Sans"});
        f.setPixelSize(qMax(1, qRound(size * K)));
        f.setItalic(italic);
        f.setHintingPreference(QFont::PreferNoHinting);
        return f;
    }
    double em() const { return size * K; }
    double axis() const { return size * K * 0.26; }  // trục giữa của phân số, dấu ngoặc
};

Box empty() { Box b; b.draw = [](QPainter &, QPointF) {}; return b; }

Box glyphs(const QString &s, const MathStyle &st, bool italic) {
    if (s.isEmpty()) return empty();
    const QFont f = st.font(italic);
    const QFontMetricsF m(f);
    Box b;
    b.w = m.horizontalAdvance(s) + (italic ? st.em() * 0.03 : 0);
    b.asc = st.em() * 0.72;
    b.desc = st.em() * 0.22;
    const QColor c = st.color;
    b.draw = [s, f, c](QPainter &g, QPointF at) { g.setFont(f); g.setPen(c); g.drawText(at, s); };
    return b;
}

Box row(const QVector<Box> &items) {
    Box b;
    for (const Box &x : items) { b.w += x.w; b.asc = qMax(b.asc, x.asc); b.desc = qMax(b.desc, x.desc); }
    b.draw = [items](QPainter &g, QPointF at) {
        for (const Box &x : items) { x.draw(g, at); at.rx() += x.w; }
    };
    return b;
}

// chữ cái in nghiêng, số và dấu đứng; dấu quan hệ, phép tính có khoảng thở hai bên
Box mathText(QString s, const MathStyle &st, bool plain, bool spaced) {
    s.replace('-', QChar(0x2212));
    static const QString ops = QString::fromUtf8("=+−±∓<>≤≥≠≈≡×÷→⇒⇔↔∈∉⊂⊆∪∩·∝");
    QVector<Box> out;
    QString part;
    bool italic = false;
    auto flush = [&] { if (!part.isEmpty()) out << glyphs(part, st, italic); part.clear(); };
    auto space = [&](double w) { Box b = empty(); b.w = w; out << b; };
    for (int i = 0; i < s.size(); i++) {
        const QChar ch = s[i];
        if (spaced && ops.contains(ch) && i > 0) {
            flush();
            space(st.em() * 0.2);
            out << glyphs(QString(ch), st, false);
            space(st.em() * 0.2);
            continue;
        }
        const bool it = !plain && ch.isLetter() && !(ch.unicode() >= 0x391 && ch.unicode() <= 0x3A9);
        if (it != italic) { flush(); italic = it; }
        part += ch;
    }
    flush();
    return row(out);
}

void drawLine(QPainter &g, const QColor &c, double width, QPointF a, QPointF b) {
    g.setPen(QPen(c, width, Qt::SolidLine, Qt::FlatCap));
    g.drawLine(a, b);
}

Box fraction(const Box &num, const Box &den, const MathStyle &st, bool bar) {
    Box b;
    const double pad = st.em() * 0.12, rule = st.em() * 0.055, axis = st.axis();
    b.w = qMax(num.w, den.w) + pad * 2;
    b.asc = axis + rule / 2 + pad + num.desc + num.asc;
    b.desc = qMax(0.0, -axis + rule / 2 + pad + den.asc + den.desc);
    const QColor c = st.color;
    const double w = b.w;
    b.draw = [=](QPainter &g, QPointF at) {
        num.draw(g, {at.x() + (w - num.w) / 2, at.y() - axis - rule / 2 - pad - num.desc});
        den.draw(g, {at.x() + (w - den.w) / 2, at.y() - axis + rule / 2 + pad + den.asc});
        if (bar) drawLine(g, c, rule, {at.x() + pad / 2, at.y() - axis}, {at.x() + w - pad / 2, at.y() - axis});
    };
    return b;
}

Box radical(const Box &e, const Box &deg, const MathStyle &st) {
    Box b;
    const double rule = st.em() * 0.055, gap = st.em() * 0.12, hook = st.em() * 0.55;
    const double lead = qMax(0.0, deg.w - hook * 0.4);
    b.w = lead + hook + e.w + st.em() * 0.08;
    b.asc = e.asc + gap + rule;
    b.desc = e.desc;
    const QColor c = st.color;
    const double top = b.asc - rule / 2, w = b.w;
    b.draw = [=](QPainter &g, QPointF at) {
        const double x = at.x() + lead, h = top + e.desc;
        QPainterPath p;
        p.moveTo(x, at.y() + e.desc - h * 0.45);
        p.lineTo(x + hook * 0.25, at.y() + e.desc - h * 0.52);
        p.lineTo(x + hook * 0.55, at.y() + e.desc);
        p.lineTo(x + hook * 0.92, at.y() - top);
        p.lineTo(at.x() + w, at.y() - top);
        g.strokePath(p, QPen(c, rule, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        deg.draw(g, {at.x(), at.y() + e.desc - h * 0.55 - deg.desc});
        e.draw(g, {x + hook, at.y()});
    };
    return b;
}

Box scripts(const Box &base, const Box &sub, const Box &sup, const MathStyle &st, bool pre = false) {
    Box b;
    const bool hasSub = sub.w > 0, hasSup = sup.w > 0;
    const double up = hasSup ? qMax(base.asc - sup.asc * 0.55, st.em() * 0.36) : 0;
    double down = hasSub ? qMax(base.desc + sub.asc * 0.35, st.em() * 0.18) : 0;
    if (hasSub && hasSup) down = qMax(down, sub.asc + sup.desc - up + st.em() * 0.08);
    const double sw = qMax(sub.w, sup.w);
    b.w = base.w + sw + st.em() * 0.04;
    b.asc = qMax(base.asc, up + sup.asc);
    b.desc = qMax(base.desc, down + sub.desc);
    b.draw = [=](QPainter &g, QPointF at) {
        const double bx = at.x() + (pre ? sw : 0), sx = pre ? at.x() : at.x() + base.w + st.em() * 0.02;
        base.draw(g, {bx, at.y()});
        if (hasSup) sup.draw(g, {sx, at.y() - up});
        if (hasSub) sub.draw(g, {sx, at.y() + down});
    };
    return b;
}

// vật đặt chồng trên / dưới (cận của tổng, lim)
Box stack(const Box &mid, const Box &under, const Box &over, const MathStyle &st) {
    Box b;
    const double gap = st.em() * 0.1;
    b.w = qMax(mid.w, qMax(under.w, over.w));
    b.asc = mid.asc + (over.w > 0 ? gap + over.asc + over.desc : 0);
    b.desc = mid.desc + (under.w > 0 ? gap + under.asc + under.desc : 0);
    const double w = b.w;
    b.draw = [=](QPainter &g, QPointF at) {
        mid.draw(g, {at.x() + (w - mid.w) / 2, at.y()});
        if (over.w > 0) over.draw(g, {at.x() + (w - over.w) / 2, at.y() - mid.asc - gap - over.desc});
        if (under.w > 0) under.draw(g, {at.x() + (w - under.w) / 2, at.y() + mid.desc + gap + under.asc});
    };
    return b;
}

// dấu tổng, tích, tích phân: cỡ lớn, canh giữa theo trục
Box bigOp(const QString &ch, const MathStyle &st) {
    MathStyle big = st;
    big.size = st.size * 1.65;
    const QFont f = big.font(false);
    const QFontMetricsF m(f);
    const QRectF r = m.tightBoundingRect(ch);
    Box b;
    b.w = m.horizontalAdvance(ch);
    const double shift = -st.axis() - r.center().y();
    b.asc = -r.top() - shift;
    b.desc = r.bottom() + shift;
    const QColor c = st.color;
    b.draw = [=](QPainter &g, QPointF at) { g.setFont(f); g.setPen(c); g.drawText(at + QPointF(0, shift), ch); };
    return b;
}

// ngoặc co giãn theo chiều cao phần bên trong
Box fence(const QString &ch, double asc, double desc, const MathStyle &st) {
    if (ch.isEmpty()) return empty();
    Box b;
    const double axis = st.axis(), half = qMax(qMax(asc - axis, desc + axis), st.em() * 0.5);
    b.asc = axis + half;
    b.desc = half - axis;
    b.w = st.em() * 0.34 + half * 0.08;
    const QColor c = st.color;
    const double w = b.w, rule = st.em() * 0.06;
    b.draw = [=](QPainter &g, QPointF at) {
        const double mid = at.y() - axis, top = mid - half + rule, bot = mid + half - rule;
        const double l = at.x() + w * 0.2, r = at.x() + w * 0.8;
        QPainterPath p;
        const QChar k = ch[0];
        if (k == '(' || k == ')') {
            const double from = k == '(' ? r : l, to = k == '(' ? l - w * 0.15 : r + w * 0.15;
            p.moveTo(from, top);
            p.cubicTo(to, top + half * 0.55, to, bot - half * 0.55, from, bot);
        } else if (k == '[' || k == ']' || k == QChar(0x2308) || k == QChar(0x230A) || k == QChar(0x2309) || k == QChar(0x230B)) {
            const bool left = k == '[' || k == QChar(0x2308) || k == QChar(0x230A);
            const double x = left ? l : r, o = left ? r : l;
            if (k != QChar(0x230A) && k != QChar(0x230B)) { p.moveTo(o, top); p.lineTo(x, top); } else p.moveTo(x, top);
            p.lineTo(x, bot);
            if (k != QChar(0x2308) && k != QChar(0x2309)) p.lineTo(o, bot);
        } else if (k == '{' || k == '}') {
            const double a = k == '{' ? r : l, z = k == '{' ? l : r, c0 = (l + r) / 2;
            p.moveTo(a, top);
            p.cubicTo(c0, top, c0, top + half * 0.2, c0, mid - half * 0.45);
            p.quadTo(c0, mid, z, mid);
            p.quadTo(c0, mid, c0, mid + half * 0.45);
            p.cubicTo(c0, bot - half * 0.2, c0, bot, a, bot);
        } else if (k == '|' || k == QChar(0x2016) || k == QChar(0x2223)) {
            p.moveTo((l + r) / 2, top); p.lineTo((l + r) / 2, bot);
            if (k == QChar(0x2016)) { p.moveTo((l + r) / 2 + w * 0.25, top); p.lineTo((l + r) / 2 + w * 0.25, bot); }
        } else if (k == QChar(0x27E8) || k == QChar(0x2329) || k == '<') {
            p.moveTo(r, top); p.lineTo(l, mid); p.lineTo(r, bot);
        } else if (k == QChar(0x27E9) || k == QChar(0x232A) || k == '>') {
            p.moveTo(l, top); p.lineTo(r, mid); p.lineTo(l, bot);
        } else {
            g.setFont(st.font(false)); g.setPen(c); g.drawText(at, ch);
            return;
        }
        g.strokePath(p, QPen(c, rule, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    };
    return b;
}

Box grid(const QVector<QVector<Box>> &cells, const MathStyle &st, bool centre) {
    int cols = 0;
    for (const auto &r : cells) cols = qMax(cols, int(r.size()));
    QVector<double> cw(cols, 0), up(cells.size(), 0), down(cells.size(), 0);
    for (int r = 0; r < cells.size(); r++) {
        up[r] = st.em() * 0.72;
        down[r] = st.em() * 0.22;
        for (int c = 0; c < cells[r].size(); c++) {
            cw[c] = qMax(cw[c], cells[r][c].w);
            up[r] = qMax(up[r], cells[r][c].asc);
            down[r] = qMax(down[r], cells[r][c].desc);
        }
    }
    const double gx = st.em() * 0.8, gy = st.em() * 0.22;
    Box b;
    for (double w : cw) b.w += w + gx;
    b.w = qMax(0.0, b.w - gx);
    double h = 0;
    for (int r = 0; r < cells.size(); r++) h += up[r] + down[r] + (r ? gy : 0);
    b.asc = h / 2 + st.axis();
    b.desc = h - b.asc;
    const double asc = b.asc;
    b.draw = [=](QPainter &g, QPointF at) {
        double y = at.y() - asc;
        for (int r = 0; r < cells.size(); r++) {
            double x = at.x();
            for (int c = 0; c < cells[r].size(); c++) {
                cells[r][c].draw(g, {x + (centre ? (cw[c] - cells[r][c].w) / 2 : 0), y + up[r]});
                x += cw[c] + gx;
            }
            y += up[r] + down[r] + gy;
        }
    };
    return b;
}

Box math(const QDomElement &e, const MathStyle &st, int depth);
Box children(const QDomElement &e, const MathStyle &st, int depth) {
    QVector<Box> out;
    for (auto c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) out << math(c, st, depth + 1);
    return row(out);
}

Box math(const QDomElement &e, const MathStyle &st, int depth) {
    const QString t = e.tagName();
    if (depth > 60 || t.endsWith("Pr")) return empty();
    auto part = [&](const char *tag, const MathStyle &s) { const QDomElement k = kid(e, tag); return k.isNull() ? empty() : children(k, s, depth); };
    if (t == "m:r" || t == "w:r") {
        MathStyle s = st;
        const QDomElement wr = kid(e, "w:rPr");
        const QString color = val(kid(wr, "w:color"));
        if (color.size() == 6 && QColor::isValidColorName("#" + color)) s.color = QColor::fromString("#" + color);
        const QDomElement mr = kid(e, "m:rPr");
        const bool plain = val(kid(mr, "m:sty")) == "p" || !kid(mr, "m:nor").isNull();
        QString text;
        for (auto c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement())
            if (c.tagName() == "m:t" || c.tagName() == "w:t") text += c.text();
        return mathText(text, s, plain, st.size > 7.5);
    }
    if (t == "m:f") {
        const QString type = val(kid(kid(e, "m:fPr"), "m:type"), "bar");
        if (type == "lin" || type == "skw")
            return row({part("m:num", st), glyphs("/", st, false), part("m:den", st)});
        return fraction(part("m:num", st), part("m:den", st), st, type != "noBar");
    }
    if (t == "m:rad") {
        const bool hide = val(kid(kid(e, "m:radPr"), "m:degHide"), "0") != "0" && !kid(kid(e, "m:radPr"), "m:degHide").isNull();
        return radical(part("m:e", st), hide ? empty() : part("m:deg", st.script()), st);
    }
    if (t == "m:sSup") return scripts(part("m:e", st), empty(), part("m:sup", st.script()), st);
    if (t == "m:sSub") return scripts(part("m:e", st), part("m:sub", st.script()), empty(), st);
    if (t == "m:sSubSup") return scripts(part("m:e", st), part("m:sub", st.script()), part("m:sup", st.script()), st);
    if (t == "m:sPre") return scripts(part("m:e", st), part("m:sub", st.script()), part("m:sup", st.script()), st, true);
    if (t == "m:nary") {
        const QDomElement pr = kid(e, "m:naryPr");
        const QDomElement ch = kid(pr, "m:chr");
        const QString sym = ch.isNull() ? QString(QChar(0x222B)) : val(ch);
        const bool integral = !sym.isEmpty() && sym[0].unicode() >= 0x222B && sym[0].unicode() <= 0x2233;
        const QString loc = val(kid(pr, "m:limLoc"), integral ? "subSup" : "undOvr");
        const Box op = bigOp(sym, st), sub = part("m:sub", st.script()), sup = part("m:sup", st.script());
        const Box head = loc == "undOvr" ? stack(op, sub, sup, st) : scripts(op, sub, sup, st);
        Box gap = empty();
        gap.w = st.em() * 0.12;
        return row({head, gap, part("m:e", st)});
    }
    if (t == "m:d") {
        const QDomElement pr = kid(e, "m:dPr");
        auto ch = [&](const char *tag, const char *fallback) { const QDomElement k = kid(pr, tag); return k.isNull() ? QString(fallback) : val(k); };
        const QString open = ch("m:begChr", "("), close = ch("m:endChr", ")"), sep = ch("m:sepChr", "|");
        QVector<Box> inner;
        for (auto c = kid(e, "m:e"); !c.isNull(); c = c.nextSiblingElement("m:e")) inner << children(c, st, depth);
        const Box all = row(inner);
        QVector<Box> out{fence(open, all.asc, all.desc, st)};
        for (int i = 0; i < inner.size(); i++) {
            if (i) out << fence(sep, all.asc, all.desc, st);
            out << inner[i];
        }
        out << fence(close, all.asc, all.desc, st);
        return row(out);
    }
    if (t == "m:m") {
        QVector<QVector<Box>> cells;
        for (auto r = kid(e, "m:mr"); !r.isNull() && cells.size() < 100; r = r.nextSiblingElement("m:mr")) {
            QVector<Box> line;
            for (auto c = kid(r, "m:e"); !c.isNull() && line.size() < 50; c = c.nextSiblingElement("m:e")) line << children(c, st, depth);
            cells << line;
        }
        return grid(cells, st, true);
    }
    if (t == "m:eqArr") {
        QVector<QVector<Box>> cells;
        for (auto c = kid(e, "m:e"); !c.isNull() && cells.size() < 100; c = c.nextSiblingElement("m:e")) cells << QVector<Box>{children(c, st, depth)};
        return grid(cells, st, false);
    }
    if (t == "m:func") {
        MathStyle s = st;
        const Box name = part("m:fName", s);
        Box gap = empty();
        gap.w = st.em() * 0.17;
        return row({name, gap, part("m:e", st)});
    }
    if (t == "m:limLow" || t == "m:limUpp") {
        const Box lim = part("m:lim", st.script());
        return t == "m:limLow" ? stack(part("m:e", st), lim, empty(), st) : stack(part("m:e", st), empty(), lim, st);
    }
    if (t == "m:acc" || t == "m:bar" || t == "m:groupChr") {
        const QDomElement pr = kid(e, t == "m:acc" ? "m:accPr" : t == "m:bar" ? "m:barPr" : "m:groupChrPr");
        const Box in = part("m:e", st);
        const QDomElement ch = kid(pr, "m:chr");
        const QString mark = t == "m:bar" ? QString() : ch.isNull() ? QString(QChar(t == "m:acc" ? 0x0302 : 0x23DF)) : val(ch);
        const bool below = t == "m:bar" ? val(kid(pr, "m:pos"), "bot") == "bot" : t == "m:groupChr" && val(kid(pr, "m:pos"), "bot") == "bot";
        Box b = in;
        const double room = st.em() * 0.22;
        if (below) b.desc += room; else b.asc += room;
        const QColor c = st.color;
        const double rule = st.em() * 0.055;
        b.draw = [=](QPainter &g, QPointF at) {
            in.draw(g, at);
            const double y = below ? at.y() + in.desc + room * 0.55 : at.y() - in.asc - room * 0.3;
            const double l = at.x() + st.em() * 0.04, r = at.x() + in.w - st.em() * 0.04, m = (l + r) / 2;
            const ushort k = mark.isEmpty() ? 0 : mark[0].unicode();
            QPainterPath p;
            if (k == 0 || k == 0x0304 || k == 0x0305 || k == 0x00AF) { p.moveTo(l, y); p.lineTo(r, y); }
            else if (k == 0x0302 || k == '^') { p.moveTo(m - st.em() * 0.18, y + room * 0.3); p.lineTo(m, y - room * 0.2); p.lineTo(m + st.em() * 0.18, y + room * 0.3); }
            else if (k == 0x20D7 || k == 0x2192) { p.moveTo(l, y); p.lineTo(r, y); p.moveTo(r - room * 0.5, y - room * 0.3); p.lineTo(r, y); p.lineTo(r - room * 0.5, y + room * 0.3); }
            else if (k == 0x23DF || k == 0x23DE) {
                const double d = (k == 0x23DF ? 1 : -1) * room * 0.45;
                p.moveTo(l, y - d); p.quadTo(l, y, l + room, y); p.lineTo(m - room, y); p.quadTo(m, y, m, y + d);
                p.quadTo(m, y, m + room, y); p.lineTo(r - room, y); p.quadTo(r, y, r, y - d);
            } else {
                QString s(mark);
                if (k == 0x0307) s = QString(QChar(0x02D9));
                else if (k == 0x0308) s = QString(QChar(0x00A8));
                else if (k == 0x0303) s = "~";
                g.setFont(st.font(false)); g.setPen(c);
                g.drawText(QRectF(at.x(), y - st.em() * 0.6, in.w, st.em()), Qt::AlignCenter, s);
                return;
            }
            g.strokePath(p, QPen(c, rule));
        };
        return b;
    }
    if (t == "m:borderBox") {
        const Box in = part("m:e", st);
        const double pad = st.em() * 0.2;
        Box b;
        b.w = in.w + pad * 2; b.asc = in.asc + pad; b.desc = in.desc + pad;
        const QColor c = st.color;
        b.draw = [=](QPainter &g, QPointF at) {
            g.setPen(QPen(c, st.em() * 0.05));
            g.setBrush(Qt::NoBrush);
            g.drawRect(QRectF(at.x(), at.y() - in.asc - pad, in.w + pad * 2, in.asc + in.desc + pad * 2));
            in.draw(g, at + QPointF(pad, 0));
        };
        return b;
    }
    return children(e, st, depth);
}

// ---------- bảng lồng ----------
struct Piece { std::shared_ptr<QTextLayout> text; Box table; double x = 0, y = 0; bool isTable = false; };
struct Edge { bool on = false; QColor color = Qt::black; double w = 2; };
struct Cell {
    Edge edge[4];  // trên, trái, dưới, phải
    double x = 0, y = 0, w = 0, h = 0, content = 0;
    int row = 0, col = 0, span = 1, vmerge = 0;  // 1 đầu ô gộp dọc, 2 phần bị gộp
    QColor fill;
    QString vAlign;
    QVector<Piece> pieces;
    int turn = 0;       // chữ dọc trong ô (w:textDirection): 90 từ trên xuống, -90 từ dưới lên
    QDomElement upright;  // nội dung ô chữ dọc, dàn sau khi biết chiều cao hàng
};

Box table(const QDomElement &tbl, const CharFmt &base, double avail, int depth);
double flow(const QDomElement &parent, const CharFmt &base, double width, QVector<Piece> &out, int depth);

thread_local bool noWrapText = false;  // wps:bodyPr wrap="none": dòng không bị ngắt theo khung
thread_local bool inTable = false;
thread_local int fieldPage = 0, fieldTotal = 0;
thread_local QString fieldLabel;
thread_local const ImageSource *boxImages = nullptr;  // ảnh chèn giữa dòng trong hộp chữ
thread_local const VectorSource *boxVectors = nullptr;  // chỉ đặt trong lúc makeEmbed chạy
thread_local const QHash<QString, StyleDef> *boxStyles = nullptr;  // kiểu đoạn cho chữ trong hộp
thread_local QByteArray boxTheme;  // theme của tệp, cho màu hình trong dòng
const QHash<QString, ListDef> *boxLists = nullptr;                  // danh sách của văn bản đang dàn trang
thread_local QHash<QString, QVector<int>> boxCounts;               // bộ đếm số thứ tự trong một hộp

QColor markColor(const QString &name) {
    static const QHash<QString, QRgb> marks{{"yellow", 0xffffff00}, {"green", 0xff00ff00}, {"cyan", 0xff00ffff}, {"magenta", 0xffff00ff},
        {"blue", 0xff0000ff}, {"red", 0xffff0000}, {"darkBlue", 0xff000080}, {"darkCyan", 0xff008080}, {"darkGreen", 0xff008000},
        {"darkMagenta", 0xff800080}, {"darkRed", 0xff800000}, {"darkYellow", 0xff808000}, {"darkGray", 0xff808080},
        {"lightGray", 0xffc0c0c0}, {"black", 0xff000000}, {"white", 0xffffffff}};
    return marks.contains(name) ? QColor::fromRgb(marks.value(name)) : QColor();
}

// Ký hiệu đầu dòng của đoạn có w:numPr; left và hanging (point) lấy theo cấp
QString boxLabel(const QDomElement &pPr, double &left, double &hanging) {
    const QDomElement numPr = kid(pPr, "w:numPr");
    const QString id = val(kid(numPr, "w:numId"));
    if (!boxLists || id.isEmpty() || id == "0") return {};
    const auto def = boxLists->constFind(id);
    const int level = qBound(0, val(kid(numPr, "w:ilvl")).toInt(), 8);
    if (def == boxLists->constEnd() || level >= def->levels.size()) return {};
    const ListLevel &lvl = def->levels[level];
    left = lvl.left;
    hanging = lvl.hanging;
    if (lvl.fmt == "bullet") {
        if (lvl.text.isEmpty()) return {};
        const QChar c = lvl.text.at(0);
        if (c.unicode() == 0xF0A7 || c.unicode() == 0x00A7) return QStringLiteral("▪");
        if (c == 'o') return QStringLiteral("o");
        if (c.unicode() >= 0xF000) return QStringLiteral("•");
        return lvl.text;
    }
    if (lvl.fmt == "none") return {};
    QVector<int> &count = boxCounts[def->abs];
    if (count.size() < 9) count = QVector<int>(9, 0);
    count[level]++;
    for (int i = level + 1; i < 9; i++) count[i] = 0;
    QString label = lvl.text;
    for (int i = 0; i <= level && i < def->levels.size(); i++) {
        const int n = def->levels[i].start + qMax(1, count[i]) - 1;
        const QString &fmt = def->levels[i].fmt;
        QString part = QString::number(n);
        if (fmt == "lowerLetter" || fmt == "upperLetter") part = QString((n - 1) / 26 % 8 + 1, QChar((fmt == "upperLetter" ? 'A' : 'a') + (n - 1) % 26));
        else if (fmt == "lowerRoman" || fmt == "upperRoman") part = romanNumber(n, fmt == "upperRoman");
        label.replace("%" + QString::number(i + 1), part);
    }
    return label;
}

// Ảnh trong dòng của một đoạn thuộc hộp chữ (logo ở đầu trang...)
QVector<Box> inlinePictures(const QDomElement &p) {
    QVector<Box> out;
    if (!boxImages || !*boxImages) return out;
    const auto inlines = p.elementsByTagName("wp:inline");
    for (int i = 0; i < inlines.size() && i < 32; i++) {
        const QDomElement in = inlines.at(i).toElement(), ext = kid(in, "wp:extent");
        const auto blips = in.elementsByTagName("a:blip");
        const auto charts = in.elementsByTagName("c:chart");
        if (blips.isEmpty() && charts.isEmpty()) continue;
        QImage img = (*boxImages)(blips.isEmpty() ? charts.at(0).toElement().attribute("r:id") : blips.at(0).toElement().attribute("r:embed"));
        if (img.isNull()) continue;
        const auto crops = in.elementsByTagName("a:srcRect");
        if (!crops.isEmpty()) img = cropped(img, crops.at(0).toElement());
        const double w = qBound(1.0, ext.attribute("cx").toDouble() / 12700, 2000.0) * K;
        const double h = qBound(1.0, ext.attribute("cy").toDouble() / 12700, 2000.0) * K;
        Box b;
        b.w = w; b.asc = h; b.desc = 0;
        b.draw = [img, w, h](QPainter &g, QPointF at) { g.drawImage(QRectF(at.x(), at.y() - h, w, h), img); };
        out << b;
    }
    return out;
}

// phông của một đoạn chữ: w:asciiTheme (phông chính/phụ của theme) thắng w:ascii, như Word
QString runFont(const QDomElement &fonts) {
    const QString role = fonts.attribute("w:asciiTheme");
    if (!role.isEmpty()) {
        static thread_local QByteArray seen;
        static thread_local QString major, minor;
        if (seen != boxTheme) {
            seen = boxTheme;
            major.clear(); minor.clear();
            QDomDocument dom;
            if (dom.setContent(boxTheme)) {
                auto latin = [&](const char *tag) {
                    const auto set = dom.elementsByTagName(tag);
                    return set.isEmpty() ? QString() : set.at(0).toElement().firstChildElement("a:latin").attribute("typeface");
                };
                major = latin("a:majorFont");
                minor = latin("a:minorFont");
            }
        }
        const QString &name = role.startsWith("major") ? major : minor;
        if (!name.isEmpty()) return name;
    }
    return fonts.attribute("w:ascii");
}

double paragraph(const QDomElement &p, const CharFmt &inherited, double width, double x, double y, QVector<Piece> &out, double *gap = nullptr) {
    CharFmt base = inherited;
    int styleAlign = 0;
    bool styleContextual = false;
    int styleRule = 0;    // giãn dòng của kiểu: 1 đúng styleExact pt, 2 ít nhất
    double styleExact = 0;
    double styleBefore = 0, styleAfter = 0, styleLine = 1.0;  // giãn đoạn theo kiểu (hoặc mặc định của tệp)
    if (boxStyles) {
        auto style = boxStyles->constFind(val(kid(kid(p, "w:pPr"), "w:pStyle")));
        if (style == boxStyles->constEnd()) style = boxStyles->constFind(QString(""));
        if (style == boxStyles->constEnd()) style = boxStyles->constFind(QStringLiteral("Normal"));
        if (style != boxStyles->constEnd()) {
            styleBefore = style->par.before;
            styleAfter = style->par.after;
            if (style->par.lineRule == 0 && style->par.spacing > 0) styleLine = style->par.spacing;
            styleRule = style->par.lineRule;
            styleExact = style->par.lineH;
            base.font = style->chr.font;
            base.size = style->chr.size;
            base.bold = style->chr.bold;
            base.italic = style->chr.italic;
            base.caps = style->chr.caps;
            base.kern = style->chr.kern;
            if (style->chr.color) base.color = style->chr.color;
            styleAlign = style->par.align;
            styleContextual = style->par.contextual;
        }
    }
    if (inTable && kid(kid(p, "w:pPr"), "w:pStyle").isNull()) {
        QDomNode up = p.parentNode();
        while (!up.isNull() && up.toElement().tagName() != "w:tbl") up = up.parentNode();
        // chỉ bảng có kiểu mới bỏ giãn đoạn của tệp; bảng không kiểu giữ nguyên mặc định như Word
        if (!kid(kid(up.toElement(), "w:tblPr"), "w:tblStyle").isNull()) { styleBefore = styleAfter = 0; styleLine = 1.0; }
    }
    const QDomElement pPr = kid(p, "w:pPr"), spacing = kid(pPr, "w:spacing"), ind = kid(pPr, "w:ind");
    double before = qBound(0.0, spacing.hasAttribute("w:before") ? spacing.attribute("w:before").toDouble() / 20 : styleBefore, 200.0) * K;
    double after = qBound(0.0, spacing.hasAttribute("w:after") ? spacing.attribute("w:after").toDouble() / 20 : styleAfter, 200.0) * K;
    if (styleContextual || !kid(pPr, "w:contextualSpacing").isNull()) {  // các đoạn cùng kiểu liền nhau không giãn
        const QString mine = val(kid(pPr, "w:pStyle"));
        auto same = [&](const QDomElement &o) { return o.tagName() == "w:p" && val(kid(kid(o, "w:pPr"), "w:pStyle")) == mine; };
        if (same(p.previousSiblingElement())) before = 0;
        if (same(p.nextSiblingElement())) after = 0;
    }
    // Word lấy số lớn hơn giữa "sau" của đoạn trên và "trước" của đoạn này, không cộng
    if (gap) { before = qMax(0.0, before - *gap); *gap = after; }
    double factor = qBound(0.7, styleLine, 4.0);
    if (spacing.attribute("w:lineRule", "auto") == "auto" && spacing.attribute("w:line").toDouble() > 0)
        factor = qBound(0.7, spacing.attribute("w:line").toDouble() / 240, 4.0);
    double listLeft = 0, listHanging = 0;
    const QString label = boxLabel(pPr, listLeft, listHanging);
    if (!ind.isNull() && (ind.hasAttribute("w:left") || ind.hasAttribute("w:start"))) listLeft = ind.attribute("w:left", ind.attribute("w:start")).toDouble() / 20;
    if (ind.hasAttribute("w:hanging")) listHanging = ind.attribute("w:hanging").toDouble() / 20;
    const double left = label.isEmpty() ? qBound(-200.0, ind.attribute("w:left", ind.attribute("w:start")).toDouble() / 20, 500.0) * K
                                        : qBound(0.0, listLeft, 500.0) * K;
    const double right = qBound(-200.0, ind.attribute("w:right", ind.attribute("w:end")).toDouble() / 20, 500.0) * K;
    QString text;
    QList<QTextLayout::FormatRange> ranges;
    const QColor plain = base.color ? QColor(base.color) : QColor(Qt::black);
    CharFmt first = base;
    bool firstSet = false;
    QString instr, value;  // trường đang đọc; value: số trang thay cho kết quả cũ
    int fieldState = 0;    // 0 ngoài trường, 1 trong lệnh, 2 trong kết quả
    auto fieldValue = [](const QString &code) {
        const QString name = code.simplified().section(' ', 0, 0).toUpper();
        return name == "PAGE" && fieldPage > 0 ? (fieldLabel.isEmpty() || code.contains(QLatin1String("\\*")) && !code.contains(QLatin1String("MERGEFORMAT")) ? QString::number(fieldPage) : fieldLabel) : name == "NUMPAGES" && fieldTotal > 0 ? QString::number(fieldTotal) : QString();
    };
    for (auto r = p.firstChildElement(); !r.isNull(); r = r.nextSiblingElement()) {
        QList<QDomElement> runs;
        // chữ có thể nằm trong nhiều lớp bọc lồng nhau (liên kết, smartTag, ô điều khiển...)
        std::function<void(const QDomElement &, int)> gather = [&](const QDomElement &e, int depth) {
            const QString t = e.tagName();
            if (t == "w:r") { runs << e; for (auto in = e.firstChildElement("w:r"); !in.isNull(); in = in.nextSiblingElement("w:r")) runs << in; }
            else if (depth < 8 && (t == "w:hyperlink" || t == "w:ins" || t == "w:fldSimple" || t == "w:smartTag" || t == "w:sdt" || t == "w:sdtContent" || t == "w:moveTo"))
                for (auto c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) gather(c, depth + 1);
        };
        gather(r, 0);
        for (const QDomElement &run : runs) {
            CharFmt f = base;
            const QDomElement pr = kid(run, "w:rPr");
            if (boxStyles)  // kiểu ký tự (Strong, Emphasis...)
                if (auto cs = boxStyles->constFind(val(kid(pr, "w:rStyle"))); cs != boxStyles->constEnd() && !val(kid(pr, "w:rStyle")).isEmpty()) {
                    f.bold = f.bold || cs->chr.bold;
                    f.italic = f.italic || cs->chr.italic;
                    f.underline = f.underline || cs->chr.underline;
                    if (cs->chr.color) f.color = cs->chr.color;
                }
            auto on = [&](const char *tag) { const QDomElement k = kid(pr, tag); return !k.isNull() && val(k, "1") != "0" && val(k, "1") != "false"; };
            f.bold = f.bold || on("w:b");
            f.italic = f.italic || on("w:i");
            f.underline = on("w:u") || (f.underline && kid(pr, "w:u").isNull());
            const double sz = val(kid(pr, "w:sz")).toDouble() / 2;
            if (sz > 0) f.size = qBound(1.0, sz, 200.0);
            const QString font = runFont(kid(pr, "w:rFonts"));
            if (!font.isEmpty()) f.font = font;
            const QString color = val(kid(pr, "w:color"));
            const int from = text.size();
            const QString simple = r.tagName() == "w:fldSimple" ? fieldValue(r.attribute("w:instr")) : QString();
            for (auto c = run.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
                if (c.tagName() == "w:fldChar") {
                    const QString type = c.attribute("w:fldCharType");
                    if (type == "begin") { fieldState = 1; instr.clear(); value.clear(); }
                    else if (type == "separate") { fieldState = 2; value = fieldValue(instr); }
                    else { fieldState = 0; value.clear(); }
                } else if (c.tagName() == "w:instrText") instr += c.text();
                else if (c.tagName() == "w:t") {
                    if (fieldState == 2 && !value.isNull()) { text += value; value = QStringLiteral(""); }
                    else if (!simple.isNull()) text += simple;
                    else text += c.text();
                } else if (c.tagName() == "w:tab") text += '\t';
                else if (c.tagName() == "w:br") text += QChar::LineSeparator;
            }
            if (text.size() == from) continue;
            // QTextLayout không đổi chữ hoa theo định dạng từng đoạn chữ: viết hoa thẳng vào bản hiển thị
            if (on("w:caps") || (base.caps == 1 && kid(pr, "w:caps").isNull()))
                for (int i = from; i < text.size(); i++) text[i] = text[i].toUpper();
            QFont q(f.font);
            fitWidth(q);
            q.setPixelSize(qMax(1, qRound(f.size * K)));
            q.setBold(f.bold); q.setItalic(f.italic); q.setUnderline(f.underline);
            q.setHintingPreference(QFont::PreferNoHinting);
            QTextCharFormat tf;
            if (plainScript(QStringView(text).mid(from))) {
                if (kid(pr, "w:kern").isNull() && !base.kern)  // Word không co cặp, nối chữ nếu chưa bật w:kern
                    q.setStyleStrategy(QFont::PreferNoShaping);
                else  // co cặp nhưng không nối chữ, để PDF chép và tìm được (xem editor.cpp)
                    q.setLetterSpacing(QFont::AbsoluteSpacing, 1.0 / 64);
            }
            tf.setFont(q);
            tf.setForeground(color.size() == 6 && QColor::isValidColorName("#" + color) ? QColor::fromString("#" + color)
                             : f.color && f.color != base.color ? QColor(f.color) : plain);
            // chữ tô kiểu mới (w14:textFill, kể cả chuyển sắc): lấy màu đầu tiên ghi thẳng, đè lên màu chữ mặc định của khung
            if (const QDomElement fill = kid(pr, "w14:textFill"); !fill.isNull())
                if (const auto rgb = fill.elementsByTagName("w14:srgbClr"); !rgb.isEmpty()) {
                    const QString v = "#" + rgb.at(0).toElement().attribute("w14:val");
                    if (QColor::isValidColorName(v)) tf.setForeground(QColor::fromString(v));
                }
            if (on("w:strike")) tf.setFontStrikeOut(true);
            if (on("w:caps") || (base.caps == 1 && kid(pr, "w:caps").isNull())) tf.setFontCapitalization(QFont::AllUppercase);
            else if (on("w:smallCaps") || (base.caps == 2 && kid(pr, "w:smallCaps").isNull())) tf.setFontCapitalization(QFont::SmallCaps);
            const QDomElement shd = kid(pr, "w:shd");
            if (const QRgb bg = shadeMix(shd.attribute("w:val"), shd.attribute("w:color"), shd.attribute("w:fill"))) tf.setBackground(QColor(bg));
            const QColor mark = markColor(val(kid(pr, "w:highlight")));
            if (mark.isValid()) tf.setBackground(mark);
            const QString vert = val(kid(pr, "w:vertAlign"));
            if (vert == "superscript") tf.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
            if (vert == "subscript") tf.setVerticalAlignment(QTextCharFormat::AlignSubScript);
            ranges.append({from, int(text.size()) - from, tf});
            if (!firstSet) { first = f; firstSet = true; }
        }
    }
    if (!firstSet) {  // đoạn trống: cao theo định dạng của dấu đoạn
        const QDomElement mark = kid(pPr, "w:rPr");
        if (const double sz = val(kid(mark, "w:sz")).toDouble() / 2; sz > 0) first.size = qBound(1.0, sz, 200.0);
        if (const QString font = runFont(kid(mark, "w:rFonts")); !font.isEmpty()) first.font = font;
    }
    QFont q(first.font);
    fitWidth(q);
    q.setPixelSize(qMax(1, qRound(first.size * K)));
    auto t = std::make_shared<QTextLayout>(text, q);
    QTextOption o;
    const QString jc = val(kid(kid(p, "w:pPr"), "w:jc"));
    o.setAlignment(jc == "center" || (jc.isEmpty() && styleAlign == 1) ? Qt::AlignHCenter
                   : jc == "right" || jc == "end" || (jc.isEmpty() && styleAlign == 2) ? Qt::AlignRight : Qt::AlignLeft);
    o.setWrapMode(noWrapText ? QTextOption::ManualWrap : QTextOption::WrapAtWordBoundaryOrAnywhere);
    o.setUseDesignMetrics(true);
    t->setTextOption(o);
    t->setFormats(ranges);
    double h = 0;
    t->beginLayout();
    for (;;) {
        QTextLine line = t->createLine();
        if (!line.isValid()) break;
        // dòng đầu thụt vào / treo ra theo w:ind (đoạn có số thì phần treo dành cho số)
        const double lead = t->lineCount() > 1 || !label.isEmpty() ? 0.0
            : qBound(-200.0, (ind.attribute("w:firstLine").toDouble() - ind.attribute("w:hanging").toDouble()) / 20, 300.0) * K;
        line.setLineWidth(qMax(10.0, width - left - right - lead));
        line.setPosition(QPointF(lead, h));
        int rule = styleRule;
        double exact = styleExact;
        if (spacing.hasAttribute("w:line")) {
            const QString r = spacing.attribute("w:lineRule", "auto");
            rule = r == "exact" ? 1 : r == "atLeast" ? 2 : 0;
            exact = spacing.attribute("w:line").toDouble() / 20;
        }
        const double natural = line.height() * factor;
        h += rule == 1 ? qBound(1.0, exact, 500.0) * K : rule == 2 ? qMax(line.height(), qMin(exact, 500.0) * K) : natural;
    }
    t->endLayout();
    const QVector<Box> pictures = inlinePictures(p);
    // đường kẻ trên, dưới của đoạn (w:pBdr), như tiêu đề trang bìa
    if (const QDomElement border = kid(kid(p, "w:pPr"), "w:pBdr"); !border.isNull())
        for (const char *side : {"w:top", "w:bottom"}) {
            const QDomElement e = kid(border, side);
            if (e.isNull() || val(e) == "nil" || val(e) == "none") continue;
            const QString rgb = e.attribute("w:color");
            const QColor ink = rgb.size() == 6 && QColor::isValidColorName("#" + rgb) ? QColor::fromString("#" + rgb) : QColor(Qt::black);
            const double thick = qBound(0.25, e.attribute("w:sz", "4").toDouble() / 8, 6.0) * K;
            const double gap = qBound(0.0, e.attribute("w:space", "1").toDouble(), 31.0) * K, long_ = qMax(1.0, width - left - right);
            Box rule;
            rule.w = long_;
            rule.asc = 0;
            rule.draw = [=](QPainter &g, QPointF at) { g.setPen(QPen(ink, thick)); g.drawLine(at, at + QPointF(long_, 0)); };
            out.append({nullptr, rule, x + left, y + before + (side[2] == 't' ? -gap : h + gap), true});
        }
    if (!label.isEmpty()) {
        auto mark = std::make_shared<QTextLayout>(label, q);
        QTextCharFormat tf = ranges.isEmpty() ? QTextCharFormat() : ranges.first().format;
        tf.clearBackground();
        tf.setFontUnderline(false);
        mark->setFormats({{0, int(label.size()), tf}});
        mark->beginLayout();
        QTextLine line = mark->createLine();
        if (line.isValid()) { line.setLineWidth(1e6); line.setPosition(QPointF(0, 0)); }
        mark->endLayout();
        out.append({mark, {}, x + qMax(0.0, left - listHanging * K), y + before, false});
    }
    if (pictures.isEmpty()) {
        out.append({t, {}, x + left, y + before, false});
        return before + h + after;
    }
    double wide = 0, tall = 0;
    for (const Box &b : pictures) wide += b.w, tall = qMax(tall, b.asc);
    // ảnh đứng trước chữ mà chiếm gần hết dòng (ảnh kèm chú thích): chữ xuống dưới ảnh
    bool lead = false;
    if (!text.trimmed().isEmpty() && t->lineCount() && wide + t->lineAt(0).naturalTextWidth() > width - left - right + K) {
        std::function<int(const QDomElement &)> firstOf = [&](const QDomElement &e) {  // 1 ảnh trước, 2 chữ trước
            for (auto c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
                if (c.tagName() == "w:drawing" || c.tagName() == "w:pict" || c.tagName() == "w:object" || c.tagName() == "mc:AlternateContent") return 1;
                if (c.tagName() == "w:t" && !c.text().trimmed().isEmpty()) return 2;
                if (c.tagName() == "w:pPr" || c.tagName() == "w:rPr") continue;
                if (const int in = firstOf(c)) return in;
            }
            return 0;
        };
        lead = firstOf(p) == 1;
    }
    if (text.trimmed().isEmpty()) h = 0;
    else out.append({t, {}, x + left, y + before + (lead ? tall : 0), false});
    const double room = qMax(0.0, width - left - right - wide);
    double at = x + left + (jc == "center" ? room / 2 : jc == "right" || jc == "end" ? room : 0);
    for (const Box &b : pictures) {
        out.append({nullptr, b, at, y + before + (lead ? 0 : h) + tall - b.asc, true});
        at += b.w;
    }
    return before + h + tall + after;
}

Box table(const QDomElement &tbl, const CharFmt &base, double avail, int depth) {
    if (depth > 8) return empty();
    QVector<double> grid;
    for (auto g = kid(kid(tbl, "w:tblGrid"), "w:gridCol"); !g.isNull() && grid.size() < 64; g = g.nextSiblingElement("w:gridCol"))
        grid << qBound(1.0, g.attribute("w:w").toDouble() / 20, 1600.0) * K;
    if (grid.isEmpty()) grid << avail;
    double total = 0;
    for (double w : grid) total += w;
    // Word giữ bề rộng cột đã ghi, lấn ra lề ô vài point cũng được; lấn nhiều hơn mới thu lại
    if (total > avail + 4 * K && total > 0) { for (double &w : grid) w *= avail / total; total = avail; }
    const QDomElement tblPr = kid(tbl, "w:tblPr");
    double padX = 5.4 * K;
    if (const QDomElement side = kid(kid(tblPr, "w:tblCellMar"), "w:left"); side.hasAttribute("w:w"))
        padX = qBound(0.0, side.attribute("w:w").toDouble() / 20, 100.0) * K;
    const QDomElement borders = kid(tblPr, "w:tblBorders");
    QVector<Cell> cells;
    QVector<double> rowH, minH;
    int r = 0;
    for (auto tr = kid(tbl, "w:tr"); !tr.isNull() && r < 500; tr = tr.nextSiblingElement("w:tr"), r++) {
        rowH << 0;
        const QDomElement th = kid(kid(tr, "w:trPr"), "w:trHeight");
        minH << qBound(0.0, val(th).toDouble() / 20, 1000.0) * K;
        int col = 0;
        for (auto tc = kid(tr, "w:tc"); !tc.isNull() && col < grid.size(); tc = tc.nextSiblingElement("w:tc")) {
            Cell c;
            c.row = r;
            c.col = col;
            const QDomElement pr = kid(tc, "w:tcPr");
            c.span = qBound(1, val(kid(pr, "w:gridSpan"), "1").toInt(), int(grid.size()) - col);
            const QDomElement vm = kid(pr, "w:vMerge");
            if (!vm.isNull()) c.vmerge = val(vm) == "restart" ? 1 : 2;
            const QDomElement shd = kid(pr, "w:shd");
            if (const QRgb bg = shadeMix(shd.attribute("w:val"), shd.attribute("w:color"), shd.attribute("w:fill"))) c.fill = QColor(bg);
            c.vAlign = val(kid(pr, "w:vAlign"));
            {  // viền từng cạnh: ô ghi riêng thắng, không thì theo viền ngoài / viền trong của bảng
                const QDomElement own = kid(pr, "w:tcBorders");
                const bool styled = !kid(tblPr, "w:tblStyle").isNull();
                const bool first = r == 0, last = tr.nextSiblingElement("w:tr").isNull(), west = col == 0, east = col + c.span >= grid.size();
                const char *names[4][3] = {{"w:top", first ? "w:top" : "w:insideH", nullptr},
                                           {"w:left", west ? "w:left" : "w:insideV", "w:start"},
                                           {"w:bottom", last ? "w:bottom" : "w:insideH", nullptr},
                                           {"w:right", east ? "w:right" : "w:insideV", "w:end"}};
                for (int s = 0; s < 4; s++) {
                    QDomElement e = kid(own, names[s][0]);
                    if (e.isNull() && names[s][2]) e = kid(own, names[s][2]);
                    if (e.isNull()) e = kid(borders, names[s][1]);
                    Edge &to = c.edge[s];
                    if (e.isNull()) { to.on = styled; to.w = 0.5 * K; continue; }
                    to.on = val(e) != "nil" && val(e) != "none";
                    const QString rgb = e.attribute("w:color");
                    if (rgb.size() == 6 && QColor::isValidColorName("#" + rgb)) to.color = QColor::fromString("#" + rgb);
                    to.w = qBound(0.25, e.attribute("w:sz", "4").toDouble() / 8, 6.0) * K;
                }
            }
            for (int k = 0; k < col; k++) c.x += grid[k];
            for (int k = col; k < col + c.span; k++) c.w += grid[k];
            double y = 0, gap = 0;
            double padL = padX, padR = padX;  // lề riêng của ô (w:tcMar) thắng lề chung của bảng
            {
                const QDomElement mar = kid(pr, "w:tcMar");
                QDomElement l = kid(mar, "w:left"), rt = kid(mar, "w:right");
                if (l.isNull()) l = kid(mar, "w:start");
                if (rt.isNull()) rt = kid(mar, "w:end");
                if (l.hasAttribute("w:w")) padL = qBound(0.0, l.attribute("w:w").toDouble() / 20, 100.0) * K;
                if (rt.hasAttribute("w:w")) padR = qBound(0.0, rt.attribute("w:w").toDouble() / 20, 100.0) * K;
            }
            const double inner = qMax(10.0, c.w - padL - padR) + 0.6 * K;  // Word cho chữ vừa khít lề vẫn nằm một dòng
            if (const QString way = val(kid(pr, "w:textDirection")); way == "btLr" || way == "tbRl" || way == "tbRlV") {
                c.turn = way == "btLr" ? -90 : 90;
                c.upright = tc;
            }
            for (auto e = tc.firstChildElement(); !e.isNull() && c.vmerge != 2 && !c.turn; e = e.nextSiblingElement()) {
                if (e.tagName() == "w:p") y += paragraph(e, base, inner, padL, y, c.pieces, &gap);
                else if (e.tagName() == "w:tbl") {
                    const Box t = table(e, base, inner, depth + 1);
                    c.pieces.append({nullptr, t, padL, y, true});
                    y += t.asc + t.desc;
                }
            }
            c.content = y + 1.5 * K;
            if (c.vmerge != 1) rowH[r] = qMax(rowH[r], c.content);
            col += c.span;
            cells << c;
        }
    }
    for (int i = 0; i < rowH.size(); i++) rowH[i] = qMax(rowH[i], qMax(minH[i], base.size * K * 1.2));
    // ô gộp dọc: kéo dài qua các hàng bên dưới
    for (Cell &c : cells) {
        if (c.vmerge == 2) continue;
        int last = c.row;
        while (c.vmerge == 1 && std::any_of(cells.begin(), cells.end(), [&](const Cell &o) { return o.row == last + 1 && o.col == c.col && o.vmerge == 2; })) last++;
        for (int k = c.row; k <= last; k++) c.h += rowH[k];
        if (c.content > c.h) { rowH[last] += c.content - c.h; c.h = c.content; }
    }
    double height = 0;
    QVector<double> top;
    for (double h : rowH) { top << height; height += h; }
    for (Cell &c : cells) {
        c.y = top[c.row];
        if (c.vmerge != 1) c.h = c.vmerge == 2 ? 0 : rowH[c.row];
        // ô chữ dọc: bề dài dòng là chiều cao ô, các dòng xếp theo bề ngang
        if (c.turn && c.vmerge != 2) c.content = flow(c.upright, base, qMax(10.0, c.h - 2 * K), c.pieces, depth + 1);
    }
    // bảng đặt giữa hoặc sát phải (w:jc, hoặc bảng nổi có tblpXSpec)
    QString place = kid(tblPr, "w:tblpPr").attribute("w:tblpXSpec");
    if (place.isEmpty()) place = val(kid(tblPr, "w:jc"));
    const double room = qMax(0.0, avail - total);
    const double shift = place == "center" ? room / 2 : place == "right" || place == "end" ? room : 0;
    for (Cell &c : cells) c.x += shift;
    Box b;
    b.w = total + shift;
    b.asc = height;
    b.breaks = top;
    for (const Cell &c : cells)
        if (c.h > 200)
            for (const Piece &p : c.pieces) {
                b.breaks << c.y + p.y;
                // hàng chỉ một ô: đoạn dài được cắt giữa hai dòng (cả bức thư nằm trong một đoạn ngắt bằng w:br)
                if (c.w < total - 1) continue;
                if (!p.isTable && p.text)
                    for (int i = 1; i < p.text->lineCount(); i++) b.breaks << c.y + p.y + p.text->lineAt(i).y();
                else if (p.isTable)
                    for (double at : std::as_const(p.table.breaks)) b.breaks << c.y + p.y + at;
            }
    std::sort(b.breaks.begin(), b.breaks.end());
    b.draw = [=](QPainter &g, QPointF at) {
        const QPointF o = at - QPointF(0, height);
        for (const Cell &c : cells) {
            if (c.vmerge == 2) continue;
            const QRectF rect(o.x() + c.x, o.y() + c.y, c.w, c.h);
            if (c.fill.isValid()) g.fillRect(rect, c.fill);
            const QLineF sides[4] = {{rect.topLeft(), rect.topRight()}, {rect.topLeft(), rect.bottomLeft()},
                                     {rect.bottomLeft(), rect.bottomRight()}, {rect.topRight(), rect.bottomRight()}};
            for (int s = 0; s < 4; s++)
                if (c.edge[s].on) {
                    g.setPen(QPen(c.edge[s].color, c.edge[s].w));
                    g.drawLine(sides[s]);
                }
            const double free = qMax(0.0, (c.turn ? c.w : c.h) - c.content);
            const double down = c.vAlign == "center" ? free / 2 : c.vAlign == "bottom" ? free : 0;
            if (c.turn) {
                g.save();
                g.translate(c.turn < 0 ? rect.bottomLeft() : rect.topRight());
                g.rotate(c.turn);
                g.setPen(Qt::black);
                for (const Piece &p : c.pieces)
                    if (!p.isTable) p.text->draw(&g, QPointF(K + p.x, p.y + down));
                g.restore();
                continue;
            }
            for (const Piece &p : c.pieces) {
                const QPointF to(rect.x() + p.x, rect.y() + p.y + down);
                if (p.isTable) p.table.draw(g, to + QPointF(0, p.table.asc));
                else { g.setPen(Qt::black); p.text->draw(&g, to); }
            }
        }
    };
    return b;
}

// Các đoạn và bảng xếp chồng trong một khung rộng width
double flow(const QDomElement &parent, const CharFmt &base, double width, QVector<Piece> &out, int depth) {
    double y = 0, gap = 0;
    for (auto e = parent.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
        if (e.tagName() != "w:p") gap = 0;
        if (e.tagName() == "w:p") y += paragraph(e, base, width, 0, y, out, &gap);
        else if (e.tagName() == "w:tbl") {
            const Box t = table(e, base, width, depth);
            out.append({nullptr, t, 0, y, true});
            y += t.asc + t.desc;
        } else if (e.tagName() == "w:sdt") {
            QVector<Piece> inner;
            const double h = flow(kid(e, "w:sdtContent"), base, width, inner, depth + 1);
            for (Piece p : inner) { p.y += y; out << p; }
            y += h;
        }
    }
    return y;
}
void paintPieces(QPainter &g, const QVector<Piece> &pieces, QPointF at) {
    for (const Piece &p : pieces) {
        const QPointF to = at + QPointF(p.x, p.y);
        if (p.isTable) p.table.draw(g, to + QPointF(0, p.table.asc));
        else p.text->draw(&g, to);
    }
}
bool textBoxImpl(QPainter &g, const QDomElement &root, const CharFmt &base, const QRectF &frame) {
    const auto content = root.elementsByTagName("w:txbxContent");
    if (content.isEmpty()) return false;
    const QDomNodeList bodies = root.elementsByTagName("wps:bodyPr");
    const QDomElement body = bodies.isEmpty() ? QDomElement() : bodies.at(0).toElement();
    // chữ dọc (vert, vert270): dàn trong khung đổi chiều rồi xoay quanh tâm
    const QString vert = body.attribute("vert");
    const int turn = vert == "vert" || vert == "eaVert" ? 90 : vert == "vert270" ? -90 : 0;
    const QRectF rect = turn ? QRectF(frame.center() - QPointF(frame.height(), frame.width()) / 2, frame.size().transposed()) : frame;
    auto inset = [&](const char *name, double fallback) {
        return body.hasAttribute(name) ? qBound(0.0, body.attribute(name).toDouble() / 12700, 200.0) * K : fallback * K;
    };
    double l = inset("lIns", 7.2), t = inset("tIns", 3.6), r = inset("rIns", 7.2), b = inset("bIns", 3.6);
    // lề ghi theo khung hình; chữ xoay thì đổi cạnh theo
    if (turn == 90) { const double was = l; l = t; t = r; r = b; b = was; }
    else if (turn == -90) { const double was = l; l = b; b = r; r = t; t = was; }
    QVector<Piece> pieces;
    boxCounts.clear();
    // WordArt có kiểu uốn chữ: Word kéo chữ cho đầy khung (trừ kiểu chạy theo cung, vòng)
    const QString warp = body.firstChildElement("a:prstTxWarp").attribute("prst");
    const bool stretch = !warp.isEmpty() && warp != "textNoShape" && !warp.startsWith("textArch") && !warp.startsWith("textCircle") &&
                         !warp.startsWith("textButton");
    noWrapText = stretch || body.attribute("wrap") == "none";
    const double h = flow(content.at(0).toElement(), base, qMax(10.0, rect.width() - l - r), pieces, 1);
    const bool loose = noWrapText;
    noWrapText = false;
    QString anchor = body.attribute("anchor", "t");
    if (body.isNull()) {  // hộp chữ kiểu cũ (VML): canh dọc ghi trong style của hình
        const QString look = root.parentNode().toElement().attribute("style");
        if (look.contains(QLatin1String("v-text-anchor:middle"))) anchor = "ctr";
        else if (look.contains(QLatin1String("v-text-anchor:bottom"))) anchor = "b";
    }
    const double free = rect.height() - t - b - h;
    const double down = anchor == "ctr" ? free / 2 : anchor == "b" ? free : 0;
    g.save();
    if (turn) {
        g.translate(frame.center());
        g.rotate(turn);
        g.translate(-frame.center());
    }
    const double slack = loose ? rect.width() * 0.2 : K;  // chữ không ngắt dòng được tràn nhẹ ra ngoài khung
    g.setClipRect(rect.adjusted(-slack, -K, slack, K), Qt::IntersectClip);
    g.setPen(base.color ? QColor(base.color) : QColor(Qt::black));
    QRectF ink;
    if (stretch)
        for (const Piece &pc : std::as_const(pieces))
            for (int i = 0; !pc.isTable && i < pc.text->lineCount(); i++) {
                const QTextLine line = pc.text->lineAt(i);
                if (line.naturalTextWidth() > 0) ink |= line.naturalTextRect().translated(pc.x, pc.y);
            }
    if (ink.width() > 1 && ink.height() > 1) {
        const QRectF into = rect.adjusted(l, t, -r, -b);
        g.translate(into.topLeft());
        g.scale(into.width() / ink.width(), into.height() / ink.height());
        paintPieces(g, pieces, -ink.topLeft());
    } else paintPieces(g, pieces, rect.topLeft() + QPointF(l, t + qMax(0.0, down)));
    g.restore();
    return true;
}
// Ảnh hoặc hộp chữ nằm giữa dòng (trong ô bảng, hoặc lẫn với chữ)
// Hình kiểu cũ (VML): công thức Equation/MathType, đối tượng OLE, ảnh trong w:pict
std::shared_ptr<Box> vmlPicture(const QDomElement &run, const ImageSource &images) {
    const auto datas = run.elementsByTagName("v:imagedata");
    if (datas.isEmpty() || !images) return nullptr;
    const QDomElement data = datas.at(0).toElement(), shape = data.parentNode().toElement();
    // ảnh nằm trong nhóm hình / khung vẽ: kích thước tính theo đơn vị của nhóm, để hàm vẽ nhóm lo
    for (QDomNode n = shape.parentNode(); !n.isNull() && n != run; n = n.parentNode())
        if (n.toElement().tagName() == QLatin1String("v:group")) return nullptr;
    const QImage img = images(data.attribute("r:id", data.attribute("o:relid")));
    if (img.isNull()) return nullptr;
    auto length = [](const QString &style, const char *name, double fallback) {
        static const QRegularExpression re("(?:^|;)\\s*(width|height)\\s*:\\s*([0-9.]+)\\s*(pt|in|cm|mm|px|pc)?");
        for (auto it = re.globalMatch(style); it.hasNext();) {
            const auto m = it.next();
            if (m.captured(1) != QLatin1String(name)) continue;
            const double v = m.captured(2).toDouble();
            const QString u = m.captured(3);
            return u == "in" ? v * 72 : u == "cm" ? v * 28.3465 : u == "mm" ? v * 2.83465 : u == "px" ? v * 0.75 : u == "pc" ? v * 12 : u.isEmpty() ? v / 12700 : v;
        }
        return fallback;
    };
    const QString style = shape.attribute("style");
    const double w = qBound(1.0, length(style, "width", img.width() * 72.0 / 288), 2000.0) * K;
    const double h = qBound(1.0, length(style, "height", img.height() * 72.0 / 288), 2000.0) * K;
    // w:position: hạ công thức xuống so với dòng chữ (đơn vị nửa điểm)
    const auto pos = run.elementsByTagName("w:position");
    const double low = pos.isEmpty() ? 0 : qBound(-h, -pos.at(0).toElement().attribute("w:val").toDouble() / 2 * K, h);
    auto box = std::make_shared<Box>();
    box->w = w;
    box->asc = h - low;
    box->desc = low;
    box->draw = [img, w, h, low](QPainter &g, QPointF at) {
        g.save();
        g.setRenderHint(QPainter::SmoothPixmapTransform);
        g.drawImage(QRectF(at.x(), at.y() - h + low, w, h), img);
        g.restore();
    };
    return box;
}

// Hình VML giữa dòng hoặc trong ô bảng
std::shared_ptr<Box> vmlShape(const QDomElement &run, const CharFmt &base, const ImageSource &images) {
    auto picts = run.elementsByTagName("w:pict");
    if (picts.isEmpty()) picts = run.elementsByTagName("w:object");
    if (picts.isEmpty()) return nullptr;
    const QDomElement pict = picts.at(0).toElement();
    VmlBox at;
    if (!vmlBox(pict, at)) return nullptr;
    auto keep = std::make_shared<QDomDocument>(run.ownerDocument());
    auto box = std::make_shared<Box>();
    const double w = at.w * K, h = at.h * K;
    box->w = w;
    box->asc = h;
    GraphicSource src;
    src.theme = boxTheme;
    src.image = images;
    src.base = base;
    if (boxStyles) src.styles = *boxStyles;
    box->draw = [keep, pict, src, w, h](QPainter &g, QPointF p) { drawVml(g, pict, QRectF(p.x(), p.y() - h, w, h), src); };
    return box;
}

std::shared_ptr<Box> picture(const QDomElement &run, const CharFmt &base, const ImageSource &images) {
    if (auto v = vmlPicture(run, images)) return v;
    const auto ext = run.elementsByTagName("wp:extent");
    if (ext.isEmpty()) return vmlShape(run, base, images);
    const double w = qBound(1.0, ext.at(0).toElement().attribute("cx").toDouble() / 12700, 2000.0) * K;
    const double h = qBound(1.0, ext.at(0).toElement().attribute("cy").toDouble() / 12700, 2000.0) * K;
    auto box = std::make_shared<Box>();
    box->w = w;
    box->asc = h;
    // nhóm hình, khung vẽ, hình khối trong dòng: vẽ từ XML
    const bool shapes = !run.elementsByTagName("wps:wsp").isEmpty() || !run.elementsByTagName("wpg:wgp").isEmpty() ||
                        !run.elementsByTagName("wpc:wpc").isEmpty();
    if (shapes) {
        const auto drawings = run.elementsByTagName("w:drawing");
        if (!drawings.isEmpty()) {
            const QDomElement drawing = drawings.at(0).toElement();
            if (canDrawGraphic(drawing)) {
                auto keep = std::make_shared<QDomDocument>(run.ownerDocument());
                GraphicSource src;
                src.theme = boxTheme;
                src.image = images;
                src.base = base;
                if (boxStyles) src.styles = *boxStyles;
                // hình đơn lẻ: drawGraphic chỉ giữ lật, góc xoay phải áp ở đây (nhóm hình tự xoay từng phần)
                double turn = 0;
                const auto wsps = drawing.elementsByTagName("wps:wsp");
                if (wsps.size() == 1 && drawing.elementsByTagName("wpg:wgp").isEmpty() && drawing.elementsByTagName("wpc:wpc").isEmpty()) {
                    const QDomElement spPr = wsps.at(0).toElement().firstChildElement("wps:spPr");
                    turn = std::fmod(spPr.firstChildElement("a:xfrm").attribute("rot").toDouble() / 60000, 360.0);
                }
                box->draw = [keep, drawing, src, w, h, turn](QPainter &g, QPointF at) {
                    GraphicSource s = src;
                    const QRectF r(at.x(), at.y() - h, w, h);
                    g.save();
                    if (turn != 0) {
                        g.translate(r.center());
                        g.rotate(turn);
                        g.translate(-r.center());
                    }
                    drawGraphic(g, drawing, r, s);
                    g.restore();
                };
                return box;
            }
        }
    }
    const auto blips = run.elementsByTagName("a:blip");
    const auto charts = run.elementsByTagName("c:chart");
    const auto smart = run.elementsByTagName("dgm:relIds");
    if (!blips.isEmpty() || !charts.isEmpty() || !smart.isEmpty()) {
        const QImage img = !images ? QImage()
                           : !charts.isEmpty() ? images(charts.at(0).toElement().attribute("r:id"))
                           : !smart.isEmpty() ? images(smart.at(0).toElement().attribute("r:dm"))
                                               : images(blips.at(0).toElement().attribute("r:embed"));
        if (img.isNull()) {
            if (smart.isEmpty()) return nullptr;
            box->draw = [](QPainter &, QPointF) {};  // SmartArt không có hình vẽ sẵn: vẫn chiếm đúng khổ như Word
            return box;
        }
        const QString vector = !charts.isEmpty() ? charts.at(0).toElement().attribute("r:id")
                             : !smart.isEmpty() ? smart.at(0).toElement().attribute("r:dm") : QString();
        const VectorSource paint = vector.isEmpty() || !boxVectors ? VectorSource() : *boxVectors;
        box->draw = [img, w, h, paint, vector](QPainter &g, QPointF at) {
            g.save();
            g.setRenderHint(QPainter::SmoothPixmapTransform);
            bool done = false;
            if (paint) {
                g.save();
                g.translate(at.x(), at.y() - h);
                g.scale(K, K);
                done = paint(g, vector, QSizeF(w / K, h / K));
                g.restore();
            }
            if (!done) g.drawImage(QRectF(at.x(), at.y() - h, w, h), img);
            g.restore();
        };
        return box;
    }
    if (run.elementsByTagName("w:txbxContent").isEmpty()) return nullptr;
    auto keep = std::make_shared<QDomDocument>(run.ownerDocument());
    const QDomElement copy = run;
    box->draw = [keep, copy, base, w, h](QPainter &g, QPointF at) {
        const QRectF r(at.x(), at.y() - h, w, h);
        g.save();
        g.setPen(QPen(QColor(120, 120, 120), 0.5 * K));
        g.setBrush(Qt::NoBrush);
        g.drawRect(r);
        g.restore();
        textBoxImpl(g, copy, base, r);
    };
    return box;
}

QDomElement rootOf(const QString &xml, QDomDocument &doc) {
    if (!parseKeepingSpaces(doc, "<x>" + xml + "</x>")) return {};
    return doc.documentElement().firstChildElement();
}
}  // namespace

bool isEmbed(const QString &raw) {
    return raw.startsWith("<m:oMath") || (raw.startsWith("</w:p>") && raw.contains("<w:tbl>")) ||
           (raw.startsWith("<w:r") && raw.contains("<w:drawing") && (raw.contains("<a:blip") || raw.contains("<wps:wsp") || raw.contains("<w:txbxContent") || raw.contains("<c:chart ") || raw.contains("<dgm:relIds"))) ||
           (raw.startsWith("<w:r") && raw.contains("<v:imagedata") && (raw.contains("<w:object") || raw.contains("<w:pict"))) ||
           (raw.startsWith("<w:r") && raw.contains("<w:pict") && (raw.contains("<v:textbox") || raw.contains("<v:shape ") || raw.contains("<v:rect") ||
            raw.contains("<v:oval") || raw.contains("<v:line") || raw.contains("<v:group") || raw.contains("<v:roundrect")));
}

bool drawTextBox(QPainter &g, const QString &origRun, const CharFmt &base, const QRectF &rect, const QHash<QString, StyleDef> *styles) {
    if (origRun.size() > 500000 || !origRun.contains("<w:txbxContent")) return false;
    struct Scope {
        Scope(const QHash<QString, StyleDef> *s) { boxStyles = s; }
        ~Scope() { boxStyles = nullptr; }
    } scope(styles);
    QDomDocument doc;
    const QDomElement e = rootOf(origRun, doc);
    CharFmt plain = base;
    plain.bold = plain.italic = plain.underline = false;
    return !e.isNull() && textBoxImpl(g, e, plain, rect);
}

// Chiều cao (đơn vị dàn trang) mà hộp chữ "tự giãn theo chữ" (a:spAutoFit) cần ở bề rộng này; 0 nếu hộp cao cố định.
double textBoxFitHeight(const QString &origRun, const CharFmt &base, double width, const QHash<QString, StyleDef> *styles) {
    if (origRun.size() > 500000 || !origRun.contains("<a:spAutoFit") || !origRun.contains("<w:txbxContent")) return 0;
    static QHash<QString, double> seen;
    const QString key = QString::number(qHash(origRun)) + ':' + QString::number(origRun.size()) + ':' + QString::number(qRound(width));
    if (const auto it = seen.constFind(key); it != seen.constEnd()) return *it;
    if (seen.size() > 2000) seen.clear();
    struct Scope {
        Scope(const QHash<QString, StyleDef> *s) { boxStyles = s; }
        ~Scope() { boxStyles = nullptr; }
    } scope(styles);
    QDomDocument doc;
    const QDomElement root = rootOf(origRun, doc);
    double need = 0;
    const auto content = root.elementsByTagName("w:txbxContent");
    const QDomNodeList bodies = root.elementsByTagName("wps:bodyPr");
    const QDomElement body = bodies.isEmpty() ? QDomElement() : bodies.at(0).toElement();
    if (!content.isEmpty() && body.attribute("wrap") != "none" && body.attribute("vert", "horz") == "horz" &&
        !body.firstChildElement("a:spAutoFit").isNull()) {
        auto inset = [&](const char *name, double fallback) {
            return body.hasAttribute(name) ? qBound(0.0, body.attribute(name).toDouble() / 12700, 200.0) * K : fallback * K;
        };
        CharFmt plain = base;
        plain.bold = plain.italic = plain.underline = false;
        QVector<Piece> pieces;
        boxCounts.clear();
        need = flow(content.at(0).toElement(), plain, qMax(10.0, width - inset("lIns", 7.2) - inset("rIns", 7.2)), pieces, 1) +
               inset("tIns", 3.6) + inset("bIns", 3.6);
    }
    seen.insert(key, need);
    return need;
}

double textBoxFitWidth(const QString &origRun, const CharFmt &base, double height, const QHash<QString, StyleDef> *styles) {
    if (origRun.size() > 500000 || !origRun.contains("<a:spAutoFit") || !origRun.contains("<w:txbxContent") ||
        (!origRun.contains("wrap=\"none\"") && !origRun.contains("vert=\"vert") && !origRun.contains("vert=\"eaVert\""))) return 0;
    static QHash<QString, double> seen;
    const QString key = QString::number(qHash(origRun)) + ':' + QString::number(origRun.size()) + ':' + QString::number(qRound(height));
    if (const auto it = seen.constFind(key); it != seen.constEnd()) return *it;
    if (seen.size() > 2000) seen.clear();
    struct Scope {
        Scope(const QHash<QString, StyleDef> *s) { boxStyles = s; }
        ~Scope() { boxStyles = nullptr; }
    } scope(styles);
    QDomDocument doc;
    const QDomElement root = rootOf(origRun, doc);
    double need = 0;
    const auto content = root.elementsByTagName("w:txbxContent");
    const QDomNodeList bodies = root.elementsByTagName("wps:bodyPr");
    const QDomElement body = bodies.isEmpty() ? QDomElement() : bodies.at(0).toElement();
    const QString vert = body.attribute("vert", "horz");
    const bool upright = vert == "vert" || vert == "vert270" || vert == "eaVert", none = body.attribute("wrap") == "none";
    if (!content.isEmpty() && (upright || (vert == "horz" && none)) && !body.firstChildElement("a:spAutoFit").isNull()) {
        auto inset = [&](const char *name, double fallback) {
            return body.hasAttribute(name) ? qBound(0.0, body.attribute(name).toDouble() / 12700, 200.0) * K : fallback * K;
        };
        CharFmt plain = base;
        plain.bold = plain.italic = plain.underline = false;
        QVector<Piece> pieces;
        boxCounts.clear();
        const bool was = noWrapText;
        noWrapText = none;
        const double room = !upright || none ? 4000.0 * K : qMax(10.0, height - inset("tIns", 3.6) - inset("bIns", 3.6));
        const double down = flow(content.at(0).toElement(), plain, room, pieces, 1);
        noWrapText = was;
        double text = upright ? down : 0;
        for (const Piece &p : std::as_const(pieces))
            for (int i = 0; !upright && p.text && i < p.text->lineCount(); i++) text = qMax(text, p.x + p.text->lineAt(i).naturalTextWidth());
        if (text > 0) need = text + inset("lIns", 7.2) + inset("rIns", 7.2);
    }
    seen.insert(key, need);
    return need;
}

void setFieldPage(int page, int total, const QString &label) { fieldPage = page; fieldTotal = total; fieldLabel = label; }

void setBoxTheme(const QByteArray &theme) { boxTheme = theme; }

const QHash<QString, ListDef> *setBoxLists(const QHash<QString, ListDef> *lists) {
    const auto old = boxLists;
    boxLists = lists;
    return old;
}

std::shared_ptr<Embed> makeEmbed(const QString &raw, const CharFmt &base, double avail, const ImageSource &images, const VectorSource &vectors,
                                 const QHash<QString, StyleDef> *styles) {
    struct Scope {
        Scope(const VectorSource *v, const QHash<QString, StyleDef> *s) { boxVectors = v; boxStyles = s; }
        ~Scope() { boxVectors = nullptr; boxStyles = nullptr; inTable = false; }
    } scope(&vectors, styles);
    if (raw.size() > 2000000 || !isEmbed(raw)) return nullptr;
    QDomDocument doc;
    Box b;
    if (raw.startsWith("<w:r")) {
        const QDomElement e = rootOf(raw, doc);
        const auto made = e.isNull() ? nullptr : picture(e, base, images);
        if (!made) return nullptr;
        b = *made;
    } else if (raw.startsWith("<m:oMath")) {
        const QDomElement e = rootOf(raw, doc);
        if (e.isNull()) return nullptr;
        MathStyle st;
        st.size = base.size;
        // cỡ chữ ghi trên đoạn toán đầu tiên
        const auto sz = e.elementsByTagName("w:sz");
        if (!sz.isEmpty() && val(sz.at(0).toElement()).toDouble() > 0) st.size = qBound(4.0, val(sz.at(0).toElement()).toDouble() / 2, 100.0);
        if (e.tagName() == "m:oMathPara") {
            QVector<QVector<Box>> rows;
            for (auto m = kid(e, "m:oMath"); !m.isNull(); m = m.nextSiblingElement("m:oMath")) rows << QVector<Box>{math(m, st, 0)};
            b = rows.size() == 1 ? rows[0][0] : grid(rows, st, true);
        } else b = math(e, st, 0);
        b.asc += st.em() * 0.08;
        b.desc += st.em() * 0.08;
    } else {
        const int from = raw.indexOf("<w:tbl>"), to = raw.lastIndexOf("</w:tbl>");
        if (from < 0 || to < from) return nullptr;
        const QDomElement e = rootOf(raw.mid(from, to + 8 - from), doc);
        if (e.isNull()) return nullptr;
        CharFmt cell = base;
        cell.italic = cell.bold = cell.underline = false;
        inTable = true;
        b = table(e, cell, avail, 0);
    }
    // hình nổi không bọc chữ (đặt theo toạ độ) không chiếm chỗ trong dòng: ô hẹp cũng giữ nguyên cỡ
    const bool floating = raw.startsWith("<w:r") && raw.contains("<wp:anchor") && raw.contains("<wp:wrapNone") && raw.count("<wp:posOffset>") >= 2;
    if (!floating && b.w > avail + (inTable ? 4 * K : 0) && b.w > 0) {  // quá rộng: thu lại cho vừa dòng
        const double k = avail / b.w;
        const Box in = b;
        b.w = avail; b.asc = in.asc * k; b.desc = in.desc * k;
        for (double &at : b.breaks) at *= k;
        b.draw = [in, k](QPainter &g, QPointF at) {
            g.save();
            g.translate(at);
            g.scale(k, k);
            in.draw(g, {0, 0});
            g.restore();
        };
    }
    auto out = std::make_shared<Embed>(b);
    // hình VML đặt tự do (position:absolute), không bao chữ: không chiếm chỗ trong dòng, trong ô
    if (raw.startsWith("<w:r") && raw.contains("<w:pict") && !raw.contains("<wp:anchor") && raw.contains("position:absolute") && !raw.contains("<v:group") &&
        (!raw.contains("<w10:wrap") || !raw.contains("<w10:wrap type=") || raw.contains("<w10:wrap type=\"none\""))) {
        static const QRegularExpression tag("<v:(?:line|rect|roundrect|oval|shape)\\s[^>]*>");
        const QString shape = tag.match(raw).captured(0);
        auto attr = [&](const QString &name) { return shape.section(' ' + name + "=\"", 1, 1).section('"', 0, 0); };
        const QString style = attr("style");
        auto css = [&](const QString &name) {
            for (const QString &part : style.split(';'))
                if (part.section(':', 0, 0).trimmed() == name) return part.section(':', 1).trimmed();
            return QString();
        };
        auto length = [](const QString &v, bool *ok) {
            static const QRegularExpression num("^(-?[0-9]*\\.?[0-9]+)(pt|in|cm|mm|px)?$");
            const auto m = num.match(v.trimmed());
            *ok = m.hasMatch();
            const QString u = m.captured(2);
            return m.captured(1).toDouble() * (u == "in" ? 72 : u == "cm" ? 28.35 : u == "mm" ? 2.835 : u == "px" ? 0.75 : 1);
        };
        const bool isLine = shape.startsWith("<v:line");
        bool okx = false, oky = false;
        const double x = length(isLine ? attr("from").section(',', 0, 0) : css("margin-left"), &okx);
        const double y = length(isLine ? attr("from").section(',', 1, 1) : css("margin-top"), &oky);
        const QString align = css("mso-position-horizontal"), valign = css("mso-position-vertical");
        if (style.contains("position:absolute") && okx && oky && (align.isEmpty() || align == "absolute") && (valign.isEmpty() || valign == "absolute")) {
            auto rel = [](const QString &r) { return r == "page" ? 3 : r == "margin" ? 2 : 1; };
            out->hRel = rel(css("mso-position-horizontal-relative"));
            out->vRel = rel(css("mso-position-vertical-relative"));
            out->fx = qBound(-3000.0, x, 3000.0) * K;
            out->fy = qBound(-3000.0, y, 3000.0) * K;
            out->fh = out->asc + out->desc;
            out->w = out->asc = out->desc = 0;
            out->behind = css("z-index").startsWith('-');
        }
    }
    if (raw.startsWith("<w:r") && raw.contains("<wp:anchor")) {
        const auto anchors = doc.elementsByTagName("wp:anchor");
        const QDomElement a = anchors.isEmpty() ? QDomElement() : anchors.at(0).toElement();
        const QDomElement h = kid(a, "wp:positionH"), v = kid(a, "wp:positionV");
        const QDomElement hx = kid(h, "wp:posOffset"), vy = kid(v, "wp:posOffset");
        auto rel = [](const QString &r) {
            return r == "page" || r == "leftMargin" || r == "topMargin" ? 3 : r == "margin" ? 2
                   : r == "column" || r == "character" || r == "paragraph" || r == "line" ? 1 : 0;
        };
        const int hr = rel(h.attribute("relativeFrom")), vr = rel(v.attribute("relativeFrom"));
        if (!kid(a, "wp:wrapNone").isNull() && !hx.isNull() && !vy.isNull() && hr && vr) {
            out->hRel = hr; out->vRel = vr;
            out->fx = qBound(-3000.0, hx.text().toDouble() / 12700, 3000.0) * K;
            out->fy = qBound(-3000.0, vy.text().toDouble() / 12700, 3000.0) * K;
            out->fh = out->asc + out->desc;
            out->w = out->asc = out->desc = 0;
            const QString behind = a.attribute("behindDoc");
            out->behind = behind == "1" || behind == "true";
        }
    }
    return out;
}

QImage cropped(const QImage &img, const QDomElement &srcRect) {
    auto part = [&](const char *side) { return qBound(-1.0, srcRect.attribute(side).toDouble() / 100000, 0.95); };
    const double l = part("l"), t = part("t"), r = part("r"), b = part("b");
    if (l == 0 && t == 0 && r == 0 && b == 0) return img;
    const QRect keep(qRound(img.width() * l), qRound(img.height() * t),
                     qRound(img.width() * (1 - l - r)), qRound(img.height() * (1 - t - b)));
    if (keep.width() < 1 || keep.height() < 1 || keep.width() > 16384 || keep.height() > 16384) return img;
    return img.copy(keep);  // cắt âm (nới rộng) để trống trong suốt
}

bool textBoxIn(QPainter &g, const QDomElement &shape, const CharFmt &base, const QRectF &rect, const ImageSource *images,
               const QHash<QString, StyleDef> *styles) {
    boxImages = images;
    boxStyles = styles;
    const bool done = textBoxImpl(g, shape, base, rect);
    boxImages = nullptr;
    boxStyles = nullptr;
    return done;
}
