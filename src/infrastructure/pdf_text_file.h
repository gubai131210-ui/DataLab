#pragma once

#include <QByteArrayView>
#include <QFile>
#include <QString>

#include <bitset>

namespace datalab::infrastructure {

// Qt 6.8 QFontSubset::getReverseMap picks the first BMP character for a
// shared glyph. A searchable Han label can therefore become a sequence of
// radicals even when the rendered outlines are correct.
class PdfTextFile final : public QFile {
public:
    explicit PdfTextFile(const QString& path) : QFile(path) {}

    void note_text(const QString& text)
    {
        for (const QChar c : text) {
            seen_.set(c.unicode());
        }
    }

protected:
    qint64 writeData(const char* data, qint64 size) override
    {
        // Qt writes a complete, uncompressed ToUnicode stream in one call.
        // Pass all other data (including compressed pages and fonts) through.
        const QByteArrayView bytes(data, size);
        if (!bytes.startsWith("/CIDInit /ProcSet findresource begin\n")
            || !bytes.contains("/CMapName /Adobe-Identity-UCS def\n")
            || !bytes.endsWith("end\nend\n")) {
            return QFile::writeData(data, size);
        }
        QByteArray map(data, size);
        qsizetype start = 0;
        while (start < map.size()) {
            const auto end = map.indexOf('\n', start);
            if (end < 0) {
                break;
            }
            repair_range(map, start, end);
            start = end + 1;
        }
        return QFile::writeData(map.constData(), map.size());
    }

private:
    // Unicode CJKRadicals.txt gives the ideographs for supplementary
    // radical forms that have no compatibility decomposition.
    static ushort text_character(ushort code)
    {
        if ((code >= 0x2f00 && code <= 0x2fd5) || code == 0x00b5) {
            const auto text = QString(QChar(code)).normalized(QString::NormalizationForm_KC);
            return text.size() == 1 ? text.front().unicode() : code;
        }
        if (code >= 0x2ea6 && code <= 0x2ef3) {
            static constexpr struct { ushort radical; ushort han; } forms[] = {
                {0x2ea6, 0x4e2c}, {0x2eb0, 0x7e9f}, {0x2ec5, 0x89c1},
                {0x2ec8, 0x8ba0}, {0x2ec9, 0x8d1d}, {0x2ecb, 0x8f66},
                {0x2ed0, 0x9485}, {0x2ed3, 0x957f}, {0x2ed4, 0x95e8},
                {0x2ed9, 0x97e6}, {0x2eda, 0x9875}, {0x2edb, 0x98ce},
                {0x2edc, 0x98de}, {0x2ee0, 0x9963}, {0x2ee2, 0x9a6c},
                {0x2ee5, 0x9c7c}, {0x2ee6, 0x9e1f}, {0x2ee7, 0x5364},
                {0x2ee8, 0x9ea6}, {0x2ee9, 0x9ec4}, {0x2eea, 0x9efe},
                {0x2eeb, 0x6589}, {0x2eec, 0x9f50}, {0x2eed, 0x6b6f},
                {0x2eee, 0x9f7f}, {0x2eef, 0x7adc}, {0x2ef0, 0x9f99},
                {0x2ef2, 0x4e80}, {0x2ef3, 0x9f9f}
            };
            for (const auto& form : forms) {
                if (form.radical == code) {
                    return form.han;
                }
            }
        }
        return code;
    }

    void repair_range(QByteArray& map, qsizetype start, qsizetype end) const
    {
        // Qt emits <first> <last> [<dest> ...] or <first> <last> <dest>.
        // Never modify source glyph IDs or the base of a multi-glyph range.
        if (end - start < 20 || map.at(start) != '<' || map.at(start + 7) != '<') {
            return;
        }
        auto pos = start + 14;
        if (map.at(pos) == '[') {
            ++pos;
        } else if (map.mid(start, 6) != map.mid(start + 7, 6)) {
            return;
        }
        for (; pos + 6 <= end && map.at(pos) == '<' && map.at(pos + 5) == '>'; pos += 7) {
            bool ok = false;
            const ushort code = map.mid(pos + 1, 4).toUShort(&ok, 16);
            if (!ok || seen_.test(code)) {
                continue;
            }
            const ushort replacement = text_character(code);
            if (replacement != code && seen_.test(replacement)) {
                // Preserve stream lengths, cross-reference offsets and drawing.
                map.replace(pos + 1, 4, QByteArray::number(replacement, 16).rightJustified(4, '0'));
            }
        }
    }

    std::bitset<65536> seen_;
};

}  // namespace datalab::infrastructure
