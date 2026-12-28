// Soát chính tả (hunspell) và từ đồng nghĩa (mythes, đọc trực tiếp tệp .dat).
#pragma once
#include <QtCore>
#include <memory>

class Hunspell;

class Speller {
public:
    static Speller &get();
    void reload();  // theo cài đặt "spell": "vi,en", "vi", "en" hoặc "none"
    bool enabled() const { return !dicts.empty(); }
    bool ok(const QString &word);
    QStringList suggest(const QString &word);
    void add(const QString &word);
    void ignore(const QString &word);
    // vị trí (bắt đầu, độ dài) các từ sai trong chuỗi
    QVector<QPair<int, int>> check(const QString &text);
    static QStringList synonyms(const QString &word);
    static bool hasThesaurus();

private:
    Speller() { reload(); }
    struct Dict;
    std::vector<std::shared_ptr<Dict>> dicts;
    QHash<QString, bool> cache;
    QSet<QString> extra;
};
