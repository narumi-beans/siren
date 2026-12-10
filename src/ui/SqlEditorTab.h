#pragma once

#include "core/QueryResult.h"
#include "core/RowFormat.h"

#include <QAbstractTableModel>
#include <QWidget>

class CodeEditor;
class FindBar;
class QLabel;
class QPushButton;
class QTableView;
class WorkspaceContext;

// Read-only grid model for one query result (SPEC §6.7 resultTable).
class SqlResultModel : public QAbstractTableModel {
    Q_OBJECT
public:
    using QAbstractTableModel::QAbstractTableModel;

    void setResult(const QueryResult &result);
    void clear();
    const QueryResult &result() const { return m_result; }

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

private:
    QueryResult m_result;
};

// One query tab. Mirrors the query1Page subtree of MainWindow.ui (objectNames
// included) so that the stylesheet applies unchanged.
class SqlEditorTab : public QWidget {
    Q_OBJECT
public:
    explicit SqlEditorTab(WorkspaceContext *ctx, QWidget *parent = nullptr);

    CodeEditor *editor() const { return m_editor; }
    QTableView *resultTable() const { return m_resultTable; }
    SqlResultModel *resultModel() const { return m_model; }
    bool isRunning() const { return m_running; }

    void runAll();
    void runCurrent();
    void formatSql();
    void saveQuery();
    void exportResult();  // asks for the file
    // Writes the shown result. When only its first rows are shown, asks whether to run
    // the statement again and write every row.
    void exportResultTo(const QString &path, RowFormat format);
    void copySelection(RowFormat format = RowFormat::Tsv);
    // Open the find bar above the editor; showReplace also shows its replace row.
    void showFind();
    void showReplace();

signals:
    void finished();  // a run completed (successfully or not)

private:
    void run(const QString &sql);
    void updateCursorLabel();
    void showResultMenu(const QPoint &pos);
    void findNext();
    void findPrevious();
    void setRunning(bool running);
    void showResults(const QList<QueryResult> &results, int statementCount);
    void showOverlay(const QString &text, bool error);
    void restyleOverlay();

    WorkspaceContext *m_ctx;
    CodeEditor *m_editor;
    FindBar *m_findBar;
    QTableView *m_resultTable;
    SqlResultModel *m_model;
    QLabel *m_overlay;
    QLabel *m_info;
    QLabel *m_cursorLabel;
    QPushButton *m_runButton;
    QPushButton *m_runCurrentButton;
    QPushButton *m_formatButton;
    QPushButton *m_saveButton;
    QPushButton *m_exportButton;
    bool m_running = false;
    bool m_overlayError = false;
};
