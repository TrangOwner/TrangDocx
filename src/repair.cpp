#include "repair.h"

#include <QBuffer>
#include <QDir>
#include <QHash>
#include <QImage>
#include <QRegularExpression>
#include <QStringList>
#include <QUrl>
#include <algorithm>
#include <vector>

namespace {

// Thứ tự thẻ con theo wml.xsd (ECMA-376 transitional). Dấu '|' gộp các tên đồng hạng.
const QHash<QString, QHash<QString, int>> &orders() {
    static const QHash<QString, QHash<QString, int>> table = [] {
        const std::pair<const char *, const char *> src[] = {
            {"pPr", "pStyle keepNext keepLines pageBreakBefore framePr widowControl numPr suppressLineNumbers pBdr shd tabs "
                    "suppressAutoHyphens kinsoku wordWrap overflowPunct topLinePunct autoSpaceDE autoSpaceDN bidi adjustRightInd "
                    "snapToGrid spacing ind contextualSpacing mirrorIndents suppressOverlap jc textDirection textAlignment "
                    "textboxTightWrap outlineLvl divId cnfStyle rPr sectPr pPrChange"},
            {"rPr", "ins del moveFrom moveTo "
                    "rStyle|rFonts|b|bCs|i|iCs|caps|smallCaps|strike|dstrike|outline|shadow|emboss|imprint|noProof|snapToGrid|vanish|"
                    "webHidden|color|spacing|w|kern|position|sz|szCs|highlight|u|effect|bdr|shd|fitText|vertAlign|rtl|cs|em|lang|"
                    "eastAsianLayout|specVanish|oMath rPrChange"},
            {"tblPr", "tblStyle tblpPr tblOverlap bidiVisual tblStyleRowBandSize tblStyleColBandSize tblW jc tblCellSpacing tblInd "
                      "tblBorders shd tblLayout tblCellMar tblLook tblCaption tblDescription tblPrChange"},
            {"tblPrEx", "tblW jc tblCellSpacing tblInd tblBorders shd tblLayout tblCellMar tblLook tblPrExChange"},
            {"trPr", "cnfStyle|divId|gridBefore|gridAfter|wBefore|wAfter|cantSplit|trHeight|tblHeader|tblCellSpacing|jc|hidden "
                     "ins del trPrChange"},
            {"tcPr", "cnfStyle tcW gridSpan hMerge vMerge tcBorders shd noWrap tcMar textDirection tcFitText vAlign hideMark headers "
                     "cellIns|cellDel|cellMerge tcPrChange"},
            {"sectPr", "headerReference|footerReference footnotePr endnotePr type pgSz pgMar paperSrc pgBorders lnNumType pgNumType "
                       "cols formProt vAlign noEndnote titlePg textDirection bidi rtlGutter docGrid printerSettings sectPrChange"},
            {"pBdr", "top left|start bottom right|end between bar"},
            {"tblBorders", "top left|start bottom right|end insideH insideV"},
            {"tcBorders", "top left|start bottom right|end insideH insideV tl2br tr2bl"},
            {"tcMar", "top left|start bottom right|end"},
            {"tblCellMar", "top left|start bottom right|end"},
            {"settings", "writeProtection view zoom removePersonalInformation removeDateAndTime doNotDisplayPageBoundaries displayBackgroundShape printPostScriptOverText printFractionalCharacterWidth "
                         "printFormsData embedTrueTypeFonts embedSystemFonts saveSubsetFonts saveFormsData mirrorMargins alignBordersAndEdges bordersDoNotSurroundHeader bordersDoNotSurroundFooter "
                         "gutterAtTop hideSpellingErrors hideGrammaticalErrors activeWritingStyle proofState formsDesign attachedTemplate linkStyles stylePaneFormatFilter "
                         "stylePaneSortMethod documentType mailMerge revisionView trackRevisions doNotTrackMoves doNotTrackFormatting documentProtection autoFormatOverride "
                         "styleLockTheme styleLockQFSet defaultTabStop autoHyphenation consecutiveHyphenLimit hyphenationZone doNotHyphenateCaps showEnvelope summaryLength "
                         "clickAndTypeStyle defaultTableStyle evenAndOddHeaders bookFoldRevPrinting bookFoldPrinting bookFoldPrintingSheets drawingGridHorizontalSpacing drawingGridVerticalSpacing displayHorizontalDrawingGridEvery "
                         "displayVerticalDrawingGridEvery doNotUseMarginsForDrawingGridOrigin drawingGridHorizontalOrigin drawingGridVerticalOrigin doNotShadeFormData noPunctuationKerning characterSpacingControl printTwoOnOne strictFirstAndLastChars "
                         "noLineBreaksAfter noLineBreaksBefore savePreviewPicture doNotValidateAgainstSchema saveInvalidXml ignoreMixedContent alwaysShowPlaceholderText doNotDemarcateInvalidXml saveXmlDataOnly "
                         "useXSLTWhenSaving saveThroughXslt showXMLTags alwaysMergeEmptyNamespace updateFields hdrShapeDefaults footnotePr endnotePr compat "
                         "docVars rsids mathPr attachedSchema themeFontLang clrSchemeMapping doNotIncludeSubdocsInStats doNotAutoCompressPictures forceUpgrade "
                         "captions readModeInkLockDown smartTagType schemaLibrary shapeDefaults doNotEmbedSmartTags decimalSymbol listSeparator "},
        };
        QHash<QString, QHash<QString, int>> t;
        for (const auto &s : src) {
            QHash<QString, int> ranks;
            const QStringList slots_ = QString::fromLatin1(s.second).split(' ', Qt::SkipEmptyParts);
            for (int i = 0; i < slots_.size(); i++)
                for (const QString &n : slots_[i].split('|')) ranks.insert("w:" + n, i);
            if (ranks.contains("w:mathPr")) ranks.insert("m:mathPr", ranks.value("w:mathPr"));
            t.insert(QString("w:") + s.first, ranks);
        }
        return t;
    }();
    return table;
}

struct Child {
    int rank;
    QString text;
};
struct Frame {
    QString name, head;  // head: thẻ mở
    const QHash<QString, int> *order = nullptr;
    QString body;                  // khi không cần sắp
    std::vector<Child> children;   // khi cần sắp
    bool sorted = true;
    int last = -1;
};

int tagEnd(const QString &s, int i) {
    const int n = s.size();
    QChar q;
    for (int k = i + 1; k < n; k++) {
        const QChar c = s[k];
        if (!q.isNull()) {
            if (c == q) q = QChar();
        } else if (c == '"' || c == '\'') q = c;
        else if (c == '>') return k;
    }
    return n - 1;
}
}  // namespace

QString repairOoxml(const QString &xml) {
    std::vector<Frame> stack(1);
    const int n = xml.size();
    auto emitText = [&](const QString &t, const QString &name) {
        Frame &f = stack.back();
        if (!f.order) {
            f.body += t;
            return;
        }
        if (name.isEmpty()) {  // khoảng trắng, chú thích: đi cùng thẻ đứng trước
            if (f.children.empty()) f.body += t;
            else f.children.back().text += t;
            return;
        }
        auto it = f.order->constFind(name);
        // thẻ mở rộng (w14:...) phải đứng sau thẻ chuẩn; mc:AlternateContent và thẻ w: không có
        // trong bảng (từ bản chuẩn cũ) giữ chỗ cũ
        const int rank = it != f.order->constEnd() ? it.value() : name == "mc:AlternateContent" || name.startsWith("w:") ? f.last : 1000;
        if (rank < f.last) f.sorted = false;
        else f.last = rank;
        f.children.push_back({rank, t});
    };
    int i = 0;
    while (i < n) {
        const int lt = xml.indexOf('<', i);
        if (lt < 0) {
            emitText(xml.mid(i), QString());
            break;
        }
        if (lt > i) emitText(xml.mid(i, lt - i), QString());
        if (xml.mid(lt, 4) == "<!--" || xml.mid(lt, 9) == "<![CDATA[") {
            const QString close = xml.mid(lt, 4) == "<!--" ? "-->" : "]]>";
            int e = xml.indexOf(close, lt);
            e = e < 0 ? n : e + close.size();
            emitText(xml.mid(lt, e - lt), QString());
            i = e;
            continue;
        }
        const int gt = tagEnd(xml, lt);
        QString tag = xml.mid(lt, gt - lt + 1);
        i = gt + 1;
        if (tag.startsWith("<?") || tag.startsWith("<!")) {
            emitText(tag, QString());
            continue;
        }
        if (tag.startsWith("</")) {
            if (stack.size() < 2) {
                emitText(tag, QString());
                continue;
            }
            Frame f = std::move(stack.back());
            stack.pop_back();
            QString whole = f.head + f.body;
            if (f.order) {
                if (!f.sorted)
                    std::stable_sort(f.children.begin(), f.children.end(), [](const Child &a, const Child &b) { return a.rank < b.rank; });
                for (const Child &c : f.children) whole += c.text;
            }
            whole += tag;
            emitText(whole, f.name);
            continue;
        }
        const bool selfClosed = tag.endsWith("/>");
        int e = 1;
        while (e < tag.size() && !tag[e].isSpace() && tag[e] != '/' && tag[e] != '>') e++;
        const QString name = tag.mid(1, e - 1);
        if (name == "w:shd" && !tag.contains("w:val=")) tag.insert(e, " w:val=\"clear\"");
        if (tag.contains("\"#")) {  // màu kiểu HTML: Word chỉ nhận RRGGBB
            static const QRegularExpression six("(\\sw:(?:fill|color|val)=\")#([0-9A-Fa-f]{6})\"");
            static const QRegularExpression three("(\\sw:(?:fill|color|val)=\")#([0-9A-Fa-f])([0-9A-Fa-f])([0-9A-Fa-f])\"");
            if (name == "w:shd" || name == "w:color" || name.startsWith("w:top") || name.startsWith("w:left") || name.startsWith("w:right") ||
                name.startsWith("w:bottom") || name.startsWith("w:inside") || name == "w:u" || name == "w:bdr") {
                tag.replace(six, "\\1\\2\"");
                tag.replace(three, "\\1\\2\\2\\3\\3\\4\\4\"");
            }
        }
        if (name == "w:rFonts") tag.remove(" w:hint=\"cs\"");  // chỉ có trong bản Strict
        if (selfClosed && stack.back().name == "w:pBdr" && (name == "w:insideH" || name == "w:insideV")) continue;  // viền đoạn không có hai cạnh này
        if (name == "w:documentProtection") {
            static const QRegularExpression blank("\\sw:\\w+=\"\"");
            tag.remove(blank);
        }
        if (name == "w:tblCol" && tag.endsWith("/>")) tag.replace(1, 8, "w:gridCol");
        if (selfClosed) {
            emitText(tag, name);
            continue;
        }
        Frame f;
        f.name = name;
        f.head = tag;
        auto o = orders().constFind(name);
        if (o != orders().constEnd()) f.order = &o.value();
        stack.push_back(std::move(f));
    }
    if (stack.size() > 1) return xml;  // XML hở thẻ: trả nguyên văn
    return stack.front().body;
}

void repairPackage(QList<QPair<QString, QByteArray>> &files) {
    // mục thư mục trong zip: Word qua dịch vụ đồng soạn thảo từng từ chối tệp có chúng
    static const QRegularExpression junk("/$|~$|^\\[trash\\]/|(^|/)(\\.DS_Store|Thumbs\\.db)$|\\.(swp|tmp)$|\\.sync-conflict-",
                                         QRegularExpression::CaseInsensitiveOption);
    QByteArray allRels;
    for (const auto &f : files)
        if (f.first.endsWith(".rels")) allRels += f.second.toLower();
    // (vài chương trình đặt ảnh thật trong tệp đuôi .tmp: còn được tham chiếu thì giữ)
    files.removeIf([&](const QPair<QString, QByteArray> &f) {
        return junk.match(f.first).hasMatch() && (f.first.endsWith('/') || !allRels.contains(f.first.section('/', -1).toLower().toUtf8() + "\""));
    });
    // tệp .xml rác (không phải XML, không nơi nào tham chiếu): Word đọc tới là báo hỏng
    {
        QByteArray refs;
        for (const auto &f : files)
            if (f.first.endsWith(".rels")) refs += f.second;
        files.removeIf([&](const QPair<QString, QByteArray> &f) {
            if (!f.first.endsWith(".xml", Qt::CaseInsensitive) || f.first == "[Content_Types].xml") return false;
            const QByteArray head = f.second.left(64);
            int k = head.startsWith("\xEF\xBB\xBF") ? 3 : 0;
            while (k < head.size() && (head[k] == ' ' || head[k] == '\n' || head[k] == '\r' || head[k] == '\t')) k++;
            const bool utf16 = head.startsWith("\xFF\xFE") || head.startsWith("\xFE\xFF");
            return !utf16 && (k >= head.size() || head[k] != '<') && !refs.contains(f.first.section('/', -1).toUtf8());
        });
    }
    // tệp lưu ra luôn là .docx: Word từ chối mở .docx còn mang macro hay kiểu "mẫu" (mở từ .docm, .dotx)
    {
        static const QRegularExpression macro("^word/(_rels/)?(vbaProject\\.bin|vbaData\\.xml|customizations\\.xml|attachedToolbars\\.bin)(\\.rels)?$",
                                              QRegularExpression::CaseInsensitiveOption);
        const qsizetype had = files.size();
        files.removeIf([](const QPair<QString, QByteArray> &f) { return macro.match(f.first).hasMatch(); });
        const bool removed = files.size() != had;
        for (auto &f : files) {
            if (f.first == "[Content_Types].xml") {
                QString t = QString::fromUtf8(f.second);
                static const QRegularExpression main("application/vnd\\.(?:ms-word\\.(?:document|template)\\.macroEnabled(?:Template)?|"
                                                     "openxmlformats-officedocument\\.wordprocessingml\\.template)\\.main\\+xml");
                t.replace(main, "application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml");
                static const QRegularExpression gone("<Override\\b[^>]*PartName=\"/word/(?:vbaProject\\.bin|vbaData\\.xml|customizations\\.xml|attachedToolbars\\.bin)\"[^>]*/>");
                t.remove(gone);
                t.replace("\"application/vnd.ms-office.vbaProject\"", "\"application/vnd.openxmlformats-officedocument.oleObject\"");
                f.second = t.toUtf8();
            } else if (removed && f.first.endsWith(".rels")) {
                QString t = QString::fromUtf8(f.second);
                static const QRegularExpression rel("<Relationship\\b[^>]*Target=\"[^\"]*(?:vbaProject\\.bin|vbaData\\.xml|customizations\\.xml)\"[^>]*/>");
                t.remove(rel);
                f.second = t.toUtf8();
            }
        }
    }
    QHash<QString, int> index;
    for (int i = 0; i < files.size(); i++) index.insert(files[i].first.toLower(), i);

    // quan hệ trỏ tới phần không có trong gói
    static const QRegularExpression rel("<Relationship\\b[^>]*?(?:/>|>\\s*</Relationship>)");
    static const QRegularExpression attr("\\s(Id|Target|TargetMode)\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)')");
    for (int i = 0; i < files.size(); i++) {
        const QString name = files[i].first;
        if (!name.endsWith(".rels")) continue;
        const int cut = name.lastIndexOf("_rels/");
        if (cut < 0) continue;
        const QString dir = name.left(cut);
        const QString source = dir + name.mid(cut + 6).chopped(5);  // bỏ ".rels"
        QString text = QString::fromUtf8(files[i].second);
        QStringList drop, ids;
        QList<QPair<QString, QString>> fixes;
        for (auto it = rel.globalMatch(text); it.hasNext();) {
            const QString whole = it.next().captured(0);
            QString id, target, mode;
            for (auto a = attr.globalMatch(whole); a.hasNext();) {
                const auto m = a.next();
                const QString v = m.captured(2).isNull() ? m.captured(3) : m.captured(2);
                (m.captured(1) == "Id" ? id : m.captured(1) == "Target" ? target : mode) = v;
            }
            if (target.startsWith('#') && mode != "External" && whole.contains("/hyperlink\"")) {  // liên kết tới dấu trang
                QString fixed = whole;
                fixed.replace("<Relationship ", "<Relationship TargetMode=\"External\" ");
                fixes << qMakePair(whole, fixed);
                continue;
            }
            if (mode == "External" || target.startsWith('#') || target.contains("://") || target.isEmpty()) continue;
            QString path = target.startsWith('/') ? target.mid(1) : dir + target;
            path = QDir::cleanPath(path.section('#', 0, 0));
            if (index.contains(path.toLower()) || index.contains(QUrl::fromPercentEncoding(path.toUtf8()).toLower())) continue;
            const int s = index.value(source.toLower(), -1);
            const bool used = s >= 0 && QString::fromUtf8(files[s].second).contains("\"" + id + "\"");
            if (!used) {
                drop << whole;
                continue;
            }
            // header/footer bị thiếu: bỏ cả chỗ tham chiếu; loại khác giữ nguyên
            QString body = QString::fromUtf8(files[s].second);
            // biểu đồ thiếu bảng tính nhúng: bỏ liên kết dữ liệu, biểu đồ vẫn mở được
            const QRegularExpression data("<c:externalData\\b[^>]*r:id=\"" + QRegularExpression::escape(id) + "\"[^>]*?(?:/>|>.*?</c:externalData>)",
                                          QRegularExpression::DotMatchesEverythingOption);
            if (body.contains(data)) {
                body.remove(data);
                files[s].second = body.toUtf8();
                drop << whole;
                continue;
            }
            // thiếu ảnh: đặt ảnh trống đúng chỗ, nếu không Word báo tệp hỏng
            const QString ext = path.section('.', -1).toLower();
            if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "bmp") {
                QImage blank(8, 8, QImage::Format_RGB32);
                blank.fill(QColor(230, 230, 230));
                QByteArray bytes;
                QBuffer buf(&bytes);
                buf.open(QIODevice::WriteOnly);
                if (blank.save(&buf, ext == "jpg" ? "jpeg" : ext.toLatin1().constData())) {
                    index.insert(path.toLower(), files.size());
                    files.append({path, bytes});
                    continue;
                }
            }
            const QRegularExpression ref("<w:(?:header|footer)Reference\\b[^>]*r:id=\"" + QRegularExpression::escape(id) + "\"[^>]*/>");
            if (!body.contains(ref)) continue;
            body.remove(ref);
            if (!body.contains("\"" + id + "\"")) {
                files[s].second = body.toUtf8();
                drop << whole;
            }
        }
        for (const QString &d : drop) text.remove(d);
        for (const auto &f : std::as_const(fixes)) text.replace(f.first, f.second);
        if (!drop.isEmpty() || !fixes.isEmpty()) files[i].second = text.toUtf8();
    }

    // thuộc tính tài liệu phải được khai trong _rels/.rels
    const int root = index.value("_rels/.rels", -1);
    if (root >= 0) {
        QString text = QString::fromUtf8(files[root].second);
        const std::pair<const char *, const char *> props[] = {
            {"docProps/app.xml", "http://schemas.openxmlformats.org/officeDocument/2006/relationships/extended-properties"},
            {"docProps/core.xml", "http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties"}};
        int n = 1;
        bool changed = false;
        for (const auto &p : props) {
            if (!index.contains(QString(p.first).toLower()) || text.contains(p.first)) continue;
            while (text.contains("Id=\"rIdTv" + QString::number(n) + "\"")) n++;
            static const QRegularExpression close("</([\\w.-]+:)?Relationships>");
            const auto m = close.match(text);
            if (!m.hasMatch()) continue;
            text.insert(m.capturedStart(), "<" + m.captured(1) + "Relationship Id=\"rIdTv" + QString::number(n) + "\" Type=\"" + p.second +
                                               "\" Target=\"" + p.first + "\"/>");
            changed = true;
        }
        if (changed) files[root].second = text.toUtf8();
    }

    // cài đặt có hai khối w:compat (một số chương trình ghi vậy): Word chỉ chịu một
    const int settings = index.value("word/settings.xml", -1);
    if (settings >= 0 && files[settings].second.indexOf("<w:compat>") != files[settings].second.lastIndexOf("<w:compat>")) {
        QString text = QString::fromUtf8(files[settings].second);
        static const QRegularExpression compat("<w:compat>(.*?)</w:compat>", QRegularExpression::DotMatchesEverythingOption);
        QString inner;
        qsizetype first = -1;
        for (auto m = compat.match(text); m.hasMatch(); m = compat.match(text)) {
            inner += m.captured(1);
            if (first < 0) first = m.capturedStart();
            text.remove(m.capturedStart(), m.capturedLength());
        }
        if (first >= 0) {
            text.insert(first, "<w:compat>" + inner + "</w:compat>");
            files[settings].second = repairOoxml(text).toUtf8();
        }
    }

    // loại nội dung cho ảnh và phần nhúng
    const int types = index.value("[content_types].xml", -1);
    if (types < 0) return;
    QString text = QString::fromUtf8(files[types].second);
    const std::pair<const char *, const char *> known[] = {
        {"png", "image/png"},       {"jpeg", "image/jpeg"},     {"jpg", "image/jpeg"},    {"gif", "image/gif"},
        {"bmp", "image/bmp"},       {"tif", "image/tiff"},      {"tiff", "image/tiff"},   {"svg", "image/svg+xml"},
        {"emf", "image/x-emf"},     {"wmf", "image/x-wmf"},     {"emz", "image/x-emz"}, {"wmz", "image/x-wmz"},     {"xml", "application/xml"},
        {"rels", "application/vnd.openxmlformats-package.relationships+xml"},
        {"xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"},
        {"bin", "application/vnd.openxmlformats-officedocument.oleObject"},
        {"odttf", "application/vnd.openxmlformats-officedocument.obfuscatedFont"}};
    bool changed = false;
    for (const auto &f : files) {
        const QString ext = f.first.section('/', -1).contains('.') ? f.first.section('.', -1).toLower() : QString();
        if (ext.isEmpty() || text.contains("Extension=\"" + ext + "\"", Qt::CaseInsensitive) ||
            (ext == "xml" && text.contains("PartName=\"/" + f.first + "\"", Qt::CaseInsensitive)))
            continue;
        for (const auto &k : known)
            if (ext == k.first) {
                text.replace("</Types>", "<Default Extension=\"" + ext + "\" ContentType=\"" + k.second + "\"/></Types>");
                changed = true;
                break;
            }
    }
    if (changed) files[types].second = text.toUtf8();
}
