#include "ui/SqlEditorTab.h"

#include "core/AppSettings.h"
#include "core/RowFormat.h"
#include "core/SqlText.h"
#include "db/DataTransfer.h"
#include "ui/CodeEditor.h"
#include "ui/EditCommands.h"
#include "ui/FindBar.h"
#include "ui/SchemaCache.h"
#include "ui/SqlCompleter.h"
#include "ui/Theme.h"
#include "ui/TransferUi.h"
#include "ui/WorkspaceContext.h"

#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QShortcut>
#include <QSplitter>
#include <QTableView>
#include <QTextDocumentFragment>
#include <QVBoxLayout>
#include <algorithm>

namespace {

constexpr int kMaxCellChars = 500;

QPushButton *makeButton(const QString &name, const QString &text, QWidget *parent)
{
    auto *b = new QPushButton(text, parent);
    b->setObjectName(name);
    b->setAutoDefault(false);
    return b;
}

QIcon runIcon()
{
    // The run button is a primary (highlight-filled) button, so its glyph is white
    // when enabled; the theme engine renders QIcon::Selected in white.
    const QIcon themed = Theme::icon(QStringLiteral("play"));
    QIcon icon;
    for (qreal dpr : {1.0, 2.0}) {
        icon.addPixmap(themed.pixmap(QSize(10, 10), dpr, QIcon::Selected), QIcon::Normal);
        icon.addPixmap(themed.pixmap(QSize(10, 10), dpr, QIcon::Disabled), QIcon::Disabled);
    }
    return icon;
}

} // namespace

void SqlResultModel::setResult(const QueryResult &result)
{
    beginResetModel();
    m_result = result;
    endResetModel();
}

void SqlResultModel::clear()
{
    setResult({});
}

int SqlResultModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_result.rows.size());
}

int SqlResultModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_result.columns.size());
}

QVariant SqlResultModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return {};
    const QVariant cell = m_result.rows.at(index.row()).value(index.column());
    const QString placeholder = RowFormatter::placeholder(cell);
    const bool isPlaceholder = !placeholder.isEmpty();
    switch (role) {
    case Qt::DisplayRole: {
        if (isPlaceholder)
            return placeholder;
        QString text = RowFormatter::displayText(cell);
        if (text.size() > kMaxCellChars)
            text = text.left(kMaxCellChars) + QChar(0x2026);
        text.replace(QLatin1Char('\n'), QChar(0x21B5));
        return text;
    }
    case Qt::ToolTipRole:
        return isPlaceholder ? QVariant() : QVariant(RowFormatter::displayText(cell).left(4000));
    case Qt::ForegroundRole:
        return isPlaceholder ? QVariant(Theme::instance().tokens().gutter) : QVariant();
    case Qt::FontRole:
        if (isPlaceholder) {
            QFont f = Theme::monoFont(12);
            f.setItalic(true);
            return f;
        }
        return {};
    case Qt::TextAlignmentRole:
        if (m_result.columns.value(index.column()).numeric && !isPlaceholder)
            return QVariant(Qt::AlignRight | Qt::AlignVCenter);
        return QVariant(Qt::AlignLeft | Qt::AlignVCenter);
    default:
        return {};
    }
}

QVariant SqlResultModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole)
        return {};
    if (orientation == Qt::Vertical)
        return section + 1;
    return m_result.columns.value(section).name;
}

SqlEditorTab::SqlEditorTab(WorkspaceContext *ctx, QWidget *parent) : QWidget(parent), m_ctx(ctx)
{
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(0);
    layout->setContentsMargins(0, 0, 0, 0);

    auto *toolbar = new QFrame(this);
    toolbar->setObjectName(QStringLiteral("sqlToolbar"));
    toolbar->setFrameShape(QFrame::NoFrame);
    toolbar->setProperty("role", QStringLiteral("paneHeader"));
    auto *toolbarLayout = new QHBoxLayout(toolbar);
    toolbarLayout->setSpacing(6);
    toolbarLayout->setContentsMargins(8, 5, 8, 5);
    m_runButton = makeButton(QStringLiteral("runButton"), tr("実行"), toolbar);
    m_runButton->setProperty("primary", true);
    m_runButton->setIcon(runIcon());
    m_runButton->setIconSize(QSize(10, 10));
    const QKeySequence runAllKey(Qt::CTRL | Qt::SHIFT | Qt::Key_Return);
    const QKeySequence runCurrentKey(Qt::CTRL | Qt::Key_Return);
    m_runButton->setToolTip(tr("すべて実行（%1）").arg(runAllKey.toString(QKeySequence::NativeText)));
    m_runCurrentButton = makeButton(QStringLiteral("runCurrentButton"), tr("カーソル位置の文を実行"), toolbar);
    m_runCurrentButton->setToolTip(
        tr("カーソル位置の文を実行（%1）").arg(runCurrentKey.toString(QKeySequence::NativeText)));
    m_formatButton = makeButton(QStringLiteral("formatButton"), tr("整形"), toolbar);
    m_saveButton = makeButton(QStringLiteral("saveQueryButton"), tr("保存…"), toolbar);
    toolbarLayout->addWidget(m_runButton);
    toolbarLayout->addWidget(m_runCurrentButton);
    toolbarLayout->addWidget(m_formatButton);
    toolbarLayout->addStretch(1);
    toolbarLayout->addWidget(m_saveButton);
    layout->addWidget(toolbar);

    auto *splitter = new QSplitter(Qt::Vertical, this);
    splitter->setObjectName(QStringLiteral("sqlSplitter"));
    splitter->setChildrenCollapsible(false);
    m_editor = new CodeEditor(splitter);
    m_editor->setCompleter(new SqlCompleter(m_editor, m_ctx));
    m_findBar = new FindBar(m_editor, this);
    layout->addWidget(m_findBar);
    m_resultTable = new QTableView(splitter);
    m_resultTable->setObjectName(QStringLiteral("resultTable"));
    m_resultTable->setAlternatingRowColors(true);
    m_resultTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_resultTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_resultTable->setFont(Theme::monoFont(12));
    m_resultTable->setWordWrap(false);
    m_resultTable->verticalHeader()->setDefaultSectionSize(24);
    m_resultTable->verticalHeader()->setDefaultAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_resultTable->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_resultTable->horizontalHeader()->setMinimumSectionSize(48);
    m_model = new SqlResultModel(this);
    m_resultTable->setModel(m_model);
    m_resultTable->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_resultTable, &QWidget::customContextMenuRequested, this, &SqlEditorTab::showResultMenu);
    splitter->addWidget(m_editor);
    splitter->addWidget(m_resultTable);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({200, 400});
    layout->addWidget(splitter, 1);

    // Hint / message / error shown centered over the (empty) result grid.
    auto *overlayLayout = new QVBoxLayout(m_resultTable->viewport());
    overlayLayout->setContentsMargins(16, 16, 16, 16);
    m_overlay = new QLabel(m_resultTable->viewport());
    m_overlay->setObjectName(QStringLiteral("resultMessageLabel"));
    m_overlay->setProperty("role", QStringLiteral("empty"));
    m_overlay->setAlignment(Qt::AlignCenter);
    m_overlay->setWordWrap(true);
    m_overlay->setTextInteractionFlags(Qt::TextSelectableByMouse);
    overlayLayout->addWidget(m_overlay);

    auto *footer = new QFrame(this);
    footer->setObjectName(QStringLiteral("resultFooter"));
    footer->setFrameShape(QFrame::NoFrame);
    footer->setProperty("role", QStringLiteral("paneFooter"));
    auto *footerLayout = new QHBoxLayout(footer);
    footerLayout->setSpacing(12);
    footerLayout->setContentsMargins(10, 4, 10, 4);
    m_info = new QLabel(footer);
    m_info->setObjectName(QStringLiteral("resultInfoLabel"));
    m_info->setProperty("role", QStringLiteral("hint"));
    m_exportButton = makeButton(QStringLiteral("exportButton"), tr("エクスポート…"), footer);
    m_exportButton->setEnabled(false);
    footerLayout->addWidget(m_info);
    footerLayout->addStretch(1);
    m_cursorLabel = new QLabel(footer);
    m_cursorLabel->setObjectName(QStringLiteral("cursorPositionLabel"));
    m_cursorLabel->setProperty("role", QStringLiteral("hint"));
    footerLayout->addWidget(m_cursorLabel);
    footerLayout->addWidget(m_exportButton);
    layout->addWidget(footer);

    connect(m_runButton, &QPushButton::clicked, this, &SqlEditorTab::runAll);
    connect(m_runCurrentButton, &QPushButton::clicked, this, &SqlEditorTab::runCurrent);
    connect(m_formatButton, &QPushButton::clicked, this, &SqlEditorTab::formatSql);
    connect(m_saveButton, &QPushButton::clicked, this, &SqlEditorTab::saveQuery);
    connect(m_exportButton, &QPushButton::clicked, this, &SqlEditorTab::exportResult);
    connect(m_editor, &QPlainTextEdit::cursorPositionChanged, this, &SqlEditorTab::updateCursorLabel);
    updateCursorLabel();

    // The 編集 menu owns the Copy key and sends it here while the result grid has the focus.
    auto *copy = new QAction(this);
    connect(copy, &QAction::triggered, this, [this] { copySelection(); });
    EditCommands::provide(m_resultTable, EditCommands::Op::Copy, copy);
    // Scoped to this tab: a table tab binds Ctrl+F to its own row filter.
    auto bind = [this](const QKeySequence &key, auto slot) {
        auto *shortcut = new QShortcut(key, this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
        connect(shortcut, &QShortcut::activated, this, slot);
    };
    for (Qt::Key enter : {Qt::Key_Return, Qt::Key_Enter}) {
        bind(QKeySequence(Qt::CTRL | enter), &SqlEditorTab::runCurrent);
        bind(QKeySequence(Qt::CTRL | Qt::SHIFT | enter), &SqlEditorTab::runAll);
    }
    bind(QKeySequence(Qt::CTRL | Qt::Key_F), &SqlEditorTab::showFind);
#ifdef Q_OS_MACOS
    bind(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_F), &SqlEditorTab::showReplace);
#else
    bind(QKeySequence(Qt::CTRL | Qt::Key_H), &SqlEditorTab::showReplace);
#endif
    for (const QKeySequence &key : {QKeySequence(Qt::Key_F3), QKeySequence(Qt::CTRL | Qt::Key_G)})
        bind(key, &SqlEditorTab::findNext);
    for (const QKeySequence &key : {QKeySequence(Qt::SHIFT | Qt::Key_F3), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_G)})
        bind(key, &SqlEditorTab::findPrevious);

    connect(&Theme::instance(), &Theme::changed, this, [this] {
        m_runButton->setIcon(runIcon());
        restyleOverlay();
    });

    showOverlay(tr("「実行」を押すと結果がここに表示されます"), false);
    m_info->clear();
}

void SqlEditorTab::showFind()
{
    m_findBar->open(false);
}

void SqlEditorTab::showReplace()
{
    m_findBar->open(true);
}

void SqlEditorTab::findNext()
{
    if (m_findBar->isVisible())
        m_findBar->findNext();
    else
        showFind();
}

void SqlEditorTab::findPrevious()
{
    if (m_findBar->isVisible())
        m_findBar->findPrevious();
    else
        showFind();
}

void SqlEditorTab::runAll()
{
    run(m_editor->toPlainText());
}

void SqlEditorTab::runCurrent()
{
    const QTextCursor cursor = m_editor->textCursor();
    if (cursor.hasSelection()) {
        // QTextCursor uses U+2029 between paragraphs.
        run(cursor.selectedText().replace(QChar::ParagraphSeparator, QLatin1Char('\n')));
        return;
    }
    run(SqlText::statementAt(m_editor->toPlainText(), cursor.position()).text);
}

void SqlEditorTab::run(const QString &sql)
{
    if (m_running)
        return;
    const QList<SqlText::Statement> statements = SqlText::splitStatements(sql);
    if (statements.isEmpty())
        return;
    QStringList list;
    for (const auto &s : statements)
        list << s.text;
    m_ctx->queries()->addHistory({QDateTime::currentDateTime(), sql.trimmed()});
    setRunning(true);
    m_info->setText(tr("実行中…"));
    const int count = int(list.size());
    m_ctx->session()->execBatch(
        list, false, this,
        [this, count, list](const QList<QueryResult> &results) {
            // DDL run from here changes what completion should offer.
            if (std::any_of(list.begin(), list.end(), SqlText::changesSchema))
                SchemaCache::of(m_ctx)->refresh();
            setRunning(false);
            showResults(results, count);
            emit finished();
        },
        AppSettings::resultRowLimit());
}

void SqlEditorTab::setRunning(bool running)
{
    m_running = running;
    m_runButton->setEnabled(!running);
    m_runCurrentButton->setEnabled(!running);
}

void SqlEditorTab::showResults(const QList<QueryResult> &results, int statementCount)
{
    qint64 elapsed = 0;
    for (const auto &r : results)
        elapsed += r.elapsedMs;
    m_overlayError = false;
    restyleOverlay();

    if (results.isEmpty())
        return;
    const QueryResult &last = results.last();
    if (!last.ok()) {
        m_model->clear();
        m_exportButton->setEnabled(false);
        QString message = last.errorCode ? QStringLiteral("ERROR %1: %2").arg(last.errorCode).arg(last.error) : last.error;
        if (statementCount > 1)
            message = tr("%1 文目でエラーが発生しました").arg(results.size()) + QStringLiteral("\n") + message;
        showOverlay(message, true);
        m_info->setText(tr("エラー　%1 ms").arg(elapsed));
        return;
    }

    auto withResultSet = std::find_if(results.rbegin(), results.rend(), [](const QueryResult &r) { return r.hasResultSet; });
    if (withResultSet != results.rend()) {
        m_model->setResult(*withResultSet);
        m_overlay->hide();
        m_exportButton->setEnabled(true);
        m_resultTable->resizeColumnsToContents();
        for (int c = 0; c < m_model->columnCount(); ++c)
            m_resultTable->setColumnWidth(c, qMin(m_resultTable->columnWidth(c) + 8, 360));
        m_info->setText(withResultSet->truncated
                            ? tr("先頭 %L1 行を表示しています（結果はそれより多くあります）　%2 ms")
                                  .arg(withResultSet->rows.size())
                                  .arg(elapsed)
                            : tr("%1 行　%2 ms").arg(withResultSet->rows.size()).arg(elapsed));
        return;
    }

    m_model->clear();
    m_exportButton->setEnabled(false);
    const QString affected = tr("%1 行に影響しました").arg(last.affectedRows);
    showOverlay(affected, false);
    m_info->setText(tr("%1　%2 ms").arg(affected).arg(elapsed));
}

void SqlEditorTab::showOverlay(const QString &text, bool error)
{
    m_overlayError = error;
    m_overlay->setText(text);
    m_overlay->show();
    restyleOverlay();
}

void SqlEditorTab::restyleOverlay()
{
    const QString color = m_overlayError
                              ? QStringLiteral("color: %1;").arg(Theme::instance().tokens().danger.name())
                              : QString();
    m_overlay->setStyleSheet(QStringLiteral("background: transparent;") + color);
    m_info->setStyleSheet(color);
}

void SqlEditorTab::formatSql()
{
    QTextCursor cursor = m_editor->textCursor();
    const QString source = cursor.hasSelection() ? cursor.selection().toPlainText() : m_editor->toPlainText();
    if (source.trimmed().isEmpty())
        return;
    const QString formatted = SqlText::format(source);
    if (formatted != source)
        m_editor->replaceSelectionOrAll(formatted);
}

void SqlEditorTab::saveQuery()
{
    const QString sql = m_editor->toPlainText().trimmed();
    if (sql.isEmpty())
        return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("クエリを保存"), tr("名前"), QLineEdit::Normal, {}, &ok).trimmed();
    if (!ok || name.isEmpty())
        return;
    m_ctx->queries()->saveQuery({name, sql});
}

void SqlEditorTab::exportResult()
{
    if (!m_model->result().hasResultSet)
        return;
    const auto target = TransferUi::askSaveFile(this, tr("結果をエクスポート"), QStringLiteral("result"),
                                                {TransferUi::FileFormat::Csv, TransferUi::FileFormat::Json});
    if (target)
        exportResultTo(target->path, target->format == TransferUi::FileFormat::Json ? RowFormat::Json : RowFormat::Csv);
}

void SqlEditorTab::exportResultTo(const QString &path, RowFormat format)
{
    const QueryResult &result = m_model->result();
    if (!result.hasResultSet)
        return;
    if (result.truncated) {
        QMessageBox box(QMessageBox::Question, tr("結果をエクスポート"),
                        tr("表示しているのは結果の先頭 %L1 行だけです。\n"
                           "すべての行を書き出すには、次の文をもう一度実行します。")
                            .arg(result.rows.size()),
                        QMessageBox::Cancel, this);
        box.setObjectName(QStringLiteral("exportTruncatedBox"));
        box.setInformativeText(result.sql.size() > 300 ? result.sql.left(300) + QChar(0x2026) : result.sql);
        QPushButton *all = box.addButton(tr("再実行してすべて書き出す"), QMessageBox::AcceptRole);
        all->setObjectName(QStringLiteral("exportAllButton"));
        QPushButton *shown = box.addButton(tr("表示中の行だけ書き出す"), QMessageBox::ActionRole);
        shown->setObjectName(QStringLiteral("exportShownButton"));
        box.setDefaultButton(all);
        box.exec();
        if (box.clickedButton() == all) {
            const QList<DataTransfer::RowExport> items{{tr("結果"), result.sql, path}};
            DbTask *task = m_ctx->session()->runTask(
                [format, items](MySqlClient &client, DbTask &t) { return DataTransfer::exportRows(client, t, format, items); });
            TransferUi::track(this, tr("結果をエクスポート"), tr("エクスポートできません"), task);
            return;
        }
        if (box.clickedButton() != shown)
            return;
    }
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        RowWriter writer(format, &file);
        writer.begin(result.columnNames());
        for (const Row &row : result.rows)
            writer.row(row);
        writer.end();
    }
    if (file.error() != QFileDevice::NoError || !file.commit())
        QMessageBox::warning(this, tr("エクスポートできません"), file.errorString());
}

void SqlEditorTab::updateCursorLabel()
{
    const QTextCursor cursor = m_editor->textCursor();
    m_cursorLabel->setText(tr("行 %1, 列 %2").arg(cursor.blockNumber() + 1).arg(cursor.positionInBlock() + 1));
}

void SqlEditorTab::showResultMenu(const QPoint &pos)
{
    if (!m_model->result().hasResultSet)
        return;
    const bool selected = m_resultTable->selectionModel()->hasSelection();
    QMenu menu(m_resultTable);
    menu.addAction(tr("コピー"), this, [this] { copySelection(); })->setEnabled(selected);
    menu.addAction(tr("列名付きでコピー"), this, [this] { copySelection(RowFormat::TsvWithHeader); })
        ->setEnabled(selected);
    QMenu *formats = menu.addMenu(tr("形式を指定してコピー"));
    formats->setEnabled(selected);
    const QList<QPair<QString, RowFormat>> formatItems = {
        {tr("CSV"), RowFormat::Csv},
        {tr("JSON"), RowFormat::Json},
        {tr("Markdown 表"), RowFormat::Markdown},
        {tr("INSERT 文"), RowFormat::Insert},
    };
    for (const auto &item : formatItems) {
        const RowFormat format = item.second;
        QAction *action = formats->addAction(item.first, this, [this, format] { copySelection(format); });
        // An INSERT needs a table to name.
        if (format == RowFormat::Insert)
            action->setEnabled(!m_model->result().sourceTable().isEmpty());
    }
    menu.exec(m_resultTable->viewport()->mapToGlobal(pos));
}

void SqlEditorTab::copySelection(RowFormat format)
{
    const QModelIndexList selected = m_resultTable->selectionModel()->selectedIndexes();
    if (selected.isEmpty())
        return;
    QList<int> rows, cols;
    for (const QModelIndex &i : selected) {
        if (!rows.contains(i.row()))
            rows << i.row();
        if (!cols.contains(i.column()))
            cols << i.column();
    }
    std::sort(rows.begin(), rows.end());
    std::sort(cols.begin(), cols.end());
    const QueryResult &result = m_model->result();
    QStringList names;
    for (int c : cols)
        names << result.columns.value(c).name;
    QList<Row> out;
    for (int r : rows) {
        Row row;
        for (int c : cols)
            row << result.rows.value(r).value(c);
        out << row;
    }
    QApplication::clipboard()->setText(RowFormatter::format(format, names, out, {{}, result.sourceTable()}));
}
