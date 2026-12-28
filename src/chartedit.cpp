#include "chartedit.h"
#include "zip.h"
#include <QDomDocument>

namespace {
const char *C_NS = "http://schemas.openxmlformats.org/drawingml/2006/chart";
const char *A_NS = "http://schemas.openxmlformats.org/drawingml/2006/main";
const char *R_NS = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";

QDomElement kid(const QDomElement &e, const char *n) { return e.firstChildElement(QLatin1String(n)); }
QDomElement make(QDomDocument &d, const char *tag, const QString &val = QString()) {
    QDomElement e = d.createElement(tag);
    if (!val.isNull()) e.setAttribute("val", val);
    return e;
}
QDomElement textElement(QDomDocument &d, const char *tag, const QString &text) {
    QDomElement e = d.createElement(tag);
    e.appendChild(d.createTextNode(text));
    return e;
}
QString column(int i) {  // 0 -> A
    QString s;
    for (i += 1; i > 0; i = (i - 1) / 26) s.prepend(QChar('A' + (i - 1) % 26));
    return s;
}
bool number(const QString &s, double *v = nullptr) {
    bool ok = false;
    QString t = s.trimmed();
    if (t.count(',') == 1 && !t.contains('.')) t.replace(',', '.');  // dấu phẩy thập phân
    const double x = t.toDouble(&ok);
    if (ok && std::isfinite(x)) { if (v) *v = x; return true; }
    return false;
}

QDomElement chartRoot(const QDomDocument &d) { return kid(d.documentElement(), "c:chart"); }
QVector<QDomElement> groups(const QDomDocument &d) {
    QVector<QDomElement> out;
    for (auto e = kid(chartRoot(d), "c:plotArea").firstChildElement(); !e.isNull(); e = e.nextSiblingElement())
        if (e.tagName().endsWith("Chart")) out << e;
    return out;
}
QVector<QDomElement> seriesOf(const QDomDocument &d) {
    QVector<QDomElement> out;
    for (const QDomElement &g : groups(d))
        for (auto s = kid(g, "c:ser"); !s.isNull(); s = s.nextSiblingElement("c:ser")) out << s;
    return out;
}
// các điểm của c:cat, c:val, c:xVal, c:yVal
QStringList points(const QDomElement &holder) {
    QDomElement c = kid(kid(holder, "c:numRef"), "c:numCache");
    if (c.isNull()) c = kid(kid(holder, "c:strRef"), "c:strCache");
    if (c.isNull()) c = kid(holder, "c:numLit");
    if (c.isNull()) c = kid(holder, "c:strLit");
    QStringList out;
    const int n = qBound(0, kid(c, "c:ptCount").attribute("val").toInt(), 2000);
    for (int i = 0; i < n; i++) out << QString();
    for (auto p = kid(c, "c:pt"); !p.isNull(); p = p.nextSiblingElement("c:pt")) {
        const int i = p.attribute("idx").toInt();
        if (i < 0 || i >= 2000) continue;
        while (out.size() <= i) out << QString();
        out[i] = kid(p, "c:v").text();
    }
    return out;
}
QString formatOf(const QDomElement &holder) {
    const QDomElement c = kid(kid(holder, "c:numRef"), "c:numCache");
    return kid(c.isNull() ? kid(holder, "c:numLit") : c, "c:formatCode").text();
}
// <c:numRef|c:strRef> trỏ vào Sheet1 kèm bộ nhớ đệm
QDomElement reference(QDomDocument &d, bool numeric, const QString &formula, const QStringList &values, const QString &format) {
    QDomElement ref = make(d, numeric ? "c:numRef" : "c:strRef"), cache = make(d, numeric ? "c:numCache" : "c:strCache");
    ref.appendChild(textElement(d, "c:f", formula));
    if (numeric) cache.appendChild(textElement(d, "c:formatCode", format.isEmpty() ? QStringLiteral("General") : format));
    cache.appendChild(make(d, "c:ptCount", QString::number(values.size())));
    for (int i = 0; i < values.size(); i++) {
        QString v = values[i];
        if (numeric) {
            double x;
            if (!number(v, &x)) continue;
            v = QString::number(x, 'g', 15);
        }
        QDomElement p = make(d, "c:pt");
        p.setAttribute("idx", i);
        p.appendChild(textElement(d, "c:v", v));
        cache.appendChild(p);
    }
    ref.appendChild(cache);
    return ref;
}
// thay nội dung c:tag trong chuỗi; chưa có thì thêm trước phần tử đầu tiên thuộc danh sách "before"
void setPart(QDomDocument &d, QDomElement ser, const char *tag, const QDomElement &content, const QStringList &before) {
    QDomElement holder = make(d, tag);
    holder.appendChild(content);
    const QDomElement old = kid(ser, tag);
    if (!old.isNull()) { ser.replaceChild(holder, old); return; }
    for (auto e = ser.firstChildElement(); !e.isNull(); e = e.nextSiblingElement())
        if (before.contains(e.tagName())) { ser.insertBefore(holder, e); return; }
    ser.appendChild(holder);
}
void setTitle(QDomDocument &d, const QString &title) {
    QDomElement chart = chartRoot(d);
    const QDomElement old = kid(chart, "c:title");
    QDomElement deleted = kid(chart, "c:autoTitleDeleted");
    if (title.isEmpty()) {
        if (!old.isNull()) chart.removeChild(old);
    } else {
        QDomElement t = make(d, "c:title"), tx = make(d, "c:tx"), rich = make(d, "c:rich");
        rich.appendChild(make(d, "a:bodyPr"));
        const QStringList lines = title.split('\n');
        // giữ kiểu chữ của tiêu đề cũ
        const QDomElement oldPr = old.elementsByTagName("a:rPr").at(0).toElement();
        const QDomElement oldPara = kid(old, "c:txPr").isNull() ? old.elementsByTagName("a:pPr").at(0).toElement()
                                                               : kid(kid(kid(old, "c:txPr"), "a:p"), "a:pPr");
        for (const QString &line : lines) {
            QDomElement p = make(d, "a:p"), r = make(d, "a:r");
            if (!oldPara.isNull()) p.appendChild(oldPara.cloneNode(true));
            if (!oldPr.isNull()) r.appendChild(oldPr.cloneNode(true));
            r.appendChild(textElement(d, "a:t", line));
            p.appendChild(r);
            rich.appendChild(p);
        }
        tx.appendChild(rich);
        t.appendChild(tx);
        for (const char *keep : {"c:layout", "c:overlay", "c:spPr"})
            if (!kid(old, keep).isNull()) t.appendChild(kid(old, keep).cloneNode(true));
        if (kid(t, "c:overlay").isNull()) t.appendChild(make(d, "c:overlay", "0"));
        if (old.isNull()) chart.insertBefore(t, chart.firstChild());
        else chart.replaceChild(t, old);
    }
    if (deleted.isNull()) {
        deleted = make(d, "c:autoTitleDeleted", "0");
        const QDomElement after = kid(chart, "c:title");
        if (after.isNull()) chart.insertBefore(deleted, chart.firstChild());
        else chart.insertAfter(deleted, after);
    }
    deleted.setAttribute("val", title.isEmpty() ? "1" : "0");
}
QString titleText(const QDomDocument &d) {
    const QDomElement tx = kid(kid(chartRoot(d), "c:title"), "c:tx");
    if (!kid(tx, "c:strRef").isNull()) return kid(kid(kid(kid(tx, "c:strRef"), "c:strCache"), "c:pt"), "c:v").text();
    const auto ps = tx.elementsByTagName("a:p");
    QStringList lines;
    for (int i = 0; i < ps.size(); i++) {
        const auto ts = ps.at(i).toElement().elementsByTagName("a:t");
        QString line;
        for (int j = 0; j < ts.size(); j++) line += ts.at(j).toElement().text();
        lines << line;
    }
    return lines.join('\n');
}
}  // namespace

bool readChartData(const QByteArray &xml, ChartData &out) {
    QDomDocument d;
    if (xml.size() > 4000000 || !d.setContent(xml)) return false;
    const auto gs = groups(d);
    if (gs.isEmpty()) return false;
    static const QStringList ok{"c:barChart", "c:bar3DChart", "c:lineChart", "c:line3DChart", "c:areaChart", "c:area3DChart", "c:pieChart",
                                "c:pie3DChart", "c:doughnutChart", "c:ofPieChart", "c:radarChart", "c:scatterChart"};
    int scatter = 0;
    for (const QDomElement &g : gs) {
        if (!ok.contains(g.tagName())) return false;
        scatter += g.tagName() == "c:scatterChart";
    }
    if (scatter && scatter != gs.size()) return false;
    const auto series = seriesOf(d);
    if (series.isEmpty() || series.size() > 100) return false;
    ChartData r;
    r.scatter = scatter;
    r.pie = gs[0].tagName().contains("ie") && (gs[0].tagName().contains("pie") || gs[0].tagName() == "c:ofPieChart");
    r.title = titleText(d);
    const char *catTag = scatter ? "c:xVal" : "c:cat", *valTag = scatter ? "c:yVal" : "c:val";
    int rows = 0;
    for (const QDomElement &s : series) {
        if (!kid(kid(s, catTag), "c:multiLvlStrRef").isNull()) return false;  // nhãn nhiều tầng
        const QStringList cats = points(kid(s, catTag)), vals = points(kid(s, valTag));
        // phân tán: các chuỗi phải dùng chung trục X thì mới bày được thành một bảng
        if (scatter && !r.categories.isEmpty() && !cats.isEmpty() && cats != r.categories) return false;
        if (cats.size() > r.categories.size()) r.categories = cats;
        const QDomElement tx = kid(s, "c:tx");
        QString name = kid(tx, "c:v").text();
        if (name.isEmpty()) {
            const auto v = tx.elementsByTagName("c:v");
            if (!v.isEmpty()) name = v.at(0).toElement().text();
        }
        r.names << name;
        r.values << vals;
        rows = qMax(rows, int(qMax(cats.size(), vals.size())));
    }
    while (r.categories.size() < rows) r.categories << QString::number(r.categories.size() + 1);
    for (QStringList &v : r.values)
        while (v.size() < rows) v << QString();
    out = r;
    return true;
}

QByteArray writeChartData(const QByteArray &xml, const ChartData &data) {
    QDomDocument d;
    if (!d.setContent(xml)) return {};
    auto series = seriesOf(d);
    if (series.isEmpty()) return {};
    // bớt hoặc thêm chuỗi
    while (series.size() > qMax(1, int(data.values.size()))) {
        QDomElement s = series.takeLast();
        s.parentNode().removeChild(s);
    }
    int next = 0;
    for (const QDomElement &s : std::as_const(series)) next = qMax(next, kid(s, "c:idx").attribute("val").toInt() + 1);
    while (series.size() < data.values.size()) {
        QDomElement s = series.last().cloneNode(true).toElement();
        for (const char *own : {"c:spPr", "c:dPt", "c:extLst"})
            while (!kid(s, own).isNull()) s.removeChild(kid(s, own));
        QDomElement marker = kid(s, "c:marker");
        if (!marker.isNull() && !kid(marker, "c:spPr").isNull()) marker.removeChild(kid(marker, "c:spPr"));
        kid(s, "c:idx").setAttribute("val", next);
        kid(s, "c:order").setAttribute("val", next);
        next++;
        series.last().parentNode().insertAfter(s, series.last());
        series << s;
    }
    const int rows = data.categories.size();
    const char *catTag = data.scatter ? "c:xVal" : "c:cat", *valTag = data.scatter ? "c:yVal" : "c:val";
    bool numericCats = rows > 0;
    for (const QString &c : data.categories) numericCats = numericCats && number(c);
    const bool wasNumeric = !kid(kid(series[0], catTag), "c:numRef").isNull() || !kid(kid(series[0], catTag), "c:numLit").isNull();
    const QString catFormat = formatOf(kid(series[0], catTag));
    const bool asNumber = numericCats && (data.scatter || wasNumeric);
    for (int i = 0; i < series.size(); i++) {
        QDomElement s = series[i];
        const QString col = column(i + 1), last = QString::number(rows + 1);
        setPart(d, s, "c:tx", reference(d, false, "Sheet1!$" + col + "$1", {data.names.value(i)}, {}),
                {"c:spPr", "c:invertIfNegative", "c:pictureOptions", "c:marker", "c:explosion", "c:dPt", "c:dLbls", "c:trendline", "c:errBars", "c:cat", "c:val", "c:xVal", "c:yVal", "c:shape", "c:smooth", "c:extLst"});
        setPart(d, s, catTag, reference(d, asNumber, "Sheet1!$A$2:$A$" + last, data.categories, catFormat), {valTag, "c:smooth", "c:shape", "c:extLst"});
        const QString format = formatOf(kid(s, valTag));
        setPart(d, s, valTag, reference(d, true, "Sheet1!$" + col + "$2:$" + col + "$" + last, data.values.value(i), format), {"c:shape", "c:smooth", "c:bubbleSize", "c:extLst"});
        for (auto p = kid(s, "c:dPt"); !p.isNull();) {  // điểm không còn nữa thì bỏ định dạng riêng của nó
            const QDomElement after = p.nextSiblingElement("c:dPt");
            if (kid(p, "c:idx").attribute("val").toInt() >= rows) s.removeChild(p);
            p = after;
        }
    }
    if (data.title != titleText(d)) setTitle(d, data.title);
    QDomElement root = d.documentElement();
    if (!kid(root, "c:externalData").isNull()) root.removeChild(kid(root, "c:externalData"));
    QDomElement ext = make(d, "c:externalData");
    ext.setAttribute("r:id", "rIdTvData");
    ext.appendChild(make(d, "c:autoUpdate", "0"));
    if (!root.hasAttribute("xmlns:r")) root.setAttribute("xmlns:r", R_NS);
    QDomElement before = kid(root, "c:printSettings");
    if (before.isNull()) before = kid(root, "c:userShapes");
    if (before.isNull()) before = kid(root, "c:extLst");
    if (before.isNull()) root.appendChild(ext);
    else root.insertBefore(ext, before);
    return d.toByteArray(-1);
}

QByteArray newChartXml(int type, const ChartData &data) {
    const bool pie = type == 4 || type == 5, scatter = type == 6;
    static const char *tags[] = {"barChart", "barChart", "lineChart", "areaChart", "pieChart", "doughnutChart", "scatterChart"};
    const QString tag = tags[qBound(0, type, 6)];
    QString g = "<c:" + tag + ">";
    if (type <= 1) g += QString("<c:barDir val=\"%1\"/><c:grouping val=\"clustered\"/>").arg(type == 0 ? "col" : "bar");
    else if (type == 2 || type == 3) g += "<c:grouping val=\"standard\"/>";
    else if (scatter) g += "<c:scatterStyle val=\"lineMarker\"/>";
    g += QString("<c:varyColors val=\"%1\"/><c:ser><c:idx val=\"0\"/><c:order val=\"0\"/>").arg(pie ? 1 : 0);
    if (scatter) g += "<c:spPr><a:ln w=\"19050\"><a:noFill/></a:ln></c:spPr>";
    g += "</c:ser>";
    if (pie) g += "<c:dLbls><c:showLegendKey val=\"0\"/><c:showVal val=\"0\"/><c:showCatName val=\"0\"/><c:showSerName val=\"0\"/><c:showPercent val=\"1\"/><c:showBubbleSize val=\"0\"/></c:dLbls>";
    if (type <= 1) g += "<c:gapWidth val=\"150\"/>";
    if (type == 2) g += "<c:marker val=\"1\"/>";
    if (pie) g += "<c:firstSliceAng val=\"0\"/>";
    if (type == 5) g += "<c:holeSize val=\"55\"/>";
    if (!pie) g += "<c:axId val=\"1001\"/><c:axId val=\"1002\"/>";
    g += "</c:" + tag + ">";
    auto axis = [](const char *kind, int id, int cross, const char *pos, bool grid, const char *extra) {
        return QString("<c:%1><c:axId val=\"%2\"/><c:scaling><c:orientation val=\"minMax\"/></c:scaling><c:delete val=\"0\"/><c:axPos val=\"%3\"/>%4"
                       "<c:numFmt formatCode=\"General\" sourceLinked=\"1\"/><c:majorTickMark val=\"out\"/><c:minorTickMark val=\"none\"/><c:tickLblPos val=\"nextTo\"/>"
                       "<c:crossAx val=\"%5\"/><c:crosses val=\"autoZero\"/>%6</c:%1>")
            .arg(kind).arg(id).arg(pos, grid ? "<c:majorGridlines/>" : "").arg(cross).arg(extra);
    };
    QString axes;
    if (scatter)
        axes = axis("valAx", 1001, 1002, "b", false, "<c:crossBetween val=\"midCat\"/>") + axis("valAx", 1002, 1001, "l", true, "<c:crossBetween val=\"midCat\"/>");
    else if (!pie)
        axes = axis("catAx", 1001, 1002, type == 1 ? "l" : "b", false, "<c:auto val=\"1\"/><c:lblAlgn val=\"ctr\"/><c:lblOffset val=\"100\"/>") +
               axis("valAx", 1002, 1001, type == 1 ? "b" : "l", true, "<c:crossBetween val=\"between\"/>");
    const QString xml = QString("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                                "<c:chartSpace xmlns:c=\"%1\" xmlns:a=\"%2\" xmlns:r=\"%3\"><c:roundedCorners val=\"0\"/><c:chart><c:autoTitleDeleted val=\"1\"/>"
                                "<c:plotArea><c:layout/>").arg(C_NS, A_NS, R_NS) +
                        g + axes + "</c:plotArea><c:legend><c:legendPos val=\"b\"/><c:overlay val=\"0\"/></c:legend><c:plotVisOnly val=\"1\"/>"
                        "<c:dispBlanksAs val=\"gap\"/></c:chart></c:chartSpace>";
    ChartData d = data;
    d.scatter = scatter;
    d.pie = pie;
    if (pie) { d.values = d.values.mid(0, 1); d.names = d.names.mid(0, 1); }
    QDomDocument made;
    if (!made.setContent(writeChartData(xml.toUtf8(), d))) return {};
    // ghi màu rõ ràng: thiếu nó, vài chương trình vẽ cột và hình tròn trong suốt
    auto solid = [&](int i) {
        // màu cố định: tài liệu mới không có bộ chủ đề để tra accent1…
        static const char *palette[] = {"4472C4", "ED7D31", "A5A5A5", "FFC000", "5B9BD5", "70AD47", "264478", "9E480E", "636363", "997300", "255E91", "43682B"};
        QDomElement fill = make(made, "a:solidFill"), color = make(made, "a:srgbClr", palette[i % 12]);
        fill.appendChild(color);
        return fill;
    };
    auto series = seriesOf(made);
    for (int i = 0; i < series.size(); i++) {
        QDomElement ser = series[i];
        const QDomElement after = kid(ser, "c:tx");
        if (pie) {
            QDomElement at = after;
            for (int k = 0; k < d.categories.size(); k++) {
                QDomElement pt = make(made, "c:dPt"), sp = make(made, "c:spPr");
                pt.appendChild(make(made, "c:idx", QString::number(k)));
                pt.appendChild(make(made, "c:bubble3D", "0"));
                sp.appendChild(solid(k));
                pt.appendChild(sp);
                ser.insertAfter(pt, at);
                at = pt;
            }
            continue;
        }
        QDomElement sp = kid(ser, "c:spPr"), line = make(made, "a:ln");
        if (sp.isNull()) { sp = make(made, "c:spPr"); ser.insertAfter(sp, after); }
        while (!sp.firstChild().isNull()) sp.removeChild(sp.firstChild());
        if (type == 2 || scatter) {
            line.setAttribute("w", "28575");
            if (scatter) line.appendChild(make(made, "a:noFill"));
            else line.appendChild(solid(i));
            sp.appendChild(line);
            QDomElement marker = make(made, "c:marker"), msp = make(made, "c:spPr"), size = make(made, "c:size", "7");
            marker.appendChild(make(made, "c:symbol", "circle"));
            marker.appendChild(size);
            msp.appendChild(solid(i));
            marker.appendChild(msp);
            ser.insertAfter(marker, sp);
        } else {
            sp.appendChild(solid(i));
            if (type <= 1) ser.insertAfter(make(made, "c:invertIfNegative", "0"), sp);
        }
        if (type == 2 || scatter) ser.appendChild(make(made, "c:smooth", "0"));
    }
    return made.toByteArray(-1);
}

QByteArray chartWorkbook(const ChartData &d) {
    auto cell = [](int col, int row, const QString &v, bool numeric) {
        const QString at = column(col) + QString::number(row);
        double x;
        if (v.isEmpty()) return QString();
        if (numeric && number(v, &x)) return "<c r=\"" + at + "\"><v>" + QString::number(x, 'g', 15) + "</v></c>";
        return "<c r=\"" + at + "\" t=\"inlineStr\"><is><t xml:space=\"preserve\">" + v.toHtmlEscaped() + "</t></is></c>";
    };
    QString rows = "<row r=\"1\">";
    for (int s = 0; s < d.names.size(); s++) rows += cell(s + 1, 1, d.names[s], false);
    rows += "</row>";
    for (int r = 0; r < d.categories.size(); r++) {
        rows += "<row r=\"" + QString::number(r + 2) + "\">" + cell(0, r + 2, d.categories[r], d.scatter);
        for (int s = 0; s < d.values.size(); s++) rows += cell(s + 1, r + 2, d.values[s].value(r), true);
        rows += "</row>";
    }
    const QString head = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>";
    const QString main = "http://schemas.openxmlformats.org/spreadsheetml/2006/main", rel = R_NS,
                  pkg = "http://schemas.openxmlformats.org/package/2006/relationships", ct = "application/vnd.openxmlformats-officedocument.spreadsheetml.";
    return zip::pack({
        {"[Content_Types].xml", (head + "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
            "<Default Extension=\"xml\" ContentType=\"application/xml\"/><Override PartName=\"/xl/workbook.xml\" ContentType=\"" + ct + "sheet.main+xml\"/>"
            "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"" + ct + "worksheet+xml\"/></Types>").toUtf8()},
        {"_rels/.rels", (head + "<Relationships xmlns=\"" + pkg + "\"><Relationship Id=\"rId1\" Type=\"" + rel + "/officeDocument\" Target=\"xl/workbook.xml\"/></Relationships>").toUtf8()},
        {"xl/workbook.xml", (head + "<workbook xmlns=\"" + main + "\" xmlns:r=\"" + rel + "\"><sheets><sheet name=\"Sheet1\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>").toUtf8()},
        {"xl/_rels/workbook.xml.rels", (head + "<Relationships xmlns=\"" + pkg + "\"><Relationship Id=\"rId1\" Type=\"" + rel + "/worksheet\" Target=\"worksheets/sheet1.xml\"/></Relationships>").toUtf8()},
        {"xl/worksheets/sheet1.xml", (head + "<worksheet xmlns=\"" + main + "\"><sheetData>" + rows + "</sheetData></worksheet>").toUtf8()}});
}
