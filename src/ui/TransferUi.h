#pragma once

#include <QList>
#include <QString>
#include <functional>
#include <optional>

class DbTask;
class QWidget;

// What the export and import actions of the panes share: the file formats on offer
// and the progress dialog of a running DbTask.
namespace TransferUi {

enum class FileFormat { Csv, Json, Sql };

QString formatName(FileFormat format);    // "CSV"
QString formatSuffix(FileFormat format);  // ".csv"

struct SaveTarget {
    QString path;
    FileFormat format;
};

// The format of a chosen file: its suffix decides, then the dialog's selected filter.
FileFormat formatFor(const QString &path, const QString &selectedFilter, const QList<FileFormat> &formats);

// Save dialog offering `formats` (the first is the default); nullopt when cancelled.
std::optional<SaveTarget> askSaveFile(QWidget *parent, const QString &title, const QString &baseName,
                                      const QList<FileFormat> &formats);

// A message box that does not block the caller (window-modal, deletes itself).
void notify(QWidget *parent, bool failure, const QString &title, const QString &text);

// Shows a cancellable progress dialog until the task finishes. A failure is reported
// in a message box titled `failureTitle`; `succeeded` runs when the task ended without
// error and was not cancelled.
void track(QWidget *parent, const QString &title, const QString &failureTitle, DbTask *task,
           std::function<void()> succeeded = {});

} // namespace TransferUi
