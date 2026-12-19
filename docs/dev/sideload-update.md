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
  - 利用者向けの入口は、この2ファイルではなく
    `Install-EasyDisplaySwitcher.bat`（repo では `packaging/` に
    ある1ファイルのインストーラ）です。署名証明書（公開鍵）を
    Base64 で埋め込んであり、実行すると管理者へ昇格して証明書の
    信頼登録を行い、続けて `.appinstaller` の URL から最新版を
    インストールします。利用者が用意するファイルはこれ1つです
- `.appinstaller` に `UpdateSettings` は入れません。`OnLaunch` を
  入れると、起動のたびに App Installer のウィンドウが前面に出て、
  更新がある間はアプリの起動自体を塞ぎます（2026-12-19 に実機で
  再現・確認した不具合）。更新確認はアプリ自身が行います: 起動後
  にバックグラウンドで確認し（ウィンドウは出さない）、更新があれ
  ばメニューボタンにバッジドットを付け、適用は利用者がメニュー
  のダイアログから選んだときだけ進めます（後述「アプリ内更新」）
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
   - あわせて `Install-EasyDisplaySwitcher.bat`（`packaging/` の
     ものと同一ファイル。バージョンに依存しないので毎回同じ
     ファイルでよい）も資産に添付します
   - latest のダウンロード URL が常に最新 Release を指すため、
     利用者側の設定変更は不要です

5. **利用者への案内**

   - 初回: Release の資産から `Install-EasyDisplaySwitcher.bat`
     をダウンロードして実行するだけです。管理者への昇格、
     自己署名証明書の信頼登録（Root / Trusted Publisher）、
     `.appinstaller` 経由のインストール、バージョン表示までを
     1回の実行で行います
   - 以後: アプリ起動時にバックグラウンドで更新が確認され、新しい
     Release が出ていればメニューボタンにバッジが付きます。適用は
     利用者がメニューの「Check updates」から選んだときだけ進みます
     （自動では更新されません）
   - スクリプトを使わない場合は、手動でも同じことができます。
     証明書ファイル（`MuseTest.cer`、署名証明書の公開鍵）を
     管理者 PowerShell で登録し、`.appinstaller` を開きます

     ```powershell
     Import-Certificate -FilePath .\MuseTest.cer -CertStoreLocation Cert:\LocalMachine\Root
     Import-Certificate -FilePath .\MuseTest.cer -CertStoreLocation Cert:\LocalMachine\TrustedPublisher
     Add-AppxPackage -AppInstallerFile "https://github.com/TomoTom0/display-toggle/releases/latest/download/EasyDisplaySwitcher.appinstaller"
     ```

## リリース前の検証（配布物）

2026-12-19〜20 に、アプリ本体ではなく配布物側の不具合が3件続けて
出ました（`.appinstaller` の `OnLaunch` が起動を塞ぐ、bat に埋め込
まれた証明書が署名者と別物、bat の LF 改行と certutil デコード、
if ブロック内 echo の括弧で異常終了）。いずれも、証明書が登録済みの
検証機では再現しませんでした。リリースのたびに次を確認します。

1. `python3 -m unittest tests.test_packaging_tools` が通ること。
   bat の CRLF、埋め込み証明書が署名者（サムプリント
   `81DAF56B77936EE9886D44DBAB7561A1B3AFD57B`）と一致すること、
   certutil を使わないこと、if ブロック内 echo に括弧が無いこと、
   `.appinstaller` に `UpdateSettings` が無いことを固定しています
2. 署名済み MSIX の署名者サムプリント
   （`Get-AuthenticodeSignature`）が上記と一致すること。署名証明書を
   入れ替えた場合は、bat の埋め込み証明書・`EXPECTED`・テストの
   ピンを同時に更新すること
3. Release 資産の bat が repo の
   `packaging/Install-EasyDisplaySwitcher.bat` とバイト同一である
   こと（ダウンロードし直してハッシュを比べる）
4. bat の資産を差し替えたリリースでは、証明書未登録・パッケージ
   未インストールの状態から、ダウンロードした資産の実物そのままで
   インストールと起動まで通すこと。登録済みの検証機での成功は
   この確認の代わりになりません
5. パッケージ内のロゴ資産が repo の `packaging/assets` と同一で
   あること。パッケージ版のタスクバーボタンとスタートのタイルは
   ウィンドウアイコンではなくパッケージ資産から描かれます。
   v0.3.0 / v0.3.1 は、ビルドに使った staging の資産が PR #36 の
   描き直しより前のプレースホルダ（暗い四角に輪郭だけの四角）の
   ままだったため、repo の資産を直したのにタスクバーでは変わり
   ませんでした。staging の資産はリリースのたびに
   `packaging/assets` から取り直し、署名済み MSIX を展開して
   `assets\Square44x44Logo.png` のハッシュが repo のファイルと
   一致することを確認します。資産そのものの絵柄は
   `LogoAssetsTest` が固定しています

## アプリ内更新

更新確認と適用はアプリの中だけで完結します。Windows 側の自動
確認（`OnLaunch`）は使いません。実装は `src/app_update.cpp` で、
公式の App Installer API を使います。

- **起動時の確認**: 起動直後にワーカースレッドで1回だけ確認し
  ます。ウィンドウもプロンプトも出しません。結果はデータディ
  レクトリの `update-status.txt` に毎回書き、更新がある場合だ
  けメニューボタンにバッジドットが付きます（メニュー内の
  「Check updates」のグリフもアクセント色になります）
- **UI の入口**: ヘッダーのメニューボタン →「Check updates」。
  ダイアログが開いて確認が始まり、結果が表示されます。更新が
  ある場合は同じダイアログに「Update now」ボタンが出て、
  それを押すのが適用の確定操作です（確認は2段階）。適用は
  `PackageManager.AddPackageByAppInstallerFileAsync`
  （ForceTargetAppShutdown）で行い、App Installer の画面は
  一切出ません。適用中はアプリが閉じます。失敗した場合は
  ダイアログに理由と hresult が残り、黙って失敗しません
- **確認だけの API**: `Package.CheckUpdateAvailabilityAsync()`。
  `.appinstaller` 経由でインストールされたパッケージ専用で、
  更新の有無（Available / Required / NoUpdates）を返します
- **非対話トリガ**: スクリプトからは GUI と同じコードを通る
  起動引数が使えます。

  ```bat
  display_menu.exe --update-check [--update-result <path>]
  display_menu.exe --update-apply [--update-result <path>]
  ```

  - `--update-check`: 確認だけ行い、結果をファイルに書いて終了
  - `--update-apply`: 確認し、更新があれば
    `AddPackageByAppInstallerFileAsync`（ForceTargetAppShutdown）
    で適用します。適用時は配置側がこのプロセスを終了させる
    ため、結果ファイルは `phase=applying` のまま残ることが
    あります。その場合の成否はインストール済みパッケージの
    Version で判断します
  - 結果ファイルは UTF-8 の `key=value` 形式（`state` /
    `phase` / `currentVersion` / `appInstallerUri` / `applied` /
    `hresult` / `message`）。既定の場所はデータディレクトリの
    `update-result.txt` です
  - 終了コード: 0 = 更新なし、または適用完了。1 = 確認・適用の
    失敗、またはパッケージ版でない。2 = 更新があるが未適用
    （確認のみの場合）
- **パッケージ版でのみ有効**: exe を直接実行している場合
  （パッケージ identity が無い、または `.appinstaller` 経由の
  インストールでない）は、更新先が登録されていないため
  利用できません。ダイアログではその旨が表示され、非対話
  モードでは `state=NotPackaged` で終了コード 1 になります
- 自分のアプリの更新なので、manifest への `packageManagement`
  capability の追加は不要です（公式ドキュメントの記載どおり）
- ビルド上の注意: WinRT 呼び出しには C++/WinRT ヘッダを
  `third_party/cppwinrt` に同梱し、MinGW では
  `-std=c++17 -fcoroutines` でコンパイルします（mise.toml の
  build-menu / build-all）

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
- **エラー 0x80D05011（Msixvc から展開できない）**: soyo での
  実測では、パッケージ URI がローカルの HTTP サーバだった
  ときにだけ発生し、同一マシン・同一パッケージで GitHub の
  HTTPS からは（Msixvc が無い状態のまま）インストールでき
  ました。Msixvc は単体でインストールするパッケージでは
  ありません（ログに出る `MsixvcStagingSession` は AppX 展開
  エンジン内部の処理名）。このエラーが出たら、まず配信側
  （HTTP サーバの応答・到達性）を疑ってください
- `.appinstaller` のルート要素にある `Version="1.0.0.0"` は
  ファイル形式のバージョンであり、アプリのバージョンでは
  ありません。アプリのバージョンは `<MainPackage Version="...">`
  と manifest の Identity が持ちます
