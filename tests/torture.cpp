// Công cụ kiểm thử: mở một .docx bất kỳ, sửa đủ kiểu như người dùng thật, lưu rồi mở lại.
// tv_torture <vào.docx> <ra.docx> [hạt giống]
#include "mainwindow.h"
#include <random>
void setupApp(QApplication &app);
int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    setupApp(app);
    const QStringList a = app.arguments();
    Doc d; QStringList notes; bool ours; QString err;
    if (!loadDocx(d, a.value(1), &notes, &ours, &err)) { printf("LOADFAIL %s\n", qPrintable(err)); return 0; }
    Editor ed;
    ed.resize(1000, 800);
    ed.reset(d);
    ed.author = "Tester";
    std::mt19937 rnd(a.value(3, "1").toUInt() * 7919u + uint(a.value(1).size()));
    auto blocks = [&] { return int(ed.doc.blocks.size()); };
    // vị trí ngẫu nhiên trong khối chữ hoặc ô bảng
    auto at = [&]() -> Pos {
        for (int k = 0; k < 40; k++) {
            const int b = int(rnd() % uint(blocks()));
            const Block &x = ed.doc.blocks[b];
            if (x.kind == Block::Text) return {b, -1, int(rnd() % uint(x.para.len() + 1))};
            if (x.kind == Block::Table && !x.cells.isEmpty()) {
                const int c = int(rnd() % uint(x.cells.size()));
                return {b, c, int(rnd() % uint(x.cells[c].len() + 1))};
            }
        }
        return {0, ed.doc.blocks[0].kind == Block::Table ? 0 : -1, 0};
    };
    auto go = [&] { const Pos p = at(); ed.select(p, p); };
    auto range = [&](int span) {
        Pos p = at(), q = p;
        if (rnd() % 3 == 0) q = at();
        else {
            const Para *para = ed.paraAt(p);
            q.o = para ? qMin(para->len(), p.o + span) : p.o;
        }
        ed.select(p, q);
    };
    QImage img(40, 30, QImage::Format_RGB32);
    img.fill(Qt::red);
    const int ops = 26;
    const int steps = qEnvironmentVariableIsSet("TVSTEPS") ? qEnvironmentVariableIntValue("TVSTEPS") : 60;
    for (int step = 0; step < steps; step++) {
        const int op = step < ops ? step : int(rnd() % ops);
        if (qEnvironmentVariableIsSet("TVOPS")) fprintf(stderr, "step %d op %d\n", step, op);
        switch (op) {
        case 0: go(); ed.insertText("Chữ mới <&\"> "); break;
        case 1: go(); ed.newParagraph(); ed.setStyle(int(rnd() % StyleCount)); ed.insertText("Tiêu đề thử"); break;
        case 2: range(6); ed.formatChars([&](CharFmt &c) { c.bold = !c.bold; c.italic = rnd() % 2; c.size = 15; c.color = 0xff2060c0; }); break;
        case 3: range(8); if (ed.hasSel()) ed.addComment("Tester", "Bình luận <thử> & \"nháy\""); break;
        case 4: go(); ed.insertFootnote("Cước chú & thử"); break;
        case 5: go(); ed.insertFootnote("Chú thích cuối", true); break;
        case 6: range(5); ed.formatChars([](CharFmt &c) { c.link = "https://example.org/a?b=1&c=<2>"; }); break;
        case 7: go(); ed.insertImage(img); break;
        case 8: go(); ed.insertTable(2 + int(rnd() % 3), 1 + int(rnd() % 4)); ed.insertText("ô"); break;
        case 9: go(); if (ed.inTable()) { ed.tableOp(int(rnd() % 4)); } break;
        case 10: go(); if (ed.inTable()) { Pos p = ed.cur, q = p; q.c = qMin(int(ed.doc.blocks[p.b].cells.size()) - 1, p.c + 1); ed.select(p, q); ed.mergeCells(); if (rnd() % 2) ed.splitCell(); } break;
        case 11: range(30); ed.formatParas([&](ParaFmt &p) { p.list = 1 + int(rnd() % 3); p.level = int(rnd() % 3); }); break;
        case 12: go(); ed.insertPageBreak(); break;
        case 13: go(); ed.insertSectionBreak(rnd() % 2); break;
        case 14: go(); ed.insertCaption(rnd() % 2 ? "Hình" : "Bảng", "chú thích <thử>"); break;
        case 15: go(); ed.insertToc(); break;
        case 16: ed.doc.tracking = true; range(12); ed.insertText("thay thế"); ed.doc.tracking = false; break;
        case 17: ed.doc.tracking = true; range(40); ed.backspace(false); ed.doc.tracking = false; break;
        case 18: range(60); ed.deleteSelection(); break;
        case 19: go(); ed.newParagraph(); break;
        case 20: go(); ed.backspace(rnd() % 2); break;
        case 21: range(20); ed.copy(); go(); ed.paste(); break;
        case 22: ed.undo(); if (rnd() % 2) ed.redo(); break;
        case 23: ed.insertCover("Luận văn", "Phụ đề & <x>", "Tester", int(rnd() % 4)); break;
        case 24: ed.doc.tracking = true; range(9); ed.formatChars([](CharFmt &c) { c.underline = !c.underline; }); ed.formatParas([](ParaFmt &p) { p.align = 1; }); ed.newParagraph(); ed.doc.tracking = false; break;
        case 25: ed.updateTocs(); range(15); ed.changeCase(int(rnd() % 3)); if (rnd() % 3 == 0) ed.resolveAll(rnd() % 2); break;
        }
        if (qEnvironmentVariableIsSet("TVCHECK")) {
            for (int bi = 0; bi < ed.doc.blocks.size(); bi++) {
                const Block &b = ed.doc.blocks[bi];
                if (b.kind != Block::Table) continue;
                for (int r = 0; r < b.rows; r++) {
                    int w = 0;
                    for (int c = 0; c < b.cols; c++) {
                        const int i = r * b.cols + c;
                        w += b.hspan(i);
                        if (b.vmerge(i) == 2 && (r == 0 || b.vmerge(i - b.cols) == 0 || b.hspan(i - b.cols) != b.hspan(i))) fprintf(stderr, "step %d op %d: block %d vmerge orphan r%d c%d\n", step, op, bi, r, c);
                    }
                    if (w != b.cols) fprintf(stderr, "step %d op %d: block %d row %d width %d/%d\n", step, op, bi, r, w, b.cols);
                }
            }
        }
    }
    ed.relayout();
    if (!saveDocx(ed.doc, a.value(2), &err)) { printf("SAVEFAIL %s\n", qPrintable(err)); return 0; }
    Doc f;
    if (!loadDocx(f, a.value(2), &notes, &ours, &err)) { printf("RELOADFAIL %s\n", qPrintable(err)); return 0; }
    // lưu lần hai từ bản vừa mở lại: phải vẫn hợp lệ
    Editor again;
    again.reset(f);
    if (qEnvironmentVariableIsSet("TVTWICE")) saveDocx(again.doc, a.value(2), &err);
    printf("OK pages=%d blocks=%d\n", ed.pageCount(), int(f.blocks.size()));
    return 0;
}
