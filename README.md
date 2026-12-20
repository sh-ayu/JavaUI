<img src="assets/icon.png" width="84" alt="">

# JavaUI

[日本語](README_JA.md) · [Releases](https://github.com/sh-ayu/JavaUI/releases) · [Changelog](CHANGELOG.md)

JavaUI brings Java-style menus and inventory controls to Minecraft Bedrock on Windows. Create a world, edit game rules, join a server or reorder resource packs from the same set of menus.

**Target** — Minecraft Bedrock 1.26.60.05 on Windows x64 with LeviLamina Client 26.60.x. Built with 26.60.10.

**Optional companions** — [JavaChat](https://github.com/sh-ayu/JavaChat) provides the chat interface. [PackPriorityOverride](https://github.com/sh-ayu/PackPriorityOverride) (PPO) v0.3.0-beta.1 or later can apply resource pack changes in a local world when you press Done. Both are distributed separately.

![Terrain loading screen while entering a world](assets/loading.png)

## Install

1. Close Minecraft and download `JavaUI-client-windows-x64.zip` from Releases.
2. Extract the entire `JavaUI` folder into your instance's `mods` directory. Check for `mods/JavaUI/JavaUI.dll` and `mods/JavaUI/resource_packs/JavaUI_Pack/`.
3. Start the instance in LeviLauncher. Press **F9** to switch between JavaUI and Bedrock menus.

Keep `mods/JavaUI/config/` and `mods/JavaUI/data/` when updating. If the game fails to start, close it and move the JavaUI folder out of `mods`.

## Controls and defaults

Open JavaUI Settings in game or edit `mods/JavaUI/config/config.json` while Minecraft is closed.

| Feature | Controls and defaults |
| --- | --- |
| Menus | Modern (1.20.5+). Classic is temporarily unavailable. Saved preferences are preserved. |
| World creation | Seed, difficulty, superflat layers, game rules and behavior packs |
| Multiplayer | Server browser, latency, connection and disconnect screens. Hold Tab for the player list |
| HUD | Boss bar, effects, scoreboard and offhand enabled. Hotbar, vitals, XP and held item name replacements start disabled |
| Inventory | Hover a slot and press a hotbar key to swap, F for offhand, or double-click to collect matching items |
| Drop | Press the drop key for one item or Ctrl + drop for a stack. Hotbar and drop keys follow your Bedrock bindings |

## Compatibility

- **Data Packs** selects Bedrock behavior packs. Java Edition data packs are unsupported. Install the resource and behavior parts of an add-on under `resource_packs` and `behavior_packs` respectively. Dependency support varies by add-on.
- Use Bedrock's creation screen for experiments. It starts with its own defaults and does not import your draft settings.
- To apply pack changes without leaving a local world, install PPO and set `hotReload.allowExternalRestack` and `hotReload.diagComposeTrace` to `true` in PPO's `config/config.json`, then restart the game. This live reload is experimental and limited to local worlds. On servers, or when PPO is absent or declines the request, leave the world and re-enter to apply the changes.
- MercuryUI takes priority over menus by default when detected. Other modules remain configurable.
- Your config may contain saved server addresses and recent world details. Remove them before sharing a bug report.

## Build

Use xmake 3.0 or later, clang-cl and the Windows SDK. Packaging requires Python 3.11 or later.

```powershell
xmake f -m release --with_mod=y -y
xmake build javaui_tests
xmake run javaui_tests
xmake build JavaUI
python scripts/package.py
```

The client ZIP and SHA-256 checksum are written to `dist/`. To work on the standalone tests without LeviLamina, configure with `--with_mod=n` and run only the test target.

[MIT License](LICENSE). This is an unofficial project. It is not approved by or associated with Mojang or Microsoft.
