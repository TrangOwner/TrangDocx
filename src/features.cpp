// Công cụ cho luận văn: ô gộp, cước chú, chú thích hình/bảng, mục lục, phân đoạn.
#include "editor.h"
#include "i18n.h"

// Một "chạy" XML cho các phần của trường
static QString fieldChar(const char *type) { return QString("<w:r><w:fldChar w:fldCharType=\"%1\"/></w:r>").arg(type); }
static QString instrRun(const QString &instr) {
    return "<w:r><w:instrText xml:space=\"preserve\">" + QString(instr).replace('&', "&amp;").replace('<', "&lt;").replace('>', "&gt;") +
           "</w:instrText></w:r>";
}
// Nội dung lệnh của trường trong một phần giữ nguyên ("" nếu không phải)
static QString instrOf(const QString &raw) {
    static const QRegularExpression re("<w:instrText[^>]*>(.*)</w:instrText>", QRegularExpression::DotMatchesEverythingOption);
    if (!raw.contains("instrText")) return {};
    return re.match(raw).captured(1).replace("&quot;", "\"").replace("&apos;", "'").replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&");
}
static QString seqName(const QString &label) { return label.trimmed().replace(' ', '_'); }

static void appendMark(Doc &d, Para &p, CharFmt f, const QString &raw) {
    f.raw = raw;
    f.link.clear();
    p.insert(p.len(), QString(TOKEN), d.intern(f));
}

// ---------- ô gộp ----------
void Editor::mergeCells() {
    if (!inTable() || anc.b != cur.b || anc.c == cur.c) { emit notice(L("Bôi chọn từ 2 ô trở lên trong cùng một bảng")); return; }
    change([&] {
        Block &t = doc.blocks[cur.b];
        t.ensureMerge();
        const int cols = t.cols;
        int r0 = qMin(anc.c / cols, cur.c / cols), r1 = qMax(anc.c / cols, cur.c / cols);
        int c0 = qMin(anc.c % cols, cur.c % cols), c1 = qMax(anc.c % cols, cur.c % cols);
        for (bool grew = true; grew;) {  // lấy trọn các ô đã gộp mà vùng chọn chạm tới
            grew = false;
            for (int i = 0; i < t.cells.size(); i++) {
                if (t.covered(i)) continue;
                const int r = i / cols, c = i % cols, ce = c + t.hspan(i) - 1;
                int re = r;
                if (t.vmerge(i) == 1) while (re + 1 < t.rows && t.vmerge((re + 1) * cols + c) == 2) re++;
                if (re < r0 || r > r1 || ce < c0 || c > c1) continue;
                if (r < r0) r0 = r, grew = true;
                if (re > r1) r1 = re, grew = true;
                if (c < c0) c0 = c, grew = true;
                if (ce > c1) c1 = ce, grew = true;
            }
        }
        const int head = r0 * cols + c0;
        // vùng gộp chạm ô đệm đầu/cuối hàng: các ô đó thành ô thật, bỏ khai báo hàng bắt đầu muộn / kết thúc sớm
        for (int r = r0; r <= r1; r++)
            for (int c = c0; c <= c1; c++) {
                const int i = r * cols + c;
                if (!t.tcExtra[i].contains("<tv:pad/>")) continue;
                static const QRegularExpression before("<w:(?:gridBefore|wBefore)\\b[^>]*/>"), after("<w:(?:gridAfter|wAfter)\\b[^>]*/>");
                if (r < t.trPr.size()) t.trPr[r].remove(c == 0 ? before : after);
                t.tcExtra[i].remove("<tv:pad/>");
                for (int k = c + 1; k < cols && !t.hspan(r * cols + k); k++) t.tcExtra[r * cols + k].remove("<tv:pad/>");
            }
        for (int r = r0; r <= r1; r++)
            for (int c = c0; c <= c1; c++) {
                const int i = r * cols + c;
                if (i == head) continue;
                Para &from = t.cells[i], &to = t.cells[head];
                if (!t.covered(i) && !from.text.isEmpty()) {
                    if (to.text.isEmpty()) to = from;
                    else {
                        CharFmt mark = doc.formats[to.endFmt];
                        doc.cellParas << t.cells[i].pf;
                        mark.cellPara = doc.cellParas.size();
                        to.insert(to.len(), QString(PARA_SEP), doc.intern(mark));
                        to.append(from);
                    }
                }
                from.text.clear();
                from.fmt.clear();
                from.touch();
            }
        for (int r = r0; r <= r1; r++)
            for (int c = c0; c <= c1; c++) {
                const int i = r * cols + c;
                t.span[i] = c == c0 ? c1 - c0 + 1 : 0;
                t.vm[i] = c == c0 && r1 > r0 ? (r == r0 ? 1 : 2) : 0;
                t.tcExtra[i] = t.tcExtra[head].remove(QRegularExpression("<w:tcW\\b[^>]*/>"));  // bề rộng tính lại
            }
        cur = anc = {cur.b, head, t.cells[head].len()};
    });
}
void Editor::splitCell() {
    if (!inTable()) return;
    const Block &b = doc.blocks[cur.b];
    if (b.hspan(cur.c) <= 1 && b.vmerge(cur.c) != 1) { emit notice(L("Ô này chưa được gộp")); return; }
    change([&] {
        for (QString &x : doc.blocks[cur.b].tcExtra) x.remove(QRegularExpression("<w:tcW\\b[^>]*/>"));
        Block &t = doc.blocks[cur.b];
        t.ensureMerge();
        const int r = cur.c / t.cols, c = cur.c % t.cols, n = t.span[cur.c];
        int last = r;
        if (t.vm[cur.c] == 1) while (last + 1 < t.rows && t.vm[(last + 1) * t.cols + c] == 2) last++;
        for (int i = r; i <= last; i++)
            for (int k = c; k < qMin(t.cols, c + n); k++) {
                t.span[i * t.cols + k] = 1;
                t.vm[i * t.cols + k] = 0;
            }
        anc = cur;
    });
}

// ---------- cước chú ----------
int Editor::footnoteAtCursor() const {
    const Para *q = paraAt(cur);
    if (!q) return -1;
    for (int i : {cur.o, cur.o - 1}) {
        if (i < 0 || i >= q->len()) continue;
        const int id = Doc::noteId(doc.formats[q->fmt[i]].raw);
        if (id >= 0) return id;
    }
    return -1;
}
void Editor::insertFootnote(const QString &text, bool endnote) {
    if (!paraAt(cur) || text.trimmed().isEmpty()) return;
    change([&] {
        cur = anc = qMax(cur, anc);
        const int base = endnote ? Doc::END_NOTE : 0;
        int id = base + 1;  // 0 và 1 dành cho vạch ngăn trong một số tệp
        for (int k : doc.notes.keys()) if (k >= base && k < base + Doc::END_NOTE) id = qMax(id, k);
        for (const CharFmt &f : doc.formats) {
            const int k = Doc::noteId(f.raw);
            if (k >= base && k < base + Doc::END_NOTE) id = qMax(id, k);
        }
        id++;
        const QString kind = endnote ? "endnote" : "footnote", style = endnote ? "EndnoteReference" : "FootnoteReference";
        CharFmt f = currentFmt();
        f.vert = 1;
        f.link.clear();
        f.raw = "<w:r><w:rPr><w:rStyle w:val=\"" + style + "\"/><w:vertAlign w:val=\"superscript\"/></w:rPr>"
                "<w:" + kind + "Reference w:id=\"" + QString::number(id - base) + "\"/></w:r>";
        Para &p = para(cur);
        while (cur.o > 0 && cur.o < p.len() && p.fmt[cur.o] == p.fmt[cur.o - 1] && !doc.formats[p.fmt[cur.o]].raw.isEmpty()) cur.o++;
        p.insert(cur.o, "1", doc.intern(f));
        cur.o++;
        anc = cur;
        doc.notes[id] = text.trimmed();
    });
    // số cước chú có thể dài hơn một chữ số sau khi đánh lại
    const Para *q = paraAt(cur);
    while (q && cur.o > 0 && cur.o < q->len() && q->fmt[cur.o] == q->fmt[cur.o - 1] && !doc.formats[q->fmt[cur.o]].raw.isEmpty()) cur.o++;
    anc = cur;
    typingFmt = -1;
}
void Editor::editFootnote(int id, const QString &text) {
    if (text.trimmed().isEmpty() || text.trimmed() == doc.notes.value(id)) return;
    change([&] {
        doc.notes[id] = text.trimmed();
        doc.noteRaw.remove(id);
    });
}

// ---------- chú thích hình, bảng ----------
void Editor::insertCaption(const QString &label, const QString &text) {
    if (label.trimmed().isEmpty()) return;
    change([&] {
        if (hasSel() && !selectedObject()) cur = anc = qMax(cur, anc);
        CharFmt c = doc.formats[0];
        c.bold = true;
        c.italic = false;
        c.raw.clear();
        c.link.clear();
        const int plain = doc.intern(c);
        Block nb;
        Para &p = nb.para;
        p.pf.align = 1;
        p.pf.spacing = 1.0;
        p.pf.before = 0;
        p.pf.after = 6;
        p.pf.pStyle = "Caption";
        p.pf.pStyleKind = Normal;
        p.endFmt = plain;
        p.insert(0, label.trimmed() + " ", plain);
        appendMark(doc, p, c, fieldChar("begin"));
        appendMark(doc, p, c, instrRun(" SEQ " + seqName(label) + " \\* ARABIC "));
        appendMark(doc, p, c, fieldChar("separate"));
        p.insert(p.len(), "1", plain);
        appendMark(doc, p, c, fieldChar("end"));
        if (!text.trimmed().isEmpty()) p.insert(p.len(), ". " + text.trimmed(), plain);
        // tên bảng đặt trên bảng, tên hình đặt dưới hình
        const bool above = label.trimmed() == "Bảng" || label.trimmed() == "Table";
        int at = cur.b + 1;
        const Block &here = doc.blocks[cur.b];
        if (here.kind == Block::Table || here.kind == Block::Image) at = above ? cur.b : cur.b + 1;
        else if (here.kind == Block::Text && here.para.text.isEmpty() && here.para.pf.sect.isEmpty()) { at = cur.b; doc.blocks.remove(at); }
        doc.blocks.insert(at, nb);
        cur = anc = {at, -1, doc.blocks[at].para.len()};
    });
    cur.o = paraAt(cur)->len();  // số thứ tự có thể đã đổi độ dài
    anc = cur;
    viewport()->update();
}

// ---------- mục lục ----------
int Editor::pageOfBlock(int b) const {
    for (const Placed &l : lines) if (l.b == b && l.c < 0) return l.page;
    return 0;
}
void Editor::placeBlocks(const QVector<Block> &blocks, int at) {
    for (int i = 0; i < blocks.size(); i++) doc.blocks.insert(at + i, blocks[i]);
}
QVector<Block> Editor::makeToc(const QString &instr, const QString &caption) {
    int depth = 3;
    static const QRegularExpression range("\\\\o\\s*\"(\\d)-(\\d)\"");
    const auto m = range.match(instr);
    if (m.hasMatch()) depth = qBound(1, m.captured(2).toInt(), 3);
    const QRegularExpression seq("\\bSEQ\\s+" + QRegularExpression::escape(caption) + "(?=[\\s\\\\]|$)");

    struct Target { int b, level; QString text; };
    QList<Target> targets;
    for (int b = 0; b < doc.blocks.size(); b++) {
        const Block &bl = doc.blocks[b];
        if (bl.kind != Block::Text || bl.para.pf.toc) continue;
        const Para &p = bl.para;
        int level = 1;
        if (caption.isEmpty()) {
            if (p.pf.style < H1 || p.pf.style > H3) continue;
            level = p.pf.style - H1 + 1;
            if (level > depth) continue;
        } else {
            bool found = false;
            for (int i = 0; i < p.len() && !found; i++)
                if (p.text[i] == TOKEN) found = seq.match(instrOf(doc.formats[p.fmt[i]].raw)).hasMatch();
            if (!found) continue;
        }
        QString text;
        for (int i = 0; i < p.len(); i++)
            if (p.text[i] != TOKEN && Doc::noteId(doc.formats[p.fmt[i]].raw) < 0) text += p.text[i];
        text = text.replace(QChar::LineSeparator, ' ').replace(PARA_SEP, QChar(' ')).replace('\t', ' ').trimmed();
        if (text.isEmpty()) continue;
        if (p.pf.list > 1) text = labels.value(QString::number(b)) + " " + text;
        targets.append({b, level, text});
    }
    QVector<Block> out;
    QSet<QString> used;
    for (const Block &bl : doc.blocks) used << bl.para.pf.bookmark;
    int next = 100000001;
    for (int k = 0; k < targets.size(); k++) {
        const Target &t = targets[k];
        Para &head = doc.blocks[t.b].para;
        if (head.pf.bookmark.isEmpty()) {  // dấu trang để bấm vào mục lục thì nhảy tới
            while (used.contains("_Toc" + QString::number(next))) next++;
            head.pf.bookmark = "_Toc" + QString::number(next);
            used << head.pf.bookmark;
            head.touch();
        }
        CharFmt c = doc.formats[0];
        c.bold = caption.isEmpty() && t.level == 1;
        c.italic = false;
        c.color = 0;
        c.raw.clear();
        c.link.clear();
        const int plain = doc.intern(c);
        CharFmt linked = c;
        linked.link = "#" + head.pf.bookmark;
        Block nb;
        Para &p = nb.para;
        p.pf.toc = t.level;
        p.pf.pStyle = "TOC" + QString::number(t.level);
        p.pf.pStyleKind = Normal;
        p.pf.indent = (t.level - 1) * 11;
        p.pf.after = 3;
        p.endFmt = plain;
        if (k == 0) {
            appendMark(doc, p, c, fieldChar("begin"));
            appendMark(doc, p, c, instrRun(instr));
            appendMark(doc, p, c, fieldChar("separate"));
        }
        p.insert(p.len(), t.text, doc.intern(linked));
        p.insert(p.len(), "\t0", plain);
        if (k == targets.size() - 1) appendMark(doc, p, c, fieldChar("end"));
        out << nb;
    }
    return out;
}
// Ghi số trang vào các dòng mục lục [from, from + count)
void Editor::fillTocPages(int from, int count) {
    for (int pass = 0; pass < 3; pass++) {
        relayout();
        bool changed = false;
        for (int b = from; b < qMin(from + count, int(doc.blocks.size())); b++) {
            Para &p = doc.blocks[b].para;
            if (!p.pf.toc) continue;
            QString mark;
            for (int i = 0; i < p.len() && mark.isEmpty(); i++) {
                const QString &link = doc.formats[p.fmt[i]].link;
                if (link.startsWith('#')) mark = link.mid(1);
            }
            const int tab = p.text.lastIndexOf('\t');
            if (mark.isEmpty() || tab < 0) continue;
            int target = -1;
            for (int i = 0; i < doc.blocks.size() && target < 0; i++)
                if (doc.blocks[i].kind == Block::Text && doc.blocks[i].para.pf.bookmark == mark) target = i;
            if (target < 0) continue;
            const QString page = pageLabel(pageOfBlock(target));
            int end = tab + 1;
            while (end < p.len() && p.text[end] != TOKEN) end++;
            if (p.text.mid(tab + 1, end - tab - 1) == page) continue;
            const int f = p.fmt[tab];
            p.remove(tab + 1, end - tab - 1);
            p.insert(tab + 1, page, f);
            changed = true;
        }
        if (!changed) break;
    }
}
bool Editor::insertToc(const QString &label, const QString &name) {
    const QString caption = label.isEmpty() ? QString() : seqName(label);
    const QString instr = caption.isEmpty() ? " TOC \\o \"1-3\" \\h \\z \\u " : " TOC \\h \\z \\c \"" + caption + "\" ";
    bool any = false;
    const QRegularExpression seq("\\bSEQ\\s+" + QRegularExpression::escape(caption) + "(?=[\\s\\\\]|$)");
    for (const Block &b : doc.blocks) {
        if (b.kind != Block::Text || b.para.pf.toc || b.para.text.isEmpty()) continue;
        if (caption.isEmpty()) any |= b.para.pf.style >= H1 && b.para.pf.style <= H3;
        else for (int f : b.para.fmt) any |= seq.match(instrOf(doc.formats[f].raw)).hasMatch();
    }
    if (!any) {
        emit notice(caption.isEmpty() ? L("Chưa có đoạn nào dùng kiểu Tiêu đề 1, 2, 3") : L("Chưa có chú thích nào thuộc nhãn này"));
        return false;
    }
    change([&] {
        if (hasSel()) cur = anc = qMin(cur, anc);
        QVector<Block> entries = makeToc(instr, caption);
        CharFmt c = doc.formats[0];
        c.bold = true;
        c.italic = false;
        c.raw.clear();
        c.link.clear();
        Block title;
        title.para.pf.align = 1;
        title.para.pf.after = 12;
        title.para.endFmt = doc.intern(c);
        // tiêu đề theo ngôn ngữ của tài liệu (tiếng Việt), không theo ngôn ngữ giao diện
        const QString head = !name.isEmpty() ? name : caption.isEmpty() ? QString("MỤC LỤC") : "DANH MỤC " + label.toUpper();
        title.para.insert(0, head, title.para.endFmt);
        entries.prepend(title);
        int at = cur.b + 1;
        const Block &here = doc.blocks[cur.b];
        if (here.kind == Block::Text && here.para.text.isEmpty() && here.para.pf.sect.isEmpty()) at = cur.b;
        else if (here.kind == Block::Text && cur.o == 0) at = cur.b;
        placeBlocks(entries, at);
        doc.normalize();
        fillTocPages(at, entries.size());
        const int last = at + entries.size() - 1;
        cur = anc = {last, -1, doc.blocks[last].para.len()};
    });
    return true;
}

namespace {
struct TocRange { int from, to, end; QString instr; };  // khối đầu, khối cuối, vị trí dấu kết thúc
}
static QList<TocRange> tocRanges(const Doc &d) {
    struct Open { int block; QString instr; };
    QList<Open> open;
    QList<TocRange> out;
    static const QRegularExpression toc("^\\s*TOC\\b");
    for (int b = 0; b < d.blocks.size(); b++) {
        if (d.blocks[b].kind != Block::Text) continue;
        const Para &p = d.blocks[b].para;
        for (int i = 0; i < p.len(); i++) {
            if (p.text[i] != TOKEN) continue;
            const QString &raw = d.formats[p.fmt[i]].raw;
            if (raw.contains("fldCharType=\"begin\"")) open.append(Open{b, QString()});
            else if (!open.isEmpty() && raw.contains("instrText")) open.last().instr += instrOf(raw);
            else if (!open.isEmpty() && raw.contains("fldCharType=\"end\"")) {
                const Open o = open.takeLast();
                if (toc.match(o.instr).hasMatch()) out.append(TocRange{o.block, b, i, o.instr});
            }
        }
    }
    return out;
}
bool Editor::hasToc() const { return !tocRanges(doc).isEmpty(); }
int Editor::updateTocs() {
    const int count = tocRanges(doc).size();
    if (!count) { emit notice(L("Tài liệu chưa có mục lục")); return 0; }
    int done = 0;
    change([&] {
        for (int k = 0; k < count; k++) {
            relayout();
            const auto ranges = tocRanges(doc);
            if (k >= ranges.size()) break;
            const TocRange r = ranges[k];
            static const QRegularExpression cap("\\\\c\\s*\"?([^\"\\s\\\\]+)\"?");
            QVector<Block> entries = makeToc(r.instr, cap.match(r.instr).captured(1));
            if (entries.isEmpty()) continue;
            for (Block &b : entries) b.sdt = doc.blocks[r.from].sdt;
            // phần nằm ngoài trường ở đoạn đầu và đoạn cuối được giữ lại
            const Para first = doc.blocks[r.from].para, last = doc.blocks[r.to].para;
            int begin = 0;
            while (begin < first.len() && !(first.text[begin] == TOKEN && doc.formats[first.fmt[begin]].raw.contains("fldCharType=\"begin\""))) begin++;
            Para prefix = first.mid(0, begin), rest = last.mid(r.end + 1, last.len() - r.end - 1);
            prefix.pf.sect.clear();
            QVector<Block> other;
            for (int b = r.from + 1; b < r.to; b++) if (doc.blocks[b].kind != Block::Text) other << doc.blocks[b];
            doc.blocks.remove(r.from, r.to - r.from + 1);
            int at = r.from;
            if (!QString(prefix.text).remove(TOKEN).trimmed().isEmpty()) {
                Block b;
                b.para = prefix;
                doc.blocks.insert(at++, b);
            }
            const int entryAt = at, n = entries.size();
            const bool keepRest = !QString(rest.text).remove(TOKEN).trimmed().isEmpty();
            if (keepRest) rest.pf.toc = 0;
            else entries.last().para.pf.sect = last.pf.sect;
            placeBlocks(entries, at);
            at += n;
            placeBlocks(other, at);
            at += other.size();
            if (keepRest) {
                Block b;
                b.para = rest;
                doc.blocks.insert(at, b);
            }
            doc.normalize();
            fillTocPages(entryAt, n);
            done++;
        }
        cur = anc = first();
    });
    return done;
}

// ---------- phân đoạn ----------
int Editor::sectionEnd() const {
    for (int b = cur.b; b < doc.blocks.size(); b++)
        if (doc.blocks[b].kind == Block::Text && !doc.blocks[b].para.pf.sect.isEmpty()) return b;
    return -1;
}
// Thay (hoặc bỏ) một phần tử con trong w:sectPr
static QString setInSect(QString sect, const char *name, const QString &xml) {
    if (sect.endsWith("/>") && sect.indexOf('<', 1) < 0) sect = sect.left(sect.size() - 2) + "></w:sectPr>";
    sect.remove(QRegularExpression(QString("<w:%1\\b[^>]*/>").arg(name)));
    sect.insert(sect.lastIndexOf("</w:sectPr>"), xml);
    return sect;
}
static QString pgNum(const QString &fmt, int start) {
    return "<w:pgNumType" + (fmt.isEmpty() ? QString() : " w:fmt=\"" + fmt + "\"") +
           (start >= 0 ? " w:start=\"" + QString::number(start) + "\"" : QString()) + "/>";
}
bool Editor::insertSectionBreak(bool continuous) {
    if (doc.blocks[cur.b].kind != Block::Text) { emit notice(L("Đặt con trỏ vào đoạn văn, ngoài bảng và hình")); return false; }
    change([&] {
        if (hasSel()) delRange(qMin(cur, anc), qMax(cur, anc));
        const int e = sectionEnd();
        const QString type = QString("<w:type w:val=\"%1\"/>").arg(continuous ? "continuous" : "nextPage");
        QString mark;  // phân đoạn mới nhận thiết lập của phân đoạn đang đứng
        if (e >= 0) {
            QString &old = doc.blocks[e].para.pf.sect;
            mark = old;
            const SectInfo info = sectInfo(old);
            old = setInSect(old, "type", type);  // kiểu ngắt ghi ở phân đoạn đứng sau
            if (info.start >= 0) old = setInSect(old, "pgNumType", pgNum(info.fmt, -1));
            doc.blocks[e].para.touch();
        } else {
            SectInfo info = sectInfo(doc.sectRaw);
            if (!doc.finalType.isEmpty()) info.type = doc.finalType;
            if (!doc.finalPgNum.isNull()) { const SectInfo n = sectInfo(doc.finalPgNum); info.fmt = n.fmt; info.start = n.start; }
            mark = "<w:sectPr tv=\"1\">";
            if (!info.type.isEmpty()) mark += "<w:type w:val=\"" + info.type + "\"/>";
            if (!info.fmt.isEmpty() || info.start >= 0) mark += pgNum(info.fmt, info.start);
            mark += "</w:sectPr>";
            doc.finalType = continuous ? "continuous" : "nextPage";
            if (info.start >= 0) doc.finalPgNum = pgNum(info.fmt, -1);
        }
        Para &p = doc.blocks[cur.b].para;
        Block rest;
        rest.para = p.mid(cur.o, p.len() - cur.o);
        rest.para.pf.bookmark.clear();
        rest.para.pf.dropCap = 0;
        p.remove(cur.o, p.len() - cur.o);
        p.pf.sect = mark;
        doc.blocks.insert(cur.b + 1, rest);
        cur = anc = {cur.b + 1, -1, 0};
    });
    typingFmt = -1;
    return true;
}
void Editor::removeSectionBreak() {
    int b = cur.b;
    while (b >= 0 && !(doc.blocks[b].kind == Block::Text && !doc.blocks[b].para.pf.sect.isEmpty())) b--;
    if (b < 0) { emit notice(L("Không có ngắt phân đoạn ở đây")); return; }
    change([&] {
        doc.blocks[b].para.pf.sect.clear();
        doc.blocks[b].para.touch();
    });
}
void Editor::setPageNumbering(const QString &fmt, int start) {
    change([&] {
        const QString xml = pgNum(fmt, start < 1 ? -1 : start);
        const int e = sectionEnd();
        if (e >= 0) {
            doc.blocks[e].para.pf.sect = setInSect(doc.blocks[e].para.pf.sect, "pgNumType", xml);
            doc.blocks[e].para.touch();
        } else doc.finalPgNum = xml;
        if (!doc.pageNum) doc.pageNum = 2;
    });
}
