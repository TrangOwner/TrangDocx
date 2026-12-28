#include "fonts.h"
#include <QFont>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <algorithm>
#include <cmath>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

namespace {
QString stand(const QString &name, const QString &family, const QSet<QString> &have) {
    const QString n = name.toLower();
    auto pick = [&](std::initializer_list<const char *> list) {
        for (const char *f : list)
            if (have.contains(QString::fromLatin1(f).toLower())) return QString::fromLatin1(f);
        return QString();
    };
    auto has = [&](std::initializer_list<const char *> words) {
        for (const char *w : words)
            if (n.contains(QString::fromUtf8(w))) return true;
        return false;
    };
    if (has({"comic sans"})) return pick({"Comic Relief", "Comic Neue", "Liberation Sans"});
    if (has({"century gothic", "avant garde"})) return pick({"TeX Gyre Adventor", "Liberation Sans"});
    if (has({"book antiqua", "palatino"})) return pick({"TeX Gyre Pagella", "Liberation Serif"});
    if (has({"bookman"})) return pick({"TeX Gyre Bonum", "DejaVu Serif"});
    if (has({"schoolbook"})) return pick({"TeX Gyre Schola", "DejaVu Serif"});
    if (has({"arial narrow", "helvetica narrow"})) return pick({"Liberation Sans Narrow", "Liberation Sans"});
    if (has({"mono", "courier", "consol", "typewriter", "menlo"})) return pick({"Liberation Mono", "DejaVu Sans Mono"});
    const bool sans = has({"sans", "gothic", "arial", "helvetica", "hei", "黑", "yahei", "雅黑"});
    if (!sans && has({"times", "roman", "serif", "garamond", "minion", "sabon", "baskerville", "simsun", "nsimsun", "song", "ming", "明", "宋", "楷", "kaiti", "fangsong", "仿", "batang"}))
        return pick({"Liberation Serif", "DejaVu Serif"});
    if (!sans && family == "roman") return pick({"Liberation Serif", "DejaVu Serif"});
    if (!sans && family == "modern") return pick({"Liberation Mono", "DejaVu Sans Mono"});
    return pick({"Liberation Sans", "DejaVu Sans"});
}
// Chiều cao một dòng đơn của phông gốc trên Windows (winAscent + winDescent, theo cỡ chữ)
double windowsLine(const QString &name) {
    static const QHash<QString, double> table = {
        {"century gothic", 1.226}, {"comic sans ms", 1.393}, {"verdana", 1.215}, {"tahoma", 1.207}, {"trebuchet ms", 1.161},
        {"georgia", 1.136}, {"segoe ui", 1.330}, {"segoe ui light", 1.330}, {"segoe ui semibold", 1.330}, {"book antiqua", 1.250},
        {"palatino linotype", 1.348}, {"bookman old style", 1.172}, {"century schoolbook", 1.200}, {"garamond", 1.125},
        {"gill sans mt", 1.163}, {"franklin gothic book", 1.133}, {"lucida sans unicode", 1.536}, {"lucida sans", 1.165},
        {"calibri", 1.221}, {"calibri light", 1.221}, {"cambria", 1.172}, {"consolas", 1.171}, {"candara", 1.221}, {"corbel", 1.221},
        {"constantia", 1.221}, {"arial", 1.150}, {"arial narrow", 1.148}, {"helvetica", 1.150}, {"times new roman", 1.150},
        {"courier new", 1.133}, {"century", 1.200}, {"lato", 1.200}, {"open sans", 1.362}, {"roboto", 1.172}, {"montserrat", 1.219}};
    return table.value(name.toLower(), 0);
}
QHash<QString, double> factors;  // chỉ chứa phông đang bị thay
}  // namespace

double lineFactor(const QString &family) {
    return factors.isEmpty() ? 1.0 : factors.value(family.toLower(), 1.0);
}

void substituteFonts(const QByteArray &fontTable, const QByteArray &styles, const QByteArray &document) {
    static QSet<QString> have, done;
    if (have.isEmpty())
        for (const QString &f : QFontDatabase::families()) have.insert(f.section(" [", 0, 0).toLower());
    QHash<QString, QString> names;  // tên phông -> họ (roman, swiss, modern)
    static const QRegularExpression entry("<w:font\\b[^>]*w:name=\"([^\"]+)\"[^>]*?(?:/>|>(.*?)</w:font>)", QRegularExpression::DotMatchesEverythingOption),
        family("<w:family\\b[^>]*w:val=\"(\\w+)\""), used("w:(?:ascii|hAnsi)=\"([^\"]+)\"");
    for (auto it = entry.globalMatch(QString::fromUtf8(fontTable.left(400000))); it.hasNext();) {
        const auto m = it.next();
        names.insert(m.captured(1), family.match(m.captured(2)).captured(1));
    }
    for (const QByteArray *part : {&styles, &document}) {
        const QString x = QString::fromUtf8(part->left(1500000));
        for (auto it = used.globalMatch(x); it.hasNext();) {
            const QString name = it.next().captured(1);
            if (!names.contains(name)) names.insert(name, QString());
        }
    }
    int n = 0;
    for (auto it = names.cbegin(); it != names.cend() && n < 400; ++it, n++) {
        if (it.key().isEmpty() || it.key().size() > 80 || done.contains(it.key()) || have.contains(it.key().toLower())) continue;
        done.insert(it.key());
        {  // Qt có sẵn vài cặp thay thế nhưng phông đích có thể chưa cài: khi đó vẫn đặt cặp của mình
            const QStringList old = QFont::substitutes(it.key());
            // DejaVu là phông chót chung chung (rộng hơn hẳn), không coi là phông thay thế thật
            if (std::any_of(old.cbegin(), old.cend(), [&](const QString &f) { return have.contains(f.toLower()) && !f.startsWith("dejavu", Qt::CaseInsensitive); })) continue;
            if (!old.isEmpty()) QFont::removeSubstitutions(it.key());
        }
        const QString to = stand(it.key(), it.value(), have);
        if (to.isEmpty()) continue;
        QFont::insertSubstitution(it.key(), to);
        if (const double word = windowsLine(it.key())) {
            QFont f(to);
            f.setPixelSize(1000);
            f.setHintingPreference(QFont::PreferNoHinting);
            const QFontMetricsF m(f);
            const double mine = (m.ascent() + m.descent() + qMax(0.0, m.leading())) / 1000;
            if (mine > 0.5 && std::fabs(word / mine - 1) > 0.03) factors.insert(it.key().toLower(), qBound(0.8, word / mine, 1.6));
        }
    }
}
