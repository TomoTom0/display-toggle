# display-toggle

Windows のディスプレイ構成（配置・解像度・回転・有効/無効）をプロファイルとして保存し、切り替えるためのツールです。GUI 版 `display_menu.exe` と CLI 版 `display_toggle.exe` があります。

## 動作環境

- Windows 10 / 11（x64）
- ディスプレイ構成の取得・適用には Windows DisplayConfig API を使用します

## ビルド

前提: [mise](https://mise.jdx.dev/) と MinGW-w64 の g++ / windres が PATH にあること。

```bat
mise run build-all   REM CLI (dist\display_toggle.exe) と GUI (bin\display_menu.exe) をビルド
mise run test        REM 単体テストを実行
```

Windows 以外でのテスト（座標計算などプラットフォーム非依存部分の単体テスト、MinGW によるクロスコンパイル確認）については `tests/linux/` を参照してください。GitHub Actions の CI でも同じ内容を実行します。

## 使い方

詳細は [docs/usage/gui.md](docs/usage/gui.md)（GUI）と [docs/usage/cli.md](docs/usage/cli.md)（CLI）を参照してください。

```bat
display_toggle.exe list              REM 接続中のディスプレイを表示
display_toggle.exe save my_setup     REM 現在の構成をプロファイルとして保存
display_toggle.exe load my_setup     REM プロファイルを適用
display_toggle.exe profiles          REM 保存済みプロファイル一覧
display_toggle.exe disable LG        REM 名前の一部に一致するディスプレイを無効化（複数一致する場合はエラー）
display_toggle.exe primary LG        REM 名前の一部に一致するディスプレイをメインディスプレイにする
display_toggle.exe generate          REM プロファイルごとのランチャー exe を bin\individual\ に生成
```

## データの保存場所

プロファイルと履歴は次の場所に保存されます。

- プロファイル: `%APPDATA%\easy-display-switcher\profiles\<名前>.bin`
- 履歴（上書き・削除時のスナップショット、最大50件）: `%APPDATA%\easy-display-switcher\history\`

新規保存時のプロファイル名に使える文字には制限があります。制限より前に作られたプロファイルは、読み込みと削除はそのまま使えます（新しい名前で保存し直すことを推奨します）。パス区切りや `:` `*` `?` `"` `<` `>` `|`、末尾のドット・空白、Windows の予約デバイス名（CON、NUL、COM1 など）は使えません。

## 既知の制限

- HDR / advanced colour のオン・オフは保存・復元されません（DisplayConfig の path/mode には含まれないため）。
- 同じ friendly name と解像度を持つ同型モニターが複数ある場合、名前による照合だけでは個体を区別できません。
- プロファイル形式（`.bin`）は内部形式です。バージョン情報を持たないため、将来の版で互換性が変わる可能性があります。破損したファイルは読み込み時に検証で弾かれます。

## トラブルシューティング

### load に失敗する

- 「Not connected, skipped: …」と表示されたディスプレイは、保存時と名前が一致するモニターが接続されていません。接続状態を確認してください。対象が1台も一致しない場合は何も適用されません。
- 「Profile did not validate. Error: N」は、適用前の検証（SDC_VALIDATE）で構成が拒否された状態です。モニターの抜き差しやドライバ更新の直後は、構成が変わっていることがあります。一度現在の構成を保存し直してから切り替えてください。
- CLI の終了コード: `0` 成功 / `1` 一般エラー / `-1` プロファイルが見つからない、または名前が不正 / `-2` 現在の構成が取得できない / `-4` 対象ディスプレイが見つからない / `-5` 一致するディスプレイがない。その他の正の値は Win32 エラーコードです（例: 87 = ERROR_INVALID_PARAMETER）。

### プロファイルが一覧に出ない

保存場所（上記）に `.bin` があるか確認してください。ファイルが破損している場合は検証で弾かれ、一覧に表示されません。

## 配布と更新

MSIX を `.appinstaller` 経由でインストールすると、Microsoft Store を
介さずに Windows の App Installer が自動更新します。配布・リリース
手順は [docs/dev/sideload-update.md](docs/dev/sideload-update.md) を
参照してください。

## ドキュメント

- [docs/usage/gui.md](docs/usage/gui.md) / [docs/usage/cli.md](docs/usage/cli.md) — 使い方
- [docs/dev/sideload-update.md](docs/dev/sideload-update.md) — サイドロード配布と自動更新（MSIX + .appinstaller）
- [docs/README.md](docs/README.md) — ドキュメント構成と更新ルール
- [docs/third-party.md](docs/third-party.md) — サードパーティライセンス（nlohmann/json）
