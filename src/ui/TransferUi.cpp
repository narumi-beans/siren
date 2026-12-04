#include "ui/TransferUi.h"

#include "db/DbSession.h"

#include <QCoreApplication>
#include <QFileDialog>
#include <QMessageBox>
#include <QPointer>
#include <QProgressDialog>

namespace TransferUi {

namespace {

struct Text {
    Q_DECLARE_TR_FUNCTIONS(TransferUi)
};

struct FormatInfo {
    FileFormat format;
    const char *name;
    const char *suffix;
    const char *filter;
};

constexpr FormatInfo kFormats[] = {
    {FileFormat::Csv, "CSV", ".csv", "CSV (*.csv)"},
    {FileFormat::Json, "JSON", ".json", "JSON (*.json)"},
    {FileFormat::Sql, "SQL", ".sql", "SQL (*.sql)"},
};

const FormatInfo &info(FileFormat format)
{
    for (const FormatInfo &f : kFormats)
        if (f.format == format)
            return f;
    return kFormats[0];
}

constexpr int kProgressSteps = 1000;

} // namespace

QString formatName(FileFormat format)
{
    return QLatin1String(info(format).name);
}

QString formatSuffix(FileFormat format)
{
    return QLatin1String(info(format).suffix);
}

FileFormat formatFor(const QString &path, const QString &selectedFilter, const QList<FileFormat> &formats)
{
    for (FileFormat f : formats)
        if (path.endsWith(QLatin1String(info(f).suffix), Qt::CaseInsensitive))
            return f;
    for (FileFormat f : formats)
        if (selectedFilter == QLatin1String(info(f).filter))
            return f;
    return formats.first();
}

std::optional<SaveTarget> askSaveFile(QWidget *parent, const QString &title, const QString &baseName,
                                      const QList<FileFormat> &formats)
{
    QStringList filters;
    for (FileFormat f : formats)
        filters << QLatin1String(info(f).filter);
    QString selected;
    const QString path = QFileDialog::getSaveFileName(parent, title, baseName + formatSuffix(formats.first()),
                                                      filters.join(QLatin1String(";;")), &selected);
    if (path.isEmpty())
        return std::nullopt;
    return SaveTarget{path, formatFor(path, selected, formats)};
}

void notify(QWidget *parent, bool failure, const QString &title, const QString &text)
{
    auto *box = new QMessageBox(failure ? QMessageBox::Warning : QMessageBox::Information, title, text, QMessageBox::Ok, parent);
    box->setObjectName(QStringLiteral("transferResultBox"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
}

void track(QWidget *parent, const QString &title, const QString &failureTitle, DbTask *task,
           std::function<void()> succeeded)
{
    auto *dialog = new QProgressDialog(parent);
    dialog->setObjectName(QStringLiteral("transferProgressDialog"));
    dialog->setWindowTitle(title);
    dialog->setLabelText(title);
    dialog->setCancelButtonText(Text::tr("キャンセル"));
    dialog->setWindowModality(Qt::WindowModal);
    dialog->setMinimumDuration(400);
    dialog->setAutoClose(false);
    dialog->setAutoReset(false);
    dialog->setRange(0, 0);
    dialog->setValue(0);

    QObject::connect(task, &DbTask::progress, dialog, [dialog](qint64 done, qint64 total, const QString &detail) {
        if (total > 0) {
            dialog->setRange(0, kProgressSteps);
            dialog->setValue(int(qBound(qint64(0), done * kProgressSteps / total, qint64(kProgressSteps))));
        } else {
            dialog->setRange(0, 0);
        }
        dialog->setLabelText(detail);
    });
    QObject::connect(dialog, &QProgressDialog::canceled, task, &DbTask::cancel);
    const QPointer<QWidget> owner(parent);
    QObject::connect(task, &DbTask::finished, dialog,
                     [dialog, task, owner, failureTitle, succeeded = std::move(succeeded)](const QString &error) {
                         const bool cancelled = task->isCancelled();
                         dialog->hide();
                         dialog->deleteLater();
                         if (cancelled)
                             return;
                         if (!error.isEmpty())
                             notify(owner, true, failureTitle, error);
                         else if (succeeded)
                             succeeded();
                     });
}

} // namespace TransferUi
