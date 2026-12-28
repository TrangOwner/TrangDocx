// Theo dõi thay đổi: đánh dấu, chấp nhận, từ chối, so sánh hai bản.
#include "editor.h"
#include "i18n.h"

QString Editor::authorName() const {
    QString a = author.isEmpty() ? QSettings().value("author").toString() : author;
    if (a.isEmpty()) a = qEnvironmentVariable("USER", "TrangDocx");
    return a;
}
QString Editor::revNow(bool del) const {
    return QString(del ? "d" : "i") + QChar(1) + authorName() + QChar(1) + QDateTime::currentDateTimeUtc().toString("yyyy-MM-ddTHH:mm:00'Z'");
}
static bool mine(const QString &rev, const QString &author) { return rev.startsWith('i') && rev.section(QChar(1), 1, 1) == author; }

// Đánh dấu xoá các ký tự [from, to); chữ do chính mình chèn thì xoá hẳn. Trả về vị trí cuối mới.
int Editor::markDeleted(Para &p, int from, int to) {
    const QString me = authorName(), del = revNow(true);
    for (int i = qMin(to, p.len()) - 1; i >= from; i--) {
        CharFmt f = doc.formats[p.fmt[i]];
        if (mine(f.rev, me)) { p.remove(i, 1); to--; continue; }
        if (f.rev.startsWith('d')) continue;
        f.rev = f.rev.startsWith('i') ? del + QChar(2) + f.rev : del;
        p.fmt[i] = doc.intern(f);
    }
    p.touch();
    return to;
}
static void joinNext(Doc &d, int b) {  // bỏ dấu đoạn của khối b: nhập với đoạn kế
    if (b + 1 >= d.blocks.size() || d.blocks[b].kind != Block::Text || d.blocks[b + 1].kind != Block::Text) return;
    Para &a = d.blocks[b].para;
    const Para next = d.blocks[b + 1].para;
    a.append(next);
    a.endFmt = next.endFmt;
    a.pf = next.pf;
    d.blocks.remove(b + 1);
}
void Editor::trackDelete(Pos a, Pos z) {
    for (int b = z.b; b >= a.b; b--) {
        Block &bl = doc.blocks[b];
        if (bl.kind == Block::Text) {
            const int from = b == a.b ? a.o : 0, to = b == z.b ? z.o : bl.para.len();
            markDeleted(bl.para, from, to);
            if (b < z.b) {
                if (mine(bl.para.pf.markRev, authorName())) joinNext(doc, b);
                else bl.para.pf.markRev = revNow(true);
            }
        } else if (bl.kind == Block::Table) {
            const int first = b == a.b ? a.c : 0, last = b == z.b ? z.c : bl.cells.size() - 1;
            for (int c = first; c <= last && c < bl.cells.size(); c++)
                markDeleted(bl.cells[c], b == a.b && c == a.c ? a.o : 0, b == z.b && c == z.c ? z.o : bl.cells[c].len());
        } else if (b > a.b && b < z.b) doc.blocks.remove(b);  // ảnh, ngắt trang: xoá hẳn
    }
    doc.normalize();
    cur = anc = a;
}
bool Editor::deletedAt(const Para &p, int i) const { return i >= 0 && i < p.len() && doc.formats[p.fmt[i]].rev.startsWith('d'); }

bool Editor::hasChanges() const {
    auto in = [&](const Para &p) {
        if (!p.pf.markRev.isEmpty()) return true;
        for (int f : p.fmt) if (!doc.formats[f].rev.isEmpty()) return true;
        return false;
    };
    for (const Block &b : doc.blocks) {
        if (b.kind == Block::Text && in(b.para)) return true;
        for (const Para &p : b.cells) if (in(p)) return true;
    }
    return false;
}
// Thay đổi định dạng đang theo dõi: chấp nhận thì bỏ ghi chú, từ chối thì trả lại định dạng cũ ghi trong đó.
static bool settleFormat(CharFmt &f, bool accept) {
    static const QRegularExpression change("<w:rPrChange\\b[^>]*/>|<w:rPrChange\\b[^>]*>.*?</w:rPrChange>",
                                           QRegularExpression::DotMatchesEverythingOption);
    const auto m = change.match(f.rExtra);
    if (!m.hasMatch()) return false;
    if (!accept) {
        const QString old = m.captured(0);
        auto value = [&](const char *tag, const char *attr = "w:val") {
            const auto t = QRegularExpression(QString("<w:%1(?=[\\s/>])[^>]*>").arg(tag)).match(old);
            if (!t.hasMatch()) return QString();
            const auto v = QRegularExpression(QString("\\b%1=\"([^\"]*)\"").arg(attr)).match(t.captured(0));
            return v.hasMatch() ? v.captured(1) : QString("true");
        };
        auto on = [&](const char *tag) {
            const QString v = value(tag);
            return !v.isEmpty() && v != "0" && v != "false" && v != "none" && v != "off";
        };
        f.bold = on("b");
        f.italic = on("i");
        f.underline = on("u");
        f.strike = on("strike") || on("dstrike");
        f.outline = on("outline");
        f.shadow = on("shadow");
        const QString vert = value("vertAlign");
        f.vert = vert == "superscript" ? 1 : vert == "subscript" ? -1 : 0;
        bool ok = false;
        const uint rgb = value("color").toUInt(&ok, 16);
        f.color = ok ? (0xff000000u | rgb) : 0;
        if (const double half = value("sz").toDouble(); half > 0) f.size = half / 2;
        if (const QString font = value("rFonts", "w:ascii"); !font.isEmpty() && font != "true") f.font = font;
        if (value("highlight").isEmpty()) f.highlight = 0;
    }
    f.rExtra.remove(change);
    return true;
}
// Thay đổi định dạng đoạn: từ chối thì trả lại căn lề cũ; phần còn lại theo ghi chú được bỏ đi.
static void settleParagraph(ParaFmt &f, bool accept) {
    static const QRegularExpression change("<w:pPrChange\\b[^>]*/>|<w:pPrChange\\b[^>]*>.*?</w:pPrChange>",
                                           QRegularExpression::DotMatchesEverythingOption);
    const auto m = change.match(f.pExtra);
    if (!m.hasMatch()) return;
    if (!accept) {
        static const QRegularExpression jc("<w:jc\\b[^>]*w:val=\"(\\w+)\"");
        const QString v = jc.match(m.captured(0)).captured(1);
        f.align = v == "center" ? 1 : v == "right" || v == "end" ? 2 : v == "both" || v == "distribute" ? 3 : 0;
    }
    f.pExtra.remove(change);
}
// Áp dụng cho các ký tự [from, to) của một đoạn; trả về số ký tự đã xoá.
int Editor::resolveRange(Para &p, int from, int to, bool accept) {
    int removed = 0;
    for (int i = qMin(to, p.len()) - 1; i >= from; i--) {
        CharFmt f = doc.formats[p.fmt[i]];
        const bool formatting = f.rExtra.contains("w:rPrChange");
        if (f.rev.isEmpty() && !formatting) continue;
        const bool del = f.rev.startsWith('d'), nested = f.rev.contains(QChar(2));
        if ((accept && del) || (!accept && (f.rev.startsWith('i') || (del && nested)))) { p.remove(i, 1); removed++; continue; }
        f.rev.clear();
        if (formatting) settleFormat(f, accept);
        p.fmt[i] = doc.intern(f);
    }
    if (from <= 0 && to >= p.len() + removed) {  // cả đoạn: xử lý luôn dấu đoạn và thuộc tính đoạn
        CharFmt mark = doc.formats[p.endFmt];
        if (settleFormat(mark, accept)) p.endFmt = doc.intern(mark);
        settleParagraph(p.pf, accept);
    }
    p.touch();
    return removed;
}
void Editor::resolveAll(bool accept) {
    change([&] {
        for (int b = doc.blocks.size() - 1; b >= 0; b--) {
            Block &bl = doc.blocks[b];
            for (Para &p : bl.cells) { resolveRange(p, 0, p.len(), accept); p.pf.markRev.clear(); }
            if (bl.kind != Block::Text) continue;
            resolveRange(bl.para, 0, bl.para.len(), accept);
            const QString mark = bl.para.pf.markRev;
            if (mark.isEmpty()) continue;
            bl.para.pf.markRev.clear();
            const bool drop = accept ? mark.startsWith('d') : mark.startsWith('i');
            if (drop) joinNext(doc, b);
        }
        doc.normalize();
        cur = anc = first();
    });
}
// Chấp nhận / từ chối thay đổi ngay tại con trỏ (hoặc trong vùng chọn).
bool Editor::resolveHere(bool accept) {
    if (!hasSel() && !nextChange(1, true)) return false;
    const Pos a = qMin(cur, anc), z = qMax(cur, anc);
    change([&] {
        for (int b = z.b; b >= a.b; b--) {
            Block &bl = doc.blocks[b];
            if (bl.kind == Block::Table) {
                for (int c = (b == z.b ? z.c : bl.cells.size() - 1); c >= (b == a.b ? a.c : 0); c--) {
                    if (c < 0 || c >= bl.cells.size()) continue;
                    resolveRange(bl.cells[c], b == a.b && c == a.c ? a.o : 0, b == z.b && c == z.c ? z.o : bl.cells[c].len(), accept);
                }
                continue;
            }
            if (bl.kind != Block::Text) continue;
            const QString mark = bl.para.pf.markRev;
            const int from = b == a.b ? a.o : 0, to = b == z.b ? z.o : bl.para.len();
            const bool markInside = b < z.b || (to >= bl.para.len() && !mark.isEmpty());
            resolveRange(bl.para, from, to, accept);
            if (markInside && !mark.isEmpty()) {
                bl.para.pf.markRev.clear();
                if (accept ? mark.startsWith('d') : mark.startsWith('i')) joinNext(doc, b);
            }
        }
        doc.normalize();
        cur = anc = a;
        if (const Para *p = paraAt(cur)) cur.o = anc.o = qMin(cur.o, p->len());
    });
    return true;
}
// Chọn thay đổi kế tiếp; here: tính cả thay đổi đang chứa con trỏ.
bool Editor::nextChange(int dir, bool here) {
    struct Run { Pos a, z; };
    QVector<Run> runs;
    for (int b = 0; b < doc.blocks.size(); b++) {
        const Block &bl = doc.blocks[b];
        const int n = bl.kind == Block::Table ? bl.cells.size() : bl.kind == Block::Text ? 1 : 0;
        for (int c = 0; c < n; c++) {
            const Para &p = bl.kind == Block::Table ? bl.cells[c] : bl.para;
            const int cell = bl.kind == Block::Table ? c : -1;
            for (int i = 0, j; i < p.len(); i = j) {
                const QString r = doc.formats[p.fmt[i]].rev;
                for (j = i + 1; j < p.len() && doc.formats[p.fmt[j]].rev == r; j++) {}
                if (!r.isEmpty()) runs.append(Run{{b, cell, i}, {b, cell, j}});
            }
            if (!p.pf.markRev.isEmpty() && bl.kind == Block::Text) {
                if (!runs.isEmpty() && runs.last().z.b == b && runs.last().z.o == p.len()) runs.last().z = {b + 1 < doc.blocks.size() ? b + 1 : b, -1, b + 1 < doc.blocks.size() ? 0 : p.len()};
                else runs.append(Run{{b, cell, p.len()}, {b + 1 < doc.blocks.size() ? b + 1 : b, -1, b + 1 < doc.blocks.size() ? 0 : p.len()}});
            }
        }
    }
    if (runs.isEmpty()) return false;
    const Pos at = here ? qMin(cur, anc) : (dir > 0 ? qMax(cur, anc) : qMin(cur, anc));
    int pick = -1;
    if (dir > 0) {
        for (int i = 0; i < runs.size() && pick < 0; i++)
            if (here ? !(runs[i].z < at) : !(runs[i].a < at)) pick = i;
        if (pick < 0) pick = 0;
    } else {
        for (int i = runs.size() - 1; i >= 0 && pick < 0; i--) if (runs[i].a < at) pick = i;
        if (pick < 0) pick = runs.size() - 1;
    }
    select(runs[pick].a, runs[pick].z);
    return true;
}
void Editor::setMarkup(int mode) {
    markup = mode;
    for (Block &b : doc.blocks) {
        b.para.touch();
        for (Para &p : b.cells) p.touch();
    }
    relayout();
    viewport()->update();
}

// ---------- so sánh ----------
// Tách đoạn thành các "từ" (cả khoảng trắng) để so.
static QVector<QPair<int, int>> words(const Para &p) {
    QVector<QPair<int, int>> out;
    for (int i = 0, j; i < p.len(); i = j) {
        const bool space = p.text[i].isSpace();
        for (j = i + 1; j < p.len() && p.text[j].isSpace() == space && !space; j++) {}
        out.append({i, j - i});
    }
    return out;
}
// Dãy con chung dài nhất: trả về các cặp chỉ số khớp nhau.
static QVector<QPair<int, int>> lcs(const QStringList &a, const QStringList &b) {
    QVector<QPair<int, int>> out;
    const int n = a.size(), m = b.size();
    if (!n || !m || qint64(n) * m > 16000000) return out;
    std::vector<int> t(size_t(n + 1) * (m + 1), 0);
    auto at = [&](int i, int j) -> int & { return t[size_t(i) * (m + 1) + j]; };
    for (int i = n - 1; i >= 0; i--)
        for (int j = m - 1; j >= 0; j--) at(i, j) = a[i] == b[j] ? at(i + 1, j + 1) + 1 : qMax(at(i + 1, j), at(i, j + 1));
    for (int i = 0, j = 0; i < n && j < m;) {
        if (a[i] == b[j]) out.append({i++, j++});
        else if (at(i + 1, j) >= at(i, j + 1)) i++;
        else j++;
    }
    return out;
}
// Biến tài liệu đang mở (bản cũ) thành bản so sánh với bản mới: khác biệt hiện như thay đổi được theo dõi.
int Editor::compareWith(const Doc &other) {
    int changes = 0;
    change([&] {
        const QString del = revNow(true), ins = revNow(false);
        auto stamp = [&](Para &p, int from, int to, const QString &rev) {
            for (int i = from; i < to && i < p.len(); i++) { CharFmt f = doc.formats[p.fmt[i]]; f.rev = rev; p.fmt[i] = doc.intern(f); }
            p.touch();
        };
        auto adopt = [&](const Para &src) {  // đoạn lấy từ bản mới: định dạng cơ bản, bỏ phần gắn với gói cũ
            Para p = src;
            for (int i = p.len() - 1; i >= 0; i--) {
                CharFmt f = other.formats[p.fmt[i]];
                if (p.text[i] == TOKEN || f.rev.startsWith('d')) { p.remove(i, 1); continue; }
                f.raw.clear(); f.sdt.clear(); f.rAttrs.clear(); f.comment = 0; f.rev.clear(); f.link.clear();
                p.fmt[i] = doc.intern(f);
            }
            CharFmt e = other.formats[src.endFmt];
            e.raw.clear(); e.sdt.clear(); e.comment = 0; e.rev.clear();
            p.endFmt = doc.intern(e);
            p.pf.numId.clear(); p.pf.pStyle.clear(); p.pf.pExtra.clear(); p.pf.pAttrs.clear(); p.pf.sect.clear(); p.pf.markRev.clear(); p.pf.bookmark.clear();
            p.cache.reset();
            return p;
        };
        auto key = [](const Block &b) {
            if (b.kind == Block::Text) return "T" + QString(b.para.text).remove(TOKEN);
            QString s = "K" + QString::number(int(b.kind));
            for (const Para &p : b.cells) s += '\x1f' + QString(p.text).remove(TOKEN);
            if (b.kind == Block::Image) s += QString::number(qHash(b.pic.bytes)) + b.pic.text;
            return s;
        };
        QStringList ka, kb;
        for (const Block &b : doc.blocks) ka << key(b);
        for (const Block &b : other.blocks) kb << key(b);
        QVector<QPair<int, int>> same = lcs(ka, kb);
        same.append({ka.size(), kb.size()});
        QVector<Block> out;
        int i = 0, j = 0;
        // so từng từ trong hai đoạn đã ghép cặp
        auto merge = [&](Block a, const Block &b) {
            const Para nb = adopt(b.para);
            const auto wa = words(a.para), wb = words(nb);
            QStringList sa, sb;
            for (const auto &w : wa) sa << a.para.text.mid(w.first, w.second);
            for (const auto &w : wb) sb << nb.text.mid(w.first, w.second);
            auto m = lcs(sa, sb);
            m.append({sa.size(), sb.size()});
            Para r;
            r.pf = a.para.pf;
            r.endFmt = a.para.endFmt;
            int x = 0, y = 0;
            for (const auto &pair : m) {
                if (x < pair.first) {
                    Para part = a.para.mid(wa[x].first, wa[pair.first - 1].first + wa[pair.first - 1].second - wa[x].first);
                    stamp(part, 0, part.len(), del);
                    r.append(part);
                    changes++;
                }
                if (y < pair.second) {
                    Para part = nb.mid(wb[y].first, wb[pair.second - 1].first + wb[pair.second - 1].second - wb[y].first);
                    stamp(part, 0, part.len(), ins);
                    r.append(part);
                    changes++;
                }
                if (pair.first < wa.size()) r.append(a.para.mid(wa[pair.first].first, wa[pair.first].second));
                x = pair.first + 1;
                y = pair.second + 1;
            }
            a.para = r;
            out << a;
        };
        for (const auto &pair : std::as_const(same)) {
            while (i < pair.first && j < pair.second && doc.blocks[i].kind == Block::Text && other.blocks[j].kind == Block::Text)
                merge(doc.blocks[i++], other.blocks[j++]);
            while (i < pair.first) {  // chỉ có ở bản cũ
                Block b = doc.blocks[i++];
                if (b.kind == Block::Text) { stamp(b.para, 0, b.para.len(), del); b.para.pf.markRev = del; }
                for (Para &p : b.cells) stamp(p, 0, p.len(), del);
                out << b;
                changes++;
            }
            while (j < pair.second) {  // chỉ có ở bản mới
                Block b = other.blocks[j++];
                b.raw.clear(); b.group = 0; b.sig.clear(); b.tblPr.clear(); b.tcExtra.clear(); b.trPr.clear(); b.sdt.clear(); b.before.clear(); b.after.clear();
                if (b.kind == Block::Text) { b.para = adopt(b.para); stamp(b.para, 0, b.para.len(), ins); b.para.pf.markRev = ins; }
                for (Para &p : b.cells) { p = adopt(p); stamp(p, 0, p.len(), ins); }
                out << b;
                changes++;
            }
            if (pair.first < ka.size()) { out << doc.blocks[i++]; j++; }
        }
        doc.blocks = out;
        doc.normalize();
        cur = anc = first();
    });
    return changes;
}
