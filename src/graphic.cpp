#include "graphic.h"
#include "chart.h"
#include "embed.h"
#include "geom.h"
#include "xmlparse.h"
#include <QDomDocument>
#include <QRegularExpression>
#include <QHash>
#include <cmath>

namespace {
QDomElement kid(const QDomElement &e, const char *tag) { return e.firstChildElement(QLatin1String(tag)); }

QColor colorIn(const QByteArray &theme, const QDomElement &holder) { return drawingColor(theme, holder); }
// phần tử màu đứng trần (a:schemeClr, a:srgbClr...) -> màu
QColor colorOf(const QByteArray &theme, const QDomElement &color) {
    if (color.isNull()) return {};
    QDomDocument tmp;
    QDomElement holder = tmp.createElement("h"), solid = tmp.createElement("a:solidFill");
    solid.appendChild(tmp.importNode(color, true));
    holder.appendChild(solid);
    return colorIn(theme, holder);
}
QColor withAlpha(QColor c, const QDomElement &colorElement) {
    const QDomElement a = kid(colorElement, "a:alpha");
    if (c.isValid() && !a.isNull()) c.setAlphaF(qBound(0.0, a.attribute("val").toDouble() / 100000, 1.0));
    return c;
}
QColor shade(const QColor &c, int mode) {
    if (mode == 2) return c.lighter(160);
    if (mode == 3) return c.lighter(130);
    if (mode == 4) return c.darker(160);
    if (mode == 5) return c.darker(125);
    return c;
}

struct Box {  // khung của một phần tử, đã đổi sang đơn vị dàn trang
    QRectF r;
    double rot = 0;
    bool flipH = false, flipV = false;
    double emuW = 1, emuH = 1;
};
struct Ctx {
    const GraphicSource &src;
    QPainter &g;
    int depth = 0, count = 0;
};

// Kiểu tô của spPr; không ghi thì lấy theo wps:style
QBrush fillBrush(Ctx &c, const QDomElement &spPr, const QDomElement &style, const QRectF &r, const QBrush &group) {
    const QByteArray &theme = c.src.theme;
    if (!kid(spPr, "a:noFill").isNull()) return Qt::NoBrush;
    if (const QDomElement s = kid(spPr, "a:solidFill"); !s.isNull()) {
        const QColor col = withAlpha(colorIn(theme, spPr), s.firstChildElement());
        return col.isValid() ? QBrush(col) : QBrush(Qt::NoBrush);
    }
    if (const QDomElement gf = kid(spPr, "a:gradFill"); !gf.isNull()) {
        const double ang = kid(gf, "a:lin").attribute("ang", "5400000").toDouble() / 60000 * M_PI / 180;
        const QPointF d(std::cos(ang) * r.width() / 2, std::sin(ang) * r.height() / 2);
        QLinearGradient grad(r.center() - d, r.center() + d);
        int n = 0;
        for (auto gs = kid(gf, "a:gsLst").firstChildElement(); !gs.isNull() && n < 32; gs = gs.nextSiblingElement()) {
            const QColor col = withAlpha(colorOf(theme, gs.firstChildElement()), gs.firstChildElement());
            if (col.isValid()) { grad.setColorAt(qBound(0.0, gs.attribute("pos").toDouble() / 100000, 1.0), col); n++; }
        }
        return n ? QBrush(grad) : QBrush(Qt::NoBrush);
    }
    if (const QDomElement bf = kid(spPr, "a:blipFill"); !bf.isNull()) {
        const QImage img = c.src.image ? c.src.image(kid(bf, "a:blip").attribute("r:embed")) : QImage();
        if (img.isNull()) return Qt::NoBrush;
        QBrush b(img);
        QTransform t;
        t.translate(r.left(), r.top());
        t.scale(r.width() / img.width(), r.height() / img.height());
        b.setTransform(t);
        return b;
    }
    if (const QDomElement pf = kid(spPr, "a:pattFill"); !pf.isNull()) {
        const QColor fg = colorOf(theme, kid(pf, "a:fgClr").firstChildElement()), bg = colorOf(theme, kid(pf, "a:bgClr").firstChildElement());
        if (fg.isValid() && bg.isValid()) return QBrush(QColor((fg.red() + bg.red()) / 2, (fg.green() + bg.green()) / 2, (fg.blue() + bg.blue()) / 2));
        return fg.isValid() ? QBrush(fg) : QBrush(Qt::NoBrush);
    }
    if (!kid(spPr, "a:grpFill").isNull()) return group;
    const QDomElement ref = kid(style, "a:fillRef");
    if (ref.isNull() || ref.attribute("idx", "1") == "0") return Qt::NoBrush;
    const QColor col = colorOf(theme, ref.firstChildElement());
    return col.isValid() ? QBrush(col) : QBrush(Qt::NoBrush);
}

QPen linePen(Ctx &c, const QDomElement &spPr, const QDomElement &style) {
    const QByteArray &theme = c.src.theme;
    const QDomElement ln = kid(spPr, "a:ln"), ref = kid(style, "a:lnRef");
    if (!kid(ln, "a:noFill").isNull()) return Qt::NoPen;
    QColor col;
    if (!kid(ln, "a:solidFill").isNull() || !kid(ln, "a:gradFill").isNull())
        col = withAlpha(colorIn(theme, ln), kid(ln, "a:solidFill").firstChildElement());
    else if (!ref.isNull() && ref.attribute("idx", "1") != "0") col = colorOf(theme, ref.firstChildElement());
    if (!col.isValid()) return Qt::NoPen;
    const int idx = ref.attribute("idx", "1").toInt();
    double emu = ln.hasAttribute("w") ? ln.attribute("w").toDouble() : idx >= 3 ? 19050 : idx == 2 ? 12700 : 9525;
    QPen pen(col, qBound(0.25, emu / 12700, 100.0) * K, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin);
    const QString dash = kid(ln, "a:prstDash").attribute("val");
    if (dash == "dot" || dash == "sysDot") pen.setDashPattern({1, 2});
    else if (dash == "dash" || dash == "sysDash") pen.setDashPattern({3, 2});
    else if (dash == "lgDash") pen.setDashPattern({6, 3});
    else if (dash.endsWith("ashDot")) pen.setDashPattern({4, 2, 1, 2});
    else if (dash.endsWith("ashDotDot")) pen.setDashPattern({4, 2, 1, 2, 1, 2});
    return pen;
}

// đầu mũi tên ở cuối đoạn từ `from` tới `tip`
void arrowHead(QPainter &g, const QDomElement &end, const QPen &pen, QPointF from, QPointF tip) {
    const QString type = end.attribute("type");
    if (type.isEmpty() || type == "none") return;
    const QLineF line(from, tip);
    if (line.length() < 0.1) return;
    auto scale = [](const QString &s) { return s == "sm" ? 2.0 : s == "lg" ? 5.0 : 3.0; };
    const double w = qMax(pen.widthF(), 2.0 * K);
    const double len = w * scale(end.attribute("len", "med")), half = w * scale(end.attribute("w", "med")) / 2;
    const QPointF u = (tip - from) / line.length(), n(-u.y(), u.x()), base = tip - u * len;
    g.save();
    g.setPen(Qt::NoPen);
    g.setBrush(pen.color());
    if (type == "oval") g.drawEllipse(tip, half, half);
    else if (type == "diamond") g.drawPolygon(QPolygonF({tip + u * len / 2, tip + n * half, tip - u * len / 2, tip - n * half}));
    else if (type == "arrow") {
        g.setPen(QPen(pen.color(), pen.widthF()));
        g.setBrush(Qt::NoBrush);
        g.drawPolyline(QPolygonF({base + n * half, tip, base - n * half}));
    } else if (type == "stealth") g.drawPolygon(QPolygonF({tip, base + n * half, tip - u * len * 0.6, base - n * half}));
    else g.drawPolygon(QPolygonF({tip, base + n * half, base - n * half}));
    g.restore();
}

// khung của con trong nhóm: toạ độ con (off/ext) đổi qua chOff/chExt của nhóm
struct Space {
    QPointF origin;             // vị trí trên trang của điểm (ox, oy)
    double ox = 0, oy = 0;      // chOff
    double sx = 1, sy = 1;      // đơn vị dàn trang trên mỗi EMU của con
};
Box boxOf(const QDomElement &xfrm, const Space &s, const QRectF &fallback) {
    Box b;
    const QDomElement off = kid(xfrm, "a:off"), ext = kid(xfrm, "a:ext");
    if (off.isNull() || ext.isNull()) {
        b.r = fallback;
        b.emuW = qMax(1.0, fallback.width() / s.sx);
        b.emuH = qMax(1.0, fallback.height() / s.sy);
        return b;
    }
    const double x = off.attribute("x").toDouble(), y = off.attribute("y").toDouble();
    const double w = ext.attribute("cx").toDouble(), h = ext.attribute("cy").toDouble();
    b.r = QRectF(s.origin.x() + (x - s.ox) * s.sx, s.origin.y() + (y - s.oy) * s.sy, w * s.sx, h * s.sy);
    b.rot = std::fmod(xfrm.attribute("rot").toDouble() / 60000, 360.0);
    b.flipH = xfrm.attribute("flipH") == "1" || xfrm.attribute("flipH") == "true";
    b.flipV = xfrm.attribute("flipV") == "1" || xfrm.attribute("flipV") == "true";
    // cỡ thật (EMU) để tính hình: theo cỡ hiển thị, không theo đơn vị riêng của nhóm
    b.emuW = qMax(1.0, b.r.width() / K * 12700);
    b.emuH = qMax(1.0, b.r.height() / K * 12700);
    return b;
}
void orient(QPainter &g, const Box &b, bool flips) {
    const QPointF c = b.r.center();
    g.translate(c);
    if (b.rot) g.rotate(b.rot);
    if (flips && (b.flipH || b.flipV)) g.scale(b.flipH ? -1 : 1, b.flipV ? -1 : 1);
    g.translate(-c);
}

void shape(Ctx &c, const QDomElement &wsp, const Box &b, const QBrush &groupFill) {
    QPainter &g = c.g;
    const QDomElement spPr = kid(wsp, "wps:spPr"), style = kid(wsp, "wps:style");
    QRectF textRect;
    const QVector<GeomPath> paths = shapeGeometry(spPr, b.emuW, b.emuH, b.r, &textRect);
    const QBrush brush = fillBrush(c, spPr, style, b.r, groupFill);
    const QPen pen = linePen(c, spPr, style);
    g.save();
    orient(g, b, true);
    // bóng đổ ngoài: tô lại hình, lệch theo hướng và khoảng cách ghi trong tệp (chưa làm nhoè)
    if (const QDomElement shadow = kid(kid(spPr, "a:effectLst"), "a:outerShdw"); !shadow.isNull() && brush.style() != Qt::NoBrush) {
        const QDomElement tone = shadow.firstChildElement();
        QColor col = withAlpha(colorOf(c.src.theme, tone), tone);
        const double dist = qBound(0.0, shadow.attribute("dist").toDouble() / 12700, 100.0) * K, dir = shadow.attribute("dir").toDouble() / 60000 * M_PI / 180;
        if (col.isValid())
            for (const GeomPath &p : paths)
                if (p.fill) g.fillPath(p.path.translated(dist * std::cos(dir) * (b.flipH ? -1 : 1), dist * std::sin(dir) * (b.flipV ? -1 : 1)), col);  // đang lật thì bù lại
    }
    for (const GeomPath &p : paths) {
        QBrush fill = p.fill ? brush : QBrush(Qt::NoBrush);
        if (p.fill > 1 && fill.style() == Qt::SolidPattern) fill.setColor(shade(fill.color(), p.fill));
        g.setPen(p.stroke ? pen : QPen(Qt::NoPen));
        g.setBrush(fill);
        g.drawPath(p.path);
    }
    const QDomElement ln = kid(spPr, "a:ln");
    if (pen.style() != Qt::NoPen && !paths.isEmpty()) {
        const QPainterPath &p = paths.first().path;
        if (p.elementCount() > 1) {
            const auto first = p.elementAt(0), second = p.elementAt(1), last = p.elementAt(p.elementCount() - 1), before = p.elementAt(p.elementCount() - 2);
            arrowHead(g, kid(ln, "a:headEnd"), pen, QPointF(second.x, second.y), QPointF(first.x, first.y));
            arrowHead(g, kid(ln, "a:tailEnd"), pen, QPointF(before.x, before.y), QPointF(last.x, last.y));
        }
    }
    g.restore();
    if (kid(wsp, "wps:txbx").isNull()) return;
    CharFmt base = c.src.base;
    base.bold = base.italic = base.underline = false;
    base.color = 0;
    const QColor font = colorOf(c.src.theme, kid(style, "a:fontRef").firstChildElement());
    if (font.isValid()) base.color = font.rgb();
    g.save();
    orient(g, b, false);
    setBoxTheme(c.src.theme);
    textBoxIn(g, wsp, base, textRect.isValid() ? textRect : b.r, &c.src.image, &c.src.styles);
    g.restore();
}

void picture(Ctx &c, const QDomElement &pic, const Box &b) {
    const QDomElement fill = kid(pic, "pic:blipFill"), spPr = kid(pic, "pic:spPr");
    const QImage img = c.src.image ? c.src.image(kid(fill, "a:blip").attribute("r:embed")) : QImage();
    QPainter &g = c.g;
    g.save();
    orient(g, b, true);
    if (!img.isNull()) {
        const QDomElement crop = kid(fill, "a:srcRect");
        auto part = [&](const char *a) { return qBound(-1.0, crop.attribute(a).toDouble() / 100000, 0.95); };
        const QRectF src(img.width() * part("l"), img.height() * part("t"),
                         img.width() * (1 - part("l") - part("r")), img.height() * (1 - part("t") - part("b")));
        if (src.width() > 0 && src.height() > 0) g.drawImage(b.r, img, src);
    }
    const QPen pen = linePen(c, spPr, kid(pic, "pic:style"));
    if (pen.style() != Qt::NoPen) { g.setPen(pen); g.setBrush(Qt::NoBrush); g.drawRect(b.r); }
    g.restore();
}

void image(Ctx &c, const QString &id, const QRectF &r) {
    if (c.src.paint && r.width() > 0 && r.height() > 0) {
        c.g.save();
        c.g.translate(r.topLeft());
        c.g.scale(K, K);
        const bool done = c.src.paint(c.g, id, r.size() / K);
        c.g.restore();
        if (done) return;
    }
    const QImage img = c.src.image ? c.src.image(id) : QImage();
    if (!img.isNull()) c.g.drawImage(r, img);
}

void node(Ctx &c, const QDomElement &e, const Space &s, const QRectF &fallback, const QBrush &groupFill);

void children(Ctx &c, const QDomElement &parent, const Space &s, const QRectF &fallback, const QBrush &groupFill) {
    for (auto e = parent.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) node(c, e, s, fallback, groupFill);
}

void node(Ctx &c, const QDomElement &e, const Space &s, const QRectF &fallback, const QBrush &groupFill) {
    if (++c.count > 3000 || c.depth > 12) return;
    const QString n = e.tagName();
    if (n == "wps:wsp") {
        shape(c, e, boxOf(kid(kid(e, "wps:spPr"), "a:xfrm"), s, fallback), groupFill);
    } else if (n == "pic:pic") {
        picture(c, e, boxOf(kid(kid(e, "pic:spPr"), "a:xfrm"), s, fallback));
    } else if (n == "wpg:wgp" || n == "wpg:grpSp") {
        const QDomElement spPr = kid(e, "wpg:grpSpPr"), xfrm = kid(spPr, "a:xfrm");
        Box b = boxOf(xfrm, s, fallback);
        if (n == "wpg:wgp") b.r = fallback;  // nhóm ngoài cùng lấp đầy khung của hình vẽ
        const QDomElement chOff = kid(xfrm, "a:chOff"), chExt = kid(xfrm, "a:chExt");
        Space in;
        in.origin = b.r.topLeft();
        in.ox = chOff.attribute("x").toDouble();
        in.oy = chOff.attribute("y").toDouble();
        const double cw = chExt.attribute("cx").toDouble(), ch = chExt.attribute("cy").toDouble();
        in.sx = cw > 0 ? b.r.width() / cw : s.sx;
        in.sy = ch > 0 ? b.r.height() / ch : s.sy;
        c.g.save();
        if (n == "wpg:grpSp") orient(c.g, b, true);
        c.depth++;
        children(c, e, in, b.r, fillBrush(c, spPr, {}, b.r, groupFill));
        c.depth--;
        c.g.restore();
    } else if (n == "wpg:graphicFrame") {
        const Box b = boxOf(kid(e, "wpg:xfrm"), s, fallback);
        c.depth++;
        children(c, kid(kid(e, "a:graphic"), "a:graphicData"), s, b.r, groupFill);
        c.depth--;
    } else if (n == "wpc:wpc") {
        const QDomElement bg = kid(e, "wpc:bg");
        const QBrush b = fillBrush(c, bg, {}, fallback, Qt::NoBrush);
        if (b.style() != Qt::NoBrush) c.g.fillRect(fallback, b);
        Space in;
        in.origin = fallback.topLeft();
        in.sx = in.sy = K / 12700;
        c.depth++;
        children(c, e, in, fallback, groupFill);
        c.depth--;
    } else if (n == "c:chart") {
        image(c, e.attribute("r:id"), fallback);
    } else if (n == "dgm:relIds") {
        image(c, e.attribute("r:dm"), fallback);
    } else if (n == "mc:AlternateContent") {
        c.depth++;
        children(c, kid(e, "mc:Choice"), s, fallback, groupFill);
        c.depth--;
    }
}

QDomElement graphicData(const QDomElement &drawing) {
    QDomElement frame = kid(drawing, "wp:inline");
    if (frame.isNull()) frame = kid(drawing, "wp:anchor");
    return kid(kid(frame, "a:graphic"), "a:graphicData");
}
}  // namespace

bool canDrawGraphic(const QDomElement &drawing) {
    const QString n = graphicData(drawing).firstChildElement().tagName();
    return n == "wps:wsp" || n == "wpg:wgp" || n == "wpc:wpc" || n == "c:chart" || n == "dgm:relIds";
}

void drawGraphic(QPainter &g, const QDomElement &drawing, const QRectF &rect, const GraphicSource &src) {
    Ctx c{src, g};
    g.save();
    g.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    Space s;
    s.origin = rect.topLeft();
    s.sx = s.sy = K / 12700;
    const QDomElement data = graphicData(drawing);
    // hình đơn lẻ: xoay đã áp ở khung ngoài, chỉ giữ lật
    for (auto e = data.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
        if (e.tagName() == "wps:wsp" || e.tagName() == "pic:pic") {
            const QDomElement xfrm = kid(kid(e, e.tagName() == "wps:wsp" ? "wps:spPr" : "pic:spPr"), "a:xfrm");
            Box b;
            b.r = rect;
            b.flipH = xfrm.attribute("flipH") == "1";
            b.flipV = xfrm.attribute("flipV") == "1";
            b.emuW = qMax(1.0, rect.width() / K * 12700);
            b.emuH = qMax(1.0, rect.height() / K * 12700);
            if (e.tagName() == "wps:wsp") shape(c, e, b, Qt::NoBrush);
            else picture(c, e, b);
        } else node(c, e, s, rect, Qt::NoBrush);
    }
    g.restore();
}

std::shared_ptr<const Graphic> makeGraphic(const QString &runXml, const GraphicSource &src) {
    if (runXml.size() > 3000000) return nullptr;
    auto doc = std::make_shared<QDomDocument>();
    if (!parseKeepingSpaces(*doc, "<x>" + runXml + "</x>")) return nullptr;
    const auto list = doc->elementsByTagName("w:drawing");
    if (list.isEmpty()) return nullptr;
    const QDomElement drawing = list.at(0).toElement();
    if (!canDrawGraphic(drawing)) return nullptr;
    auto out = std::make_shared<Graphic>();
    out->draw = [doc, drawing, src](QPainter &g, const QRectF &r) { drawGraphic(g, drawing, r, src); };
    return out;
}

namespace {
// ---------- VML ----------
QHash<QString, QString> vmlStyle(const QDomElement &e) {
    QHash<QString, QString> out;
    for (const QString &item : e.attribute("style").split(';', Qt::SkipEmptyParts)) {
        const int at = item.indexOf(':');
        if (at > 0) out.insert(item.left(at).trimmed().toLower(), item.mid(at + 1).trimmed());
    }
    return out;
}
double vmlLength(const QString &text, double bare = 1.0) {  // ra point
    static const QRegularExpression re("^\\s*(-?[0-9]*\\.?[0-9]+(?:e-?\\d+)?)\\s*(pt|in|cm|mm|px|pc|%)?");
    const auto m = re.match(text);
    if (!m.hasMatch()) return 0;
    const double v = m.captured(1).toDouble();
    const QString u = m.captured(2);
    return u == "pt" ? v : u == "in" ? v * 72 : u == "cm" ? v * 28.3465 : u == "mm" ? v * 2.83465 : u == "px" ? v * 0.75 : u == "pc" ? v * 12 : v * bare;
}
bool isShape(const QDomElement &e) {
    const QString n = e.tagName();
    return n == "v:shape" || n == "v:rect" || n == "v:roundrect" || n == "v:oval" || n == "v:line" || n == "v:group" || n == "v:polyline";
}
bool isWatermark(const QDomElement &e) { return e.attribute("id").contains("WaterMark") && !e.firstChildElement("v:textpath").isNull(); }
// khung của một hình trong đơn vị của cha (point ở cấp ngoài cùng, đơn vị toạ độ trong nhóm)
QRectF vmlRect(const QDomElement &e, bool inGroup) {
    const auto st = vmlStyle(e);
    if (e.tagName() == "v:line") {
        auto point = [&](const char *name) {
            const QStringList p = e.attribute(name, "0,0").split(',');
            return QPointF(vmlLength(p.value(0), inGroup ? 1 : 1), vmlLength(p.value(1), 1));
        };
        return QRectF(point("from"), point("to"));
    }
    const double x = vmlLength(st.value(st.contains("margin-left") && !inGroup ? "margin-left" : "left"));
    const double y = vmlLength(st.value(st.contains("margin-top") && !inGroup ? "margin-top" : "top"));
    return QRectF(x, y, vmlLength(st.value("width")), vmlLength(st.value("height")));
}
QColor vmlColor(const QString &text, const QColor &fallback) {
    QString t = text.section(' ', 0, 0).trimmed();
    if (t.isEmpty()) return fallback;
    if (t.startsWith("fill") || t == "none") return fallback;
    const QColor c = QColor::fromString(t);
    return c.isValid() ? c : fallback;
}
double vmlFraction(const QString &t, double fallback) {
    if (t.isEmpty()) return fallback;
    if (t.endsWith('f')) return qBound(0.0, t.chopped(1).toDouble() / 65536, 1.0);
    return qBound(0.0, t.toDouble(), 1.0);
}
// path="m,l,21600r..." trong hệ toạ độ coordsize -> đường trong khung r. Rỗng nếu dùng công thức (@) hay lệnh lạ.
QPainterPath vmlPath(const QString &d, const QString &coordSize, const QString &coordOrigin, const QRectF &r) {
    QPainterPath out;
    if (d.isEmpty() || d.size() > 20000 || d.contains('@')) return out;
    const QStringList size = coordSize.isEmpty() ? QStringList{"1000", "1000"} : coordSize.split(','), org = coordOrigin.split(',');
    const double cw = qMax(1.0, size.value(0).toDouble()), ch = qMax(1.0, size.value(1, size.value(0)).toDouble());
    const double ox = org.value(0).toDouble(), oy = org.value(1).toDouble();
    auto map = [&](double x, double y) { return QPointF(r.x() + (x - ox) / cw * r.width(), r.y() + (y - oy) / ch * r.height()); };
    double px = 0, py = 0;
    int i = 0;
    while (i < d.size() && out.elementCount() < 4000) {
        if (!d[i].isLetter()) { i++; continue; }
        QString cmd(d[i++]);
        if (cmd == "h" || cmd == "n" || cmd == "a" || cmd == "w" || cmd == "q") { if (i < d.size() && d[i].isLetter()) cmd += d[i++]; }
        QVector<double> v;
        QString now;
        bool comma = false;
        auto push = [&] { v << now.toDouble(); now.clear(); };
        for (; i < d.size() && !d[i].isLetter(); i++) {
            const QChar c = d[i];
            if (c == ',') { push(); comma = true; }
            else if (c.isSpace()) { if (!now.isEmpty()) push(); }
            else { if (c == '-' && !now.isEmpty()) push(); now += c; comma = false; }
        }
        if (!now.isEmpty() || comma) push();
        if (cmd == "m" || cmd == "t") {
            while (v.size() < 2) v << 0;
            px = cmd == "t" ? px + v[0] : v[0];
            py = cmd == "t" ? py + v[1] : v[1];
            out.moveTo(map(px, py));
        } else if (cmd == "l" || cmd == "r") {
            while (v.size() < 2 || v.size() % 2) v << 0;
            for (int k = 0; k + 1 < v.size(); k += 2) {
                px = cmd == "r" ? px + v[k] : v[k];
                py = cmd == "r" ? py + v[k + 1] : v[k + 1];
                out.lineTo(map(px, py));
            }
        } else if (cmd == "c" || cmd == "v") {
            while (v.size() < 6 || v.size() % 6) v << 0;
            const bool rel = cmd == "v";
            for (int k = 0; k + 5 < v.size(); k += 6) {
                const double bx = rel ? px : 0, by = rel ? py : 0;
                out.cubicTo(map(bx + v[k], by + v[k + 1]), map(bx + v[k + 2], by + v[k + 3]), map(bx + v[k + 4], by + v[k + 5]));
                px = bx + v[k + 4];
                py = by + v[k + 5];
            }
        } else if (cmd == "x") out.closeSubpath();
        else if (cmd == "e" || cmd.startsWith('h') || cmd == "nf" || cmd == "ns") continue;
        else return {};
    }
    return out;
}
QString vmlPreset(const QDomElement &e, const QDomElement &pict) {
    const QString n = e.tagName();
    if (n == "v:rect") return "rect";
    if (n == "v:roundrect") return "roundRect";
    if (n == "v:oval") return "ellipse";
    int spt = e.attribute("o:spt").toInt();
    const QString type = e.attribute("type").mid(1);
    if (!spt && !type.isEmpty()) {
        static const QRegularExpression number("_t(\\d+)$");
        spt = number.match(type).captured(1).toInt();
        if (!spt)
            for (auto t = pict.firstChildElement("v:shapetype"); !t.isNull(); t = t.nextSiblingElement("v:shapetype"))
                if (t.attribute("id") == type) spt = t.attribute("o:spt").toInt();
    }
    static const QHash<int, QString> names = {
        {1, "rect"}, {2, "roundRect"}, {3, "ellipse"}, {4, "diamond"}, {5, "triangle"}, {6, "rtTriangle"}, {7, "parallelogram"},
        {8, "trapezoid"}, {9, "hexagon"}, {10, "octagon"}, {11, "plus"}, {12, "star5"}, {13, "rightArrow"}, {15, "homePlate"},
        {16, "cube"}, {22, "can"}, {32, "line"}, {55, "chevron"}, {56, "pentagon"}, {61, "wedgeRectCallout"},
        {62, "wedgeRoundRectCallout"}, {63, "wedgeEllipseCallout"}, {66, "leftArrow"}, {67, "downArrow"}, {68, "upArrow"},
        {69, "leftRightArrow"}, {70, "upDownArrow"}, {109, "flowChartProcess"}, {110, "flowChartDecision"},
        {111, "flowChartInputOutput"}, {116, "flowChartTerminator"}, {120, "flowChartConnector"}, {185, "bracketPair"},
        {186, "bracePair"}, {202, "rect"}, {75, ""}};
    if (names.contains(spt)) return names.value(spt);
    return e.firstChildElement("v:textbox").isNull() ? QString() : QString("rect");
}

void vmlOne(Ctx &c, const QDomElement &e, const QDomElement &pict, const QRectF &r, int depth) {
    if (++c.count > 1500 || depth > 8 || isWatermark(e)) return;
    QPainter &g = c.g;
    const auto st = vmlStyle(e);
    if (st.value("visibility") == "hidden") return;
    if (e.tagName() == "v:group") {
        const QStringList org = e.attribute("coordorigin", "0,0").split(','), size = e.attribute("coordsize", "1000,1000").split(',');
        const double cw = qMax(1.0, size.value(0).toDouble()), ch = qMax(1.0, size.value(1).toDouble());
        for (auto k = e.firstChildElement(); !k.isNull(); k = k.nextSiblingElement()) {
            if (!isShape(k)) continue;
            const QRectF in = vmlRect(k, true);
            const QRectF to(r.x() + (in.x() - org.value(0).toDouble()) / cw * r.width(), r.y() + (in.y() - org.value(1).toDouble()) / ch * r.height(),
                            in.width() / cw * r.width(), in.height() / ch * r.height());
            vmlOne(c, k, pict, to, depth + 1);
        }
        return;
    }
    g.save();
    const double rot = st.value("rotation").endsWith("fd") ? st.value("rotation").chopped(2).toDouble() / 65536 : st.value("rotation").toDouble();
    const QString flip = st.value("flip");
    if (rot != 0 && std::fabs(rot) <= 360) {
        g.translate(r.center());
        g.rotate(rot);
        g.translate(-r.center());
    }
    const QString preset = vmlPreset(e, pict);
    const bool textbox = !e.firstChildElement("v:textbox").isNull();
    const bool line = e.tagName() == "v:line" || preset == "line";
    const QDomElement fillEl = e.firstChildElement("v:fill"), strokeEl = e.firstChildElement("v:stroke"), imageEl = e.firstChildElement("v:imagedata");
    QBrush brush = Qt::NoBrush;
    const bool filled = e.attribute("filled") != "f" && e.attribute("filled") != "false" && fillEl.attribute("on") != "f";
    if (filled && !line && imageEl.isNull()) {
        QColor col = vmlColor(e.attribute("fillcolor"), Qt::white);
        col.setAlphaF(vmlFraction(fillEl.attribute("opacity"), 1.0));
        if (fillEl.attribute("type").startsWith("gradient")) {
            QColor other = vmlColor(fillEl.attribute("color2"), Qt::white);
            other.setAlphaF(vmlFraction(fillEl.attribute("o:opacity2"), 1.0));
            const double a = (fillEl.attribute("angle").toDouble()) * M_PI / 180;
            const QPointF d(std::sin(a) * r.width() / 2, std::cos(a) * r.height() / 2);
            QLinearGradient grad(r.center() - d, r.center() + d);
            const double focus = vmlLength(fillEl.attribute("focus", "0"), 1) / 100;
            if (std::fabs(focus) > 0.25 && std::fabs(focus) < 0.75) { grad.setColorAt(0, other); grad.setColorAt(0.5, col); grad.setColorAt(1, other); }
            else { grad.setColorAt(std::fabs(focus) > 0.5 ? 0 : 1, col); grad.setColorAt(std::fabs(focus) > 0.5 ? 1 : 0, other); }
            brush = grad;
        } else if (e.attribute("fillcolor").isEmpty() && !e.hasAttribute("filled") && fillEl.isNull() && !textbox) brush = QBrush(Qt::white);
        else brush = col;
    }
    QPen pen(Qt::NoPen);
    const bool stroked = e.attribute("stroked") != "f" && e.attribute("stroked") != "false" && strokeEl.attribute("on") != "f";
    if (stroked && (imageEl.isNull() || e.attribute("stroked") == "t")) {
        const QString w = e.attribute("strokeweight", "0.75pt");
        pen = QPen(vmlColor(e.attribute("strokecolor"), Qt::black), qBound(0.25, vmlLength(w, 1.0 / 12700), 40.0) * K, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin);
        const QString dash = strokeEl.attribute("dashstyle");
        if (dash.contains("dash")) pen.setStyle(Qt::DashLine);
        else if (dash.contains("dot")) pen.setStyle(Qt::DotLine);
    }
    // WordArt kiểu cũ: viền và màu là của chính các chữ, không phải của khung bao
    const bool wordArt = !e.firstChildElement("v:textpath").attribute("string").isEmpty();
    g.setPen(wordArt ? QPen(Qt::NoPen) : pen);
    g.setBrush(wordArt ? QBrush(Qt::NoBrush) : brush);
    QString d = e.attribute("path");
    QString coord = e.attribute("coordsize");
    for (auto t = pict.firstChildElement("v:shapetype"); d.isEmpty() && e.attribute("o:spt").isEmpty() && !t.isNull(); t = t.nextSiblingElement("v:shapetype"))
        if ("#" + t.attribute("id") == e.attribute("type")) d = t.attribute("path"), coord = coord.isEmpty() ? t.attribute("coordsize") : coord;
    const QPainterPath freeform = preset.isEmpty() ? vmlPath(d, coord, e.attribute("coordorigin"), r) : QPainterPath();
    if (!freeform.isEmpty()) {
        QTransform mirror;
        mirror.translate(r.center().x(), r.center().y());
        mirror.scale(flip.contains('x') ? -1 : 1, flip.contains('y') ? -1 : 1);
        mirror.translate(-r.center().x(), -r.center().y());
        g.drawPath(mirror.map(freeform));
    } else if (e.tagName() == "v:line") {
        g.drawLine(r.topLeft(), r.bottomRight());  // lật chỉ đổi đầu mũi tên, xử lý bên dưới
    } else if (preset == "line") {
        QPointF a = r.topLeft(), b = r.bottomRight();
        if (flip.contains('x')) std::swap(a.rx(), b.rx());
        if (flip.contains('y')) std::swap(a.ry(), b.ry());
        g.drawLine(a, b);
    } else if (!wordArt && !preset.isEmpty() && (pen.style() != Qt::NoPen || brush.style() != Qt::NoBrush)) {
        for (const GeomPath &p : presetGeometry(preset, r)) {
            g.setPen(p.stroke ? pen : QPen(Qt::NoPen));
            g.setBrush(p.fill ? brush : QBrush(Qt::NoBrush));
            g.drawPath(p.path);
        }
    } else if (preset.isEmpty() && !line && imageEl.isNull() && e.tagName() == "v:shape" && e.hasAttribute("fillcolor") && brush.style() != Qt::NoBrush) {
        g.drawRect(r);  // hình tính bằng công thức VML chưa dựng được: vẽ khung cùng màu để không mất
    }
    if (line && !strokeEl.isNull()) {
        QPointF a = r.topLeft(), b = r.bottomRight();
        if (e.tagName() == "v:line" && flip.contains('x')) std::swap(a.rx(), b.rx());
        if (e.tagName() == "v:line" && flip.contains('y')) std::swap(a.ry(), b.ry());
        auto head = [&](const QString &kind, QPointF from, QPointF tip) {
            if (kind.isEmpty() || kind == "none") return;
            QDomDocument tmp;
            QDomElement end = tmp.createElement("a:tailEnd");
            end.setAttribute("type", kind == "open" ? "arrow" : "triangle");
            arrowHead(g, end, pen, from, tip);
        };
        head(strokeEl.attribute("startarrow"), b, a);
        head(strokeEl.attribute("endarrow"), a, b);
    }
    if (!imageEl.isNull() && c.src.image) {
        const QImage img = c.src.image(imageEl.attribute("r:id", imageEl.attribute("o:relid")));
        if (!img.isNull()) {
            auto part = [&](const char *n) { return qBound(0.0, vmlFraction(imageEl.attribute(n), 0.0), 0.95); };
            const QRectF src(img.width() * part("cropleft"), img.height() * part("croptop"),
                             img.width() * (1 - part("cropleft") - part("cropright")), img.height() * (1 - part("croptop") - part("cropbottom")));
            if (imageEl.hasAttribute("gain")) g.setOpacity(0.4);
            g.drawImage(r, img, src);
        }
    }
    const QDomElement path = e.firstChildElement("v:textpath");
    if (!path.isNull() && !path.attribute("string").isEmpty()) {
        QFont f(vmlStyle(path).value("font-family", "Arial").remove('"').remove("'"));
        f.setPixelSize(100);
        QPainterPath text;
        text.addText(0, 0, f, path.attribute("string").left(200));
        const QRectF b = text.boundingRect();
        if (b.width() > 1 && b.height() > 1) {
            QTransform t;
            t.translate(r.x(), r.y());
            t.scale(r.width() / b.width(), r.height() / b.height());
            t.translate(-b.x(), -b.y());
            g.fillPath(t.map(text), vmlColor(e.attribute("fillcolor"), Qt::black));
        }
    }
    const QDomElement box = e.firstChildElement("v:textbox");
    if (!box.isNull() && !wordArt) {
        const auto bs = vmlStyle(box);
        const QStringList in = box.attribute("inset").split(',');
        auto inset = [&](int i, double fallback) { return in.value(i).trimmed().isEmpty() ? fallback : qBound(0.0, vmlLength(in.value(i), 1.0 / 12700), 100.0); };
        const double l = inset(0, 7.2), t = inset(1, 3.6), rr = inset(2, 7.2), bb = inset(3, 3.6);
        CharFmt base = c.src.base;
        base.bold = base.italic = base.underline = false;
        base.color = 0;
        QRectF area = r;
        // xoay 180 độ kèm lật ngang (khung số trang có sẵn của Word) thực ra là lật dọc: Word vẫn để chữ đứng thẳng
        if (std::fabs(std::fabs(rot) - 180) < 0.5 && flip.contains('x') && !flip.contains('y')) {
            g.translate(r.center());
            g.rotate(-rot);
            g.translate(-r.center());
        }
        if (bs.value("layout-flow").startsWith("vertical") || bs.contains("mso-layout-flow-alt")) {
            const bool up = bs.value("mso-layout-flow-alt") == "bottom-to-top";
            g.translate(r.center());
            g.rotate(up ? -90 : 90);
            area = QRectF(-r.height() / 2, -r.width() / 2, r.height(), r.width());
        }
        // textBoxIn dùng lề mặc định 7.2 / 3.6 point; bù phần chênh so với inset của VML
        setBoxTheme(c.src.theme);
        textBoxIn(g, box, base, area.adjusted((l - 7.2) * K, (t - 3.6) * K, (7.2 - rr) * K, (3.6 - bb) * K), &c.src.image, &c.src.styles);
    }
    g.restore();
}
}  // namespace

bool vmlBox(const QDomElement &pict, VmlBox &out) {
    QDomElement first;
    for (auto e = pict.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
        if (!isShape(e) || isWatermark(e) || e.attribute("o:hr") == "t" || vmlStyle(e).value("visibility") == "hidden") continue;
        const bool something = e.tagName() == "v:group" || e.tagName() == "v:line" || !e.firstChildElement("v:textbox").isNull() ||
                               !e.firstChildElement("v:imagedata").isNull() || !e.firstChildElement("v:textpath").isNull() || !e.attribute("path").isEmpty() ||
                               (!vmlPreset(e, pict).isEmpty() && !(e.attribute("filled") == "f" && e.attribute("stroked") == "f"));
        if (something) { first = e; break; }
    }
    if (first.isNull()) return false;
    const auto st = vmlStyle(first);
    const QRectF r = vmlRect(first, false).normalized();
    out.floating = st.value("position") == "absolute";
    out.w = qBound(0.0, r.width(), 2000.0);
    out.h = qBound(0.0, r.height(), 2000.0);
    if (first.tagName() == "v:line") { out.x = r.x(); out.y = r.y(); out.w = qMax(out.w, 0.5); out.h = qMax(out.h, 0.5); }
    else { out.x = r.x(); out.y = r.y(); }
    if (out.w <= 0 || out.h <= 0) return false;
    const QString h = st.value("mso-position-horizontal"), v = st.value("mso-position-vertical");
    const QString hr = st.value("mso-position-horizontal-relative"), vr = st.value("mso-position-vertical-relative");
    out.halign = h == "left" || h == "inside" ? 0 : h == "center" ? 1 : h == "right" || h == "outside" ? 2 : -1;
    out.valign = v == "top" || v == "inside" ? 0 : v == "center" ? 1 : v == "bottom" || v == "outside" ? 2 : -1;
    out.hrel = hr == "page" ? 1 : hr == "margin" ? 2 : hr == "left-margin-area" ? 3 : hr == "right-margin-area" ? 4 : 0;
    out.vrel = vr == "page" ? 1 : vr == "margin" ? 2 : vr == "top-margin-area" ? 3 : vr == "bottom-margin-area" ? 4 : 0;
    const int z = st.value("z-index").toLongLong() < 0 ? -1 : 1;
    out.z = int(qBound(qint64(-100000), st.value("z-index").toLongLong() - (z > 0 ? 251660000 : -251660000), qint64(100000)));
    const QString wrap = first.firstChildElement("w10:wrap").attribute("type");
    out.wrap = wrap == "topAndBottom" ? 2 : wrap == "square" || wrap == "tight" || wrap == "through" ? 1 : z < 0 ? 3 : 4;
    return true;
}

void drawVml(QPainter &g, const QDomElement &pict, const QRectF &rect, const GraphicSource &src) {
    VmlBox box;
    if (!vmlBox(pict, box)) return;
    Ctx c{src, g};
    g.save();
    g.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    // các hình trong cùng w:pict: đặt tương đối so với hình đầu (hình quyết định khung)
    const double kx = rect.width() / box.w, ky = rect.height() / box.h;
    for (auto e = pict.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
        if (!isShape(e) || e.attribute("o:hr") == "t") continue;
        const QRectF in = vmlRect(e, false);
        const QRectF to(rect.x() + (in.x() - box.x) * kx, rect.y() + (in.y() - box.y) * ky, in.width() * kx, in.height() * ky);
        vmlOne(c, e, pict, e.tagName() == "v:line" ? to : to.normalized(), 0);
    }
    g.restore();
}

std::shared_ptr<const Graphic> makeVml(const QString &runXml, const GraphicSource &src) {
    if (runXml.size() > 3000000) return nullptr;
    auto doc = std::make_shared<QDomDocument>();
    if (!parseKeepingSpaces(*doc, "<x>" + runXml + "</x>")) return nullptr;
    auto list = doc->elementsByTagName("w:pict");
    if (list.isEmpty()) list = doc->elementsByTagName("w:object");
    if (list.isEmpty()) return nullptr;
    const QDomElement pict = list.at(0).toElement();
    VmlBox box;
    if (!vmlBox(pict, box)) return nullptr;
    auto out = std::make_shared<Graphic>();
    out->draw = [doc, pict, src](QPainter &g, const QRectF &r) { drawVml(g, pict, r, src); };
    return out;
}
