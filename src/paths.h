#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QString>

// Từ điển: Linux lấy của hệ thống, Windows lấy trong thư mục "data" đi kèm chương trình.
inline QString dataFile(const char *kind, const QString &name) {
#ifdef Q_OS_WIN
    return QCoreApplication::applicationDirPath() + "/data/" + kind + "/" + name;
#else
    return QString("/usr/share/") + kind + "/" + name;
#endif
}
// đường dẫn cho thư viện C: Hunspell trên Windows nhận UTF-8 khi có tiền tố \\?\ (thư mục tên tiếng Việt)
inline QByteArray hunspellPath(const QString &path) {
#ifdef Q_OS_WIN
    return QByteArray("\\\\?\\") + QDir::toNativeSeparators(path).toUtf8();
#else
    return QFile::encodeName(path);
#endif
}
