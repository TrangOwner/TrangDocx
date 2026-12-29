// Các công cụ đợt 3: chính tả, đọc to, dịch, trích dẫn, chỉ mục, trộn thư, vẽ, sơ đồ, công thức, so sánh, bảo vệ.
#include "i18n.h"
#include "mainwindow.h"
#include "ribbon.h"
#include "embed.h"
#include "spell.h"
#include <cmath>

namespace {

// Hộp thoại có các ô nhập và nút OK/Huỷ
struct Form {
    QDialog d;
    QFormLayout *f;
    Form(QWidget *parent, const QString &title) : d(parent), f(new QFormLayout(&d)) {
        d.setWindowTitle(title);
        d.setMinimumWidth(420);
    }
    bool exec() {
        auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
        QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
        bb->button(QDialogButtonBox::Cancel)->setText(L("Huỷ"));
        f->addRow(bb);
        return d.exec() == QDialog::Accepted;
    }
};

Block makePara(Doc &d, const QString &text, int style = Normal, const QString &bookmark = {}, int align = -1, double size = 0) {
    Block b;
    CharFmt c;
    applyStyle(style, b.para.pf, c, d.theme);
    if (size > 0) c.size = size;
    if (align >= 0) b.para.pf.align = align;
    b.para.pf.bookmark = bookmark;
    const int f = d.intern(c);
    b.para.insert(0, text, f);
    b.para.endFmt = f;
    return b;
}

QString selectionOrWord(Editor *ed) {
    if (ed->hasSel()) {
        const Pos a = qMin(ed->cur, ed->anc), z = qMax(ed->cur, ed->anc);
        QString out;
        for (int b = a.b; b <= z.b; b++) {
            const Block &bl = ed->doc.blocks[b];
            if (bl.kind != Block::Text) continue;
            const int from = b == a.b ? a.o : 0, to = b == z.b ? z.o : bl.para.len();
            out += bl.para.text.mid(from, to - from).remove(TOKEN) + "\n";
        }
        if (a.b == z.b && a.c >= 0 && a.c == z.c) out = ed->doc.blocks[a.b].cells[a.c].text.mid(a.o, z.o - a.o);
        return out.trimmed();
    }
    return ed->wordAt(ed->cur);
}

Para &paraRef(Doc &d, const Pos &p) { return d.blocks[p.b].kind == Block::Table ? d.blocks[p.b].cells[p.c] : d.blocks[p.b].para; }

// làm sạch định dạng và đoạn lấy từ tài liệu khác
Para imported(Doc &d, const Doc &from, const Para &src) {
    Para p = src;
    auto clean = [&](int i) {
        CharFmt f = from.formats[i];
        f.raw.clear(); f.sdt.clear(); f.rAttrs.clear(); f.rExtra.clear(); f.comment = 0; f.rev.clear();
        if (f.link.startsWith('#')) f.link.clear();
        return d.intern(f);
    };
    for (int i = p.len() - 1; i >= 0; i--) {
        if (p.text[i] == TOKEN || from.formats[p.fmt[i]].rev.startsWith('d')) p.remove(i, 1);
        else p.fmt[i] = clean(p.fmt[i]);
    }
    p.endFmt = clean(src.endFmt);
    p.pf.numId.clear(); p.pf.pStyle.clear(); p.pf.pExtra.clear(); p.pf.pAttrs.clear(); p.pf.sect.clear(); p.pf.markRev.clear(); p.pf.bookmark.clear();
    p.cache.reset();
    return p;
}

// ---------- nguồn trích dẫn ----------
struct Source {
    QString key, authors, title, journal, year, volume, issue, pages, url;
};
QStringList sourceFields(const Source &s) { return {s.key, s.authors, s.title, s.journal, s.year, s.volume, s.issue, s.pages, s.url}; }
QList<Source> loadSources() {
    QList<Source> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(QSettings().value("sources").toByteArray()).array()) {
        const QJsonArray a = v.toArray();
        if (a.size() == 9) out.append({a[0].toString(), a[1].toString(), a[2].toString(), a[3].toString(), a[4].toString(), a[5].toString(), a[6].toString(), a[7].toString(), a[8].toString()});
    }
    return out;
}
void storeSources(const QList<Source> &list) {
    QJsonArray all;
    for (const Source &s : list) all.append(QJsonArray::fromStringList(sourceFields(s)));
    QSettings().setValue("sources", QJsonDocument(all).toJson(QJsonDocument::Compact));
}
QString newKey() {
    static int n = 0;
    return "S" + QString::number(QDateTime::currentMSecsSinceEpoch() % 100000000) + QString::number(n++);
}
// Định dạng Vancouver
QString vancouver(const Source &s) {
    QString out;
    auto part = [&](const QString &t, const QString &end) {
        if (t.trimmed().isEmpty()) return;
        out += t.trimmed();
        if (!out.endsWith('.') || end != ".") out += end;
        out += " ";
    };
    part(s.authors, ".");
    part(s.title, ".");
    part(s.journal, ".");
    QString when = s.year;
    if (!s.volume.isEmpty()) when += ";" + s.volume + (s.issue.isEmpty() ? QString() : "(" + s.issue + ")");
    if (!s.pages.isEmpty()) when += ":" + s.pages;
    part(when, ".");
    if (!s.url.isEmpty()) out += s.url;
    return out.trimmed();
}
// Đọc tệp .ris xuất từ PubMed, Zotero, EndNote
QList<Source> parseRis(const QString &text) {
    QList<Source> out;
    Source s;
    QStringList authors;
    QString sp, ep;
    static const QRegularExpression line("^([A-Z][A-Z0-9])  - ?(.*)$");
    for (const QString &raw : text.split('\n')) {
        const auto m = line.match(raw.trimmed().startsWith("ER  -") ? "ER  - " : raw.trimmed());
        if (!m.hasMatch()) continue;
        const QString tag = m.captured(1), v = m.captured(2).trimmed();
        if (tag == "AU" || tag == "A1") authors << QString(v).remove(',');
        else if (tag == "TI" || tag == "T1") s.title = v;
        else if (tag == "JO" || tag == "JF" || tag == "T2" || tag == "JA") { if (s.journal.isEmpty()) s.journal = v; }
        else if (tag == "PY" || tag == "Y1" || tag == "DA") { if (s.year.isEmpty()) s.year = v.left(4); }
        else if (tag == "VL") s.volume = v;
        else if (tag == "IS") s.issue = v;
        else if (tag == "SP") sp = v;
        else if (tag == "EP") ep = v;
        else if (tag == "DO") s.url = "doi: " + v;
        else if (tag == "UR" && s.url.isEmpty()) s.url = v;
        else if (tag == "ER") {
            s.key = newKey();
            s.authors = authors.size() > 6 ? authors.mid(0, 6).join(", ") + ", et al" : authors.join(", ");
            s.pages = ep.isEmpty() || ep == sp ? sp : sp + "-" + ep;
            if (!s.title.isEmpty()) out << s;
            s = {};
            authors.clear();
            sp.clear();
            ep.clear();
        }
    }
    return out;
}
const char *CITE = "#_Cite_";

// ---------- kiểu trích dẫn ----------
enum CiteStyle { CiteVancouver, CiteIeee, CiteApa, CiteHarvard, CiteMla, CiteChicago };
bool numberedStyle(int style) { return style <= CiteIeee; }
int settingsStyle() { return qBound(0, QSettings().value("citeStyle", 0).toInt(), 5); }

// "Họ" dùng trong trích dẫn (tác giả, năm): người Việt ghi cả họ tên
QString citeName(const QString &author) {
    const QString a = author.trimmed();
    static const QStringList vn{"Nguyễn", "Trần", "Lê", "Phạm", "Hoàng", "Huỳnh", "Phan", "Vũ", "Võ", "Đặng", "Bùi", "Đỗ", "Hồ", "Ngô", "Dương", "Lý",
                                "Đinh", "Đoàn", "Trịnh", "Trương", "Lâm", "Mai", "Cao", "Lương", "Đào", "Tạ", "Phùng", "Tô", "Hà", "Chu"};
    const QString first = a.section(' ', 0, 0);
    if (vn.contains(first) && a.count(' ') >= 1 && a.count(' ') <= 4) return a;
    return first;
}
QString inText(int style, const Source &s, int number) {
    if (numberedStyle(style)) return "[" + QString::number(number) + "]";
    const QStringList authors = s.authors.split(',', Qt::SkipEmptyParts);
    QString who;
    if (authors.isEmpty()) who = s.title.section(' ', 0, 2);
    else if (authors.size() == 1) who = citeName(authors[0]);
    else if (authors.size() == 2 && authors[1].trimmed() != "et al")
        who = citeName(authors[0]) + (style == CiteApa ? " & " : style == CiteMla || style == CiteHarvard || style == CiteChicago ? " and " : " & ") + citeName(authors[1]);
    else who = citeName(authors[0]) + " et al.";
    const QString year = s.year.isEmpty() ? QString("n.d.") : s.year;
    if (style == CiteMla) return "(" + who + ")";
    if (style == CiteChicago) return "(" + who + " " + year + ")";
    return "(" + who + ", " + year + ")";
}
static QString dotted(const QString &t) { const QString x = t.trimmed(); return x.isEmpty() || x.endsWith('.') || x.endsWith('?') || x.endsWith('!') ? x : x + "."; }
QString bibEntry(int style, const Source &s) {
    const QString year = s.year.isEmpty() ? QString("n.d.") : s.year;
    const QString link = s.url.isEmpty() ? QString() : " " + s.url;
    const QString volIss = s.volume + (s.issue.isEmpty() ? QString() : "(" + s.issue + ")");
    QStringList parts;
    auto add = [&](const QString &t) { if (!t.trimmed().isEmpty()) parts << t.trimmed(); };
    switch (style) {
    case CiteIeee: {
        add(s.authors.isEmpty() ? QString() : s.authors + ",");
        add("“" + s.title + ",”");
        add(s.journal.isEmpty() ? QString() : s.journal + ",");
        add(s.volume.isEmpty() ? QString() : "vol. " + s.volume + ",");
        add(s.issue.isEmpty() ? QString() : "no. " + s.issue + ",");
        add(s.pages.isEmpty() ? QString() : "pp. " + s.pages + ",");
        add(year + ".");
        return parts.join(' ') + link;
    }
    case CiteApa:
        add(dotted(s.authors));
        add("(" + year + ").");
        add(dotted(s.title));
        add(dotted(QStringList({s.journal, volIss, s.pages}).filter(QRegularExpression(".")).join(", ")));
        return parts.join(' ') + link;
    case CiteHarvard: {
        add(s.authors);
        add("(" + year + ")");
        add("‘" + s.title + "’" + (s.journal.isEmpty() ? "." : ","));
        add(dotted(QStringList({s.journal, volIss, s.pages.isEmpty() ? QString() : "pp. " + s.pages}).filter(QRegularExpression(".")).join(", ")));
        return parts.join(' ') + link;
    }
    case CiteMla:
        add(dotted(s.authors));
        add("“" + dotted(s.title) + "”");
        add(dotted(QStringList({s.journal, s.volume.isEmpty() ? QString() : "vol. " + s.volume, s.issue.isEmpty() ? QString() : "no. " + s.issue,
                                year, s.pages.isEmpty() ? QString() : "pp. " + s.pages}).filter(QRegularExpression(".")).join(", ")));
        return parts.join(' ') + link;
    case CiteChicago:
        add(dotted(s.authors));
        add(year + ".");
        add("“" + dotted(s.title) + "”");
        add(dotted(QStringList({s.journal, volIss}).filter(QRegularExpression(".")).join(" ") + (s.pages.isEmpty() ? QString() : ": " + s.pages)));
        return parts.join(' ') + link;
    default: return vancouver(s);
    }
}
// Kiểu đang dùng trong tài liệu (đoán từ trích dẫn đã có, ưu tiên kiểu người dùng chọn)
int docCiteStyle(const Doc &d) {
    const int want = settingsStyle();
    auto look = [&](const Para &p) -> int {
        for (int i = 0; i < p.len(); i++) {
            if (!d.formats[p.fmt[i]].link.startsWith(CITE)) continue;
            int j = i;
            while (j < p.len() && d.formats[p.fmt[j]].link == d.formats[p.fmt[i]].link) j++;
            const QString t = p.text.mid(i, j - i);
            if (t == "[0]") { i = j - 1; continue; }
            if (t.startsWith('[')) return numberedStyle(want) ? want : CiteVancouver;
            if (t.startsWith('(')) {
                if (!numberedStyle(want)) return want;
                if (t.contains(", ")) return CiteApa;
                return t.size() > 2 && t[t.size() - 2].isDigit() ? CiteChicago : CiteMla;
            }
        }
        return -1;
    };
    for (const Block &b : d.blocks) {
        if (b.kind == Block::Text && !b.para.pf.bookmark.startsWith("_Cite")) { const int r = look(b.para); if (r >= 0) return r; }
        for (const Para &p : b.cells) { const int r = look(p); if (r >= 0) return r; }
    }
    return want;
}

// Đánh lại chữ trích dẫn theo kiểu; trả về khoá theo thứ tự xuất hiện
QStringList renumberCitations(Doc &d, int style) {
    const QList<Source> all = loadSources();
    QStringList order;
    auto walk = [&](Para &p) {
        for (int i = 0, j; i < p.len(); i = j) {
            const QString link = d.formats[p.fmt[i]].link;
            for (j = i + 1; j < p.len() && d.formats[p.fmt[j]].link == link; j++) {}
            if (!link.startsWith(CITE)) continue;
            const QString key = link.mid(int(strlen(CITE)));
            if (!order.contains(key)) order << key;
            const Source *src = nullptr;
            for (const Source &x : all)
                if (x.key == key) src = &x;
            if (!src && !numberedStyle(style)) continue;  // thiếu nguồn: giữ nguyên chữ cũ
            const QString want = inText(style, src ? *src : Source(), order.indexOf(key) + 1);
            if (p.text.mid(i, j - i) != want) {
                const int f = p.fmt[i];
                p.remove(i, j - i);
                p.insert(i, want, f);
                j = i + want.size();
            }
        }
    };
    for (Block &b : d.blocks) {
        if (b.kind == Block::Text && !b.para.pf.bookmark.startsWith("_Cite")) walk(b.para);
        for (Para &p : b.cells) walk(p);
    }
    return order;
}

// ---------- sơ đồ kiểu SmartArt ----------
QImage diagram(int type, const QStringList &items) {
    const int n = items.size();
    const int cols = 4;
    QSize size;
    if (type == 0) size = {qMin(n, cols) * 300 - 60, ((n - 1) / cols + 1) * 180 - 40};
    else if (type == 1) size = {760, n * 170 - 60};
    else if (type == 2) size = {1100, 900};
    else if (type == 3) size = {qMax(1, n - 1) * 280 - 40, n > 1 ? 340 : 140};
    else size = {900, n * 120 - 20};
    QImage img(size + QSize(20, 20), QImage::Format_ARGB32);
    img.fill(Qt::white);
    QPainter g(&img);
    g.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    g.translate(10, 10);
    QFont f("Liberation Sans");
    f.setPixelSize(26);
    g.setFont(f);
    const QColor fill(68, 114, 196), arrow(130, 150, 190);
    auto box = [&](const QRectF &r, const QString &t, int shade = 0) {
        g.setPen(Qt::NoPen);
        g.setBrush(shade ? QColor(91, 155, 213) : fill);
        g.drawRoundedRect(r, 14, 14);
        g.setPen(Qt::white);
        g.drawText(r.adjusted(10, 6, -10, -6), Qt::AlignCenter | Qt::TextWordWrap, t);
    };
    auto head = [&](QPointF tip, double angle) {
        g.setPen(Qt::NoPen);
        g.setBrush(arrow);
        const double a = angle * M_PI / 180;
        const QPointF back = tip - QPointF(std::cos(a), std::sin(a)) * 18, side(-std::sin(a) * 10, std::cos(a) * 10);
        g.drawPolygon(QPolygonF({tip, back + side, back - side}));
    };
    auto connect = [&](QPointF a, QPointF b) {
        g.setPen(QPen(arrow, 6));
        g.drawLine(a, b);
    };
    if (type == 0) {
        for (int i = 0; i < n; i++) {
            const QRectF r((i % cols) * 300, (i / cols) * 180, 240, 140);
            box(r, items[i]);
            if (i + 1 < n && (i + 1) % cols) { connect({r.right() + 4, r.center().y()}, {r.right() + 42, r.center().y()}); head({r.right() + 56, r.center().y()}, 0); }
        }
    } else if (type == 1) {
        for (int i = 0; i < n; i++) {
            const QRectF r(80, i * 170, 600, 110);
            box(r, items[i]);
            if (i + 1 < n) { connect({r.center().x(), r.bottom() + 4}, {r.center().x(), r.bottom() + 42}); head({r.center().x(), r.bottom() + 56}, 90); }
        }
    } else if (type == 2) {
        const QPointF c(550, 450);
        auto at = [&](double i) { const double a = (-90 + 360.0 * i / n) * M_PI / 180; return c + QPointF(std::cos(a) * 400, std::sin(a) * 350); };
        g.setPen(QPen(arrow, 6));
        g.setBrush(Qt::NoBrush);
        g.drawEllipse(c, 400, 350);
        for (int i = 0; i < n; i++) {
            const QPointF m = at(i + 0.5), next = at(i + 0.52);
            head(m, std::atan2(next.y() - m.y(), next.x() - m.x()) * 180 / M_PI);
            box(QRectF(at(i) - QPointF(120, 60), QSizeF(240, 120)), items[i]);
        }
    } else if (type == 3) {
        const double w = size.width();
        box(QRectF(w / 2 - 130, 0, 260, 110), items.value(0));
        for (int i = 1; i < n; i++) {
            const double x = (i - 1) * 280 + 120;
            connect({w / 2, 112}, {w / 2, 170});
            connect({w / 2, 170}, {x, 170});
            connect({x, 170}, {x, 216});
            box(QRectF(x - 120, 220, 240, 110), items[i], 1);
        }
    } else {
        for (int i = 0; i < n; i++) {
            box(QRectF(0, i * 120, 90, 100), QString::number(i + 1));
            box(QRectF(104, i * 120, 796, 100), items[i], 1);
        }
    }
    g.end();
    return img;
}

// ---------- công thức dạng dòng ----------
QString symbolsIn(QString s) {
    static const QList<QPair<QString, QString>> table = {
        {"alpha", "α"}, {"beta", "β"}, {"gamma", "γ"}, {"delta", "δ"}, {"Delta", "Δ"}, {"epsilon", "ε"}, {"theta", "θ"}, {"lambda", "λ"}, {"mu", "μ"},
        {"pi", "π"}, {"rho", "ρ"}, {"sigma", "σ"}, {"Sigma", "Σ"}, {"chi", "χ"}, {"phi", "φ"}, {"omega", "ω"}, {"Omega", "Ω"}, {"times", "×"}, {"div", "÷"},
        {"pm", "±"}, {"leq", "≤"}, {"geq", "≥"}, {"neq", "≠"}, {"approx", "≈"}, {"infty", "∞"}, {"sum", "∑"}, {"int", "∫"}, {"cdot", "·"}, {"rightarrow", "→"}};
    static const QRegularExpression re("\\\\([A-Za-z]+)");
    int at = 0;
    for (auto m = re.match(s, at); m.hasMatch(); m = re.match(s, at)) {
        QString v = m.captured();
        for (const auto &t : table)
            if (t.first == m.captured(1)) v = t.second;
        s.replace(m.capturedStart(), m.capturedLength(), v);
        at = m.capturedStart() + v.size();
    }
    return s;
}
// trả về các đoạn (chữ, vị trí: 0 thường, 1 trên, -1 dưới)
QVector<QPair<QString, int>> formula(QString s) {
    auto wrap = [](const QString &x) { return x.size() > 1 && x.contains(QRegularExpression("[-+−=· ]")) ? "(" + x + ")" : x; };
    static const QRegularExpression frac("\\\\frac\\{([^{}]*)\\}\\{([^{}]*)\\}"), root("\\\\sqrt\\{([^{}]*)\\}");
    for (auto m = root.match(s); m.hasMatch(); m = root.match(s)) s.replace(m.capturedStart(), m.capturedLength(), "√(" + m.captured(1) + ")");
    for (auto m = frac.match(s); m.hasMatch(); m = frac.match(s)) s.replace(m.capturedStart(), m.capturedLength(), wrap(m.captured(1)) + "/" + wrap(m.captured(2)));
    s = symbolsIn(s);
    QVector<QPair<QString, int>> out;
    QString plain;
    for (int i = 0; i < s.size(); i++) {
        if ((s[i] == '^' || s[i] == '_') && i + 1 < s.size()) {
            const int v = s[i] == '^' ? 1 : -1;
            QString part;
            if (s[i + 1] == '{') {
                const int end = s.indexOf('}', i + 2);
                if (end > 0) { part = s.mid(i + 2, end - i - 2); i = end; }
            }
            if (part.isEmpty()) part = s.mid(++i, 1);
            if (!plain.isEmpty()) out.append({plain, 0});
            plain.clear();
            out.append({part, v});
        } else plain += s[i];
    }
    if (!plain.isEmpty()) out.append({plain, 0});
    return out;
}

// ---------- trộn thư ----------
QVector<QStringList> parseCsv(const QString &text) {
    const QString first = text.left(text.indexOf('\n'));
    const QChar sep = first.count('\t') > first.count(',') ? QChar('\t') : first.count(';') > first.count(',') ? QChar(';') : QChar(',');
    QVector<QStringList> rows;
    QStringList row;
    QString cell;
    bool quoted = false;
    for (int i = 0; i < text.size(); i++) {
        const QChar c = text[i];
        if (quoted) {
            if (c == '"' && i + 1 < text.size() && text[i + 1] == '"') cell += text[++i];
            else if (c == '"') quoted = false;
            else cell += c;
        } else if (c == '"' && cell.isEmpty()) quoted = true;
        else if (c == sep) { row << cell; cell.clear(); }
        else if (c == '\n') {
            row << cell;
            cell.clear();
            if (row.size() > 1 || !row[0].isEmpty()) rows << row;
            row.clear();
        } else if (c != '\r') cell += c;
    }
    if (!cell.isEmpty() || !row.isEmpty()) rows << (row << cell);
    return rows;
}
bool fillFields(Para &p, const QStringList &fields, const QStringList &row) {
    bool changed = false;
    for (int a = p.text.indexOf(QChar(0xAB)); a >= 0; a = p.text.indexOf(QChar(0xAB), a + 1)) {
        const int z = p.text.indexOf(QChar(0xBB), a + 1);
        if (z < 0) break;
        const int i = fields.indexOf(p.text.mid(a + 1, z - a - 1));
        if (i < 0) continue;
        const int f = p.fmt[a];
        const QString v = row.value(i);
        p.remove(a, z - a + 1);
        p.insert(a, v, f);
        a += v.size() - 1;
        changed = true;
    }
    return changed;
}

}  // namespace

// Chèn các đoạn chữ có định dạng riêng tại con trỏ
void MainWindow::insertRuns(const QVector<QPair<QString, CharFmt>> &runs) {
    ed->change([&] {
        if (ed->hasSel()) ed->deleteSelection();
        const Block &b = ed->doc.blocks[ed->cur.b];
        if (b.kind != Block::Text && b.kind != Block::Table) return;
        Para &p = paraRef(ed->doc, ed->cur);
        for (const auto &r : runs) {
            CharFmt f = r.second;
            f.rev = ed->doc.tracking ? ed->revNow(false) : QString();
            p.insert(ed->cur.o, r.first, ed->doc.intern(f));
            ed->cur.o += r.first.size();
        }
        ed->anc = ed->cur;
    });
    ed->setFocus();
}

// ---------- soát chính tả ----------
void MainWindow::spellingDialog() {
    if (!Speller::get().enabled()) {
        QMessageBox::information(this, L("Chính tả"), L("Chưa bật từ điển. Chọn ngôn ngữ soát lỗi, hoặc cài: sudo apt install hunspell-vi hunspell-en-us"));
        return;
    }
    struct Hit { Pos a, z; QString word; };
    auto findFrom = [this](Pos from, Hit &out) {
        for (int b = from.b; b < ed->doc.blocks.size(); b++) {
            const Block &bl = ed->doc.blocks[b];
            const int n = bl.kind == Block::Table ? bl.cells.size() : bl.kind == Block::Text ? 1 : 0;
            for (int c = 0; c < n; c++) {
                const int cell = bl.kind == Block::Table ? c : -1;
                if (b == from.b && cell < from.c) continue;
                const Para &p = bl.kind == Block::Table ? bl.cells[c] : bl.para;
                for (const auto &w : Speller::get().check(p.text)) {
                    if (b == from.b && cell == from.c && w.first < from.o) continue;
                    if (ed->doc.formats[p.fmt[w.first]].rev.startsWith('d')) continue;
                    out = {{b, cell, w.first}, {b, cell, w.first + w.second}, p.text.mid(w.first, w.second)};
                    return true;
                }
            }
        }
        return false;
    };
    QDialog d(this);
    d.setWindowTitle(L("Chính tả"));
    d.setMinimumWidth(380);
    auto *v = new QVBoxLayout(&d);
    auto *word = new QLabel;
    word->setStyleSheet("font-size:15px;font-weight:bold;color:#c50f1f");
    auto *fix = new QLineEdit;
    auto *list = new QListWidget;
    v->addWidget(word);
    v->addWidget(fix);
    v->addWidget(list);
    auto *row = new QHBoxLayout;
    v->addLayout(row);
    Hit hit;
    Pos from{0, -1, 0};
    auto next = [&] {
        if (!findFrom(from, hit)) {
            QMessageBox::information(&d, L("Chính tả"), L("Đã soát xong."));
            d.accept();
            return;
        }
        ed->select(hit.a, hit.z);
        word->setText(hit.word);
        const QStringList s = Speller::get().suggest(hit.word);
        list->clear();
        list->addItems(s);
        fix->setText(s.value(0, hit.word));
        if (!s.isEmpty()) list->setCurrentRow(0);
    };
    auto btn = [&](const QString &t, std::function<void()> fn) {
        auto *b = new QPushButton(t);
        b->setAutoDefault(false);
        row->addWidget(b);
        connect(b, &QPushButton::clicked, &d, fn);
    };
    btn(L("Bỏ qua"), [&] { from = hit.z; next(); });
    btn(L("Bỏ qua hết"), [&] { Speller::get().ignore(hit.word); next(); });
    btn(L("Thêm vào từ điển"), [&] { Speller::get().add(hit.word); next(); });
    btn(L("Thay"), [&] {
        ed->replaceRange(hit.a, hit.z, fix->text());
        from = ed->cur;
        next();
    });
    connect(list, &QListWidget::currentTextChanged, &d, [&](const QString &t) { if (!t.isEmpty()) fix->setText(t); });
    QTimer::singleShot(0, &d, next);
    d.exec();
    ed->viewport()->update();
    ed->setFocus();
}
void MainWindow::fillLanguageMenu(QMenu *m) {
    m->clear();
    const QString now = QSettings().value("spell", "vi,en").toString();
    const QList<QPair<QString, QString>> all{{"vi,en", L("Tiếng Việt và tiếng Anh")}, {"vi", L("Chỉ tiếng Việt")}, {"en", L("Chỉ tiếng Anh (Mỹ)")}, {"none", L("Tắt soát chính tả")}};
    for (const auto &x : all) {
        auto *a = m->addAction(x.second, this, [this, v = x.first] {
            QSettings().setValue("spell", v);
            Speller::get().reload();
            ed->viewport()->update();
        });
        a->setCheckable(true);
        a->setChecked(now == x.first);
    }
}
void MainWindow::thesaurusDialog() {
    int from = 0, to = 0;
    const QString word = ed->wordAt(ed->cur, &from, &to);
    if (!Speller::hasThesaurus()) { QMessageBox::information(this, L("Từ đồng nghĩa"), L("Cần cài từ điển đồng nghĩa: sudo apt install mythes-en-us")); return; }
    if (word.isEmpty()) { statusBar()->showMessage(L("Đặt con trỏ vào một từ trước"), 4000); return; }
    const QStringList s = Speller::synonyms(word);
    if (s.isEmpty()) { QMessageBox::information(this, L("Từ đồng nghĩa"), L("Không có từ đồng nghĩa (hiện chỉ có tiếng Anh).")); return; }
    bool ok;
    const QString pick = QInputDialog::getItem(this, L("Từ đồng nghĩa"), word + ":", s, 0, false, &ok);
    if (!ok) return;
    Pos a = ed->cur, z = ed->cur;
    a.o = from;
    z.o = to;
    ed->replaceRange(a, z, pick);
    ed->setFocus();
}

// ---------- đọc to, dịch, tra cứu ----------
void MainWindow::readAloud() {
    if (speech && speech->state() != QProcess::NotRunning) {
        speech->kill();
        if (!QStandardPaths::findExecutable("spd-say").isEmpty()) QProcess::startDetached("spd-say", {"-C"});
        return;
    }
    QString text = ed->hasSel() ? selectionOrWord(ed) : QString();
    if (text.isEmpty())
        for (int b = ed->cur.b; b < ed->doc.blocks.size() && text.size() < 5000; b++)
            if (ed->doc.blocks[b].kind == Block::Text) text += QString(ed->doc.blocks[b].para.text).remove(TOKEN) + "\n";
    text = text.trimmed().left(5000);
    if (text.isEmpty()) return;
    static const QRegularExpression viet("[ăâđêôơưàảãáạằắẳẵặầấẩẫậèéẻẽẹềếểễệìíỉĩịòóỏõọồốổỗộờớởỡợùúủũụừứửữựỳýỷỹỵ]", QRegularExpression::CaseInsensitiveOption);
    const QString lang = text.contains(viet) ? "vi" : "en";
    if (!speech) speech = new QProcess(this);
    const QString espeak = QStandardPaths::findExecutable("espeak-ng"), spd = QStandardPaths::findExecutable("spd-say");
    if (!espeak.isEmpty()) {
        speech->start(espeak, {"-v", lang, "--stdin"});
        speech->write(text.toUtf8());
        speech->closeWriteChannel();
    } else if (!spd.isEmpty()) speech->start(spd, {"-w", "-l", lang, "--", text});
    else {
#ifdef Q_OS_WIN
        QMessageBox::information(this, L("Đọc to"), L("Bản Windows thử nghiệm chưa hỗ trợ đọc to."));
#else
        QMessageBox::information(this, L("Đọc to"), L("Cần cài giọng đọc: sudo apt install espeak-ng"));
#endif
    }
    if (speech->state() != QProcess::NotRunning) statusBar()->showMessage(L("Đang đọc... bấm Đọc to lần nữa để dừng"), 5000);
}
void MainWindow::openWeb(int where) {
    const QString text = selectionOrWord(ed).left(1500);
    if (text.isEmpty()) { statusBar()->showMessage(L("Bôi đen đoạn chữ trước"), 4000); return; }
    const char *site[] = {"", "Google", "Wikipedia", "PubMed"};  // 1..3
    if (QMessageBox::question(this, site[where], QString(L("Đoạn chữ đang chọn sẽ được gửi tới %1 qua trình duyệt. Tiếp tục?")).arg(site[where])) != QMessageBox::Yes) return;
    static const QRegularExpression viet("[ăâđêôơưàảãạằắẳẵặầấẩẫậềếểễệỉịồốổỗộờớởỡợụừứửữựỳỷỹỵ]", QRegularExpression::CaseInsensitiveOption);
    const bool vi = text.contains(viet);
    QUrl url(where == 1 ? "https://www.google.com/search"
             : where == 2 ? (vi ? "https://vi.wikipedia.org/w/index.php" : "https://en.wikipedia.org/w/index.php") : "https://pubmed.ncbi.nlm.nih.gov/");
    QUrlQuery q;
    const QString enc = QString::fromLatin1(QUrl::toPercentEncoding(text));
    q.addQueryItem(where == 1 ? "q" : where == 2 ? "search" : "term", enc);
    url.setQuery(q);
    QDesktopServices::openUrl(url);
}

// ---------- trích dẫn ----------
void MainWindow::sourcesDialog() {
    QList<Source> all = loadSources();
    QDialog d(this);
    d.setWindowTitle(L("Quản lý nguồn"));
    d.resize(640, 420);
    auto *v = new QVBoxLayout(&d);
    auto *list = new QListWidget;
    list->setWordWrap(true);
    v->addWidget(list);
    auto fill = [&] {
        list->clear();
        for (const Source &s : all) list->addItem(vancouver(s));
    };
    fill();
    auto edit = [&](Source s, int at) {
        Form f(&d, L("Nguồn"));
        const char *names[] = {L("Tác giả:"), L("Tên bài / sách:"), L("Tạp chí / nhà xuất bản:"), L("Năm:"), L("Tập:"), L("Số:"), L("Trang:"), L("DOI / địa chỉ:")};
        QString *values[] = {&s.authors, &s.title, &s.journal, &s.year, &s.volume, &s.issue, &s.pages, &s.url};
        QList<QLineEdit *> edits;
        for (int i = 0; i < 8; i++) {
            edits << new QLineEdit(*values[i]);
            f.f->addRow(names[i], edits.last());
        }
        if (!f.exec()) return;
        for (int i = 0; i < 8; i++) *values[i] = edits[i]->text().trimmed();
        if (s.title.isEmpty()) return;
        if (at < 0) { s.key = newKey(); all.append(s); }
        else all[at] = s;
        storeSources(all);
        fill();
    };
    auto *row = new QHBoxLayout;
    v->addLayout(row);
    auto btn = [&](const QString &t, std::function<void()> fn) {
        auto *b = new QPushButton(t);
        b->setAutoDefault(false);
        row->addWidget(b);
        connect(b, &QPushButton::clicked, &d, fn);
    };
    btn(L("Thêm..."), [&] { edit({}, -1); });
    btn(L("Sửa..."), [&] { const int i = list->currentRow(); if (i >= 0) edit(all[i], i); });
    btn(L("Xoá"), [&] { const int i = list->currentRow(); if (i >= 0) { all.removeAt(i); storeSources(all); fill(); } });
    btn(L("Nhập tệp .ris..."), [&] {
        const QString file = QFileDialog::getOpenFileName(&d, L("Nhập tệp .ris..."), QDir::homePath(), "RIS (*.ris *.txt)");
        QFile in(file);
        if (file.isEmpty() || !in.open(QIODevice::ReadOnly) || in.size() > 8000000) return;
        const QList<Source> add = parseRis(QString::fromUtf8(in.readAll()));
        all += add;
        storeSources(all);
        fill();
        QMessageBox::information(&d, L("Quản lý nguồn"), QString(L("Đã nhập %1 nguồn.")).arg(add.size()));
    });
    btn(L("Chèn trích dẫn"), [&] { const int i = list->currentRow(); if (i >= 0) { d.accept(); insertCitation(all[i].key); } });
    d.exec();
    ed->setFocus();
}
void MainWindow::fillCiteMenu(QMenu *m) {
    m->clear();
    const QList<Source> all = loadSources();
    for (int i = 0; i < all.size() && i < 25; i++) {
        const Source &s = all[i];
        m->addAction((s.authors.section(',', 0, 0) + " " + s.year + " - " + s.title).trimmed().left(70), this, [this, key = s.key] { insertCitation(key); });
    }
    if (!all.isEmpty()) m->addSeparator();
    m->addAction(L("Thêm và quản lý nguồn..."), this, [this] { sourcesDialog(); });
}
void MainWindow::insertCitation(const QString &key) {
    CharFmt f = ed->currentFmt();
    f.link = CITE + key;
    insertRuns({{"[0]", f}});
    ed->change([&] { renumberCitations(ed->doc, docCiteStyle(ed->doc)); ed->cur.o = ed->anc.o = qMin(ed->cur.o, paraRef(ed->doc, ed->cur).len()); });
}
// dựng lại danh mục tài liệu tham khảo; gọi trong change()
bool MainWindow::buildBibliography(int style, bool create) {
    const QList<Source> all = loadSources();
    const QStringList order = renumberCitations(ed->doc, style);
    if (order.isEmpty()) return false;
    int at = -1;
    for (int b = ed->doc.blocks.size() - 1; b >= 0; b--)
        if (ed->doc.blocks[b].kind == Block::Text && ed->doc.blocks[b].para.pf.bookmark.startsWith("_Cite")) {
            ed->doc.blocks.remove(b);
            at = b;
        }
    if (at < 0 && !create) return true;
    if (at < 0) at = qMin(ed->cur.b + 1, int(ed->doc.blocks.size()));
    QVector<Block> add{makePara(ed->doc, "TÀI LIỆU THAM KHẢO", H1, "_CiteHead")};
    QVector<QPair<QString, QString>> items;  // chữ, khoá
    for (int i = 0; i < order.size(); i++) {
        QString text = L("(không tìm thấy nguồn)");
        for (const Source &s : all)
            if (s.key == order[i]) text = bibEntry(style, s);
        items.append({style == CiteIeee ? "[" + QString::number(i + 1) + "] " + text : style == CiteVancouver ? QString::number(i + 1) + ". " + text : text, order[i]});
    }
    if (!numberedStyle(style))
        std::sort(items.begin(), items.end(), [](const auto &a, const auto &b) { return QString::localeAwareCompare(a.first, b.first) < 0; });
    for (const auto &it : std::as_const(items)) {
        Block b = makePara(ed->doc, it.first, Normal, "_Cite_" + it.second);
        b.para.pf.indent = numberedStyle(style) ? 18 : 36;
        b.para.pf.firstLine = -b.para.pf.indent;
        add << b;
    }
    for (const Block &b : std::as_const(add)) ed->doc.blocks.insert(at++, b);
    ed->doc.normalize();
    ed->cur = ed->anc = {qMin(at - 1, int(ed->doc.blocks.size()) - 1), -1, 0};
    return true;
}
void MainWindow::insertBibliography() {
    bool any = false;
    ed->change([&] { any = buildBibliography(docCiteStyle(ed->doc), true); });
    if (!any) QMessageBox::information(this, L("Tài liệu tham khảo"), L("Tài liệu chưa có trích dẫn nào."));
}
void MainWindow::setCiteStyle(int style) {
    QSettings().setValue("citeStyle", style);
    const Pos at = ed->cur;
    ed->change([&] {
        if (!buildBibliography(style, false)) return;
        ed->cur = ed->anc = {qMin(at.b, int(ed->doc.blocks.size()) - 1), at.c, 0};
    });
}

// ---------- chỉ mục ----------
void MainWindow::markEntry() {
    bool ok;
    QString term = QInputDialog::getText(this, L("Đánh dấu mục"), L("Mục chỉ mục:"), QLineEdit::Normal, selectionOrWord(ed).left(80), &ok).trimmed();
    term.remove('"').remove('<').remove('>').remove('&');
    if (!ok || term.isEmpty()) return;
    const Pos end = qMax(ed->cur, ed->anc);
    ed->select(end, end);
    CharFmt f = ed->currentFmt();
    f.link.clear();
    f.raw = "<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText xml:space=\"preserve\"> XE \"" + term + "\" </w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"end\"/></w:r>";
    insertRuns({{QString(TOKEN), f}});
    statusBar()->showMessage(QString(L("Đã đánh dấu: %1")).arg(term), 4000);
}
void MainWindow::insertIndex() {
    static const QRegularExpression xe("\\bXE\\s+(?:\"|&quot;)(.*?)(?:\"|&quot;)");
    QMap<QString, QList<int>> terms;
    for (int b = 0; b < ed->doc.blocks.size(); b++) {
        const Block &bl = ed->doc.blocks[b];
        auto scan = [&](const Para &p) {
            for (int i = 0; i < p.len(); i++) {
                const auto m = xe.match(ed->doc.formats[p.fmt[i]].raw);
                if (p.text[i] != TOKEN || !m.hasMatch()) continue;
                QList<int> &pages = terms[m.captured(1)];
                const int page = ed->pageOfBlock(b) + 1;
                if (!pages.contains(page)) pages << page;
            }
        };
        if (bl.kind == Block::Text) scan(bl.para);
        for (const Para &p : bl.cells) scan(p);
    }
    if (terms.isEmpty()) { QMessageBox::information(this, L("Chỉ mục"), L("Chưa đánh dấu mục nào.")); return; }
    ed->change([&] {
        int at = -1;
        for (int b = ed->doc.blocks.size() - 1; b >= 0; b--)
            if (ed->doc.blocks[b].kind == Block::Text && ed->doc.blocks[b].para.pf.bookmark.startsWith("_Index")) {
                ed->doc.blocks.remove(b);
                at = b;
            }
        if (at < 0) at = qMin(ed->cur.b + 1, int(ed->doc.blocks.size()));
        int n = 0;
        QStringList keys = terms.keys();
        std::sort(keys.begin(), keys.end(), [](const QString &a, const QString &b) { return QString::localeAwareCompare(a, b) < 0; });
        for (const QString &t : keys) {
            QStringList pages;
            for (int p : std::as_const(terms[t])) pages << QString::number(p);
            ed->doc.blocks.insert(at++, makePara(ed->doc, t + ", " + pages.join(", "), NoSpacing, "_Index" + QString::number(n++)));
        }
        ed->cur = ed->anc = {at - 1, -1, 0};
    });
}

// ---------- trộn thư ----------
void MainWindow::loadRecipients() {
    const QString file = QFileDialog::getOpenFileName(this, L("Danh sách người nhận (.csv)"), QDir::homePath(), "CSV (*.csv *.tsv *.txt)");
    QFile in(file);
    if (file.isEmpty() || !in.open(QIODevice::ReadOnly) || in.size() > 8000000) return;
    QString text = QString::fromUtf8(in.readAll());
    if (text.startsWith(QChar(0xFEFF))) text.remove(0, 1);
    QVector<QStringList> rows = parseCsv(text);
    if (rows.size() < 2) { QMessageBox::warning(this, L("Trộn thư"), L("Cần một dòng tên cột và ít nhất một người nhận.")); return; }
    mergeFields = rows.takeFirst();
    for (QString &f : mergeFields) f = f.trimmed();
    mergeRows = rows;
    statusBar()->showMessage(QString(L("Đã nạp %1 người nhận")).arg(mergeRows.size()), 5000);
}
void MainWindow::editRecipients() {
    if (mergeFields.isEmpty()) {
        bool ok;
        const QString cols = QInputDialog::getText(this, L("Danh sách mới"), L("Tên các cột, cách nhau bằng dấu phẩy:"), QLineEdit::Normal, L("HoTen,DiaChi"), &ok);
        if (!ok) return;
        for (const QString &c : cols.split(',', Qt::SkipEmptyParts)) mergeFields << c.trimmed();
        if (mergeFields.isEmpty()) return;
    }
    Form f(this, L("Sửa danh sách"));
    auto *t = new QTableWidget(qMax(1, int(mergeRows.size())), mergeFields.size());
    t->setHorizontalHeaderLabels(mergeFields);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    t->setMinimumSize(560, 260);
    for (int r = 0; r < mergeRows.size(); r++)
        for (int c = 0; c < mergeFields.size(); c++) t->setItem(r, c, new QTableWidgetItem(mergeRows[r].value(c)));
    f.f->addRow(t);
    auto *add = new QPushButton(L("Thêm dòng"));
    add->setAutoDefault(false);
    connect(add, &QPushButton::clicked, t, [t] { t->insertRow(t->rowCount()); });
    f.f->addRow(add);
    if (!f.exec()) return;
    mergeRows.clear();
    for (int r = 0; r < t->rowCount(); r++) {
        QStringList row;
        bool any = false;
        for (int c = 0; c < mergeFields.size(); c++) {
            row << (t->item(r, c) ? t->item(r, c)->text() : QString());
            any |= !row.last().isEmpty();
        }
        if (any) mergeRows << row;
    }
}
void MainWindow::insertField(const QString &text) {
    CharFmt f = ed->currentFmt();
    f.link.clear();
    insertRuns({{text, f}});
}
void MainWindow::fillFieldMenu(QMenu *m, int kind) {
    m->clear();
    if (mergeFields.isEmpty()) {
        m->addAction(L("Chọn tệp người nhận trước..."), this, [this] { loadRecipients(); });
        return;
    }
    for (const QString &f : std::as_const(mergeFields)) {
        const QString field = QChar(0xAB) + f + QChar(0xBB);
        const QString text = kind == 1 ? QString(L("Kính gửi ")) + field + "," : field;
        m->addAction(f, this, [this, text] { insertField(text); });
    }
    if (kind == 2) m->addAction(L("Tất cả (mỗi trường một dòng)"), this, [this] {
        for (int i = 0; i < mergeFields.size(); i++) {
            if (i) ed->newParagraph();
            insertField(QChar(0xAB) + mergeFields[i] + QChar(0xBB));
        }
    });
}
void MainWindow::mergePreview() {
    if (mergeRows.isEmpty()) { statusBar()->showMessage(L("Chưa có người nhận"), 4000); return; }
    QDialog d(this);
    d.setWindowTitle(L("Xem trước kết quả"));
    d.resize(520, 460);
    auto *v = new QVBoxLayout(&d);
    auto *n = new QSpinBox;
    n->setRange(1, mergeRows.size());
    n->setPrefix(L("Người nhận "));
    auto *view = new QPlainTextEdit;
    view->setReadOnly(true);
    v->addWidget(n);
    v->addWidget(view);
    auto show = [&](int i) {
        QString out;
        for (const Block &b : std::as_const(ed->doc.blocks)) {
            if (b.kind != Block::Text) continue;
            Para p = b.para;
            fillFields(p, mergeFields, mergeRows[i - 1]);
            out += p.text.remove(TOKEN) + "\n";
        }
        view->setPlainText(out);
    };
    connect(n, &QSpinBox::valueChanged, &d, show);
    show(1);
    d.exec();
}
void MainWindow::mergeFinish() {
    if (mergeRows.isEmpty()) { statusBar()->showMessage(L("Chưa có người nhận"), 4000); return; }
    if (mergeRows.size() > 500) { QMessageBox::warning(this, L("Trộn thư"), L("Tối đa 500 người nhận mỗi lần.")); return; }
    Doc out = ed->doc;
    out.blocks.clear();
    for (int i = 0; i < mergeRows.size(); i++) {
        if (i) {
            Block br;
            br.kind = Block::Break;
            out.blocks << br;
        }
        for (Block b : std::as_const(ed->doc.blocks)) {
            b.raw.clear();
            b.group = 0;
            if (b.kind == Block::Text) { b.para.pf.bookmark.clear(); b.para.pf.pAttrs.clear(); b.para.pf.sect.clear(); fillFields(b.para, mergeFields, mergeRows[i]); }
            for (Para &p : b.cells) fillFields(p, mergeFields, mergeRows[i]);
            out.blocks << b;
        }
    }
    out.normalize();
    newFrom(out);
}
void MainWindow::envelopeDialog() {
    Form f(this, L("Phong bì"));
    auto *from = new QPlainTextEdit, *to = new QPlainTextEdit;
    from->setMaximumHeight(80);
    to->setMaximumHeight(100);
    f.f->addRow(L("Người gửi:"), from);
    f.f->addRow(L("Người nhận:"), to);
    if (!f.exec()) return;
    Doc d = Doc::withTheme(defaultDocTheme());
    d.blocks.clear();
    d.page.w = 623.6;
    d.page.h = 311.8;
    d.page.top = d.page.bottom = d.page.left = d.page.right = 28;
    for (const QString &line : from->toPlainText().split('\n')) d.blocks << makePara(d, line, NoSpacing, {}, 0, 11);
    for (int i = 0; i < 3; i++) d.blocks << makePara(d, "", NoSpacing);
    for (const QString &line : to->toPlainText().split('\n')) {
        d.blocks << makePara(d, line, NoSpacing, {}, 0, 14);
        d.blocks.last().para.pf.indent = 280;
    }
    d.normalize();
    newFrom(d);
}
void MainWindow::labelsDialog() {
    Form f(this, L("Nhãn thư"));
    auto *text = new QPlainTextEdit;
    text->setMaximumHeight(90);
    auto *n = new QSpinBox;
    n->setRange(1, 300);
    n->setValue(24);
    f.f->addRow(L("Nội dung nhãn:"), text);
    f.f->addRow(L("Số nhãn:"), n);
    if (!f.exec() || !maybeSave()) return;
    Doc d = Doc::withTheme(defaultDocTheme());
    d.page.top = d.page.bottom = 36;
    d.page.left = d.page.right = 24;
    ed->modified = false;
    newFrom(d);
    const int cols = 3, rows = (n->value() + cols - 1) / cols;
    ed->insertTable(rows, cols);
    ed->change([&] {
        for (Block &b : ed->doc.blocks)
            if (b.kind == Block::Table) {
                for (int i = 0; i < n->value() && i < b.cells.size(); i++) b.cells[i].insert(0, text->toPlainText().replace('\n', QChar(0x2028)), b.cells[i].endFmt);
                break;
            }
    });
}

// ---------- sơ đồ, công thức ----------
void MainWindow::smartArtDialog() {
    Form f(this, "SmartArt");
    auto *type = new QComboBox;
    type->addItems({L("Quy trình ngang"), L("Quy trình dọc (lưu đồ)"), L("Chu trình"), L("Phân cấp (dòng đầu là gốc)"), L("Danh sách")});
    auto *text = new QPlainTextEdit(L("Bước 1\nBước 2\nBước 3"));
    f.f->addRow(L("Loại:"), type);
    f.f->addRow(L("Mỗi dòng một ô:"), text);
    f.f->addRow(new QLabel(L("Sơ đồ được chèn dạng ảnh.")));
    if (!f.exec()) return;
    const QStringList items = text->toPlainText().split('\n', Qt::SkipEmptyParts).mid(0, 16);
    if (items.isEmpty()) return;
    ed->insertImage(diagram(type->currentIndex(), items));
    ed->setFocus();
}
// Hộp gõ công thức có xem trước; trả về false nếu người dùng huỷ.
static bool askEquation(QWidget *parent, QString &latex, const QString &warning) {
    Form f(parent, L("Công thức"));
    auto *src = new QPlainTextEdit;
    src->setObjectName("equationSource");
    src->setPlaceholderText("x = \\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}");
    src->setTabChangesFocus(true);
    src->setFixedHeight(72);
    auto *view = new QLabel;
    view->setMinimumSize(440, 110);
    view->setAlignment(Qt::AlignCenter);
    view->setStyleSheet("background:white;border:1px solid #ddd");
    auto draw = [src, view] {
        const QString t = src->toPlainText();
        CharFmt base;
        base.font = "Cambria Math";
        base.size = 16;
        const auto made = t.trimmed().isEmpty() ? nullptr : makeEmbed(latexToOmml(t), base, 600 * K, {});
        if (!made) { view->clear(); return; }
        const double k = 1.6 / K;
        QPixmap pm(QSize(qBound(1, int(std::ceil(made->w * k)) + 8, 2000), qBound(1, int(std::ceil((made->asc + made->desc) * k)) + 8, 800)));
        pm.fill(Qt::white);
        QPainter g(&pm);
        g.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        g.translate(4, 4);
        g.scale(k, k);
        made->draw(g, {0, made->asc});
        g.end();
        view->setPixmap(pm);
    };
    QObject::connect(src, &QPlainTextEdit::textChanged, view, draw);
    src->setPlainText(latex);
    f.f->addRow(L("Gõ công thức:"), src);
    f.f->addRow(view);
    auto *help = new QLabel(L("Dùng ^ _ \\frac{a}{b} \\sqrt{x} \\sum_{i=1}^{n}{x} \\alpha \\left( \\right). Word mở ra là công thức sửa được."));
    help->setWordWrap(true);
    f.f->addRow(help);
    if (!warning.isEmpty()) {
        auto *w = new QLabel(warning);
        w->setWordWrap(true);
        w->setStyleSheet("color:#a4262c");
        f.f->addRow(w);
    }
    if (!f.exec()) return false;
    latex = src->toPlainText();
    return true;
}
void MainWindow::equationDialog() {
    QString latex;
    if (askEquation(this, latex, {})) insertEquation(latex);
}
void MainWindow::editEquationDialog() {
    Pos from, to;
    QString raw;
    if (ed->readOnly || !ed->equationAt(ed->cur, &from, &to, &raw)) return;
    const MathSource src = ommlToLatex(raw);
    if (!src.ok) {
        QMessageBox::information(this, L("Công thức"), L("TrangDocx chưa sửa được công thức này (khối có nhiều công thức). Nó vẫn được giữ nguyên khi lưu."));
        return;
    }
    QString latex = src.latex;
    const QString warn = src.exact ? QString() : QString(L("Công thức này có phần TrangDocx chưa diễn tả được. Nếu bấm OK sau khi sửa, phần định dạng đó sẽ mất."));
    if (!askEquation(this, latex, warn) || latex.trimmed() == src.latex) return;
    if (latex.trimmed().isEmpty()) {
        ed->select(from, to);
        ed->deleteSelection();
        return;
    }
    const QString xml = rebuildOmml(raw, latex);
    CharFmt f = ed->doc.formats[ed->paraAt(from)->fmt[from.o]];
    f.raw = xml;
    f.orig.clear();
    QString shown;
    static const QRegularExpression t("<m:t[^>]*>([^<]*)</m:t>");
    for (auto it = t.globalMatch(xml); it.hasNext();) shown += it.next().captured(1);
    shown.replace("&lt;", "<").replace("&gt;", ">").replace("&quot;", "\"").replace("&amp;", "&");
    ed->select(from, to);
    insertRuns({{shown.isEmpty() ? QString(QChar(0x2211)) : shown, f}});
}
void MainWindow::videoLink() {
    bool ok;
    const QString url = QInputDialog::getText(this, L("Video trực tuyến"), L("Địa chỉ video (https://...):"), QLineEdit::Normal, "https://", &ok).trimmed();
    const QString scheme = QUrl(url).scheme().toLower();
    if (!ok || (scheme != "http" && scheme != "https") || QUrl(url).host().isEmpty()) return;
    CharFmt f = ed->currentFmt();
    f.link = url;
    f.fileLink = false;
    f.color = 0xff0563c1;
    f.underline = true;
    insertRuns({{QString("▶ Video: ") + url, f}});
}
void MainWindow::textFromFile() {
    const QString file = QFileDialog::getOpenFileName(this, L("Chèn nội dung từ tệp"), QDir::homePath(), L("Tài liệu (*.docx *.txt)"));
    if (file.isEmpty()) return;
    if (file.endsWith(".txt", Qt::CaseInsensitive)) {
        QFile in(file);
        if (!in.open(QIODevice::ReadOnly) || in.size() > 4000000) return;
        ed->insertText(QString::fromUtf8(in.readAll()).remove('\r').remove(TOKEN));
        return;
    }
    Doc other;
    QStringList notes;
    bool ours;
    QString err;
    if (!loadAsking(other, file, &notes, &ours, &err)) { if (!err.isEmpty()) QMessageBox::warning(this, L("Không mở được"), err); return; }
    ed->change([&] {
        int at = qMin(ed->cur.b + 1, int(ed->doc.blocks.size()));
        for (Block b : std::as_const(other.blocks)) {
            b.raw.clear(); b.group = 0; b.sig.clear(); b.tblPr.clear(); b.tcExtra.clear(); b.trPr.clear(); b.sdt.clear(); b.before.clear(); b.after.clear();
            if (b.kind == Block::Text) b.para = imported(ed->doc, other, b.para);
            for (Para &p : b.cells) p = imported(ed->doc, other, p);
            ed->doc.blocks.insert(at++, b);
        }
        ed->cur = ed->anc = {at - 1, -1, 0};
    });
    ed->setFocus();
}

// ---------- so sánh, bảo vệ, chế độ đọc ----------
void MainWindow::compareDialog() {
    const QString file = QFileDialog::getOpenFileName(this, L("Chọn bản đã sửa để so với tài liệu đang mở"), path.isEmpty() ? QDir::homePath() : QFileInfo(path).path(), L("Tài liệu Word (*.docx)"));
    if (file.isEmpty()) return;
    Doc other;
    QStringList notes;
    bool ours;
    QString err;
    if (!loadAsking(other, file, &notes, &ours, &err)) { if (!err.isEmpty()) QMessageBox::warning(this, L("Không mở được"), err); return; }
    const int n = ed->compareWith(other);
    foreign = true;  // không ghi đè bản gốc bằng bản so sánh
    ed->setMarkup(0);
    QMessageBox::information(this, L("So sánh"), n ? QString(L("Tìm thấy %1 chỗ khác nhau, hiện dạng theo dõi thay đổi.")).arg(n) : QString(L("Hai tài liệu giống nhau.")));
}
bool MainWindow::protectedByPassword() const {
    if (!ed->doc.pkg) return false;
    static const QRegularExpression re("<w:documentProtection\\b[^>]*w:(hash|hashValue)=");
    return re.match(QString::fromUtf8(ed->doc.pkg->value("word/settings.xml"))).hasMatch();
}
void MainWindow::restrictEditing(bool on) {
    if (!on && protectedByPassword()) {
        QMessageBox::information(this, L("Hạn chế chỉnh sửa"), L("Tài liệu được khoá bằng mật khẩu. TrangDocx chưa hỗ trợ nhập mật khẩu, hãy mở khoá bằng Word."));
        return;
    }
    ed->doc.protection = on ? "readOnly" : "";
    ed->readOnly = on;
    ed->modified = true;
    ed->viewport()->update();
    sync();
    statusBar()->showMessage(on ? L("Đã khoá chỉnh sửa. Lưu tệp để giữ thiết lập.") : L("Đã cho phép chỉnh sửa"), 5000);
}
void MainWindow::readMode(bool on) {
    if (on == reading) return;
    if (on && ed->viewMode) ed->setViewMode(0);
    reading = on;
    if (on) {
        wasReadOnly = ed->readOnly;
        ed->readOnly = true;
        titleBar->hide();
        ribbon->hide();
        statusBar()->showMessage(L("Chế độ đọc - bấm Esc để thoát"), 6000);
        fitPage(true);
    } else {
        ed->readOnly = wasReadOnly;
        titleBar->show();
        ribbon->show();
        zoomSlider->setValue(100);
    }
    syncViewButtons();
    ed->viewport()->update();
}
