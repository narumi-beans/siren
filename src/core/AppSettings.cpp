#include "core/AppSettings.h"

#include <QSettings>

namespace AppSettings {

QString language()
{
    return QSettings().value(QStringLiteral("language")).toString();
}

void setLanguage(const QString &code)
{
    QSettings().setValue(QStringLiteral("language"), code);
}

bool darkTheme()
{
    return QSettings().value(QStringLiteral("theme"), QStringLiteral("dark")).toString() != QLatin1String("light");
}

void setDarkTheme(bool dark)
{
    QSettings().setValue(QStringLiteral("theme"), dark ? QStringLiteral("dark") : QStringLiteral("light"));
}

int resultRowLimit()
{
    const int rows = QSettings().value(QStringLiteral("resultRowLimit"), kDefaultResultRowLimit).toInt();
    return rows > 0 ? qBound(kMinResultRowLimit, rows, kMaxResultRowLimit) : kDefaultResultRowLimit;
}

void setResultRowLimit(int rows)
{
    QSettings().setValue(QStringLiteral("resultRowLimit"), qBound(kMinResultRowLimit, rows, kMaxResultRowLimit));
}

bool useKeychain()
{
    return QSettings().value(QStringLiteral("useKeychain"), false).toBool();
}

void setUseKeychain(bool on)
{
    QSettings().setValue(QStringLiteral("useKeychain"), on);
}

}  // namespace AppSettings
