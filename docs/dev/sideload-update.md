# サイドロード配布と自動更新（MSIX + .appinstaller）

Microsoft Store を介さなくても、MSIX を `.appinstaller` ファイル経由で
インストールすれば、Windows の App Installer が新しいバージョンを
自動で検出して更新します。この文書は、その配布・更新の仕組みと
リリース手順をまとめたものです。

## 仕組み

- 配布物は2ファイルです。
  - `EasyDisplaySwitcher.msix` — 署名済みパッケージ本体
  - `EasyDisplaySwitcher.appinstaller` — パッケージの Identity
    （Name / Publisher / Version）と更新先 URI を記した XML。
    `packaging/make-appinstaller.py` が manifest から生成します
- `.appinstaller` には `UpdateSettings` として「起動時に更新を確認
  （`HoursBetweenUpdateChecks="0"`）」が入っています。更新の検出と
  適用はアプリ本体ではなく Windows が行うため、アプリ側に更新
  コードはありません
- **初回インストールは必ず `.appinstaller` から行います。**
  `.msix` を直接インストールしたパッケージは更新先が登録されず、
  自動更新されません
- 更新が適用されるのは、新しいパッケージの Version がインストール
  済みの Version より大きい場合だけです。同値・降順は更新として
  扱われません
- 既定の更新先 URI は GitHub Releases の latest です。
  - `https://github.com/TomoTom0/display-toggle/releases/latest/download/EasyDisplaySwitcher.appinstaller`
  - `https://github.com/TomoTom0/display-toggle/releases/latest/download/EasyDisplaySwitcher.msix`
  そのため、Release の資産名は必ずこの2つのファイル名にします
- プロファイル等のデータは `%APPDATA%\easy-display-switcher\` にあり、
  パッケージの更新では消えません

## 前提

- 署名証明書（決定済み）: 署名は自己署名証明書で行います
  （Subject `CN=Muse Test`、soyo の LocalMachine ストアにあるもの。
  2026-12-17 決定）。CA 証明書への移行は予定していません。
  配布範囲が不特定多数に広がる場合は再検討します
- 自己署名のため、配布先 PC では初回にその証明書の信頼登録
  （Root / Trusted Publisher への登録）が必要です。これが初回
  インストールの前提条件です
- パッケージは manifest の Publisher と一致する証明書で署名
  されている必要があります
- repo の `packaging/AppxManifest.xml` はテンプレートです
  （Publisher は `CN=PUBLISHER_PLACEHOLDER`）。実際の Publisher は
  ビルド時に staging 側へだけ反映し、repo には実値を入れません。
  PLACEHOLDER が残ったままのパッケージは、どの経路でも作成を
  停止します

## リリース手順

1. **バージョンを上げる**

   ```bat
   python packaging\set-version.py --bump build
   REM または明示指定: python packaging\set-version.py 0.2.0.0
   ```

   `packaging/AppxManifest.xml` の Version が書き換わります。
   現在より大きくないバージョンは（`--force` を付けない限り）
   拒否されます。生成済みの `.appinstaller` も同時に書き換える
   場合は `--appinstaller <path>` を付けます。

2. **ビルドとパッケージ作成**

   ```bat
   set DT_PUBLISHER=CN=Muse Test
   set DT_PUBLISHER_DISPLAY_NAME=Muse Test
   mise run package
   ```

   `dist\msix\` に `EasyDisplaySwitcher.msix`（未署名）と
   `EasyDisplaySwitcher.appinstaller` ができます。
   ローカル検証などで更新先を変える場合は、環境変数
   `DT_APPINSTALLER_URI` / `DT_PACKAGE_URI` で URI を差し替えます。

3. **署名する**

   自己署名証明書（Subject `CN=Muse Test`、soyo の LocalMachine
   ストアにあるもの）で MSIX に署名します（signtool）。
   manifest の Publisher と一致している必要があります。
   署名の済んでいない MSIX は Windows にインストールできません。

4. **GitHub Release を作る**

   - タグ `vX.Y.Z`（例: Version 0.2.0.0 なら `v0.2.0`）で Release を作成
   - 資産として次の2ファイルを、**このファイル名のまま**添付
     - `EasyDisplaySwitcher.msix`（署名済み）
     - `EasyDisplaySwitcher.appinstaller`
   - latest のダウンロード URL が常に最新 Release を指すため、
     利用者側の設定変更は不要です

5. **利用者への案内**

   - 初回: 自己署名証明書の信頼登録（Root / Trusted Publisher へ
     登録）→ `EasyDisplaySwitcher.appinstaller` を開いてインストール
   - 以後: アプリ起動時に自動で更新が確認され、新しい Release が
     出ていれば自動で更新されます

## ローカルでの更新検証

更新先 URI をローカルの HTTP サーバ等に差し替えて
（`DT_APPINSTALLER_URI` / `DT_PACKAGE_URI`）、バージョン A を
`.appinstaller` 経由でインストールし、同じ場所のファイルを
バージョン B に差し替えてアプリを起動すると、更新が適用され
`Get-AppxPackage -Name EasyDisplaySwitcher` の Version が B に
なります。署名は A・B とも同じ自己署名証明書（`CN=Muse Test`）で
行います。

## トラブルシューティング

- **更新されない**: インストール方法が `.msix` 直接ではなかったか、
  新版の Version が旧版以下でないか、`.appinstaller` の URI に
  到達できるかを確認してください
- **インストールが拒否される**: 署名証明書が信頼されていないか、
  証明書の Subject と manifest の Publisher が一致していない
  可能性があります
- **エラー 0x80D05011（Msixvc から展開できない）**: パッケージの
  URI が http(s) の場合、展開に Msixvc サポートが必要です。
  `Get-AppxPackage -AllUsers` で `Microsoft.Msixvc` が無い環境では
  リモート URI から展開できません（soyo で実測）。その場合は
  パッケージ URI を到達可能なローカルパス／UNC に差し替えて
  検証してください。通常の Windows 11 環境では App Installer と
  ともに Msixvc が入っています
- `.appinstaller` のルート要素にある `Version="1.0.0.0"` は
  ファイル形式のバージョンであり、アプリのバージョンでは
  ありません。アプリのバージョンは `<MainPackage Version="...">`
  と manifest の Identity が持ちます
