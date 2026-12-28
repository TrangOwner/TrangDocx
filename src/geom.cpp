#include "geom.h"
#include <QDomDocument>
#include <QFile>
#include <QHash>
#include <cmath>

namespace {
const double D = M_PI / 180 / 60000;  // đơn vị góc của DrawingML -> radian

struct Guides {
    QHash<QString, double> v;
    Guides(double w, double h) {
        const double ss = std::min(w, h), ls = std::max(w, h);
        v = {{"w", w}, {"h", h}, {"l", 0}, {"t", 0}, {"r", w}, {"b", h}, {"hc", w / 2}, {"vc", h / 2}, {"ss", ss}, {"ls", ls},
             {"cd2", 10800000}, {"cd4", 5400000}, {"cd8", 2700000}, {"3cd4", 16200000}, {"3cd8", 8100000}, {"5cd8", 13500000}, {"7cd8", 18900000}};
        for (int n : {2, 3, 4, 5, 6, 8, 10, 12, 16, 32}) {
            v.insert(QString("wd%1").arg(n), w / n);
            v.insert(QString("hd%1").arg(n), h / n);
            v.insert(QString("ssd%1").arg(n), ss / n);
        }
    }
    double get(const QString &s) const {
        bool ok = false;
        const double d = s.toDouble(&ok);
        return ok ? d : v.value(s, 0);
    }
    double eval(const QString &fmla) const {
        const QStringList t = fmla.split(' ', Qt::SkipEmptyParts);
        if (t.isEmpty()) return 0;
        const QString &op = t[0];
        const double x = t.size() > 1 ? get(t[1]) : 0, y = t.size() > 2 ? get(t[2]) : 0, z = t.size() > 3 ? get(t[3]) : 0;
        double r = 0;
        if (op == "val") r = x;
        else if (op == "*/") r = z != 0 ? x * y / z : 0;
        else if (op == "+-") r = x + y - z;
        else if (op == "+/") r = z != 0 ? (x + y) / z : 0;
        else if (op == "?:") r = x > 0 ? y : z;
        else if (op == "abs") r = std::fabs(x);
        else if (op == "at2") r = std::atan2(y, x) / D;
        else if (op == "cat2") r = x * std::cos(std::atan2(z, y));
        else if (op == "sat2") r = x * std::sin(std::atan2(z, y));
        else if (op == "cos") r = x * std::cos(y * D);
        else if (op == "sin") r = x * std::sin(y * D);
        else if (op == "tan") r = x * std::tan(y * D);
        else if (op == "max") r = std::max(x, y);
        else if (op == "min") r = std::min(x, y);
        else if (op == "mod") r = std::sqrt(x * x + y * y + z * z);
        else if (op == "pin") r = y < x ? x : y > z ? z : y;
        else if (op == "sqrt") r = x > 0 ? std::sqrt(x) : 0;
        return std::isfinite(r) ? r : 0;
    }
    void add(const QDomElement &list) {
        int n = 0;
        for (auto g = list.firstChildElement(); !g.isNull() && n < 1000; g = g.nextSiblingElement(), n++)
            v.insert(g.attribute("name"), eval(g.attribute("fmla")));
    }
};

// các phần tử có thể mang tiền tố a: (trong tệp Word) hoặc không (tệp định nghĩa)
QString local(const QDomElement &e) { return e.tagName().section(':', -1); }
QDomElement child(const QDomElement &e, const char *name) {
    for (auto c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement())
        if (local(c) == QLatin1String(name)) return c;
    return {};
}

QVector<GeomPath> build(const QDomElement &def, const QDomElement &adj, double w, double h, const QRectF &r, QRectF *textRect) {
    Guides g(w, h);
    g.add(child(def, "avLst"));
    if (!adj.isNull()) g.add(adj);
    g.add(child(def, "gdLst"));
    if (textRect) {
        const QDomElement t = child(def, "rect");
        *textRect = r;
        if (!t.isNull()) {
            const double sx = r.width() / w, sy = r.height() / h;
            const QRectF x(QPointF(r.left() + g.get(t.attribute("l")) * sx, r.top() + g.get(t.attribute("t")) * sy),
                           QPointF(r.left() + g.get(t.attribute("r")) * sx, r.top() + g.get(t.attribute("b")) * sy));
            if (x.width() > 1 && x.height() > 1) *textRect = x;
        }
    }
    QVector<GeomPath> out;
    int total = 0;
    for (auto p = child(def, "pathLst").firstChildElement(); !p.isNull() && out.size() < 64; p = p.nextSiblingElement()) {
        GeomPath gp;
        const QString fill = p.attribute("fill", "norm");
        gp.fill = fill == "none" ? 0 : fill == "lighten" ? 2 : fill == "lightenLess" ? 3 : fill == "darken" ? 4 : fill == "darkenLess" ? 5 : 1;
        gp.stroke = p.attribute("stroke", "true") != "false" && p.attribute("stroke") != "0";
        const double pw = p.attribute("w").toDouble() > 0 ? p.attribute("w").toDouble() : w;
        const double ph = p.attribute("h").toDouble() > 0 ? p.attribute("h").toDouble() : h;
        const double sx = r.width() / pw, sy = r.height() / ph;
        QPointF cur(0, 0);  // theo đơn vị của đường
        auto map = [&](const QPointF &q) { return QPointF(r.left() + q.x() * sx, r.top() + q.y() * sy); };
        auto point = [&](const QDomElement &pt) { return QPointF(g.get(pt.attribute("x")), g.get(pt.attribute("y"))); };
        for (auto c = p.firstChildElement(); !c.isNull() && total < 20000; c = c.nextSiblingElement(), total++) {
            const QString n = local(c);
            QVector<QPointF> pts;
            for (auto pt = c.firstChildElement(); !pt.isNull() && pts.size() < 3; pt = pt.nextSiblingElement()) pts << point(pt);
            if (n == "moveTo" && !pts.isEmpty()) gp.path.moveTo(map(cur = pts[0]));
            else if (n == "lnTo" && !pts.isEmpty()) gp.path.lineTo(map(cur = pts[0]));
            else if (n == "cubicBezTo" && pts.size() == 3) { gp.path.cubicTo(map(pts[0]), map(pts[1]), map(pts[2])); cur = pts[2]; }
            else if (n == "quadBezTo" && pts.size() == 2) { gp.path.quadTo(map(pts[0]), map(pts[1])); cur = pts[1]; }
            else if (n == "close") gp.path.closeSubpath();
            else if (n == "arcTo") {
                const double wr = g.get(c.attribute("wR")), hr = g.get(c.attribute("hR"));
                const double st = g.get(c.attribute("stAng")) * D;
                double sw = g.get(c.attribute("swAng")) * D;
                sw = qBound(-2 * M_PI, sw, 2 * M_PI);
                if (wr <= 0 || hr <= 0 || sw == 0) continue;
                // góc nhìn thấy -> góc tham số của elip
                auto param = [&](double a) { return std::atan2(wr * std::sin(a), hr * std::cos(a)); };
                const double t1 = param(st);
                double t2 = param(st + sw);
                if (sw > 0) while (t2 <= t1 + 1e-9) t2 += 2 * M_PI;
                else while (t2 >= t1 - 1e-9) t2 -= 2 * M_PI;
                if (std::fabs(std::fabs(sw) - 2 * M_PI) < 1e-6) t2 = t1 + sw;
                const QPointF o(cur.x() - wr * std::cos(t1), cur.y() - hr * std::sin(t1));
                const QRectF box(map({o.x() - wr, o.y() - hr}), map({o.x() + wr, o.y() + hr}));
                gp.path.arcTo(box, -t1 * 180 / M_PI, -(t2 - t1) * 180 / M_PI);
                cur = QPointF(o.x() + wr * std::cos(t2), o.y() + hr * std::sin(t2));
            }
        }
        out << gp;
    }
    return out;
}

const QHash<QString, QDomElement> &presets() {
    static QDomDocument doc;
    static QHash<QString, QDomElement> map;
    if (map.isEmpty()) {
        QFile f(":/geom/presetShapeDefinitions.xml");
        if (f.open(QIODevice::ReadOnly) && doc.setContent(f.readAll(), false))
            for (auto e = doc.documentElement().firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) map.insert(e.tagName(), e);
    }
    return map;
}
}  // namespace

QVector<GeomPath> shapeGeometry(const QDomElement &spPr, double emuW, double emuH, const QRectF &r, QRectF *textRect) {
    const double w = emuW > 0 ? emuW : 1, h = emuH > 0 ? emuH : 1;
    const QDomElement cust = child(spPr, "custGeom");
    if (!cust.isNull()) return build(cust, {}, w, h, r, textRect);
    const QDomElement prst = child(spPr, "prstGeom");
    const QString name = prst.attribute("prst", "rect");
    const auto it = presets().constFind(name);
    const QDomElement def = it != presets().constEnd() ? *it : presets().value("rect");
    return build(def, child(prst, "avLst"), w, h, r, textRect);
}

QVector<GeomPath> presetGeometry(const QString &prst, const QRectF &r) {
    const QDomElement def = presets().value(presets().contains(prst) ? prst : "rect");
    // thông số tính theo tỷ lệ nên chỉ cần cỡ tương đối
    return build(def, {}, qMax(1.0, r.width() * 12700), qMax(1.0, r.height() * 12700), r, nullptr);
}
