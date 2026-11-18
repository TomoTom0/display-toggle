# GUI Redesign

## Overview

display_menu.exe をメニューバー + 2ペイン構造に再設計し、プロファイル管理機能と履歴機能を追加する。

## Window Layout

```
+----------------------------------------------------------+
| [Save New] [Advanced v]                                  |
+----------------------------------------------------------+
|              |  Monitor Layout:                           |
|  Profiles:   |  +---------+  +---------+                 |
|  * present   |  | LG      |  | KG282K  |                 |
|    2mon (2/2)|  |3840x2160|  |3840x2160|                 |
|    3mon (1/3)|  +---------+  +---------+                 |
|              |-------------------------------------------|
|  [Refresh]   | Details: [profile_name_input]             |
|              |          [Save] [Load] [Edit v]           |
|              |  - LG ULTRAFINE   3840x2160  (0,0)        |
|              |  - KG282K         3840x2160  (3840,0)     |
+----------------------------------------------------------+
| Ready                                                     |
+----------------------------------------------------------+
```

## Menu Bar

### Save New (direct action)
- 現在のディスプレイ構成を新規プロファイルとして保存するダイアログを表示

### Advanced (dropdown)
| Item | Description |
|------|-------------|
| Generate individual exe | bin/individual/ にランチャーexeを生成 |
| Open bin folder | bin/individual/ フォルダを開く |
| History | 上書き・削除されたプロファイルの閲覧・復元 |

## Left Pane: Profile List

- 先頭に **present** を表示（現在のディスプレイ構成）
- 保存済みプロファイルは `名前 (利用可能/総数)` 形式
  - 利用可能数: 現在のディスプレイと friendly name + 解像度が一致する数
- Refresh ボタンで present を更新
- present 選択時は名前入力欄に `Ndisplays_YYYYMMDD_HHMM` をデフォルト設定

## Right Pane

### Upper: Monitor Layout
- 選択中プロファイルまたはpresentのモニター配置図を描画
- モニターの矩形に Friendly Name と解像度を表示

### Controls Row
Details ラベルの右に配置:
- Name input: プロファイル名の表示・編集
- Save: present=新規保存 / profile=名前変更のみ（layout不変更）
- Load: プロファイル適用（非互換時は無効化）
- Edit (dropdown): Edit Layout / Overwrite Layout / Copy / Rename / Delete / Load (ignore display name)

### Details Text
- 各モニターの詳細 (Friendly Name, 解像度, 位置) を固定高さで表示

## Key Concepts

### Save vs Overwrite Layout
- **Save**: メタデータ（名前）の変更のみ。layoutデータは触らない
- **Overwrite Layout**: 現在のディスプレイ構成でプロファイルのlayoutデータを上書き

### Loadability Check
- プロファイルが現在のディスプレイ構成と互換性があるか判定
- 判定基準: ディスプレイ枚数 + friendly name + 解像度の一致
- 非互換時は Load ボタン無効化、Edit内の Load (ignore) で強制Load可能

## History Feature

### Purpose
上書き保存や削除で失われたプロファイルを復元可能にする。

### Save Timing
- Overwrite Layout時: 上書き前の内容を履歴に記録
- Delete時: 削除前の内容を履歴に記録

### Storage
`history/` ディレクトリにメタデータ付きで保存。

### Format
```
history/<timestamp>_<action>_<profilename>.bin
```

Metadata file (`history/history.json`):
```json
[
  {
    "id": "20260410T123456_overwrite_2mon",
    "timestamp": "2026-04-10T12:34:56",
    "action": "overwrite",
    "profileName": "2mon",
    "file": "20260410T123456_overwrite_2mon.bin"
  }
]
```

### Deduplication
- 同一 profileName の最新エントリと内容が完全一致する場合は保存しない

### Retention
- 最大50件、超過時は最古のエントリから削除

### History UI
- Advanced > History でダイアログを開く
- リスト表示: `タイムスタンプ | アクション | プロファイル名`
- 選択時に内容をプレビュー
- 復元ボタン: 選択した履歴エントリをプロファイルとして復元

## Build Output

| File | Location | Description |
|------|----------|-------------|
| display_menu.exe | bin/ | GUI（手動で開く） |
| display_toggle.exe | dist/ | CLI（開発用） |
| Individual launchers | bin/individual/ | プロファイル別ランチャー |

## File Structure

```
src/
  display_menu.cpp       # GUI
  display_toggle.cpp     # CLI + core functions
  display_toggle_core.h  # 共通宣言
  history.h              # 履歴管理宣言
  history.cpp            # 履歴管理実装
  theme.h                # テーマシステム宣言
  theme.cpp              # ライト/ダークテーマ管理
  dpi.h                  # DPIスケーリング宣言
  dpi.cpp                # DPI対応ユーティリティ
```

## Theme System

### Architecture
- `theme.h/cpp` がWindowsシステムテーマ（ライト/ダーク）を検出し、`AppTheme` enum (`Light` / `Dark`) を管理
- `ThemeColors` 構造体に全UI要素の色を定義（背景、テキスト、ボーダー、モニター描画色など）
- ライト・ダークそれぞれのカラーパレットを静的定数として保持
- ブラシ（`HBRUSH`）はキャッシュし、テーマ変更時に再生成

### Theme Detection
1. `ThemeInit()`: レジストリの `AppsUseLightTheme` を読み取り
2. `ThemeHandleSettingChange()`: `WM_SETTINGCHANGE` / `ImmersiveColorSet` でシステムテーマ変更を検知
3. `ThemeApplyDarkTitleBar()`: `DwmSetWindowAttribute(DWMWA_USE_IMMERSIVE_DARK_MODE)` でタイトルバーをダーク化

### Color Consumers
- メインウィンドウ背景: `ThemeGetBgBrush()`
- コントロール背景: `ThemeGetControlBgBrush()`
- ステータスバー背景: `ThemeGetStatusBgBrush()`
- モニター描画: `ThemeGetColors()` から各モニター状態の色を取得（active/primary/dragged/inactive）

## DPI Scaling

### Approach
- アプリケーションマニフェスト (`app.manifest`) で Per-Monitor DPI Aware V2 を宣言
- `Dpi()` 関数: ピクセル値を現在のDPI倍率でスケーリング（`MulDiv(value, dpi, 96)`）
- `DpiCreateFont()`: DPI対応フォント作成ユーティリティ
- `WM_DPICHANGED` ハンドラでフォント再作成 + `ReapplyFonts()` で全コントロールに再適用

### DPI-applied Values
- パディング、マージン、コントロールサイズ
- フォントサイズ
- モニター描画の角丸半径、ボーダー幅
- ヒントテキストの位置

## 実装との差異（2026-11 確認）

- `Dpi()` は `MulDiv(value, dpi, 96)` ではなく、浮動小数の倍率 `g_dpiScale` の乗算で実装されている（`src/dpi.h`）。
- ファイル構成には `src/coord_util.cpp` / `src/coord_util.h`（座標変換・プロファイル照合）も含まれる。
