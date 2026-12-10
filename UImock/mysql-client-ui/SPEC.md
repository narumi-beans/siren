# MySQL クライアント UI 仕様書（Qt Widgets / C++）

このドキュメントは、デザインキャンバスで確定した UI モックを実装するための仕様です。AI コーディングエージェント（Claude Code など）が読む前提で書いています。

- 対象: C++ / Qt 6 Widgets（Qt Quick は使わない）
- 対象 OS: Windows / macOS / Linux（ショートカットは Ctrl 表記。macOS では Qt の `QKeySequence` 標準キーにより ⌘ に読み替わる）
- テーマ: ダーク（既定）とライト。`qss/dark.qss` と `qss/light.qss` を切り替える
- 画面の .ui: `ui/` 配下（Qt Designer で開ける）
- 見た目の参照: `mock/` 配下の HTML（デザインキャンバスの元ソース）。キャンバス: https://claude.ai/artifact/2ursbytc4RQtSQ8SkrM6hV

---

## 0. 実装方針

1. 画面のレイアウトは `ui/*.ui` を `uic`（CMake の `AUTOUIC`）で取り込む。
2. 色・枠線・角丸は QSS に寄せ、C++ 側で色を直書きしない。例外は環境ラベル（Local など）の色で、`QStyledItemDelegate` で描くため C++ 側に配色表を持つ（§1.3）。
3. 一覧・ツリー・表は Model/View（`QStandardItemModel` または独自の `QAbstractItemModel`）を使い、絞り込みは `QSortFilterProxyModel` を使う。
4. 文言は日本語。`tr()` で囲み、将来の翻訳に備える。
5. モックにない機能は足さない。疑問点は §9 の未決事項を参照。

---

## 1. デザイントークン

### 1.1 色（ダーク / ライト）

| トークン | 用途 | ダーク | ライト |
|---|---|---|---|
| window | ウィンドウ背景、ツールバー | `#232629` | `#efefef` |
| base | 入力欄・一覧・表の背景 | `#1b1e20` | `#ffffff` |
| alt | 表の縞模様（偶数行） | `#202326` | `#f6f6f6` |
| panel | グループ枠の背景、ヘッダー、メニュー | `#2a2e32` | `#f3f3f3` |
| border | 区切り線、枠 | `#3b4045` | `#c4c4c4` |
| inputBorder | 入力欄・ボタンの枠 | `#4b5157` | `#a8a8a8` |
| button | ボタン背景 | `#31363b` | `#f7f7f7` |
| text | 本文 | `#e6e6e6` | `#1f1f1f` |
| sub | 補助テキスト、ラベル | `#a9adb2` | `#5a5a5a` |
| gutter | 行番号、無効状態 | `#7d8287` | `#767676` |
| highlight | 選択、主ボタン、フォーカス | `#3d7ac7` | `#2f6fb7` |
| highlightSoft | 選択中タイルの背景 | `#25374d` | `#e3edf9` |
| folder | グループのフォルダアイコン | `#d9a441` | `#b07d12` |
| danger | 削除などの危険操作の文字色 | `#ff8a82` | `#b3261e` |
| sqlKeyword | SQL キーワード | `#7fb2f0` | `#1f5fb3` |
| sqlString | SQL 文字列 | `#e0a96d` | `#9a4d00` |
| sqlNumber | SQL 数値・コメント | `#b8d68f` | `#2f7a1f` |

`QPalette` にも同じ値を設定しておく（`Window`, `Base`, `AlternateBase`, `Text`, `Button`, `ButtonText`, `Highlight`, `HighlightedText=#ffffff`, `PlaceholderText=sub`）。

### 1.2 文字

- 本文: システムフォント（日本語は Noto Sans JP 相当）、13px
- 補助・表・ツリー: 12px、小ラベル 11px
- 等幅（SQL、表のセル、テーブル名、ホスト）: JetBrains Mono 相当（なければ `QFontDatabase::FixedFont`）

### 1.3 環境ラベル

接続ごとに 1 つ付けるラベル。4 種類。

| 値 | 表示 | ダーク 背景 / 文字 / 枠 | ライト 背景 / 文字 / 枠 |
|---|---|---|---|
| `local` | Local | `#1f3a27` / `#8fd6a2` / `#2f5c3c` | `#e6f4ea` / `#1e6b35` / `#9fd0ad` |
| `development` | Development | `#173b39` / `#7fd8cf` / `#265e5a` | `#e3f4f2` / `#11625b` / `#93cfc8` |
| `staging` | Staging | `#1c3150` / `#9cc2ff` / `#2d4b78` | `#e6eefb` / `#1d4f96` / `#a5c0ea` |
| `production` | Production | `#4a1f1f` / `#ffa49e` / `#733030` | `#fdeceb` / `#a3221b` / `#eeaaa5` |

チップの形: 高さ 18px、左右パディング 8px、角丸 3px、枠線 1px、11px・中太。

### 1.4 寸法

- 標準の入力欄・ボタンの高さ: 26px（フッターボタンは 28px）
- 角丸: 入力欄・ボタン 3px、グループ枠 4px、ツールバーのボタングループとメニュー 5px、ダイアログ 6px
- 一覧・ツリーの行の高さ: 24〜28px

---

## 2. 画面一覧と遷移

| ID | 画面 | クラス | .ui | サイズ |
|---|---|---|---|---|
| S1 | 起動画面（接続一覧） | `ConnectionListWindow : QWidget` | `ConnectionListWindow.ui` | 420×600 |
| S2 | 新しい接続（DB 種類の選択） | `NewConnectionDialog : QDialog` | `NewConnectionDialog.ui` | 420×260 |
| S3 | 新規登録（MySQL 接続） | `MySqlConnectionDialog : QDialog` | `MySqlConnectionDialog.ui` | 520×780 |
| S4 | メイン画面（接続後） | `MainWindow : QMainWindow` | `MainWindow.ui` | 1280×800 |
| S4-D | データベースを開く | `OpenDatabaseDialog : QDialog` | `OpenDatabaseDialog.ui` | 440×420 |
| S4-F | フィルターの 1 行 | `FilterRowWidget : QWidget` | `FilterRowWidget.ui` | 可変幅 |

```
S1 ──[＋]──────────────▶ S2 ──[作成（MySQL）]──▶ S3 ──[接続]──▶ S4
 ▲                        │                       │
 └────────[キャンセル]────┘                       └─[保存]→ S1 に戻り一覧へ追加
S1 ──[接続をダブルクリック / Enter]──────────────────────────▶ S4
S4 ──[DB アイコン / Ctrl+K / SQL ボタン（DB 未選択時）]──▶ S4-D
```

- S2 で PostgreSQL / SQLite を選んだ場合の登録画面はまだない（§9）。
- S1 から S4 への遷移と、S3「接続」から S4 への遷移は、モック上はまだつないでいないが、上の図のとおりに実装する。

---

## 3. S1 起動画面（接続一覧）

### 3.1 構成

```
┌──────────────────────────────────────┐
│ [🔍 フィルター（名前・ラベル）    ] [＋][☀] │  ← 上部バー
├──────────────────────────────────────┤
│ ▾ 📁 Local (6)                         │
│     🛢 MySQL8 [Local]                  │  ← 名前のすぐ右にラベル
│     🛢 line-system [Production]        │
│ ▾ 📁 Spique (1)                        │
│ ▾ 📁 Sakiyomi (4)                      │
└──────────────────────────────────────┘
```

| objectName | ウィジェット | 内容 |
|---|---|---|
| `filterEdit` | QLineEdit | プレースホルダー「フィルター（名前・ラベル）」、先頭に虫めがねアイコン（`addAction(..., LeadingPosition)`）、`setClearButtonEnabled(true)` |
| `addButton` | QToolButton | ＋アイコン、ツールチップ「新しい接続を追加」→ S2 を開く |
| `themeButton` | QToolButton | ダーク時は太陽、ライト時は月。ツールチップ「ライトモードに切り替え」/「ダークモードに切り替え」 |
| `connectionTree` | QTreeView | ヘッダーなし（`header()->hide()`）、グループ＝親、接続＝子 |

### 3.2 振る舞い

- グループ行: ▾/▸、フォルダアイコン（folder 色）、太字の名前、薄い `(件数)`。クリックで開閉。
- 接続行: DB アイコン、名前、その直後に環境ラベルのチップ。`ConnectionItemDelegate : QStyledItemDelegate` で描画する。
- 選択行は highlight 背景・白文字。
- フィルター: `QSortFilterProxyModel` に `setRecursiveFilteringEnabled(true)`。名前・ラベル・グループ名を対象に、大文字小文字を区別しない部分一致で絞り込む。入力中はグループをすべて展開し、一致がなければ「一致する接続はありません」を一覧中央に表示する。
- ダブルクリックまたは Enter で接続し、S4 を開く。
- 接続データは `id, group, name, label(local|development|staging|production), dbType, host, port, user, database, ssl..., ssh...` を持つ。保存先は §9。

---

## 4. S2 新しい接続（DB 種類の選択）

```
┌ データベースの種類を選択 ───────────────────┐
│ ┌──────┐ ┌──────┐ ┌──────┐            │
│ │ 🛢    │ │ 🛢    │ │ 🛢    │            │
│ │MySQL │ │Postgre│ │SQLite│            │
│ └──────┘ └──────┘ └──────┘            │
├────────────────────────────────────────┤
│ [キャンセル]              [グループ追加] [作成] │
└────────────────────────────────────────┘
```

| objectName | ウィジェット | 内容 |
|---|---|---|
| `typeMySqlButton` / `typePostgresButton` / `typeSqliteButton` | QToolButton（checkable、`ToolButtonTextUnderIcon`、112px 高） | `QButtonGroup` で排他。選択時は枠 2px highlight、背景 highlightSoft |
| `cancelButton` | QPushButton | 閉じて S1 に戻る |
| `addGroupButton` | QPushButton | グループ名を入力する小ダイアログ（`QInputDialog`）を開く |
| `createButton` | QPushButton（default） | 種類が未選択の間は無効。MySQL 選択時は S3 を開く |

- アイコンは公式ロゴを使わず、色違いの DB アイコンにする（MySQL `#c46a1e`、PostgreSQL `#3a6aa8`、SQLite `#2f8a86` の角丸背景＋白い DB 図形）。

---

## 5. S3 新規登録（MySQL 接続）

スクロール可能な `QScrollArea` の中に 3 つのグループ枠（`QFrame`、panel 背景、border 枠、角丸 4px）を縦に並べる。ラベル列は右寄せ・幅 88px。

### 5.1 基本

| 項目 | objectName | ウィジェット |
|---|---|---|
| 名前 | `nameEdit` | QLineEdit（プレースホルダー「一覧に表示する名前」、初期フォーカス） |
| ラベル | `labelLocalButton` ほか 4 つ | checkable な QToolButton を `QButtonGroup` で排他。選択中はそのラベル色、未選択は button 色 |

### 5.2 接続

| 項目 | objectName | ウィジェット |
|---|---|---|
| 接続方式 | `hostTypeCombo` | QComboBox: `Host/IP` / `Socket`（Socket 時はホスト欄をソケットパス入力に切り替え、ポート欄を無効化） |
| ホスト | `hostEdit` | QLineEdit（プレースホルダー `127.0.0.1`） |
| ポート | `portEdit` | QLineEdit（プレースホルダー `3306`、`QIntValidator(1, 65535)`） |
| ユーザー | `userEdit` | QLineEdit |
| パスワード | `passwordEdit` | QLineEdit（`Password` モード） |
| データベース | `databaseEdit` | QLineEdit |
| SSL モード | `sslModeCombo` | `PREFERRED`（既定）/ `DISABLED` / `REQUIRED` / `VERIFY_CA` / `VERIFY_IDENTITY` |
| SSL 鍵 | `sslKeyButton` `sslCertButton` `sslCaButton` `sslClearButton` | 「Key…」「Cert…」「CA Cert…」はファイル選択（`QFileDialog`）。選択後はボタン文字をファイル名にする。「−」で 3 つともクリア |

### 5.3 SSH トンネル

| 項目 | objectName | ウィジェット |
|---|---|---|
| SSH 経由で接続 | `sshToggleButton` | checkable な QPushButton。オン時は highlight 塗り |
| バージョン | `sshVersionCombo` | `SSH 0.11` / `SSH 0.12` / `SSH 0.9.5`（オフ時は無効） |
| サーバー / ポート | `sshHostEdit` / `sshPortEdit` | ポートのプレースホルダー `22` |
| ユーザー / パスワード | `sshUserEdit` / `sshPasswordEdit` | |
| SSH 鍵を使う | `sshUseKeyCheck` | オンで「秘密鍵を読み込む…」（`sshKeyButton`）と「−」（`sshKeyClearButton`）が有効 |
| 注記 | `sshHintLabel` | 「秘密鍵が空の場合は ~/.ssh/config の設定を使います」（sub 色、11px） |

- `sshToggleButton` がオフのときは、SSH 枠内の入力をすべて無効にする（`setEnabled(false)`、見た目は半透明）。

### 5.4 フッター

`testButton`「テスト」、`saveButton`「保存」、`connectButton`「接続」（主ボタン、default）。右寄せ。

- テスト: 接続を試し、結果を `QMessageBox` で表示する。
- 保存: 接続を保存して閉じ、S1 の一覧に追加する。
- 接続: 保存してから接続し、S4 を開く。

---

## 6. S4 メイン画面（接続後）

### 6.1 全体構成

```
┌ツールバー────────────────────────────────────────────────────────┐
│[⊟][⊞][⊡] [×][✓][Prev] [🛢][SQL] [ LOCAL | MySQL 8.4.3 : TLSv1.3 : MySQL8 : shop : orders ]│
├───────────┬──────────────────────────────────────┬───────────┤
│ 左ペイン    │ 中央（QStackedWidget）                    │ 右ペイン    │
│ アイテム/    │  ・DB 未選択                              │ 詳細/       │
│ クエリ/履歴  │  ・テーブル表示（データ/構造/インデックス）     │ アシスタント │
│            │  ・SQL エディタ                           │            │
│            ├──────────────────────────────────────┤            │
│            │ 下ペイン: コンソールログ                     │            │
└───────────┴──────────────────────────────────────┴───────────┘
```

- 中央の横分割は `QSplitter`（左 250 / 中央 / 右 250）。中央の縦分割も `QSplitter`（本体 / コンソール 150）。

### 6.2 ツールバー（`mainToolBar`、高さ 46px、移動不可）

左から 3 つのボタングループ（button 背景、border 枠、角丸 5px）と状態表示。

| グループ | objectName | 内容 |
|---|---|---|
| ペイン | `toggleLeftPaneButton` | 左ペインの表示／非表示（checkable、初期オン） |
| | `toggleBottomPaneButton` | 下ペイン（コンソール）の表示／非表示 |
| | `toggleRightPaneButton` | 右ペインの表示／非表示 |
| 変更 | `stopButton` | × アイコン。実行中のクエリを停止。実行中以外は無効 |
| | `commitButton` | 丸にチェックのアイコン。保留中の変更を確定。変更がないときは無効 |
| | `previewButton` | 文字ボタン「Prev」。保留中の変更の SQL をプレビュー。変更がないときは無効 |
| DB | `openDatabaseButton` | DB アイコン。S4-D を開く（Ctrl+K） |
| | `sqlEditorButton` | 文字ボタン「SQL」。SQL エディタを開く。DB 未選択時は S4-D を開く |
| 状態 | `statusLabel` | 幅いっぱいの QLabel、等幅 12px、接続のラベル色（§1.3）で塗る |

- 状態表示の文字: `LOCAL | MySQL 8.4.3 : TLSv1.3 : <接続名>` に、DB 選択後は ` : <DB 名>`、テーブル表示中は ` : <テーブル名>`、SQL エディタ表示中は ` : SQL` を足す。
- 外したもの: 接続一覧ボタン、セーフモード（鍵）ボタン、ツールバー右側のボタン群。

### 6.3 左ペイン

| objectName | 内容 |
|---|---|
| `leftTabs` | 「アイテム」「クエリ」「履歴」のセグメント（`QTabBar` を QSS でセグメント風に） |
| `leftSearchEdit` | プレースホルダーはタブに合わせて「テーブルを検索」/「クエリを検索」/「履歴を検索」。右側のフィルターボタンはなし |
| `objectTree` | アイテムタブ: 「関数」「テーブル」の 2 セクション（▾/▸ で開閉）、各テーブルは表アイコン＋等幅の名前 |
| `savedQueryList` | クエリタブ: 保存済みクエリ（名前＋SQL 1 行目） |
| `historyList` | 履歴タブ: 実行日時＋SQL |
| `newObjectButton` / `newObjectMenuButton` | 下部の「＋」と「▾」。新規テーブルなどの作成メニュー |

- DB 未選択時のアイテムタブ: 中央に「データベースが選択されていません。Ctrl + K で選択してください」。
- テーブル一覧は `ExtendedSelection`。クリックでテーブル表示を開く。Ctrl+クリックで追加選択、Shift+クリックで範囲選択（このときは表示を切り替えない）。

#### テーブル一覧の右クリックメニュー

選択中のテーブルに対して動く。右クリックした項目が未選択なら、その 1 つだけを選択し直す。

| 項目 | 単一 | 複数（例: 3 個） | ショートカット |
|---|---|---|---|
| （見出し、無効） | テーブル名 | 「3 個のテーブルを選択中」 | |
| インポート… | ○ | ○ | |
| エクスポート… | ○ | 「エクスポート（3 個）…」 | |
| ― | | | |
| SELECT 文を SQL エディタで開く | ○ | 「（3 個）」付き | |
| テーブル名をコピー | ○ | 「（3 個）」付き | |
| CREATE TABLE 文をコピー | ○ | 「（3 個）」付き | |
| 複製 | ○ | 「（3 個）」付き | |
| 名前を変更… | ○ | **表示しない** | F2 |
| ― | | | |
| データを空にする（TRUNCATE）… | ○（danger 色） | 「（3 個）」付き | |
| 削除… | ○（danger 色） | 「（3 個）」付き | Delete |
| ― | | | |
| 新規テーブル… | ○ | ○ | |

- TRUNCATE と削除は、確認ダイアログを出してから実行する。
- 「SELECT 文を SQL エディタで開く」は `SELECT * FROM \`table\` LIMIT 100;` を入れたタブを開く。

### 6.4 中央: DB 未選択

- 大きめの DB アイコン（半透明）、「データベースが選択されていません」、ボタン「データベースを開く…」だけ。SQL エディタを開くボタンは置かない。

### 6.5 中央: テーブル表示

- テーブルとクエリは中央の 1 本のタブバー `workTabs` に並ぶ（例: `orders ✕ | customers ✕ | クエリ 1 ✕ | ＋`）。テーブルのタブは表アイコン＋テーブル名、クエリのタブは「クエリ N」。＋ は最後のタブの直後に置き、クエリタブを開く。タブは並べ替えでき、中クリックで閉じる。
- 左ペインでテーブルをクリックすると、そのテーブルのタブが開いていれば切り替え、なければ新しいタブで開く（1 テーブル 1 タブ）。タブの中で別のテーブルへは移らないので、戻る／進むはない。
- 保留中の変更があるテーブルのタブを閉じるときは「未確定の変更があります。破棄して閉じますか？」を出す。DB を切り替えるとテーブルのタブを閉じる（クエリタブは残す）。
- タブがないときは §6.4 の画面を出す。ツールバーの「コミット」「Prev」は表示中のタブの変更に対して動く。
- 各テーブルのタブは `TableTab`（`ui/TableTab.ui`）で、次の objectName を持つ。

| objectName | 内容 |
|---|---|
| `tableTitleLabel` | テーブル名（等幅、panel 背景の角丸ピル、中央寄せ） |
| `splitViewButton` | 画面分割（§9） |
| `filterBar` | フィルターバー（§6.6）。データタブでのみ表示可 |
| `structureHeader` | 構造タブ: 「名前」（テーブル名）、「主キー」（チップ）、「列を検索」 |
| `indexHeader` | インデックスタブ: 「名前」、「インデックスを検索」 |
| `dataTable` | QTableView。行番号の縦ヘッダー、縞模様、等幅 12px、`ExtendedSelection` + `SelectRows` |
| `subTabs` | 下部のセグメント「データ」「構造」「インデックス」（選択中は highlight 塗り） |
| `addRowButton` | 「＋行」/「＋列」/「＋インデックス」（タブに合わせて文字を変える） |
| `rowCountLabel` | データタブ: 「1–10 / 10 行」、絞り込み中は「3 / 3 行（絞り込み中）」 |
| `toggleFilterButton` | 虫めがね。フィルターバーの表示／非表示（Ctrl+F） |
| `columnsButton` | 「列」: 表示する列の選択 |
| `prevPageButton` / `nextPageButton` | ページ送り（300 行単位） |
| `rowFilterSettingsButton` | 絞り込みの設定 |
| `triggersButton` / `ddlButton` | 構造タブのみ: 「トリガー」「DDL」 |

- 構造タブの列: `# / column_name / data_type / character_set / collation / is_nullable / default`
- インデックスタブの列: `index_name / index_algorithm / is_unique / column_name`
- データタブで行を選ぶと、右ペインの「詳細」にその行の値を出す。

#### レコードの右クリックメニュー（データタブ）

右クリックした行が未選択なら、その行だけを選択し直す。「セル」の項目は右クリックしたセルが対象。

| 項目 | 複数行のとき | 対象 | ショートカット |
|---|---|---|---|
| （見出し、無効） | 「3 行を選択中」（単一は「3 行目」） | | |
| コピー | 「コピー（3 行）」 | 行 | Ctrl+C |
| 列名付きでコピー | 「（3 行）」付き | 行 | |
| 形式を指定してコピー ▸ | 「（3 行）」付き | 行 | |
| 　└ CSV / JSON / Markdown 表 / INSERT 文 / UPDATE 文 | | | |
| セルの値をコピー | そのまま | セル | |
| ― | | | |
| 行を複製 | 「（3 行）」付き | 行 | Ctrl+D（仮） |
| NULL にする | そのまま | セル | |
| デフォルト値にする | そのまま | セル | |
| 新しい行を追加 | そのまま | 表 | |
| ― | | | |
| 詳細を表示 | そのまま | 行 | |
| ― | | | |
| 行を削除… | 「（3 行）」付き（danger 色） | 行 | Delete |

- コピーはタブ区切り。列名付きは 1 行目に列名。
- 複製・NULL・デフォルト値・追加・削除は即時に反映せず、保留中の変更として持つ。ツールバーの「コミット」で確定、「Prev」で SQL を確認する。
- 「詳細を表示」は右ペインが閉じていれば開き、「詳細」タブに切り替える。

### 6.6 フィルターバー（データタブ、Ctrl+F）

```
[✓][ id        ▾][ =          ▾][ 値                        ][適用][−][＋]
[⚙][エクスポート][SQL]  表示: Ctrl+F 追加: Ctrl+I …      [クリア][すべて適用|▾]
```

- 条件の行は `FilterRowWidget` を縦に並べる。初回表示時は 1 行（列 `id`、条件 `=`）。
- 列のコンボ: テーブルの全列、区切り、「任意の列」（全列の OR）、「SQL を直接入力」（値を WHERE 句としてそのまま使う）。
- 条件のコンボ（グループ見出し付き）:
  - 比較: `=` `<>` `<` `>` `<=` `>=`
  - 一覧: `IN` `NOT IN`（値はカンマ区切り）
  - NULL: `IS NULL` `IS NOT NULL`（値の入力欄は無効）
  - 範囲: `BETWEEN` `NOT BETWEEN`（値は「下限, 上限」）
  - パターン: `LIKE`
  - 部分一致: 含む / 含まない / 含む（大文字小文字を区別） / 含まない（大文字小文字を区別）
  - 前方・後方一致: 前方一致 / 後方一致 / 前方一致（大文字小文字を区別） / 後方一致（大文字小文字を区別）
- SQL への変換: 含む → `LIKE '%v%'`、区別あり → `LIKE BINARY`、前方一致 → `LIKE 'v%'`、後方一致 → `LIKE '%v'`。有効な行を `AND` でつなぐ。
- 「適用」「すべて適用」: 全条件を適用して再読み込み。実行 SQL はコンソールに記録する。
- 「−」で行を削除し、最後の 1 行を消したらバーを閉じる。「＋」で直下に行を追加する。
- 「SQL」: ポップアップ（`QFrame` with `Qt::Popup`）で現在のフィルターの SELECT 文を表示する。

```
-- 現在のフィルター --
SELECT * FROM `shop`.`orders` WHERE `status` = 'paid' ORDER BY `id` LIMIT 300 OFFSET 0;
```

- 「クリア」: 条件を 1 行の空状態に戻し、絞り込みを解除する。
- ショートカット: 表示 Ctrl+F、追加 Ctrl+I、削除 Ctrl+Shift+I、すべて適用 Ctrl+Enter、上へ Ctrl+↑、下へ Ctrl+↓（2 段目に薄い文字で一覧表示）。

### 6.7 中央: SQL エディタ

| objectName | 内容 |
|---|---|
| `workTabs` | テーブルのタブと共通のタブバー（§6.5）。クエリタブは「クエリ 1」、閉じるボタン付き、最後のタブの直後に＋ |
| `runButton` | 「実行」（主ボタン、Ctrl+Shift+Enter）: すべて実行 |
| `runCurrentButton` | 「カーソル位置の文を実行」（Ctrl+Enter。選択範囲があればその範囲を実行） |
| `formatButton` | 「整形」 |
| `saveQueryButton` | 「保存…」: 左ペインの「クエリ」に保存 |
| `sqlEditor` | QPlainTextEdit。行番号ガター、等幅 12.5px、行間 21px、`QSyntaxHighlighter` で §1.1 の SQL 色 |
| `resultTable` | 結果の QTableView。未実行時は「「実行」を押すと結果がここに表示されます」 |
| `resultInfoLabel` / `exportButton` | 「4 行」「9 ms」、エクスポート… |

### 6.8 下ペイン: コンソールログ

- `consoleLog`（QPlainTextEdit、読み取り専用、等幅 11.5px）。実行した SQL を `-- 2026-11-30 11:56:26` の行と一緒に追記する。
- 空のときは「コンソールログ：クエリを実行するか、テーブルを選択するとログが表示されます」。
- 下部: `clearLogButton`（ゴミ箱）と `syntaxHighlightCheck`「シンタックスハイライト」。

### 6.9 右ペイン

| objectName | 内容 |
|---|---|
| `rightTabs` | 「詳細」「アシスタント」のセグメント |
| `detailSearchEdit` + `detailSettingsButton` | 「項目を検索」、表示設定 |
| `detailForm` | 行選択時: 列名（11px、sub 色）＋値（読み取り専用の入力風）。テーブルのみ選択時: `data_size` `index_size` `total_size` `rows` `comment`。どちらでもないとき: 「行が選択されていません」 |
| `assistantInput` / `assistantSendButton` | アシスタント: 「質問を入力…」、送信。上部に「選択中のテーブルについて質問したり、SQL の作成を頼めます」 |

### 6.10 S4-D データベースを開く

- タイトル「データベースを開く」、検索欄（フォーカス、highlight 枠）、DB 一覧（DB アイコン＋等幅名、ダブルクリックで開く）。
- フッター: 「キャンセル」（左）、「新規…」「開く」（右、開くが主ボタン）。
- 開いたら左ペインにそのテーブル一覧を読み込み、コンソールに `USE \`db\`;` を記録する。

---

## 7. ショートカット一覧

| キー | 動作 |
|---|---|
| Ctrl+K | データベースを開く |
| Ctrl+F | フィルターバーの表示／非表示 |
| Ctrl+I / Ctrl+Shift+I | フィルター条件の追加／削除 |
| Ctrl+Enter | SQL エディタ: カーソル位置の文（選択時は選択範囲）を実行 ／ フィルターバー: すべて適用 |
| Ctrl+Shift+Enter | SQL エディタ: すべて実行 |
| Ctrl+↑ / Ctrl+↓ | フィルター条件の移動 |
| Ctrl+C | 選択行のコピー |
| Ctrl+D | 行を複製（仮） |
| F2 | テーブル名を変更 |
| Delete | 選択したテーブル／行の削除（確認あり） |

---

## 8. アクセシビリティ

- アイコンだけのボタンには `setToolTip` と `setAccessibleName` を必ず設定する。
- 色だけで意味を伝えない（環境ラベルは文字も出す、危険操作は文言でもわかるようにする）。
- 文字と背景のコントラストは 4.5:1 以上（§1 の配色はこれを満たすように選んでいる）。

---

## 9. 未決事項

1. PostgreSQL / SQLite の登録画面（S2 で選んだあとの画面）
2. 接続情報の保存先（例: `QStandardPaths::AppConfigLocation` の JSON）とパスワードの保存方法（モックではキーチェーン保存を外している）
3. グループの編集・並べ替え・削除の UI
4. 「画面を分割」の挙動
5. 「行を複製」のショートカット（Ctrl+D は仮）
6. アシスタントの接続先（どの AI を使うか）
7. S2「グループ追加」で作ったグループを S3 で選ぶ UI（S3 には現在グループ欄がない）
