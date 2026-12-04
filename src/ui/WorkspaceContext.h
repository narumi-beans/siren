#pragma once

#include "core/QueryResult.h"
#include "core/QueryStore.h"
#include "db/DbSession.h"

#include <QObject>

// Shared by the controllers of one MainWindow (LeftPane, WorkTabs and its tabs, RightPane).
// Controllers never reach into each other: they emit requests here and MainWindow routes them.
class WorkspaceContext : public QObject {
    Q_OBJECT
public:
    WorkspaceContext(DbSession *session, QueryStore *queries, QObject *parent = nullptr)
        : QObject(parent), m_session(session), m_queries(queries)
    {
    }

    DbSession *session() const { return m_session; }
    QueryStore *queries() const { return m_queries; }
    QString database() const { return m_session->database(); }

signals:
    // Requests, handled by MainWindow.
    void openDatabaseRequested();                 // S4-D
    void openTableRequested(const QString &table);
    void openSqlRequested(const QString &sql);    // empty sql: focus/open an editor tab
    void showDetailsRequested();                  // open right pane on 詳細
    void tablesChanged();                         // a table was created/renamed/dropped; LeftPane reloads

    // State notifications.
    // The current center tab; empty table for a query tab or none. A table tab keeps the
    // database it was opened in, which can differ from the session's current one.
    void tableShown(const QString &database, const QString &table);
    void rowSelected(const QStringList &columns, const Row &values);
    void selectionCleared();

private:
    DbSession *m_session;
    QueryStore *m_queries;
};
