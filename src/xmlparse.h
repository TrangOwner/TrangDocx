#pragma once
// QDomDocument::setContent bỏ mất nút chỉ có khoảng trắng (<w:t xml:space="preserve"> </w:t>),
// làm chữ dính liền. Dựng cây bằng QXmlStreamReader để giữ lại.
#include <QDomDocument>
#include <QXmlStreamReader>

inline bool parseKeepingSpaces(QDomDocument &x, const QString &xml) {
    QXmlStreamReader sr(xml);
    sr.setNamespaceProcessing(false);
    x = QDomDocument();
    x.createElement("khoi-tao");  // tạo phần lõi của tài liệu trước khi gắn nút
    QDomNode cur = x;
    int level = 0;
    while (!sr.atEnd()) {
        const auto t = sr.readNext();
        if (t == QXmlStreamReader::StartElement) {
            if (++level > 200) return false;
            QDomElement e = x.createElement(sr.qualifiedName().toString());
            const auto attrs = sr.attributes();
            for (const auto &a : attrs) e.setAttribute(a.qualifiedName().toString(), a.value().toString());
            cur.appendChild(e);
            cur = e;
        } else if (t == QXmlStreamReader::EndElement) {
            cur = cur.parentNode();
            level--;
        } else if (t == QXmlStreamReader::Characters && !cur.isDocument())
            cur.appendChild(x.createTextNode(sr.text().toString()));
    }
    return !sr.hasError();
}
