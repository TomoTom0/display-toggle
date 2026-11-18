> 注意: 本ファイルの記録は 2026-04-09 時点で止まっている。PR #3 以降（Editor、テーマ、DPI、MSIX）の検証記録は未記載であり、実機検証は今後の課題として残っている。自動テストで代替できる範囲は `tests/` と CI（`.github/workflows/ci.yml`）で実行される。

# Display Toggle 検証結果

- **記載日時**: 2026-04-07
- **信頼度**: 高（実検証済み）

## 検証環境

- 3画面構成:
  - LG ULTRAFINE (3840x2160)
  - VG270 S (1920x1080)
  - KG282K (3840x2160)

## 検証結果

| 操作 | 結果 | 備考 |
|------|------|------|
| disable | 成功 | 対象パスのPATH_ACTIVEフラグをクリア |
| save <name> | 成功 | 名前付きプロファイルとして保存 |
| load <name> | 成功 | プロファイルから構成を復元 |
| profiles | 成功 | 保存済みプロファイル一覧表示 |

### 名前付きプロファイル検証（2026-04-09）

| 操作 | 結果 |
|------|------|
| save 2mon (2画面) | OK (2 paths, 4 modes) |
| load 2mon | OK |
| load 3mon (3画面) | OK (3 paths, 6 modes) |
| disable VG270 | OK (2画面に変更) |
| load 3mon (復元) | OK (3画面に復元、VG270有効化) |
| profiles | OK (2mon, 3mon表示) |

## 重要な発見

### 1. modeInfoIdxの値

```
4294967295 = 0xFFFFFFFF = DISPLAYCONFIG_PATH_MODE_IDX_INVALID
```

- 非アクティブなパスはこの値を持つ
- アクティブなパスのみ有効なインデックス（0, 1, 2...）を持つ
- enable/disable操作でmodeInfoIdxを変更する必要はない

### 2. 同一モニターの複数パス

同じFriendly Nameを持つモニターが複数のパスに存在:
- 異なるGDI Device（DISPLAY11, DISPLAY12, DISPLAY13...）への接続候補
- Activeなのは常に1つだけ

**検索戦略**:
1. アクティブなパスを優先的に検索
2. 見つからなければ非アクティブなパスから検索

### 3. GDI Device Nameの変化

disable/enable操作でGDI Device Nameが変化することがある:
- disable前: VG270 S → DISPLAY13
- enable後: VG270 S → DISPLAY11

これはWindows内部での再割り当てによるもの。Friendly Nameでの検索が必須。

### 4. SetDisplayConfigの正しい使い方

```cpp
SetDisplayConfig(
    pathCount, paths.data(),  // 全パスを渡す
    modeCount, modes.data(),  // 全モードを渡す
    SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY | SDC_SAVE_TO_DATABASE
);
```

**重要**: `0, nullptr`ではなく、取得したpaths/modes配列をそのまま渡す。

### 5. フラグ操作

```cpp
// 無効化
paths[index].flags &= ~DISPLAYCONFIG_PATH_ACTIVE;

// 有効化
paths[index].flags |= DISPLAYCONFIG_PATH_ACTIVE;
```

これだけでOK。modeInfoIdx等の変更は不要。

## 正常動作するコード

`src/display_toggle.cpp`が正しく動作することを確認済み。

## 未解決事項

1. **プライマリモニターの無効化**: テストしていない
2. **複数の同名モニター**: 同じモデルのモニターが複数ある場合の識別方法

## 失敗事例（2026-04-07）

**問題**: 非アクティブなパスを有効化した際、解像度・位置情報が正しくなかった

**原因**:
- 非アクティブなパスは`modeInfoIdx = 0xFFFFFFFF`（無効）を持つ
- flagsを`DISPLAYCONFIG_PATH_ACTIVE`にするだけでは、モード情報が復元されない

**解決**: 名前付きプロファイル方式を採用
- 有効化時は`SDC_TOPOLOGY_EXTEND`を使わず、保存したプロファイルで`SetDisplayConfig`を呼ぶ
- プロファイルがない場合はエラー終了
