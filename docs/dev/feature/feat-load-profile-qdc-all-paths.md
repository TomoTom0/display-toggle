# LoadProfileのQDC_ALL_PATHS移行

## 状態: 実装済み

`LoadProfile` は `QDC_ALL_PATHS` で現在のパスを取得する実装に移行済み（PR #4）。取得は共通ヘルパー `QueryAllPaths`（`ERROR_INSUFFICIENT_BUFFER` 時に最大5回リトライ）に集約されている。以下は移行前の問題点の記録。

## 現状（移行前）

`LoadProfile`で`QDC_ONLY_ACTIVE_PATHS`を使用して現在のパスを取得しているため、プロファイルロードによる無効モニターの有効化ができない。現在アクティブなモニターの座標更新のみ可能。

## 問題点

- プロファイル管理ツールとして、保存時の有効/無効状態を復元できなければならない
- 現在の実装では、無効モニターをプロファイルから再有効化できない
- Error 87（adapterId不一致）を回避するためにQDC_ONLY_ACTIVE_PATHSに限定した経緯がある

## 改善案

1. `QDC_ALL_PATHS`で現在の全パス（アクティブ+非アクティブ）を取得
2. 保存されたパスの`adapterId`や`id`を現在のシステムのデバイス情報で上書き（マッチング）
3. 更新された`savedPaths`を`SetDisplayConfig`に渡す
4. フレンドリー名マッチングでadapterId/idを現在の値に置き換える

## 優先度

medium

## 関連

- PR: #3
- Thread ID: PRRT_kwDOR-8Xt856Zlmv
- タスク: TASK-20
- 関連ファイル: src/display_toggle.cpp
