"""Build and verify the release archives from an xmake release build (Python 3.11+)."""
import hashlib
import json
from pathlib import Path
import re
import tomllib
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / "bin/JavaUI"
OUT = ROOT / "dist"
ASSET = "JavaUI-client-windows-x64.zip"
PACK = "resource_packs/JavaUI_Pack/"


def require(ok, message):
    if not ok:
        raise SystemExit(message)


def read(path):
    return path.read_text(encoding="utf-8-sig")


def archive(name, files):
    target = OUT / name
    tmp = target.with_suffix(".zip.tmp")
    with ZipFile(tmp, "w") as z:
        for relative, path in sorted(files.items()):
            entry = ZipInfo("JavaUI/" + relative)
            entry.external_attr = 0o100644 << 16
            z.writestr(entry, path.read_bytes(), compress_type=ZIP_DEFLATED)
    with ZipFile(tmp) as z:
        require(z.testzip() is None and len(z.infolist()) == len(files), "ZIP integrity error")
        for relative, path in files.items():
            require(z.read("JavaUI/" + relative) == path.read_bytes(), relative)
    tmp.replace(target)
    digest = hashlib.sha256(target.read_bytes()).hexdigest()
    checksum = f"{digest}  {name}\n"
    (OUT / (name + ".sha256")).write_bytes(checksum.encode())
    print(f"{len(files)} files: {checksum.strip()}")


def main():
    manifest = json.loads(read(ROOT / "manifest.json"))
    lip = tomllib.loads(read(ROOT / "lip.toml"))
    tooth = json.loads(read(ROOT / "tooth.json"))
    version = manifest["version"]
    lua = read(ROOT / "xmake.lua")
    code = read(ROOT / "src/mod/JavaUIMod.cpp")
    require(manifest == json.loads(read(BIN / "manifest.json")), "Rebuild the mod manifest")
    require(manifest["platform"] == "client" and manifest["entry"] == "JavaUI.dll", "Wrong target")
    require(version == lip["version"] == tooth["version"] and f'modVersion = "{version}"' in lua
            and f"JavaUI v{version} enabled" in code and f"## v{version}" in read(ROOT / "CHANGELOG.md"),
            "Versions differ")
    variant = lip["variants"][""][0]
    legacy = tooth["variants"][0]
    require(lip["id"] == tooth["tooth"] and lip["info"]["logo"] == tooth["info"]["avatar_url"]
            == f'https://raw.githubusercontent.com/{lip["id"].split("/", 1)[1]}/main/assets/icon.png',
            "Check repository and icon URL")
    require(variant["side"] == "client" and variant["platform"] == legacy["platform"] == "win-x64"
            and variant["deps"] == legacy["dependencies"] == {"github.com/LiteLDev/LeviLamina": ">=26.60.8 <26.61.0"},
            "Check dependencies")
    for item, key in ((variant, "id"), (legacy, "tooth")):
        asset = item["assets"][0]
        url = asset["urls"][0].replace("{{" + key + "}}", lip["id"]).replace("{{version}}", version)
        require(url == f'https://{lip["id"]}/releases/download/v{version}/{ASSET}', url)
        place = (asset.get("place") or asset["placements"])[0]
        require(place["src"] == "JavaUI/" and place["dest"] == "mods/JavaUI/", "Bad installation path")

    dll = BIN / manifest["entry"]
    binary = dll.read_bytes()
    offset = int.from_bytes(binary[60:64], "little")
    require(binary[:2] == b"MZ" and binary[offset:offset+6] == b"PE\0\0\x64\x86", "Expected x64 PE")
    require(b"javaui-trace.log" not in binary and b"bg cubemap ph=" not in binary, "Diagnostic build")
    require(binary == (ROOT / "build/windows/x64/release/JavaUI.dll").read_bytes(), "Stale DLL")
    require(b"\\users\\" not in binary.lower(), "Local profile path in DLL")
    pack = json.loads(read(ROOT / PACK / "manifest.json"))
    require(pack["header"]["uuid"] in code and pack["header"]["version"] == pack["modules"][0]["version"],
            "Check companion pack identity")
    runtime = {"JavaUI.dll": dll, "manifest.json": ROOT / "manifest.json", "LICENSE": ROOT / "LICENSE"}
    for notice in ["LICENSE", "THIRD_PARTY_NOTICES.txt"]:
        runtime["licenses/ppo/" + notice] = ROOT / "vendor/ppo" / notice
    for filename in ["manifest.json", "ui/chest_screen.json", "ui/furnace_screen.json",
                     "ui/hud_screen.json", "ui/inventory_screen.json", "ui/ui_common.json", "ui/online_safety_screen.json",
                     "ui/popup_dialog.json", "ui/progress_screen.json"]:
        relative = PACK + filename
        src = ROOT / relative
        require(src.read_bytes() == (BIN / relative).read_bytes(), "Stale pack file " + relative)
        json.loads(re.sub(r"(?m)^\s*//.*$", "", read(src)))
        runtime[relative] = src

    solid = PACK + "textures/javaui/solid.png"
    require((ROOT / solid).read_bytes() == (BIN / solid).read_bytes(), "Stale dialog texture")
    runtime[solid] = ROOT / solid
    progress = json.loads(read(ROOT / PACK / "ui/progress_screen.json"))["resource_pack_download_popup_base"]
    require(progress["max_size"] == ["100%", "100%"], "Pack dialog inherits the vanilla half-width cap")
    flat = json.loads(read(ROOT / PACK / "ui/online_safety_screen.json"))["javaui_flat"]
    require(flat["texture"] == "textures/javaui/solid" and not flat["keep_ratio"], "Invalid dialog fill")

    source = {k: v for k, v in runtime.items() if k != "JavaUI.dll"}
    for name in [".gitignore", "README.md", "README_JA.md", "CHANGELOG.md", "lip.toml", "tooth.json",
                 "assets/icon.png", "assets/loading.png", "scripts/package.py", "xmake.lua"]:
        source[name] = ROOT / name
    for path in (ROOT / "vendor/ppo").rglob("*"):
        if path.is_file() and (path.suffix in [".cpp", ".h", ".txt", ".md"] or path.name == "LICENSE"):
            source[path.relative_to(ROOT).as_posix()] = path
    for pattern in ["src/*/*.cpp", "src/*/*.h", "tests/*.cpp"]:
        for path in ROOT.glob(pattern):
            source[path.relative_to(ROOT).as_posix()] = path
    for path in source.values():
        require(path.resolve().is_relative_to(ROOT) and path.is_file(), str(path))
    OUT.mkdir(exist_ok=True)
    archive(ASSET, runtime)
    archive(f"JavaUI-v{version}-source.zip", source)


if __name__ == "__main__":
    main()
