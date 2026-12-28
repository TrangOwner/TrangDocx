#include "crypto.h"
#include <QCryptographicHash>
#include <QDomDocument>
#include <QMap>
#include <QMessageAuthenticationCode>
#include <QSet>
#include <QVector>
#include <QtEndian>
#include <algorithm>
#include <functional>
#include <openssl/evp.h>
#include <openssl/rand.h>

namespace {
constexpr quint32 END = 0xFFFFFFFEu, FREE = 0xFFFFFFFFu, FATSECT = 0xFFFFFFFDu, DIFSECT = 0xFFFFFFFCu;
const QByteArray MAGIC = QByteArray::fromHex("d0cf11e0a1b11ae1");

quint16 u16(const QByteArray &b, qsizetype o) { return o >= 0 && o + 2 <= b.size() ? qFromLittleEndian<quint16>(b.constData() + o) : 0; }
quint32 u32(const QByteArray &b, qsizetype o) { return o >= 0 && o + 4 <= b.size() ? qFromLittleEndian<quint32>(b.constData() + o) : 0; }
quint64 u64(const QByteArray &b, qsizetype o) { return o >= 0 && o + 8 <= b.size() ? qFromLittleEndian<quint64>(b.constData() + o) : 0; }
QByteArray le16(quint16 v) { char c[2]; qToLittleEndian(v, c); return QByteArray(c, 2); }
QByteArray le32(quint32 v) { char c[4]; qToLittleEndian(v, c); return QByteArray(c, 4); }
QByteArray le64(quint64 v) { char c[8]; qToLittleEndian(v, c); return QByteArray(c, 8); }
void put32(QByteArray &b, qsizetype o, quint32 v) { qToLittleEndian(v, b.data() + o); }

// ---------------- đọc CFB: lấy các luồng nằm ngay dưới gốc ----------------
QMap<QString, QByteArray> readStreams(const QByteArray &f) {
    QMap<QString, QByteArray> out;
    if (f.size() < 512 || !f.startsWith(MAGIC)) return out;
    const int shift = u16(f, 30);
    if (shift != 9 && shift != 12) return out;
    const qsizetype ss = qsizetype(1) << shift, count = f.size() / ss;
    auto sector = [&](quint32 n) { return (qsizetype(n) + 1) * ss < f.size() ? f.mid((qsizetype(n) + 1) * ss, ss) : QByteArray(); };
    QVector<quint32> fatSectors;
    const quint32 nFat = u32(f, 44);
    for (int i = 0; i < 109 && fatSectors.size() < qsizetype(nFat); i++) fatSectors << u32(f, 76 + i * 4);
    quint32 dif = u32(f, 68);
    for (qsizetype guard = 0; dif < DIFSECT && guard < count && fatSectors.size() < qsizetype(nFat); guard++) {
        const QByteArray s = sector(dif);
        if (s.isEmpty()) break;
        for (qsizetype i = 0; i + 8 <= ss && fatSectors.size() < qsizetype(nFat); i += 4) fatSectors << u32(s, i);
        dif = u32(s, ss - 4);
    }
    if (fatSectors.size() > count) return out;
    QVector<quint32> fat;
    for (quint32 n : std::as_const(fatSectors)) {
        const QByteArray s = sector(n);
        for (qsizetype i = 0; i + 4 <= s.size(); i += 4) fat << u32(s, i);
    }
    auto chain = [&](quint32 start, qsizetype limit) {
        QByteArray r;
        quint32 n = start;
        for (qsizetype guard = 0; n < DIFSECT && n < quint32(fat.size()) && guard < count && r.size() < limit; guard++) {
            r += sector(n);
            n = fat[n];
        }
        return r;
    };
    const QByteArray dir = chain(u32(f, 48), 4096 * 128);
    const QByteArray miniFatRaw = chain(u32(f, 60), f.size());
    if (dir.size() < 128) return out;
    const QByteArray miniStream = chain(u32(dir, 116), f.size());
    const quint32 cutoff = u32(f, 56) ? u32(f, 56) : 4096;
    const int entries = dir.size() / 128;
    QSet<quint32> seen;
    QVector<quint32> todo{u32(dir, 76)};
    while (!todo.isEmpty()) {
        const quint32 id = todo.takeLast();
        if (id >= quint32(entries) || seen.contains(id)) continue;
        seen << id;
        const qsizetype o = qsizetype(id) * 128;
        todo << u32(dir, o + 68) << u32(dir, o + 72);
        if (dir.at(o + 66) != 2) continue;
        const int len = qBound(0, int(u16(dir, o + 64)) / 2 - 1, 31);
        QString name;
        for (int i = 0; i < len; i++) name += QChar(u16(dir, o + i * 2));
        const quint64 size = u64(dir, o + 120) & (shift == 9 ? 0xFFFFFFFFull : ~0ull);
        if (size > quint64(f.size())) continue;
        QByteArray data;
        if (size < cutoff) {
            quint32 n = u32(dir, o + 116);
            for (qsizetype guard = 0; n < DIFSECT && data.size() < qsizetype(size) && guard < miniStream.size() / 64 + 1; guard++) {
                data += miniStream.mid(qsizetype(n) * 64, 64);
                n = qsizetype(n) * 4 + 4 <= miniFatRaw.size() ? u32(miniFatRaw, qsizetype(n) * 4) : END;
            }
        } else
            data = chain(u32(dir, o + 116), qsizetype(size));
        if (data.size() >= qsizetype(size)) out.insert(name, data.left(qsizetype(size)));
    }
    return out;
}

// ---------------- ghi CFB ----------------
struct Node {
    QString name;
    QByteArray data;
    bool storage = false;
    QVector<Node> kids;
};
// thứ tự tên trong thư mục CFB: ngắn trước, cùng độ dài thì so chữ hoa
bool nameLess(const QString &a, const QString &b) { return a.size() != b.size() ? a.size() < b.size() : a.toUpper() < b.toUpper(); }

QByteArray writeCfb(const Node &root) {
    struct Entry { const Node *n; quint32 left = FREE, right = FREE, child = FREE, start = 0; quint8 color = 1; };
    QVector<Entry> dir{{&root}};
    std::function<void(int)> addKids = [&](int at) {
        const Node *n = dir[at].n;
        QVector<const Node *> kids;
        for (const Node &k : n->kids) kids << &k;
        std::sort(kids.begin(), kids.end(), [](const Node *a, const Node *b) { return nameLess(a->name, b->name); });
        const int first = dir.size();
        for (const Node *k : std::as_const(kids)) dir.append(Entry{k});
        int depthMax = 0;
        while ((1 << (depthMax + 1)) <= kids.size()) depthMax++;
        std::function<quint32(int, int, int)> tree = [&](int lo, int hi, int depth) -> quint32 {  // cây cân bằng, tầng cuối tô đỏ
            if (lo > hi) return FREE;
            const int mid = (lo + hi) / 2, id = first + mid;
            dir[id].color = depth == depthMax && depth > 0 ? 0 : 1;
            const quint32 l = tree(lo, mid - 1, depth + 1), r = tree(mid + 1, hi, depth + 1);
            dir[id].left = l;
            dir[id].right = r;
            return quint32(id);
        };
        const quint32 top = tree(0, int(kids.size()) - 1, 0);
        dir[at].child = top;
        for (int i = 0; i < kids.size(); i++)
            if (kids[i]->storage) addKids(first + i);
    };
    addKids(0);

    QByteArray mini, big;          // nội dung các luồng nhỏ và các sector của luồng lớn
    QVector<quint32> miniFat, fat;
    auto chainOf = [](QVector<quint32> &table, int sectors) {
        const quint32 start = sectors ? quint32(table.size()) : END;
        for (int i = 0; i < sectors; i++) table << (i + 1 < sectors ? quint32(table.size() + 1) : END);
        return start;
    };
    auto addBig = [&](const QByteArray &data) {
        const int n = int((data.size() + 511) / 512);
        const quint32 start = chainOf(fat, n);
        big += data;
        big.append(n * 512 - data.size(), '\0');
        return start;
    };
    for (Entry &e : dir) {
        if (e.n->storage) continue;
        if (e.n->data.size() < 4096) {
            const int n = int((e.n->data.size() + 63) / 64);
            e.start = chainOf(miniFat, n);
            mini += e.n->data;
            mini.append(n * 64 - e.n->data.size(), '\0');
        } else
            e.start = addBig(e.n->data);
    }
    dir[0].start = mini.isEmpty() ? END : addBig(mini);
    QByteArray miniFatRaw;
    for (quint32 v : std::as_const(miniFat)) miniFatRaw += le32(v);
    while (miniFatRaw.size() % 512) miniFatRaw += le32(FREE);
    const quint32 miniFatStart = miniFatRaw.isEmpty() ? END : addBig(miniFatRaw);
    QByteArray dirRaw;
    for (int i = 0; i < dir.size(); i++) {
        const Entry &e = dir[i];
        QByteArray rec(128, '\0');
        const QString name = i == 0 ? QStringLiteral("Root Entry") : e.n->name.left(31);
        for (int k = 0; k < name.size(); k++) qToLittleEndian<quint16>(name[k].unicode(), rec.data() + k * 2);
        qToLittleEndian<quint16>(quint16((name.size() + 1) * 2), rec.data() + 64);
        rec[66] = i == 0 ? 5 : e.n->storage ? 1 : 2;
        rec[67] = char(e.color);
        put32(rec, 68, e.left); put32(rec, 72, e.right); put32(rec, 76, e.child);
        put32(rec, 116, i == 0 ? e.start : e.n->storage ? 0 : e.start);
        put32(rec, 120, quint32(i == 0 ? mini.size() : e.n->storage ? 0 : e.n->data.size()));
        dirRaw += rec;
    }
    while (dirRaw.size() % 512) {
        QByteArray rec(128, '\0');
        put32(rec, 68, FREE); put32(rec, 72, FREE); put32(rec, 76, FREE);
        dirRaw += rec;
    }
    const quint32 dirStart = addBig(dirRaw);
    // số sector FAT và DIFAT phụ thuộc lẫn nhau: tính tới khi ổn định
    qsizetype nFat = 0, nDif = 0;
    for (;;) {
        const qsizetype total = fat.size() + nFat + nDif;
        const qsizetype f2 = (total + 127) / 128, d2 = f2 > 109 ? (f2 - 109 + 126) / 127 : 0;
        if (f2 == nFat && d2 == nDif) break;
        nFat = f2;
        nDif = d2;
    }
    const quint32 fatStart = quint32(fat.size()), difStart = quint32(fatStart + nFat);
    for (int i = 0; i < nFat; i++) fat << FATSECT;
    for (int i = 0; i < nDif; i++) fat << DIFSECT;
    while (fat.size() < nFat * 128) fat << FREE;

    QByteArray head(512, '\0');
    head.replace(0, 8, MAGIC);
    qToLittleEndian<quint16>(0x003E, head.data() + 24);
    qToLittleEndian<quint16>(0x0003, head.data() + 26);
    qToLittleEndian<quint16>(0xFFFE, head.data() + 28);
    qToLittleEndian<quint16>(9, head.data() + 30);
    qToLittleEndian<quint16>(6, head.data() + 32);
    put32(head, 44, quint32(nFat));
    put32(head, 48, dirStart);
    put32(head, 56, 4096);
    put32(head, 60, miniFatStart);
    put32(head, 64, quint32(miniFatRaw.size() / 512));
    put32(head, 68, nDif ? difStart : END);
    put32(head, 72, quint32(nDif));
    for (int i = 0; i < 109; i++) put32(head, 76 + i * 4, i < nFat ? fatStart + i : FREE);
    QByteArray out = head + big;
    for (quint32 v : std::as_const(fat)) out += le32(v);
    for (qsizetype d = 0; d < nDif; d++) {
        for (int i = 0; i < 127; i++) {
            const qsizetype k = 109 + d * 127 + i;
            out += le32(k < nFat ? fatStart + quint32(k) : FREE);
        }
        out += le32(d + 1 < nDif ? difStart + quint32(d) + 1 : END);
    }
    return out;
}

// ---------------- mật mã ----------------
QByteArray aes(const QByteArray &key, const QByteArray &iv, const QByteArray &in, bool enc, bool cbc = true) {
    const EVP_CIPHER *c = nullptr;
    if (key.size() == 16) c = cbc ? EVP_aes_128_cbc() : EVP_aes_128_ecb();
    else if (key.size() == 24) c = cbc ? EVP_aes_192_cbc() : EVP_aes_192_ecb();
    else if (key.size() == 32) c = cbc ? EVP_aes_256_cbc() : EVP_aes_256_ecb();
    if (!c || (cbc && iv.size() < 16) || in.size() % 16 || in.size() > (1 << 30)) return {};
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return {};
    QByteArray out(in.size() + 16, '\0');
    int n = 0, m = 0;
    const bool ok = EVP_CipherInit_ex(ctx, c, nullptr, reinterpret_cast<const uchar *>(key.constData()),
                                      cbc ? reinterpret_cast<const uchar *>(iv.constData()) : nullptr, enc) == 1 &&
                    EVP_CIPHER_CTX_set_padding(ctx, 0) == 1 &&
                    EVP_CipherUpdate(ctx, reinterpret_cast<uchar *>(out.data()), &n, reinterpret_cast<const uchar *>(in.constData()), int(in.size())) == 1 &&
                    EVP_CipherFinal_ex(ctx, reinterpret_cast<uchar *>(out.data()) + n, &m) == 1;
    EVP_CIPHER_CTX_free(ctx);
    if (!ok) return {};
    out.truncate(n + m);
    return out;
}
QByteArray utf16(const QString &s) {
    QByteArray r;
    for (QChar c : s) r += le16(c.unicode());
    return r;
}
QByteArray spinHash(const QString &password, const QByteArray &salt, quint32 spin, QCryptographicHash::Algorithm alg) {
    QCryptographicHash h(alg);
    h.addData(salt);
    h.addData(utf16(password));
    QByteArray v = h.result();
    for (quint32 i = 0; i < spin; i++) {
        char n[4];
        qToLittleEndian(i, n);
        h.reset();
        h.addData(QByteArrayView(n, 4));
        h.addData(v);
        v = h.result();
    }
    return v;
}
QByteArray fit(QByteArray v, int n) {
    if (v.size() < n) v.append(n - v.size(), '\x36');
    v.truncate(n);
    return v;
}
QByteArray hashOf(const QByteArray &d, QCryptographicHash::Algorithm a) { return QCryptographicHash::hash(d, a); }
QByteArray randomBytes(int n) {
    QByteArray r(n, '\0');
    if (RAND_bytes(reinterpret_cast<uchar *>(r.data()), n) != 1) return {};
    return r;
}
const QByteArray BK_INPUT = QByteArray::fromHex("fea7d2763b4b9e79"), BK_VALUE = QByteArray::fromHex("d7aa0f6d3061344e"),
                 BK_KEY = QByteArray::fromHex("146e0be7abacd0d6"), BK_HMACKEY = QByteArray::fromHex("5fb2ad010cb9e1f6"),
                 BK_HMACVALUE = QByteArray::fromHex("a0677f02b22c8433");

bool algorithm(const QString &name, QCryptographicHash::Algorithm &a) {
    if (name == "SHA512") a = QCryptographicHash::Sha512;
    else if (name == "SHA384") a = QCryptographicHash::Sha384;
    else if (name == "SHA256") a = QCryptographicHash::Sha256;
    else if (name == "SHA1") a = QCryptographicHash::Sha1;
    else return false;
    return true;
}

offcrypto::Result agile(const QByteArray &info, const QByteArray &pkg, const QString &password, QByteArray &out) {
    using namespace offcrypto;
    QDomDocument doc;
    if (!doc.setContent(info.mid(8))) return Corrupt;
    const QDomElement root = doc.documentElement(), kd = root.firstChildElement("keyData"), di = root.firstChildElement("dataIntegrity");
    QDomElement ek;
    const auto all = root.elementsByTagName("p:encryptedKey");
    if (!all.isEmpty()) ek = all.at(0).toElement();
    if (kd.isNull() || ek.isNull()) return Unsupported;
    auto b64 = [](const QDomElement &e, const char *a) { return QByteArray::fromBase64(e.attribute(a).toLatin1()); };
    QCryptographicHash::Algorithm ha, ka;
    if (ek.attribute("cipherAlgorithm") != "AES" || ek.attribute("cipherChaining") != "ChainingModeCBC" || kd.attribute("cipherAlgorithm") != "AES" ||
        kd.attribute("cipherChaining") != "ChainingModeCBC" || !algorithm(ek.attribute("hashAlgorithm"), ha) || !algorithm(kd.attribute("hashAlgorithm"), ka))
        return Unsupported;
    const quint32 spin = ek.attribute("spinCount").toUInt();
    if (spin > 10000000) return Unsupported;
    const int bits = ek.attribute("keyBits").toInt(), dataBits = kd.attribute("keyBits").toInt();
    const QByteArray salt = b64(ek, "saltValue"), h = spinHash(password, salt, spin, ha);
    auto open = [&](const QByteArray &block, const char *attr) { return aes(fit(hashOf(h + block, ha), bits / 8), fit(salt, 16), b64(ek, attr), false); };
    const QByteArray input = open(BK_INPUT, "encryptedVerifierHashInput"), value = open(BK_VALUE, "encryptedVerifierHashValue");
    if (input.isEmpty() || value.isEmpty()) return Corrupt;
    const QByteArray expect = hashOf(input.left(ek.attribute("saltSize").toInt()), ha);
    if (value.left(expect.size()) != expect) return BadPassword;
    const QByteArray key = open(BK_KEY, "encryptedKeyValue").left(dataBits / 8);
    if (key.size() != dataBits / 8) return Corrupt;
    const QByteArray dsalt = b64(kd, "saltValue");
    auto iv = [&](const QByteArray &block) { return fit(hashOf(dsalt + block, ka), 16); };
    if (!di.isNull()) {  // gói bị sửa hay hỏng thì báo, không mở ra nội dung sai
        const int n = kd.attribute("hashSize").toInt();
        const QByteArray hk = aes(key, iv(BK_HMACKEY), b64(di, "encryptedHmacKey"), false).left(n),
                         hv = aes(key, iv(BK_HMACVALUE), b64(di, "encryptedHmacValue"), false).left(n);
        if (hk.size() != n || QMessageAuthenticationCode::hash(pkg, hk, ka) != hv) return Corrupt;
    }
    const quint64 size = u64(pkg, 0);
    if (size > quint64(pkg.size())) return Corrupt;
    out.clear();
    out.reserve(pkg.size());
    for (qsizetype o = 8, seg = 0; o < pkg.size() && quint64(out.size()) < size; o += 4096, seg++) {
        const QByteArray part = pkg.mid(o, 4096);
        const QByteArray plain = aes(key, iv(le32(quint32(seg))), part.left(part.size() / 16 * 16), false);
        if (plain.isEmpty()) return Corrupt;
        out += plain;
    }
    if (quint64(out.size()) < size) return Corrupt;
    out.truncate(qsizetype(size));
    return Ok;
}

offcrypto::Result standard(const QByteArray &info, const QByteArray &pkg, const QString &password, QByteArray &out) {
    using namespace offcrypto;
    const quint32 headerSize = u32(info, 8);
    const qsizetype h = 12, v = h + qsizetype(headerSize);
    if (headerSize < 32 || v + 4 + 16 + 16 + 4 + 32 > info.size()) return Corrupt;
    const quint32 alg = u32(info, h + 8), bits = u32(info, h + 16);
    if (!(alg == 0x660E || alg == 0x660F || alg == 0x6610 || alg == 0) || !(bits == 128 || bits == 192 || bits == 256)) return Unsupported;
    const QByteArray salt = info.mid(v + 4, 16), verifier = info.mid(v + 20, 16), verifierHash = info.mid(v + 40, 32);
    QByteArray hv = spinHash(password, salt, 50000, QCryptographicHash::Sha1);
    hv = hashOf(hv + le32(0), QCryptographicHash::Sha1);
    auto derive = [&](char pad) {
        QByteArray buf(64, pad);
        for (int i = 0; i < hv.size(); i++) buf[i] = char(buf[i] ^ hv[i]);
        return hashOf(buf, QCryptographicHash::Sha1);
    };
    const QByteArray key = (derive('\x36') + derive('\x5c')).left(bits / 8);
    const QByteArray a = aes(key, {}, verifier, false, false), b = aes(key, {}, verifierHash, false, false);
    if (a.isEmpty() || b.isEmpty()) return Corrupt;
    if (hashOf(a, QCryptographicHash::Sha1) != b.left(20)) return BadPassword;
    const quint64 size = u64(pkg, 0);
    const QByteArray body = pkg.mid(8);
    if (size > quint64(body.size())) return Corrupt;
    out = aes(key, {}, body.left(body.size() / 16 * 16), false, false);
    if (quint64(out.size()) < size) return Corrupt;
    out.truncate(qsizetype(size));
    return Ok;
}

QByteArray lpp4(const QString &s) {  // chuỗi Unicode có độ dài đứng trước, đệm cho tròn 4 byte
    QByteArray r = utf16(s);
    const int n = int(r.size());
    while (r.size() % 4) r += '\0';
    return le32(n) + r;
}
}  // namespace

namespace offcrypto {
bool isEncrypted(const QByteArray &file) {
    if (!file.startsWith(MAGIC)) return false;
    const auto s = readStreams(file);
    return s.contains("EncryptionInfo") && s.contains("EncryptedPackage");
}

Result decrypt(const QByteArray &file, const QString &password, QByteArray &out) {
    const auto s = readStreams(file);
    const QByteArray info = s.value("EncryptionInfo"), pkg = s.value("EncryptedPackage");
    if (info.size() < 8 || pkg.size() < 8) return Corrupt;
    const int major = u16(info, 0), minor = u16(info, 2);
    if (major == 4 && minor == 4) return agile(info, pkg, password, out);
    if (minor == 2 && major >= 2 && major <= 4) return standard(info, pkg, password, out);
    return Unsupported;
}

QByteArray encrypt(const QByteArray &package, const QString &password) {
    const auto ha = QCryptographicHash::Sha512;
    constexpr quint32 spin = 100000;
    const QByteArray dsalt = randomBytes(16), psalt = randomBytes(16), key = randomBytes(32), verifier = randomBytes(16), hmacKey = randomBytes(64);
    if (dsalt.isEmpty() || psalt.isEmpty() || key.isEmpty() || verifier.isEmpty() || hmacKey.isEmpty()) return {};
    const QByteArray h = spinHash(password, psalt, spin, ha);
    auto seal = [&](const QByteArray &block, const QByteArray &data) { return aes(fit(hashOf(h + block, ha), 32), psalt, data, true); };
    auto iv = [&](const QByteArray &block) { return fit(hashOf(dsalt + block, ha), 16); };
    QByteArray enc = le64(package.size());
    for (qsizetype o = 0, seg = 0; o < package.size(); o += 4096, seg++) {
        QByteArray part = package.mid(o, 4096);
        while (part.size() % 16) part += '\0';
        const QByteArray c = aes(key, iv(le32(quint32(seg))), part, true);
        if (c.isEmpty()) return {};
        enc += c;
    }
    const QByteArray mac = QMessageAuthenticationCode::hash(enc, hmacKey, ha);
    auto b = [](const QByteArray &x) { return QString::fromLatin1(x.toBase64()); };
    const QString common = QStringLiteral("saltSize=\"16\" blockSize=\"16\" keyBits=\"256\" hashSize=\"64\" cipherAlgorithm=\"AES\" cipherChaining=\"ChainingModeCBC\" hashAlgorithm=\"SHA512\"");
    const QString xml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<encryption xmlns=\"http://schemas.microsoft.com/office/2006/encryption\" xmlns:p=\"http://schemas.microsoft.com/office/2006/keyEncryptor/password\" "
        "xmlns:c=\"http://schemas.microsoft.com/office/2006/keyEncryptor/certificate\"><keyData " + common + " saltValue=\"" + b(dsalt) + "\"/>"
        "<dataIntegrity encryptedHmacKey=\"" + b(aes(key, iv(BK_HMACKEY), hmacKey, true)) + "\" encryptedHmacValue=\"" + b(aes(key, iv(BK_HMACVALUE), mac, true)) + "\"/>"
        "<keyEncryptors><keyEncryptor uri=\"http://schemas.microsoft.com/office/2006/keyEncryptor/password\"><p:encryptedKey spinCount=\"" + QString::number(spin) + "\" " + common +
        " saltValue=\"" + b(psalt) + "\" encryptedVerifierHashInput=\"" + b(seal(BK_INPUT, verifier)) + "\" encryptedVerifierHashValue=\"" + b(seal(BK_VALUE, hashOf(verifier, ha))) +
        "\" encryptedKeyValue=\"" + b(seal(BK_KEY, key)) + "\"/></keyEncryptor></keyEncryptors></encryption>";
    const QByteArray info = le16(4) + le16(4) + le32(0x40) + xml.toUtf8();

    const QByteArray version = lpp4("Microsoft.Container.DataSpaces") + le16(1) + le16(0) + le16(1) + le16(0) + le16(1) + le16(0);
    const QByteArray entry = le32(1) + le32(0) + lpp4("EncryptedPackage") + lpp4("StrongEncryptionDataSpace");
    const QByteArray map = le32(8) + le32(1) + le32(quint32(entry.size() + 4)) + entry;
    const QByteArray space = le32(8) + le32(1) + lpp4("StrongEncryptionTransform");
    const QByteArray id = lpp4("{FF9A3F03-56EF-4613-BDD5-5A41C1D07246}");
    const QByteArray primary = le32(quint32(8 + id.size())) + le32(1) + id + lpp4("Microsoft.Container.EncryptionTransform") +
                               le16(1) + le16(0) + le16(1) + le16(0) + le16(1) + le16(0) + le32(0) + le32(0) + le32(0) + le32(4);
    const QString six = QString(QChar(6));
    const Node root{QString(), {}, true, {
        {six + "DataSpaces", {}, true, {
            {"Version", version, false, {}},
            {"DataSpaceMap", map, false, {}},
            {"DataSpaceInfo", {}, true, {{"StrongEncryptionDataSpace", space, false, {}}}},
            {"TransformInfo", {}, true, {{"StrongEncryptionTransform", {}, true, {{six + "Primary", primary, false, {}}}}}}}},
        {"EncryptionInfo", info, false, {}},
        {"EncryptedPackage", enc, false, {}}}};
    return writeCfb(root);
}
}  // namespace offcrypto
