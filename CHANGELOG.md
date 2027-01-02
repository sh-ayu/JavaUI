# JavaUI

## v1.1.3

### Fixed

- World list (Windows and Android): a world name, folder name or info line that does not fit now ends in "...", like Java Edition.
- Android: joining a server no longer stays on the connecting screen while Bedrock waits for an answer in one of its own dialogs.
- Android: parts of Bedrock's loading screen hidden by JavaUI are shown again when the screen changes.

The Android package now has the same version number as the Windows version. It is still unstable.

### 修正

- ワールド一覧（Windows 版・Android 版）: ワールド名、フォルダー名、情報の行が入りきらないとき、Java 版と同じように「...」で省略します。
- Android 版: サーバー接続中に統合版の確認画面が隠れ、接続中のまま進まなくなることがある不具合を直しました。
- Android 版: JavaUI が隠した統合版の読み込み画面の部品を、画面の切り替え時に元に戻します。

Android 版のバージョン番号を Windows 版にそろえました。Android 版はまだ不安定です。

## v1.1.2

### Changed

- Inventory clicks follow Java Edition 26.3:
  - Shift+click while holding an item moves that slot only; Shift+double-click moves every slot with the same item. Shift+right-click moves a slot too.
  - Shift+click from a chest fills the hotbar from its right end. Into a full chest, nothing moves. At a crafting table, items go to the grid. Armor taken off goes to the inventory first.
  - A hotbar key over a crafting result works only if that hotbar slot is empty.
- The pick block button puts a full stack of the item under the cursor on the cursor, in the creative inventory.
- Hotbar and offhand keys bound to the middle or side mouse buttons work in containers.

### Fixed

- Hotbar keys and the offhand key did nothing when one of the two slots was empty. The offhand key works in the inventory screen only: Bedrock's other container screens have no offhand slot.
- Double-clicking did not gather matching items.
- JavaUI's inventory keys did nothing in the first inventory opened after using the chat.

### 日本語

**変更**

- インベントリのクリック操作を Java 版 26.3 に合わせました。
  - アイテムを持って Shift+クリックすると、そのスロットだけを移動します。Shift+ダブルクリックで、同じアイテムをすべて移動します。Shift+右クリックでも移動します。
  - チェストからの Shift+クリックは、ホットバーの右端から入ります。チェストが満杯なら何も移動しません。作業台では作業枠に入ります。外した防具は、先に持ち物欄に入ります。
  - 完成品の上でホットバーのキーを押すと、そのホットバー枠が空のときだけ取り出します。
- クリエイティブのインベントリで「ブロック選択」ボタンを押すと、カーソルの下のアイテムを1スタック複製します。
- ホイールボタンやサイドボタンに割り当てたホットバー・オフハンドのキーが、コンテナ画面でも使えます。

**修正**

- 入れ替える2つのスロットの片方が空だと、ホットバーのキーとオフハンドのキーが効きませんでした。オフハンドのキーが使えるのは持ち物画面だけです（統合版のほかのコンテナ画面にはオフハンド枠がありません）。
- ダブルクリックで同じアイテムが集まりませんでした。
- チャットを使った後に最初に開いたインベントリで、JavaUI のキー操作が効きませんでした。

## v1.1.1

### Fixed

- Bedrock's pause menu could show for a moment when returning to the window, mostly on slow machines.
- Deleting a server asks first, as in Java.
- Clicking "Create New World" quickly sends one request only.
- The boss bar was missing: JavaUI hid Bedrock's without drawing its own. Bedrock's is shown now.
- Clicking a world or server three times, or the join button twice, starts it once.
- Changing servers from inside a world could end at the server list instead of the new server.
- A world chosen while Bedrock is still leaving another one starts as soon as it can, instead of doing nothing.
- After using Bedrock's pause menu from the Java one, the Java menu comes back the next time.
- "Vanilla Pause" opens Bedrock's pause menu right away instead of returning to the game first.
- Status effects and the scoreboard stay visible while the chat is open.
- A server deleted here no longer returns from Bedrock's own server list on the next start.
- Refreshing the world list keeps the selected world selected.
- Shift+click with an item on the cursor moves only items with the same enchantments and name.
- A full disk can no longer empty config.json or the resource pack list.
- `"enabled": false` also turns off the inventory shortcuts and tooltips.
- Bundled PPO: a problem in PPO no longer keeps JavaUI from starting.
- Bundled PPO: when two packs share a UUID, a staged folder that is a link or holds a pack with another UUID is kept.

### Added

- `hud.cacheControls` (off by default, experimental): remembers Bedrock's HUD controls instead of searching for them every frame. The gain is small.

### 日本語

**修正**

- 主に動作の重い環境で、ウィンドウに戻ったときに統合版のポーズ画面が一瞬見えることがありました。
- サーバーの削除前に、Java 版と同じ確認画面を出します。
- 「ワールドを新規作成」を連打しても、作成の要求は1回だけになります。
- ボスバーが表示されませんでした（統合版のバーを隠すだけで、JavaUI 側は描いていませんでした）。統合版のバーを表示します。
- ワールドやサーバーの行を3回クリックしたり、参加ボタンを連打したりしても、開始は1回だけになります。
- ワールド内から別のサーバーへ移るとき、移動先につながらずサーバー一覧に戻ることがありました。
- 統合版が前のワールドを閉じている間に選んだワールドは、無視されずに、準備ができ次第始まります。
- Java 版のポーズ画面から統合版のポーズ画面を開いたあと、次からは Java 版の画面に戻ります。
- ポーズ画面の「標準のポーズ画面」ボタンで、ゲームに戻らずにそのまま統合版の画面が開きます。
- チャットを開いている間も、ステータス効果とスコアボードが表示されます。
- 削除したサーバーが、次の起動で統合版の一覧から戻ってくることがありました。
- ワールド一覧を更新しても、選択中のワールドが変わりません。
- アイテムを持って Shift+クリックしたとき、エンチャントや名前まで同じアイテムだけを移動します。
- ディスクの空きがないときに、config.json やリソースパックの一覧が空になることがありました。
- `"enabled": false` で、インベントリのショートカットとツールチップもオフになります。
- 内蔵 PPO: PPO に問題があっても、JavaUI は起動します。
- 内蔵 PPO: 同じ UUID のパックが重複したとき、リンクになっているフォルダーや、別の UUID のパックが入っているフォルダーは消さずに残します。

**追加**

- `hud.cacheControls`（既定オフ、実験的）: 統合版の HUD 部品を毎フレーム探さず、覚えておきます。効果は小さめです。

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
