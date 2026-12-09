# シベリア シリーズ 日本語化プロジェクト

シベリア（Syberia）シリーズを日本語で遊べるようにする、非公式のファンメイド日本語化プロジェクトです。
Steam で販売されている版を対象にしています。
開発元・販売元とは関係ありません。

- サイト（作品の紹介・入れ方）: https://higesho.github.io/syberia-ja/
- ダウンロード: [リリース](https://github.com/higesho/syberia-ja/releases)

## 作品一覧

| 作品 | 状態 | ダウンロード |
|---|---|---|
| シベリア（Syberia） | 公開中 | [Syberia_JP.zip](https://github.com/higesho/syberia-ja/releases/tag/syberia1-v1.1) |
| シベリア2（Syberia II） | 公開中 | [Syberia2_JP.zip](https://github.com/higesho/syberia-ja/releases/tag/syberia2-v1.1) |
| シベリア3（Syberia 3） | 公開中 | [Syberia3_JP.zip](https://github.com/higesho/syberia-ja/releases/tag/syberia3-v1.0) |

入れ方と外し方は、サイトの各作品のページをご覧ください。
どのパッチも、ゲームのファイルを書き換えません。配布物には原作のプログラムやデータは入っていません。

## ソース

`src/syberia1/`（シベリア）と `src/syberia2/`（シベリア2）は、それぞれの日本語化 DLL（`winmm.dll`）のソースです。Visual Studio 2022 の `build.bat` でビルドします。

`src/syberia3/`（シベリア3）は、日本語化 DLL（`version.dll`）のソースです。C の部分と、DLL に埋め込む C# の部分（`managed/`）があります。`build.bat` は Visual Studio 2022 とゲームの `Syberia3_Data\Managed` を使ってビルドします。フックには MinHook（`minhook/`、BSD ライセンス）を使っています。

## ご意見・誤訳の報告

誤訳や不自然な訳に気づいたら、Issues で教えてください。

## クレジット・権利

- Syberia は Microids の商標です。ゲームの画像・文章の権利は原作の権利者にあります。
