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
