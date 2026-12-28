#include "mathtex.h"
#include <QHash>
#include <QRegularExpression>
#include <QStringList>
#include <QVector>
#include <QXmlStreamReader>

namespace {
QString str(uint u) { const char32_t c = u; return QString::fromUcs4(&c, 1); }

const QHash<QString, uint> &symbols() {
    static const QHash<QString, uint> m{
        {"alpha", 0x3B1}, {"beta", 0x3B2}, {"gamma", 0x3B3}, {"delta", 0x3B4}, {"epsilon", 0x3B5}, {"zeta", 0x3B6}, {"eta", 0x3B7}, {"theta", 0x3B8},
        {"iota", 0x3B9}, {"kappa", 0x3BA}, {"lambda", 0x3BB}, {"mu", 0x3BC}, {"nu", 0x3BD}, {"xi", 0x3BE}, {"pi", 0x3C0}, {"rho", 0x3C1},
        {"sigma", 0x3C3}, {"tau", 0x3C4}, {"upsilon", 0x3C5}, {"phi", 0x3C6}, {"varphi", 0x3D5}, {"chi", 0x3C7}, {"psi", 0x3C8}, {"omega", 0x3C9},
        {"varepsilon", 0x3F5}, {"vartheta", 0x3D1}, {"Gamma", 0x393}, {"Delta", 0x394}, {"Theta", 0x398}, {"Lambda", 0x39B}, {"Xi", 0x39E},
        {"Pi", 0x3A0}, {"Sigma", 0x3A3}, {"Phi", 0x3A6}, {"Psi", 0x3A8}, {"Omega", 0x3A9},
        {"pm", 0xB1}, {"mp", 0x2213}, {"times", 0xD7}, {"div", 0xF7}, {"cdot", 0x22C5}, {"leq", 0x2264}, {"geq", 0x2265}, {"neq", 0x2260},
        {"ll", 0x226A}, {"gg", 0x226B}, {"approx", 0x2248}, {"equiv", 0x2261}, {"cong", 0x2245}, {"infty", 0x221E}, {"partial", 0x2202},
        {"nabla", 0x2207}, {"rightarrow", 0x2192}, {"leftarrow", 0x2190}, {"Rightarrow", 0x21D2}, {"Leftarrow", 0x21D0},
        {"leftrightarrow", 0x2194}, {"Leftrightarrow", 0x21D4}, {"uparrow", 0x2191}, {"downarrow", 0x2193}, {"mapsto", 0x21A6},
        {"in", 0x2208}, {"notin", 0x2209}, {"subset", 0x2282}, {"supset", 0x2283}, {"subseteq", 0x2286}, {"supseteq", 0x2287},
        {"cup", 0x222A}, {"cap", 0x2229}, {"emptyset", 0x2205}, {"setminus", 0x2216}, {"wedge", 0x2227}, {"vee", 0x2228}, {"neg", 0xAC},
        {"forall", 0x2200}, {"exists", 0x2203}, {"degree", 0xB0}, {"circ", 0x2218}, {"bullet", 0x2219}, {"ldots", 0x2026}, {"cdots", 0x22EF},
        {"vdots", 0x22EE}, {"ddots", 0x22F1}, {"angle", 0x2220}, {"perp", 0x22A5}, {"parallel", 0x2225}, {"sim", 0x223C}, {"simeq", 0x2243},
        {"propto", 0x221D}, {"prime", 0x2032}, {"oplus", 0x2295}, {"otimes", 0x2297}, {"langle", 0x27E8}, {"rangle", 0x27E9},
        {"lfloor", 0x230A}, {"rfloor", 0x230B}, {"lceil", 0x2308}, {"rceil", 0x2309}, {"hbar", 0x210F}, {"ell", 0x2113}};
    return m;
}
const QStringList &functions() {
    static const QStringList f{"sin", "cos", "tan", "cot", "sec", "csc", "arcsin", "arccos", "arctan", "sinh", "cosh", "tanh",
                               "log", "ln", "exp", "lim", "max", "min", "sup", "inf", "det", "gcd"};
    return f;
}
struct Named { const char *name; uint code; };
const Named ACCENTS[] = {{"hat", 0x302}, {"tilde", 0x303}, {"vec", 0x20D7}, {"dot", 0x307}, {"ddot", 0x308}, {"check", 0x30C},
                         {"acute", 0x301}, {"grave", 0x300}, {"breve", 0x306}, {"bar", 0x305}, {"macron", 0x304}};
const Named NARY[] = {{"sum", 0x2211}, {"prod", 0x220F}, {"coprod", 0x2210}, {"int", 0x222B}, {"oint", 0x222E}, {"iint", 0x222C},
                      {"iiint", 0x222D}, {"bigcup", 0x22C3}, {"bigcap", 0x22C2}, {"bigvee", 0x22C1}, {"bigwedge", 0x22C0}};
bool isIntegral(uint c) { return c >= 0x222B && c <= 0x2233; }

// ---------------- LaTeX -> OMML ----------------
struct Latex {
    const QString s;
    int i = 0, depth = 0;

    static QString run(const QString &text, const char *sty = nullptr) {
        return QString("<m:r>") + (sty ? QString("<m:rPr><m:sty m:val=\"%1\"/></m:rPr>").arg(sty) : QString()) +
               "<w:rPr><w:rFonts w:ascii=\"Cambria Math\" w:hAnsi=\"Cambria Math\"/></w:rPr><m:t xml:space=\"preserve\">" + text.toHtmlEscaped() + "</m:t></m:r>";
    }
    static QString e(const QString &x) { return "<m:e>" + x + "</m:e>"; }
    void skip() { while (i < s.size() && s[i].isSpace()) i++; }
    QString command() {
        QString n;
        while (i < s.size() && s[i].isLetter() && s[i].unicode() < 128) n += s[i++];
        if (n.isEmpty() && i < s.size()) n = s[i++];
        return n;
    }
    bool follows(const char *word) {
        skip();
        if (!QStringView(s).mid(i).startsWith(QLatin1String(word))) return false;
        i += int(qstrlen(word));
        return true;
    }
    QString rawGroup() {  // nội dung {…} giữ nguyên chữ
        skip();
        if (i >= s.size() || s[i] != '{') return {};
        const int end = s.indexOf('}', i);
        const QString t = s.mid(i + 1, end < 0 ? -1 : end - i - 1);
        i = end < 0 ? s.size() : end + 1;
        return t;
    }
    QString delimiter() {
        skip();
        if (i >= s.size()) return {};
        const QChar c = s[i++];
        if (c == '.') return {};
        if (c != '\\') return QString(c);
        const QString n = command();
        if (n == "|") return str(0x2016);
        if (symbols().contains(n)) return str(symbols().value(n));
        return n;  // \{ \}
    }
    // các hàng của một môi trường; cellsSplit: tách ô bằng &
    QVector<QStringList> rows(bool cellsSplit) {
        QVector<QStringList> out{{QString()}};
        while (i < s.size()) {
            skip();
            if (i >= s.size()) break;
            if (s.mid(i, 4) == "\\end") { i += 4; rawGroup(); break; }
            if (s.mid(i, 2) == "\\\\") { i += 2; out.append({QString()}); continue; }
            if (cellsSplit && s[i] == '&') { i++; out.last().append(QString()); continue; }
            const int before = i;
            out.last().last() += sequence(0, false, cellsSplit ? 1 : 2);
            if (i == before) i++;
        }
        return out;
    }
    QString environment(const QString &name) {
        const bool equations = name == "cases" || name.startsWith("align") || name == "gathered";
        const auto table = rows(!equations);
        if (equations) {
            QString arr = "<m:eqArr>";
            for (const QStringList &r : table) arr += e(r.join(QString()));
            arr += "</m:eqArr>";
            if (name != "cases") return arr;
            return "<m:d><m:dPr><m:begChr m:val=\"{\"/><m:endChr m:val=\"\"/></m:dPr>" + e(arr) + "</m:d>";
        }
        int cols = 1;
        for (const QStringList &r : table) cols = qMax(cols, int(r.size()));
        QString m = "<m:m><m:mPr><m:mcs><m:mc><m:mcPr><m:count m:val=\"" + QString::number(cols) + "\"/><m:mcJc m:val=\"center\"/></m:mcPr></m:mc></m:mcs></m:mPr>";
        for (const QStringList &r : table) {
            m += "<m:mr>";
            for (int c = 0; c < cols; c++) m += e(r.value(c));
            m += "</m:mr>";
        }
        m += "</m:m>";
        const char *open = name == "pmatrix" ? "(" : name == "bmatrix" ? "[" : name == "vmatrix" ? "|" : name == "Bmatrix" ? "{" : nullptr;
        if (!open) return m;
        const char *close = name == "pmatrix" ? ")" : name == "bmatrix" ? "]" : name == "vmatrix" ? "|" : "}";
        return QString("<m:d><m:dPr><m:begChr m:val=\"%1\"/><m:endChr m:val=\"%2\"/></m:dPr>").arg(open, close) + e(m) + "</m:d>";
    }
    // một "nguyên tử": nhóm {…}, lệnh, hoặc một ký tự
    QString atom() {
        skip();
        if (i >= s.size() || depth > 30) return {};
        const QChar c = s[i++];
        if (c == '{') {
            depth++;
            const QString x = sequence('}');
            depth--;
            return x;
        }
        if (c != '\\') {
            if (c.isHighSurrogate() && i < s.size()) return run(QString(c) + s[i++]);
            return run(QString(c == '-' ? QChar(0x2212) : c == '*' ? QChar(0x2217) : c));
        }
        depth++;
        const QString x = named(command());
        depth--;
        return x;
    }
    QString named(const QString &n) {
        if (n == "frac" || n == "dfrac" || n == "tfrac") {
            const QString a = atom(), b = atom();
            return "<m:f><m:num>" + a + "</m:num><m:den>" + b + "</m:den></m:f>";
        }
        if (n == "nobarfrac" || n == "binom") {
            const QString a = atom(), b = atom();
            const QString f = "<m:f><m:fPr><m:type m:val=\"noBar\"/></m:fPr><m:num>" + a + "</m:num><m:den>" + b + "</m:den></m:f>";
            return n == "binom" ? "<m:d>" + e(f) + "</m:d>" : f;
        }
        if (n == "sqrt") {
            skip();
            QString degree;
            if (i < s.size() && s[i] == '[') {
                i++;
                degree = sequence(']');
            }
            const QString x = atom();
            return degree.isEmpty() ? "<m:rad><m:radPr><m:degHide m:val=\"1\"/></m:radPr><m:deg/>" + e(x) + "</m:rad>"
                                    : "<m:rad><m:deg>" + degree + "</m:deg>" + e(x) + "</m:rad>";
        }
        for (const Named &op : NARY) {
            if (n != op.name) continue;
            QString sub, sup, loc = isIntegral(op.code) ? "subSup" : "undOvr";
            if (follows("\\limits")) loc = "undOvr";
            else if (follows("\\nolimits")) loc = "subSup";
            for (skip(); i < s.size() && (s[i] == '_' || s[i] == '^'); skip()) {
                const bool low = s[i++] == '_';
                (low ? sub : sup) = atom();
            }
            const QString body = atom();
            QString pr = "<m:naryPr><m:chr m:val=\"" + str(op.code) + "\"/><m:limLoc m:val=\"" + loc + "\"/>";
            if (sub.isEmpty()) pr += "<m:subHide m:val=\"1\"/>";
            if (sup.isEmpty()) pr += "<m:supHide m:val=\"1\"/>";
            return "<m:nary>" + pr + "</m:naryPr><m:sub>" + sub + "</m:sub><m:sup>" + sup + "</m:sup>" + e(body) + "</m:nary>";
        }
        if (n == "left") {
            const QString open = delimiter();
            QStringList parts;
            for (;;) {
                parts << sequence(0, true);
                if (follows("\\middle")) { delimiter(); continue; }
                break;
            }
            const QString close = follows("\\right") ? delimiter() : QString();
            QString x = "<m:d><m:dPr><m:begChr m:val=\"" + open.toHtmlEscaped() + "\"/><m:endChr m:val=\"" + close.toHtmlEscaped() + "\"/></m:dPr>";
            for (const QString &p : std::as_const(parts)) x += e(p);
            return x + "</m:d>";
        }
        if (n == "begin") return environment(rawGroup());
        if (n == "overline") return "<m:bar><m:barPr><m:pos m:val=\"top\"/></m:barPr>" + e(atom()) + "</m:bar>";
        if (n == "underline") return "<m:bar><m:barPr><m:pos m:val=\"bot\"/></m:barPr>" + e(atom()) + "</m:bar>";
        for (const Named &a : ACCENTS)
            if (n == a.name) return "<m:acc><m:accPr><m:chr m:val=\"" + str(a.code) + "\"/></m:accPr>" + e(atom()) + "</m:acc>";
        if (n == "underbrace") return "<m:groupChr><m:groupChrPr><m:chr m:val=\"" + str(0x23DF) + "\"/><m:pos m:val=\"bot\"/></m:groupChrPr>" + e(atom()) + "</m:groupChr>";
        if (n == "overbrace") return "<m:groupChr><m:groupChrPr><m:chr m:val=\"" + str(0x23DE) + "\"/><m:pos m:val=\"top\"/><m:vertJc m:val=\"bot\"/></m:groupChrPr>" + e(atom()) + "</m:groupChr>";
        if (n == "underset" || n == "overset") {
            const QString lim = atom(), base = atom();
            const QString tag = n == "underset" ? "m:limLow" : "m:limUpp";
            return "<" + tag + ">" + e(base) + "<m:lim>" + lim + "</m:lim></" + tag + ">";
        }
        if (n == "func") {
            const QString name = atom(), arg = atom();
            return "<m:func><m:fName>" + name + "</m:fName>" + e(arg) + "</m:func>";
        }
        if (n == "text" || n == "mathrm" || n == "operatorname") return run(rawGroup(), "p");
        if (n == "mathbf") return run(rawGroup(), "b");
        if (n == "boldsymbol") return run(rawGroup(), "bi");
        if (functions().contains(n)) {
            skip();
            if (i < s.size() && s[i] == '{') return "<m:func><m:fName>" + run(n, "p") + "</m:fName>" + e(atom()) + "</m:func>";
            return run(n, "p");
        }
        if (n == "le") return run(str(0x2264));
        if (n == "ge") return run(str(0x2265));
        if (n == "ne") return run(str(0x2260));
        if (n == "to") return run(str(0x2192));
        if (n == "backslash") return run("\\");
        if (symbols().contains(n)) return run(str(symbols().value(n)));
        if (n == "," || n == ";" || n == " " || n == "quad") return run(" ");
        return run(n);
    }
    // ^ và _ đứng sau một nguyên tử
    QString scripts(const QString &base) {
        skip();
        QString sub, sup;
        while (i < s.size() && (s[i] == '_' || s[i] == '^')) {
            const bool low = s[i++] == '_';
            (low ? sub : sup) = atom();
            skip();
        }
        if (sub.isEmpty() && sup.isEmpty()) return base;
        if (sup.isEmpty()) return "<m:sSub>" + e(base) + "<m:sub>" + sub + "</m:sub></m:sSub>";
        if (sub.isEmpty()) return "<m:sSup>" + e(base) + "<m:sup>" + sup + "</m:sup></m:sSup>";
        return "<m:sSubSup>" + e(base) + "<m:sub>" + sub + "</m:sub><m:sup>" + sup + "</m:sup></m:sSubSup>";
    }
    // env: 0 ngoài môi trường, 1 ô ma trận (dừng ở & và \\), 2 hàng phương trình (dừng ở \\, & là chữ)
    QString sequence(char end = 0, bool untilRight = false, int env = 0) {
        QString out, letters;
        auto flush = [&] { if (!letters.isEmpty()) out += run(letters); letters.clear(); };
        while (i < s.size()) {
            const QChar c = s[i];
            if (end && c == end) { i++; break; }
            if (untilRight) {
                const QStringView rest = QStringView(s).mid(i);
                if ((rest.startsWith(QLatin1String("\\right")) && !rest.startsWith(QLatin1String("\\rightarrow"))) || rest.startsWith(QLatin1String("\\middle"))) break;
            }
            if (env && (s.mid(i, 2) == "\\\\" || s.mid(i, 4) == "\\end" || (env == 1 && c == '&'))) break;
            if (c.isSpace()) { i++; continue; }
            // gom các ký tự thường liền nhau thành một đoạn chữ
            const bool plain = c != '\\' && c != '{' && c != '}' && c != '^' && c != '_' && !c.isSurrogate();
            if (plain) {
                int j = i + 1;
                while (j < s.size() && s[j] == ' ') j++;
                if (j >= s.size() || (s[j] != '^' && s[j] != '_')) {
                    letters += c == '-' ? QChar(0x2212) : c == '*' ? QChar(0x2217) : c;
                    i++;
                    continue;
                }
            }
            if (c == '}') { i++; continue; }
            flush();
            out += c == '^' || c == '_' ? scripts(run("")) : scripts(atom());
        }
        flush();
        return out;
    }
};

// ---------------- OMML -> LaTeX ----------------
struct Node {
    QString name, text;
    QHash<QString, QString> at;
    QVector<Node> kids;
    const Node *kid(const char *n) const {
        for (const Node &k : kids)
            if (k.name == QLatin1String(n)) return &k;
        return nullptr;
    }
    // giá trị m:val của thuộc tính con pr/tag; fallback nếu không ghi
    QString prop(const char *pr, const char *tag, const QString &fallback = QString()) const {
        const Node *p = kid(pr), *t = p ? p->kid(tag) : nullptr;
        return t ? t->at.value("m:val") : fallback;
    }
    bool flag(const char *pr, const char *tag) const {
        const Node *p = kid(pr), *t = p ? p->kid(tag) : nullptr;
        if (!t) return false;
        const QString v = t->at.value("m:val", "1");
        return v != "0" && v != "off" && v != "false";
    }
};

bool parseTree(const QString &xml, Node &root) {
    QXmlStreamReader x(xml);
    x.setNamespaceProcessing(false);  // giữ tiền tố m:, w: như trong tệp
    QVector<Node> stack{Node()};
    int count = 0;
    while (!x.atEnd()) {
        const auto t = x.readNext();
        if (t == QXmlStreamReader::StartElement) {
            if (++count > 20000 || stack.size() > 100) return false;
            Node n;
            n.name = x.qualifiedName().toString();
            for (const auto &a : x.attributes()) n.at.insert(a.qualifiedName().toString(), a.value().toString());
            stack.append(n);
        } else if (t == QXmlStreamReader::EndElement) {
            const Node n = stack.takeLast();
            stack.last().kids.append(n);
        } else if (t == QXmlStreamReader::Characters)
            stack.last().text += x.text();
    }
    if (x.hasError() || stack.size() != 1 || stack[0].kids.size() != 1) return false;
    root = stack[0].kids[0];
    return true;
}

struct Back {
    bool exact = true;

    static bool single(const QString &x) {
        static const QRegularExpression one("^(\\\\[A-Za-z]+ ?|[^\\\\{}])$");
        return one.match(x).hasMatch();
    }
    static QString group(const QString &x) { return "{" + x.trimmed() + "}"; }

    QString chars(const QString &text, bool equations) {
        static QHash<uint, QString> reverse;
        if (reverse.isEmpty())
            for (auto it = symbols().begin(); it != symbols().end(); ++it) reverse.insert(it.value(), it.key());
        QString out;
        for (const uint u : text.toUcs4()) {
            if (reverse.contains(u)) out += "\\" + reverse.value(u) + " ";
            else if (u == 0x2212) out += "-";
            else if (u == 0x2217) out += "*";
            else if (u == '\\') out += "\\backslash ";
            else if (u == '{' || u == '}' || u == '^' || u == '_') out += "\\" + str(u);
            else if (u == '&') out += equations ? "&" : "\\&";
            else if (u == ' ') out += "\\ ";
            else out += str(u);
        }
        return out;
    }
    QString all(const Node *n, bool equations = false) {
        QString out;
        if (!n) return out;
        for (const Node &k : n->kids) out += one(k, equations);
        return out;
    }
    QString one(const Node &n, bool equations) {
        const QString &t = n.name;
        if (t.endsWith("Pr")) return {};
        // dấu trang tự sinh và dấu soát lỗi của Word: không mang nội dung
        if (t == "w:proofErr" || t == "w:bookmarkEnd" || (t == "w:bookmarkStart" && n.at.value("w:name") == "_GoBack")) return {};
        if (t == "m:r") {
            QString text;
            for (const Node &k : n.kids)
                if (k.name == "m:t" || k.name == "w:t") text += k.text;
                else if (!k.name.endsWith("Pr")) exact = false;
            if (const Node *mr = n.kid("m:rPr"))
                for (const Node &k : mr->kids)
                    if (k.name != "m:sty" && k.name != "m:nor") exact = false;
            const QString sty = n.flag("m:rPr", "m:nor") ? QStringLiteral("p") : n.prop("m:rPr", "m:sty", "i");
            if (sty == "i" || text.isEmpty()) return chars(text, equations);
            if (sty == "p" && functions().contains(text)) return "\\" + text + " ";
            if (text.contains('}')) { exact = false; return chars(text, equations); }
            return QString(sty == "p" ? "\\text{" : sty == "b" ? "\\mathbf{" : "\\boldsymbol{") + text + "}";
        }
        if (t == "m:f") {
            const QString type = n.prop("m:fPr", "m:type", "bar");
            if (type != "bar" && type != "noBar") exact = false;
            return QString(type == "noBar" ? "\\nobarfrac" : "\\frac") + group(all(n.kid("m:num"))) + group(all(n.kid("m:den")));
        }
        if (t == "m:rad") {
            const QString deg = all(n.kid("m:deg")).trimmed();
            if (n.flag("m:radPr", "m:degHide") || deg.isEmpty()) return "\\sqrt" + group(all(n.kid("m:e")));
            return "\\sqrt[" + deg + "]" + group(all(n.kid("m:e")));
        }
        if (t == "m:sSup" || t == "m:sSub" || t == "m:sSubSup") {
            QString base = all(n.kid("m:e"));
            if (!single(base)) base = group(base);
            if (t != "m:sSup") base += "_" + group(all(n.kid("m:sub")));
            if (t != "m:sSub") base += "^" + group(all(n.kid("m:sup")));
            return base;
        }
        if (t == "m:nary") {
            const QString chr = n.prop("m:naryPr", "m:chr", str(0x222B));
            const uint code = chr.isEmpty() ? 0 : chr.toUcs4().first();
            QString name;
            for (const Named &op : NARY)
                if (op.code == code) name = op.name;
            if (name.isEmpty()) { exact = false; name = "sum"; }
            QString out = "\\" + name;
            const QString usual = isIntegral(code) ? "subSup" : "undOvr", loc = n.prop("m:naryPr", "m:limLoc", usual);
            if (loc != usual) out += loc == "undOvr" ? "\\limits" : "\\nolimits";
            const QString sub = all(n.kid("m:sub")).trimmed(), sup = all(n.kid("m:sup")).trimmed();
            if (!n.flag("m:naryPr", "m:subHide") && !sub.isEmpty()) out += "_" + group(sub);
            if (!n.flag("m:naryPr", "m:supHide") && !sup.isEmpty()) out += "^" + group(sup);
            return out + group(all(n.kid("m:e")));
        }
        if (t == "m:d") {
            const QString open = n.prop("m:dPr", "m:begChr", "("), close = n.prop("m:dPr", "m:endChr", ")");
            QVector<const Node *> es;
            for (const Node &k : n.kids)
                if (k.name == "m:e") es << &k;
            if (es.size() > 1 && n.prop("m:dPr", "m:sepChr", "|") != "|") exact = false;
            auto only = [](const Node *e) -> const Node * {
                const Node *found = nullptr;
                for (const Node &k : e->kids) {
                    if (k.name.endsWith("Pr")) continue;
                    if (found) return nullptr;
                    found = &k;
                }
                return found;
            };
            if (es.size() == 1) {
                const Node *in = only(es[0]);
                if (in && in->name == "m:eqArr" && open == "{" && close.isEmpty()) return "\\begin{cases}" + lines(*in) + "\\end{cases}";
                if (in && in->name == "m:f" && open == "(" && close == ")" && in->prop("m:fPr", "m:type") == "noBar")
                    return "\\binom" + group(all(in->kid("m:num"))) + group(all(in->kid("m:den")));
            }
            auto delim = [&](const QString &c) -> QString {
                if (c.isEmpty()) return ".";
                if (c == "(" || c == ")" || c == "[" || c == "]" || c == "|") return c;
                if (c == "{" || c == "}") return "\\" + c;
                if (c == str(0x2016)) return "\\|";
                for (const char *name : {"langle", "rangle", "lfloor", "rfloor", "lceil", "rceil"})
                    if (c == str(symbols().value(name))) return QString("\\") + name + " ";
                exact = false;
                return ".";
            };
            QString out = "\\left" + delim(open);
            for (int i = 0; i < es.size(); i++) out += (i ? "\\middle|" : " ") + all(es[i]);
            return out.trimmed() + "\\right" + delim(close);
        }
        if (t == "m:m") {
            QStringList rows;
            for (const Node &r : n.kids) {
                if (r.name != "m:mr") continue;
                QStringList cells;
                for (const Node &c : r.kids)
                    if (c.name == "m:e") cells << all(&c).trimmed();
                rows << cells.join(" & ");
            }
            return "\\begin{matrix}" + rows.join(" \\\\ ") + "\\end{matrix}";
        }
        if (t == "m:eqArr") return "\\begin{aligned}" + lines(n) + "\\end{aligned}";
        if (t == "m:func") {
            const QString name = all(n.kid("m:fName")).trimmed(), arg = group(all(n.kid("m:e")));
            if (name.startsWith('\\') && functions().contains(name.mid(1))) return name + arg;
            return "\\func" + group(name) + arg;
        }
        if (t == "m:limLow" || t == "m:limUpp")
            return QString(t == "m:limLow" ? "\\underset" : "\\overset") + group(all(n.kid("m:lim"))) + group(all(n.kid("m:e")));
        if (t == "m:acc") {
            const QString chr = n.prop("m:accPr", "m:chr", str(0x302));
            for (const Named &a : ACCENTS)
                if (chr == str(a.code)) return QString("\\") + a.name + group(all(n.kid("m:e")));
            exact = false;
            return "\\hat" + group(all(n.kid("m:e")));
        }
        if (t == "m:bar") return QString(n.prop("m:barPr", "m:pos", "bot") == "top" ? "\\overline" : "\\underline") + group(all(n.kid("m:e")));
        if (t == "m:groupChr") {
            const QString chr = n.prop("m:groupChrPr", "m:chr", str(0x23DF)), pos = n.prop("m:groupChrPr", "m:pos", "bot");
            if (chr == str(0x23DF) && pos == "bot") return "\\underbrace" + group(all(n.kid("m:e")));
            if (chr == str(0x23DE) && pos == "top") return "\\overbrace" + group(all(n.kid("m:e")));
        }
        exact = false;  // phần không diễn tả được: giữ chữ bên trong
        return all(&n, equations);
    }
    QString lines(const Node &arr) {
        QStringList rows;
        for (const Node &c : arr.kids)
            if (c.name == "m:e") rows << all(&c, true).trimmed();
        return rows.join(" \\\\ ");
    }
};

QString tidy(QString x) {
    static const QRegularExpression gap("(\\\\[A-Za-z]+) (?=[^A-Za-z]|$)");
    x.replace(gap, "\\1");
    return x.trimmed();
}
QString plainLatex(const Node &math, bool &exact) {
    Back b;
    const QString x = tidy(b.all(&math));
    exact = b.exact;
    return x;
}
}  // namespace

QString latexToOmml(const QString &latex) {
    Latex p{latex.trimmed()};
    return "<m:oMath>" + p.sequence() + "</m:oMath>";
}

MathSource ommlToLatex(const QString &raw) {
    MathSource r;
    Node root;
    if (raw.size() > 400000 || !parseTree(raw, root)) return r;
    const Node *math = &root;
    if (root.name == "m:oMathPara") {
        math = nullptr;
        for (const Node &k : root.kids) {
            if (k.name != "m:oMath") continue;
            if (math) return r;  // nhiều công thức trong một khối: chưa sửa được
            math = &k;
        }
    }
    if (!math || math->name != "m:oMath") return r;
    bool exact = false, again = false;
    r.latex = plainLatex(*math, exact);
    Node back;
    r.ok = true;
    r.exact = exact && parseTree(latexToOmml(r.latex), back) && plainLatex(back, again) == r.latex;
    return r;
}

QString rebuildOmml(const QString &oldRaw, const QString &latex) {
    QString made = latexToOmml(latex);
    static const QRegularExpression runPr("<m:r>(?:(?!</m:r>).)*?(<w:rPr>.*?</w:rPr>)", QRegularExpression::DotMatchesEverythingOption);
    const auto m = runPr.match(oldRaw);
    if (m.hasMatch()) made.replace("<w:rPr><w:rFonts w:ascii=\"Cambria Math\" w:hAnsi=\"Cambria Math\"/></w:rPr>", m.captured(1));
    if (!oldRaw.startsWith("<m:oMathPara")) return made;
    static const QRegularExpression paraPr("<m:oMathParaPr\\s*/>|<m:oMathParaPr>.*?</m:oMathParaPr>", QRegularExpression::DotMatchesEverythingOption);
    return "<m:oMathPara>" + paraPr.match(oldRaw).captured(0) + made + "</m:oMathPara>";
}
