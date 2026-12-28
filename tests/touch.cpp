// Sửa mỗi đoạn một ký tự rồi lưu: mọi khối bị ghi lại từ đầu, để so xem việc ghi lại làm mất gì.
//   tv_touch vào.docx ra.docx
#include <QApplication>
#include <cstdio>
#include "doc.h"
#include "editor.h"

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    const QStringList a = app.arguments();
    if (a.size() < 3) return 2;
    Doc d;
    QStringList notes;
    bool ours = false;
    QString err;
    if (!loadDocx(d, a[1], &notes, &ours, &err)) { printf("LOADFAIL\n"); return 0; }
    Editor ed;
    ed.reset(d);
    const int most = qEnvironmentVariableIsSet("TVMAX") ? qEnvironmentVariableIntValue("TVMAX") : 1 << 30;  // chỉ sửa chừng này khối
    for (int b = 0; b < ed.doc.blocks.size() && b < most; b++) {
        const Block &x = ed.doc.blocks[b];
        if (x.kind == Block::Text && x.join != Block::AUTO_TAIL) {
            const Pos p{b, -1, x.para.len()};
            ed.select(p, p);
            ed.insertText("§", 99);
        } else if (x.kind == Block::Table) {
            for (int c = 0; c < ed.doc.blocks[b].cells.size(); c++) {
                if (ed.doc.blocks[b].cells[c].len() == 0) continue;
                const Pos p{b, c, ed.doc.blocks[b].cells[c].len()};
                ed.select(p, p);
                ed.insertText("§", 99);
            }
        }
    }
    ed.relayout();
    if (!saveDocx(ed.doc, a[2], &err)) { printf("SAVEFAIL %s\n", qPrintable(err)); return 0; }
    printf("OK\n");
    return 0;
}
