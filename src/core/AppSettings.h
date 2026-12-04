#pragma once

#include <QString>

// User preferences kept in QSettings. Every preference of the application is listed here.
namespace AppSettings {

// UI language code as in Translations::languages(); empty means "follow the system".
QString language();
void setLanguage(const QString &code);

bool darkTheme();
void setDarkTheme(bool dark);

// Upper bound on the rows a query tab keeps in memory; the rest of the result is discarded.
constexpr int kDefaultResultRowLimit = 10000;
constexpr int kMinResultRowLimit = 1000;
constexpr int kMaxResultRowLimit = 1000000;
int resultRowLimit();
void setResultRowLimit(int rows);

// Passwords go to the OS credential store instead of connections.json.
bool useKeychain();
void setUseKeychain(bool on);

}  // namespace AppSettings
