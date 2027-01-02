<img src="assets/icon.png" width="84" alt="">

# JavaUI

[日本語](README_JA.md) · [Releases](https://github.com/sh-ayu/JavaUI/releases) · [Changelog](CHANGELOG.md)

JavaUI brings Java-style menus and inventory controls to Minecraft Bedrock on Windows. Create a world, edit game rules, join a server or reorder resource packs from the same set of menus.

An Android preview is available as a separate package: see [Android (preview)](#android-preview). Everything else on this page describes the Windows version.

**Target** — Minecraft Bedrock 1.26.60.05 on Windows x64 with LeviLamina Client 26.60.x. Built with 26.60.10.

**Optional companion** — [JavaChat](https://github.com/sh-ayu/JavaChat) provides the chat interface (separate download). [PackPriorityOverride](https://github.com/sh-ayu/PackPriorityOverride) (PPO), which gives your resource packs priority, is bundled.

![Terrain loading screen while entering a world](assets/loading.png)

If you enjoy JavaUI, a star on GitHub helps other players find it.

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
| HUD | Effects, scoreboard and offhand enabled. Hotbar, vitals, XP and held item name replacements start disabled |
| Inventory | Hover a slot and press a hotbar key to swap, F for offhand, or double-click to collect matching items |
| Video settings | Graphics mode (Fast, Fancy, Vibrant Visuals), frame rate limit and more |
| Resource packs | Reorder and search. Changes apply with Done on the title screen; in a world, use the [bundled PPO](#resource-pack-priority-ppo) |
| GUI scale | 50–150% in JavaUI Settings (default 100%), applied when you release the slider. Independent of Bedrock's GUI scale |
| Drop | Press the drop key for one item or Ctrl + drop for a stack. Hotbar and drop keys follow your Bedrock bindings |

## Compatibility

- **Data Packs** selects Bedrock behavior packs. Java Edition data packs are unsupported. Install the resource and behavior parts of an add-on under `resource_packs` and `behavior_packs` respectively. Dependency support varies by add-on.
- Use Bedrock's creation screen for experiments. It starts with its own defaults and does not import your draft settings.
- On the title screen JavaUI turns on Bedrock's "allow in-game graphics mode switching" option. Set `menu.allowGraphicsSwitch` to `false` to leave it alone.
- A world or server chosen right after cancelling a connection starts a few seconds later, once Bedrock has finished with the cancelled one.
- MercuryUI takes priority over menus by default when detected. Other modules remain configurable.
- Your config may contain saved server addresses and recent world details. Remove them before sharing a bug report.

## Resource pack priority (PPO)

Puts your own resource packs above those of a server or world. Off by default.

1. Close Minecraft, set `embeddedPpo` to `true` in `mods/JavaUI/config/config.json` and start the game.
2. Put your packs (`.mcpack`, `.zip` or folders) into `mods/PackPriorityOverride/packs/` and restart.
3. Open Options → Resource Packs. The button left of the search box switches between the pages.

| Page | Where it applies |
| --- | --- |
| Global Resources | Bedrock's own setting, everywhere |
| PPO: Common | Every world and server without a page of its own |
| PPO: *name* | That world or server only. Replaces the common page there |

- To apply changes right away inside a local world, set `hotReload.allowExternalRestack` and `hotReload.diagComposeTrace` to `true` in PPO's `config/config.json` and restart (experimental). On servers, changes apply when you rejoin.
- UI and font files in a server's pack keep priority over yours. Some servers restrict pack changes; check their rules.
- To stop using it, set `embeddedPpo` back to `false`. Your files in `packs` stay.
- An installed standalone PPO is used instead. Both share the same settings and packs.

## Android (preview)

**The Android version is still unstable.** Expect display problems and crashes.

Java-style menus with touch controls for LeviLauncher on Android. It is made for **Minecraft Bedrock 1.26.71.1 (ARM64) only** and does nothing on other versions. So far it has been tested on one phone, a Xiaomi 13T.

**Included** — title, world list, server list, pause, loading, saving and disconnect screens, the player list (a button on the pause menu), status effects and the sidebar scoreboard.

1. Close Minecraft and download `JavaUI-client-android-arm64.mcmod` from Releases.
2. Import it in LeviLauncher and start the game. The Java menus are on from the first start.

- **Switch menus**: tap **Vanilla Bedrock UI** on the title screen or **Vanilla Pause** on the pause screen. The **Java UI** button at the bottom brings the Java menus back.
- **Turn it off**: disable JavaUI in LeviLauncher and restart the game. If the game crashes within 10 seconds of the first Java menu, the next start uses Bedrock's menus automatically.
- **Settings**: `config/config.json` in the JavaUI mod folder. Close the game before editing it.

Known limits:

- Devices on which Bedrock uses its new title screen keep that title screen.
- The death screen, the inventory, world creation, settings and the resource pack question are Bedrock's own.
- The sidebar scoreboard can overlap the touch buttons at the right edge of the screen, and a camera hole on that side can cover it.

## Build

Use xmake 3.0 or later, clang-cl and the Windows SDK. Packaging requires Python 3.11 or later.

```powershell
xmake f -m release --with_mod=y -y
xmake build javaui_tests
xmake run javaui_tests
xmake build JavaUI
python scripts/package.py
```

For the Android package see [android/NOTES.md](android/NOTES.md) (Japanese).

The client ZIP and SHA-256 checksum are written to `dist/`. To work on the standalone tests without LeviLamina, configure with `--with_mod=n` and run only the test target.

[MIT License](LICENSE). This is an unofficial project. It is not approved by or associated with Mojang or Microsoft.
