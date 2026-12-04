"""Generate Qt Designer .ui files for the remaining screens."""
import sys
import xml.etree.ElementTree as ET

OUT = sys.argv[1]


# ---------- tiny builder helpers ----------
def prop(el, name, kind, value, stdset=True):
    p = ET.SubElement(el, "property", {"name": name} if stdset else {"name": name, "stdset": "0"})
    if kind == "size":
        s = ET.SubElement(p, "size")
        ET.SubElement(s, "width").text = str(value[0])
        ET.SubElement(s, "height").text = str(value[1])
    elif kind == "rect":
        r = ET.SubElement(p, "rect")
        for k, v in zip(("x", "y", "width", "height"), value):
            ET.SubElement(r, k).text = str(v)
    elif kind == "policy":
        sp = ET.SubElement(p, "sizepolicy", {"hsizetype": value[0], "vsizetype": value[1]})
        ET.SubElement(sp, "horstretch").text = "0"
        ET.SubElement(sp, "verstretch").text = "0"
    else:
        ET.SubElement(p, kind).text = str(value).lower() if kind == "bool" else str(value)
    return p


def W(cls, name, **kw):
    el = ET.Element("widget", {"class": cls, "name": name})
    apply_props(el, kw)
    return el


def apply_props(el, kw):
    for k, v in kw.items():
        if k == "text":
            prop(el, "text", "string", v)
        elif k == "tip":
            prop(el, "toolTip", "string", v)
            prop(el, "accessibleName", "string", v)
        elif k == "ph":
            prop(el, "placeholderText", "string", v)
        elif k == "min":
            prop(el, "minimumSize", "size", v)
        elif k == "max":
            prop(el, "maximumSize", "size", v)
        elif k == "policy":
            prop(el, "sizePolicy", "policy", v)
        elif k == "role":
            prop(el, "role", "string", v, stdset=False)
        elif k == "primary":
            prop(el, "primary", "bool", v, stdset=False)
        elif k == "enum":
            for pn, pv in v.items():
                prop(el, pn, "enum", pv)
        elif k == "set":
            for pn, pv in v.items():
                prop(el, pn, "set", pv)
        elif k == "bools":
            for pn, pv in v.items():
                prop(el, pn, "bool", pv)
        elif k == "nums":
            for pn, pv in v.items():
                prop(el, pn, "number", pv)
        elif k == "strings":
            for pn, pv in v.items():
                prop(el, pn, "string", pv)
        elif k == "group":
            a = ET.SubElement(el, "attribute", {"name": "buttonGroup"})
            ET.SubElement(a, "string", {"notr": "true"}).text = v
        elif k == "items":
            for t in v:
                it = ET.SubElement(el, "item")
                prop(it, "text", "string", t)
        else:
            raise KeyError(k)


def L(cls, name, children, spacing=None, margins=None, grid=False):
    lay = ET.Element("layout", {"class": cls, "name": name})
    if spacing is not None:
        if grid:
            prop(lay, "horizontalSpacing", "number", spacing)
            prop(lay, "verticalSpacing", "number", spacing)
        else:
            prop(lay, "spacing", "number", spacing)
    if margins is not None:
        for side, v in zip(("leftMargin", "topMargin", "rightMargin", "bottomMargin"), margins):
            prop(lay, side, "number", v)
    for c in children:
        if grid:
            el, r, col, rs, cs = c
            attrs = {"row": str(r), "column": str(col)}
            if rs != 1:
                attrs["rowspan"] = str(rs)
            if cs != 1:
                attrs["colspan"] = str(cs)
            item = ET.SubElement(lay, "item", attrs)
        else:
            item = ET.SubElement(lay, "item")
            el = c
        item.append(el)
    return lay


def with_layout(widget, layout):
    widget.append(layout)
    return widget


def spacer(name, horizontal=True):
    s = ET.Element("spacer", {"name": name})
    prop(s, "orientation", "enum", "Qt::Horizontal" if horizontal else "Qt::Vertical")
    prop(s, "sizeHint", "size", (0, 0)).set("stdset", "0")
    return s


def label(name, text, right=False):
    w = W("QLabel", name, text=text)
    if right:
        prop(w, "alignment", "set", "Qt::AlignRight|Qt::AlignVCenter")
    return w


def frame(name, layout, role=None):
    f = W("QFrame", name, enum={"frameShape": "QFrame::NoFrame"})
    if role:
        prop(f, "role", "string", role, stdset=False)
    f.append(layout)
    return f


def tb(name, tip, text=None, checkable=False, checked=False, enabled=True, w=30):
    kw = {"tip": tip, "min": (w, 26)}
    if text:
        kw["text"] = text
    el = W("QToolButton", name, **kw)
    if checkable:
        prop(el, "checkable", "bool", True)
    if checked:
        prop(el, "checked", "bool", True)
    if not enabled:
        prop(el, "enabled", "bool", False)
    return el


def btn(name, text, primary=False, default=False, enabled=True):
    el = W("QPushButton", name, text=text)
    prop(el, "autoDefault", "bool", False)
    if default:
        prop(el, "default", "bool", True)
    if not enabled:
        prop(el, "enabled", "bool", False)
    if primary:
        prop(el, "primary", "bool", True, stdset=False)
    return el


def edit(name, ph, password=False, mono=False):
    el = W("QLineEdit", name, ph=ph)
    if password:
        prop(el, "echoMode", "enum", "QLineEdit::Password")
    if mono:
        prop(el, "mono", "bool", True, stdset=False)
    return el


def combo(name, items, tip=None):
    el = W("QComboBox", name, items=items)
    if tip:
        prop(el, "accessibleName", "string", tip)
    return el


def search(name, ph):
    el = edit(name, ph)
    prop(el, "clearButtonEnabled", "bool", True)
    return el


def save(root_cls, root, filename, buttongroups=(), connections=()):
    ui = ET.Element("ui", {"version": "4.0"})
    ET.SubElement(ui, "class").text = root_cls
    ui.append(root)
    ET.SubElement(ui, "resources")
    conns = ET.SubElement(ui, "connections")
    for s, sig, r, slot in connections:
        c = ET.SubElement(conns, "connection")
        ET.SubElement(c, "sender").text = s
        ET.SubElement(c, "signal").text = sig
        ET.SubElement(c, "receiver").text = r
        ET.SubElement(c, "slot").text = slot
    if buttongroups:
        bg = ET.SubElement(ui, "buttongroups")
        for g in buttongroups:
            ET.SubElement(bg, "buttongroup", {"name": g})
    ET.indent(ui, space=" ")
    data = '<?xml version="1.0" encoding="UTF-8"?>\n' + ET.tostring(ui, encoding="unicode") + "\n"
    with open(f"{OUT}/{filename}", "w", encoding="utf-8") as fh:
        fh.write(data)



def seg(name, buttons, group):
    lay = L("QHBoxLayout", name + "Layout", [
        W("QToolButton", bn, text=bt, bools={"checkable": True, "checked": i == 0, "autoExclusive": False}, group=group)
        for i, (bn, bt) in enumerate(buttons)
    ], spacing=2, margins=(2, 2, 2, 2))
    return frame(name, lay, role="segmented")

M0 = (0, 0, 0, 0)

# =====================================================================
# MySqlConnectionDialog
# =====================================================================
def group_frame(name, rows):
    g = L("QGridLayout", name + "Layout", rows, spacing=10, margins=(12, 12, 12, 12), grid=True)
    prop(g, "columnMinimumWidth", "string", "")  # placeholder removed below
    g.remove(g.find("property[@name='columnMinimumWidth']"))
    return frame(name, g, role="group")


basic = group_frame("basicGroup", [
    (label("nameLabel", "名前", True), 0, 0, 1, 1),
    (edit("nameEdit", "一覧に表示する名前"), 0, 1, 1, 3),
    (label("labelLabel", "ラベル", True), 1, 0, 1, 1),
    (L("QHBoxLayout", "labelButtonsLayout", [
        W("QToolButton", "labelLocalButton", text="Local", bools={"checkable": True, "checked": True}, group="labelGroup", strings={"accessibleName": "ラベル: Local"}),
        W("QToolButton", "labelDevelopmentButton", text="Development", bools={"checkable": True}, group="labelGroup", strings={"accessibleName": "ラベル: Development"}),
        W("QToolButton", "labelStagingButton", text="Staging", bools={"checkable": True}, group="labelGroup", strings={"accessibleName": "ラベル: Staging"}),
        W("QToolButton", "labelProductionButton", text="Production", bools={"checkable": True}, group="labelGroup", strings={"accessibleName": "ラベル: Production"}),
        spacer("labelSpacer"),
    ], spacing=6), 1, 1, 1, 3),
])

ssl_keys = L("QHBoxLayout", "sslKeysLayout", [
    btn("sslKeyButton", "Key…"),
    btn("sslCertButton", "Cert…"),
    btn("sslCaButton", "CA Cert…"),
    W("QToolButton", "sslClearButton", text="−", tip="SSL 鍵をクリア", min=(28, 26)),
], spacing=6)

conn = group_frame("connectionGroup", [
    (combo("hostTypeCombo", ["Host/IP", "Socket"], "接続方式"), 0, 0, 1, 1),
    (edit("hostEdit", "127.0.0.1", mono=True), 0, 1, 1, 1),
    (label("portLabel", "ポート", True), 0, 2, 1, 1),
    (W("QLineEdit", "portEdit", ph="3306", max=(76, 16777215)), 0, 3, 1, 1),
    (label("userLabel", "ユーザー", True), 1, 0, 1, 1),
    (edit("userEdit", "ユーザー名"), 1, 1, 1, 3),
    (label("passwordLabel", "パスワード", True), 2, 0, 1, 1),
    (edit("passwordEdit", "パスワード", password=True), 2, 1, 1, 3),
    (label("databaseLabel", "データベース", True), 3, 0, 1, 1),
    (edit("databaseEdit", "データベース名"), 3, 1, 1, 3),
    (label("sslModeLabel", "SSL モード", True), 4, 0, 1, 1),
    (combo("sslModeCombo", ["PREFERRED", "DISABLED", "REQUIRED", "VERIFY_CA", "VERIFY_IDENTITY"], "SSL モード"), 4, 1, 1, 3),
    (label("sslKeysLabel", "SSL 鍵", True), 5, 0, 1, 1),
    (ssl_keys, 5, 1, 1, 3),
])

ssh_head = L("QHBoxLayout", "sshHeaderLayout", [
    W("QPushButton", "sshToggleButton", text="SSH 経由で接続", bools={"checkable": True, "checked": True, "autoDefault": False}),
    combo("sshVersionCombo", ["SSH 0.11", "SSH 0.12", "SSH 0.9.5"], "SSH ライブラリのバージョン"),
    spacer("sshHeaderSpacer"),
], spacing=6)

ssh_key_row = L("QVBoxLayout", "sshKeyColumn", [
    L("QHBoxLayout", "sshKeyRow", [
        W("QCheckBox", "sshUseKeyCheck", text="SSH 鍵を使う"),
        W("QPushButton", "sshKeyButton", text="秘密鍵を読み込む…", bools={"enabled": False, "autoDefault": False}, policy=("Expanding", "Fixed")),
        W("QToolButton", "sshKeyClearButton", text="−", tip="秘密鍵をクリア", min=(28, 26), bools={"enabled": False}),
    ], spacing=6),
    W("QLabel", "sshHintLabel", text="秘密鍵が空の場合は ~/.ssh/config の設定を使います", role="hint"),
], spacing=4)

ssh = group_frame("sshGroup", [
    (label("sshHostLabel", "サーバー", True), 0, 0, 1, 1),
    (edit("sshHostEdit", "bastion.example.com", mono=True), 0, 1, 1, 1),
    (label("sshPortLabel", "ポート", True), 0, 2, 1, 1),
    (W("QLineEdit", "sshPortEdit", ph="22", max=(76, 16777215)), 0, 3, 1, 1),
    (label("sshUserLabel", "ユーザー", True), 1, 0, 1, 1),
    (edit("sshUserEdit", "ユーザー名"), 1, 1, 1, 3),
    (label("sshPasswordLabel", "パスワード", True), 2, 0, 1, 1),
    (edit("sshPasswordEdit", "パスワード", password=True), 2, 1, 1, 3),
    (ssh_key_row, 3, 1, 1, 3),
])

scroll_contents = with_layout(W("QWidget", "scrollContents"), L("QVBoxLayout", "scrollLayout", [
    W("QLabel", "titleLabel", text="MySQL 接続の新規登録", role="title"),
    basic, conn, ssh_head, ssh, spacer("scrollSpacer", horizontal=False),
], spacing=12, margins=(16, 14, 16, 14)))
scroll = W("QScrollArea", "scrollArea", bools={"widgetResizable": True}, enum={"frameShape": "QFrame::NoFrame"})
scroll.append(scroll_contents)

footer = frame("footer", L("QHBoxLayout", "footerLayout", [
    spacer("footerSpacer"),
    btn("testButton", "テスト"),
    btn("saveButton", "保存"),
    btn("connectButton", "接続", primary=True, default=True),
], spacing=8, margins=(16, 10, 16, 10)), role="footer")

dlg = W("QDialog", "MySqlConnectionDialog", strings={"windowTitle": "MySQL 接続"}, bools={"modal": True})
prop(dlg, "geometry", "rect", (0, 0, 520, 780))
dlg.append(L("QVBoxLayout", "rootLayout", [scroll, footer], spacing=0, margins=M0))
save("MySqlConnectionDialog", dlg, "MySqlConnectionDialog.ui", buttongroups=["labelGroup"])

# =====================================================================
# OpenDatabaseDialog
# =====================================================================
odlg = W("QDialog", "OpenDatabaseDialog", strings={"windowTitle": "データベースを開く"}, bools={"modal": True})
prop(odlg, "geometry", "rect", (0, 0, 440, 420))
odlg.append(L("QVBoxLayout", "rootLayout", [
    with_layout(W("QWidget", "header"), L("QVBoxLayout", "headerLayout", [
        W("QLabel", "titleLabel", text="データベースを開く", role="title", set={"alignment": "Qt::AlignCenter"}),
        search("searchEdit", "データベースを検索…"),
    ], spacing=10, margins=(16, 14, 16, 10))),
    W("QListView", "databaseList",
      set={"editTriggers": "QAbstractItemView::NoEditTriggers"},
      enum={"selectionMode": "QAbstractItemView::SingleSelection"},
      bools={"uniformItemSizes": True}),
    frame("footer", L("QHBoxLayout", "footerLayout", [
        btn("cancelButton", "キャンセル"),
        spacer("footerSpacer"),
        btn("newDatabaseButton", "新規…"),
        btn("openButton", "開く", primary=True, default=True),
    ], spacing=8, margins=(16, 12, 16, 12)), role="footer"),
], spacing=0, margins=M0))
save("OpenDatabaseDialog", odlg, "OpenDatabaseDialog.ui",
     connections=[("cancelButton", "clicked()", "OpenDatabaseDialog", "reject()")])

# =====================================================================
# FilterRowWidget
# =====================================================================
fw = W("QWidget", "FilterRowWidget")
prop(fw, "geometry", "rect", (0, 0, 900, 30))
fw.append(L("QHBoxLayout", "rootLayout", [
    W("QCheckBox", "enabledCheck", bools={"checked": True}, strings={"toolTip": "この条件を使う", "accessibleName": "この条件を使う"}),
    W("QComboBox", "columnCombo", min=(150, 26), strings={"accessibleName": "列"}),
    W("QComboBox", "operatorCombo", min=(190, 26), strings={"accessibleName": "条件"}),
    W("QLineEdit", "valueEdit", ph="値", strings={"accessibleName": "値"}, policy=("Expanding", "Fixed")),
    btn("applyButton", "適用"),
    W("QToolButton", "removeButton", text="−", tip="この条件を削除", min=(28, 26)),
    W("QToolButton", "addButton", text="＋", tip="条件を追加", min=(28, 26)),
], spacing=6, margins=M0))
save("FilterRowWidget", fw, "FilterRowWidget.ui")

# =====================================================================
# MainWindow
# =====================================================================
mw = W("QMainWindow", "MainWindow", strings={"windowTitle": "MySQL Client"})
prop(mw, "geometry", "rect", (0, 0, 1280, 800))

# ---- toolbar content (as a widget placed into the toolbar from code is not
#      possible in .ui, so the toolbar row is the first child of the central widget)
toolbar = frame("toolBarRow", L("QHBoxLayout", "toolBarLayout", [
    frame("paneGroup", L("QHBoxLayout", "paneGroupLayout", [
        tb("toggleLeftPaneButton", "左ペインの表示切替", checkable=True, checked=True),
        tb("toggleBottomPaneButton", "下ペインの表示切替", checkable=True, checked=True),
        tb("toggleRightPaneButton", "右ペインの表示切替", checkable=True, checked=True),
    ], spacing=2, margins=(3, 2, 3, 2)), role="toolGroup"),
    frame("changeGroup", L("QHBoxLayout", "changeGroupLayout", [
        tb("stopButton", "クエリを停止", enabled=False),
        tb("commitButton", "変更をコミット", enabled=False),
        tb("previewButton", "変更をプレビュー", text="Prev", enabled=False, w=40),
    ], spacing=2, margins=(3, 2, 3, 2)), role="toolGroup"),
    frame("dbGroup", L("QHBoxLayout", "dbGroupLayout", [
        tb("openDatabaseButton", "データベースを開く（Ctrl+K）"),
        tb("sqlEditorButton", "SQL エディタ", text="SQL", w=36),
    ], spacing=2, margins=(3, 2, 3, 2)), role="toolGroup"),
    W("QLabel", "statusLabel", text="LOCAL | MySQL 8.4.3 : TLSv1.3 : MySQL8", role="status",
      policy=("Expanding", "Fixed"), min=(0, 30)),
], spacing=8, margins=(10, 8, 10, 8)), role="toolbar")

# ---- left pane
left_items_page = with_layout(W("QWidget", "itemsPage"), L("QVBoxLayout", "itemsPageLayout", [
    W("QStackedWidget", "itemsStack"),
], spacing=0, margins=M0))
items_stack = left_items_page.find(".//widget[@name='itemsStack']")
items_stack.append(with_layout(W("QWidget", "itemsEmptyPage"), L("QVBoxLayout", "itemsEmptyLayout", [
    W("QLabel", "itemsEmptyLabel", text="データベースが選択されていません。\nCtrl + K で選択してください", role="empty",
      set={"alignment": "Qt::AlignCenter"}, bools={"wordWrap": True}),
], margins=(16, 0, 16, 0))))
items_stack.append(with_layout(W("QWidget", "itemsTreePage"), L("QVBoxLayout", "itemsTreeLayout", [
    W("QTreeView", "objectTree", bools={"headerHidden": True, "uniformRowHeights": True},
      set={"editTriggers": "QAbstractItemView::NoEditTriggers"},
      enum={"selectionMode": "QAbstractItemView::ExtendedSelection", "contextMenuPolicy": "Qt::CustomContextMenu"}),
], spacing=0, margins=M0)))

left = with_layout(W("QWidget", "leftPane", min=(200, 0)), L("QVBoxLayout", "leftPaneLayout", [
    seg("leftTabs", [("leftItemsTab", "アイテム"), ("leftQueriesTab", "クエリ"), ("leftHistoryTab", "履歴")], "leftTabGroup"),
    search("leftSearchEdit", "テーブルを検索"),
    W("QStackedWidget", "leftStack"),
    frame("leftFooter", L("QHBoxLayout", "leftFooterLayout", [
        tb("newObjectButton", "新規作成", text="＋"),
        tb("newObjectMenuButton", "作成する種類を選ぶ", w=20),
        spacer("leftFooterSpacer"),
    ], spacing=2, margins=(8, 3, 8, 3)), role="paneFooter"),
], spacing=6, margins=(8, 8, 8, 0)))
left_stack = left.find(".//widget[@name='leftStack']")
left_stack.append(left_items_page)
left_stack.append(with_layout(W("QWidget", "queriesPage"), L("QVBoxLayout", "queriesLayout", [W("QListView", "savedQueryList")], margins=M0)))
left_stack.append(with_layout(W("QWidget", "historyPage"), L("QVBoxLayout", "historyLayout", [W("QListView", "historyList")], margins=M0)))

# ---- center: table page
filter_bar = with_layout(W("QFrame", "filterBar", enum={"frameShape": "QFrame::NoFrame"}, role="filterBar"),
    L("QVBoxLayout", "filterBarLayout", [
        L("QVBoxLayout", "filterRowsLayout", [], spacing=6),
        L("QHBoxLayout", "filterActionsLayout", [
            tb("filterSettingsButton", "フィルターの設定"),
            btn("filterExportButton", "エクスポート"),
            btn("filterSqlButton", "SQL"),
            W("QLabel", "filterShortcutsLabel", role="hint", policy=("Expanding", "Fixed"),
              text="表示: Ctrl+F　追加: Ctrl+I　削除: Ctrl+Shift+I　すべて適用: Ctrl+Enter　上へ: Ctrl+↑　下へ: Ctrl+↓"),
            btn("filterClearButton", "クリア"),
            W("QToolButton", "filterApplyAllButton", text="すべて適用", primary=True,
              enum={"popupMode": "QToolButton::MenuButtonPopup"}, min=(110, 26)),
        ], spacing=6),
    ], spacing=6, margins=(10, 8, 10, 8)))
prop(filter_bar, "visible", "bool", False)

structure_header = with_layout(W("QFrame", "structureHeader", enum={"frameShape": "QFrame::NoFrame"}),
    L("QHBoxLayout", "structureHeaderLayout", [
        label("structureNameLabel", "名前"),
        W("QLineEdit", "structureNameEdit", bools={"readOnly": True}, max=(200, 16777215)),
        label("primaryKeyLabel", "主キー"),
        W("QLineEdit", "primaryKeyEdit", bools={"readOnly": True}, max=(140, 16777215)),
        spacer("structureHeaderSpacer"),
        W("QLineEdit", "columnSearchEdit", ph="列を検索", max=(200, 16777215), bools={"clearButtonEnabled": True}),
    ], spacing=10, margins=(10, 8, 10, 8)))
prop(structure_header, "visible", "bool", False)

index_header = with_layout(W("QFrame", "indexHeader", enum={"frameShape": "QFrame::NoFrame"}),
    L("QHBoxLayout", "indexHeaderLayout", [
        label("indexNameLabel", "名前"),
        W("QLineEdit", "indexNameEdit", bools={"readOnly": True}),
        W("QLineEdit", "indexSearchEdit", ph="インデックスを検索", max=(200, 16777215), bools={"clearButtonEnabled": True}),
    ], spacing=10, margins=(10, 8, 10, 8)))
prop(index_header, "visible", "bool", False)

table_page = with_layout(W("QWidget", "tablePage"), L("QVBoxLayout", "tablePageLayout", [
    frame("tableHeader", L("QHBoxLayout", "tableHeaderLayout", [
        tb("backButton", "戻る"),
        tb("forwardButton", "進む", enabled=False),
        W("QLabel", "tableTitleLabel", text="orders", role="titlePill", policy=("Expanding", "Fixed"),
          set={"alignment": "Qt::AlignCenter"}, min=(0, 24)),
        tb("splitViewButton", "画面を分割"),
    ], spacing=4, margins=(8, 5, 8, 5)), role="paneHeader"),
    filter_bar,
    structure_header,
    index_header,
    W("QTableView", "dataTable", bools={"alternatingRowColors": True},
      enum={"selectionMode": "QAbstractItemView::ExtendedSelection",
            "selectionBehavior": "QAbstractItemView::SelectRows",
            "contextMenuPolicy": "Qt::CustomContextMenu"}),
    frame("tableFooter", L("QHBoxLayout", "tableFooterLayout", [
        seg("subTabs", [("dataTabButton", "データ"), ("structureTabButton", "構造"), ("indexTabButton", "インデックス")], "subTabGroup"),
        btn("addRowButton", "＋ 行"),
        W("QLabel", "rowCountLabel", text="1–10 / 10 行", role="hint", policy=("Expanding", "Fixed"),
          set={"alignment": "Qt::AlignCenter"}),
        tb("toggleFilterButton", "フィルター（Ctrl+F）", checkable=True),
        btn("columnsButton", "列"),
        tb("prevPageButton", "前のページ", enabled=False),
        tb("rowFilterSettingsButton", "絞り込み"),
        tb("nextPageButton", "次のページ", enabled=False),
        btn("triggersButton", "トリガー"),
        btn("ddlButton", "DDL"),
    ], spacing=8, margins=(8, 5, 8, 5)), role="paneFooter"),
], spacing=0, margins=M0))

empty_page = with_layout(W("QWidget", "emptyPage"), L("QVBoxLayout", "emptyPageLayout", [
    spacer("emptyTopSpacer", horizontal=False),
    W("QLabel", "emptyIconLabel", set={"alignment": "Qt::AlignCenter"}, min=(0, 72)),
    W("QLabel", "emptyTextLabel", text="データベースが選択されていません", role="empty", set={"alignment": "Qt::AlignCenter"}),
    L("QHBoxLayout", "emptyButtonLayout", [spacer("emptyL"), btn("emptyOpenDatabaseButton", "データベースを開く…"), spacer("emptyR")]),
    spacer("emptyBottomSpacer", horizontal=False),
], spacing=14))

query_page = with_layout(W("QWidget", "query1Page"), L("QVBoxLayout", "query1Layout", [
    frame("sqlToolbar", L("QHBoxLayout", "sqlToolbarLayout", [
        btn("runButton", "実行", primary=True),
        btn("runCurrentButton", "カーソル位置の文を実行"),
        btn("formatButton", "整形"),
        spacer("sqlToolbarSpacer"),
        btn("saveQueryButton", "保存…"),
    ], spacing=6, margins=(8, 5, 8, 5)), role="paneHeader"),
    W("QSplitter", "sqlSplitter", enum={"orientation": "Qt::Vertical"}, bools={"childrenCollapsible": False}),
    frame("resultFooter", L("QHBoxLayout", "resultFooterLayout", [
        W("QLabel", "resultInfoLabel", text="4 行　9 ms", role="hint"),
        spacer("resultFooterSpacer"),
        btn("exportButton", "エクスポート…"),
    ], spacing=12, margins=(10, 4, 10, 4)), role="paneFooter"),
], spacing=0, margins=M0))
ta = ET.SubElement(query_page, "attribute", {"name": "title"})
ET.SubElement(ta, "string").text = "クエリ 1"
sql_split = query_page.find(".//widget[@name='sqlSplitter']")
ed = W("QPlainTextEdit", "sqlEditor", min=(0, 170), enum={"lineWrapMode": "QPlainTextEdit::NoWrap"})
prop(ed, "mono", "bool", True, stdset=False)
sql_split.append(ed)
sql_split.append(W("QTableView", "resultTable", bools={"alternatingRowColors": True}))
query_tabs = W("QTabWidget", "queryTabs", bools={"tabsClosable": True, "documentMode": True, "movable": True})
query_tabs.append(query_page)
sql_page = with_layout(W("QWidget", "sqlPage"), L("QVBoxLayout", "sqlPageLayout", [query_tabs], spacing=0, margins=M0))

center_stack = W("QStackedWidget", "centerStack")
center_stack.append(empty_page)
center_stack.append(table_page)
center_stack.append(sql_page)

console = with_layout(W("QWidget", "consolePane", min=(0, 90)), L("QVBoxLayout", "consoleLayout", [
    W("QPlainTextEdit", "consoleLog", bools={"readOnly": True},
      strings={"placeholderText": "コンソールログ：クエリを実行するか、テーブルを選択するとログが表示されます"}),
    frame("consoleFooter", L("QHBoxLayout", "consoleFooterLayout", [
        tb("clearLogButton", "ログを消去", w=24),
        W("QCheckBox", "syntaxHighlightCheck", text="シンタックスハイライト"),
        spacer("consoleFooterSpacer"),
    ], spacing=8, margins=(8, 3, 8, 3)), role="paneFooter"),
], spacing=0, margins=M0))
cl = console.find(".//widget[@name='consoleLog']")
prop(cl, "mono", "bool", True, stdset=False)

center_split = W("QSplitter", "centerSplitter", enum={"orientation": "Qt::Vertical"}, bools={"childrenCollapsible": False})
center_split.append(center_stack)
center_split.append(console)

# ---- right pane
details_page = with_layout(W("QWidget", "detailsPage"), L("QVBoxLayout", "detailsLayout", [
    L("QHBoxLayout", "detailSearchLayout", [
        search("detailSearchEdit", "項目を検索"),
        tb("detailSettingsButton", "表示設定"),
    ], spacing=6),
    W("QScrollArea", "detailScroll", bools={"widgetResizable": True}, enum={"frameShape": "QFrame::NoFrame"}),
], spacing=8, margins=M0))
ds = details_page.find(".//widget[@name='detailScroll']")
ds.append(with_layout(W("QWidget", "detailForm"), L("QVBoxLayout", "detailFormLayout", [
    W("QLabel", "noRowLabel", text="行が選択されていません", role="empty", set={"alignment": "Qt::AlignCenter"}),
], spacing=10, margins=(2, 0, 2, 10))))

assistant_page = with_layout(W("QWidget", "assistantPage"), L("QVBoxLayout", "assistantLayout", [
    W("QLabel", "assistantIntroLabel", text="選択中のテーブルについて質問したり、\nSQL の作成を頼めます", role="empty",
      set={"alignment": "Qt::AlignCenter"}, bools={"wordWrap": True}, policy=("Preferred", "Expanding")),
    W("QPlainTextEdit", "assistantInput", strings={"placeholderText": "質問を入力…"}, max=(16777215, 64)),
    btn("assistantSendButton", "送信", primary=True),
], spacing=8, margins=M0))

right_stack = W("QStackedWidget", "rightStack")
right_stack.append(details_page)
right_stack.append(assistant_page)
right = with_layout(W("QWidget", "rightPane", min=(200, 0)), L("QVBoxLayout", "rightPaneLayout", [
    seg("rightTabs", [("detailsTabButton", "詳細"), ("assistantTabButton", "アシスタント")], "rightTabGroup"),
    right_stack,
], spacing=6, margins=(8, 8, 8, 8)))

main_split = W("QSplitter", "mainSplitter", enum={"orientation": "Qt::Horizontal"}, bools={"childrenCollapsible": False})
main_split.append(left)
main_split.append(center_split)
main_split.append(right)

central = with_layout(W("QWidget", "centralWidget"), L("QVBoxLayout", "centralLayout", [
    toolbar, main_split,
], spacing=0, margins=M0))
mw.append(central)
save("MainWindow", mw, "MainWindow.ui", buttongroups=["leftTabGroup", "subTabGroup", "rightTabGroup"])
print("ok")
