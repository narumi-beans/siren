#include "core/Filter.h"

#include "core/SqlText.h"

using SqlText::escapeLike;
using SqlText::literal;
using SqlText::quoteIdent;

const QList<FilterOpInfo> &filterOps()
{
    static const QList<FilterOpInfo> table = {
        {FilterOp::Eq, "=", "比較", FilterArity::One},
        {FilterOp::Ne, "<>", "比較", FilterArity::One},
        {FilterOp::Lt, "<", "比較", FilterArity::One},
        {FilterOp::Gt, ">", "比較", FilterArity::One},
        {FilterOp::Le, "<=", "比較", FilterArity::One},
        {FilterOp::Ge, ">=", "比較", FilterArity::One},
        {FilterOp::In, "IN", "一覧", FilterArity::List},
        {FilterOp::NotIn, "NOT IN", "一覧", FilterArity::List},
        {FilterOp::IsNull, "IS NULL", "NULL", FilterArity::None},
        {FilterOp::IsNotNull, "IS NOT NULL", "NULL", FilterArity::None},
        {FilterOp::Between, "BETWEEN", "範囲", FilterArity::Range},
        {FilterOp::NotBetween, "NOT BETWEEN", "範囲", FilterArity::Range},
        {FilterOp::Like, "LIKE", "パターン", FilterArity::One},
        {FilterOp::Contains, "含む", "部分一致", FilterArity::One},
        {FilterOp::NotContains, "含まない", "部分一致", FilterArity::One},
        {FilterOp::ContainsCs, "含む（大文字小文字を区別）", "部分一致", FilterArity::One},
        {FilterOp::NotContainsCs, "含まない（大文字小文字を区別）", "部分一致", FilterArity::One},
        {FilterOp::StartsWith, "前方一致", "前方・後方一致", FilterArity::One},
        {FilterOp::EndsWith, "後方一致", "前方・後方一致", FilterArity::One},
        {FilterOp::StartsWithCs, "前方一致（大文字小文字を区別）", "前方・後方一致", FilterArity::One},
        {FilterOp::EndsWithCs, "後方一致（大文字小文字を区別）", "前方・後方一致", FilterArity::One},
    };
    return table;
}

const FilterOpInfo &filterOpInfo(FilterOp op)
{
    for (const auto &info : filterOps())
        if (info.op == op)
            return info;
    return filterOps().first();
}

namespace {

QStringList splitList(const QString &value)
{
    QStringList items;
    for (const QString &part : value.split(','))
        items << part.trimmed();
    return items;
}

QString listLiteral(const QString &value)
{
    QStringList quoted;
    for (const QString &item : splitList(value))
        quoted << literal(item);
    return '(' + quoted.join(QLatin1String(", ")) + ')';
}

QString columnPredicate(const QString &column, FilterOp op, const QString &value)
{
    const QString c = quoteIdent(column);
    auto like = [&](const QString &pattern, bool negate, bool caseSensitive) {
        return c + (negate ? QLatin1String(" NOT LIKE ") : QLatin1String(" LIKE "))
               + (caseSensitive ? QLatin1String("BINARY ") : QLatin1String("")) + literal(pattern);
    };
    const QString v = escapeLike(value);
    switch (op) {
    case FilterOp::Eq: return c + " = " + literal(value);
    case FilterOp::Ne: return c + " <> " + literal(value);
    case FilterOp::Lt: return c + " < " + literal(value);
    case FilterOp::Gt: return c + " > " + literal(value);
    case FilterOp::Le: return c + " <= " + literal(value);
    case FilterOp::Ge: return c + " >= " + literal(value);
    case FilterOp::In: return c + " IN " + listLiteral(value);
    case FilterOp::NotIn: return c + " NOT IN " + listLiteral(value);
    case FilterOp::IsNull: return c + " IS NULL";
    case FilterOp::IsNotNull: return c + " IS NOT NULL";
    case FilterOp::Between:
    case FilterOp::NotBetween: {
        const QStringList range = splitList(value);
        const QString lo = range.value(0);
        const QString hi = range.value(1);
        return c + (op == FilterOp::NotBetween ? " NOT BETWEEN " : " BETWEEN ") + literal(lo) + " AND " + literal(hi);
    }
    case FilterOp::Like: return c + " LIKE " + literal(value);
    case FilterOp::Contains: return like('%' + v + '%', false, false);
    case FilterOp::NotContains: return like('%' + v + '%', true, false);
    case FilterOp::ContainsCs: return like('%' + v + '%', false, true);
    case FilterOp::NotContainsCs: return like('%' + v + '%', true, true);
    case FilterOp::StartsWith: return like(v + '%', false, false);
    case FilterOp::EndsWith: return like('%' + v, false, false);
    case FilterOp::StartsWithCs: return like(v + '%', false, true);
    case FilterOp::EndsWithCs: return like('%' + v, false, true);
    }
    return {};
}

} // namespace

namespace FilterSql {

QString predicate(const FilterCondition &condition, const QStringList &allColumns)
{
    switch (condition.target) {
    case FilterTarget::RawSql:
        return condition.value.trimmed().isEmpty() ? QString() : '(' + condition.value.trimmed() + ')';
    case FilterTarget::Column:
        return condition.column.isEmpty() ? QString() : columnPredicate(condition.column, condition.op, condition.value);
    case FilterTarget::AnyColumn: {
        QStringList parts;
        for (const QString &column : allColumns)
            parts << columnPredicate(column, condition.op, condition.value);
        return parts.isEmpty() ? QString() : '(' + parts.join(QLatin1String(" OR ")) + ')';
    }
    }
    return {};
}

QString whereClause(const QList<FilterCondition> &conditions, const QStringList &allColumns)
{
    QStringList parts;
    for (const FilterCondition &c : conditions) {
        if (!c.enabled)
            continue;
        const QString p = predicate(c, allColumns);
        if (!p.isEmpty())
            parts << p;
    }
    return parts.join(QLatin1String(" AND "));
}

QString select(const SelectSpec &spec)
{
    QString sql = QStringLiteral("SELECT * FROM ") + SqlText::qualified(spec.database, spec.table);
    if (!spec.where.isEmpty())
        sql += QStringLiteral(" WHERE ") + spec.where;
    if (!spec.orderBy.isEmpty()) {
        sql += QStringLiteral(" ORDER BY ") + quoteIdent(spec.orderBy);
        if (spec.descending)
            sql += QStringLiteral(" DESC");
        if (!spec.thenBy.isEmpty() && spec.thenBy != spec.orderBy)
            sql += QStringLiteral(", ") + quoteIdent(spec.thenBy);
    }
    sql += QStringLiteral(" LIMIT %1 OFFSET %2;").arg(spec.limit).arg(spec.offset);
    return sql;
}

QString count(const SelectSpec &spec)
{
    QString sql = QStringLiteral("SELECT COUNT(*) FROM ") + SqlText::qualified(spec.database, spec.table);
    if (!spec.where.isEmpty())
        sql += QStringLiteral(" WHERE ") + spec.where;
    return sql + ';';
}

} // namespace FilterSql
