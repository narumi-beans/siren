#pragma once

#include "ui/AppMenu.h"

#include <QMainWindow>

class DbSession;
class LeftPane;
class QAbstractButton;
class QueryStore;
class RightPane;
class SqlHighlighter;
class WorkTabs;
class WorkspaceContext;
namespace Ui { class MainWindow; }

// S4. Owns the session and routes WorkspaceContext requests between the panes.
class MainWindow : public QMainWindow, public CommandTarget {
    Q_OBJECT
public:
    // Takes ownership of an already-open session.
    explicit MainWindow(DbSession *session, QWidget *parent = nullptr);
    ~MainWindow() override;

    // Uncommitted edits in any tab, or a statement still running.
    bool hasUnsavedWork() const;

    // The Workspace commands of the menu bar; their keys live there and nowhere else.
    bool canRun(Command command) const override;
    bool isChecked(Command command) const override;
    void run(Command command) override;

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void setupToolbar();
    void setupConsole();
    void updateCenter();  // current tab → center page, status, commit/Prev
    void updateStatus();
    void updateChangeButtons();
    void commitCurrent();
    void openDatabaseDialog();
    void openSql(const QString &sql);
    void previewChanges();
    QAbstractButton *paneToggle(Command command) const;

    Ui::MainWindow *ui;
    DbSession *m_session;
    QueryStore *m_queries;
    WorkspaceContext *m_ctx;
    LeftPane *m_left;
    WorkTabs *m_work;
    RightPane *m_right;
    SqlHighlighter *m_consoleHighlighter;
};
