# JavaUI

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
