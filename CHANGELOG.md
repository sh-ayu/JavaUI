# JavaUI

## v1.1.0

### Added

- PackPriorityOverride (PPO) is bundled and off by default. Set `embeddedPpo` to `true` to give your packs priority over a server's, with a page for all places and one per server or world.
- Resource pack changes apply on the title screen, and in local worlds with PPO, when you press Done. The screen opens on the page you used last.
- Video settings: graphics mode (Fast, Fancy, Vibrant Visuals).
- GUI scale for JavaUI from 50% to 150%, independent of Bedrock's own GUI scale.
- Java-style screens for the server trust, resource pack and online play questions.

### Changed

- JavaUI turns on Bedrock's "allow in-game graphics mode switching" option on the title screen. Set `menu.allowGraphicsSwitch` to `false` to leave it alone.

### Fixed

- The trust and resource pack questions were hidden behind the connecting screen, so some servers could not be joined.
- A server that does not answer now shows "Can't connect to server" instead of a loading screen.
- Cancelling a connection no longer brings up Bedrock's error screen, and the menus stay usable meanwhile.
- The frame rate limit kept falling back from unlimited to 30 or 60.
- Bedrock's settings return to JavaUI when they were opened in a world.
- Several moments in which Bedrock's own menus showed for a frame.

### 日本語

**追加**

- PackPriorityOverride（PPO）を内蔵しました。初期状態はオフです。`embeddedPpo` を `true` にすると、サーバーのリソースパックより自分のパックを優先できます。設定は共通と、サーバー・ワールド別に分けられます。
- リソースパックの変更が、タイトル画面と、PPO が有効なローカルワールドでは「完了」を押した時点で反映されます。前回開いていたページから始まります。
- ビデオ設定に描画モード（処理優先・描画優先・バイブラントビジュアルズ）を追加しました。
- JavaUI の GUI サイズを 50〜150% で変更できます。統合版の GUI の大きさには影響されません。
- サーバーの信頼、リソースパック、オンラインプレイの確認画面を Java 版風にしました。

**変更**

- タイトル画面で、統合版の「ゲーム内のグラフィックモードの切り替えを許可する」をオンにします。変更したくない場合は `menu.allowGraphicsSwitch` を `false` にしてください。

**修正**

- 信頼とリソースパックの確認が接続中の画面に隠れ、参加できないサーバーがありました。
- 応答のないサーバーでは、読み込み画面の代わりに「サーバーに接続できません」と表示します。
- 接続をキャンセルしたあとに統合版のエラー画面が出ることがなくなり、その間もメニューを操作できます。
- 最大フレームレートが無制限から 30 や 60 に戻る不具合を直しました。
- ワールド内で統合版の設定を開いて戻ると、JavaUI に戻るようになりました。
- 統合版のメニューが一瞬表示される場面を減らしました。

## Android v0.1.0 (preview)

First Android version, for LeviLauncher and Minecraft Bedrock 1.26.71.1 (ARM64) only. The Windows version is not changed.

- Java-style title, world list, server list, pause, loading, saving and disconnect screens with touch controls.
- Player list on the pause menu, status effects and sidebar scoreboard.
- After a crash at startup the next start uses Bedrock's menus.

Android 版の初回試用版。LeviLauncher と Minecraft Bedrock 1.26.71.1（ARM64）専用。Windows 版に変更はありません。

## v1.0.3

- Temporarily removed the UI Style selector. Menus use Modern while retaining saved Classic preferences.
- Fixed missing inventory text and duplicate item tooltips in English.
- Scoped item tooltips to the active container and kept their borders inside the screen edges.

## v1.0.2

### Fixed

- Roll back any successfully installed JavaUI hooks in reverse order when a required hook fails to install or the mod is disabled.
- Join the world-list scan worker on disable and make directory scanning cancellable so unloading JavaUI cannot leave a detached thread behind.
- Install dependencies with `lip install`: depend on `github.com/LiteLDev/LeviLamina` with a version range (`>=26.60.8 <26.61.0`) instead of the removed `#client` variant.

Windows x64 / Minecraft Bedrock 1.26.60.05 / LeviLamina 26.60.x 向け。

## v1.0.1

### Fixed

- Fix `lip install`: depend on `github.com/LiteLDev/LeviLamina` with a version range instead of the removed `#client` variant. No code changes; the DLL is the same as in v1.0.0.

## v1.0.0

First release for Minecraft Bedrock 1.26.60.05 on Windows x64 with LeviLamina Client 26.60.x.

- Choose Modern or Classic menus and switch back to Bedrock with F9.
- Create and browse worlds, customize superflat layers, edit game rules and select Bedrock behavior packs.
- Browse servers, view player status with Tab and return to the server list after disconnecting.
- Customize HUD components, inventory tooltips and keyboard shortcuts.
- Reorder global resource packs. In-world changes apply on exit unless a compatible PackPriorityOverride accepts a live reload.

### Installation

Extract `JavaUI-client-windows-x64.zip` into the instance's `mods` directory. Keep the included companion pack alongside the DLL.

### 日本語

Windows x64 向け初回リリース。統合版 1.26.60.05 と LeviLamina Client 26.60 系に対応します。メニュー、ワールド作成、サーバー一覧、HUD、インベントリ操作、リソースパックの管理をまとめて利用できます。

ZIP内の `JavaUI` フォルダーをインスタンスの `mods` に展開してください。F9で統合版のメニューに戻せます。ゲーム中のリソースパック即時反映には対応版のPPOが必要です。
