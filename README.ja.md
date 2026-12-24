# 文件归集器 (FileGather)

[简体中文](README.md) | [English](README.en.md) | [Español](README.es.md) | [Português](README.pt.md) | [Français](README.fr.md) | [Deutsch](README.de.md) | [日本語](README.ja.md) | [한국어](README.ko.md)

[![Version](https://img.shields.io/badge/version-0.2.2-blue.svg)](https://github.com/bg2foa/FileGather/releases)
[![Platform](https://img.shields.io/badge/platform-Windows%20x64%20%2F%20x86-lightgrey.svg)](#)
[![Language](https://img.shields.io/badge/language-C%2B%2B17-00599C.svg)](#)
[![License](https://img.shields.io/badge/license-GPL--3.0-blue.svg)](LICENSE)

**FileGather（ファイル整理ツール）** は、黒・白・青のフラットデザインを採用した Windows 向けのミニマルなファイル整理ツールです。ネイティブ C++17 と Win32 API による静的コンパイルで単一ファイルとして動作し、外部ランタイム不要で、左右 2 ペインの GUI、スクリプト自動処理向けの CLI、および 10 言語（簡体字中国語、繁体字中国語、英語、フランス語、ドイツ語、日本語、韓国語、ポルトガル語、ロシア語、スペイン語）の完全ローカライズを提供します。

---

## 主な機能

- **USB 経由のスマートフォンストレージ対応（MTP / WPD）**：スマートフォンを USB で PC に接続すると（Android の MTP「ファイル転送」モード、iPhone のポータブルデバイス、USB マスストレージ）、左の「ソースフォルダー」と右の「ターゲットフォルダー」の両方からスマートフォン内のフォルダー選択・閲覧・作成および読み書きが可能です（`mtp://<端末名>/<ストレージ名>/...`）。USB の抜き差しを自動検知し、CLI から直接 `mtp://` パスを指定することもできます。
- **同種ファイルの一括整理**：ソースフォルダー（サブフォルダーを含む再帰スキャン、または現在のフォルダーのみ）から、指定した種類のファイルを**移動（切り取り）**または**コピー**してターゲットフォルダーにまとめます（ソースとターゲットを同一にすることも可能です）。
- **ファイル種類と拡張子の柔軟な設定**：画像・動画・音声・文書・圧縮ファイル・インストーラー・コードと設定・すべてのファイルのプリセットに加え、「その他」チェックボックスで独自の拡張子を指定可能（プレースホルダーは「例：.jpg, .png（カンマ区切り）」に統一され、半角英字・数字・`.`・カンマ `,`・スペースの入力に対応）。
- **重複処理と安全な整理ポリシー**：
  - **同名ファイル処理**：自動連番リネーム（`名前 (1).ext`）、既存ファイルをスキップ、新しい場合のみ上書き、直接上書き；
  - **保存形式**：ターゲットへそのまま配置、または拡張子ごとにサブフォルダーを作成；
  - **安全設計**：ターゲットがソースの内部にある場合は無限ループ防止のため自動スキップし、ソースとターゲットが同一の場合は自己上書きを防止します。移動後の空サブフォルダー削除、同名同サイズのスキップ、実行中の安全なキャンセルに対応。
- **フラットな 3:2 固定画面と 10 言語ローカライズ**：黒・白・青の 3 色を基調とし、赤は警告・エラー・停止のみに使用。リサイズ不可・最大化ボタンなしの 3:2 固定ウィンドウ。既定は簡体字中国語で、右上の「言語」メニューから「システム設定に従う」および 10 言語（簡体字中国語、繁体字中国語、English、Français、Deutsch、日本語、한국어、Português、Русский、Español）へ即座に切り替え可能です（システム設定を先頭に置き、簡中・繁中の後は英語名のアルファベット順に並び、設定はユーザーごとに保存されます）。メイン画面、オプション、バージョン情報、端末/ローカル選択、ログ出力、CLI（`--lang`）、インストーラー、アンインストーラーまで完全にローカライズされています。
- **2 つの配布形態（x64 / x86 ネイティブ静的ビルド）**：
  - **インストーラー版（`build/x64/FileGather-Setup-x64.exe` / `build/x86/FileGather-Setup-x86.exe`）**：既定のインストール先は `C:\Program Files\bg2foa-tools\FileGather` です。「参照...」からフォルダーを選ぶと `<指定フォルダー>\bg2foa-tools\FileGather` に自動設定され、入力欄を直接編集した場合はそのパスのまま変更せずインストールします。インストーラーとアンインストーラーは 10 言語対応で、既定では Windows のシステム表示言語に自動追従し、言語切替ボタンはありません。SemVer 判定、スタートメニュー／デスクトップのショートカット、フォルダー右クリックメニュー、標準アンインストーラー（`bg2foa-tools` が空の場合のみ安全に削除）を備えます。
  - **ポータブル版（`build/x64/FileGather-x64.exe` / `build/x86/FileGather-x86.exe`）**：レジストリを変更せず GUI と CLI の全機能を使える単一実行ファイルです。
- **GUI と CLI の両対応**：引数なしで GUI が起動し、`gather` / `scan` サブコマンド（`--lang` / `--json` 対応）で自動化も可能です。

---

## ディレクトリ構成

```text
FileGather/
├── build.ps1                     # 単体テストおよび x64/x86 ビルドスクリプト
├── LICENSE                       # GNU General Public License v3.0
├── README.md                     # 简体字中国語ドキュメント（デフォルト）
├── README.en.md                  # 英語ドキュメント
├── README.es.md                  # スペイン語ドキュメント
├── README.pt.md                  # ポルトガル語ドキュメント
├── README.fr.md                  # フランス語ドキュメント
├── README.de.md                  # ドイツ語ドキュメント
├── README.ja.md                  # 日本語ドキュメント
├── README.ko.md                  # 韓国語ドキュメント
├── .gitignore                    # Git 除外設定
├── src/
│   ├── main.cpp                  # エントリーポイント（GUI / CLI / インストール版）
│   ├── core/                     # 整理・スキャン・スマホストレージエンジン
│   ├── gui/                      # フラット Win32 GUI（app / dialogs / icons / i18n*）
│   ├── cli/                      # CLI サブコマンド（gather / scan / --lang / --json）
│   ├── shell/                    # フォルダー右クリックメニューとインストール検出
│   ├── setup/                    # 自己展開 LZMS インストーラーとアンインストーラー
│   ├── tools/                    # LZMS パッケージ作成ツール（pack_payload）
│   └── res/                      # アイコン、マニフェスト、バージョンリソース（.rc）
├── tests/
│   └── test_core.cpp             # コア・インストールパス・10 言語テストスイート
└── build/                        # アーキテクチャ別ビルド出力
    ├── x64/                      # 64 ビット版（FileGather-x64.exe / FileGather-Setup-x64.exe）
    └── x86/                      # 32 ビット版（FileGather-x86.exe / FileGather-Setup-x86.exe）
```

---

## ビルドとテスト

### 動作環境

- Windows 10 / Windows 11
- **LLVM-MinGW (UCRT)** ツールチェーン（`x86_64-w64-mingw32-clang++.exe`、`i686-w64-mingw32-clang++.exe`、`windres`、`llvm-readobj`。WinGet で `MartinStorsjo.LLVM-MinGW.UCRT` を導入するか、環境変数 `LLVM_MINGW_BIN` を設定してください）

### ビルドコマンド

ソースのルートディレクトリで PowerShell を実行します：

```powershell
# ユニットテストを実行し、build\x64\ と build\x86\ に全 4 バイナリをビルド
.\build.ps1

# テストをスキップして高速再ビルド
.\build.ps1 -SkipTests
```

`build/x64/` および `build/x86/` に以下のファイルが生成されます：
- `FileGather-Setup-x64.exe` / `FileGather-Setup-x86.exe`：自己展開インストーラー
- `FileGather-x64.exe` / `FileGather-x86.exe`：ポータブル単一実行ファイル

---

## コマンドライン（CLI）の使い方

```powershell
# バージョンとヘルプの表示
FileGather-x64.exe --version
FileGather-x64.exe --help --lang ja-JP

# 一致ファイルのスキャン（JSON 出力）
FileGather-x64.exe scan -s "D:\Photos" -e ".jpg,.png" --json

# 一致ファイルを再帰的に移動（自動連番リネームと空フォルダー削除）
FileGather-x64.exe gather -s "D:\Docs" -t "D:\Collected" -e ".pdf,.docx" --mode move --conflict rename --cleanup-empty

# コピーして拡張子ごとにサブフォルダー作成（ソースとターゲット同一可）
FileGather-x64.exe gather -s "D:\Media" -t "D:\Media" --preset image --mode copy --organize by-ext --json
```

---

## ライセンスと免責事項

本プロジェクトは **GNU General Public License v3.0（GPLv3）** のもとで公開されています。詳細は [LICENSE](LICENSE) をご覧ください。

- **許可**：商用利用を含む自由な使用、複製、改変、再配布。
- **条件**：原版または改変版を配布する際は、著作権表示と GPLv3 ライセンス文を保持し、対応する完全なソースコードを提供し、派生物も **GPLv3** で公開する必要があります。

**免責事項**：本ソフトウェアは「現状のまま（AS-IS）」提供され、明示・黙示を問わずいかなる保証もありません。重要なデータを一括移動する前に、必ずコピーで動作確認してください。
