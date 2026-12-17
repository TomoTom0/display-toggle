# ドキュメント構成

## 常時更新が必要なドキュメント

| ドキュメント | 更新タイミング |
|-------------|---------------|
| `docs/usage/cli.md` | CLIコマンドの追加・変更時 |
| `docs/usage/gui.md` | GUI機能・レイアウトの変更時 |
| `docs/design/gui-redesign.md` | GUI設計の変更時 |
| `docs/dev/20260407/api-design.md` | CLI仕様、コマンド追加・変更時 |
| `docs/dev/20260407/verification-results.md` | 動作検証結果の更新時 |
| `docs/dev/20260407/display-api-knowledge.md` | Windows DisplayConfig APIの知見追加時 |
| `docs/dev/ms-store-publishing.md` | MSIXパッケージ・ストア申請手順の変更時 |
| `docs/dev/sideload-update.md` | サイドロード配布・自動更新（.appinstaller）の仕組み・リリース手順の変更時 |
| `docs/design/display-position-editor.md` | Display Position Editor の設計・仕様変更時 |
| `docs/third-party.md` | サードパーティライブラリの追加・版数変更時 |
| `docs/dev/feature/*.md` | 機能単位の検討・移行記録。完了したものは冒頭に状態を明記する |

## 更新が必要な条件

- 新しいコマンドを追加した場合
- 既存コマンドの引数・動作を変更した場合
- 新しい検証結果が得られた場合
- プロファイルの仕様を変更した場合
- GUIの機能・レイアウトを変更した場合
- メニュー構成を変更した場合
