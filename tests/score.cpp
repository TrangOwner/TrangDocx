// Công cụ chấm điểm: nhận từng dòng "vào\tpdf\tlưu-thường\tlưu-viết-lại" trên stdin.
#include "mainwindow.h"
#include <cstdio>
#include <iostream>
#include <string>
void setupApp(QApplication &app);
int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    setupApp(app);
    std::string line;
    while (std::getline(std::cin, line)) {
        const QStringList a = QString::fromUtf8(line.c_str()).split('\t');
        Doc d; QStringList notes; bool ours; QString err;
        if (!loadDocx(d, a.value(0), &notes, &ours, &err)) { printf("RES\tLOADFAIL\t%s\n", qPrintable(err)); fflush(stdout); continue; }
        Editor ed;
        ed.resize(1000, 800);
        ed.reset(d);
        const int pages = ed.pageCount();
        if (!a.value(1).isEmpty()) ed.exportPdf(a.value(1));
        QString st = "OK";
        if (!a.value(2).isEmpty()) {  // sửa một chỗ rồi lưu như người dùng
            for (int i = 0; i < ed.doc.blocks.size(); i++)
                if (ed.doc.blocks[i].kind == Block::Text && ed.doc.blocks[i].para.len() > 0) {
                    ed.select({i, -1, 0}, {i, -1, 0});
                    ed.insertText("X");
                    ed.backspace(false);
                    break;
                }
            if (!saveDocx(ed.doc, a[2], &err)) st = "SAVEFAIL";
        }
        if (!a.value(3).isEmpty()) {  // trường hợp xấu nhất: viết lại mọi khối từ mô hình
            Doc e = ed.doc;
            for (Block &b : e.blocks) { b.raw.clear(); b.group = 0; }
            if (!saveDocx(e, a[3], &err)) st = "SAVEFAIL";
        }
        printf("RES\t%s\t%d\t%s\n", qPrintable(st), pages, qPrintable(notes.join(" | ")));
        fflush(stdout);
    }
    return 0;
}
