# JavaUI for Android: 作業メモ

対象: Minecraft Bedrock 1.26.71.1 / arm64-v8a / LeviLauncher Android（preloader の `.mcmod`）。
ブランチ `android-port`（公開版 v1.0.3 の `dc26d75` から分岐）。JavaChat とは独立していて、共有ファイルもない。

## 決定（2026-12-26）

- メニューを先に作る。タッチ専用（キーボード・コントローラー操作は対象外）。実機は Xiaomi 13T。
- Java版の見た目と配置は変えず、GUI倍率を Java の自動倍率（320x240 が入る最大の整数倍）に合わせる。
  13T では1単位=5px、ボタンの高さは100px（480dpi で約33dp）。すき間を押しても近いボタンが反応する。
- 画面を持たない操作は統合版の画面へ案内する: ワールド作成、ワールド編集、設定、言語、アクセシビリティ。
  ワールド削除は無効（編集画面から行う）。
- 初回公開前に、メニュー置換を既定オンのままにするか決める（クライアント表示に影響する機能は既定オフが原則）。

## 仕組み

- `ScreenView::render` をフックし、`start_screen` / `pause_screen` の代わりに `ui/MenuRouter` を描く。
  ほかの画面は必ず元の処理に渡す（読み込み画面を止めるとワールド起動が進まない）。
- 描画は `MinecraftUIRenderContext` 自身の vtable 経由。番号は `GameAbi.hpp`。シグネチャのある4か所が
  一致しなければ何も描かない。
- ゲームへの指示はキューに積み、`ClientInstance::update` で実行する。
  - ワールド起動・サーバー接続: 公開JNI関数 `nativeProcessIntentUriQuery("connect", query)`
  - ゲームに戻る: 公開JNI関数 `nativeBackPressed`
  - 統合版の画面を開く: `OreUI::Router::_pushRoute`
  - ワールドを出る・終了: `requestLeaveGame` / `quit`

## 本体を調べて分かったこと（libminecraftpe.so 1.26.71.1）

逆アセンブルと、一部の関数を PC 上でエミュレーションして確認した。

- ディープリンクの `?load=<id>` は使えない。値に `=` があるとパラメーターごと捨てられ、デコードもされない。
  ワールドIDは `=` で終わる。`connect?localLevelId=` は後で %XX を戻し、`+` を空白にするので、全部エンコードして渡す。
- `connect` はワールド内では無視される。
- `ResourceLocation` のハッシュは標準の FNV-1（初期値 0xCBF29CE484222325）。BedrockTools の初期値は1桁足りない。
- `ScreenView` に vtable はない。画面名は `view+0x50 -> +0x08 -> +0x20` の文字列。
- `_pushRoute` は 0x937e6dc。0x937bc38 は隣にある別の関数。

## 復旧

1. LeviLauncher で JavaUI を無効にして再起動する。
2. メニュー表示から10秒以内に落ちた場合、次の起動だけ自動で統合版のメニューになる（`config/menu-guard.txt`）。
3. `config/config.json` の `menu.enabled` を `false` にする。

画面内からは「統合版の標準UI」で切り替え、下中央の「Java版UI」ボタンで戻る。

## ビルドとテスト

`android/` で実行する。長いパスで git が失敗する場合は `core.longpaths` を環境変数で渡す。

```
xmake f -P . -p windows -a x64 -m release -o build/host -y
xmake build -P .
python scripts/test_ping.py build/host/windows/x64/release/AndroidLogicTests.exe

xmake f -P . -y -p android -a arm64-v8a -m release --ndk=<NDK r28c> --ndk_sdkver=28 --ndk_stdcxx=c++_shared
xmake build -P .
```

`build/android/arm64-v8a/release/JavaUI.mcmod` ができる。

## 確認済み（2026-12-26）

- ホストテスト 86件（Windows）。同じテストを NDK で組み、13T の `/data/local/tmp` で実行して 86件成功。
- 既存の `javaui_tests` 18/18、Windows 版 DLL のビルド。
- ARM64 ビルド、パッケージの中身、16KiB アラインメント、依存ライブラリ。

## 未確認（ゲーム内では一度も動かしていない）

- 起動、フック、描画、文字、タッチ、キーボード。
- ワールド起動、サーバー接続、統合版の画面への移動と復帰、ポーズ解除、退出。
- 退出後に統合版のワールド一覧が一瞬または残って出る可能性（Windows 版ではルートを止めて対処している）。
- ワールドアイコンの画像、JavaChat / Neat / BedrockTools との同時使用。

最初は `adb logcat -s JavaUI` を見る。`render context layout: ok` と `screen: ...` の行で、どこまで動いたか分かる。

## 残り

- HUD、Tab リスト、ツールチップ、インベントリ。
- スプラッシュの斜め文字（行列スタックの位置が必要）、読み込み画面・切断画面・死亡画面の置換。
