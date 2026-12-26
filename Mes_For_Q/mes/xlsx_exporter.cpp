#include "xlsx_exporter.h"

#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>

#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include <miniz.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <new>

namespace {

struct Part {
    const char* path;
    const char* xml;
};

constexpr Part kParts[] = {
    {"[Content_Types].xml", R"(<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
<Default Extension="xml" ContentType="application/xml"/>
<Override PartName="/xl/workbook.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"/>
<Override PartName="/xl/worksheets/sheet1.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"/>
<Override PartName="/xl/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml"/>
</Types>)"},
    {"_rels/.rels", R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="xl/workbook.xml"/>
</Relationships>)"},
    {"xl/workbook.xml", R"(<workbook xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"
xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships">
<sheets><sheet name="MES" sheetId="1" r:id="rId1"/></sheets></workbook>)"},
    {"xl/_rels/workbook.xml.rels", R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="worksheets/sheet1.xml"/>
<Relationship Id="rId2" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml"/>
</Relationships>)"},
    {"xl/styles.xml", R"(<styleSheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main">
<fonts count="2"><font><sz val="11"/><name val="Calibri"/></font><font><b/><sz val="11"/><name val="Calibri"/></font></fonts>
<fills count="4"><fill><patternFill patternType="none"/></fill><fill><patternFill patternType="gray125"/></fill>
<fill><patternFill patternType="solid"><fgColor rgb="FFD9EAF7"/><bgColor indexed="64"/></patternFill></fill>
<fill><patternFill patternType="solid"><fgColor rgb="FFFFD6D6"/><bgColor indexed="64"/></patternFill></fill></fills>
<borders count="1"><border><left/><right/><top/><bottom/><diagonal/></border></borders>
<cellStyleXfs count="1"><xf numFmtId="0" fontId="0" fillId="0" borderId="0"/></cellStyleXfs>
<cellXfs count="3">
<xf numFmtId="0" fontId="0" fillId="0" borderId="0" xfId="0"/>
<xf numFmtId="0" fontId="1" fillId="2" borderId="0" xfId="0" applyFont="1" applyFill="1" applyAlignment="1">
<alignment horizontal="center" vertical="center" wrapText="1"/></xf>
<xf numFmtId="0" fontId="0" fillId="3" borderId="0" xfId="0" applyFill="1"/></cellXfs>
<cellStyles count="1"><cellStyle name="Normal" xfId="0" builtinId="0"/></cellStyles>
</styleSheet>)"}
};

constexpr mz_uint64 kSheetByteLimit = std::numeric_limits<mz_uint32>::max() - 1ULL;

QByteArray column_name(qsizetype column) {
    QByteArray name;
    for (++column; column > 0; column /= 26) {
        --column;
        name.prepend(static_cast<char>('A' + column % 26));
    }
    return name;
}

bool valid_cell(const QString& text) {
    if (text.size() > 32767 || !text.isValidUtf16())
        return false;
    for (const QChar ch : text) {
        const auto code = ch.unicode();
        if ((code < 32 && code != 9 && code != 10 && code != 13) || code >= 0xfffe)
            return false;
    }
    return true;
}

// Office ST_Xstring treats literal _xHHHH_ as a control-code escape.
QByteArray cell_xml(const QString& text) {
    QByteArray xml = text.toHtmlEscaped().toUtf8();
    if (!xml.contains("_x"))
        return xml.replace("\r", "&#13;");
    const auto hex = [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
    };
    QByteArray result;
    result.reserve(xml.size());
    for (qsizetype i = 0; i < xml.size(); ++i) {
        if (xml.at(i) == '_' && i + 6 < xml.size() && xml.at(i + 1) == 'x'
            && xml.at(i + 6) == '_' && hex(xml.at(i + 2)) && hex(xml.at(i + 3))
            && hex(xml.at(i + 4)) && hex(xml.at(i + 5))) {
            result += "_x005F_";
        } else {
            result += xml.at(i);
        }
    }
    return result.replace("\r", "&#13;");
}

// miniz asks for successive blocks of uncompressed XML. Keep only one source
// row, column letters, and a bounded block of encoded cells in memory.
class SheetStream {
public:
    SheetStream(const QStringList& headers, qsizetype count, const XlsxExporter::RowSource& source)
        : source_(source), count_(count) {
        current_.values = headers;
        for (qsizetype col = 0; col < headers.size(); ++col)
            columns_.append(column_name(col));
        pending_ = R"(<worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><dimension ref="A1:)";
        pending_ += columns_.last() + QByteArray::number(count + 1);
        pending_ += R"("/><cols><col min="1" max=")" + QByteArray::number(headers.size());
        pending_ += R"(" width="18" customWidth="1"/></cols><sheetData>)";
    }

    static size_t read(void* context, mz_uint64 offset, void* dst, size_t capacity) noexcept {
        auto& sheet = *static_cast<SheetStream*>(context);
        try {
            if (offset != sheet.sent_ || !sheet.refill(static_cast<qsizetype>(capacity)))
                return 0;
            const auto bytes = std::min(capacity, static_cast<size_t>(sheet.pending_.size() - sheet.pos_));
            std::memcpy(dst, sheet.pending_.constData() + sheet.pos_, bytes);
            sheet.pos_ += static_cast<qsizetype>(bytes);
            sheet.sent_ += bytes;
            if (sheet.sent_ > kSheetByteLimit)
                sheet.error_ = QStringLiteral("工作表数据超出 ZIP 容量，请分批导出。");
            return bytes;
        } catch (...) {
            // Never unwind C++ exceptions through the C compression library.
            sheet.error_ = QStringLiteral("生成工作表数据失败，请分批导出。");
            return 0;
        }
    }

    bool complete() const { return closed_ && pos_ == pending_.size() && error_.isEmpty(); }
    const QString& error() const { return error_; }

private:
    bool refill(qsizetype capacity) {
        if (pos_ == pending_.size()) {
            pending_.resize(0);
            pos_ = 0;
        }
        if (pos_ > 0)
            return true;
        while (!closed_ && pending_.size() < capacity) {
            if (column_ < 0) {
                if (!begin_row())
                    return false;
                column_ = 0;
            }
            while (column_ < current_.values.size() && pending_.size() < capacity) {
                if (!append_cell(column_++))
                    return false;
            }
            if (column_ == current_.values.size()) {
                pending_ += "</row>";
                column_ = -1;
                if (++row_ > count_) {
                    pending_ += "</sheetData></worksheet>";
                    closed_ = true;
                }
            }
        }
        return !pending_.isEmpty();
    }

    bool begin_row() {
        if (row_ > 0)
            current_ = source_(row_ - 1);
        if (current_.values.size() > columns_.size() || current_.trailing_columns < 0
            || current_.trailing_columns > current_.values.size()) {
            error_ = QStringLiteral("第 %1 行与表头的列数不匹配。").arg(row_ + 1);
            return false;
        }
        row_number_ = QByteArray::number(row_ + 1);
        pending_ += "<row r=\"" + row_number_ + "\">";
        return true;
    }

    bool append_cell(qsizetype index) {
        const auto& value = current_.values.at(index);
        const bool red = current_.cell_out_of_range.isEmpty()
            ? current_.out_of_range : current_.cell_out_of_range.value(index);
        if (row_ && !red && value.isEmpty())
            return true;
        auto column = index;
        if (index >= current_.values.size() - current_.trailing_columns)
            column += columns_.size() - current_.values.size();
        if (!valid_cell(value)) {
            error_ = QStringLiteral("第 %1 行第 %2 列超过 32767 个字符或包含无效字符。")
                         .arg(row_ + 1).arg(column + 1);
            return false;
        }
        pending_ += "<c r=\"";
        pending_ += columns_.at(column);
        pending_ += row_number_;
        pending_ += row_ == 0 ? "\" s=\"1" : red ? "\" s=\"2" : "";
        // MES fields, including serial numbers and leading '=', are literal text.
        pending_ += "\" t=\"inlineStr\"><is><t xml:space=\"preserve\">";
        pending_ += cell_xml(value);
        pending_ += "</t></is></c>";
        return true;
    }

    const XlsxExporter::RowSource& source_;
    qsizetype count_;
    QVector<QByteArray> columns_;
    XlsxRow current_;
    QByteArray row_number_;
    QByteArray pending_;
    QString error_;
    qsizetype pos_ = 0;
    qsizetype row_ = 0;
    qsizetype column_ = -1;
    mz_uint64 sent_ = 0;
    bool closed_ = false;
};

size_t write_chunk(void* context, mz_uint64 offset, const void* src, size_t size) noexcept {
    auto& file = *static_cast<QSaveFile*>(context);
    try {
        if (file.pos() != static_cast<qint64>(offset) && !file.seek(static_cast<qint64>(offset)))
            return 0;
        const auto written = file.write(static_cast<const char*>(src), static_cast<qint64>(size));
        return written > 0 ? static_cast<size_t>(written) : 0;
    } catch (...) {
        return 0;
    }
}

bool write_archive(QSaveFile& file, SheetStream& sheet) {
    mz_zip_archive archive{};
    archive.m_pWrite = write_chunk;
    archive.m_pIO_opaque = &file;
    if (!mz_zip_writer_init(&archive, 0))
        return false;
    bool ok = true;
    for (const auto& part : kParts) {
        if (!mz_zip_writer_add_mem(&archive, part.path, part.xml, std::strlen(part.xml), 1)) {
            ok = false;
            break;
        }
    }
    ok = ok && mz_zip_writer_add_read_buf_callback(
                   &archive, "xl/worksheets/sheet1.xml", SheetStream::read, &sheet,
                   kSheetByteLimit, nullptr, nullptr, 0, 1, nullptr, 0, nullptr, 0)
        && sheet.complete() && mz_zip_writer_finalize_archive(&archive);
    return mz_zip_writer_end(&archive) && ok;
}

}  // namespace

bool XlsxExporter::write(const QString& file_path, const QStringList& headers,
                         const QVector<XlsxRow>& rows, QString* error_message) {
    return write_rows(file_path, headers, rows.size(),
                      [&rows](qsizetype index) { return rows.at(index); }, error_message);
}

bool XlsxExporter::write_rows(const QString& file_path, const QStringList& headers,
                              qsizetype row_count, const RowSource& source, QString* error_message) {
    auto fail = [error_message](const QString& message) {
        if (error_message)
            *error_message = message;
        return false;
    };
    if (error_message)
        error_message->clear();
    if (headers.isEmpty() || !source)
        return fail(QStringLiteral("没有可导出的列或数据源。"));
    if (headers.size() > 16384 || row_count < 0 || row_count > 1048575)
        return fail(QStringLiteral("结果超出单个 Excel 工作表的行列上限，请分批导出。"));
    const auto directory = QFileInfo(file_path).absolutePath();
    if (!QDir().mkpath(directory))
        return fail(QStringLiteral("无法创建导出目录：") + directory);

    // Different pages and processes can export concurrently. A QSaveFile alone
    // protects the write, but two writers could still overwrite one another.
    QLockFile destination(QFileInfo(file_path).absoluteFilePath() + QStringLiteral(".datalab.lock"));
    destination.setStaleLockTime(0);
    if (!destination.tryLock(0)) {
        if (destination.error() == QLockFile::LockFailedError)
            return fail(QStringLiteral("该文件正在导出，请稍后重试或另选文件名。"));
        return fail(QStringLiteral("无法锁定导出位置，请检查目录权限。"));
    }
    QSaveFile file(file_path);
    SheetStream sheet(headers, row_count, source);
    if (!file.open(QIODevice::WriteOnly) || !write_archive(file, sheet) || !file.commit()) {
        if (!sheet.error().isEmpty())
            return fail(sheet.error());
        return fail(QStringLiteral("XLSX 文件保存失败：") + file_path);
    }
    return true;
}
