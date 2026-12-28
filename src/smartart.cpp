#include "smartart.h"
#include <QDomDocument>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <functional>

namespace smartart {
namespace {
const QChar SPLIT(0x21B5);

QDomElement child(const QDomElement &e, const char *name) { return e.firstChildElement(QString::fromLatin1(name)); }
QVector<QDomElement> children(const QDomElement &e, const char *name) {
    QVector<QDomElement> out;
    for (QDomElement c = child(e, name); !c.isNull(); c = c.nextSiblingElement(QString::fromLatin1(name))) out << c;
    return out;
}
bool isNode(const QDomElement &pt) {
    const QString t = pt.attribute("type", "node");
    return t == "node" || t == "asst";
}
QString paraText(const QDomElement &p) {
    QString s;
    for (QDomElement r = p.firstChildElement(); !r.isNull(); r = r.nextSiblingElement()) {
        if (r.tagName() == "a:r" || r.tagName() == "a:fld") s += child(r, "a:t").text();
        else if (r.tagName() == "a:br") s += ' ';
    }
    return s;
}
QStringList bodyTexts(const QDomElement &body) {
    QStringList out;
    for (const QDomElement &p : children(body, "a:p")) out << paraText(p);
    return out;
}
void setParaText(QDomDocument &doc, QDomElement p, const QString &text) {
    QDomElement props;
    for (QDomElement r = p.firstChildElement(); !r.isNull();) {
        const QDomElement next = r.nextSiblingElement();
        if (r.tagName() == "a:r" || r.tagName() == "a:fld" || r.tagName() == "a:br") {
            if (props.isNull()) props = child(r, "a:rPr");
            p.removeChild(r);
        }
        r = next;
    }
    if (text.isEmpty()) return;
    QDomElement run = doc.createElement("a:r");
    const QDomElement end = child(p, "a:endParaRPr");
    if (!props.isNull()) run.appendChild(props.cloneNode(true));
    else {
        QDomElement rp = doc.createElement("a:rPr");
        if (!end.isNull()) {
            const auto attrs = end.attributes();
            for (int i = 0; i < attrs.size(); i++) rp.setAttribute(attrs.item(i).nodeName(), attrs.item(i).nodeValue());
            for (QDomNode n = end.firstChild(); !n.isNull(); n = n.nextSibling()) rp.appendChild(n.cloneNode(true));
        }
        run.appendChild(rp);
    }
    QDomElement t = doc.createElement("a:t");
    t.appendChild(doc.createTextNode(text));
    run.appendChild(t);
    if (end.isNull()) p.appendChild(run);
    else p.insertBefore(run, end);
}
// thay `count` đoạn bắt đầu từ `first` bằng các dòng mới, giữ định dạng đoạn tương ứng
void replaceParas(QDomDocument &doc, QDomElement body, int first, int count, const QStringList &lines) {
    QVector<QDomElement> ps = children(body, "a:p");
    if (first < 0 || count <= 0 || first + count > ps.size()) return;
    for (int i = 0; i < lines.size(); i++) {
        if (i < count) {
            if (paraText(ps[first + i]) != lines[i]) setParaText(doc, ps[first + i], lines[i]);
        } else {
            QDomElement extra = ps[first + count - 1].cloneNode(true).toElement();
            body.insertAfter(extra, i == count ? ps[first + count - 1] : children(body, "a:p")[first + i - 1]);
            setParaText(doc, extra, lines[i]);
        }
    }
    for (int i = count - 1; i >= lines.size() && i > 0; i--) body.removeChild(ps[first + i]);
}
QString guid() { return QUuid::createUuid().toString(QUuid::WithBraces).toUpper(); }

struct Node {
    QDomElement pt, cxn;
    int level;
};
struct Model {
    QDomElement root, list, links, doc;
    QHash<QString, QDomElement> points;
    QVector<Node> nodes;  // theo thứ tự đọc
};
bool parse(const QDomDocument &dom, Model &m) {
    m.root = dom.documentElement();
    m.list = child(m.root, "dgm:ptLst");
    m.links = child(m.root, "dgm:cxnLst");
    if (m.list.isNull() || m.links.isNull()) return false;
    for (const QDomElement &pt : children(m.list, "dgm:pt")) {
        m.points.insert(pt.attribute("modelId"), pt);
        if (pt.attribute("type") == "doc") m.doc = pt;
    }
    if (m.doc.isNull()) return false;
    QHash<QString, QVector<QDomElement>> below;
    for (const QDomElement &c : children(m.links, "dgm:cxn"))
        if (c.attribute("type", "parOf") == "parOf") below[c.attribute("srcId")] << c;
    QSet<QString> seen;
    std::function<void(const QString &, int)> walk = [&](const QString &id, int level) {
        QVector<QDomElement> list = below.value(id);
        std::stable_sort(list.begin(), list.end(), [](const QDomElement &a, const QDomElement &b) { return a.attribute("srcOrd").toInt() < b.attribute("srcOrd").toInt(); });
        for (const QDomElement &c : std::as_const(list)) {
            const QString to = c.attribute("destId");
            const QDomElement pt = m.points.value(to);
            if (pt.isNull() || !isNode(pt) || seen.contains(to) || level > 8 || m.nodes.size() >= 200) continue;
            seen << to;
            m.nodes.append({pt, c, level});
            walk(to, level + 1);
        }
    };
    walk(m.doc.attribute("modelId"), 0);
    return true;
}
QString nodeText(const QDomElement &pt) { return bodyTexts(child(pt, "dgm:t")).join(SPLIT); }
void setNodeText(QDomDocument &dom, QDomElement pt, const QString &text) {
    QDomElement body = child(pt, "dgm:t");
    if (body.isNull()) {
        body = dom.createElement("dgm:t");
        body.appendChild(dom.createElement("a:bodyPr"));
        body.appendChild(dom.createElement("a:lstStyle"));
        pt.insertBefore(body, child(pt, "dgm:extLst"));
    }
    if (child(body, "a:p").isNull()) body.appendChild(dom.createElement("a:p"));
    replaceParas(dom, body, 0, children(body, "a:p").size(), text.split(SPLIT));
    child(pt, "dgm:prSet").removeAttribute("phldr");
}

// ---- bản vẽ dự phòng ----
struct Box {
    double x, y, w, h;
};
QDomElement make(QDomDocument &d, QDomElement parent, const char *name, std::initializer_list<std::pair<const char *, QString>> attrs = {}) {
    QDomElement e = d.createElement(QString::fromLatin1(name));
    for (const auto &a : attrs) e.setAttribute(QString::fromLatin1(a.first), a.second);
    parent.appendChild(e);
    return e;
}
QString emu(double pt) { return QString::number(qRound64(pt * 12700)); }
void xfrm(QDomDocument &d, QDomElement parent, const Box &b) {
    QDomElement x = make(d, parent, "a:xfrm");
    make(d, x, "a:off", {{"x", emu(b.x)}, {"y", emu(b.y)}});
    make(d, x, "a:ext", {{"cx", emu(b.w)}, {"cy", emu(b.h)}});
}
void scheme(QDomDocument &d, QDomElement parent, const char *color) { make(d, make(d, parent, "a:solidFill"), "a:schemeClr", {{"val", color}}); }
QByteArray sketch(const QByteArray &old, const QVector<Item> &items, const QString &category, const QSizeF &size) {
    QDomDocument was, d;
    QDomElement like;  // hình mẫu: hình đầu tiên có chữ
    if (was.setContent(old)) {
        const auto shapes = was.elementsByTagName("dsp:sp");
        for (int i = 0; i < shapes.size() && like.isNull(); i++) {
            const QDomElement sp = shapes.at(i).toElement();
            if (!bodyTexts(child(sp, "dsp:txBody")).join("").isEmpty()) like = sp;
        }
    }
    d.setContent(QString("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><dsp:drawing xmlns:dgm=\"http://schemas.openxmlformats.org/drawingml/2006/diagram\" "
                         "xmlns:dsp=\"http://schemas.microsoft.com/office/drawing/2008/diagram\" xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\"><dsp:spTree/></dsp:drawing>"));
    QDomElement tree = child(d.documentElement(), "dsp:spTree");
    QDomElement nv = make(d, tree, "dsp:nvGrpSpPr");
    make(d, nv, "dsp:cNvPr", {{"id", "0"}, {"name", ""}});
    make(d, nv, "dsp:cNvGrpSpPr");
    make(d, tree, "dsp:grpSpPr");

    const double w = qMax(100.0, size.width()), h = qMax(60.0, size.height());
    const bool hierarchy = category.contains("hierarchy"), cycle = category.contains("cycle");
    const bool row = category.contains("process");
    // mỗi ô: một mục cấp đầu kèm các mục con; cây tổ chức thì mỗi mục một ô
    struct Card {
        QStringList lines;
        QVector<int> depth;
        int level = 0, parent = -1;
        Box box{};
    };
    QVector<Card> cards;
    QVector<int> stack;
    for (const Item &it : items) {
        const QStringList lines = it.text.split(SPLIT);
        if (hierarchy || it.level == 0 || cards.isEmpty()) {
            Card c;
            c.level = hierarchy ? it.level : 0;
            while (stack.size() > c.level) stack.removeLast();
            c.parent = stack.isEmpty() ? -1 : stack.last();
            for (const QString &l : lines) { c.lines << l; c.depth << 0; }
            cards << c;
            stack << cards.size() - 1;
        } else
            for (const QString &l : lines) { cards.last().lines << l; cards.last().depth << it.level; }
    }
    const int n = cards.size();
    if (hierarchy) {
        int levels = 1;
        for (const Card &c : std::as_const(cards)) levels = qMax(levels, c.level + 1);
        QVector<QVector<int>> below(n);
        QVector<int> tops;
        for (int i = 0; i < n; i++)
            if (cards[i].parent < 0) tops << i; else below[cards[i].parent] << i;
        int leaves = 0;
        for (int i = 0; i < n; i++) leaves += below[i].isEmpty();
        const double step = w / qMax(1, leaves), lh = h / levels;
        double next = 0;
        std::function<double(int)> place = [&](int i) {
            double centre;
            if (below[i].isEmpty()) centre = (next++ + 0.5) * step;
            else {
                double a = 0, b = 0;
                for (int k = 0; k < below[i].size(); k++) {
                    const double c = place(below[i][k]);
                    if (k == 0) a = c;
                    b = c;
                }
                centre = (a + b) / 2;
            }
            cards[i].box = {centre - step * 0.45, cards[i].level * lh + lh * 0.15, step * 0.9, lh * 0.65};
            return centre;
        };
        for (int t : std::as_const(tops)) place(t);
    } else if (cycle && n > 2) {
        const double side = qMin(w, h), bw = side / (1 + n / 3.0) * 1.3, bh = bw * 0.6;
        for (int i = 0; i < n; i++) {
            const double a = -M_PI / 2 + 2 * M_PI * i / n;
            cards[i].box = {w / 2 + cos(a) * (w - bw) / 2 - bw / 2, h / 2 + sin(a) * (h - bh) / 2 - bh / 2, bw, bh};
        }
    } else if (row) {
        const double step = w / qMax(1, n), bh = qMin(h, qMax(step * 0.8, h * 0.45));
        for (int i = 0; i < n; i++) cards[i].box = {i * step + step * 0.05, (h - bh) / 2, step * 0.9, bh};
    } else {
        // ô nhiều dòng thì cao hơn
        double total = 0, y = 0;
        for (const Card &c : std::as_const(cards)) total += c.lines.size() + 0.8;
        for (int i = 0; i < n; i++) {
            const double step = h * (cards[i].lines.size() + 0.8) / total;
            cards[i].box = {0, y + step * 0.08, w, step * 0.84};
            y += step;
        }
    }

    auto shape = [&](const Box &b, const char *geometry) {
        QDomElement sp = make(d, tree, "dsp:sp", {{"modelId", guid()}});
        QDomElement nvs = make(d, sp, "dsp:nvSpPr");
        make(d, nvs, "dsp:cNvPr", {{"id", "0"}, {"name", ""}});
        make(d, nvs, "dsp:cNvSpPr");
        QDomElement pr = make(d, sp, "dsp:spPr");
        xfrm(d, pr, b);
        make(d, make(d, pr, "a:prstGeom", {{"prst", geometry}}), "a:avLst");
        return std::make_pair(sp, pr);
    };
    for (const Card &c : std::as_const(cards)) {  // đường nối của cây: ba đoạn chữ nhật mảnh
        if (c.parent < 0) continue;
        const Box &p = cards[c.parent].box, &b = c.box;
        const double px = p.x + p.w / 2, cx = b.x + b.w / 2, mid = (p.y + p.h + b.y) / 2;
        for (const Box &seg : {Box{px - 0.5, p.y + p.h, 1, mid - p.y - p.h}, Box{qMin(px, cx) - 0.5, mid - 0.5, qAbs(px - cx) + 1, 1}, Box{cx - 0.5, mid, 1, b.y - mid}}) {
            auto [sp, pr] = shape(seg, "rect");
            scheme(d, pr, "accent1");
        }
    }
    const QDomElement likePr = child(like, "dsp:spPr"), likeBody = child(like, "dsp:txBody");
    double pointSize = 0;
    const auto runs = likeBody.elementsByTagName("a:rPr");
    for (int i = 0; i < runs.size() && !pointSize; i++) pointSize = runs.at(i).toElement().attribute("sz").toDouble() / 100;
    if (!pointSize) pointSize = 14;
    for (const Card &c : std::as_const(cards)) {
        double longest = 1;
        for (const QString &l : c.lines) longest = qMax(longest, double(l.size()));
        const double fit = qMin((c.box.h - 6) / (qMax(1, int(c.lines.size())) * 1.3), (c.box.w - 8) * 2.6 / (longest * 1.2));
        const int sz = qRound(qBound(7.0, qMin(pointSize, fit), 40.0) * 100);
        auto [sp, pr] = shape(c.box, "roundRect");
        bool filled = false;
        for (QDomElement e = likePr.firstChildElement(); !e.isNull(); e = e.nextSiblingElement())
            if (e.tagName() != "a:xfrm" && e.tagName() != "a:prstGeom" && e.tagName() != "a:custGeom") {
                pr.appendChild(d.importNode(e, true));
                filled = true;
            }
        if (!filled) scheme(d, pr, "accent1");
        if (!child(like, "dsp:style").isNull()) sp.appendChild(d.importNode(child(like, "dsp:style"), true));
        QDomElement body = make(d, sp, "dsp:txBody");
        make(d, body, "a:bodyPr", {{"wrap", "square"}, {"lIns", "50800"}, {"tIns", "25400"}, {"rIns", "50800"}, {"bIns", "25400"}, {"anchor", "ctr"}});
        make(d, body, "a:lstStyle");
        for (int i = 0; i < c.lines.size(); i++) {
            QDomElement p = make(d, body, "a:p");
            make(d, p, "a:pPr", {{"lvl", QString::number(qMin(8, c.depth[i]))}, {"algn", c.depth[i] ? "l" : "ctr"}});
            QDomElement r = make(d, p, "a:r"), rp = make(d, r, "a:rPr", {{"lang", "en-US"}, {"sz", QString::number(sz)}});
            if (child(like, "dsp:style").isNull() && !filled) scheme(d, rp, "lt1");
            QDomElement t = make(d, r, "a:t");
            t.appendChild(d.createTextNode((c.depth[i] ? QStringLiteral("• ") : QString()) + c.lines[i]));
        }
    }
    return d.toByteArray(-1);
}
}  // namespace

QVector<Item> read(const QByteArray &data) {
    QDomDocument dom;
    Model m;
    QVector<Item> out;
    if (data.size() > 8000000 || !dom.setContent(data) || !parse(dom, m)) return out;
    for (const Node &n : std::as_const(m.nodes)) out.append({n.level, nodeText(n.pt)});
    return out;
}

bool write(QByteArray &data, QByteArray &drawing, const QVector<Item> &input, const QString &drawingRelId, const QSizeF &size, bool *rebuilt) {
    QDomDocument dom;
    Model m;
    if (input.isEmpty() || input.size() > 200 || !dom.setContent(data) || !parse(dom, m)) return false;
    QVector<Item> items = input;
    for (int i = 0; i < items.size(); i++) items[i].level = qBound(0, items[i].level, i ? items[i - 1].level + 1 : 0);
    bool same = items.size() == m.nodes.size();
    for (int i = 0; same && i < items.size(); i++) same = items[i].level == m.nodes[i].level;
    bool redraw = !same;
    const QString category = m.doc.firstChildElement("dgm:prSet").attribute("loCatId") + " " + m.doc.firstChildElement("dgm:prSet").attribute("loTypeId");

    if (same) {
        QHash<QString, QPair<QStringList, QStringList>> changed;  // mã mục -> (dòng cũ, dòng mới)
        QHash<QString, QStringList> before;
        for (int i = 0; i < items.size(); i++) {
            const QString id = m.nodes[i].pt.attribute("modelId");
            before.insert(id, nodeText(m.nodes[i].pt).split(SPLIT));
            if (nodeText(m.nodes[i].pt) == items[i].text) continue;
            setNodeText(dom, m.nodes[i].pt, items[i].text);
            changed.insert(id, {before[id], items[i].text.split(SPLIT)});
        }
        QDomDocument pic;
        if (!changed.isEmpty() && pic.setContent(drawing)) {
            QHash<QString, QVector<QPair<int, QString>>> shows;  // hình -> các mục nó hiển thị
            for (const QDomElement &c : children(m.links, "dgm:cxn"))
                if (c.attribute("type") == "presOf") shows[c.attribute("destId")].append({c.attribute("destOrd").toInt(), c.attribute("srcId")});
            QSet<QString> done;
            const auto shapes = pic.elementsByTagName("dsp:sp");
            QVector<QDomElement> loose;
            for (int i = 0; i < shapes.size(); i++) {
                const QDomElement sp = shapes.at(i).toElement();
                QDomElement body = child(sp, "dsp:txBody");
                if (body.isNull()) continue;
                auto ids = shows.value(sp.attribute("modelId"));
                std::stable_sort(ids.begin(), ids.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
                QStringList expected;
                for (const auto &id : std::as_const(ids)) expected += before.value(id.second);
                if (ids.isEmpty() || expected != bodyTexts(body)) { loose << body; continue; }
                int at = 0;
                for (const auto &id : std::as_const(ids)) {
                    int count = before.value(id.second).size();
                    if (changed.contains(id.second)) {
                        replaceParas(pic, body, at, count, changed[id.second].second);
                        count = changed[id.second].second.size();
                        done << id.second;
                    }
                    at += count;
                }
            }
            // hình không có liên kết trình bày: tìm theo chữ cũ, chỉ khi chữ đó không trùng
            for (auto it = changed.cbegin(); it != changed.cend(); ++it) {
                if (done.contains(it.key()) || it.value().first.join("").isEmpty()) continue;
                int same_ = 0;
                for (const QStringList &b : std::as_const(before)) same_ += b == it.value().first;
                if (same_ != 1) continue;
                for (QDomElement &body : loose) {
                    const QStringList now = bodyTexts(body);
                    const int count = it.value().first.size();
                    for (int at = 0; at + count <= now.size(); at++)
                        if (now.mid(at, count) == it.value().first) {
                            replaceParas(pic, body, at, count, it.value().second);
                            done << it.key();
                            break;
                        }
                    if (done.contains(it.key())) break;
                }
            }
            if (done.size() == changed.size()) drawing = pic.toByteArray(-1);
            else redraw = true;
        } else if (!changed.isEmpty()) redraw = true;
    }

    if (!same) {
        // ghép mục mới với mục cũ để giữ định dạng: trùng chữ trước, còn lại theo thứ tự
        QVector<int> from(items.size(), -1);
        QVector<bool> used(m.nodes.size(), false);
        for (int i = 0; i < items.size(); i++)
            for (int k = 0; k < m.nodes.size(); k++)
                if (!used[k] && nodeText(m.nodes[k].pt) == items[i].text) { from[i] = k; used[k] = true; break; }
        if (items.size() == m.nodes.size())
            for (int i = 0; i < items.size(); i++)
                if (from[i] < 0 && !used[i]) { from[i] = i; used[i] = true; }
        QSet<QString> keep{m.doc.attribute("modelId")};
        const QString docId = m.doc.attribute("modelId");
        struct Made {
            QString id, parTrans, sibTrans, cxn;
        };
        QVector<Made> made;
        auto point = [&](const QString &type, const QString &cxn) {
            QDomElement pt = dom.createElement("dgm:pt");
            pt.setAttribute("modelId", guid());
            if (!type.isEmpty()) pt.setAttribute("type", type);
            if (!cxn.isEmpty()) pt.setAttribute("cxnId", cxn);
            pt.appendChild(dom.createElement("dgm:prSet"));
            pt.appendChild(dom.createElement("dgm:spPr"));
            QDomElement t = dom.createElement("dgm:t");
            t.appendChild(dom.createElement("a:bodyPr"));
            t.appendChild(dom.createElement("a:lstStyle"));
            t.appendChild(dom.createElement("a:p"));
            pt.appendChild(t);
            m.list.appendChild(pt);
            return pt;
        };
        for (int i = 0; i < items.size(); i++) {
            Made x;
            if (from[i] >= 0) {
                const Node &n = m.nodes[from[i]];
                x = {n.pt.attribute("modelId"), n.cxn.attribute("parTransId"), n.cxn.attribute("sibTransId"), n.cxn.attribute("modelId")};
                if (nodeText(n.pt) != items[i].text) setNodeText(dom, n.pt, items[i].text);
                if (!m.points.contains(x.parTrans)) x.parTrans = point("parTrans", x.cxn).attribute("modelId");
                if (!m.points.contains(x.sibTrans)) x.sibTrans = point("sibTrans", x.cxn).attribute("modelId");
            } else {
                x.cxn = guid();
                QDomElement node = point(QString(), QString());
                setNodeText(dom, node, items[i].text);
                x.id = node.attribute("modelId");
                x.parTrans = point("parTrans", x.cxn).attribute("modelId");
                x.sibTrans = point("sibTrans", x.cxn).attribute("modelId");
            }
            keep << x.id << x.parTrans << x.sibTrans;
            made << x;
        }
        for (const QDomElement &pt : children(m.list, "dgm:pt"))
            if (!keep.contains(pt.attribute("modelId"))) m.list.removeChild(pt);
        for (const QDomElement &c : children(m.links, "dgm:cxn")) m.links.removeChild(c);
        QVector<QString> parents{docId};
        QHash<QString, int> order;
        for (int i = 0; i < items.size(); i++) {
            parents.resize(items[i].level + 1);
            const QString parent = parents.last();
            QDomElement c = dom.createElement("dgm:cxn");
            c.setAttribute("modelId", made[i].cxn);
            c.setAttribute("srcId", parent);
            c.setAttribute("destId", made[i].id);
            c.setAttribute("srcOrd", order[parent]++);
            c.setAttribute("destOrd", 0);
            c.setAttribute("parTransId", made[i].parTrans);
            c.setAttribute("sibTransId", made[i].sibTrans);
            m.links.appendChild(c);
            parents << made[i].id;
        }
    }
    if (redraw) {
        // phần trình bày cũ không còn khớp các mục: bỏ đi, rồi vẽ lại bản hiển thị
        for (const QDomElement &pt : children(m.list, "dgm:pt"))
            if (pt.attribute("type") == "pres") m.list.removeChild(pt);
        for (const QDomElement &c : children(m.links, "dgm:cxn"))
            if (c.attribute("type").startsWith("pres")) m.links.removeChild(c);
        drawing = sketch(drawing, items, category, size);
    }
    // dataModelExt trỏ tới bản vẽ lưu sẵn: Word và LibreOffice hiển thị theo bản vẽ này nên luôn phải có
    const auto exts = dom.elementsByTagName("dsp:dataModelExt");
    for (int i = 0; i < exts.size(); i++) exts.at(i).toElement().setAttribute("relId", drawingRelId);
    if (exts.isEmpty() && !drawing.isEmpty()) {
        QDomElement list = child(m.root, "dgm:extLst");
        if (list.isNull()) list = make(dom, m.root, "dgm:extLst");
        QDomElement ext = make(dom, list, "a:ext", {{"uri", "http://schemas.microsoft.com/office/drawing/2008/diagram"}});
        make(dom, ext, "dsp:dataModelExt", {{"xmlns:dsp", "http://schemas.microsoft.com/office/drawing/2008/diagram"}, {"relId", drawingRelId},
                                            {"minVer", "http://schemas.openxmlformats.org/drawingml/2006/diagram"}});
    }
    data = dom.toByteArray(-1);
    if (rebuilt) *rebuilt = redraw;
    return true;
}
}  // namespace smartart
