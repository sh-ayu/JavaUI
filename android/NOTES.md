# JavaUI for Android: 作業メモ

対象: Minecraft Bedrock 1.26.71.1 / arm64-v8a / LeviLauncher Android（preloader の `.mcmod`）。
ブランチ `android-port`（公開版 v1.0.3 の `dc26d75` から分岐）。JavaChat とは独立していて、共有ファイルもない。

## 決定（2026-12-26）

- メニューを先に作る。タッチ専用（キーボード・コントローラー操作は対象外）。実機は Xiaomi 13T。
- Java版の見た目と配置は変えず、GUI倍率を Java の自動倍率（320x240 が入る最大の整数倍）に合わせる。
  13T では1単位=5px、ボタンの高さは100px（480dpi で約33dp）。すき間を押しても近いボタンが反応する。
- 画面を持たない操作は統合版の画面へ案内する: ワールド作成、ワールド編集、設定、言語、アクセシビリティ。
  ワールド削除は無効（編集画面から行う）。
- プレイヤー一覧（Java の Tab キー）は、2人以上いるときポーズ画面の右上に出るボタンで開く。もう一度触ると閉じる。
  プレイ中の画面にはボタンを足さない。
- HUD は Windows 版の既定と同じく、効果アイコンと得点表だけを置き換える。ハートなどは統合版のまま。
- 読み込み画面を置き換えるのは、Java 版メニューから始めた起動・接続・保存だけ。切断理由を読めないときや
  アカウント設定の案内が付くときは、統合版の切断画面を残す。
- 初回公開前に、メニュー置換を既定オンのままにするか決める（クライアント表示に影響する機能は既定オフが原則）。

## 仕組み

- `ScreenView::render` をフックし、`start_screen` / `pause_screen` の代わりに `ui/MenuRouter` を描く。
  ほかの画面は必ず元の処理に渡す（読み込み画面を止めるとワールド起動が進まない）。
- 描画は `MinecraftUIRenderContext` 自身の vtable 経由。番号は `GameAbi.hpp`。シグネチャのある4か所が
  一致しなければ何も描かない。
- ゲームへの指示はキューに積み、`ClientInstance::update` で実行する。
  - ワールド起動: 公開JNI関数 `nativeProcessIntentUriQuery("connect", query)`
  - サーバー接続: `ClientInstance` 406番 `connectToThirdPartyServer`（Windows 版と同じ関数。26.60 のヘッダー順とは位置が違う）。
    署名と一致しなければ上の JNI 関数を使う。その場合は統合版の確認ダイアログ（`user_confirm_dialog_screen`）が毎回出る。
  - ゲームに戻る: 画面スタックの `schedulePopScreen(1)`（Windows 版と同じ）。一番上が `pause_screen` のときだけ。
    1秒たっても閉じない、または断られたら、統合版のポーズ画面を出す（`ResumeWatch.hpp`）。次のポーズは Java 版に戻る。
  - 接続のキャンセルと切断画面を閉じる: 公開JNI関数 `nativeBackPressed`（下の理由で、閉じる保証はない）
  - 統合版の画面を開く: `OreUI::Router::_pushRoute`
  - ワールドを出る・終了: `requestLeaveGame` / `quit`

- 読み込み画面は、統合版の画面を動かしたまま可視フラグだけ消し、その後に上から描く。進み具合は時間からの目安。
  サーバーのリソースパック確認は別画面ではなく、この画面の `popup_dialog_factory` の子として出る。画面ごと隠すと答えられず、
  接続が止まって見える（13T 2026-12-26 18:57）。差し込み口までの経路だけ残して隠し、確認が出たら以後は統合版の画面を見せる
  （`ProgressScreen.hpp`）。差し込み口が見つからなければ隠さない。
  確認は差し込み口の子に入るとは限らない（13T 19:20 の版は子だけを見ていて検出できず、隠してしまった）。名前、増えた部品、
  サーバー接続開始から15秒（最初は6秒。遅い接続で統合版の画面が出たので延ばした）、のどれかで統合版の画面に切り替え、そのときの部品名をログに出す。
  実機（13T 19:26）では差し込み口の隣に `popup_dialog` という名前で入り、参加から2.1秒で検出、約16秒でワールドに入れた。
- ワールドを出ると、統合版は保存画面をフェードアウトさせながら、その下にタイトルを描き始める。タイトルが描かれた時点で Java 版の
  保存画面を終えると、残りのフェードが見える（13T 2026-12-26 23:13、ユーザー報告。原因はコードと画面定義からの推定）。
  保存画面が描かれなくなるまで Java 版の保存画面を続ける。上限3秒（`SavingEnd.hpp`）。重なった秒数はログの `saved;` の行に出る。
- 起動直後など、ゲームが止まって描画されない間も、メニューは画面に出たまま。時間だけで「閉じた」とみなすと、その間のタップが裏の
  統合版に渡る（13T 2026-12-27 01:47。タイトル表示の1.1秒後のタップで統合版のワールド一覧が開いた）。描画なしでゲームが4回以上
  更新されたときだけ閉じたとみなす（`Presence.hpp`）。タッチが統合版に渡ると `a touch went to the game` がログに出る。
- 「ゲームを終了」の後も約0.2秒は描画が続き、統合版のUIが一瞬見えることがある（13T 2026-12-27、ユーザー報告）。原因は未特定で、
  候補は MOD が先に止まることと、新UIのルートが開くこと。終了を押してから5秒は、画面の描画もルートも統合版に渡さない。
  どちらだったかはログの `quitting:` と `stopped` の行で分かる。5秒後も終了していなければ元に戻る。
- 切断画面は `DisconnectScreenController` の文言を使い、ボタンで「戻る」を送る。1.5秒で閉じなければ統合版の画面を出す。
- 効果アイコンとツールチップは、統合版の描画関数（`HudMobEffectsRenderer` / `HoverTextRenderer` の render）を差し替える。
  統合版が描こうとしたときだけ描くので、HUD を隠す設定にも従う。得点表は `sidebar` を非表示にして描く。
- 追加分の署名が見つからない場合は、その機能だけ止まってメニューは動く。

## 本体を調べて分かったこと（libminecraftpe.so 1.26.71.1）

逆アセンブルと、一部の関数を PC 上でエミュレーションして確認した。

- ディープリンクの `?load=<id>` は使えない。値に `=` があるとパラメーターごと捨てられ、デコードもされない。
  ワールドIDは `=` で終わる。`connect?localLevelId=` は後で %XX を戻し、`+` を空白にするので、全部エンコードして渡す。
- `connect` はワールド内では無視される。
- `ResourceLocation` のハッシュは標準の FNV-1（初期値 0xCBF29CE484222325）。BedrockTools の初期値は1桁足りない。
- `ScreenView` に vtable はない。画面名は `view+0x50 -> +0x08 -> +0x20` の文字列。
- `UIControl`: フラグ +0x18（ビット2-3が可視）、名前 +0x20、子 +0x90。`ScreenView` のコントローラーは +0x40。
- `HudScreenController` +0xA08 に、並べ替えと翻訳が済んだ得点表がある（1行 0x40、名前 +0、点数の文字列 +0x20）。
  表の題名は `Scoreboard` +0x10 の表示枠 → `Objective` +0x58。
- `Level` の仮想関数は LeviLamina のヘッダー順 +1（一覧 320、アクター 326、スコアボード 365）。
  プレイヤー一覧のノードは UUID +0x10、名前 +0x38、ホスト +0xC1。
- `DisconnectScreenController`: 題名 +0x9E0、本文 +0xA10、アカウント案内 +0xA28。値は翻訳キーのことがある。
- `getGuiScale` は `ClientInstance` の186番。185番は `getDeferredLighting` で、BedrockTools の署名はこちらに一致する。
  最初の版はこれを倍率として読み、直前の計算で残った値で「描けない」と判断して全画面が統合版のままだった（13T の動作とログに一致）。
- タイトルは設定 `oreui_entry_flow`（ID 0x2E8）が 2 のときだけ新UI（`/main-menu`）になり、それ以外は `start_screen`。
  起動時に `options.txt` の `oreui_entry_flow_last_known_state` から決まる。13T は 1（旧タイトル）。
  2 になった端末では、今の差し替えはタイトルに効かない。
- `hud_crosshair_screen` はワールド内で毎フレーム描かれる独立した画面。「上にかぶさった画面」に数えると、ポーズ画面の
  タッチが裏の統合版に抜ける（13T で Quit がマーケットプレイスになった）。新しい常時表示の画面が増えたら同じことが起きる。
- 言語とアクセシビリティのアイコンは、Windows 版と同じ Ore UI のもの（24x24）。Android では単独のファイルがなく、
  `split_install_pack.apk` の `hbui/menus-atlas-<hash>.png` にまとまっていて、位置は `hbui/atlas.json` にある。
  起動時に読んで `mods/JavaUI/cache` に写す（同梱はしない）。読めなければ自前の絵を描く。
- ワールドを抜けると、本体の 0xa9217d4 が `/main-menu` と `/play/...` を続けて開き、統合版のワールド一覧が残る（13T で確認）。
  どちらも `_pushRoute` を通るので、Java 版の「保存してタイトルへ」の後の最初の `/play` だけを止める（`LeaveRoute.hpp`）。
- `nativeBackPressed` はキー 0 の押下と解放を入れるだけで、画面が閉じる保証はない。13T ではアプリ切替から戻った後、
  「ゲームに戻る」が10回とも効かなかった（2026-12-26 17:48。通常のポーズだけでの記録はなく、キーが効かない理由は未特定）。
- サーバーは NetherNet（HTTPS で接続の交渉）が標準。本体は `https://ホスト:ポート`、`http://ホスト:ポート`、`https://ホスト:443` を
  順に試す（0xc35469c。ポートが 443 なら最初から 443 だけ）。Cloudflare の内側にあるサーバーは入力ポートに応答がなく、2回の時間切れを
  待つ。統合版の一覧は先に問い合わせて覚えているので速い。JavaUI は `GET /v1/join` を自分で送り（`JoinProbe.cpp`）、入力ポートに
  つながらず 443 が答えるときだけ 443 を渡す。結果は一覧の表示にも使う。`skynetwork-mcbe.net` がこの例で、RakNet の ping には応答しない。
- 画面を閉じる予約は、その画面を統合版が描かないと進まない（13T 2026-12-26 18:27。隠している間は閉じず、統合版の画面を
  出した直後に閉じた）。閉じる間は、見えなくしたうえで統合版に描かせる（`MenuController::hideRoot`）。
- `ClientInstance` 212番が `getCurrentSceneStack`（本体の 0x937abc8 が、これに続けて `pushScreen` = 26番を呼ぶ）。`SceneStack` の
  vtable は 0x13ad0508 で、番号は LeviLamina のヘッダー順 +1。使う前に短い2つの関数の命令を照合する。
- `game_language` は、ゲーム内で言語を選ぶまで空。その場合は端末の言語を使う。
- 行列スタックは `ScreenContext` +0x18 のカメラの +0x48（push は 0x119a46d8）。
- `_pushRoute` は 0x937e6dc。0x937bc38 は隣にある別の関数。

## 復旧

1. LeviLauncher で JavaUI を無効にして再起動する。
2. メニュー表示から10秒以内に落ちた場合、次の起動だけ自動で統合版のメニューになる（`config/menu-guard.txt`）。
   HUD とツールチップは別に数え、落ちた次の起動だけ止まる（`config/hud-guard.txt`）。
3. 部分的に切る: `config/config.json` の `hud.enabled`、`container.javaTooltip`、`menu.replaceLoadingScreen`、
   `menu.replaceDisconnect`、`tab.enabled` を `false` にする。
4. `config/config.json` の `menu.enabled` を `false` にする。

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

- ホストテスト 137件（Windows）。本体の構造の読み取りは、同じ配置の偽データで壊れた場合も含めて確認。
  13T の `/data/local/tmp` で実行したのは最初の 86件だけ。
- 署名 17個が 1.26.71.1 の本体でそれぞれ1か所だけに一致。
- 既存の `javaui_tests` 18/18、Windows 版 DLL のビルド。
- ARM64 ビルド、パッケージの中身、16KiB アラインメント、依存ライブラリ。

実機（13T、ユーザーの確認）:

- タイトル、ポーズ、「ゲームに戻る」、ワールドの起動と読み込み画面、退出後に Java 版のタイトルへ戻ること。
- サーバー一覧の人数、サーバー接続、リソースパックの確認（統合版の画面）、ダウンロード済みで確認なしの接続。
- 保存画面からタイトルへの切り替え（`SavingEnd.hpp`。ログでは統合版の保存画面が約0.4秒重なっていた）。
- 切断画面とそのボタン。言語とアクセシビリティのアイコン。
- 起動直後のタップが統合版に渡らないこと、終了時に統合版のUIが見えないこと。終了時の原因は、JavaUI が止められた後
  （`stopped`）にも本体が `start_screen` を数回描くこと（2026-12-27 のログ）。
- 効果アイコンとプレイヤー一覧が出ること。どちらも見た目に指摘あり: アイコンは角に寄りすぎ（下の未確認で対応）、
  一覧は表示を改善したい（内容はユーザーに確認中）。

## 未確認

- 「ゲームに戻る」が待たずに閉じるか。
- 接続中のキャンセル（`JoinCancel.hpp`）。直す前は統合版の保存画面とワールド一覧が出た（13T 2026-12-27）。退出と同じ流れなので、
  保存画面を隠し、`/play` を1回止め、タイトルに戻ってからサーバー一覧を出す。
- 効果アイコンの位置（右上の端から 12 単位 = 13T で 60 px。角の丸みは 90 px）。
- 得点表。
- ツールチップ。`hover_text_renderer` を使う画面だけが対象で、携帯版の持ち物画面で指でタップしたときの名前は別の部品
  （`common.item_text_label`）。タッチだけならほとんど出ない。
- ワールドアイコンの画像、JavaChat / Neat / BedrockTools との同時使用。

最初は `adb logcat -s JavaUI` を見る。`render context layout: ok` と `screen: ...` の行で、どこまで動いたか分かる。

## TODO

- [ ] Java 版の見た目のリソースパック確認画面（2026-12-26 にユーザーが「後ほど作る」と決定）。今は統合版の確認画面を出している。
  - 出るタイミングと部品名は分かっている（上の「仕組み」）。ダイアログの種類は `resource_pack_download_server_required` /
    `_optional_and_required` / `_optional` / `_required`。必須の場合のボタンは `button.join_and_download_everything` と `button.leave`。
  - 未調査: 押したボタンを統合版に伝える方法、本文と容量の読み取り。
  - 伝わらないときや知らない種類のときは、必ず統合版の確認画面に戻す（隠したままだと接続が止まる）。
  - パックが保存済みだと確認は出ない。試すときは別のサーバーを使うか、ゲーム内設定のストレージからキャッシュを消す。

## 残り

- 死亡画面: 統合版の画面を止めて復活を自前で呼ぶ必要があり、失敗すると復活できなくなる。実機で確かめながら作る。
- インベントリ: Windows 版の同梱パックは PC 用の画面が対象で、タッチ用の画面には効かない。実機の画面を見て決める。
- ハート・空腹・経験値・ホットバー・持っているアイテム名（Windows 版でも既定オフ）、得点の Tab 表示。
