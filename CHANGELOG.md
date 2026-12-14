# JavaUI

## [1.0.1] - 2026-12-14

### Fixed

- Fix `lip install`: depend on `github.com/LiteLDev/LeviLamina` with a version range instead of the removed `#client` variant / an exact version. No code changes; the DLL is the same as in v1.0.0.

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
