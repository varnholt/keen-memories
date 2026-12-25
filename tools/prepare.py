"""Gets what a build needs.

Usage: python tools/prepare.py [libraries] [game]     (only the libraries when nothing is named)

The game is only needed for tests.
"""
import hashlib
import io
import pathlib
import subprocess
import sys
import urllib.request
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
ORIGINAL = ROOT / "original"
LIBRARIES = ROOT / "build" / "deps"

# Episode 4 is shareware. Both archives hold the same four files, version 1.4 EGA.
SOURCES = [
    "https://dosgames.com/files/DOSBOX_KEEN4.ZIP",
    "https://archive.org/download/Keen4e-sw/keen4.zip",
]
GAME_FILES = {
    "KEEN4E.EXE": "bdbb46746e02c0dddcba9b24fa464c26cc7e3514a3b3931267c8c17b9fb9c405",
    "EGAGRAPH.CK4": "9805168fb910385ad40455541cbcfa1aaa61f9d81b2504274ee0ca0ec4b71550",
    "GAMEMAPS.CK4": "01186f8cb99257b69a4f475186deb9ba79b872ed52378131c79c21f6344753ea",
    "AUDIO.CK4": "66dcf6070a4bc5c8933815b15dab7145ddcccb959f8f43af2a0449b085a04366",
}

REPOSITORIES = {
    "sdl": ("https://github.com/libsdl-org/SDL.git", "402fc52af4e731184ad6a704068b5ccd27d8f1b8"),
    "opl3": ("https://github.com/nukeykt/Nuked-OPL3.git", "267ec689abd2792469698a85bec1ebb4d57254ce"),
    "imgui": ("https://github.com/ocornut/imgui.git", "6d910d5487d11ca567b61c7824b0c78c569d62f0"),
    "tsf": ("https://github.com/schellingb/TinySoundFont.git", "a3621a19c6504885cd9583e6e26c35bc954fc8ec"),
    "gugs": ("https://github.com/mrbumpy409/GeneralUser-GS.git", "684543d5e5efaef08d02be50dcda8d552478fa60"),
}


def is_right(name, data):
    return hashlib.sha256(data).hexdigest() == GAME_FILES[name]


def have_game():
    return all((ORIGINAL / name).exists() and is_right(name, (ORIGINAL / name).read_bytes()) for name in GAME_FILES)


def download_game():
    for source in SOURCES:
        try:
            request = urllib.request.Request(source, headers={"User-Agent": "Mozilla/5.0"})
            archive = zipfile.ZipFile(io.BytesIO(urllib.request.urlopen(request, timeout=60).read()))
            files = {name: archive.read(name) for name in GAME_FILES}
        except (OSError, KeyError, zipfile.BadZipFile) as problem:
            print(f"{source}: {problem}")
            continue
        wrong = [name for name, data in files.items() if not is_right(name, data)]
        if wrong:
            print(f"{source}: another version of {', '.join(wrong)}")
            continue
        for name, data in files.items():
            (ORIGINAL / name).write_bytes(data)
        print(f"game files from {source}")
        return
    sys.exit("The game could not be downloaded. Copy version 1.4 EGA into 'original' yourself.")


def prepare_game():
    ORIGINAL.mkdir(exist_ok=True)
    if not have_game():
        download_game()


def prepare_libraries():
    for name, (address, commit) in REPOSITORIES.items():
        folder = LIBRARIES / name
        if folder.exists():
            continue
        subprocess.run(["git", "init", "-q", folder], check=True)
        subprocess.run(["git", "-C", folder, "fetch", "-q", "--depth", "1", address, commit], check=True)
        subprocess.run(["git", "-C", folder, "-c", "advice.detachedHead=false", "checkout", "-q", "FETCH_HEAD"], check=True)
        print(f"{name} at {commit[:12]}")


if __name__ == "__main__":
    wanted = sys.argv[1:] or ["libraries"]
    if "game" in wanted:
        prepare_game()
    if "libraries" in wanted:
        prepare_libraries()
