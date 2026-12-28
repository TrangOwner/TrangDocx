// Biểu tượng ribbon (Fluent System Icons, giấy phép MIT, xem icons/LICENSE.txt) và hình mẫu.
#include "i18n.h"
#include "ribbon.h"
#include "shapes.h"
#include <QIconEngine>
#include <QSvgRenderer>
#include <cmath>

// Vẽ icon Fluent (SVG, ưu tiên bản màu) đúng cỡ đang cần, có thêm vạch màu cho nút màu chữ / tô sáng / nền.
class Fluent : public QIconEngine {
public:
    Fluent(const QString &kind, const QColor &bar) : kind(kind), bar(bar) {}
    void paint(QPainter *p, const QRect &r, QIcon::Mode mode, QIcon::State) override {
        const QString name = kind + (r.width() > 24 ? "_l.svg" : "_s.svg");
        QFile f(":/i/c/" + name);  // bản màu (tự mang màu sẵn)
        const bool colored = kind != "share" && f.exists();
        if (!colored) f.setFileName(":/i/" + name);
        if (!f.open(QIODevice::ReadOnly)) return;
        QByteArray svg = f.readAll();
        if (!colored) svg.replace("<svg ", QByteArray("<svg fill=\"") + (kind == "share" ? "#ffffff" : "#242424") + "\" ");
        p->save();
        if (mode == QIcon::Disabled) p->setOpacity(0.35);
        p->setRenderHint(QPainter::Antialiasing);
        QRectF box(r);
        if (bar.isValid()) box.adjust(r.width() * 0.08, 0, -r.width() * 0.08, -r.height() * 0.16);
        QSvgRenderer(svg).render(p, box);
        if (bar.isValid()) p->fillRect(QRectF(r.x() + r.width() * 0.1, r.y() + r.height() * 0.82, r.width() * 0.8, r.height() * 0.18), bar);
        p->restore();
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override { return scaledPixmap(size, mode, state, 1); }
    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override {
        QPixmap pm(size * scale);
        pm.fill(Qt::transparent);
        QPainter g(&pm);
        paint(&g, QRect(QPoint(), pm.size()), mode, state);
        g.end();
        pm.setDevicePixelRatio(scale);
        return pm;
    }
    QIconEngine *clone() const override { return new Fluent(*this); }
private:
    QString kind;
    QColor bar;
};

QIcon icon(const QString &kind, QColor bar) { return QIcon(new Fluent(kind, bar)); }

Picture newShape(int kind) {
    Picture p;
    p.shape = kind;
    p.wrap = 4;
    p.w = 130;
    p.h = 80;
    p.fill = 0xff4472c4;
    p.line = 0xff2f528f;
    if (kind == ShLine || kind == ShArrow || kind == ShArrow2) p.h = 16, p.line = 0xff2f528f;
    if (kind == ShTextBox) p.w = 180, p.h = 70, p.fill = 0xffffffff, p.line = 0xff000000, p.text = L("Nhập chữ");
    if (kind == ShWordArt) p.w = 260, p.h = 50, p.fill = 0, p.line = 0, p.text = "WordArt";
    return p;
}
QIcon shapeIcon(int kind) {
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter g(&pm);
    g.scale(32.0 / (140 * K), 32.0 / (140 * K));
    const Picture p = newShape(kind);
    drawPicture(g, p, QRectF(5 * K, (140 - p.h) / 2 * K, p.w * K, p.h * K));
    return QIcon(pm);
}
