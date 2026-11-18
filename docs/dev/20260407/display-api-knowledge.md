# Windows Display API 知見整理

- **記載日時**: 2026-04-07
- **信頼度**: 中（実験ベース、公式ドキュメントの確認必要）

## 目的

3画面構成において、特定の1画面の表示/非表示をトグル切り替えするツールの開発

## 現状のコード分析

### tmp3.cpp（情報表示ツール）

**信頼度**: 高

```cpp
QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, ...)
DisplayConfigGetDeviceInfo(&targetName.header)  // Friendly Name取得
DisplayConfigGetDeviceInfo(&sourceName.header)  // GDI Device Name取得
```

- アクティブなディスプレイの情報を正しく表示
- Friendly Name、Device Name、Target ID、Statusを出力
- このファイルは情報確認用として正しく動作していると推測

---

### tmp.cpp（DisplayConfig API - 新API）

**信頼度**: 低（バグあり）

**致命的バグ**: 109-113行目
```cpp
SetDisplayConfig(
    0, nullptr,   // ← paths配列を渡していない！
    0, nullptr, 
    SDC_APPLY | SDC_TOPOLOGY_EXTEND
);
```

変更した`paths`配列を`SetDisplayConfig`に渡していないため、フラグ操作が反映されない。

**その他の問題**:
- `SDC_TOPOLOGY_EXTEND`は全モニターに適用されるトポロジー指定
- 単一モニターのトグルには不適切
- 正しくは`SDC_USE_SUPPLIED_DISPLAY_CONFIG`でpathsを渡すべき

**正しい流れ（推測）**:
1. `QDC_ALL_PATHS`で全パス取得（非アクティブ含む）
2. 対象モニターのpathを特定
3. `DISPLAYCONFIG_PATH_ACTIVE`フラグを操作
4. 全pathsを`SetDisplayConfig`に渡して適用

---

### tmp2.cpp（EnumDisplayDevices API - 古API）

**信頼度**: 低（構文エラーあり、APIの限界）

**構文エラー**: 117行目
```cpp
        }
    }
        deviceNum++;  // ← インデント位置が不正
    }
```
`deviceNum++`がwhileループの外にある可能性。

**APIの限界**:
- `ChangeDisplaySettingsExW`で`dmPelsWidth=0, dmPelsHeight=0`を設定する手法は、単一モニターの無効化に正しく動作しないことが多い
- このAPIは解像度変更が主目的で、モニターの完全なon/offには向いていない

---

## API比較

| API | 特徴 | モニターon/off適性 |
|-----|------|-------------------|
| EnumDisplayDevices + ChangeDisplaySettingsEx | 古いAPI（Win9x時代から） | 低い（確実な方法がない） |
| QueryDisplayConfig + SetDisplayConfig | 新しいAPI（Vista以降） | 高い（PATH_ACTIVE制御で可能） |

**推奨**: DisplayConfig API（QueryDisplayConfig + SetDisplayConfig）を使用

---

## 次のステップ

1. tmp3.cppを実行して実際のディスプレイ構成を確認
2. tmp.cppをベースに修正：
   - `SetDisplayConfig`に正しくpaths配列を渡す
   - `SDC_USE_SUPPLIED_DISPLAY_CONFIG`を使用
3. 公式ドキュメントで`SetDisplayConfig`の正しい使い方を確認

---

## 参考情報（未確認）

- [SetDisplayConfig function (winuser.h)](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setdisplayconfig)
- [QueryDisplayConfig function (winuser.h)](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-querydisplayconfig)

---

## LoadProfile error 87 の解決（2026-04-13）

**信頼度**: 高（実機検証済み）

### 問題

保存したプロファイルを`SetDisplayConfig(SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY)`で復元するとERROR_INVALID_PARAMETER (87)が発生。

### 原因

1. **セッション固有のID**: 保存したpathsの`adapterId`はセッションごとに変わるため、別セッションでそのまま`SetDisplayConfig`に渡すと無効
2. **座標の隙間**: プロファイルによってはモニター間に小さな隙間（例: Y=-14で14pxのズレ）があり、Windowsがプライマリモニターを特定できない
3. **プライマリモニター不在**: T字型レイアウトなどで(0,0)をカバーするモニターが存在しない場合、SetDisplayConfigが拒否される

### 解決策

プロファイルのpaths/modesを直接SetDisplayConfigに渡すのではなく、現在のディスプレイ構成と照合して適用:

1. **Friendly name照合**: 保存プロファイルからfriendly nameと位置を読み取り、`QDC_ONLY_ACTIVE_PATHS`で取得した現在のpathsに適用
2. **座標正規化**: モニター群の最小X,Yを0にオフセット
3. **ギャップスナップ**: 隙間が50px以下のモニター辺を自動的に密着
4. **プライマリ保証**: Y=0のモニターが存在しない場合、最上位モニターのXを0にシフト

### SetDisplayConfigの注意点

- inactive pathの`sourceInfo.modeInfoIdx`は`DISPLAYCONFIG_PATH_MODE_IDX_INVALID`にする必要がある
- `QDC_ALL_PATHS`で取得した全pathをそのまま渡すと、1モニターが複数pathに現れるため重複修正が必要
- `SDC_SAVE_TO_DATABASE`フラグを追加すると設定が永続化される

### Display Position Editorの実装知見

- **QDC_ALL_PATHS**: active+inactiveの全pathを取得。inactive pathは`sourceInfo.modeInfoIdx`がINVALID
- **Enable/Disable**: `DISPLAYCONFIG_PATH_ACTIVE`フラグの切替で制御。disable時はmodeInfoIdxをINVALIDにする必要があるが、エディタ内では位置保持のためINVALIDにしない設計
- **座標変換**: `DisplayToUI`/`UIToDisplay`でディスプレイ座標とUI座標を相互変換。スケール・オフセットは描画時に計算


## 追記（2026-11）

`LoadProfile` は現在 `QDC_ALL_PATHS` を使用する。本文中の `QDC_ONLY_ACTIVE_PATHS` 前提の記述は移行前の記録である。また、取得は `QueryAllPaths` ヘルパー経由で、構成変更時の `ERROR_INSUFFICIENT_BUFFER` に備えてリトライする。
