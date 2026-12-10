#pragma once

#include "core/QueryResult.h"

#include <QIODevice>
#include <QList>
#include <QString>
#include <QStringList>

struct TableRef {
    QString database;
    QString table;
};

// SPEC §6.5 record menu: コピー / 列名付きでコピー / 形式を指定してコピー.
enum class RowFormat { Tsv, TsvWithHeader, Csv, Json, Markdown, Insert, Update };

namespace RowFormatter {

QString displayText(const QVariant &cell);  // "NULL" for null, hex for binary
// What a grid shows in place of a value it cannot show as text: "NULL", or "EMPTY" for an empty
// string so that the two can be told apart. Empty for any other value.
QString placeholder(const QVariant &cell);
QString format(RowFormat format, const QStringList &columns, const QList<Row> &rows,
               const TableRef &table = {}, const QStringList &keyColumns = {});

} // namespace RowFormatter

// Writes rows to a device one at a time, for results too large to format in memory.
// The bytes are those of RowFormatter::format(format, columns, rows) plus a final newline.
class RowWriter {
public:
    // format is RowFormat::Csv or RowFormat::Json.
    RowWriter(RowFormat format, QIODevice *out);

    void begin(const QStringList &columns);
    void row(const Row &row);
    void end();
    qint64 rowCount() const { return m_rows; }

private:
    RowFormat m_format;
    QIODevice *m_out;
    QStringList m_columns;
    qint64 m_rows = 0;
};
