#include "mainwindow.h"
void setupApp(QApplication &app);
int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    setupApp(app);
    MainWindow w; w.resize(1280, 800); w.show();
    const QStringList a = app.arguments();
    for (int i = 2; i < a.size(); i++) w.openFile(a[i], true);
    auto shot = [&](const QString &n) { app.processEvents(); w.grab().save(a.value(1) + n + ".png"); };
    shot("main");
    for (int i = 1; i < 10; i++) { w.tabs()->setCurrentIndex(i); app.processEvents(); w.grab(QRect(0, 0, 1280, 190)).save(a.value(1) + "tab" + QString::number(i) + ".png"); }
    w.tabs()->setCurrentIndex(1);
    if (auto *r = w.findChild<QToolButton *>("ruler")) r->setChecked(true);
    shot("ruler");
    w.showHome(); shot("home");
    w.showHome(1); shot("new");
}
