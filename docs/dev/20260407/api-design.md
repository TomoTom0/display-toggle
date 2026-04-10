# Display Toggle API設計

- **記載日時**: 2026-04-07
- **信頼度**: 高（実検証済み - verification-results.md参照）

## 要件

3画面構成において、特定の1画面の表示/非表示をトグル切り替え

## 使用するAPI

**DisplayConfig API**（Vista以降）

| 関数 | 用途 |
|------|------|
| `GetDisplayConfigBufferSizes` | 必要なバッファサイズ取得 |
| `QueryDisplayConfig` | 現在のディスプレイ構成取得 |
| `DisplayConfigGetDeviceInfo` | モニター情報取得（Friendly Name等） |
| `SetDisplayConfig` | ディスプレイ構成適用 |

---

## 実行フロー

### 1. 現在の構成を取得

```cpp
UINT32 pathCount, modeCount;

// バッファサイズ取得
GetDisplayConfigBufferSizes(
    QDC_ALL_PATHS,      // 非アクティブ含む全パスを取得
    &pathCount,
    &modeCount
);

std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);

// 構成取得
QueryDisplayConfig(
    QDC_ALL_PATHS,
    &pathCount,
    paths.data(),
    &modeCount,
    modes.data(),
    nullptr             // topologyId（不要ならNULL）
);
```

### 2. 対象モニターを特定

```cpp
for (size_t i = 0; i < pathCount; i++) {
    DISPLAYCONFIG_TARGET_DEVICE_NAME targetName = {};
    targetName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
    targetName.header.size = sizeof(targetName);
    targetName.header.adapterId = paths[i].targetInfo.adapterId;
    targetName.header.id = paths[i].targetInfo.id;

    DisplayConfigGetDeviceInfo(&targetName.header);

    // Friendly Nameで検索
    if (targetName.monitorFriendlyDeviceName に targetSubstring が含まれる) {
        targetIndex = i;
        break;
    }
}
```

### 3. フラグを操作

```cpp
bool isActive = (paths[targetIndex].flags & DISPLAYCONFIG_PATH_ACTIVE);

if (toggle) {
    if (isActive) {
        paths[targetIndex].flags &= ~DISPLAYCONFIG_PATH_ACTIVE;  // 無効化
    } else {
        paths[targetIndex].flags |= DISPLAYCONFIG_PATH_ACTIVE;   // 有効化
    }
}
```

### 4. 構成を適用

```cpp
LONG result = SetDisplayConfig(
    pathCount,
    paths.data(),       // 全pathsを渡す
    modeCount,
    modes.data(),       // 全modesを渡す
    SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY | SDC_SAVE_TO_DATABASE
);
```

---

## SetDisplayConfigのフラグ

| フラグ | 意味 |
|--------|------|
| `SDC_USE_SUPPLIED_DISPLAY_CONFIG` | 渡されたpaths/modesを使用 |
| `SDC_APPLY` | 即座に適用 |
| `SDC_SAVE_TO_DATABASE` | 設定を永続化 |

**注意**: `SDC_TOPOLOGY_EXTEND`などは使用しない。これらは全モニターに影響するトポロジー指定。

---

## CLI仕様

```
display_toggle.exe <command> [args]

command:
  save <name>     - 現在の構成を名前付きプロファイルとして保存
  load <name>     - プロファイルを読み込んで復元
  profiles        - 保存済みプロファイル一覧表示
  disable <target> - ディスプレイを無効化
  list            - アクティブなディスプレイ一覧表示
  generate        - プロファイルごとのランチャーexeをbin/に生成

target:
  Friendly Name の部分一致文字列
  例: "LG", "VG270"

profile:
  任意のプロファイル名
  例: "2mon", "3mon"
  保存先: profiles/<name>.bin
```

---

## エラーハンドリング

| 戻り値 | 意味 | 対応 |
|--------|------|------|
| `ERROR_SUCCESS` | 成功 | 正常終了 |
| `ERROR_INVALID_PARAMETER` | パラメータ不正 | 入力確認 |
| `ERROR_ACCESS_DENIED` | 権限不足 | 管理者権限で再実行 |
| `ERROR_GEN_FAILURE` | 一般エラー | ドライバー/ハードウェア確認 |

---

## 未解決事項

1. ~~**modeInfoIdxの扱い**: 無効化時に`modeInfoIdx`をどうするか~~
   - **解決済み**: 変更不要。flagsのみ操作すればよい

2. ~~**有効化時の解像度**: 無効化前に設定されていた解像度で復元されるか~~
   - **解決済み**: 名前付きプロファイルから復元（検証済み）

3. **プライマリモニター**: プライマリを無効化しようとした場合の挙動
   - 未検証：エラーにするか、別モニターにプライマリを移動するか

4. **複数の同名モニター**: 同じモデル名のモニターが複数ある場合
   - 未検証：Target ID等での識別が必要か
