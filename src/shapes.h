// Hình khối, hộp chữ, WordArt: vẽ bằng vector (đơn vị K mỗi point)
#pragma once
#include "doc.h"
#include "geom.h"
#include <cmath>

enum ShapeKind { ShRect, ShEllipse, ShLine, ShArrow, ShRound, ShTriangle, ShDiamond, ShStar, ShArrow2, ShTextBox, ShWordArt, ShPreset, ShCount };

inline const char *shapePreset(int k) {
    static const char *n[] = {"rect", "ellipse", "line", "line", "roundRect", "triangle", "diamond", "star5", "line", "rect", "rect", "rect"};
    return n[k];
}
inline void drawPicture(QPainter &g, const Picture &p, const QRectF &r) {
    g.save();
    if (p.rot) {
        g.translate(r.center());
        g.rotate(p.rot);
        g.translate(-r.center());
    }
    g.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    if (p.gfx && p.fill == p.gfx->fill && p.line == p.gfx->line && p.text == p.gfx->text) { p.gfx->draw(g, r); g.restore(); return; }
    if (p.shape < 0) { g.drawImage(r, p.image); g.restore(); return; }
    QPen pen = p.line ? QPen(QColor(p.line), 1.0 * K) : QPen(Qt::NoPen);
    g.setPen(pen);
    g.setBrush(p.fill ? QBrush(QColor(p.fill)) : QBrush(Qt::NoBrush));
    const QPointF c = r.center();
    switch (p.shape) {
    case ShEllipse: g.drawEllipse(r); break;
    case ShRound: g.drawRoundedRect(r, qMin(r.width(), r.height()) / 6, qMin(r.width(), r.height()) / 6); break;
    case ShTriangle: g.drawPolygon(QPolygonF({{c.x(), r.top()}, r.bottomRight(), r.bottomLeft()})); break;
    case ShDiamond: g.drawPolygon(QPolygonF({{c.x(), r.top()}, {r.right(), c.y()}, {c.x(), r.bottom()}, {r.left(), c.y()}})); break;
    case ShStar: {
        QPolygonF s;
        for (int i = 0; i < 10; i++) {
            double a = -M_PI / 2 + i * M_PI / 5, k = i % 2 ? 0.2 : 0.5;
            s << QPointF(c.x() + r.width() * k * std::cos(a), c.y() + r.height() * k * std::sin(a));
        }
        g.drawPolygon(s);
        break;
    }
    case ShLine: case ShArrow: case ShArrow2: {
        const QColor col(p.line ? p.line : 0xff000000);
        g.setPen(QPen(col, 1.5 * K));
        const double h = qMin(5.0 * K, r.width() / 3);
        g.drawLine(QPointF(r.left() + (p.shape == ShArrow2 ? h : 0), c.y()), QPointF(r.right() - (p.shape == ShLine ? 0 : h), c.y()));
        g.setPen(Qt::NoPen);
        g.setBrush(col);
        if (p.shape != ShLine) g.drawPolygon(QPolygonF({{r.right(), c.y()}, {r.right() - 2 * h, c.y() - h}, {r.right() - 2 * h, c.y() + h}}));
        if (p.shape == ShArrow2) g.drawPolygon(QPolygonF({{r.left(), c.y()}, {r.left() + 2 * h, c.y() - h}, {r.left() + 2 * h, c.y() + h}}));
        break;
    }
    case ShPreset:
        for (const GeomPath &gp : presetGeometry(p.prst, r)) {
            g.setPen(gp.stroke ? pen : QPen(Qt::NoPen));
            g.setBrush(gp.fill && p.fill ? QBrush(QColor(p.fill)) : QBrush(Qt::NoBrush));
            g.drawPath(gp.path);
        }
        break;
    default: g.drawRect(r); break;
    }
    if (!p.text.isEmpty()) {
        QFont f("Times New Roman");
        if (p.shape == ShWordArt) {  // chữ co giãn theo khung
            f.setBold(true);
            f.setPixelSize(100);
            QPainterPath path;
            path.addText(0, 0, f, p.text);
            const QRectF b = path.boundingRect();
            if (b.width() > 0 && b.height() > 0) {
                g.translate(r.topLeft());
                g.scale(r.width() / b.width(), r.height() / b.height());
                g.translate(-b.topLeft());
                g.setPen(QPen(QColor(31, 56, 100), 1.5));
                g.setBrush(QColor(68, 114, 196));
                g.drawPath(path);
            }
        } else {
            f.setPixelSize(int(13 * K));
            g.setFont(f);
            const bool dark = p.fill && qGray(p.fill) < 140;
            g.setPen(dark ? Qt::white : Qt::black);
            g.drawText(r.adjusted(4 * K, 2 * K, -4 * K, -2 * K), Qt::AlignCenter | Qt::TextWordWrap, p.text);
        }
    }
    g.restore();
}
