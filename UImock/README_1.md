# MySQL クライアント UI 一式（Qt Widgets / C++）

デザインキャンバスで確定した UI モックを、実装用に書き出したものです。AI コーディングエージェントには、まず `SPEC.md` を読ませてください。

## 中身

| パス | 内容 |
|---|---|
| `SPEC.md` | UI 仕様書。画面構成、objectName、状態遷移、右クリックメニュー、フィルター、ショートカット、配色トークン、未決事項 |
| `ui/*.ui` | Qt Designer で開ける画面ファイル（6 個）。`uic` での変換を確認済み |
| `qss/dark.qss` / `qss/light.qss` | テーマ別のスタイルシート |
| `mock/*.dc.html` | デザインキャンバスの元ソース（見た目と動きの参照用。単体のブラウザ表示には対応していない） |
| `mock/canvas.json` | キャンバス上の画面の配置 |
| `tools/gen_ui.py` / `tools/gen_qss.py` | 生成スクリプト。`gen_qss.py` は 2 つの `.qss` を、`gen_ui.py` は `MainWindow` / `MySqlConnectionDialog` / `OpenDatabaseDialog` / `FilterRowWidget` の `.ui` を生成する（残り 2 つの `.ui` は手書き） |

キャンバス（実際に操作できるモック）: https://claude.ai/artifact/2ursbytc4RQtSQ8SkrM6hV

## .ui ファイルと画面の対応

| .ui | クラス | 画面 |
|---|---|---|
| `ConnectionListWindow.ui` | `ConnectionListWindow` (QWidget) | 起動画面（接続一覧） |
| `NewConnectionDialog.ui` | `NewConnectionDialog` (QDialog) | ＋：DB の種類を選択 |
| `MySqlConnectionDialog.ui` | `MySqlConnectionDialog` (QDialog) | 新規登録：MySQL 接続 |
| `MainWindow.ui` | `MainWindow` (QMainWindow) | 接続後のメイン画面 |
| `OpenDatabaseDialog.ui` | `OpenDatabaseDialog` (QDialog) | データベースを開く |
| `FilterRowWidget.ui` | `FilterRowWidget` (QWidget) | フィルターバーの条件 1 行分 |

## 使い方

```cmake
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOUIC_SEARCH_PATHS ${CMAKE_SOURCE_DIR}/ui)
```

```cpp
// テーマの適用（起動時と切り替え時）
QFile f(dark ? ":/qss/dark.qss" : ":/qss/light.qss");
f.open(QFile::ReadOnly);
qApp->setStyleSheet(QString::fromUtf8(f.readAll()));

// 状態表示の色は動的プロパティ "label" で切り替える
ui->statusLabel->setProperty("label", "local");   // local / development / staging / production
ui->statusLabel->style()->unpolish(ui->statusLabel);
ui->statusLabel->style()->polish(ui->statusLabel);
```

## 実装時の注意

- アイコンは `.ui` に入れていません。モックの線画アイコンと同等のもの（SVG）をリソースに用意し、コードで `setIcon` してください。
- QSS は動的プロパティ `role`（`group` / `toolbar` / `footer` / `hint` / `title` / `status` / `segmented` など）と `primary` で見た目を切り替えます。コードで作るウィジェットにも同じプロパティを付けてください。
- 右クリックメニュー、フィルター条件の一覧、接続ツリーの描画（名前の横のラベル）は、`.ui` では表せないため、コードで作ります（`SPEC.md` §3.2・§6.3・§6.5・§6.6）。
- 「グループ追加」から作ったグループを新規登録画面で選ぶ UI など、決まっていない点は `SPEC.md` §9 にまとめています。
