#include "spell.h"
#include <hunspell/hunspell.hxx>
#include "paths.h"

struct Speller::Dict {
    Hunspell h;
    Dict(const QByteArray &aff, const QByteArray &dic) : h(aff.constData(), dic.constData()) {}
};

// Từ điển tiếng Việt chỉ có kiểu "hoá, khoẻ, thuỷ"; đổi "hóa, khỏe, thủy" (đặt dấu ở âm đầu vần mở) sang kiểu đó để tra
static QString otherToneStyle(const QString &word) {
    static const QString from = QStringLiteral("òóỏõọùúủũụ"), plain = QStringLiteral("ooooouuuuu"),
                         second = QStringLiteral("àáảãạèéẻẽẹ"), uy = QStringLiteral("ỳýỷỹỵ");
    QString w = word;
    for (int i = 0; i + 1 < w.size(); i++) {
        if (i + 2 < w.size() && w[i + 2].isLetter()) continue;  // chỉ khi vần kết thúc ở đó: "toàn" không đổi
        const int t = int(from.indexOf(w[i].toLower()));
        if (t < 0) continue;
        const QChar next = w[i + 1].toLower();
        QChar toned;
        if (t < 5 && (next == 'a' || next == 'e')) toned = second[(next == 'a' ? 0 : 5) + t];
        else if (t >= 5 && next == 'y' && !(i > 0 && w[i - 1].toLower() == 'q')) toned = uy[t - 5];
        else continue;
        const bool up0 = w[i].isUpper(), up1 = w[i + 1].isUpper();
        w[i] = up0 ? plain[t].toUpper() : plain[t];
        w[i + 1] = up1 ? toned.toUpper() : toned;
    }
    return w;
}

Speller &Speller::get() {
    static Speller s;
    return s;
}
void Speller::reload() {
    dicts.clear();
    cache.clear();
    const QStringList want = QSettings().value("spell", "vi,en").toString().split(',');
    const QList<QPair<QString, QString>> names{{"vi", "vi_VN"}, {"en", "en_US"}};
    for (const auto &n : names) {
        if (!want.contains(n.first)) continue;
        const QString base = dataFile("hunspell", n.second);
        if (QFile::exists(base + ".dic") && QFile::exists(base + ".aff"))
            dicts.push_back(std::make_shared<Dict>(hunspellPath(base + ".aff"), hunspellPath(base + ".dic")));
    }
    const QStringList words = QSettings().value("userwords").toStringList();
    extra = QSet<QString>(words.begin(), words.end());
}
bool Speller::ok(const QString &word) {
    if (dicts.empty() || extra.contains(word) || extra.contains(word.toLower())) return true;
    const auto it = cache.constFind(word);
    if (it != cache.constEnd()) return *it;
    bool good = false;
    const QString nfc = word.normalized(QString::NormalizationForm_C).replace(QChar(0x2019), '\'');
    const std::string w = nfc.toStdString(), alt = otherToneStyle(nfc).toStdString();
    for (auto &d : dicts)
        if (d->h.spell(w) || (alt != w && d->h.spell(alt))) { good = true; break; }
    if (cache.size() > 100000) cache.clear();
    cache.insert(word, good);
    return good;
}
QStringList Speller::suggest(const QString &word) {
    QStringList out;
    const std::string w = word.normalized(QString::NormalizationForm_C).toStdString();
    // từ có dấu tiếng Việt: gợi ý theo từ điển Việt trước, còn lại theo tiếng Anh
    bool ascii = true;
    for (QChar c : word) if (c.unicode() > 127) ascii = false;
    QVector<int> order;
    for (int i = 0; i < int(dicts.size()); i++) order << i;
    if (ascii) std::reverse(order.begin(), order.end());
    for (int i : order) {
        for (const std::string &s : dicts[i]->h.suggest(w)) {
            const QString q = QString::fromStdString(s);
            if (!out.contains(q)) out << q;
            if (out.size() >= 8) return out;
        }
    }
    return out;
}
void Speller::add(const QString &word) {
    extra.insert(word);
    QStringList all = QSettings().value("userwords").toStringList();
    all << word;
    QSettings().setValue("userwords", all);
}
void Speller::ignore(const QString &word) { extra.insert(word); }
QVector<QPair<int, int>> Speller::check(const QString &text) {
    QVector<QPair<int, int>> bad;
    if (dicts.empty()) return bad;
    if (text.contains(QChar(0x00AD))) {  // bỏ dấu ngắt từ trước khi tra, rồi đổi lại vị trí
        QString plain;
        QVector<int> at;
        for (int i = 0; i < text.size(); i++)
            if (text[i] != QChar(0x00AD)) { plain += text[i]; at << i; }
        for (const auto &r : check(plain)) bad.append({at[r.first], at[r.first + r.second - 1] - at[r.first] + 1});
        return bad;
    }
    static const QRegularExpression token("\\S+"), word("[\\p{L}\\p{M}]+(?:['’][\\p{L}\\p{M}]+)*");
    for (auto t = token.globalMatch(text); t.hasNext();) {
        const auto tm = t.next();
        const QString chunk = tm.captured();
        // bỏ qua địa chỉ web, thư điện tử, mã có chữ số
        if (chunk.contains("://") || chunk.contains('@') || chunk.startsWith("www.") || chunk.contains(QRegularExpression("\\d"))) continue;
        for (auto i = word.globalMatch(chunk); i.hasNext();) {
            const auto m = i.next();
            const QString w = m.captured();
            if (w.size() < 2 || (w.size() <= 6 && w == w.toUpper())) continue;  // chữ viết tắt
            if (!ok(w)) bad.append({int(tm.capturedStart() + m.capturedStart()), int(w.size())});
        }
    }
    return bad;
}
static QString thesaurusFile() { return dataFile("mythes", "th_en_US_v2.dat"); }
bool Speller::hasThesaurus() { return QFile::exists(thesaurusFile()); }
QStringList Speller::synonyms(const QString &word) {
    static QHash<QString, QStringList> all;
    if (all.isEmpty()) {
        QFile f(thesaurusFile());
        if (!f.open(QIODevice::ReadOnly)) return {};
        f.readLine();  // dòng khai báo mã hoá
        while (!f.atEnd()) {
            const QStringList head = QString::fromUtf8(f.readLine()).trimmed().split('|');
            if (head.size() < 2) continue;
            QStringList syn;
            for (int i = head[1].toInt(); i > 0 && !f.atEnd(); i--) {
                const QStringList parts = QString::fromUtf8(f.readLine()).trimmed().split('|');
                for (int k = 1; k < parts.size(); k++)
                    if (!syn.contains(parts[k]) && parts[k] != head[0]) syn << parts[k];
            }
            all.insert(head[0], syn);
        }
    }
    return all.value(word.toLower()).mid(0, 24);
}
