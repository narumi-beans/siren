// The application shell: menu bar, edit commands, About, licences and settings.
// SIREN_TEST_MYSQL=host:port:user:password (the workspace tests are skipped when unset).
// SIREN_E2E_SHOTS=<dir> additionally saves screenshots there.
#include "core/AppSettings.h"
#include "core/ConnectionStore.h"
#include "db/DbSession.h"
#include "ui/AboutDialog.h"
#include "ui/AppMenu.h"
#include "ui/CodeEditor.h"
#include "ui/ConnectionDialogs.h"
#include "ui/EditCommands.h"
#include "ui/Launcher.h"
#include "ui/MainWindow.h"
#include "ui/SettingsDialog.h"
#include "ui/SqlEditorTab.h"
#include "ui/TableTab.h"
#include "ui/Theme.h"
#include "ui/WorkTabs.h"
#include "ui/WorkspaceContext.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QFile>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>
#include <QtTest>

namespace {

template <typename T>
T *child(QWidget *root, const char *name)
{
    T *w = root->findChild<T *>(QString::fromLatin1(name));
    if (!w)
        qFatal("missing widget %s", name);
    return w;
}

QStringList menuTitles(const QMenuBar *bar)
{
    QStringList titles;
    for (const QAction *action : bar->actions())
        titles << action->text();
    return titles;
}

QMenu *menu(const QMenuBar *bar, const QString &title)
{
    for (const QAction *action : bar->actions())
        if (action->text() == title)
            return action->menu();
    return nullptr;
}

// Every key bound below `window` by something other than its menu bar, with the binder's name.
QMultiHash<QKeySequence, QString> foreignBindings(QWidget *window, const QMenuBar *bar)
{
    QMultiHash<QKeySequence, QString> bindings;
    for (const QShortcut *shortcut : window->findChildren<QShortcut *>())
        if (shortcut->isEnabled())
            bindings.insert(shortcut->key(), QStringLiteral("QShortcut in %1").arg(shortcut->parent()->objectName()));
    for (const QAction *action : window->findChildren<QAction *>()) {
        if (bar->isAncestorOf(qobject_cast<QWidget *>(action->parent())) || action->parent() == bar)
            continue;
        for (const QKeySequence &key : action->shortcuts())
            bindings.insert(key, QStringLiteral("QAction \"%1\"").arg(action->text()));
    }
    return bindings;
}

// Answers the next modal message box and reports its text.
void answerNextMessageBox(QObject *context, QString *text)
{
    QTimer::singleShot(0, context, [text] {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box)
            return;
        *text = box->text();
        box->accept();
    });
}

// Right-clicks `pos` of `widget` and returns the items of the popup menu it raises, "(off)" marking a
// disabled one, then triggers the item named by `choose` ("submenu/item" for a submenu). No popup: empty list.
QStringList rightClick(QWidget *widget, const QPoint &pos, const QString &choose = {})
{
    QStringList items;
    QTimer::singleShot(0, widget, [&] {
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        if (!menu)
            return;
        for (const QAction *a : menu->actions())
            if (!a->isSeparator())
                items << a->text() + (a->isEnabled() ? QString() : QString(" (off)"));
        QAction *target = nullptr;
        QMenu *level = menu;
        for (const QString &part : choose.split('/', Qt::SkipEmptyParts)) {
            target = nullptr;
            for (QAction *a : level->actions())
                if (a->text() == part)
                    target = a;
            QVERIFY2(target, qPrintable(part));
            level = target->menu();
        }
        if (target)
            target->trigger();
        menu->close();
    });
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, widget->mapToGlobal(pos));
    QApplication::sendEvent(widget, &event);
    QTest::qWait(0);
    return items;
}

// A stand-in for a widget such as TableTab: its own undo, offered through invokable slots.
class UndoHost : public QWidget {
    Q_OBJECT
public:
    using QWidget::QWidget;
    int undone = 0;
    bool available = true;
public slots:
    void undo() { ++undone; }
    bool canUndo() const { return available; }
};

}  // namespace

class TestShell : public QObject {
    Q_OBJECT
private:
    QStringList m_server;
    QTemporaryDir m_dir;
    DbSession *m_session = nullptr;
    MainWindow *m_window = nullptr;
    WorkspaceContext *m_ctx = nullptr;
    QTabWidget *m_tabs = nullptr;

    void shot(QWidget *w, const QString &name)
    {
        const QString dir = qEnvironmentVariable("SIREN_E2E_SHOTS");
        if (dir.isEmpty())
            return;
        QTest::qWait(100);
        w->grab().save(dir + '/' + name + ".png");
    }

    // A menu is grabbed without popping it up, which would take the keyboard from the next test.
    void shotMenu(QMenu *menu, const QString &name)
    {
        menu->ensurePolished();
        menu->resize(menu->sizeHint());
        shot(menu, name);
    }

    QAction *action(Command command) const { return AppMenu::instance().action(m_window, command); }

    void activate(QWidget *window)
    {
        window->show();
        window->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(window));
    }

    void execOk(const QString &sql)
    {
        QueryResult done;
        m_session->exec(sql, this, [&](const QueryResult &r) { done = r; });
        QTRY_VERIFY_WITH_TIMEOUT(done.ok() && !m_session->isBusy(), 15000);
    }

    static void clickHeader(QHeaderView *header, int section)
    {
        QTest::mouseClick(header->viewport(), Qt::LeftButton, {},
                          QPoint(header->sectionViewportPosition(section) + 5, header->height() / 2));
    }

    TableTab *openItems()
    {
        emit m_ctx->openTableRequested("items");
        auto *tab = qobject_cast<TableTab *>(m_tabs->currentWidget());
        if (tab && QTest::qWaitFor([&] { return child<QTableView>(tab, "dataTable")->model()->rowCount() == 3; }, 15000))
            return tab;
        return nullptr;
    }

    void closeAllTabs()
    {
        for (TableTab *tab : m_window->findChild<WorkTabs *>()->tableTabs())
            tab->discardChanges();
        while (m_tabs->count() > 0)
            m_window->findChild<WorkTabs *>()->closeCurrentTab();
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("SirenTest");
        QCoreApplication::setApplicationName("SirenShellTest");
        QCoreApplication::setApplicationVersion("9.8.7");
        QSettings().clear();
        QLocale::setDefault(QLocale(QLocale::Japanese, QLocale::Japan));
        // One bar per window, as on Windows and Linux; the last test switches to the macOS layout.
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeMenuBar);
        Theme::instance().apply(Theme::Mode::Dark);

        m_server = qEnvironmentVariable("SIREN_TEST_MYSQL").split(':');
        if (m_server.size() < 4)
            return;
        ConnectionConfig config;
        config.id = "shell-test";
        config.name = "Shell";
        config.host = m_server[0];
        config.port = m_server[1].toInt();
        config.user = m_server[2];
        config.password = m_server.mid(3).join(':');
        m_session = new DbSession(config);
        QString openError = "pending";
        m_session->open(this, [&](const QString &e) { openError = e; });
        QTRY_VERIFY_WITH_TIMEOUT(openError != "pending", 15000);
        QVERIFY2(openError.isEmpty(), qPrintable(openError));
        QList<QueryResult> fixture;
        m_session->execBatch({"DROP DATABASE IF EXISTS siren_shell;", "CREATE DATABASE siren_shell;",
                              "CREATE TABLE siren_shell.items (id INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(20));",
                              "INSERT INTO siren_shell.items (name) VALUES ('a'), ('b'), ('c');"},
                             false, this, [&](const QList<QueryResult> &r) { fixture = r; });
        QTRY_VERIFY_WITH_TIMEOUT(!fixture.isEmpty(), 15000);
        QVERIFY(fixture.last().ok());
        bool used = false;
        m_session->useDatabase("siren_shell", this, [&](const QueryResult &) { used = true; });
        QTRY_VERIFY_WITH_TIMEOUT(used, 15000);

        m_window = new MainWindow(m_session);
        m_ctx = m_window->findChild<WorkspaceContext *>();
        m_tabs = child<QTabWidget>(m_window, "workTabs");
        activate(m_window);
    }

    void cleanupTestCase()
    {
        if (m_window) {
            closeAllTabs();
            m_session->exec("DROP DATABASE siren_shell;", this, {});
            QTRY_VERIFY_WITH_TIMEOUT(!m_session->isBusy(), 15000);
            delete m_window;
        }
        QSettings().clear();
    }

    void init()
    {
        if (!m_window && QByteArray(QTest::currentTestFunction()).startsWith("workspace"))
            QSKIP("SIREN_TEST_MYSQL is not set");
        if (m_window) {
            closeAllTabs();
            activate(m_window);
        }
    }

    void workspaceBarIsBuiltFromTheTable()
    {
        QMenuBar *bar = AppMenu::instance().menuBar(m_window);
        QCOMPARE(bar, m_window->menuBar());
        QCOMPARE(menuTitles(bar), QStringList({"ファイル", "編集", "表示", "ウィンドウ", "ヘルプ"}));
        QStringList file;
        for (const QAction *a : menu(bar, "ファイル")->actions())
            file << (a->isSeparator() ? QString("-") : a->text());
        QCOMPARE(file, QStringList({"新規接続…", "新規クエリタブ", "データベースを開く…", "-", "変更をコミット", "-",
                                    "タブを閉じる", "ウィンドウを閉じる", "-", "設定…", "-", "終了"}));
        for (const MenuEntry &entry : AppMenu::table()) {
#ifndef Q_OS_MACOS
            if (entry.flags & MenuEntry::MacOnly)
                continue;
#endif
            QVERIFY2(action(entry.command), entry.label);
        }
        QCOMPARE(action(Command::OpenDatabase)->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_K));
        QCOMPARE(action(Command::Commit)->shortcut(), QKeySequence(QKeySequence::Save));
        QCOMPARE(action(Command::Copy)->shortcut(), QKeySequence(QKeySequence::Copy));
        QCOMPARE(action(Command::Preferences)->menuRole(), QAction::PreferencesRole);
        QCOMPARE(action(Command::Quit)->menuRole(), QAction::QuitRole);
        QCOMPARE(action(Command::About)->menuRole(), QAction::AboutRole);

        // No Launcher in this test: its commands are disabled, the workspace's are live.
        QVERIFY(!action(Command::NewConnection)->isEnabled());
        QVERIFY(!action(Command::Preferences)->isEnabled());
        QVERIFY(action(Command::NewQueryTab)->isEnabled());
        QVERIFY(action(Command::OpenDatabase)->isEnabled());
        QVERIFY(!action(Command::Commit)->isEnabled());
        QVERIFY(action(Command::About)->isEnabled());

        // ウィンドウ lists the open workspace and marks the one the bar belongs to.
        const QAction *listed = menu(bar, "ウィンドウ")->actions().constLast();
        QCOMPARE(listed->text(), QString("Shell — Siren"));
        QVERIFY(listed->isChecked());
        shot(m_window, "shell-menubar-dark");
    }

    void workspaceCtrlKOpensTheDatabaseDialog()
    {
        QString dialogClass;
        QTimer::singleShot(200, this, [&] {
            if (QWidget *dialog = QApplication::activeModalWidget()) {
                dialogClass = dialog->metaObject()->className();
                static_cast<QDialog *>(dialog)->reject();
            }
        });
        QTest::keyClick(m_window, Qt::Key_K, Qt::ControlModifier);
        QCOMPARE(dialogClass, QString("OpenDatabaseDialog"));
    }

    void workspaceSaveKeyCommitsTheCurrentTab()
    {
        TableTab *items = openItems();
        QVERIFY(items);
        auto *grid = child<QTableView>(items, "dataTable");
        QVERIFY(!action(Command::Commit)->isEnabled());
        grid->model()->setData(grid->model()->index(0, 1), "saved", Qt::EditRole);
        QVERIFY(action(Command::Commit)->isEnabled());
        QVERIFY(m_window->hasUnsavedWork());
        grid->setFocus();
        QTest::keyClick(grid, Qt::Key_S, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(!items->hasPendingChanges(), 15000);
        QTRY_VERIFY_WITH_TIMEOUT(!m_window->hasUnsavedWork(), 15000);
        QVERIFY(!action(Command::Commit)->isEnabled());
        QueryResult stored;
        m_session->exec("SELECT name FROM siren_shell.items WHERE id = 1", this,
                        [&](const QueryResult &r) { stored = r; });
        QTRY_VERIFY_WITH_TIMEOUT(stored.hasResultSet, 15000);
        QCOMPARE(stored.rows.first().first().toString(), QString("saved"));
#ifdef Q_OS_MACOS
        grid->model()->setData(grid->model()->index(0, 1), "a", Qt::EditRole);
        QTest::keyClick(grid, Qt::Key_S, Qt::MetaModifier);
        QTRY_VERIFY_WITH_TIMEOUT(!items->hasPendingChanges(), 15000);
#endif
    }

    void workspaceMenuKeysHaveNoOtherOwner()
    {
        QVERIFY(openItems());
        emit m_ctx->openSqlRequested("SELECT 1;");
        QMenuBar *bar = AppMenu::instance().menuBar(m_window);
        const auto clashes = [&] {
            const auto foreign = foreignBindings(m_window, bar);
            QStringList found;
            for (const MenuEntry &entry : AppMenu::table())
                for (const QKeySequence &key : entry.keys)
                    for (const QString &owner : foreign.values(key))
                        found << QStringLiteral("%1 (%2): %3").arg(entry.label, key.toString(), owner);
            return found;
        };
        QCOMPARE(clashes(), QStringList());

        // The check itself must notice a second owner.
        auto *rival = new QShortcut(QKeySequence::Copy, m_tabs);
        QCOMPARE(clashes().size(), 1);
        QVERIFY(clashes().constFirst().startsWith("コピー"));
        delete rival;
    }

    void workspaceCopyKeyCopiesTheGridSelection()
    {
        TableTab *items = openItems();
        QVERIFY(items);
        auto *grid = child<QTableView>(items, "dataTable");
        QApplication::clipboard()->setText("stale");
        grid->setFocus();
        grid->clearSelection();
        QVERIFY(!action(Command::Copy)->isEnabled());
        grid->selectRow(1);
        QVERIFY(action(Command::Copy)->isEnabled());
        QTest::keyClick(grid, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QApplication::clipboard()->text(), QString("2\tb"));

        emit m_ctx->openSqlRequested("SELECT 41 + 1 AS answer;");
        auto *query = qobject_cast<SqlEditorTab *>(m_tabs->currentWidget());
        QVERIFY(query);
        query->runAll();
        QTRY_COMPARE_WITH_TIMEOUT(query->resultTable()->model()->rowCount(), 1, 15000);
        query->resultTable()->setFocus();
        query->resultTable()->selectAll();
        QTest::keyClick(query->resultTable(), Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QApplication::clipboard()->text(), QString("42"));
    }

    void workspaceRunKeysPickTheStatements()
    {
        emit m_ctx->openSqlRequested("SELECT 1 AS first;\nSELECT 2 AS second;");
        auto *query = qobject_cast<SqlEditorTab *>(m_tabs->currentWidget());
        QVERIFY(query);
        CodeEditor *editor = query->editor();
        QAbstractItemModel *result = query->resultTable()->model();
        auto header = [&] { return result->headerData(0, Qt::Horizontal).toString(); };
        auto press = [&](Qt::KeyboardModifiers modifiers) {
            QTRY_VERIFY(!query->isRunning());
            editor->setFocus();
            QTest::keyClick(editor, Qt::Key_Return, modifiers);
        };

        QTextCursor cursor = editor->textCursor();
        cursor.setPosition(3);
        editor->setTextCursor(cursor);
        press(Qt::ControlModifier);
        QTRY_COMPARE_WITH_TIMEOUT(header(), QString("first"), 15000);

        press(Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE_WITH_TIMEOUT(header(), QString("second"), 15000);

        cursor.setPosition(0);
        cursor.setPosition(QString("SELECT 1 AS first;").size(), QTextCursor::KeepAnchor);
        editor->setTextCursor(cursor);
        press(Qt::ControlModifier);
        QTRY_COMPARE_WITH_TIMEOUT(header(), QString("first"), 15000);
    }

    void workspaceResultShowsEmptyApartFromNull()
    {
        emit m_ctx->openSqlRequested("SELECT '' AS e, NULL AS n, 'x' AS v;");
        auto *query = qobject_cast<SqlEditorTab *>(m_tabs->currentWidget());
        QVERIFY(query);
        query->runAll();
        QAbstractItemModel *result = query->resultTable()->model();
        QTRY_COMPARE_WITH_TIMEOUT(result->rowCount(), 1, 15000);
        QStringList shown;
        QList<bool> italic;
        for (int c = 0; c < 3; ++c) {
            shown << result->index(0, c).data().toString();
            italic << result->index(0, c).data(Qt::FontRole).value<QFont>().italic();
        }
        QCOMPARE(shown, QStringList({"EMPTY", "NULL", "x"}));
        QCOMPARE(italic, QList<bool>({true, true, false}));
    }

    void workspaceHeaderClickSortsOnTheServer()
    {
        TableTab *items = openItems();
        QVERIFY(items);
        auto *grid = child<QTableView>(items, "dataTable");
        QHeaderView *header = grid->horizontalHeader();
        auto names = [&] {
            QStringList out;
            for (int r = 0; r < grid->model()->rowCount(); ++r)
                out << grid->model()->index(r, 1).data().toString();
            return out;
        };

        clickHeader(header, 1);
        QVERIFY(header->isSortIndicatorShown());
        QCOMPARE(header->sortIndicatorSection(), 1);
        QCOMPARE(header->sortIndicatorOrder(), Qt::AscendingOrder);
        QTRY_COMPARE_WITH_TIMEOUT(names(), QStringList({"a", "b", "c"}), 15000);
        clickHeader(header, 1);
        QCOMPARE(header->sortIndicatorOrder(), Qt::DescendingOrder);
        QTRY_COMPARE_WITH_TIMEOUT(names(), QStringList({"c", "b", "a"}), 15000);

        child<QToolButton>(items, "structureTabButton")->click();
        QVERIFY(!header->isSortIndicatorShown());
        child<QToolButton>(items, "dataTabButton")->click();
        QTRY_COMPARE_WITH_TIMEOUT(names(), QStringList({"c", "b", "a"}), 15000);
        QVERIFY(header->isSortIndicatorShown());
        QCOMPARE(header->sortIndicatorSection(), 1);

        clickHeader(header, 1);
        QVERIFY(!header->isSortIndicatorShown());
        QTRY_COMPARE_WITH_TIMEOUT(names(), QStringList({"a", "b", "c"}), 15000);
    }

    void workspaceSortSurvivesARenamedColumn()
    {
        TableTab *items = openItems();
        QVERIFY(items);
        auto *grid = child<QTableView>(items, "dataTable");
        QHeaderView *header = grid->horizontalHeader();
        clickHeader(header, 1);
        QVERIFY(header->isSortIndicatorShown());

        execOk("ALTER TABLE siren_shell.items RENAME COLUMN name TO label;");
        QString warning;
        answerNextMessageBox(this, &warning);
        child<QToolButton>(items, "filterApplyAllButton")->click();
        QTRY_COMPARE_WITH_TIMEOUT(grid->model()->headerData(1, Qt::Horizontal).toString(), QString("label"), 15000);
        QCOMPARE(grid->model()->rowCount(), 3);
        QCOMPARE(warning, QString());
        QVERIFY(!header->isSortIndicatorShown());
        closeAllTabs();
        execOk("ALTER TABLE siren_shell.items RENAME COLUMN label TO name;");
    }

    void workspaceSortSurvivesAFailedFilter()
    {
        TableTab *items = openItems();
        QVERIFY(items);
        auto *grid = child<QTableView>(items, "dataTable");
        auto names = [&] {
            QStringList out;
            for (int r = 0; r < grid->model()->rowCount(); ++r)
                out << grid->model()->index(r, 1).data().toString();
            return out;
        };
        clickHeader(grid->horizontalHeader(), 1);
        clickHeader(grid->horizontalHeader(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(names(), QStringList({"c", "b", "a"}), 15000);

        grid->setFocus();
        QTest::keyClick(grid, Qt::Key_F, Qt::ControlModifier);
        auto *bar = child<QWidget>(items, "filterBar");
        auto *target = bar->findChild<QComboBox *>("columnCombo");
        target->setCurrentIndex(target->findText("SQL を直接入力"));
        bar->findChild<QLineEdit *>("valueEdit")->setText("no_such_column = 1");

        QString error;
        QTimer answer;
        connect(&answer, &QTimer::timeout, this, [&] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                error = box->informativeText() + box->text();
                box->accept();
            }
        });
        answer.start(20);
        child<QToolButton>(items, "filterApplyAllButton")->click();
        QTRY_VERIFY_WITH_TIMEOUT(error.contains("no_such_column"), 15000);
        answer.stop();

        child<QPushButton>(items, "filterClearButton")->click();
        QTRY_COMPARE_WITH_TIMEOUT(names(), QStringList({"c", "b", "a"}), 15000);
    }

    void workspaceTableMenuKeepsTheSelection()
    {
        execOk("CREATE TABLE siren_shell.others (id INT PRIMARY KEY);");
        emit m_ctx->tablesChanged();
        auto *tree = child<QTreeView>(m_window, "objectTree");
        auto find = [&](const QString &name) {
            QModelIndexList hits = tree->model()->match(tree->model()->index(0, 0), Qt::DisplayRole, name, 1,
                                                        Qt::MatchExactly | Qt::MatchRecursive);
            return hits.value(0);
        };
        QTRY_VERIFY_WITH_TIMEOUT(find("others").isValid(), 15000);
        tree->expandAll();
        tree->selectionModel()->select(find("items"), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);

        QString heading;
        QTimer::singleShot(0, this, [&] {
            if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
                heading = menu->actions().value(0)->text();
                menu->close();
            }
        });
        emit tree->customContextMenuRequested(tree->visualRect(find("others")).center());
        QStringList selected;
        for (const QModelIndex &i : tree->selectionModel()->selectedRows())
            selected << i.data().toString();
        QCOMPARE(selected, QStringList({"items"}));
        QCOMPARE(heading, QString("others"));
        execOk("DROP TABLE siren_shell.others;");
        emit m_ctx->tablesChanged();
    }

    void workspaceFilterTakesTheClickAfterEscape()
    {
        TableTab *items = openItems();
        QVERIFY(items);
        auto *grid = child<QTableView>(items, "dataTable");
        grid->setFocus();
        QTest::keyClick(grid, Qt::Key_F, Qt::ControlModifier);
        auto *bar = child<QWidget>(items, "filterBar");
        QVERIFY(bar->isVisible());
        auto *value = bar->findChild<QLineEdit *>("valueEdit");
        QVERIFY(value);
        value->setFocus();
        QTest::keyClicks(value, "2");
        QTest::keyClick(value, Qt::Key_Escape);
        auto *apply = child<QToolButton>(items, "filterApplyAllButton");
        QSignalSpy clicked(apply, &QToolButton::clicked);
        QTest::mouseClick(apply, Qt::LeftButton, {}, QPoint(4, apply->height() / 2));
        QCOMPARE(clicked.count(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(grid->model()->rowCount(), 1, 15000);

        // The same after Esc closes a list that was open in the row.
        auto *combo = bar->findChild<QComboBox *>("operatorCombo");
        QVERIFY(combo);
        combo->showPopup();
        QTRY_VERIFY(QApplication::activePopupWidget());
        QTest::keyClick(QApplication::activePopupWidget(), Qt::Key_Escape);
        QTRY_VERIFY(!QApplication::activePopupWidget());
        QTest::mouseClick(apply, Qt::LeftButton, {}, QPoint(4, apply->height() / 2));
        QCOMPARE(clicked.count(), 2);
    }

    void workspaceSubTabsFollowAccessibilityToggles()
    {
        TableTab *items = openItems();
        QVERIFY(items);
        // An accessibility press toggles a checkable button without emitting clicked.
        child<QToolButton>(items, "indexTabButton")->setChecked(true);
        QVERIFY(child<QWidget>(items, "indexHeader")->isVisible());
        child<QToolButton>(items, "dataTabButton")->setChecked(true);
        QVERIFY(!child<QWidget>(items, "indexHeader")->isVisible());
        QTRY_COMPARE_WITH_TIMEOUT(child<QTableView>(items, "dataTable")->model()->rowCount(), 3, 15000);
    }

    void workspaceEmptyPageNamesTheNextStep()
    {
        QCOMPARE(m_tabs->count(), 0);
        QCOMPARE(child<QLabel>(m_window, "emptyTextLabel")->text(),
                 QString("テーブルを選ぶか、SQL エディタを開いてください"));
    }

    void connectionListEscapeClearsSearchThenCloses()
    {
        ConnectionStore store(m_dir.filePath("escape.json"));
        ConnectionListWindow list(&store);
        activate(&list);
        auto *filter = child<QLineEdit>(&list, "filterEdit");
        filter->setFocus();
        QTest::keyClicks(filter, "prod");
        QTest::keyClick(filter, Qt::Key_Escape);
        QCOMPARE(filter->text(), QString());
        QVERIFY(list.isVisible());
        QTest::keyClick(filter, Qt::Key_Escape);
#ifdef Q_OS_MACOS
        QVERIFY(!list.isVisible());
#else
        QCOMPARE(list.isVisible(), !(m_window && m_window->isVisible()));
#endif
    }

    void workspaceEditMenuActsOnTheSqlEditor()
    {
        emit m_ctx->openSqlRequested("SELECT 1;");
        auto *query = qobject_cast<SqlEditorTab *>(m_tabs->currentWidget());
        QVERIFY(query);
        QPlainTextEdit *editor = query->editor();
        editor->setFocus();
        QTRY_COMPARE(QApplication::focusWidget(), editor);
        QVERIFY(!action(Command::Undo)->isEnabled());
        QVERIFY(!action(Command::Copy)->isEnabled());
        QVERIFY(action(Command::SelectAll)->isEnabled());

        QTest::keyClicks(editor, "xyz");
        QVERIFY(action(Command::Undo)->isEnabled());
        action(Command::Undo)->trigger();
        QCOMPARE(editor->toPlainText(), QString("SELECT 1;"));
        QVERIFY(action(Command::Redo)->isEnabled());
        action(Command::Redo)->trigger();
        QVERIFY(editor->toPlainText().contains("xyz"));

        action(Command::SelectAll)->trigger();
        QVERIFY(action(Command::Copy)->isEnabled());
        action(Command::Cut)->trigger();
        QCOMPARE(editor->toPlainText(), QString());
        action(Command::Paste)->trigger();
        QVERIFY(editor->toPlainText().contains("xyz"));

        // A button takes none of them.
        child<QToolButton>(m_window, "openDatabaseButton")->setFocus();
        for (Command c : {Command::Undo, Command::Redo, Command::Cut, Command::Copy, Command::Paste, Command::SelectAll})
            QVERIFY(!action(c)->isEnabled());
    }

    void workspaceViewMenuMirrorsThePaneButtons()
    {
        auto *button = child<QToolButton>(m_window, "toggleLeftPaneButton");
        auto *pane = child<QWidget>(m_window, "leftPane");
        QAction *item = action(Command::ToggleLeftPane);
        QVERIFY(button->isChecked() && item->isChecked() && pane->isVisible());

        item->trigger();
        QVERIFY(!button->isChecked());
        QVERIFY(!item->isChecked());
        QVERIFY(!pane->isVisible());

        button->click();
        QVERIFY(item->isChecked());
        QVERIFY(pane->isVisible());

        QAction *console = action(Command::ToggleConsole);
        console->trigger();
        QCOMPARE(child<QWidget>(m_window, "consolePane")->isVisible(), console->isChecked());
        console->trigger();
        QCOMPARE(child<QToolButton>(m_window, "toggleBottomPaneButton")->isChecked(), console->isChecked());

        action(Command::ThemeLight)->trigger();
        QCOMPARE(Theme::instance().mode(), Theme::Mode::Light);
        QVERIFY(action(Command::ThemeLight)->isChecked());
        QVERIFY(!action(Command::ThemeDark)->isChecked());
        QVERIFY(!AppSettings::darkTheme());
        QMenuBar *bar = AppMenu::instance().menuBar(m_window);
        shot(m_window, "shell-menubar-light");
        shotMenu(menu(bar, "表示"), "shell-menu-view-light");
        shotMenu(menu(bar, "ファイル"), "shell-menu-file-light");
        action(Command::ThemeDark)->trigger();
        QCOMPARE(Theme::instance().mode(), Theme::Mode::Dark);
        shotMenu(menu(bar, "表示"), "shell-menu-view-dark");
        shotMenu(menu(bar, "ファイル"), "shell-menu-file-dark");
        shotMenu(menu(bar, "編集"), "shell-menu-edit-dark");
    }

    void workspaceTabMenuClosesTabs()
    {
        auto *tabs = m_window->findChild<WorkTabs *>();
        QTabBar *bar = m_tabs->tabBar();
        // a is a table tab, b to d are query tabs.
        auto setup = [&] {
            closeAllTabs();
            emit m_ctx->openSqlRequested("SELECT 1;");
            QVERIFY(openItems());
            emit m_ctx->openSqlRequested("SELECT 2;");
            emit m_ctx->openSqlRequested("SELECT 3;");
            QCOMPARE(m_tabs->count(), 4);
            for (int i = 0; i < 4; ++i)
                m_tabs->setTabText(i, QString(QChar('a' + i)));
        };
        auto titles = [&] {
            QStringList out;
            for (int i = 0; i < m_tabs->count(); ++i)
                out << m_tabs->tabText(i);
            return out;
        };
        auto click = [&](int index, const QString &choose = {}) {
            return rightClick(bar, bar->tabRect(index).center(), choose);
        };
        const QStringList all = {"閉じる", "他を閉じる", "右側を閉じる", "すべて閉じる"};

        setup();
        QCOMPARE(click(1), all);
        QCOMPARE(titles(), QStringList({"a", "b", "c", "d"}));
        click(1, "右側を閉じる");
        QCOMPARE(titles(), QStringList({"a", "b"}));
        QCOMPARE(click(1), QStringList({"閉じる", "他を閉じる", "右側を閉じる (off)", "すべて閉じる"}));
        click(0, "閉じる");
        QCOMPARE(titles(), QStringList({"b"}));
        QCOMPARE(click(0), QStringList({"閉じる", "他を閉じる (off)", "右側を閉じる (off)", "すべて閉じる"}));

        setup();
        click(2, "他を閉じる");
        QCOMPARE(titles(), QStringList({"c"}));
        setup();
        QVERIFY(click(bar->count() - 1).size() == 4);
        QCOMPARE(click(0, "すべて閉じる").size(), 4);
        QCOMPARE(titles(), QStringList());

        setup();
        QCOMPARE(rightClick(bar, QPoint(bar->width() - 4, bar->height() / 2)), QStringList());
        QCOMPARE(titles(), QStringList({"a", "b", "c", "d"}));

        // One cancelled confirmation stops the rest: b is closed, the table tab with an edit stays, c and d stay.
        closeAllTabs();
        emit m_ctx->openSqlRequested("SELECT 1;");
        TableTab *items = openItems();
        QVERIFY(items);
        emit m_ctx->openSqlRequested("SELECT 2;");
        emit m_ctx->openSqlRequested("SELECT 3;");
        for (int i = 0; i < 4; ++i)
            m_tabs->setTabText(i, QString(QChar('a' + i)));
        QAbstractItemModel *model = child<QTableView>(items, "dataTable")->model();
        QVERIFY(model->setData(model->index(0, 1), "edited"));
        QVERIFY(items->hasPendingChanges());
        int asked = 0;
        QTimer answer;
        connect(&answer, &QTimer::timeout, this, [&] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                ++asked;
                box->reject();
            }
        });
        answer.start(10);
        click(3, "すべて閉じる");
        QCOMPARE(asked, 1);
        QCOMPARE(titles(), QStringList({"b", "c", "d"}));
        QCOMPARE(tabs->count(), 3);
    }

    void workspaceHeaderMenuCopiesHidesAndSorts()
    {
        TableTab *items = openItems();
        QVERIFY(items);
        auto *grid = child<QTableView>(items, "dataTable");
        QHeaderView *header = grid->horizontalHeader();
        auto click = [&](const QString &choose = {}) {
            return rightClick(header->viewport(), QPoint(header->sectionViewportPosition(1) + 5, header->height() / 2),
                              choose);
        };
        auto names = [&] {
            QStringList out;
            for (int r = 0; r < grid->model()->rowCount(); ++r)
                out << grid->model()->index(r, 1).data().toString();
            return out;
        };

        QCOMPARE(click(), QStringList({"列名をコピー", "この列を非表示", "昇順で並べ替え", "降順で並べ替え", "並べ替えを解除 (off)"}));
        QApplication::clipboard()->setText("stale");
        click("列名をコピー");
        QCOMPARE(QApplication::clipboard()->text(), QString("name"));

        click("降順で並べ替え");
        QTRY_COMPARE_WITH_TIMEOUT(names(), QStringList({"c", "b", "a"}), 15000);
        QCOMPARE(header->sortIndicatorSection(), 1);
        QCOMPARE(header->sortIndicatorOrder(), Qt::DescendingOrder);
        click("昇順で並べ替え");
        QTRY_COMPARE_WITH_TIMEOUT(names(), QStringList({"a", "b", "c"}), 15000);
        QVERIFY(header->isSortIndicatorShown());
        QCOMPARE(header->sortIndicatorOrder(), Qt::AscendingOrder);
        click("降順で並べ替え");
        QTRY_COMPARE_WITH_TIMEOUT(names(), QStringList({"c", "b", "a"}), 15000);
        QCOMPARE(click().last(), QString("並べ替えを解除"));
        click("並べ替えを解除");
        QTRY_COMPARE_WITH_TIMEOUT(names(), QStringList({"a", "b", "c"}), 15000);
        QVERIFY(!header->isSortIndicatorShown());

        // Left click still cycles from the state the menu left.
        click("降順で並べ替え");
        QTRY_COMPARE_WITH_TIMEOUT(names(), QStringList({"c", "b", "a"}), 15000);
        clickHeader(header, 1);
        QVERIFY(!header->isSortIndicatorShown());
        QTRY_COMPARE_WITH_TIMEOUT(names(), QStringList({"a", "b", "c"}), 15000);

        QVERIFY(!grid->isColumnHidden(1));
        click("この列を非表示");
        QVERIFY(grid->isColumnHidden(1));
        QVERIFY(!grid->isColumnHidden(0));

        child<QToolButton>(items, "structureTabButton")->click();
        QCOMPARE(rightClick(header->viewport(), QPoint(header->sectionViewportPosition(0) + 5, header->height() / 2)),
                 QStringList());
    }

    void workspaceResultMenuCopiesTheSelection()
    {
        emit m_ctx->openSqlRequested("SELECT 1 AS id, 'a' AS name UNION ALL SELECT 2, 'b';");
        auto *query = qobject_cast<SqlEditorTab *>(m_tabs->currentWidget());
        QVERIFY(query);
        QTableView *grid = query->resultTable();
        auto click = [&](const QString &choose = {}) {
            return rightClick(grid->viewport(), QPoint(20, 10), choose);
        };
        QCOMPARE(click(), QStringList());

        query->runAll();
        QTRY_COMPARE_WITH_TIMEOUT(grid->model()->rowCount(), 2, 15000);
        grid->clearSelection();
        QCOMPARE(click(), QStringList({"コピー (off)", "列名付きでコピー (off)", "形式を指定してコピー (off)"}));

        grid->selectAll();
        QCOMPARE(click(), QStringList({"コピー", "列名付きでコピー", "形式を指定してコピー"}));
        click("コピー");
        QCOMPARE(QApplication::clipboard()->text(), QString("1\ta\n2\tb"));
        click("列名付きでコピー");
        QCOMPARE(QApplication::clipboard()->text(), QString("id\tname\n1\ta\n2\tb"));
        click("形式を指定してコピー/CSV");
        QCOMPARE(QApplication::clipboard()->text(), QString("id,name\n1,a\n2,b"));
        click("形式を指定してコピー/JSON");
        QCOMPARE(QApplication::clipboard()->text(),
                 QString("[\n    {\n        \"id\": \"1\",\n        \"name\": \"a\"\n    },\n    {\n        \"id\": \"2\",\n        \"name\": \"b\"\n    }\n]"));
        click("形式を指定してコピー/Markdown 表");
        QCOMPARE(QApplication::clipboard()->text(), QString("| id | name |\n| --- | --- |\n| 1 | a |\n| 2 | b |"));
        // No source table (a UNION of literals): an INSERT would name a table that does not exist.
        QApplication::clipboard()->setText("stale");
        rightClick(grid->viewport(), QPoint(20, 10), "形式を指定してコピー/INSERT 文");
        QCOMPARE(QApplication::clipboard()->text(), QString("stale"));
    }

    void workspaceResultInsertNamesTheSourceTable()
    {
        emit m_ctx->openSqlRequested("SELECT id, name FROM items WHERE id < 3 ORDER BY id;");
        auto *query = qobject_cast<SqlEditorTab *>(m_tabs->currentWidget());
        QVERIFY(query);
        QTableView *grid = query->resultTable();
        query->runAll();
        QTRY_COMPARE_WITH_TIMEOUT(grid->model()->rowCount(), 2, 15000);
        grid->selectAll();
        rightClick(grid->viewport(), QPoint(20, 10), "形式を指定してコピー/INSERT 文");
        QCOMPARE(QApplication::clipboard()->text(),
                 QString("INSERT INTO `items` (`id`, `name`) VALUES ('1', 'a');\nINSERT INTO `items` (`id`, `name`) VALUES ('2', 'b');"));
    }

    void workspaceSqlEditorShowsTheCursorPosition()
    {
        emit m_ctx->openSqlRequested("SELECT 1;\nSELECT 22;");
        auto *query = qobject_cast<SqlEditorTab *>(m_tabs->currentWidget());
        QVERIFY(query);
        CodeEditor *editor = query->editor();
        auto *label = child<QLabel>(query, "cursorPositionLabel");
        auto place = [&](int position) {
            QTextCursor cursor = editor->textCursor();
            cursor.setPosition(position);
            editor->setTextCursor(cursor);
        };
        place(0);
        QCOMPARE(label->text(), QString("行 1, 列 1"));
        place(17);
        QCOMPARE(label->text(), QString("行 2, 列 8"));
        editor->setFocus();
        QTest::keyClick(editor, Qt::Key_End);
        QCOMPARE(label->text(), QString("行 2, 列 11"));
        QTest::keyClick(editor, Qt::Key_Up);
        QCOMPARE(label->text(), QString("行 1, 列 10"));
        QCOMPARE(child<QLabel>(query, "resultInfoLabel")->text(), QString());
    }

    void workspaceCloseKeyClosesTheTabAndThenTheWindow()
    {
        const QKeySequence close(QKeySequence::Close);
        QCOMPARE(action(Command::CloseWindow)->shortcut(), close);
        QVERIFY(!action(Command::CloseTab)->isEnabled());
        QCOMPARE(action(Command::CloseTab)->shortcut(), QKeySequence());

        action(Command::NewQueryTab)->trigger();
        QCOMPARE(m_tabs->count(), 1);
        QCOMPARE(action(Command::CloseTab)->shortcut(), close);
        QCOMPARE(action(Command::CloseWindow)->shortcut(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_W));
        QTest::keyClick(m_window, Qt::Key_W, Qt::ControlModifier);
        QCOMPARE(m_tabs->count(), 0);
        QVERIFY(m_window->isVisible());
    }

    void connectionListDisablesWorkspaceCommands()
    {
        ConnectionStore store(m_dir.filePath("list.json"));
        ConnectionListWindow list(&store);
        activate(&list);
        AppMenu &menus = AppMenu::instance();
        QMenuBar *bar = menus.menuBar(&list);
        QVERIFY(bar && bar->window() == &list);
        for (Command c : {Command::NewQueryTab, Command::OpenDatabase, Command::Commit, Command::CloseTab,
                          Command::ToggleLeftPane, Command::ToggleRightPane, Command::ToggleConsole})
            QVERIFY(!menus.action(&list, c)->isEnabled());
        QVERIFY(menus.action(&list, Command::CloseWindow)->isEnabled());
        QVERIFY(menus.action(&list, Command::Licenses)->isEnabled());

        // The filter field is a text field like any other.
        auto *filter = child<QLineEdit>(&list, "filterEdit");
        filter->setFocus();
        QTest::keyClicks(filter, "prod");
        QVERIFY(menus.action(&list, Command::Undo)->isEnabled());
        menus.action(&list, Command::SelectAll)->trigger();
        QCOMPARE(filter->selectedText(), QString("prod"));
        shot(&list, "shell-list-menubar-dark");

        QSignalSpy settings(&list, &ConnectionListWindow::settingsRequested);
        child<QToolButton>(&list, "settingsButton")->click();
        QCOMPARE(settings.count(), 1);

        QTest::keyClick(&list, Qt::Key_W, Qt::ControlModifier);
        QVERIFY(!list.isVisible());
    }

    void editCommandsWalkUpFromTheFocusWidget()
    {
        UndoHost host;
        auto *layout = new QVBoxLayout(&host);
        auto *grid = new QTableView(&host);
        auto *cell = new QLineEdit(&host);
        layout->addWidget(grid);
        layout->addWidget(cell);
        activate(&host);
        using EditCommands::Op;

        // The grid has no undo of its own: its parent's slot answers.
        grid->setFocus();
        QVERIFY(EditCommands::canRun(grid, Op::Undo));
        EditCommands::run(grid, Op::Undo);
        QCOMPARE(host.undone, 1);
        host.available = false;
        QVERIFY(!EditCommands::canRun(grid, Op::Undo));
        EditCommands::run(grid, Op::Undo);
        QCOMPARE(host.undone, 1);
        QVERIFY(!EditCommands::canRun(grid, Op::Redo));

        // A text field keeps its own undo even though the parent offers one.
        host.available = true;
        cell->setFocus();
        QVERIFY(!EditCommands::canRun(cell, Op::Undo));
        QTest::keyClicks(cell, "abc");
        QVERIFY(EditCommands::canRun(cell, Op::Undo));
        EditCommands::run(cell, Op::Undo);
        QCOMPARE(cell->text(), QString());
        QCOMPARE(host.undone, 1);
    }

    void aboutShowsVersions()
    {
        for (Theme::Mode mode : {Theme::Mode::Light, Theme::Mode::Dark}) {
            Theme::instance().apply(mode);
            AboutDialog about;
            about.show();
            QCOMPARE(about.windowTitle(), QString("Siren について"));
            QCOMPARE(child<QLabel>(&about, "aboutName")->text(), QString("Siren"));
            QCOMPARE(child<QLabel>(&about, "aboutVersion")->text(), QString("バージョン 9.8.7"));
            QCOMPARE(child<QLabel>(&about, "aboutQtVersion")->text(), QString("Qt %1").arg(qVersion()));
            const QString client = child<QLabel>(&about, "aboutClientVersion")->text();
            QVERIFY2(QRegularExpression("^(MariaDB Connector/C|libmysqlclient) \\d+\\.\\d+\\.\\d+").match(client).hasMatch(),
                     qPrintable(client));
            shot(&about, mode == Theme::Mode::Dark ? "shell-about-dark" : "shell-about-light");
        }
    }

    void licensesShowEveryShippedComponent()
    {
        QStringList names;
        for (const auto &c : LicensesDialog::components())
            names << c.name + " / " + c.license;
        QStringList expected{"Siren / MIT", "Qt / LGPL-3.0-only", "MariaDB Connector/C / LGPL-2.1",
                             "QtKeychain / BSD-3-Clause"};
#ifndef Q_OS_WIN
        expected << "OpenSSL / Apache-2.0";
#endif
        expected << "zlib / Zlib";
        QCOMPARE(names, expected);

        const QHash<QString, QStringList> mustContain{
            {"Siren", {"MIT License", "Permission is hereby granted"}},
            {"Qt", {"linked dynamically", "https://download.qt.io/official_releases/qt/",
                    "GNU LESSER GENERAL PUBLIC LICENSE", "Version 3, 29 June 2007", "GNU GENERAL PUBLIC LICENSE"}},
            {"MariaDB Connector/C", {"GNU LESSER GENERAL PUBLIC LICENSE", "Version 2.1, February 1999"}},
            {"QtKeychain", {"Redistribution and use in source and binary forms"}},
            {"OpenSSL", {"Apache License", "Version 2.0, January 2004"}},
            {"zlib", {"Jean-loup Gailly"}},
        };
        for (Theme::Mode mode : {Theme::Mode::Light, Theme::Mode::Dark}) {
            Theme::instance().apply(mode);
            LicensesDialog dialog;
            dialog.show();
            auto *list = child<QListWidget>(&dialog, "licenseList");
            auto *text = child<QPlainTextEdit>(&dialog, "licenseText");
            QCOMPARE(list->count(), int(expected.size()));
            for (int row = 0; row < list->count(); ++row) {
                list->setCurrentRow(row);
                for (const QString &needle : mustContain.value(list->item(row)->text()))
                    QVERIFY2(text->toPlainText().contains(needle), qPrintable(list->item(row)->text() + ": " + needle));
            }
            QVERIFY(text->isReadOnly());
            list->setCurrentRow(1);
            QVERIFY(text->verticalScrollBar()->maximum() > 0);
            shot(&dialog, mode == Theme::Mode::Dark ? "shell-licenses-dark" : "shell-licenses-light");
        }
    }

    void settingsApplyImmediately()
    {
        const QString path = m_dir.filePath("settings-connections.json");
        MemorySecretStore os;
        ConnectionStore store(path);
        store.setCredentialStore(&os, SecretLocation::File);
        ConnectionConfig c;
        c.name = "Prod";
        c.password = "db-pw";
        c.ssh.password = "ssh-pw";
        QVERIFY(store.upsert(c));
        const QString id = store.connections().first().id;
        const auto fileText = [&] {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
        };

        QString blocker = "コミットしていない変更があります。";
        int restarts = 0;
        SettingsDialog::Hooks hooks;
        hooks.startupLanguage = AppSettings::language();
        hooks.restartBlocker = [&] { return blocker; };
        hooks.restart = [&] { ++restarts; };
        SettingsDialog dialog(&store, hooks);
        activate(&dialog);

        // Language: saved at once, takes effect after a restart that must not lose work.
        auto *language = child<QComboBox>(&dialog, "languageCombo");
        auto *restart = child<QPushButton>(&dialog, "restartButton");
        QCOMPARE(language->itemText(0), QString("システムに合わせる"));
        QCOMPARE(language->count(), 7);
        QCOMPARE(language->currentIndex(), 0);
        QVERIFY(!restart->isVisible());
        language->setCurrentIndex(language->findText("English"));
        QCOMPARE(AppSettings::language(), QString("en"));
        QVERIFY(restart->isVisible());
        QCOMPARE(child<QLabel>(&dialog, "restartHint")->text(), QString("言語の変更は再起動後に反映されます。"));
        QString shown;
        answerNextMessageBox(this, &shown);
        restart->click();
        QCOMPARE(shown, blocker);
        QCOMPARE(restarts, 0);
        blocker.clear();
        restart->click();
        QCOMPARE(restarts, 1);

        // Theme: the same state as the toggle buttons and the menu.
        auto *theme = child<QComboBox>(&dialog, "themeCombo");
        Theme::instance().apply(Theme::Mode::Dark);
        QCOMPARE(theme->currentText(), QString("ダーク"));
        theme->setCurrentIndex(theme->findText("ライト"));
        QCOMPARE(Theme::instance().mode(), Theme::Mode::Light);
        Theme::instance().apply(Theme::Mode::Dark);
        QCOMPARE(theme->currentText(), QString("ダーク"));

        auto *rows = child<QSpinBox>(&dialog, "rowLimitSpin");
        QCOMPARE(rows->value(), 10000);
        QCOMPARE(rows->text(), QString("10,000 行"));
        QCOMPARE(rows->minimum(), 1000);
        QCOMPARE(rows->maximum(), 1000000);
        rows->setValue(250000);
        QCOMPARE(AppSettings::resultRowLimit(), 250000);
        QCOMPARE(rows->text(), QString("250,000 行"));

        // Password storage: unavailable store → nothing moves, the choice snaps back, the user is told why.
        auto *secrets = child<QComboBox>(&dialog, "secretsCombo");
        QCOMPARE(secrets->currentIndex(), 0);
        os.unavailable = "Secret Service に接続できません";
        shown.clear();
        answerNextMessageBox(this, &shown);
        secrets->setCurrentIndex(1);
        QVERIFY2(shown.contains("保存先は変更していません") && shown.contains("Secret Service に接続できません"),
                 qPrintable(shown));
        QCOMPARE(secrets->currentIndex(), 0);
        QVERIFY(!AppSettings::useKeychain());
        QVERIFY(fileText().contains("db-pw"));
        QCOMPARE(os.size(), 0);

        os.unavailable.clear();
        secrets->setCurrentIndex(1);
        QVERIFY(AppSettings::useKeychain());
        QCOMPARE(os.value(id).db, QString("db-pw"));
        QCOMPARE(os.value(id).ssh, QString("ssh-pw"));
        QVERIFY(!fileText().contains("db-pw") && !fileText().contains("ssh-pw"));
        shot(&dialog, "shell-settings-dark");
        Theme::instance().apply(Theme::Mode::Light);
        shot(&dialog, "shell-settings-light");
        Theme::instance().apply(Theme::Mode::Dark);

        secrets->setCurrentIndex(0);
        QVERIFY(!AppSettings::useKeychain());
        QCOMPARE(os.size(), 0);
        QVERIFY(fileText().contains("db-pw") && fileText().contains("ssh-pw"));

        AppSettings::setLanguage(QString());
    }

    void launcherCarriesOutApplicationCommands()
    {
        Launcher launcher;
        launcher.show();
        ConnectionListWindow *list = nullptr;
        for (QWidget *w : QApplication::topLevelWidgets())
            if (auto *found = qobject_cast<ConnectionListWindow *>(w))
                list = found;
        QVERIFY(list && list->isVisible());
        AppMenu &menus = AppMenu::instance();
        QVERIFY(menus.action(list, Command::Preferences)->isEnabled());
        QVERIFY(menus.action(list, Command::NewConnection)->isEnabled());

        const auto settingsDialog = [] {
            for (QWidget *w : QApplication::topLevelWidgets())
                if (auto *found = qobject_cast<SettingsDialog *>(w))
                    return found;
            return static_cast<SettingsDialog *>(nullptr);
        };
        QVERIFY(!settingsDialog());
        menus.action(list, Command::Preferences)->trigger();
        QVERIFY(settingsDialog() && settingsDialog()->isVisible());
        child<QToolButton>(list, "settingsButton")->click();
        int dialogs = 0;
        for (QWidget *w : QApplication::topLevelWidgets())
            dialogs += qobject_cast<SettingsDialog *>(w) ? 1 : 0;
        QCOMPARE(dialogs, 1);
        delete settingsDialog();

        list->hide();
        menus.action(list, Command::ShowConnectionList)->trigger();
        QVERIFY(list->isVisible());
    }

    // Last: the attribute decides the layout of every window attached afterwards.
    void macLayoutSharesOneBar()
    {
#ifndef Q_OS_MACOS
        QSKIP("the application-wide bar is macOS only");
#else
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeMenuBar, false);
        ConnectionStore store(m_dir.filePath("mac.json"));
        ConnectionListWindow first(&store);
        ConnectionListWindow second(&store);
        AppMenu &menus = AppMenu::instance();
        QMenuBar *bar = menus.menuBar(&first);
        QVERIFY(bar);
        QCOMPARE(bar->parentWidget(), nullptr);
        QCOMPARE(menus.menuBar(&second), bar);
        QCOMPARE(menus.action(&first, Command::Copy), menus.action(&second, Command::Copy));

        // The one bar follows the active window, and its keys work there.
        activate(&first);
        QVERIFY(!menus.action(&first, Command::Commit)->isEnabled());
        QVERIFY(menus.action(&first, Command::CloseWindow)->isEnabled());
        QTest::keyClick(&first, Qt::Key_W, Qt::ControlModifier);
        QVERIFY(!first.isVisible());
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeMenuBar, true);
#endif
    }
};

QTEST_MAIN(TestShell)
#include "tst_shell.moc"
