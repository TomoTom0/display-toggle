# Display Position Editor

## Overview

display_menu.exe から編集ウィンドウを開き、モニターの配置変更と有効/無効切替を行う機能。
Windowsのディスプレイ設定画面を開くことなく、プロファイルのディスプレイ構成をアプリ内で変更・保存できるようにする。

## User Flow

```
プロファイル選択 → [Edit Layout] → 編集ウィンドウ表示
→ ドラッグで位置変更 / ダブルクリックで有効・無効切替
→ [Save] でプロファイルを更新
```

## Entry Point

Edit ドロップダウンメニューに "Edit Layout" を追加:

| Item | Description |
|------|-------------|
| Edit Layout | 編集ウィンドウを開く (NEW) |
| Overwrite Layout | 現在の構成で上書き |
| Copy | コピー |
| Rename | 名前変更 |
| Delete | 削除 |
| Load (ignore) | 名前無視でLoad |

profile 選択時のみ有効。present 選択時は無効。

## Editor Window

```
+--------------------------------------------------+
| Edit Layout - <profile_name>             [X]      |
+--------------------------------------------------+
|                                                   |
|    +-----------+     +-----------+                |
|    | LG        |     | VG270     |                |
|    | 3840x2160 |     | 2560x1440 |                |
|    +-----------+     +-----------+                |
|                                                   |
|    +===========+                                  |
|    | SWIFT     | (inactive - grayed out)          |
|    | 1920x1080 |                                  |
|    +===========+                                  |
|                                                   |
+--------------------------------------------------+
|  Double-click to toggle on/off                    |
|               [Apply] [Save] [Cancel]             |
+--------------------------------------------------+
```

- ウィンドウサイズ: 600 x 450 (最小 400 x 300)
- リサイズ可能。モニター矩形はスケーリングされる

### Drawing

- **Active displays**: 青背景 + 実線枠。ドラッグ可能。
- **Inactive displays**: 灰色背景 + 破線枠。ドラッグ不可。
- ドラッグ中のモニターは枠線を太く + オレンジハイライト

### Interactions

| Event | Target | Action |
|-------|--------|--------|
| `WM_LBUTTONDOWN` + drag | Active display | 位置移動 |
| `WM_LBUTTONDBLCLK` | Any display | 有効/無効切替 |
| `WM_LBUTTONUP` | Active display | スナップ適用 |

#### Enable/Disable Toggle

ダブルクリックで `DISPLAYCONFIG_PATH_ACTIVE` フラグを反転:
- **Disable**: active → inactive、sourceInfo.modeInfoIdx を INVALID に設定
- **Enable**: inactive → active、適切なmode情報を復元

#### Snap Behavior

- ドラッグ終了時に他のアクティブモニターの端にスナップする
- スナップ閾値: 10px (UI座標)
- スナップ対象: 他モニターの上下左右の辺

#### Coordinate Mapping

UI座標 → ディスプレイ座標の変換:

```
displayX = (uiX - offsetX) / scale + minX
displayY = (uiY - offsetY) / scale + minY
```

既存 `DrawMonitorLayout()` の逆算。`scale`, `offsetX`, `offsetY`, `minX`, `minY` は描画時に計算済みの値を使用。

## Data Flow

### 編集対象の読込

```
QueryDisplayConfig(QDC_ALL_PATHS, ...) → 全path取得 (active + inactive)
DisplayConfigGetDeviceInfo → friendlyName取得
mode情報から位置・解像度を取得
```

プロファイルのpaths/modesではなく、現在の物理的なディスプレイ構成をベースにする。
inactiveディスプレイの情報（friendlyName, 解像度）も表示するため。

### 位置の変更

ドラッグ完了時:
1. UI座標からディスプレイ座標を逆算
2. `modes[sourceIdx].sourceMode.position.x/y` を更新
3. 再描画

### Save (プロファイルに保存)

1. HistorySaveSnapshot で既存プロファイルを履歴に保存
2. 全paths/modes (active + inactive) を SaveCurrentState でプロファイルに書込
3. メインウィンドウのプロファイルリストを更新

### Apply (実際のディスプレイに即時適用) [補助機能]

```cpp
SetDisplayConfig(
    pathCount, paths.data(),
    modeCount, modes.data(),
    SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY
);
```

ドラッグ結果を実際のディスプレイに適用して見た目を確認するための補助機能。
適用後も編集ウィンドウは閉じず、Saveでプロファイルに反映するかCancelで破棄可能。

## State Management

```cpp
struct EditorState {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;  // ALL paths (active + inactive)
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    std::vector<std::wstring> names;
    std::wstring profileName;

    // per-monitor display rects
    struct MonitorRect { LONG x, y, width, height; };
    std::vector<MonitorRect> monitorRects;

    // display coord bounds
    LONG minX = 0, minY = 0;
    LONG totalW = 0, totalH = 0;

    // scale info (updated during drawing)
    double scale = 1.0;
    int offsetX = 0, offsetY = 0;

    // drag state
    int dragIndex = -1;
    int dragOffsetX = 0;
    int dragOffsetY = 0;
};
```

## Error Handling

| Case | Response |
|------|----------|
| SetDisplayConfig 失敗 (Apply時) | エラーコードを表示、編集状態は維持 |
| プロファイル保存失敗 (Save時) | エラーダイアログ、編集状態は維持 |
| モニターが1枚のみ | ドラッグ不可、位置変更の必要がない旨を表示 |
| 全モニターを無効化しようとした | 警告、少なくとも1枚はactiveである必要がある |

## Constraints

- profile 選択時のみ起動可能 (present は不可)
- 解像度・リフレッシュレートは変更不可 (位置のみ)
- ドラッグ中はモニター同士が重なることを許可するが、Save時に警告する
- inactiveディスプレイの位置はドラッグ不可（有効化後に位置調整）
- 全モニターを無効にすることはできない

## Implementation Notes

### 新規ファイル

なし。既存の `display_menu.cpp` に追加。

### 変更ファイル

| File | Change |
|------|--------|
| `display_menu.cpp` | EditorWndProc 拡張 (toggle対応), QueryDisplayConfig(QDC_ALL_PATHS) で全パス取得 |
| `display_toggle_core.h` | SaveModifiedProfile() 宣言 |
| `display_toggle.cpp` | SaveModifiedProfile() 実装 |

### 既存関数の再利用

- `SaveCurrentState()`: プロファイル保存
- `DrawMonitorLayout()`: 描画ロジック (座標計算部分)
- `HistorySaveSnapshot()`: 上書き前の履歴保存
- `SetDisplayConfig()`: Apply時の実際のディスプレイ適用
- `QueryDisplayConfig(QDC_ALL_PATHS, ...)`: 全ディスプレイ取得
- `DisplayConfigGetDeviceInfo()`: friendlyName取得

## 実装との差異（2026-11 確認）

設計と現行実装が異なる点。実装側が現行仕様である。

- 編集対象は「現在の物理構成」ではなく、選択した保存済みプロファイルのデータである。
- Disable 時、`sourceInfo.modeInfoIdx` は位置保持のため INVALID にせず保持する。
- ウィンドウサイズは 600x450 ではなく `Dpi(600), Dpi(500)`。
- Apply のフラグには `SDC_SAVE_TO_DATABASE` が含まれ、適用結果は永続化される。
- 「重なったら Save 時に警告」「モニター1枚のみならメッセージ表示」は未実装。
