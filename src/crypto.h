#pragma once
#include <QByteArray>
#include <QString>

// Tệp .docx đặt mật khẩu: hộp CFB chứa gói zip đã mã hoá (đặc tả MS-CFB và MS-OFFCRYPTO).
namespace offcrypto {
enum Result { Ok, BadPassword, Unsupported, Corrupt };
bool isEncrypted(const QByteArray &file);
// Giải mã kiểu Standard (Office 2007) và Agile (Office 2010 trở đi).
Result decrypt(const QByteArray &file, const QString &password, QByteArray &package);
// Mã hoá kiểu Agile: AES-256, SHA-512, 100 000 vòng (như Word 2013 trở đi). Trả về rỗng nếu lỗi.
QByteArray encrypt(const QByteArray &package, const QString &password);
}
