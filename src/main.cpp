#include "mainwindow.h"

void setupApp(QApplication &app) {
    app.setApplicationName("trangdocx");
    app.setOrganizationName("trangdocx");
    app.setDesktopFileName("trangdocx");
    // đổi tên từ Trang Văn: mang cài đặt, tệp gần đây, từ đã thêm... của bản cũ sang
    QSettings now;
    if (now.allKeys().isEmpty()) {
        const QSettings before("trangvan", "trangvan");
        for (const QString &k : before.allKeys()) now.setValue(k, before.value(k));
    }
    app.setStyle("Fusion");
#ifdef Q_OS_WIN
    // Windows có phông Microsoft thật: chỉ thay theo chiều ngược lại cho các tên phông Linux dùng trong chương trình
    const QPair<const char *, const char *> own[] = {{"Liberation Serif", "Times New Roman"}, {"Liberation Sans", "Arial"},
        {"Liberation Mono", "Courier New"}, {"Carlito", "Calibri"}, {"Caladea", "Cambria"}, {"DejaVu Sans", "Segoe UI Symbol"},
        {"DejaVu Serif", "Cambria"}, {"DejaVu Sans Mono", "Consolas"}};
    for (const auto &m : own) QFont::insertSubstitution(m.first, m.second);
#else
    // Phông Microsoft không có sẵn trên Linux: dùng phông cùng số đo
    QFont::insertSubstitution("Times New Roman", "Liberation Serif");
    QFont::insertSubstitution("Arial", "Liberation Sans");
    QFont::insertSubstitution("Courier New", "Liberation Mono");
    QFont::insertSubstitution("Calibri", "Carlito");
    // Aptos (phông mặc định mới của Word) rộng gần bằng Arial chứ không hẹp như Calibri
    for (const char *aptos : {"Aptos", "Aptos Display"}) QFont::insertSubstitution(aptos, "Liberation Sans");
    QFont::insertSubstitution("Cambria", "Caladea");
    QFont::insertSubstitution("Consolas", "DejaVu Sans Mono");
    QFont::insertSubstitution("Cambria Math", "DejaVu Serif");
    // Phông của Windows chưa cài: chọn phông tĩnh gần bề rộng (phông biến thiên bị Qt tô đậm giả, nhoè chữ)
    const QStringList families = QFontDatabase::families();
    const QPair<const char *, const char *> more[] = {{"Georgia", "DejaVu Serif"}, {"Verdana", "DejaVu Sans"}, {"Tahoma", "DejaVu Sans"},
        {"Segoe UI", "Liberation Sans"}, {"Trebuchet MS", "DejaVu Sans"}, {"Courier", "Liberation Mono"}};
    for (const auto &m : more)
        if (!families.contains(m.first)) QFont::insertSubstitution(m.first, m.second);
#endif
    MainWindow::applySavedLanguage();
}

#ifndef TRANGDOCX_TEST
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    setupApp(app);
    MainWindow w;
    w.showMaximized();
    const QStringList args = app.arguments();
    if (args.size() > 1) w.openFile(args[1]);
    else w.showHome();
    return app.exec();
}
#endif
