# GUI Usage

display_menu.exe - Display configuration profile manager (GUI)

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
|  [Refresh]   | Details: [2displays_20260410_1307]        |
|              |          [Save] [Load] [Edit v]           |
|              |  - LG ULTRAFINE   3840x2160  (0,0)        |
|              |  - KG282K         3840x2160  (3840,0)     |
+----------------------------------------------------------+
| Ready                                                     |
+----------------------------------------------------------+
```

## Profile List

- **present**: 現在のディスプレイ構成を表示（起動時・Refresh押下時に更新）
- **保存済みプロファイル**: `名前 (利用可能数/総数)` の形式で表示
  - 利用可能数 = 現在接続されているディスプレイと互換性のある数
  - friendly name + 解像度 + ディスプレイ枚数で判定
- **Refresh**: present情報を再取得

## Controls Row

Details ラベルの右に配置:

| Control | Description |
|---------|-------------|
| Name input | プロファイル名の表示・編集。present時は `Ndisplays_YYYYMMDD_HHMM` がデフォルト |
| Save | present: 新規保存 / profile: 名前変更の保存（layoutデータは不変更） |
| Load | 選択中プロファイルの適用。互換性がない場合は無効化 |
| Edit (dropdown) | Overwrite Layout / Copy / Rename / Delete / Load (ignore display name) |

## Save の動作

| 状態 | Save押下時 |
|------|-----------|
| present選択中 | 入力欄の名前で新規プロファイルを作成 |
| profile選択中 | 入力欄の名前にリネーム（layoutデータは変更しない） |

## Edit Dropdown

| Item | Description |
|------|-------------|
| Edit Layout | 編集ウィンドウを開き、ドラッグで位置変更・ダブルクリックで有効/無効切替 |
| Overwrite Layout | 現在のディスプレイ構成でプロファイルのlayoutを上書き |
| Copy | 選択中プロファイルを別名でコピー |
| Rename | 選択中プロファイルの名前を変更 |
| Delete | 選択中プロファイルを削除（Historyに記録） |
| Load (ignore display name) | ディスプレイ名の一致を無視して強制的にLoad |

present選択時はEdit無効化。

## Menu Bar

### Save New (direct action)
Save New dialog を開いて現在のディスプレイ構成を新規プロファイルとして保存。

### Advanced (dropdown)

| Item | Description |
|------|-------------|
| Generate individual exe | bin/individual/ にランチャーexeを生成 |
| Open bin folder | bin/individual/ フォルダをエクスプローラーで開く |
| History | 過去の上書き・削除されたプロファイルを閲覧・復元 |

## History

Overwritten and deleted profiles are automatically saved as snapshots.

- Max 50 entries (oldest removed first)
- Duplicate consecutive snapshots are skipped
- Entries can be restored from Advanced > History

## Build Output

| File | Location | Description |
|------|----------|-------------|
| display_menu.exe | bin/ | GUI（手動で開く） |
| display_toggle.exe | dist/ | CLI（開発用） |
| Individual launchers | bin/individual/ | プロファイル別ランチャー |
