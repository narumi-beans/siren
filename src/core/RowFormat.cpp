#include "core/RowFormat.h"

#include "core/SqlText.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace RowFormatter {

namespace {

QString csvField(const QVariant &cell)
{
    if (!cell.isValid() || cell.isNull())
        return {};
    QString s = displayText(cell);
    if (s.contains(',') || s.contains('"') || s.contains('\n') || s.contains('\r')) {
        s.replace('"', QLatin1String("\"\""));
        s = '"' + s + '"';
    }
    return s;
}

template <typename Cells>
QString csvLine(const Cells &cells)
{
    QStringList fields;
    for (const auto &c : cells)
        fields << csvField(c);
    return fields.join(',');
}

QString tsvField(const QVariant &cell)
{
    QString s = displayText(cell);
    s.replace('\t', ' ');
    s.replace('\n', ' ');
    return s;
}

QString mdField(const QVariant &cell)
{
    QString s = displayText(cell);
    s.replace('|', QLatin1String("\\|"));
    s.replace('\n', QLatin1String("<br>"));
    return s;
}

QJsonValue jsonValue(const QVariant &cell)
{
    if (!cell.isValid() || cell.isNull())
        return QJsonValue::Null;
    return displayText(cell);
}

QJsonObject jsonObject(const QStringList &columns, const Row &row)
{
    QJsonObject o;
    for (int i = 0; i < columns.size(); ++i)
        o.insert(columns[i], jsonValue(row.value(i)));
    return o;
}

QString keyPredicate(const QStringList &columns, const Row &row, const QStringList &keyColumns)
{
    const QStringList &keys = keyColumns.isEmpty() ? columns : keyColumns;
    QStringList parts;
    for (const QString &k : keys) {
        const int i = columns.indexOf(k);
        if (i < 0)
            continue;
        const QVariant v = row.value(i);
        parts << SqlText::quoteIdent(k) + ((!v.isValid() || v.isNull()) ? QStringLiteral(" IS NULL")
                                                                        : QStringLiteral(" = ") + SqlText::literal(v));
    }
    return parts.join(QLatin1String(" AND "));
}

} // namespace

QString displayText(const QVariant &cell)
{
    if (!cell.isValid() || cell.isNull())
        return QStringLiteral("NULL");
    if (cell.typeId() == QMetaType::QByteArray)
        return QStringLiteral("0x") + QString::fromLatin1(cell.toByteArray().toHex()).toUpper();
    return cell.toString();
}

QString placeholder(const QVariant &cell)
{
    if (!cell.isValid() || cell.isNull())
        return QStringLiteral("NULL");
    if (cell.typeId() != QMetaType::QByteArray && cell.toString().isEmpty())
        return QStringLiteral("EMPTY");
    return {};
}

QString format(RowFormat fmt, const QStringList &columns, const QList<Row> &rows, const TableRef &table,
               const QStringList &keyColumns)
{
    QStringList lines;
    const QString target = SqlText::qualified(table.database, table.table.isEmpty() ? QStringLiteral("table") : table.table);
    switch (fmt) {
    case RowFormat::TsvWithHeader:
        lines << columns.join('\t');
        [[fallthrough]];
    case RowFormat::Tsv:
        for (const Row &row : rows) {
            QStringList f;
            for (const QVariant &c : row)
                f << tsvField(c);
            lines << f.join('\t');
        }
        break;
    case RowFormat::Csv:
        lines << csvLine(columns);
        for (const Row &row : rows)
            lines << csvLine(row);
        break;
    case RowFormat::Json: {
        QJsonArray array;
        for (const Row &row : rows)
            array << jsonObject(columns, row);
        return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Indented)).trimmed();
    }
    case RowFormat::Markdown: {
        QStringList header, rule;
        for (const QString &c : columns) {
            header << mdField(c);
            rule << QStringLiteral("---");
        }
        lines << "| " + header.join(" | ") + " |";
        lines << "| " + rule.join(" | ") + " |";
        for (const Row &row : rows) {
            QStringList f;
            for (const QVariant &c : row)
                f << mdField(c);
            lines << "| " + f.join(" | ") + " |";
        }
        break;
    }
    case RowFormat::Insert: {
        QStringList cols;
        for (const QString &c : columns)
            cols << SqlText::quoteIdent(c);
        for (const Row &row : rows) {
            QStringList vals;
            for (const QVariant &c : row)
                vals << SqlText::literal(c);
            lines << QStringLiteral("INSERT INTO %1 (%2) VALUES (%3);").arg(target, cols.join(", "), vals.join(", "));
        }
        break;
    }
    case RowFormat::Update:
        for (const Row &row : rows) {
            QStringList sets;
            for (int i = 0; i < columns.size(); ++i)
                if (!keyColumns.contains(columns[i]))
                    sets << SqlText::quoteIdent(columns[i]) + " = " + SqlText::literal(row.value(i));
            lines << QStringLiteral("UPDATE %1 SET %2 WHERE %3;")
                         .arg(target, sets.join(", "), keyPredicate(columns, row, keyColumns));
        }
        break;
    }
    return lines.join('\n');
}

} // namespace RowFormatter

RowWriter::RowWriter(RowFormat format, QIODevice *out) : m_format(format), m_out(out)
{
    Q_ASSERT(format == RowFormat::Csv || format == RowFormat::Json);
}

void RowWriter::begin(const QStringList &columns)
{
    m_columns = columns;
    m_out->write(m_format == RowFormat::Json ? QByteArray("[") : RowFormatter::csvLine(columns).toUtf8());
}

void RowWriter::row(const Row &row)
{
    if (m_format == RowFormat::Csv) {
        m_out->write("\n");
        m_out->write(RowFormatter::csvLine(row).toUtf8());
    } else {
        // One element of QJsonDocument's indented array: the object's own lines, one level in.
        QByteArray object = QJsonDocument(RowFormatter::jsonObject(m_columns, row)).toJson(QJsonDocument::Indented);
        object.chop(1);
        object.replace("\n", "\n    ");
        m_out->write(m_rows == 0 ? "\n    " : ",\n    ");
        m_out->write(object);
    }
    ++m_rows;
}

void RowWriter::end()
{
    m_out->write(m_format == RowFormat::Json ? "\n]\n" : "\n");
}
