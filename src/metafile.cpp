// Trình vẽ WMF và EMF tối giản: đủ cho công thức, hình vẽ, biểu đồ thường gặp trong tệp Word.
#include "metafile.h"
#include <QPainter>
#include <QPainterPath>
#include <QFontMetricsF>
#include <QtMath>
#include <zlib.h>
#include <iconv.h>
#include <cmath>

// ---------- phông ký hiệu ----------
bool isSymbolFont(const QString &font) {
    const QString f = font.toLower();
    return f == "symbol" || f.startsWith("wingdings") || f == "webdings" || f == "mt extra";
}

static uint symbolCode(uint c) {
    static const ushort t[] = {  // bảng mã Adobe Symbol từ 0x20
        0x0020, 0x0021, 0x2200, 0x0023, 0x2203, 0x0025, 0x0026, 0x220B, 0x0028, 0x0029, 0x2217, 0x002B, 0x002C, 0x2212, 0x002E, 0x002F,
        0x0030, 0x0031, 0x0032, 0x0033, 0x0034, 0x0035, 0x0036, 0x0037, 0x0038, 0x0039, 0x003A, 0x003B, 0x003C, 0x003D, 0x003E, 0x003F,
        0x2245, 0x0391, 0x0392, 0x03A7, 0x0394, 0x0395, 0x03A6, 0x0393, 0x0397, 0x0399, 0x03D1, 0x039A, 0x039B, 0x039C, 0x039D, 0x039F,
        0x03A0, 0x0398, 0x03A1, 0x03A3, 0x03A4, 0x03A5, 0x03C2, 0x03A9, 0x039E, 0x03A8, 0x0396, 0x005B, 0x2234, 0x005D, 0x22A5, 0x005F,
        0x203E, 0x03B1, 0x03B2, 0x03C7, 0x03B4, 0x03B5, 0x03C6, 0x03B3, 0x03B7, 0x03B9, 0x03D5, 0x03BA, 0x03BB, 0x03BC, 0x03BD, 0x03BF,
        0x03C0, 0x03B8, 0x03C1, 0x03C3, 0x03C4, 0x03C5, 0x03D6, 0x03C9, 0x03BE, 0x03C8, 0x03B6, 0x007B, 0x007C, 0x007D, 0x223C, 0x0020};
    static const ushort h[] = {  // từ 0xA0
        0x20AC, 0x03D2, 0x2032, 0x2264, 0x2044, 0x221E, 0x0192, 0x2663, 0x2666, 0x2665, 0x2660, 0x2194, 0x2190, 0x2191, 0x2192, 0x2193,
        0x00B0, 0x00B1, 0x2033, 0x2265, 0x00D7, 0x221D, 0x2202, 0x2022, 0x00F7, 0x2260, 0x2261, 0x2248, 0x2026, 0x23D0, 0x23AF, 0x21B5,
        0x2135, 0x2111, 0x211C, 0x2118, 0x2297, 0x2295, 0x2205, 0x2229, 0x222A, 0x2283, 0x2287, 0x2284, 0x2282, 0x2286, 0x2208, 0x2209,
        0x2220, 0x2207, 0x00AE, 0x00A9, 0x2122, 0x220F, 0x221A, 0x22C5, 0x00AC, 0x2227, 0x2228, 0x21D4, 0x21D0, 0x21D1, 0x21D2, 0x21D3,
        0x25CA, 0x27E8, 0x00AE, 0x00A9, 0x2122, 0x2211, 0x239B, 0x239C, 0x239D, 0x23A1, 0x23A2, 0x23A3, 0x23A7, 0x23A8, 0x23A9, 0x23AA,
        0x20AC, 0x27E9, 0x222B, 0x2320, 0x23AE, 0x2321, 0x239E, 0x239F, 0x23A0, 0x23A4, 0x23A5, 0x23A6, 0x23AB, 0x23AC, 0x23AD, 0x0020};
    if (c >= 0x20 && c < 0x80) return t[c - 0x20];
    if (c >= 0xA0 && c < 0x100) return h[c - 0xA0];
    return c;
}

static uint wingCode(uint c) {
    static const QHash<uint, uint> m{
        {0x20, 0x20}, {0x21, 0x270F}, {0x22, 0x2702}, {0x23, 0x2701}, {0x28, 0x260E}, {0x29, 0x2706}, {0x2A, 0x2709}, {0x2B, 0x2709}, {0x36, 0x231B},
        {0x37, 0x2328}, {0x3E, 0x2707}, {0x41, 0x270C}, {0x45, 0x261C}, {0x46, 0x261E}, {0x47, 0x261D}, {0x48, 0x261F}, {0x4A, 0x263A}, {0x4C, 0x2639},
        {0x4E, 0x2620}, {0x4F, 0x2690}, {0x51, 0x2708}, {0x52, 0x263C}, {0x54, 0x2744}, {0x58, 0x2720}, {0x59, 0x2721}, {0x5A, 0x262A}, {0x5B, 0x262F},
        {0x5E, 0x2648}, {0x6C, 0x25CF}, {0x6D, 0x274D}, {0x6E, 0x25A0}, {0x6F, 0x25A1}, {0x70, 0x2751}, {0x71, 0x2751}, {0x72, 0x2752}, {0x73, 0x2B27},
        {0x74, 0x29EB}, {0x75, 0x25C6}, {0x76, 0x2756}, {0x77, 0x2B25}, {0x78, 0x2327}, {0x79, 0x2BB9}, {0x7A, 0x2318}, {0x7B, 0x2740}, {0x7C, 0x273F},
        {0x7D, 0x275D}, {0x7E, 0x275E}, {0x80, 0x24EA}, {0x81, 0x2460}, {0x82, 0x2461}, {0x83, 0x2462}, {0x84, 0x2463}, {0x85, 0x2464}, {0x86, 0x2465},
        {0x87, 0x2466}, {0x88, 0x2467}, {0x89, 0x2468}, {0x8A, 0x2469}, {0x9E, 0x00B7}, {0x9F, 0x2022}, {0xA0, 0x25AA}, {0xA1, 0x25CB}, {0xA2, 0x2B55},
        {0xA7, 0x25AA}, {0xA8, 0x25FB}, {0xAA, 0x2726}, {0xAB, 0x2605}, {0xAC, 0x2736}, {0xAD, 0x2734}, {0xAE, 0x2739}, {0xAF, 0x2735}, {0xB1, 0x2BD0},
        {0xB2, 0x2316}, {0xB3, 0x27E1}, {0xB4, 0x2311}, {0xB6, 0x272A}, {0xB7, 0x2730}, {0xD5, 0x232B}, {0xD6, 0x2326}, {0xD8, 0x27A2},
        {0xDF, 0x2190}, {0xE0, 0x2192}, {0xE1, 0x2191}, {0xE2, 0x2193}, {0xE7, 0x2B05}, {0xE8, 0x2794}, {0xE9, 0x2B06}, {0xEA, 0x2B07},
        {0xEF, 0x21E6}, {0xF0, 0x21E8}, {0xF1, 0x21E7}, {0xF2, 0x21E9}, {0xF3, 0x2B04}, {0xF4, 0x21F3}, {0xFB, 0x2717}, {0xFC, 0x2713},
        {0xFD, 0x2612}, {0xFE, 0x2611}};
    return m.value(c, 0x25A1);
}

QString symbolText(const QString &font, uint code) {
    const QString f = font.toLower();
    uint c = code;
    if (c >= 0xF000 && c <= 0xF0FF) c -= 0xF000;
    uint u = c;
    if (f == "symbol") u = symbolCode(c);
    else if (f.startsWith("wingdings")) u = f == "wingdings" ? wingCode(c) : c == 0x9F ? 0x2022 : c == 0x52 ? 0x2611 : c == 0xA3 ? 0x2610 : 0x25A1;
    else if (f == "webdings") u = c == 0x67 ? 0x25A0 : c == 0x61 ? 0x2714 : 0x25A1;
    else if (f == "mt extra") u = c == 0x4B ? 0x2026 : c == 0x4C ? 0x22EF : c == 0x4D ? 0x22EE : c == 0x6C ? 0x2113 : c == 0x68 ? 0x210F : c == 0x6F ? 0x2218
                                 : c == 0x4F ? 0x22F1 : c;
    else u = code;
    return QString(QChar(u));
}

// ---------- ảnh bitmap (DIB) nằm trong metafile ----------
namespace {

struct Reader {
    const uchar *p;
    qsizetype n;
    quint16 u16(qsizetype at) const { return at < 0 || at + 2 > n ? 0 : quint16(p[at] | (p[at + 1] << 8)); }
    qint16 s16(qsizetype at) const { return qint16(u16(at)); }
    quint32 u32(qsizetype at) const { return quint32(u16(at)) | (quint32(u16(at + 2)) << 16); }
    qint32 s32(qsizetype at) const { return qint32(u32(at)); }
    float f32(qsizetype at) const { const quint32 v = u32(at); float f; memcpy(&f, &v, 4); return std::isfinite(f) ? f : 0.0f; }
    QByteArray mid(qsizetype at, qsizetype len) const {
        if (at < 0 || at >= n || len <= 0) return {};
        return QByteArray(reinterpret_cast<const char *>(p + at), qMin(len, n - at));
    }
};

QImage loadDib(const QByteArray &bmi, const QByteArray &bits, bool alpha) {
    if (bmi.size() < 12) return {};
    const Reader h{reinterpret_cast<const uchar *>(bmi.constData()), bmi.size()};
    const int size = int(h.u32(0));
    const int width = size == 12 ? h.u16(4) : h.s32(4), height = size == 12 ? h.s16(6) : h.s32(8);
    const int bpp = size == 12 ? h.u16(10) : h.u16(14);
    if (width <= 0 || width > 8000 || !height || qAbs(height) > 8000 || qint64(width) * qAbs(height) > 30000000) return {};
    if (alpha && bpp == 32 && bits.size() >= qint64(width) * qAbs(height) * 4) {
        QImage img(reinterpret_cast<const uchar *>(bits.constData()), width, qAbs(height), width * 4, QImage::Format_ARGB32_Premultiplied);
        return height > 0 ? img.mirrored() : img.copy();
    }
    QByteArray file("BM");
    auto put = [&](quint32 v) { for (int i = 0; i < 4; i++) file += char((v >> (8 * i)) & 0xff); };
    put(quint32(14 + bmi.size() + bits.size()));
    put(0);
    put(quint32(14 + bmi.size()));
    file += bmi;
    file += bits;
    QImage img;
    img.loadFromData(file, "BMP");
    return img;
}

// tách DIB liền khối (WMF): phần đầu + bảng màu, rồi dữ liệu điểm ảnh
QImage loadPackedDib(const QByteArray &dib) {
    if (dib.size() < 12) return {};
    const Reader h{reinterpret_cast<const uchar *>(dib.constData()), dib.size()};
    const quint32 size = h.u32(0);
    if (size < 12 || size > quint32(dib.size())) return {};
    const int bpp = size == 12 ? h.u16(10) : h.u16(14);
    qint64 colors = bpp <= 8 ? (1 << bpp) : 0;
    if (size >= 40 && h.u32(32) && h.u32(32) <= 256) colors = h.u32(32);
    qint64 head = size + colors * (size == 12 ? 3 : 4);
    if (size == 40 && h.u32(16) == 3) head += 12;
    if (head > dib.size()) return {};
    return loadDib(dib.left(head), dib.mid(head), false);
}

struct Font {
    QString face = "Arial";
    double height = -12, escapement = 0;
    int weight = 400, charset = 0;
    bool italic = false, underline = false, strike = false;
};
struct Obj {
    int kind = 0;  // 1 bút, 2 cọ, 3 phông
    QPen pen;
    QBrush brush;
    Font font;
};
struct State {
    QPen pen{Qt::black, 0};
    QBrush brush{Qt::white};
    Font font;
    QColor textColor = Qt::black, bkColor = Qt::white;
    int bkMode = 2, align = 0;
    Qt::FillRule fill = Qt::OddEvenFill;
    QPointF pos;
    QPointF winOrg{0, 0}, vpOrg{0, 0};
    QSizeF winExt{1, 1}, vpExt{1, 1};
    QTransform world;
    int mapMode = 8;
};

struct Player {
    QPainter *g = nullptr;
    State s;
    QVector<State> saved;
    QVector<Obj> objects;
    bool emf = false;
    QTransform device;  // thiết bị -> điểm ảnh của ảnh đích
    QPainterPath path;
    bool inPath = false;
    int drawn = 0;

    QTransform logical() const {
        QTransform t;
        if (emf) {
            const double sx = s.mapMode == 1 ? 1 : s.vpExt.width() / s.winExt.width(), sy = s.mapMode == 1 ? 1 : s.vpExt.height() / s.winExt.height();
            t = s.world * QTransform::fromTranslate(-s.winOrg.x(), -s.winOrg.y()) * QTransform::fromScale(sx, sy) *
                QTransform::fromTranslate(s.vpOrg.x(), s.vpOrg.y());
        } else {
            t = QTransform::fromTranslate(-s.winOrg.x(), -s.winOrg.y()) * QTransform::fromScale(1.0 / s.winExt.width(), 1.0 / s.winExt.height());
        }
        return t * device;
    }
    QPointF map(const QPointF &p) const { return logical().map(p); }
    double scaleY() const { const QTransform t = logical(); return std::hypot(t.m21(), t.m22()); }
    double scaleX() const { const QTransform t = logical(); return std::hypot(t.m11(), t.m12()); }

    QPen penNow() const {
        if (s.pen.style() == Qt::NoPen) return s.pen;
        QPen p = s.pen;
        p.setWidthF(qMax(1.0, p.widthF() * scaleX()));
        return p;
    }
    void stroke(const QPainterPath &pp, bool fill, bool line = true) {
        if (inPath) { path.addPath(pp); return; }
        drawn++;
        QPainterPath q = pp;
        q.setFillRule(s.fill);
        g->setPen(line ? penNow() : QPen(Qt::NoPen));
        g->setBrush(fill ? s.brush : QBrush(Qt::NoBrush));
        g->drawPath(q);
    }
    void rect(double l, double t, double r, double b, int kind, double rw = 0, double rh = 0) {
        QPainterPath pp;
        const QRectF rr = QRectF(QPointF(l, t), QPointF(r, b)).normalized();
        if (kind == 1) pp.addEllipse(rr);
        else if (kind == 2) pp.addRoundedRect(rr, rw / 2, rh / 2);
        else pp.addRect(rr);
        stroke(logical().map(pp), true);
    }
    // cung tròn GDI: đi ngược chiều kim đồng hồ từ tia (xs,ys) tới tia (xe,ye)
    void arc(double l, double t, double r, double b, double xs, double ys, double xe, double ye, int kind) {
        const QRectF rr = QRectF(QPointF(l, t), QPointF(r, b)).normalized();
        const QPointF c = rr.center();
        auto angle = [&](double x, double y) {
            return qRadiansToDegrees(std::atan2(-(y - c.y()) / qMax(1e-9, rr.height()), (x - c.x()) / qMax(1e-9, rr.width())));
        };
        const double a0 = angle(xs, ys);
        double span = angle(xe, ye) - a0;
        while (span <= 0) span += 360;
        QPainterPath pp;
        if (kind == 2) { pp.moveTo(c); pp.arcTo(rr, a0, span); pp.closeSubpath(); }
        else { pp.arcMoveTo(rr, a0); pp.arcTo(rr, a0, span); if (kind == 1) pp.closeSubpath(); }
        stroke(logical().map(pp), kind != 0);
    }
    void poly(const QVector<QPointF> &pts, bool close, bool fromPos) {
        if (pts.isEmpty()) return;
        QPainterPath pp;
        int i = 0;
        if (fromPos) pp.moveTo(map(s.pos));
        else pp.moveTo(map(pts[i++]));
        for (; i < pts.size(); i++) pp.lineTo(map(pts[i]));
        if (close) pp.closeSubpath();
        if (fromPos) s.pos = pts.last();
        if (inPath && fromPos) {
            if (path.elementCount() == 0 || path.currentPosition() != pp.elementAt(0)) path.addPath(pp);
            else path.connectPath(pp);
            return;
        }
        stroke(pp, close);
    }
    void bezier(const QVector<QPointF> &pts, bool fromPos) {
        QPainterPath pp;
        int i = 0;
        if (fromPos) pp.moveTo(map(s.pos));
        else if (!pts.isEmpty()) pp.moveTo(map(pts[i++]));
        for (; i + 2 < pts.size(); i += 3) pp.cubicTo(map(pts[i]), map(pts[i + 1]), map(pts[i + 2]));
        if (fromPos && !pts.isEmpty()) s.pos = pts.last();
        if (inPath && fromPos && path.elementCount()) { path.connectPath(pp); return; }
        stroke(pp, false);
    }
    void lineTo(const QPointF &to) {
        if (inPath) {
            if (path.elementCount() == 0) path.moveTo(map(s.pos));
            path.lineTo(map(to));
        } else {
            drawn++;
            g->setPen(penNow());
            if (s.pen.style() != Qt::NoPen) g->drawLine(map(s.pos), map(to));
        }
        s.pos = to;
    }
    void moveTo(const QPointF &to) {
        s.pos = to;
        if (inPath) path.moveTo(map(to));
    }

    QString decode(const QByteArray &b) const {
        if (s.font.charset == 2 || isSymbolFont(s.font.face)) {
            QString out;
            for (const char c : b) out += symbolText(s.font.face, uchar(c));
            return out;
        }
        const char *cp = "CP1252";
        switch (s.font.charset) {
            case 128: cp = "CP932"; break;
            case 129: cp = "CP949"; break;
            case 134: cp = "CP936"; break;
            case 136: cp = "CP950"; break;
            case 161: cp = "CP1253"; break;
            case 162: cp = "CP1254"; break;
            case 163: cp = "CP1258"; break;
            case 177: cp = "CP1255"; break;
            case 178: cp = "CP1256"; break;
            case 204: cp = "CP1251"; break;
            case 222: cp = "CP874"; break;
            case 238: cp = "CP1250"; break;
        }
        iconv_t cd = iconv_open("UTF-16LE", cp);
        if (cd == iconv_t(-1)) return QString::fromLatin1(b);
        QByteArray out(b.size() * 4 + 4, 0);
        char *in = const_cast<char *>(b.constData()), *o = out.data();
        size_t il = b.size(), ol = out.size();
        iconv(cd, &in, &il, &o, &ol);
        iconv_close(cd);
        return QString(reinterpret_cast<const QChar *>(out.constData()), int((out.size() - ol) / 2));
    }

    void text(const QPointF &at, const QString &str, const QVector<double> &dx, bool opaque, const QRectF &box) {
        if (opaque && !box.isEmpty()) g->fillRect(logical().mapRect(box), s.bkColor);
        QString shown = str;
        const bool sym = isSymbolFont(s.font.face);
        QFont f(sym ? QStringLiteral("Liberation Serif") : s.font.face);
        f.setPixelSize(100);
        f.setWeight(s.font.weight >= 600 ? QFont::Bold : QFont::Normal);
        f.setItalic(s.font.italic);
        const QFontMetricsF fm(f);
        const double em = s.font.height < 0 ? -s.font.height : s.font.height > 0 ? s.font.height / 1.17 : 12;
        const QTransform t = logical();
        const double unit = em / 100.0;  // đơn vị logic cho mỗi pixel phông mẫu
        QPointF ref = (s.align & 1) ? s.pos : at;
        double total = 0;
        if (!dx.isEmpty()) for (int i = 0; i < qMin(dx.size(), shown.size()); i++) total += dx[i];
        else total = fm.horizontalAdvance(shown) * unit;
        const double sx = scaleX(), sy = scaleY();
        if (sx <= 0 || sy <= 0) return;
        const bool flipY = t.m22() < 0 && qFuzzyIsNull(t.m12());
        double x = 0;
        if ((s.align & 6) == 6) x = -total / 2;
        else if (s.align & 2) x = -total;
        double y = 0;  // đường chân chữ so với điểm mốc, theo đơn vị logic
        if ((s.align & 24) == 0) y = fm.ascent() * unit;
        else if ((s.align & 24) == 8) y = -fm.descent() * unit;
        const QPointF origin = t.map(ref);
        g->save();
        g->translate(origin);
        double rot = -s.font.escapement / 10.0;
        if (!qFuzzyIsNull(t.m12())) rot += qRadiansToDegrees(std::atan2(t.m12(), t.m11()));
        if (flipY && !emf) rot = -rot;
        g->rotate(rot);
        g->setPen(Qt::NoPen);
        g->setBrush(s.textColor);
        QPainterPath pp;
        const double k = unit * sy;                  // pixel đích cho mỗi pixel phông mẫu (chiều dọc)
        double cx = x * sx;
        if (dx.size() >= shown.size() && !dx.isEmpty()) {
            for (int i = 0; i < shown.size(); i++) {
                QString one = shown.mid(i, 1);
                if (shown[i].isHighSurrogate() && i + 1 < shown.size()) one = shown.mid(i, 2);
                QPainterPath c;
                c.addText(0, 0, f, one);
                double kx = k;  // ký hiệu thay thế rộng hơn chỗ dành sẵn thì ép hẹp lại
                if (sym && dx[i] > 0) kx = qMin(k, dx[i] * sx / qMax(1.0, fm.horizontalAdvance(one)));
                pp.addPath(QTransform::fromScale(kx, k).map(c).translated(cx, y * sy));
                cx += dx[i] * sx;
                if (one.size() == 2) cx += dx[++i] * sx;
            }
        } else {
            QPainterPath c;
            c.addText(0, 0, f, shown);
            pp = QTransform::fromScale(k, k).map(c).translated(cx, y * sy);
            cx += fm.horizontalAdvance(shown) * k;
        }
        pp.setFillRule(Qt::WindingFill);
        g->drawPath(pp);
        const double line = qMax(1.0, em * sy / 16);
        if (s.font.underline) g->fillRect(QRectF(x * sx, y * sy + line, total * sx, line), s.textColor);
        if (s.font.strike) g->fillRect(QRectF(x * sx, y * sy - em * sy * 0.3, total * sx, line), s.textColor);
        g->restore();
        if (s.align & 1) s.pos.rx() += total;
        if (!shown.trimmed().isEmpty()) drawn++;
    }

    void image(const QImage &img, const QRectF &dst, const QRectF &src, quint32 rop) {
        if (dst.width() == 0 || dst.height() == 0) return;
        const QTransform t = logical();
        const QPointF a = t.map(dst.topLeft()), b = t.map(dst.bottomRight());
        const QRectF to(QPointF(qMin(a.x(), b.x()), qMin(a.y(), b.y())), QPointF(qMax(a.x(), b.x()), qMax(a.y(), b.y())));
        drawn++;
        if (img.isNull()) {
            if (rop == 0x00F00021) g->fillRect(to, s.brush);
            else if (rop == 0x00000042) g->fillRect(to, Qt::black);
            else if (rop == 0x00FF0062) g->fillRect(to, Qt::white);
            return;
        }
        QImage part = img;
        if (!src.isEmpty() && src != QRectF(img.rect())) part = img.copy(src.toRect());
        const bool mx = (dst.width() < 0) != (a.x() > b.x()), my = (dst.height() < 0) != (a.y() > b.y());
        if (mx || my) part = part.mirrored(mx, my);
        g->save();
        if (rop == 0x008800C6) g->setCompositionMode(QPainter::CompositionMode_Multiply);
        else if (rop == 0x00EE0086 || rop == 0x00660046) g->setCompositionMode(QPainter::CompositionMode_Screen);
        g->setRenderHint(QPainter::SmoothPixmapTransform);
        g->drawImage(to, part);
        g->restore();
    }

    void select(quint32 index) {
        if (index & 0x80000000u) {  // đối tượng có sẵn
            const int k = index & 0x7fffffff;
            const QColor grays[] = {Qt::white, QColor(192, 192, 192), QColor(128, 128, 128), QColor(64, 64, 64), Qt::black};
            if (k <= 4) s.brush = QBrush(grays[k]);
            else if (k == 5) s.brush = Qt::NoBrush;
            else if (k == 6) s.pen = QPen(Qt::white, 0);
            else if (k == 7) s.pen = QPen(Qt::black, 0);
            else if (k == 8) s.pen = QPen(Qt::NoPen);
            else if (k >= 10) s.font = Font();
            return;
        }
        if (index >= quint32(objects.size())) return;
        const Obj &o = objects[index];
        if (o.kind == 1) s.pen = o.pen;
        else if (o.kind == 2) s.brush = o.brush;
        else if (o.kind == 3) s.font = o.font;
    }

    static QColor color(quint32 c) { return QColor(c & 0xff, (c >> 8) & 0xff, (c >> 16) & 0xff); }
    static QPen makePen(quint32 style, double width, quint32 c) {
        QPen p(color(c), width);
        switch (style & 0x0f) {
            case 1: p.setStyle(Qt::DashLine); break;
            case 2: p.setStyle(Qt::DotLine); break;
            case 3: p.setStyle(Qt::DashDotLine); break;
            case 4: p.setStyle(Qt::DashDotDotLine); break;
            case 5: p.setStyle(Qt::NoPen); break;
        }
        p.setCapStyle((style & 0xf00) == 0x200 ? Qt::FlatCap : (style & 0xf00) == 0x100 ? Qt::SquareCap : Qt::RoundCap);
        p.setJoinStyle((style & 0xf000) == 0x2000 ? Qt::MiterJoin : (style & 0xf000) == 0x1000 ? Qt::BevelJoin : Qt::RoundJoin);
        return p;
    }
    static QBrush makeBrush(quint32 style, quint32 c, int hatch) {
        if (style == 1) return Qt::NoBrush;
        if (style == 2) {
            static const Qt::BrushStyle h[] = {Qt::HorPattern, Qt::VerPattern, Qt::FDiagPattern, Qt::BDiagPattern, Qt::CrossPattern, Qt::DiagCrossPattern};
            return QBrush(color(c), h[qBound(0, hatch, 5)]);
        }
        return QBrush(color(c));
    }
    static Font logFont(const Reader &r, qsizetype at, bool wide) {
        Font f;
        const int step = wide ? 4 : 2;
        f.height = wide ? r.s32(at) : r.s16(at);
        f.escapement = wide ? r.s32(at + 2 * step) : r.s16(at + 2 * step);
        f.weight = wide ? r.s32(at + 4 * step) : r.s16(at + 4 * step);
        const qsizetype b = at + 5 * step;
        const QByteArray flags = r.mid(b, 8);
        if (flags.size() >= 4) {
            f.italic = flags[0];
            f.underline = flags[1];
            f.strike = flags[2];
            f.charset = uchar(flags[3]);
        }
        QString face;
        for (int i = 0; i < 32; i++) {
            const ushort c = wide ? r.u16(b + 8 + 2 * i) : ushort(uchar(r.mid(b + 8 + i, 1).isEmpty() ? 0 : r.mid(b + 8 + i, 1)[0]));
            if (!c) break;
            face += QChar(c);
        }
        if (!face.isEmpty()) f.face = face.startsWith('@') ? face.mid(1) : face;
        return f;
    }

    void addObject(const Obj &o) {  // WMF: lấy chỗ trống đầu tiên
        for (Obj &x : objects)
            if (!x.kind) { x = o; return; }
        if (objects.size() < 4096) objects.append(o);
    }

    void playWmf(const Reader &r, qsizetype at) {
        int records = 0;
        while (at + 6 <= r.n && records++ < 200000) {
            const quint32 size = r.u32(at);
            const quint16 fn = r.u16(at + 4);
            if (size < 3 || fn == 0 || qint64(size) * 2 > r.n - at) break;
            const qsizetype d = at + 6, end = at + qsizetype(size) * 2;
            auto pt = [&](qsizetype o) { return QPointF(r.s16(o), r.s16(o + 2)); };
            auto points = [&](qsizetype o, int count) {
                QVector<QPointF> v;
                for (int i = 0; i < count && o + 4 * i + 4 <= end; i++) v << pt(o + 4 * i);
                return v;
            };
            switch (fn) {
                case 0x020B: s.winOrg = QPointF(r.s16(d + 2), r.s16(d)); break;
                case 0x020C: if (r.s16(d) && r.s16(d + 2)) s.winExt = QSizeF(r.s16(d + 2), r.s16(d)); break;
                case 0x0102: s.bkMode = r.u16(d); break;
                case 0x0201: s.bkColor = color(r.u32(d)); break;
                case 0x0209: s.textColor = color(r.u32(d)); break;
                case 0x012E: s.align = r.u16(d); break;
                case 0x0106: s.fill = r.u16(d) == 2 ? Qt::WindingFill : Qt::OddEvenFill; break;
                case 0x02FA: { Obj o; o.kind = 1; o.pen = makePen(r.u16(d), r.s16(d + 2), r.u32(d + 6)); addObject(o); break; }
                case 0x02FC: { Obj o; o.kind = 2; o.brush = makeBrush(r.u16(d), r.u32(d + 2), r.u16(d + 6)); addObject(o); break; }
                case 0x02FB: { Obj o; o.kind = 3; o.font = logFont(r, d, false); addObject(o); break; }
                case 0x0142: case 0x01F9: { Obj o; o.kind = 2; o.brush = QBrush(Qt::gray); addObject(o); break; }
                case 0x00F7: case 0x06FF: { Obj o; o.kind = 4; addObject(o); break; }
                case 0x012D: select(r.u16(d)); break;
                case 0x01F0: if (r.u16(d) < objects.size()) objects[r.u16(d)] = Obj(); break;
                case 0x001E: if (saved.size() < 64) saved << s; break;
                case 0x0127: if (!saved.isEmpty()) { s = saved.takeLast(); } break;
                case 0x0214: moveTo(QPointF(r.s16(d + 2), r.s16(d))); break;
                case 0x0213: lineTo(QPointF(r.s16(d + 2), r.s16(d))); break;
                case 0x041B: rect(r.s16(d + 6), r.s16(d + 4), r.s16(d + 2), r.s16(d), 0); break;
                case 0x0418: rect(r.s16(d + 6), r.s16(d + 4), r.s16(d + 2), r.s16(d), 1); break;
                case 0x061C: rect(r.s16(d + 10), r.s16(d + 8), r.s16(d + 6), r.s16(d + 4), 2, r.s16(d + 2), r.s16(d)); break;
                case 0x0817: case 0x0830: case 0x081A:
                    arc(r.s16(d + 14), r.s16(d + 12), r.s16(d + 10), r.s16(d + 8), r.s16(d + 6), r.s16(d + 4), r.s16(d + 2), r.s16(d),
                        fn == 0x0817 ? 0 : fn == 0x0830 ? 1 : 2);
                    break;
                case 0x0324: poly(points(d + 2, r.s16(d)), true, false); break;
                case 0x0325: poly(points(d + 2, r.s16(d)), false, false); break;
                case 0x0538: {
                    const int n = r.u16(d);
                    qsizetype o = d + 2 + 2 * n;
                    QPainterPath pp;
                    for (int i = 0; i < n && o < end; i++) {
                        const auto v = points(o, r.u16(d + 2 + 2 * i));
                        o += 4 * v.size();
                        if (v.isEmpty()) continue;
                        pp.moveTo(map(v[0]));
                        for (int k = 1; k < v.size(); k++) pp.lineTo(map(v[k]));
                        pp.closeSubpath();
                    }
                    stroke(pp, true);
                    break;
                }
                case 0x0521: {
                    const int len = r.u16(d), pad = (len + 1) & ~1;
                    text(QPointF(r.s16(d + 4 + pad), r.s16(d + 2 + pad)), decode(r.mid(d + 2, len)), {}, false, {});
                    break;
                }
                case 0x0A32: {
                    const QPointF p0(r.s16(d + 2), r.s16(d));
                    const int len = r.u16(d + 4), opt = r.u16(d + 6);
                    qsizetype o = d + 8;
                    QRectF box;
                    if (opt & 6) { box = QRectF(pt(o), pt(o + 4)).normalized(); o += 8; }
                    const QByteArray raw = r.mid(o, qMin<qsizetype>(len, end - o));
                    o += (len + 1) & ~1;
                    const QString str = decode(raw);
                    QVector<double> dx;
                    if (end - o >= 2 * raw.size() && !raw.isEmpty()) {
                        for (int i = 0; i < raw.size(); i++) dx << r.s16(o + 2 * i);
                        if (str.size() != raw.size()) {  // bảng mã hai byte: gộp khoảng cách theo ký tự
                            QVector<double> merged;
                            const int n = qMax(1, int(str.size()));
                            double sum = 0;
                            for (double v : std::as_const(dx)) sum += v;
                            for (int i = 0; i < n; i++) merged << sum / n;
                            dx = merged;
                        }
                    }
                    text(p0, str, dx, opt & 2, box);
                    break;
                }
                case 0x061D: image({}, QRectF(r.s16(d + 10), r.s16(d + 8), r.s16(d + 6), r.s16(d + 4)), {}, r.u32(d)); break;
                case 0x0F43: {  // StretchDIBits
                    const QImage img = loadPackedDib(r.mid(d + 22, end - d - 22));
                    const QRectF src(r.s16(d + 12), r.s16(d + 10), r.s16(d + 8), r.s16(d + 6));
                    image(img, QRectF(r.s16(d + 20), r.s16(d + 18), r.s16(d + 16), r.s16(d + 14)), img.isNull() ? QRectF() : src, r.u32(d));
                    break;
                }
                case 0x0B41: {  // DibStretchBlt
                    if (size > 13) {
                        const QImage img = loadPackedDib(r.mid(d + 20, end - d - 20));
                        image(img, QRectF(r.s16(d + 18), r.s16(d + 16), r.s16(d + 14), r.s16(d + 12)),
                              QRectF(r.s16(d + 10), r.s16(d + 8), r.s16(d + 6), r.s16(d + 4)), r.u32(d));
                    } else
                        image({}, QRectF(r.s16(d + 16), r.s16(d + 14), r.s16(d + 12), r.s16(d + 10)), {}, r.u32(d));
                    break;
                }
                case 0x0940: {  // DibBitBlt
                    if (size > 12) {
                        const QImage img = loadPackedDib(r.mid(d + 16, end - d - 16));
                        const QRectF dst(r.s16(d + 14), r.s16(d + 12), r.s16(d + 10), r.s16(d + 8));
                        image(img, dst, QRectF(r.s16(d + 6), r.s16(d + 4), dst.width(), dst.height()), r.u32(d));
                    }
                    break;
                }
                case 0x0D33: {  // SetDIBitsToDevice
                    const QImage img = loadPackedDib(r.mid(d + 18, end - d - 18));
                    image(img, QRectF(r.s16(d + 16), r.s16(d + 14), r.s16(d + 12), r.s16(d + 10)), {}, 0x00CC0020);
                    break;
                }
                default: break;
            }
            at = end;
        }
    }

    void playEmf(const Reader &r) {
        qsizetype at = 0;
        int records = 0;
        while (at + 8 <= r.n && records++ < 300000) {
            const quint32 type = r.u32(at), size = r.u32(at + 4);
            if (size < 8 || size % 4 || size > quint32(r.n - at) || type == 14) break;
            const qsizetype d = at + 8, end = at + size;
            auto pl = [&](qsizetype o) { return QPointF(r.s32(o), r.s32(o + 4)); };
            auto points = [&](qsizetype o, qint64 count, bool small) {
                QVector<QPointF> v;
                const int step = small ? 4 : 8;
                count = qBound<qint64>(0, count, qMax<qint64>(0, (end - o) / step));
                v.reserve(count);
                for (qint64 i = 0; i < count; i++)
                    v << (small ? QPointF(r.s16(o + 4 * i), r.s16(o + 4 * i + 2)) : pl(o + 8 * i));
                return v;
            };
            auto box = [&](qsizetype o, int kind, double rw = 0, double rh = 0) { rect(r.s32(o), r.s32(o + 4), r.s32(o + 8), r.s32(o + 12), kind, rw, rh); };
            switch (type) {
                case 9: if (r.s32(d) && r.s32(d + 4)) s.winExt = QSizeF(r.s32(d), r.s32(d + 4)); break;
                case 10: s.winOrg = pl(d); break;
                case 11: if (r.s32(d) && r.s32(d + 4)) s.vpExt = QSizeF(r.s32(d), r.s32(d + 4)); break;
                case 12: s.vpOrg = pl(d); break;
                case 17: s.mapMode = r.u32(d); if (s.mapMode != 7 && s.mapMode != 8) s.mapMode = 1; break;
                case 18: s.bkMode = r.u32(d); break;
                case 19: s.fill = r.u32(d) == 2 ? Qt::WindingFill : Qt::OddEvenFill; break;
                case 22: s.align = r.u32(d); break;
                case 24: s.textColor = color(r.u32(d)); break;
                case 25: s.bkColor = color(r.u32(d)); break;
                case 27: moveTo(pl(d)); break;
                case 54: lineTo(pl(d)); break;
                case 33: if (saved.size() < 64) saved << s; break;
                case 34: {
                    for (int k = r.s32(d); k < 0 && !saved.isEmpty(); k++) s = saved.takeLast();
                    break;
                }
                case 35: case 36: {
                    const QTransform m(r.f32(d), r.f32(d + 4), r.f32(d + 8), r.f32(d + 12), r.f32(d + 16), r.f32(d + 20));
                    const quint32 mode = type == 36 ? r.u32(d + 24) : 4;
                    if (mode == 1) s.world = QTransform();
                    else if (mode == 2) s.world = m * s.world;
                    else if (mode == 3) s.world = s.world * m;
                    else s.world = m;
                    break;
                }
                case 37: select(r.u32(d)); break;
                case 40: if (r.u32(d) < quint32(objects.size())) objects[r.u32(d)] = Obj(); break;
                case 38: case 39: case 82: case 95: {
                    const quint32 i = r.u32(d);
                    if (i == 0 || i > 8192) break;
                    if (i >= quint32(objects.size())) objects.resize(i + 1);
                    Obj o;
                    if (type == 38) { o.kind = 1; o.pen = makePen(r.u32(d + 4), r.s32(d + 8), r.u32(d + 16)); }
                    else if (type == 39) { o.kind = 2; o.brush = makeBrush(r.u32(d + 4), r.u32(d + 8), r.u32(d + 12)); }
                    else if (type == 95) { o.kind = 1; o.pen = makePen(r.u32(d + 20), r.u32(d + 24), r.u32(d + 32)); }
                    else { o.kind = 3; o.font = logFont(r, d + 4, true); }
                    objects[i] = o;
                    break;
                }
                case 42: box(d, 1); break;
                case 43: box(d, 0); break;
                case 44: box(d, 2, r.s32(d + 16), r.s32(d + 20)); break;
                case 45: case 46: case 47:
                    arc(r.s32(d), r.s32(d + 4), r.s32(d + 8), r.s32(d + 12), r.s32(d + 16), r.s32(d + 20), r.s32(d + 24), r.s32(d + 28),
                        type == 45 ? 0 : type == 46 ? 1 : 2);
                    break;
                case 2: bezier(points(d + 20, r.u32(d + 16), false), false); break;
                case 85: bezier(points(d + 20, r.u32(d + 16), true), false); break;
                case 5: bezier(points(d + 20, r.u32(d + 16), false), true); break;
                case 88: bezier(points(d + 20, r.u32(d + 16), true), true); break;
                case 3: poly(points(d + 20, r.u32(d + 16), false), true, false); break;
                case 86: poly(points(d + 20, r.u32(d + 16), true), true, false); break;
                case 4: poly(points(d + 20, r.u32(d + 16), false), false, false); break;
                case 87: poly(points(d + 20, r.u32(d + 16), true), false, false); break;
                case 6: poly(points(d + 20, r.u32(d + 16), false), false, true); break;
                case 89: poly(points(d + 20, r.u32(d + 16), true), false, true); break;
                case 7: case 8: case 90: case 91: {
                    const bool small = type >= 90, close = type == 8 || type == 91;
                    const quint32 n = r.u32(d + 16);
                    if (n > (size - 32) / 4) break;
                    qsizetype o = d + 24 + 4 * qsizetype(n);
                    QPainterPath pp;
                    for (quint32 i = 0; i < n && o < end; i++) {
                        const auto v = points(o, r.u32(d + 24 + 4 * i), small);
                        o += v.size() * (small ? 4 : 8);
                        if (v.isEmpty()) continue;
                        pp.moveTo(map(v[0]));
                        for (int k = 1; k < v.size(); k++) pp.lineTo(map(v[k]));
                        if (close) pp.closeSubpath();
                    }
                    stroke(pp, close);
                    break;
                }
                case 59: path = QPainterPath(); inPath = true; break;
                case 60: inPath = false; break;
                case 61: if (inPath) path.closeSubpath(); break;
                case 62: stroke(path, true, false); path = QPainterPath(); break;
                case 63: stroke(path, true, true); path = QPainterPath(); break;
                case 64: stroke(path, false, true); path = QPainterPath(); break;
                case 68: path = QPainterPath(); inPath = false; break;
                case 83: case 84: {
                    const qsizetype t = d + 28;
                    const QPointF p0 = pl(t);
                    const quint32 n = r.u32(t + 8), off = r.u32(t + 12), opt = r.u32(t + 16), offDx = r.u32(t + 36);
                    if (n > 32768 || off >= size) break;
                    const QRectF clip = QRectF(pl(t + 20), pl(t + 28)).normalized();
                    QString str;
                    if (type == 84) for (quint32 i = 0; i < n && off + 2 * i + 2 <= size; i++) str += QChar(r.u16(at + off + 2 * i));
                    else str = decode(r.mid(at + off, qMin<qsizetype>(n, size - off)));
                    QVector<double> dx;
                    const int step = (opt & 0x2000) ? 8 : 4;
                    if (offDx && offDx < size && offDx + qint64(n) * step <= size)
                        for (quint32 i = 0; i < n; i++) dx << r.s32(at + offDx + step * i);
                    // toạ độ chữ tính theo ma trận thế giới hiện tại
                    if (opt & 0x10) break;  // chỉ số glyph của phông gốc: không đổi được sang chữ
                    if (type == 84 && (s.font.charset == 2 || isSymbolFont(s.font.face))) {
                        QString m;
                        for (const QChar c : std::as_const(str)) m += symbolText(s.font.face, c.unicode());
                        str = m;
                    }
                    text(p0, str, dx, opt & 2, (opt & 6) ? clip : QRectF());
                    break;
                }
                case 76: case 77: case 114: case 116: {  // BitBlt, StretchBlt, AlphaBlend, TransparentBlt
                    const qsizetype b = d + 16;
                    const QRectF dst(r.s32(b), r.s32(b + 4), r.s32(b + 8), r.s32(b + 12));
                    const quint32 rop = type == 76 || type == 77 ? r.u32(b + 16) : 0x00CC0020;
                    const quint32 offBmi = r.u32(b + 60 - 0), cbBmi = r.u32(b + 64), offBits = r.u32(b + 68), cbBits = r.u32(b + 72);
                    QImage img;
                    if (cbBmi && cbBits && offBmi < size && offBits < size)
                        img = loadDib(r.mid(at + offBmi, cbBmi), r.mid(at + offBits, cbBits), type == 114);
                    QRectF src;
                    if (!img.isNull()) {
                        const double sw = type == 76 ? dst.width() : r.s32(b + 76), sh = type == 76 ? dst.height() : r.s32(b + 80);
                        src = QRectF(r.s32(b + 20), r.s32(b + 24), sw > 0 ? sw : img.width(), sh > 0 ? sh : img.height());
                    }
                    image(img, dst, src, rop);
                    break;
                }
                case 81: case 80: {  // StretchDIBits, SetDIBitsToDevice
                    const qsizetype b = d + 16;
                    const quint32 offBmi = r.u32(b + 24), cbBmi = r.u32(b + 28), offBits = r.u32(b + 32), cbBits = r.u32(b + 36);
                    if (offBmi >= size || offBits >= size) break;
                    const QImage img = loadDib(r.mid(at + offBmi, cbBmi), r.mid(at + offBits, cbBits), false);
                    if (img.isNull()) break;
                    const double w = type == 81 ? r.s32(b + 48) : r.s32(b + 16), h = type == 81 ? r.s32(b + 52) : r.s32(b + 20);
                    const quint32 rop = type == 81 ? r.u32(b + 44) : 0x00CC0020;
                    QRectF src(r.s32(b + 8), r.s32(b + 12), r.s32(b + 16), r.s32(b + 20));
                    image(img, QRectF(r.s32(b), r.s32(b + 4), w, h), src, rop);
                    break;
                }
                default: break;
            }
            at = end;
        }
    }
};

}  // namespace

QImage renderMetafile(const QByteArray &bytes) {
    const Reader r{reinterpret_cast<const uchar *>(bytes.constData()), bytes.size()};
    if (r.n < 22) return {};
    const bool emf = r.u32(0) == 1 && r.n > 88 && r.u32(40) == 0x464D4520;
    const bool placeable = r.u32(0) == 0x9AC6CDD7;
    const qsizetype start = placeable ? 22 : 0;
    if (!emf && !((r.u16(start) == 1 || r.u16(start) == 2) && r.u16(start + 2) == 9)) return {};

    Player p;
    p.emf = emf;
    double wIn = 0, hIn = 0;  // cỡ thật (inch)
    QRectF source;            // EMF: vùng thiết bị cần vẽ
    if (emf) {
        const QRectF bounds(QPointF(r.s32(8), r.s32(12)), QPointF(r.s32(16) + 1, r.s32(20) + 1));
        const QRectF frame(QPointF(r.s32(24), r.s32(28)), QPointF(r.s32(32), r.s32(36)));  // 0,01 mm
        const double devW = r.s32(72), devH = r.s32(76), mmW = r.s32(80), mmH = r.s32(84);
        if (frame.width() > 0 && frame.height() > 0 && devW > 0 && devH > 0 && mmW > 0 && mmH > 0) {
            source = QRectF(frame.x() / 100 * devW / mmW, frame.y() / 100 * devH / mmH, frame.width() / 100 * devW / mmW, frame.height() / 100 * devH / mmH);
            wIn = frame.width() / 2540;
            hIn = frame.height() / 2540;
        } else {
            source = bounds;
            wIn = bounds.width() / 96;
            hIn = bounds.height() / 96;
        }
    } else {
        double l = 0, t = 0, w = 0, h = 0, inch = 1440;
        if (placeable) {
            l = r.s16(6); t = r.s16(8);
            w = r.s16(10) - l; h = r.s16(12) - t;
            if (r.u16(14)) inch = r.u16(14);
        }
        // phần lớn WMF tự đặt cửa sổ; nếu không thì lấy theo đầu tệp
        double wx = 0, wy = 0;
        for (qsizetype at = start + 18, k = 0; at + 6 <= r.n && k < 500; k++) {
            const quint32 size = r.u32(at);
            const quint16 fn = r.u16(at + 4);
            if (size < 3 || !fn || qint64(size) * 2 > r.n - at) break;
            if (fn == 0x020C) { wx = r.s16(at + 8); wy = r.s16(at + 6); break; }
            at += qsizetype(size) * 2;
        }
        if (!w || !h) { w = wx; h = wy; }
        if (!w || !h) { w = 1000; h = 1000; }
        wIn = std::abs(w) / inch;
        hIn = std::abs(h) / inch;
        p.s.winOrg = QPointF(l, t);
        p.s.winExt = QSizeF(w, h);
    }
    if (!(wIn > 0) || !(hIn > 0)) return {};
    wIn = qMin(wIn, 30.0);
    hIn = qMin(hIn, 30.0);
    double dpi = 288;
    const double biggest = qMax(wIn, hIn) * dpi;
    if (biggest > 2400) dpi *= 2400 / biggest;
    const QSize size(qMax(1, qRound(wIn * dpi)), qMax(1, qRound(hIn * dpi)));
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    if (img.isNull()) return {};
    img.fill(Qt::transparent);
    QPainter g(&img);
    g.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    p.g = &g;
    if (emf) {
        if (source.width() <= 0 || source.height() <= 0) return {};
        p.device = QTransform::fromTranslate(-source.x(), -source.y()) * QTransform::fromScale(size.width() / source.width(), size.height() / source.height());
        p.objects.resize(16);
        p.playEmf(r);
    } else {
        p.device = QTransform::fromScale(size.width(), size.height());
        p.playWmf(r, start + 18);
    }
    g.end();
    if (!p.drawn) return {};
    img.setDotsPerMeterX(qRound(dpi / 0.0254));
    img.setDotsPerMeterY(qRound(dpi / 0.0254));
    return img;
}

static QByteArray gunzip(const QByteArray &in) {
    z_stream s{};
    if (inflateInit2(&s, 16 + MAX_WBITS) != Z_OK) return {};
    QByteArray out;
    s.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(in.constData()));
    s.avail_in = in.size();
    char buf[65536];
    int rc = Z_OK;
    while (rc == Z_OK && out.size() < 64 * 1024 * 1024) {
        s.next_out = reinterpret_cast<Bytef *>(buf);
        s.avail_out = sizeof buf;
        rc = inflate(&s, Z_NO_FLUSH);
        if (rc == Z_OK || rc == Z_STREAM_END) out.append(buf, sizeof buf - s.avail_out);
    }
    inflateEnd(&s);
    return rc == Z_STREAM_END ? out : QByteArray();
}

QImage decodeImage(const QByteArray &bytes) {
    if (bytes.isEmpty()) return {};
    if (bytes.size() > 2 && uchar(bytes[0]) == 0x1f && uchar(bytes[1]) == 0x8b) return renderMetafile(gunzip(bytes));
    const QImage meta = renderMetafile(bytes);
    if (!meta.isNull()) return meta;
    QImage img;
    img.loadFromData(bytes);
    return img;
}
