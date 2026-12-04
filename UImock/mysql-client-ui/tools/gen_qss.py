"""Generate dark.qss / light.qss from a single template."""
import sys

OUT = sys.argv[1]

THEMES = {
    "dark": dict(window="#232629", base="#1b1e20", alt="#202326", panel="#2a2e32", border="#3b4045",
                 inputBorder="#4b5157", button="#31363b", text="#e6e6e6", sub="#a9adb2", gutter="#7d8287",
                 hl="#3d7ac7", hlSoft="#25374d", danger="#ff8a82",
                 segOn="#3b4045", segOnText="#ffffff",
                 local="#1f3a27;#8fd6a2;#2f5c3c", development="#173b39;#7fd8cf;#265e5a",
                 staging="#1c3150;#9cc2ff;#2d4b78", production="#4a1f1f;#ffa49e;#733030"),
    "light": dict(window="#efefef", base="#ffffff", alt="#f6f6f6", panel="#f3f3f3", border="#c4c4c4",
                  inputBorder="#a8a8a8", button="#f7f7f7", text="#1f1f1f", sub="#5a5a5a", gutter="#767676",
                  hl="#2f6fb7", hlSoft="#e3edf9", danger="#b3261e",
                  segOn="#ffffff", segOnText="#1f1f1f",
                  local="#e6f4ea;#1e6b35;#9fd0ad", development="#e3f4f2;#11625b;#93cfc8",
                  staging="#e6eefb;#1d4f96;#a5c0ea", production="#fdeceb;#a3221b;#eeaaa5"),
}

TEMPLATE = r"""/* ============================================================
   MySQL Client — {name} theme
   Generated from the design tokens in SPEC.md §1. Do not edit by hand:
   change gen_qss.py / the tokens and regenerate both themes.
   ============================================================ */

* {{
    font-size: 13px;
}}

QWidget {{
    background-color: {window};
    color: {text};
    selection-background-color: {hl};
    selection-color: #ffffff;
}}

QToolTip {{
    background-color: {panel};
    color: {text};
    border: 1px solid {inputBorder};
    padding: 4px 6px;
}}

/* ---------- 文字の役割（dynamic property "role"） ---------- */
QLabel[role="title"] {{ font-size: 14px; font-weight: 700; }}
QLabel[role="hint"]  {{ color: {sub}; font-size: 11px; }}
QLabel[role="empty"] {{ color: {sub}; font-size: 12px; }}
QLabel[role="titlePill"] {{
    background-color: {panel};
    border-radius: 4px;
    font-family: "JetBrains Mono", monospace;
    font-size: 12px;
}}
QLabel[role="status"] {{
    max-height: 30px;
    border-radius: 5px;
    padding: 0 12px;
    font-family: "JetBrains Mono", monospace;
    font-size: 12px;
    font-weight: 500;
}}
QLabel[role="status"][label="local"]       {{ background: {local_bg}; color: {local_fg}; border: 1px solid {local_bd}; }}
QLabel[role="status"][label="development"] {{ background: {development_bg}; color: {development_fg}; border: 1px solid {development_bd}; }}
QLabel[role="status"][label="staging"]     {{ background: {staging_bg}; color: {staging_fg}; border: 1px solid {staging_bd}; }}
QLabel[role="status"][label="production"]  {{ background: {production_bg}; color: {production_fg}; border: 1px solid {production_bd}; }}

/* ---------- 枠・区切り ---------- */
QFrame[role="toolbar"]    {{ border-bottom: 1px solid {border}; }}
QFrame[role="footer"]     {{ border-top: 1px solid {border}; }}
QFrame[role="paneHeader"] {{ border-bottom: 1px solid {border}; }}
QFrame[role="paneFooter"] {{ border-top: 1px solid {border}; }}
QFrame[role="filterBar"]  {{ border-bottom: 1px solid {border}; }}
QFrame[role="group"] {{
    background-color: {panel};
    border: 1px solid {border};
    border-radius: 4px;
}}
QFrame[role="group"] QLabel {{ background: transparent; color: {sub}; }}
QFrame[role="toolGroup"] {{
    background-color: {button};
    border: 1px solid {border};
    border-radius: 5px;
    min-height: 30px;
    max-height: 30px;
}}
QFrame[role="segmented"] {{
    background-color: {panel};
    border-radius: 4px;
}}

QSplitter::handle {{ background-color: {border}; }}
QSplitter::handle:horizontal {{ width: 1px; }}
QSplitter::handle:vertical   {{ height: 1px; }}

/* ---------- 入力 ---------- */
QLineEdit, QPlainTextEdit, QTextEdit {{
    background-color: {base};
    color: {text};
    border: 1px solid {inputBorder};
    border-radius: 3px;
    padding: 0 8px;
    min-height: 24px;
}}
QPlainTextEdit, QTextEdit {{ padding: 6px 8px; }}
QLineEdit:focus, QPlainTextEdit:focus {{ border-color: {hl}; }}
QLineEdit:disabled, QPlainTextEdit:disabled {{ color: {gutter}; background-color: {window}; }}
QLineEdit[readOnly="true"] {{ font-family: "JetBrains Mono", monospace; font-size: 12px; }}
QLineEdit[mono="true"], QPlainTextEdit[mono="true"] {{ font-family: "JetBrains Mono", monospace; }}
QPlainTextEdit#sqlEditor {{ border: none; border-radius: 0; font-size: 12.5px; }}
QPlainTextEdit#consoleLog {{ border: none; border-radius: 0; font-size: 11.5px; }}

QComboBox {{
    background-color: {button};
    color: {text};
    border: 1px solid {inputBorder};
    border-radius: 3px;
    padding: 0 22px 0 8px;
    min-height: 24px;
}}
QComboBox:disabled {{ color: {gutter}; }}
QComboBox::drop-down {{ border: none; width: 20px; }}
QComboBox QAbstractItemView {{
    background-color: {panel};
    border: 1px solid {inputBorder};
    selection-background-color: {hl};
    outline: none;
}}

QCheckBox {{ spacing: 6px; background: transparent; }}
QCheckBox::indicator {{
    width: 14px; height: 14px;
    border: 1px solid {inputBorder};
    border-radius: 3px;
    background-color: {base};
}}
QCheckBox::indicator:checked {{ background-color: {hl}; border-color: {hl}; }}
QCheckBox:disabled {{ color: {gutter}; }}

/* ---------- ボタン ---------- */
QPushButton {{
    background-color: {button};
    color: {text};
    border: 1px solid {inputBorder};
    border-radius: 3px;
    padding: 0 12px;
    min-height: 26px;
    font-size: 12px;
}}
QPushButton:hover    {{ border-color: {hl}; }}
QPushButton:disabled {{ color: {gutter}; border-color: {border}; }}
QPushButton[primary="true"], QToolButton[primary="true"] {{
    background-color: {hl};
    border-color: {hl};
    color: #ffffff;
    font-weight: 500;
}}
QPushButton[primary="true"]:disabled {{ background-color: {panel}; border-color: {inputBorder}; color: {gutter}; }}
QPushButton:checked {{ background-color: {hl}; border-color: {hl}; color: #ffffff; }}
QFrame[role="footer"] QPushButton {{ min-height: 28px; padding: 0 16px; font-size: 13px; }}

QToolButton {{
    background: transparent;
    color: {text};
    border: none;
    border-radius: 3px;
    min-height: 26px;
}}
QToolButton:hover    {{ background-color: {panel}; }}
QToolButton:disabled {{ color: {gutter}; background: transparent; }}
QToolButton:checked  {{ background-color: {panel}; }}
QFrame[role="toolGroup"] QToolButton:checked {{ background-color: {hlSoft}; }}
QToolButton#previewButton, QToolButton#sqlEditorButton {{ font-size: 10px; font-weight: 700; }}
QToolButton[popupMode="1"] {{ padding-right: 18px; }}

/* セグメント（アイテム/クエリ/履歴、詳細/アシスタント） */
QFrame[role="segmented"] QToolButton {{
    padding: 0 12px; min-height: 22px; font-size: 12px; color: {sub};
}}
QFrame[role="segmented"] QToolButton:checked {{ background-color: {segOn}; color: {segOnText}; }}
/* 下部のデータ/構造/インデックスは選択中を強調色で塗る */
QFrame#subTabs QToolButton:checked {{ background-color: {hl}; color: #ffffff; }}

/* DB 種類のタイル（S2） */
QToolButton#typeMySqlButton, QToolButton#typePostgresButton, QToolButton#typeSqliteButton {{
    background-color: {base};
    border: 1px solid {inputBorder};
    border-radius: 4px;
}}
QToolButton#typeMySqlButton:checked, QToolButton#typePostgresButton:checked, QToolButton#typeSqliteButton:checked {{
    background-color: {hlSoft};
    border: 2px solid {hl};
}}

/* 環境ラベルのボタン（S3） */
QToolButton#labelLocalButton, QToolButton#labelDevelopmentButton,
QToolButton#labelStagingButton, QToolButton#labelProductionButton {{
    background-color: {button}; color: {sub};
    border: 1px solid {inputBorder}; border-radius: 3px;
    padding: 0 10px; min-height: 22px; font-size: 12px; font-weight: 500;
}}
QToolButton#labelLocalButton:checked       {{ background: {local_bg}; color: {local_fg}; border: 2px solid {local_bd}; }}
QToolButton#labelDevelopmentButton:checked {{ background: {development_bg}; color: {development_fg}; border: 2px solid {development_bd}; }}
QToolButton#labelStagingButton:checked     {{ background: {staging_bg}; color: {staging_fg}; border: 2px solid {staging_bd}; }}
QToolButton#labelProductionButton:checked  {{ background: {production_bg}; color: {production_fg}; border: 2px solid {production_bd}; }}

/* ---------- 一覧・ツリー・表 ---------- */
QTreeView, QListView, QTableView {{
    background-color: {base};
    alternate-background-color: {alt};
    color: {text};
    border: 1px solid {border};
    outline: none;
    font-size: 12px;
}}
QTreeView::item, QListView::item {{ min-height: 24px; }}
QTreeView::item:selected, QListView::item:selected, QTableView::item:selected {{
    background-color: {hl};
    color: #ffffff;
}}
QTreeView#objectTree, QTableView#dataTable, QTableView#resultTable {{
    font-family: "JetBrains Mono", monospace;
    border: none;
}}
QTableView {{ gridline-color: {border}; }}
QHeaderView::section {{
    background-color: {panel};
    color: {text};
    border: none;
    border-right: 1px solid {border};
    border-bottom: 1px solid {border};
    padding: 0 8px;
    min-height: 26px;
    font-weight: 500;
}}
QHeaderView::section:vertical {{ color: {gutter}; padding: 0 6px; font-weight: 400; }}
QTableCornerButton::section {{ background-color: {panel}; border: none; }}

/* ---------- タブ（クエリタブ） ---------- */
QTabWidget::pane {{ border: none; border-top: 1px solid {border}; }}
QTabBar::tab {{
    background: transparent;
    color: {sub};
    padding: 5px 12px;
    border: 1px solid transparent;
    border-bottom: none;
    border-top-left-radius: 4px;
    border-top-right-radius: 4px;
    font-size: 12px;
}}
QTabBar::tab:selected {{ background-color: {base}; color: {text}; border-color: {border}; }}

/* ---------- メニュー（右クリック） ---------- */
QMenu {{
    background-color: {panel};
    border: 1px solid {inputBorder};
    border-radius: 5px;
    padding: 4px;
    font-size: 12px;
}}
QMenu::item {{ padding: 5px 24px 5px 10px; border-radius: 3px; }}
QMenu::item:selected {{ background-color: {hl}; color: #ffffff; }}
QMenu::item:disabled {{ color: {sub}; font-size: 11px; }}
QMenu::separator {{ height: 1px; background: {border}; margin: 4px 6px; }}
/* 危険操作: QAction に setProperty("danger", true) ではなく、
   QWidgetAction を使うか、メニュー項目のフォント色をコードで設定する。
   色の値: {danger} */

/* ---------- スクロールバー ---------- */
QScrollBar:vertical, QScrollBar:horizontal {{ background: transparent; border: none; }}
QScrollBar:vertical   {{ width: 10px; }}
QScrollBar:horizontal {{ height: 10px; }}
QScrollBar::handle {{ background: {inputBorder}; border-radius: 4px; min-height: 24px; min-width: 24px; }}
QScrollBar::add-line, QScrollBar::sub-line {{ width: 0; height: 0; }}
QScrollBar::add-page, QScrollBar::sub-page {{ background: transparent; }}

/* ---------- SQL エディタ: 補完ポップアップ ---------- */
QFrame#completionPopup {{
    background-color: {panel};
    border: 1px solid {inputBorder};
    border-radius: 5px;
}}
QListView#completionList {{ background: transparent; border: none; }}
QListView#completionList::item {{ border-radius: 3px; }}
QListView#completionList::item:selected {{ background-color: {hl}; color: #ffffff; }}

/* ---------- SQL エディタ: 検索・置換バー ---------- */
QFrame#findBar {{ border-bottom: 1px solid {border}; }}
QFrame#findBar QToolButton {{ min-height: 22px; min-width: 22px; padding: 0 3px; font-size: 11px; }}
QFrame#findBar QToolButton:checked {{ background-color: {hlSoft}; color: {text}; }}
QFrame#findBar QPushButton {{ min-height: 22px; padding: 0 10px; }}
QLineEdit#findEdit[invalid="true"] {{ border-color: {danger}; }}
QLabel#findCountLabel {{ color: {sub}; font-size: 11px; }}
QLabel#findCountLabel[invalid="true"] {{ color: {danger}; }}
"""

for name, t in THEMES.items():
    vals = dict(t, name=name)
    for lab in ("local", "development", "staging", "production"):
        bg, fg, bd = t[lab].split(";")
        vals[lab + "_bg"], vals[lab + "_fg"], vals[lab + "_bd"] = bg, fg, bd
    with open(f"{OUT}/{name}.qss", "w", encoding="utf-8") as fh:
        fh.write(TEMPLATE.format(**vals))
print("ok")
