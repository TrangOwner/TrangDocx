// ZIP tối giản cho .docx (deflate qua zlib).
#pragma once
#include <QtCore>
#include <zlib.h>

namespace zip {
inline void le16(QByteArray &b, quint16 v) { b.append(char(v & 255)).append(char(v >> 8)); }
inline void le32(QByteArray &b, quint32 v) { le16(b, v & 0xffff); le16(b, v >> 16); }
inline quint16 r16(const QByteArray &b, qsizetype o) { return qFromLittleEndian<quint16>(b.constData() + o); }
inline quint32 r32(const QByteArray &b, qsizetype o) { return qFromLittleEndian<quint32>(b.constData() + o); }

inline QByteArray pack(const QList<QPair<QString, QByteArray>> &files) {
    QByteArray out, dir;
    for (const auto &f : files) {
        QByteArray name = f.first.toUtf8(), data = f.second, comp;
        z_stream z{};
        deflateInit2(&z, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
        comp.resize(deflateBound(&z, data.size()));
        z.next_in = reinterpret_cast<Bytef *>(data.data()); z.avail_in = data.size();
        z.next_out = reinterpret_cast<Bytef *>(comp.data()); z.avail_out = comp.size();
        deflate(&z, Z_FINISH);
        comp.resize(z.total_out);
        deflateEnd(&z);
        quint32 crc = crc32(0, reinterpret_cast<const Bytef *>(data.constData()), data.size());
        quint32 off = out.size();
        auto common = [&](QByteArray &b) {
            le16(b, 20); le16(b, 0x800); le16(b, 8); le32(b, 0x58210000);
            le32(b, crc); le32(b, comp.size()); le32(b, data.size());
            le16(b, name.size()); le16(b, 0);
        };
        le32(out, 0x04034b50); common(out); out += name; out += comp;
        le32(dir, 0x02014b50); le16(dir, 20); common(dir);
        le16(dir, 0); le16(dir, 0); le16(dir, 0); le32(dir, 0); le32(dir, off); dir += name;
    }
    quint32 dirOff = out.size();
    out += dir;
    le32(out, 0x06054b50); le32(out, 0); le16(out, files.size()); le16(out, files.size());
    le32(out, dir.size()); le32(out, dirOff); le16(out, 0);
    return out;
}

inline bool unpack(const QByteArray &z, QHash<QString, QByteArray> &out) {
    qsizetype end = z.lastIndexOf(QByteArray("PK\x05\x06", 4));
    if (end < 0 || end + 22 > z.size()) return false;
    int n = r16(z, end + 10);
    qint64 p = r32(z, end + 16), total = 0;
    for (int i = 0; i < n; i++) {
        if (p + 46 > z.size() || r32(z, p) != 0x02014b50) return false;
        int method = r16(z, p + 10);
        quint32 csize = r32(z, p + 20), usize = r32(z, p + 24), off = r32(z, p + 42);
        int nl = r16(z, p + 28), el = r16(z, p + 30), cl = r16(z, p + 32);
        QString name = QString::fromUtf8(z.mid(p + 46, nl));
        p += 46 + nl + el + cl;
        total += usize;
        if (total > 300LL * 1024 * 1024) return false;  // chặn zip bom
        if (qint64(off) + 30 > z.size()) return false;
        qint64 start = qint64(off) + 30 + r16(z, off + 26) + r16(z, off + 28);
        if (start + qint64(csize) > z.size()) return false;
        if (method == 0) { out[name] = z.mid(start, csize); continue; }
        if (method != 8) return false;
        QByteArray d(usize, 0);
        z_stream s{};
        inflateInit2(&s, -15);
        s.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(z.constData() + start)); s.avail_in = csize;
        s.next_out = reinterpret_cast<Bytef *>(d.data()); s.avail_out = usize;
        int rc = inflate(&s, Z_FINISH);
        inflateEnd(&s);
        if (rc != Z_STREAM_END && usize != 0) return false;
        out[name] = d;
    }
    return true;
}
}
