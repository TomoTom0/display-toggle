# テスト構成

## テスト方針

このプロジェクトはWindows DisplayConfig APIに依存するC++ CLIツールのため、自動ユニットテストが困難な部分が多い。以下のテスト手法を組み合わせる。

## テスト手法

### 自動ユニットテスト

Windows APIを必要としないロジックのテスト。`mise run test`で実行。

| テストファイル | 対象 |
|---|---|
| `tests/test_coord_util.cpp` | 座標変換、位置正規化、ギャップスナップ、プロファイル名検証 |
| `tests/test_profile_match.cpp` | プロファイル表示の可用性判定、非アクティブディスプレイの解像度スキップ |
| `tests/test_theme.cpp` | テーマカラー取得（ライト/ダーク）、設定変更検知、ブラシキャッシュ |
| `tests/test_dpi.cpp` | DPIスケーリング計算、DpiUpdateのwParamパース |
| `tests/test_update_logic.cpp` | 更新確認結果（PackageUpdateAvailability）の解釈、終了コード |

### 手動検証

ディスプレイ構成の変更を伴う操作は、実際の環境での手動検証が必須。

検証項目：
- save/loadの動作確認
- disableの動作確認
- generateの動作確認
- プロファイル切り替えの往復確認

## テスト更新が必要なタイミング

- 新しいコマンドを追加した場合
- save/loadのプロファイル形式を変更した場合
- パス生成ロジックを変更した場合
- `CountAvailableDisplays`/`IsProfileLoadable`の判定ロジックを変更した場合
- `coord_util`の関数仕様を変更した場合
- `ThemeColors`のカラーパレットを変更した場合
- `ThemeGetColors`/`ThemeHandleSettingChange`のロジックを変更した場合
- `Dpi()`のスケーリング計算を変更した場合
- `DpiUpdate`のwParamパースを変更した場合
- `update_logic`の結果解釈・終了コードを変更した場合
