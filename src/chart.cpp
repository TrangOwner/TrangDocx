// Trình vẽ biểu đồ OOXML tối giản. Chỉ đọc bộ nhớ đệm số liệu (strCache/numCache) nên không cần tệp Excel nhúng.
#include <QDate>
#include <QLocale>
#include <QRegularExpression>
#include "chart.h"
#include <QPainter>
#include <QPainterPath>
#include <QDomDocument>
#include <QFontMetricsF>
#include <QHash>
#include <QtMath>
#include <cmath>

namespace {

QDomElement kid(const QDomElement &e, const char *name) { return e.firstChildElement(QLatin1String(name)); }
QString valOf(const QDomElement &e, const char *name, const QString &fallback = QString()) {
    const QDomElement c = kid(e, name);
    return c.isNull() ? fallback : c.attribute("val", fallback);
}
bool flag(const QDomElement &e, const char *name) {
    const QDomElement c = kid(e, name);
    return !c.isNull() && c.attribute("val", "1") != "0" && c.attribute("val") != "false";
}

struct Palette {
    QHash<QString, QColor> theme;
    Palette(const QByteArray &xml) {
        static const char *names[] = {"dk1", "lt1", "dk2", "lt2", "accent1", "accent2", "accent3", "accent4", "accent5", "accent6"};
        static const QRgb fallback[] = {0x000000, 0xffffff, 0x44546a, 0xe7e6e6, 0x4472c4, 0xed7d31, 0xa5a5a5, 0xffc000, 0x5b9bd5, 0x70ad47};
        for (int i = 0; i < 10; i++) theme[names[i]] = QColor(fallback[i]);
        QDomDocument d;
        if (!d.setContent(xml)) return;
        const QDomElement scheme = kid(kid(d.documentElement(), "a:themeElements"), "a:clrScheme");
        for (const char *n : names) {
            const QDomElement c = scheme.firstChildElement(QString("a:") + n).firstChildElement();
            const QString hex = c.tagName() == "a:sysClr" ? c.attribute("lastClr") : c.attribute("val");
            if (hex.size() == 6) theme[n] = QColor("#" + hex);
        }
    }
    QColor accent(int i) const {
        QColor c = theme.value(QString("accent%1").arg(i % 6 + 1));
        const int round = i / 6;
        if (round % 3 == 1) c = c.darker(140);
        else if (round % 3 == 2) c = c.lighter(140);
        return c;
    }
    // màu của a:solidFill; không hợp lệ nếu không nói gì
    QColor fill(const QDomElement &spPr) const {
        QDomElement f = kid(spPr, "a:solidFill");
        if (f.isNull()) {
            const QDomElement g = kid(spPr, "a:gradFill");
            // chuyển màu tô một màu: lấy điểm dừng gần giữa nhất làm đại diện
            if (!g.isNull()) {
                int near = 1000000;
                for (auto s = kid(kid(g, "a:gsLst"), "a:gs"); !s.isNull(); s = s.nextSiblingElement("a:gs"))
                    if (const int far = qAbs(s.attribute("pos").toInt() - 50000); far < near) { near = far; f = s; }
            }
        }
        if (f.isNull()) return {};
        const QDomElement c = f.firstChildElement();
        QColor color;
        if (c.tagName() == "a:srgbClr") color = QColor("#" + c.attribute("val"));
        else if (c.tagName() == "a:schemeClr") {
            QString n = c.attribute("val");
            if (n == "tx1") n = "dk1"; else if (n == "bg1") n = "lt1"; else if (n == "tx2") n = "dk2"; else if (n == "bg2") n = "lt2";
            color = theme.value(n);
        } else if (c.tagName() == "a:prstClr") color = QColor(c.attribute("val"));
        else if (c.tagName() == "a:sysClr") color = QColor("#" + c.attribute("lastClr"));
        else if (c.tagName() == "a:scrgbClr")
            color = QColor::fromRgbF(qBound(0.0, c.attribute("r").toInt() / 100000.0, 1.0), qBound(0.0, c.attribute("g").toInt() / 100000.0, 1.0),
                                     qBound(0.0, c.attribute("b").toInt() / 100000.0, 1.0));
        if (!color.isValid()) return {};
        // shade trộn về đen, tint trộn về trắng; Office tính trên ánh sáng tuyến tính (đã bỏ gamma sRGB)
        const QDomElement shade = kid(c, "a:shade"), tint = kid(c, "a:tint");
        if (!shade.isNull() || !tint.isNull()) {
            auto linear = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
            auto srgb = [](double v) { return v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055; };
            const double ks = shade.isNull() ? 1 : qBound(0.0, shade.attribute("val").toInt() / 100000.0, 1.0);
            const double kt = tint.isNull() ? 1 : qBound(0.0, tint.attribute("val").toInt() / 100000.0, 1.0);
            auto mix = [&](double v) { return float(qBound(0.0, srgb(1 - (1 - linear(v) * ks) * kt), 1.0)); };
            color = QColor::fromRgbF(mix(color.redF()), mix(color.greenF()), mix(color.blueF()));
        }
        if (const QDomElement sat = kid(c, "a:satMod"); !sat.isNull()) {
            float h, s, l;
            color.getHslF(&h, &s, &l);
            color.setHslF(h < 0 ? 0 : h, qBound(0.0f, float(s * sat.attribute("val").toInt() / 100000.0), 1.0f), l);
        }
        const QDomElement mod = kid(c, "a:lumMod"), off = kid(c, "a:lumOff");
        if (!mod.isNull() || !off.isNull()) {
            float h, s, l;
            color.getHslF(&h, &s, &l);
            l = l * (mod.isNull() ? 100000 : mod.attribute("val").toInt()) / 100000.0 + (off.isNull() ? 0 : off.attribute("val").toInt()) / 100000.0;
            color.setHslF(h < 0 ? 0 : h, s, qBound(0.0f, l, 1.0f));
        }
        return color;
    }
};

QString richText(const QDomElement &tx) {
    QString out;
    const auto ps = tx.elementsByTagName("a:p");
    for (int i = 0; i < ps.size() && i < 20; i++) {
        const auto ts = ps.at(i).toElement().elementsByTagName("a:t");
        QString line;
        for (int j = 0; j < ts.size(); j++) line += ts.at(j).toElement().text();
        if (i && !line.isEmpty()) out += '\n';
        out += line;
    }
    return out;
}

// các điểm của một chuỗi: idx -> chữ
QVector<QString> cache(const QDomElement &ref, QString *format = nullptr) {
    QDomElement c = kid(kid(ref, "c:numRef"), "c:numCache");
    if (c.isNull()) c = kid(kid(ref, "c:strRef"), "c:strCache");
    if (c.isNull()) c = kid(ref, "c:numLit");
    if (c.isNull()) c = kid(ref, "c:strLit");
    if (c.isNull()) c = kid(kid(kid(ref, "c:multiLvlStrRef"), "c:multiLvlStrCache"), "c:lvl");
    if (format && !kid(c, "c:formatCode").isNull()) *format = kid(c, "c:formatCode").text();
    QVector<QString> out;
    int n = 0;
    if (!kid(c, "c:ptCount").isNull()) n = valOf(c, "c:ptCount").toInt();
    for (QDomElement p = kid(c, "c:pt"); !p.isNull(); p = p.nextSiblingElement("c:pt")) {
        const int i = p.attribute("idx").toInt();
        if (i < 0 || i >= 5000) continue;
        if (i >= out.size()) out.resize(i + 1);
        out[i] = kid(p, "c:v").text();
    }
    if (n > out.size() && n <= 5000) out.resize(n);
    return out;
}

QString formatNumber(double v, const QString &format) {
    if (format.contains('%')) {
        const int dec = format.section('.', 1).count('0');
        return QString::number(v * 100, 'f', dec) + "%";
    }
    if (format.contains("#,##0") || format.contains("0.")) {
        const int dec = format.contains('.') ? format.section('.', 1).count('0') : 0;
        QString s = QString::number(v, 'f', dec);
        if (format.contains("#,##")) {
            int dot = s.indexOf('.');
            if (dot < 0) dot = s.size();
            for (int i = dot - 3; i > (s.startsWith('-') ? 1 : 0); i -= 3) s.insert(i, ',');
        }
        return s;
    }
    return QString::number(v, 'g', 10);
}

struct Series {
    QString name;
    QVector<double> y, x;
    QVector<bool> has;
    QColor color, line;
    QHash<int, QColor> points;
    bool showValue = false, showPercent = false, showName = false, marker = true, noLine = false, noFill = false;
    QHash<int, QString> typed;
    int group = 0;  // nhóm biểu đồ (cột + đường)
};
struct Group {
    QString kind;  // bar line area pie doughnut scatter radar
    bool horizontal = false, stacked = false, percent = false, vary = false, secondary = false;
    QStringList axes;  // c:axId của nhóm: khác nhóm đầu thì dùng trục giá trị phụ
    double gap = 150, overlap = 0, hole = 50, first = 0;
};

double niceStep(double span, int ticks) {
    const double raw = span / qMax(1, ticks), mag = std::pow(10, std::floor(std::log10(raw)));
    const double f = raw / mag;
    return (f <= 1 ? 1 : f <= 2 ? 2 : f <= 5 ? 5 : 10) * mag;
}

// đường bao các hình dựng sẵn thường gặp trong SmartArt
QPainterPath presetPath(const QString &kind, const QRectF &r) {
    QPainterPath p;
    const double w = r.width(), h = r.height(), x = r.left(), y = r.top(), s = qMin(w, h);
    auto poly = [&](std::initializer_list<QPointF> pts) {
        p.addPolygon(QPolygonF(QVector<QPointF>(pts)));
        p.closeSubpath();
    };
    if (kind == "ellipse" || kind == "flowChartConnector") p.addEllipse(r);
    else if (kind == "roundRect" || kind.startsWith("round") || kind == "flowChartAlternateProcess") p.addRoundedRect(r, s * 0.167, s * 0.167);
    else if (kind == "triangle" || kind == "flowChartExtract") poly({{x + w / 2, y}, r.bottomRight(), r.bottomLeft()});
    else if (kind == "diamond" || kind == "flowChartDecision") poly({{x + w / 2, y}, {x + w, y + h / 2}, {x + w / 2, y + h}, {x, y + h / 2}});
    else if (kind == "hexagon") poly({{x + s / 4, y}, {x + w - s / 4, y}, {x + w, y + h / 2}, {x + w - s / 4, y + h}, {x + s / 4, y + h}, {x, y + h / 2}});
    else if (kind == "chevron") poly({{x, y}, {x + w - s / 2, y}, {x + w, y + h / 2}, {x + w - s / 2, y + h}, {x, y + h}, {x + s / 2, y + h / 2}});
    else if (kind == "homePlate") poly({{x, y}, {x + w - s / 2, y}, {x + w, y + h / 2}, {x + w - s / 2, y + h}, {x, y + h}});
    else if (kind == "rightArrow" || kind == "stripedRightArrow" || kind == "notchedRightArrow")
        poly({{x, y + h / 4}, {x + w - s / 2, y + h / 4}, {x + w - s / 2, y}, {x + w, y + h / 2}, {x + w - s / 2, y + h}, {x + w - s / 2, y + h * 3 / 4}, {x, y + h * 3 / 4}});
    else if (kind == "leftArrow")
        poly({{x + w, y + h / 4}, {x + s / 2, y + h / 4}, {x + s / 2, y}, {x, y + h / 2}, {x + s / 2, y + h}, {x + s / 2, y + h * 3 / 4}, {x + w, y + h * 3 / 4}});
    else if (kind == "downArrow")
        poly({{x + w / 4, y}, {x + w * 3 / 4, y}, {x + w * 3 / 4, y + h - s / 2}, {x + w, y + h - s / 2}, {x + w / 2, y + h}, {x, y + h - s / 2}, {x + w / 4, y + h - s / 2}});
    else if (kind == "upArrow")
        poly({{x + w / 4, y + h}, {x + w * 3 / 4, y + h}, {x + w * 3 / 4, y + s / 2}, {x + w, y + s / 2}, {x + w / 2, y}, {x, y + s / 2}, {x + w / 4, y + s / 2}});
    else if (kind == "leftRightArrow")
        poly({{x, y + h / 2}, {x + s / 2, y}, {x + s / 2, y + h / 4}, {x + w - s / 2, y + h / 4}, {x + w - s / 2, y}, {x + w, y + h / 2},
              {x + w - s / 2, y + h}, {x + w - s / 2, y + h * 3 / 4}, {x + s / 2, y + h * 3 / 4}, {x + s / 2, y + h}});
    else if (kind == "trapezoid") poly({{x + s / 4, y}, {x + w - s / 4, y}, {x + w, y + h}, {x, y + h}});
    else if (kind == "parallelogram") poly({{x + s / 4, y}, {x + w, y}, {x + w - s / 4, y + h}, {x, y + h}});
    else if (kind == "plus" || kind == "mathPlus")
        poly({{x + w / 3, y}, {x + w * 2 / 3, y}, {x + w * 2 / 3, y + h / 3}, {x + w, y + h / 3}, {x + w, y + h * 2 / 3}, {x + w * 2 / 3, y + h * 2 / 3},
              {x + w * 2 / 3, y + h}, {x + w / 3, y + h}, {x + w / 3, y + h * 2 / 3}, {x, y + h * 2 / 3}, {x, y + h / 3}, {x + w / 3, y + h / 3}});
    else if (kind == "donut") { p.addEllipse(r); p.addEllipse(r.adjusted(s / 4, s / 4, -s / 4, -s / 4)); }
    else if (kind == "circularArrow" || kind == "blockArc" || kind == "arc") {
        const QRectF o = r.adjusted(s * 0.06, s * 0.06, -s * 0.06, -s * 0.06), in = r.adjusted(s * 0.2, s * 0.2, -s * 0.2, -s * 0.2);
        p.arcMoveTo(o, 180);
        p.arcTo(o, 180, -180);
        p.arcTo(in, 0, 180);
        p.closeSubpath();
    } else if (kind == "line" || kind == "straightConnector1") { p.moveTo(r.topLeft()); p.lineTo(r.bottomRight()); }
    else p.addRect(r);
    return p;
}

}  // namespace

QColor drawingColor(const QByteArray &themeXml, const QDomElement &holder) { return Palette(themeXml).fill(holder); }

static QImage smartImpl(const QByteArray &xml, const QByteArray &themeXml, const QSizeF &sizePt, QPainter *target, bool *done) {
    QDomDocument doc;
    if (xml.size() > 4000000 || !doc.setContent(xml)) return {};
    const Palette pal(themeXml);
    const auto shapes = doc.elementsByTagName("dsp:sp");
    if (shapes.isEmpty()) return {};
    const double w = qBound(40.0, sizePt.width(), 1500.0), h = qBound(30.0, sizePt.height(), 1500.0);
    QImage img;
    QPainter own;
    if (!target) {
        const double scale = qMin(4.0, 2600 / qMax(w, h));
        img = QImage(qRound(w * scale), qRound(h * scale), QImage::Format_ARGB32_Premultiplied);
        if (img.isNull()) return {};
        img.fill(Qt::transparent);
        own.begin(&img);
        own.scale(scale, scale);
    }
    QPainter &g = target ? *target : own;
    g.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    if (done) *done = true;
    auto rectOf = [](const QDomElement &xfrm) {
        const QDomElement off = kid(xfrm, "a:off"), ext = kid(xfrm, "a:ext");
        return QRectF(off.attribute("x").toDouble() / 12700, off.attribute("y").toDouble() / 12700, ext.attribute("cx").toDouble() / 12700,
                      ext.attribute("cy").toDouble() / 12700);
    };
    for (int i = 0; i < shapes.size() && i < 500; i++) {
        const QDomElement sp = shapes.at(i).toElement(), pr = kid(sp, "dsp:spPr"), xfrm = kid(pr, "a:xfrm"), style = kid(sp, "dsp:style");
        const QRectF r = rectOf(xfrm);
        if (r.width() <= 0 && r.height() <= 0) continue;
        QColor fill = pal.fill(pr);
        if (!fill.isValid() && kid(pr, "a:noFill").isNull() && !style.isNull()) {
            QDomDocument tmp;
            const QDomElement ref = kid(style, "a:fillRef").firstChildElement();
            QDomElement holder = tmp.createElement("h"), solid = tmp.createElement("a:solidFill");
            if (!ref.isNull() && kid(style, "a:fillRef").attribute("idx", "1") != "0") {
                solid.appendChild(tmp.importNode(ref, true));
                holder.appendChild(solid);
                fill = pal.fill(holder);
            }
        }
        const QDomElement ln = kid(pr, "a:ln");
        QColor line = kid(ln, "a:noFill").isNull() ? pal.fill(ln) : QColor();
        const QString kind = kid(pr, "a:prstGeom").attribute("prst", "rect");
        g.save();
        const double rot = xfrm.attribute("rot").toDouble() / 60000;
        if (rot != 0 || xfrm.attribute("flipH") == "1" || xfrm.attribute("flipV") == "1") {
            g.translate(r.center());
            g.rotate(rot);
            g.scale(xfrm.attribute("flipH") == "1" ? -1 : 1, xfrm.attribute("flipV") == "1" ? -1 : 1);
            g.translate(-r.center());
        }
        const QPainterPath path = presetPath(kind, r);
        g.setPen(line.isValid() ? QPen(line, qBound(0.25, ln.attribute("w", "12700").toDouble() / 12700, 12.0)) : QPen(Qt::NoPen));
        g.setBrush(fill.isValid() && kind != "line" && kind != "arc" ? QBrush(fill) : QBrush(Qt::NoBrush));
        g.drawPath(path);
        g.restore();

        const QDomElement tx = kid(sp, "dsp:txBody");
        const QString text = richText(tx).trimmed();
        if (text.isEmpty()) continue;
        const QDomElement tr = kid(sp, "dsp:txXfrm");
        QRectF box = tr.isNull() ? r : rectOf(tr);
        box = box.adjusted(3, 2, -3, -2);
        const auto runs = tx.elementsByTagName("a:rPr");
        double size = 0;
        QColor color;
        for (int k = 0; k < runs.size() && !size; k++) {
            size = runs.at(k).toElement().attribute("sz").toDouble() / 100;
            color = pal.fill(runs.at(k).toElement());
        }
        if (!size) {
            const auto ends = tx.elementsByTagName("a:defRPr");
            size = ends.isEmpty() ? 12 : ends.at(0).toElement().attribute("sz", "1200").toDouble() / 100;
        }
        if (!color.isValid()) color = fill.isValid() && qGray(fill.rgb()) < 160 ? QColor(Qt::white) : QColor(Qt::black);
        const auto para = tx.elementsByTagName("a:pPr");
        const QString algn = para.isEmpty() ? QString("ctr") : para.at(0).toElement().attribute("algn", "ctr");
        const QString anchor = kid(tx, "a:bodyPr").attribute("anchor", "ctr");
        const int flags = (algn == "l" ? Qt::AlignLeft : algn == "r" ? Qt::AlignRight : Qt::AlignHCenter) |
                          (anchor == "t" ? Qt::AlignTop : anchor == "b" ? Qt::AlignBottom : Qt::AlignVCenter) | Qt::TextWordWrap;
        QFont f("Carlito");
        f.setHintingPreference(QFont::PreferNoHinting);
        // Word tự thu chữ cho vừa hình: giảm dần đến khi vừa
        for (int step = 0; step < 24; step++) {
            f.setPixelSize(100);
            QFont m = f;
            m.setPixelSize(qMax(1, qRound(size * 4)));
            const QRectF need = QFontMetricsF(m).boundingRect(QRectF(0, 0, box.width() * 4, 1e6), flags, text);
            if (need.height() <= box.height() * 4 + 1 && need.width() <= box.width() * 4 + 1) break;
            size *= 0.9;
        }
        g.save();
        g.scale(0.25, 0.25);
        f.setPixelSize(qMax(1, qRound(size * 4)));
        g.setFont(f);
        g.setPen(color);
        g.drawText(QRectF(box.x() * 4, box.y() * 4, box.width() * 4, box.height() * 4), flags, text);
        g.restore();
    }
    return img;
}

// target khác rỗng: vẽ thẳng (vector), toạ độ point; ngược lại trả về ảnh.
static QImage chartImpl(const QByteArray &xml, const QByteArray &themeXml, const QSizeF &sizePt, QPainter *target, bool *done) {
    QDomDocument doc;
    if (xml.size() > 4000000 || !doc.setContent(xml)) return {};
    const QDomElement space = doc.documentElement(), chart = kid(space, "c:chart"), plot = kid(chart, "c:plotArea");
    if (plot.isNull()) return {};
    const Palette pal(themeXml);

    QVector<Group> groups;
    QVector<Series> series;
    QVector<QString> cats;
    QString valueFormat;
    int colorIndex = 0;
    for (QDomElement g = plot.firstChildElement(); !g.isNull(); g = g.nextSiblingElement()) {
        QString tag = g.tagName();
        if (!tag.endsWith("Chart")) continue;
        Group gr;
        if (tag == "c:barChart" || tag == "c:bar3DChart") gr.kind = "bar";
        else if (tag == "c:lineChart" || tag == "c:line3DChart" || tag == "c:stockChart" || tag == "c:surfaceChart" || tag == "c:surface3DChart") gr.kind = "line";   // mặt 3D: vẽ gần đúng bằng đường
        else if (tag == "c:areaChart" || tag == "c:area3DChart") gr.kind = "area";
        else if (tag == "c:pieChart" || tag == "c:pie3DChart" || tag == "c:ofPieChart") gr.kind = "pie";
        else if (tag == "c:doughnutChart") gr.kind = "doughnut";
        else if (tag == "c:scatterChart" || tag == "c:bubbleChart") gr.kind = "scatter";
        else if (tag == "c:radarChart") gr.kind = "radar";
        else continue;
        for (auto a = kid(g, "c:axId"); !a.isNull(); a = a.nextSiblingElement("c:axId")) gr.axes << a.attribute("val");
        gr.horizontal = valOf(g, "c:barDir") == "bar";
        const QString grouping = valOf(g, "c:grouping");
        gr.percent = grouping == "percentStacked";
        gr.stacked = gr.percent || grouping == "stacked";
        gr.vary = valOf(g, "c:varyColors") == "1" || gr.kind == "pie" || gr.kind == "doughnut";
        gr.gap = valOf(g, "c:gapWidth", "150").toDouble();
        gr.overlap = valOf(g, "c:overlap", gr.stacked ? "100" : "0").toDouble();
        gr.hole = qBound(10.0, valOf(g, "c:holeSize", "50").toDouble(), 90.0);
        gr.first = valOf(g, "c:firstSliceAng", "0").toDouble();
        const QDomElement groupLabels = kid(g, "c:dLbls");
        for (QDomElement s = kid(g, "c:ser"); !s.isNull() && series.size() < 64; s = s.nextSiblingElement("c:ser")) {
            Series se;
            se.group = groups.size();
            const QDomElement tx = kid(s, "c:tx");
            const auto names = cache(tx);
            se.name = !names.isEmpty() ? names.first() : kid(tx, "c:v").text();
            const bool xy = gr.kind == "scatter";
            QString fmt;
            const auto ys = cache(kid(s, xy ? "c:yVal" : "c:val"), &fmt);
            if (valueFormat.isEmpty() || valueFormat == "General") valueFormat = fmt;
            QString catFmt;
            auto cs = cache(kid(s, xy ? "c:xVal" : "c:cat"), &catFmt);
            // trục ngày: số thứ tự ngày của Excel đổi ra ngày tháng theo mã định dạng
            if (!xy && (catFmt.contains('y', Qt::CaseInsensitive) || catFmt.contains('d', Qt::CaseInsensitive))) {
                QString f = catFmt.section(';', 0, 0);
                f.remove(QRegularExpression("\\[[^\\]]*\\]")).remove('\\').remove('"');
                f.replace('Y', 'y').replace('D', 'd').replace('m', 'M');
                for (QString &c : cs) {
                    bool ok = false;
                    const double v = c.toDouble(&ok);
                    if (ok && v > 0 && v < 2958466) c = QLocale::c().toString(QDate(1899, 12, 30).addDays(qint64(v)), f);
                }
            }
            if (cs.size() > cats.size()) cats = cs;
            for (int i = 0; i < ys.size(); i++) {
                bool ok = false;
                const double v = ys[i].toDouble(&ok);
                se.y << (ok && std::isfinite(v) ? v : 0);
                se.has << (ok && std::isfinite(v));
                if (xy) {
                    const double xv = i < cs.size() ? cs[i].toDouble(&ok) : 0;
                    se.x << (i < cs.size() && ok ? xv : i + 1);
                }
            }
            const QDomElement sp = kid(s, "c:spPr");
            se.color = pal.fill(sp);
            se.noFill = !kid(sp, "a:noFill").isNull();
            const QDomElement ln = kid(sp, "a:ln");
            se.line = pal.fill(ln);
            se.noLine = !kid(ln, "a:noFill").isNull();
            const int idx = valOf(s, "c:idx", QString::number(colorIndex)).toInt();
            colorIndex++;
            // đường, tán xạ: nét lấy màu a:ln, không nói thì màu chủ đề; a:solidFill của chuỗi không tô nét (như Word)
            if (gr.kind == "line") se.color = se.line;
            if (!se.color.isValid()) se.color = se.line.isValid() && (gr.kind == "line" || gr.kind == "scatter" || gr.kind == "radar") ? se.line : pal.accent(qMax(0, idx));
            se.marker = valOf(kid(s, "c:marker"), "c:symbol") != "none" && (gr.kind == "scatter" || !kid(s, "c:marker").isNull() || valOf(g, "c:marker") == "1");
            for (QDomElement p = kid(s, "c:dPt"); !p.isNull(); p = p.nextSiblingElement("c:dPt")) {
                const QColor c = pal.fill(kid(p, "c:spPr"));
                if (c.isValid()) se.points[valOf(p, "c:idx").toInt()] = c;
            }
            const QDomElement own = kid(s, "c:dLbls");
            const QDomElement lbl = own.isNull() ? groupLabels : own;
            if (!flag(lbl, "c:delete")) {
                se.showValue = flag(lbl, "c:showVal");
                se.showPercent = flag(lbl, "c:showPercent");
                se.showName = flag(lbl, "c:showCatName");
            }
            for (QDomElement one = kid(own, "c:dLbl"); !one.isNull(); one = one.nextSiblingElement("c:dLbl"))  // nhãn tự gõ của từng điểm
                if (const QString typed = richText(kid(one, "c:tx")); !typed.isEmpty()) se.typed[valOf(one, "c:idx").toInt()] = typed;
            series << se;
        }
        groups << gr;
    }
    if (series.isEmpty()) return {};
    int points = cats.size();
    for (const Series &s : std::as_const(series)) points = qMax(points, int(s.y.size()));
    if (!points) return {};
    while (cats.size() < points) cats << QString::number(cats.size() + 1);
    for (Series &s : series) {          // tệp thiếu xVal / chỉ số: đánh số 1, 2, 3…
        while (s.x.size() < s.y.size()) s.x << s.x.size() + 1;
        while (s.has.size() < s.y.size()) s.has << true;
    }

    const double w = qBound(40.0, sizePt.width(), 1500.0), h = qBound(30.0, sizePt.height(), 1500.0);
    QImage img;
    QPainter own;
    if (!target) {
        const double scale = qMin(4.0, 2600 / qMax(w, h));
        img = QImage(qRound(w * scale), qRound(h * scale), QImage::Format_ARGB32_Premultiplied);
        if (img.isNull()) return {};
        img.fill(Qt::white);
        own.begin(&img);
        own.scale(scale, scale);
    }
    QPainter &g = target ? *target : own;  // từ đây đơn vị là điểm (pt)
    g.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    if (target) g.fillRect(QRectF(0, 0, w, h), Qt::white);
    if (done) *done = true;

    QFont font("Carlito");
    font.setHintingPreference(QFont::PreferNoHinting);
    auto setFont = [&](double size, bool bold = false) {
        font.setPixelSize(100);
        font.setBold(bold);
        font.setPointSizeF(size * 0.75);
        QFont f = font;
        f.setPixelSize(qMax(1, qRound(size)));
        g.setFont(f);
        return f;
    };
    // biểu đồ kiểu cũ không khai định dạng chữ nào (c:txPr): Word vẽ chữ đen; kiểu mới ghi xám
    const QColor ink = xml.contains("<c:txPr>") ? QColor(89, 89, 89) : QColor(Qt::black);
    auto textW = [&](const QString &s) { return QFontMetricsF(g.font()).horizontalAdvance(s); };
    auto label = [&](const QString &s, const QRectF &r, int align, const QColor &c) {
        g.setPen(c);
        g.drawText(r, align | Qt::TextDontClip, s);
    };

    // cỡ chữ ghi trong tệp: của riêng phần tử, rồi của cả biểu đồ, cuối cùng mới đến mặc định
    const QDomElement chartSpace = chart.parentNode().toElement();
    auto ownSize = [](const QDomElement &el) {
        for (const char *tag : {"c:txPr", "c:tx"}) {
            const QDomElement t = kid(el, tag);
            if (t.isNull()) continue;
            for (const char *name : {"a:rPr", "a:defRPr"}) {
                const auto found = t.elementsByTagName(name);
                for (int i = 0; i < found.size(); i++)
                    if (const double sz = found.at(i).toElement().attribute("sz").toDouble(); sz >= 100) return qMin(sz / 100, 72.0);
            }
        }
        return 0.0;
    };
    const double chartSize = ownSize(chartSpace);
    auto sizeOf = [&](const QDomElement &el, double fallback) {
        const double own = ownSize(el);
        return own > 0 ? own : chartSize > 0 ? chartSize : fallback;
    };

    const double border = 0.75;
    if (kid(kid(kid(chartSpace, "c:spPr"), "a:ln"), "a:noFill").isNull()) {
        g.setPen(QPen(QColor(217, 217, 217), border));
        g.drawRect(QRectF(border / 2, border / 2, w - border, h - border));
    }
    QRectF area(8, 8, w - 16, h - 16);

    // tiêu đề
    QString title;
    const QDomElement t = kid(chart, "c:title");
    if (!t.isNull()) {
        title = richText(kid(t, "c:tx"));
        if (title.isEmpty()) title = cache(kid(t, "c:tx")).value(0);
        if (title.isEmpty() && series.size() == 1) title = series[0].name;
        // có chỗ cho tiêu đề mà không ghi chữ: Word đặt tên mặc định
        if (title.isEmpty() && kid(t, "c:tx").isNull() && !flag(chart, "c:autoTitleDeleted")) title = "Chart Title";
    } else if (!flag(chart, "c:autoTitleDeleted") && series.size() == 1 && !series[0].name.isEmpty())
        title = series[0].name;
    if (!title.isEmpty()) {
        const double ts = ownSize(t) > 0 ? ownSize(t) : chartSize > 0 ? chartSize * 1.2 : 14;
        // chữ đậm, màu ghi ngay trên tiêu đề
        QColor titleInk = ink;
        bool heavy = false;
        const QDomNodeList runs = t.elementsByTagName("a:rPr");
        if (!runs.isEmpty()) {
            const QDomElement rp = runs.at(0).toElement();
            heavy = rp.attribute("b") == "1";
            const QString hex = kid(kid(rp, "a:solidFill"), "a:srgbClr").attribute("val");
            if (hex.size() == 6 && QColor::isValidColorName("#" + hex)) titleInk = QColor("#" + hex);
        }
        setFont(ts, heavy);
        // tiêu đề dài hơn khung thì xuống dòng ở khoảng 4/5 bề ngang như Word
        const double wrapAt = area.width() * 0.82;
        int lines = 0;
        for (const QString &part : title.split('\n')) lines += textW(part) > area.width() * 0.95 ? qMin(4, int(std::ceil(textW(part) / wrapAt))) : 1;
        const bool wrap = lines > title.count('\n') + 1;
        label(title, QRectF(area.x() + (wrap ? (area.width() - wrapAt) / 2 : 0), area.y(), wrap ? wrapAt : area.width(), ts * 1.3 * lines),
              Qt::AlignHCenter | Qt::AlignTop | (wrap ? Qt::TextWordWrap : 0), titleInk);
        area.setTop(area.top() + ts * 1.3 * lines + 4);
    }

    // chú giải
    const bool pie = groups[0].kind == "pie" || groups[0].kind == "doughnut";
    const QDomElement legend = kid(chart, "c:legend");
    if (!legend.isNull()) {
        QVector<QPair<QString, QColor>> items;
        QVector<bool> isLine;
        if (pie)
            for (int i = 0; i < points; i++) { items.append({cats[i], series[0].points.value(i, pal.accent(i))}); isLine << false; }
        else
            for (int i = 0; i < series.size(); i++) {
                const QString kind = groups[series[i].group].kind;
                items.append({series[i].name.isEmpty() ? QString("Series%1").arg(i + 1) : series[i].name, series[i].color});
                isLine << (kind == "line" || kind == "radar");
            }
        const double ls = sizeOf(legend, 9), lh = qMax(14.0, ls * 1.55);
        setFont(ls);
        QString pos = valOf(legend, "c:legendPos", "r");
        // chú giải được kéo tay thành dải ngang: đặt theo chỗ đã kéo, không theo legendPos
        const QDomElement manual = kid(kid(legend, "c:layout"), "c:manualLayout");
        if (!manual.isNull() && valOf(manual, "c:w", "0").toDouble() > 0.6) {
            const double at = valOf(manual, "c:y", "0.5").toDouble();
            if (at > 0.6) pos = "b";
            else if (at < 0.25) pos = "t";
        }
        auto key = [&](int i, double x, double y) {
            if (isLine[i]) { g.setPen(QPen(items[i].second, 2.2)); g.drawLine(QPointF(x, y), QPointF(x + 14, y)); }
            else g.fillRect(QRectF(x + 4, y - 3, 6, 6), items[i].second);
            label(items[i].first, QRectF(x + 18, y - lh / 2 - 1, textW(items[i].first) + 4, lh + 2), Qt::AlignLeft | Qt::AlignVCenter, ink);
        };
        if (pos == "r" || pos == "l" || pos == "tr") {
            double wide = 0;
            for (const auto &it : std::as_const(items)) wide = qMax(wide, textW(it.first));
            wide = qMin(wide + 24, area.width() * 0.4);
            const int n = qMin(int(items.size()), int(area.height() / lh));
            double y = area.center().y() - n * lh / 2.0 + lh / 2;
            const double x = pos == "l" ? area.left() : area.right() - wide;
            for (int i = 0; i < n; i++, y += lh) key(i, x, y);
            if (pos == "l") area.setLeft(area.left() + wide + 6);
            else area.setRight(area.right() - wide - 6);
        } else {
            QVector<QVector<int>> rows(1);
            double used = 0;
            for (int i = 0; i < items.size(); i++) {
                const double iw = textW(items[i].first) + 26;
                if (used + iw > area.width() && !rows.last().isEmpty()) { rows.append(QVector<int>()); used = 0; }
                if (rows.size() > 6) break;
                rows.last() << i;
                used += iw;
            }
            const double tall = rows.size() * lh;
            double y = pos == "t" ? area.top() + lh / 2 : area.bottom() - tall + lh / 2;
            for (const auto &row : std::as_const(rows)) {
                double total = 0;
                for (int i : row) total += textW(items[i].first) + 26;
                double x = area.center().x() - total / 2;
                for (int i : row) { key(i, x, y); x += textW(items[i].first) + 26; }
                y += lh;
            }
            if (pos == "t") area.setTop(area.top() + tall + 4);
            else area.setBottom(area.bottom() - tall - 4);
        }
    }

    if (pie) {
        const Group &gr = groups[0];
        const int rings = gr.kind == "doughnut" ? series.size() : 1;
        const double d = qMin(area.width(), area.height()) - 8;
        if (d < 10) return img;
        const QPointF c = area.center();
        const double outer = d / 2, inner = gr.kind == "doughnut" ? outer * gr.hole / 100 : 0;
        for (int ring = 0; ring < rings; ring++) {
            const Series &s = series[ring];
            double total = 0;
            for (double v : s.y) total += qAbs(v);
            if (total <= 0) continue;
            const double r1 = inner + (outer - inner) * (ring + 1) / rings, r0 = inner + (outer - inner) * ring / rings;
            double angle = 90 - gr.first;
            for (int i = 0; i < s.y.size(); i++) {
                const double span = 360 * qAbs(s.y[i]) / total;
                if (span <= 0) continue;
                QPainterPath p;
                const QRectF o(c.x() - r1, c.y() - r1, 2 * r1, 2 * r1), in(c.x() - r0, c.y() - r0, 2 * r0, 2 * r0);
                p.arcMoveTo(o, angle);
                p.arcTo(o, angle, -span);
                if (r0 > 0) p.arcTo(in, angle - span, span);
                else p.lineTo(c);
                p.closeSubpath();
                g.setPen(QPen(Qt::white, 1));
                g.setBrush(s.points.value(i, pal.accent(i)));
                g.drawPath(p);
                angle -= span;
            }
            angle = 90 - gr.first;
            for (int i = 0; i < s.y.size(); i++) {
                const double frac = qAbs(s.y[i]) / total;
                const double mid = qDegreesToRadians(angle - 180 * frac);
                angle -= 360 * frac;
                QStringList parts;
                if (s.showName) parts << cats.value(i);
                if (s.showValue) parts << formatNumber(s.y[i], valueFormat);
                if (s.showPercent) parts << QString::number(qRound(frac * 100)) + "%";
                if (s.typed.contains(i)) parts = QStringList{s.typed.value(i)};
                if (parts.isEmpty() || frac < 0.02) continue;
                setFont(9);
                const double at = r0 > 0 ? (r0 + r1) / 2 : r1 * 0.68;
                const QPointF p(c.x() + at * std::cos(mid), c.y() - at * std::sin(mid));
                label(parts.join("; "), QRectF(p.x() - 40, p.y() - 8, 80, 16), Qt::AlignCenter, Qt::white);
            }
        }
        return img;
    }

    // ---- hệ trục ----
    const bool horizontal = groups[0].kind == "bar" && groups[0].horizontal;
    const bool xyPlot = groups[0].kind == "scatter";
    const bool percent = groups[0].percent;
    double lo = 0, hi = 0, xlo = 0, xhi = 0;
    bool first = true;
    // nhóm vẽ theo trục giá trị phụ (bên phải): biểu đồ cột + đường tỷ lệ
    bool dual = false;
    for (Group &gr : groups) {
        gr.secondary = !xyPlot && !horizontal && !gr.axes.isEmpty() && !groups[0].axes.isEmpty();
        for (const QString &a : std::as_const(gr.axes)) gr.secondary = gr.secondary && !groups[0].axes.contains(a);
        dual = dual || gr.secondary;
    }
    auto axisOf = [&](bool secondary) {
        for (const Group &gr : std::as_const(groups)) {
            if (gr.secondary != secondary) continue;
            for (auto a = kid(plot, "c:valAx"); !a.isNull(); a = a.nextSiblingElement("c:valAx"))
                if (gr.axes.contains(valOf(a, "c:axId"))) return a;
        }
        return QDomElement();
    };
    for (int gi = 0; gi < groups.size(); gi++) {
        if (groups[gi].secondary) continue;
        QVector<double> up(points, 0), down(points, 0);
        for (const Series &s : std::as_const(series)) {
            if (s.group != gi) continue;
            for (int i = 0; i < s.y.size(); i++) {
                if (!s.has[i]) continue;
                double v = s.y[i];
                if (groups[gi].stacked) {
                    double &acc = v >= 0 ? up[i] : down[i];
                    acc += v;
                    v = acc;
                }
                lo = first ? v : qMin(lo, v);
                hi = first ? v : qMax(hi, v);
                if (xyPlot) { xlo = first ? s.x[i] : qMin(xlo, s.x[i]); xhi = first ? s.x[i] : qMax(xhi, s.x[i]); }
                first = false;
            }
        }
    }
    const QString dataFormat = valueFormat;  // nhãn số liệu giữ định dạng của dữ liệu, trục mới dùng phần trăm
    if (percent) { lo = 0; hi = 1; valueFormat = "0%"; }
    // Excel/Word: các giá trị dương sát nhau (nhỏ nhất hơn 5/6 lớn nhất) thì trục không bắt đầu từ 0
    bool anyStack = false;
    for (const Group &gr : std::as_const(groups)) anyStack = anyStack || gr.stacked;
    if (!dual && !xyPlot && !percent && !anyStack && lo > 0 && hi > lo && lo > hi * 5 / 6) lo = lo - (hi - lo) / 2;
    else if (!xyPlot) lo = qMin(lo, 0.0), hi = qMax(hi, 0.0);
    else if (lo > 0 && lo < (hi - lo)) lo = 0;
    if (hi <= lo) hi = lo + 1;
    const QDomElement valAx = xyPlot ? plot.firstChildElement("c:valAx").nextSiblingElement("c:valAx")
                              : dual && !axisOf(false).isNull() ? axisOf(false) : kid(plot, "c:valAx");
    const QDomElement catAx = xyPlot ? kid(plot, "c:valAx") : !kid(plot, "c:catAx").isNull() ? kid(plot, "c:catAx") : kid(plot, "c:dateAx");
    const QDomElement scaling = kid(valAx, "c:scaling");
    double major = valOf(valAx, "c:majorUnit", "0").toDouble();
    const bool fixedLo = !kid(scaling, "c:min").isNull(), fixedHi = !kid(scaling, "c:max").isNull();
    if (fixedLo) lo = valOf(scaling, "c:min").toDouble();
    if (fixedHi) hi = valOf(scaling, "c:max").toDouble();
    if (!(hi > lo) || !std::isfinite(hi - lo)) hi = lo + 1;
    if (!(major > 0) || (hi - lo) / major > 100) major = niceStep((hi - lo) * (percent ? 1.0 : 1.05), qBound(3, int((horizontal ? area.width() : area.height()) / (horizontal ? 36 : 18)), 10));
    if (!fixedLo) lo = std::floor(lo / major + 1e-9) * major;
    if (!fixedHi) hi = percent ? 1 : std::ceil((hi + (hi - lo) * 0.05) / major - 1e-9) * major;
    if (!(hi > lo)) hi = lo + major;

    const QString axisFormat = kid(valAx, "c:numFmt").attribute("formatCode", valueFormat);
    const bool showVal = !flag(valAx, "c:delete"), showCat = !flag(catAx, "c:delete");
    const QString valTitle = richText(kid(kid(valAx, "c:title"), "c:tx")), catTitle = richText(kid(kid(catAx, "c:title"), "c:tx"));
    setFont(sizeOf(kid(valAx, "c:title"), 10));
    if (!valTitle.isEmpty()) {
        if (horizontal) {
            label(valTitle, QRectF(area.left(), area.bottom() - 14, area.width(), 14), Qt::AlignCenter, ink);
            area.setBottom(area.bottom() - 17);
        } else {
            g.save();
            g.translate(area.left() + 7, area.center().y());
            g.rotate(-90);
            label(valTitle, QRectF(-area.height() / 2, -8, area.height(), 16), Qt::AlignCenter, ink);
            g.restore();
            area.setLeft(area.left() + 18);
        }
    }
    if (!catTitle.isEmpty()) {
        if (horizontal) {
            g.save();
            g.translate(area.left() + 7, area.center().y());
            g.rotate(-90);
            label(catTitle, QRectF(-area.height() / 2, -8, area.height(), 16), Qt::AlignCenter, ink);
            g.restore();
            area.setLeft(area.left() + 18);
        } else {
            label(catTitle, QRectF(area.left(), area.bottom() - 14, area.width(), 14), Qt::AlignCenter, ink);
            area.setBottom(area.bottom() - 17);
        }
    }
    const double vs = sizeOf(valAx, 9), cs = sizeOf(catAx, 9), vh = qMax(12.0, vs * 1.35), ch = qMax(12.0, cs * 1.35);
    setFont(vs);
    double valW = 0;
    QStringList ticks;
    for (double v = lo; v <= hi + major * 0.001 && ticks.size() < 120; v += major) {
        ticks << formatNumber(qAbs(v) < major * 1e-6 ? 0 : v, axisFormat);
        valW = qMax(valW, textW(ticks.last()));
    }
    // trục phụ: thang đo riêng
    double lo2 = 0, hi2 = 0, major2 = 0, valW2 = 0;
    QStringList ticks2;
    const QDomElement valAx2 = dual ? axisOf(true) : QDomElement();
    if (dual) {
        bool begun = false;
        for (int gi = 0; gi < groups.size(); gi++) {
            if (!groups[gi].secondary) continue;
            QVector<double> up(points, 0), down(points, 0);
            for (const Series &s : std::as_const(series)) {
                if (s.group != gi) continue;
                for (int i = 0; i < s.y.size(); i++) {
                    if (!s.has[i]) continue;
                    double v = s.y[i];
                    if (groups[gi].stacked) {
                        double &acc = v >= 0 ? up[i] : down[i];
                        acc += v;
                        v = acc;
                    }
                    lo2 = begun ? qMin(lo2, v) : v;
                    hi2 = begun ? qMax(hi2, v) : v;
                    begun = true;
                }
            }
        }
        lo2 = qMin(lo2, 0.0);
        hi2 = qMax(hi2, 0.0);
        const QDomElement scale2 = kid(valAx2, "c:scaling");
        const bool fLo = !kid(scale2, "c:min").isNull(), fHi = !kid(scale2, "c:max").isNull();
        if (fLo) lo2 = valOf(scale2, "c:min").toDouble();
        if (fHi) hi2 = valOf(scale2, "c:max").toDouble();
        if (!(hi2 > lo2) || !std::isfinite(hi2 - lo2)) hi2 = lo2 + 1;
        major2 = valOf(valAx2, "c:majorUnit", "0").toDouble();
        if (!(major2 > 0) || (hi2 - lo2) / major2 > 100) major2 = niceStep((hi2 - lo2) * 1.05, qBound(3, int(area.height() / 18), 10));
        if (!fLo) lo2 = std::floor(lo2 / major2 + 1e-9) * major2;
        if (!fHi) hi2 = std::ceil((hi2 + (hi2 - lo2) * 0.05) / major2 - 1e-9) * major2;
        if (!(hi2 > lo2)) hi2 = lo2 + major2;
        const QString format2 = kid(valAx2, "c:numFmt").attribute("formatCode", "General");
        if (!flag(valAx2, "c:delete")) {
            setFont(sizeOf(valAx2, 9));
            for (double v = lo2; v <= hi2 + major2 * 0.001 && ticks2.size() < 120; v += major2) {
                ticks2 << formatNumber(qAbs(v) < major2 * 1e-6 ? 0 : v, format2);
                valW2 = qMax(valW2, textW(ticks2.last()));
            }
        }
        if (const QString title2 = richText(kid(kid(valAx2, "c:title"), "c:tx")); !title2.isEmpty()) {
            setFont(sizeOf(kid(valAx2, "c:title"), 10));
            g.save();
            g.translate(area.right() - 7, area.center().y());
            g.rotate(-90);
            label(title2, QRectF(-area.height() / 2, -8, area.height(), 16), Qt::AlignCenter, ink);
            g.restore();
            area.setRight(area.right() - 18);
        }
    }

    setFont(cs);
    double catW = 0;
    for (const QString &c : std::as_const(cats)) catW = qMax(catW, textW(c));
    const bool slanted = !horizontal && !xyPlot && catW > area.width() / points - 2;
    QRectF box = area.adjusted(showVal && !horizontal ? valW + 6 : 2, 4, -6, 0);
    if (horizontal) box = area.adjusted(showCat ? qMin(catW + 8, area.width() * 0.4) : 2, 4, -10, showVal ? -(vh + 4) : 0);
    else box.setBottom(box.bottom() - (!showCat ? 0 : slanted ? qMin(catW * 0.72 + 8, area.height() * 0.35) : ch + 4));
    // bảng số liệu dưới biểu đồ (c:dTable): hàng đầu là phân loại, mỗi chuỗi một hàng, cột thẳng với nhóm cột
    const QDomElement dTable = kid(plot, "c:dTable");
    const bool tabled = !dTable.isNull() && !horizontal && !xyPlot && points <= 60 && series.size() <= 24;
    const double rh = qMax(11.0, sizeOf(dTable, 9) * 1.4);
    double nameW = 0;
    if (tabled) {
        setFont(sizeOf(dTable, 9));
        for (int i = 0; i < series.size(); i++)
            nameW = qMax(nameW, textW(series[i].name.isEmpty() ? QString("Series%1").arg(i + 1) : series[i].name) + 18);
        nameW = qMin(nameW, area.width() * 0.4);
        box = area.adjusted(qMax(showVal ? valW + 6 : 2, nameW), 4, -6, -rh * (series.size() + 1) - 2);
    }
    if (!ticks2.isEmpty()) box.setRight(box.right() - valW2 - 2);
    if (box.width() < 10 || box.height() < 10) return img;

    auto along = [&](double v) {  // toạ độ theo trục giá trị
        const double f = (qBound(lo, v, hi) - lo) / (hi - lo);
        return horizontal ? box.left() + f * box.width() : box.bottom() - f * box.height();
    };
    const bool grid = !kid(valAx, "c:majorGridlines").isNull();
    setFont(vs);
    for (int k = 0; k < ticks.size(); k++) {
        const double at = along(lo + k * major);
        if (grid) {
            g.setPen(QPen(QColor(217, 217, 217), 0.75));
            if (horizontal) g.drawLine(QPointF(at, box.top()), QPointF(at, box.bottom()));
            else g.drawLine(QPointF(box.left(), at), QPointF(box.right(), at));
        }
        if (!showVal) continue;
        if (horizontal) label(ticks[k], QRectF(at - 40, box.bottom() + 3, 80, vh), Qt::AlignHCenter | Qt::AlignTop, ink);
        else label(ticks[k], QRectF(box.left() - valW - 6, at - vh / 2 - 1, valW + 1, vh + 2), Qt::AlignRight | Qt::AlignVCenter, ink);
    }
    if (!ticks2.isEmpty()) {
        setFont(sizeOf(valAx2, 9));
        for (int k = 0; k < ticks2.size(); k++) {
            const double at = box.bottom() - (k * major2) / (hi2 - lo2) * box.height();
            label(ticks2[k], QRectF(box.right() + 6, at - vh / 2 - 1, valW2 + 2, vh + 2), Qt::AlignLeft | Qt::AlignVCenter, ink);
        }
    }
    const double zero = along(qBound(lo, 0.0, hi));
    g.setPen(QPen(QColor(191, 191, 191), 0.9));
    if (horizontal) g.drawLine(QPointF(zero, box.top()), QPointF(zero, box.bottom()));
    else g.drawLine(QPointF(box.left(), zero), QPointF(box.right(), zero));

    const double step = (horizontal ? box.height() : box.width()) / points;
    auto centre = [&](int i) {  // tâm của nhóm thứ i trên trục phân loại (thanh ngang: xếp từ dưới lên)
        return horizontal ? box.bottom() - (i + 0.5) * step : box.left() + (i + 0.5) * step;
    };
    setFont(cs);
    if (xyPlot) {
        if (!(xhi > xlo)) xhi = xlo + 1;
        const double xstep = niceStep(xhi - xlo, qBound(3, int(box.width() / 50), 10));
        if (xlo > 0 && xlo < (xhi - xlo)) xlo = 0;
        xlo = std::floor(xlo / xstep) * xstep;
        xhi = std::ceil(xhi / xstep + 1e-9) * xstep;
        int n = 0;
        for (double v = xlo; v <= xhi + xstep * 0.001 && n < 100; v += xstep, n++)
            if (showCat) label(QString::number(v, 'g', 6), QRectF(box.left() + (v - xlo) / (xhi - xlo) * box.width() - 40, box.bottom() + 3, 80, ch),
                               Qt::AlignHCenter | Qt::AlignTop, ink);
    } else if (showCat && !tabled) {
        const int skip = slanted || horizontal ? qMax(1, int(std::ceil((cs + 2) / qMax(1.0, step)))) : 1;
        for (int i = 0; i < points; i += skip) {
            if (horizontal) label(cats[i], QRectF(area.left(), centre(i) - ch / 2 - 1, box.left() - area.left() - 5, ch + 2), Qt::AlignRight | Qt::AlignVCenter, ink);
            else if (slanted) {
                g.save();
                g.translate(centre(i), box.bottom() + 6);
                g.rotate(-45);
                label(cats[i], QRectF(-200, -ch / 2, 200, ch), Qt::AlignRight | Qt::AlignVCenter, ink);
                g.restore();
            } else label(cats[i], QRectF(centre(i) - step / 2, box.bottom() + 3, step, ch), Qt::AlignHCenter | Qt::AlignTop, ink);
        }
    }

    if (tabled) {
        setFont(sizeOf(dTable, 9));
        const double top = box.bottom(), left = box.left() - nameW, right = box.right(), bottom = top + rh * (series.size() + 1);
        const bool across = flag(dTable, "c:showHorzBorder"), down = flag(dTable, "c:showVertBorder"),
                   outline = flag(dTable, "c:showOutline");
        for (int i = 0; i < points; i++)
            label(cats[i], QRectF(centre(i) - step / 2, top, step, rh), Qt::AlignCenter, ink);
        for (int k = 0; k < series.size(); k++) {
            const Series &se = series[k];
            const double y = top + rh * (k + 1);
            if (flag(dTable, "c:showKeys")) g.fillRect(QRectF(left + 4, y + rh / 2 - 3, 6, 6), se.color);
            label(se.name.isEmpty() ? QString("Series%1").arg(k + 1) : se.name, QRectF(left + 13, y, nameW - 14, rh), Qt::AlignLeft | Qt::AlignVCenter, ink);
            for (int i = 0; i < qMin(points, int(se.y.size())); i++)
                if (se.has[i]) label(formatNumber(se.y[i], dataFormat), QRectF(centre(i) - step / 2, y, step, rh), Qt::AlignCenter, ink);
        }
        g.setPen(QPen(QColor(191, 191, 191), 0.75));
        g.setBrush(Qt::NoBrush);
        if (across)
            for (int k = 1; k <= series.size(); k++) g.drawLine(QPointF(left, top + rh * k), QPointF(right, top + rh * k));
        if (down)
            for (int i = 1; i < points; i++) g.drawLine(QPointF(box.left() + i * step, top), QPointF(box.left() + i * step, bottom));
        if (outline) {  // ô góc trên trái để trống như Excel
            g.drawLine(QPointF(left, top + rh), QPointF(left, bottom));
            g.drawLine(QPointF(left, bottom), QPointF(right, bottom));
            g.drawLine(QPointF(right, bottom), QPointF(right, top));
            g.drawLine(QPointF(box.left(), top), QPointF(box.left(), bottom));
        }
    }

    for (int gi = 0; gi < groups.size(); gi++) {
        const Group &gr = groups[gi];
        QVector<int> mine;
        for (int s = 0; s < series.size(); s++)
            if (series[s].group == gi) mine << s;
        QVector<double> sum(points, 0);
        if (gr.percent)
            for (int s : std::as_const(mine))
                for (int i = 0; i < series[s].y.size(); i++) sum[i] += qAbs(series[s].y[i]);
        QVector<double> up(points, 0), down(points, 0);
        const double keepLo = lo, keepHi = hi;
        if (gr.secondary) { lo = lo2; hi = hi2; }
        auto stack = [&](const Series &s, int i, double *base) {
            double v = i < s.y.size() ? s.y[i] : 0;
            if (gr.percent) v = sum[i] > 0 ? v / sum[i] : 0;
            double from = 0;
            if (gr.stacked) {
                double &acc = v >= 0 ? up[i] : down[i];
                from = acc;
                acc += v;
                v = acc;
            }
            if (base) *base = from;
            return v;
        };
        if (gr.kind == "bar") {
            const int n = gr.stacked ? 1 : mine.size();
            const double over = qBound(-1.0, gr.overlap / 100, 1.0);
            const double unit = n + (n - 1) * -over + qBound(0.0, gr.gap / 100, 5.0);
            const double bw = step / qMax(0.5, unit);
            const double span = bw * (n + (n - 1) * -over);
            for (int k = 0; k < mine.size(); k++) {
                const Series &s = series[mine[k]];
                for (int i = 0; i < points; i++) {
                    if (i >= s.y.size() || !s.has[i]) continue;
                    double base = 0;
                    const double v = stack(s, i, &base);
                    const int slot = gr.stacked ? 0 : k;
                    const double off = -span / 2 + slot * bw * (1 - over);
                    QRectF r;
                    if (horizontal) r = QRectF(QPointF(along(base), centre(i) - off - bw), QPointF(along(v), centre(i) - off)).normalized();
                    else r = QRectF(QPointF(centre(i) + off, along(v)), QPointF(centre(i) + off + bw, along(base))).normalized();
                    const QColor c = s.points.value(i, gr.vary && mine.size() == 1 ? pal.accent(i) : s.color);
                    if (!s.noFill) g.fillRect(r, c);
                    if (s.line.isValid() && !s.noLine) { g.setPen(QPen(s.line, 0.75)); g.setBrush(Qt::NoBrush); g.drawRect(r); }
                    if (s.showValue || s.showPercent) {
                        setFont(9);
                        const QString txt = formatNumber(i < s.y.size() ? s.y[i] : 0, dataFormat);
                        if (gr.stacked) label(txt, r, Qt::AlignCenter, Qt::white);
                        else if (horizontal) label(txt, QRectF(r.right() + 2, r.center().y() - 7, 40, 14), Qt::AlignLeft | Qt::AlignVCenter, ink);
                        else label(txt, QRectF(r.center().x() - 25, r.top() - 14, 50, 13), Qt::AlignHCenter | Qt::AlignBottom, ink);
                    }
                }
            }
        } else if (gr.kind == "radar") {
            const QPointF c = box.center();
            const double rad = qMin(box.width(), box.height()) / 2;
            for (int s : std::as_const(mine)) {
                QPolygonF poly;
                for (int i = 0; i < points; i++) {
                    const double a = qDegreesToRadians(90.0 - 360.0 * i / points), f = i < series[s].y.size() ? (series[s].y[i] - lo) / (hi - lo) : 0;
                    poly << QPointF(c.x() + rad * f * std::cos(a), c.y() - rad * f * std::sin(a));
                }
                g.setPen(QPen(series[s].color, 2));
                g.setBrush(Qt::NoBrush);
                g.drawPolygon(poly);
            }
        } else {
            for (int s : std::as_const(mine)) {
                const Series &se = series[s];
                QVector<QPointF> pts, bases;
                QVector<int> at;
                for (int i = 0; i < se.y.size(); i++) {
                    if (!se.has[i]) continue;
                    double base = 0;
                    const double v = gr.kind == "scatter" ? se.y[i] : stack(se, i, &base);
                    const double x = gr.kind == "scatter" ? box.left() + (se.x[i] - xlo) / (xhi - xlo) * box.width() : centre(i);
                    pts << QPointF(x, along(v));
                    bases << QPointF(x, along(base));
                    at << i;
                }
                if (pts.isEmpty()) continue;
                if (gr.kind == "area") {
                    QPolygonF poly(pts);
                    for (int i = bases.size() - 1; i >= 0; i--) poly << bases[i];
                    g.setPen(Qt::NoPen);
                    g.setBrush(se.color);
                    g.drawPolygon(poly);
                } else if (!se.noLine) {
                    g.setPen(QPen(se.line.isValid() ? se.line : se.color, 2.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    g.setBrush(Qt::NoBrush);
                    g.drawPolyline(QPolygonF(pts));
                }
                if (se.marker && gr.kind != "area") {
                    g.setPen(Qt::NoPen);
                    g.setBrush(se.color);
                    for (const QPointF &p : std::as_const(pts)) g.drawEllipse(p, 2.6, 2.6);
                }
                if (se.showValue) {
                    setFont(9);
                    for (int k = 0; k < pts.size(); k++)
                        label(formatNumber(se.y[at[k]], dataFormat), QRectF(pts[k].x() - 25, pts[k].y() - 15, 50, 12), Qt::AlignHCenter | Qt::AlignBottom, ink);
                }
            }
        }
        lo = keepLo;
        hi = keepHi;
    }
    return img;
}

QImage renderChart(const QByteArray &xml, const QByteArray &themeXml, const QSizeF &sizePt) {
    return chartImpl(xml, themeXml, sizePt, nullptr, nullptr);
}

bool paintChart(QPainter &g, const QByteArray &xml, const QByteArray &themeXml, const QSizeF &sizePt) {
    bool done = false;
    g.save();
    chartImpl(xml, themeXml, sizePt, &g, &done);
    g.restore();
    return done;
}

QImage renderSmartArt(const QByteArray &xml, const QByteArray &themeXml, const QSizeF &sizePt) {
    return smartImpl(xml, themeXml, sizePt, nullptr, nullptr);
}

bool paintSmartArt(QPainter &g, const QByteArray &xml, const QByteArray &themeXml, const QSizeF &sizePt) {
    bool done = false;
    g.save();
    smartImpl(xml, themeXml, sizePt, &g, &done);
    g.restore();
    return done;
}
