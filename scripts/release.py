"""A kiadás szabályai. A .github/workflows/ci.yml hívja, de kézzel is futtatható.

  python scripts/release.py version                        az include/version.h verziója
  python scripts/release.py plan                           kell-e kiadás; hiba, ha a verziószám már foglalt
  python scripts/release.py image FÁJL --chip esp32s3      a kész .bin kiadható-e

Egy verziószám egyetlen firmware-t jelent. A kiadott verziók listája a git tagek (v1.2.3) listája.
"""
import argparse
import hashlib
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FIRMWARE = ["src", "include", "lib", "platformio.ini"]  # ami ezekben változik, az más firmware
NUMBER = r"(0|[1-9][0-9]*)"
VERSION = re.compile(rf"{NUMBER}\.{NUMBER}\.{NUMBER}")
# chip -> azonosító a fájl fejlécében, és egy programpartíció mérete (S3: default_8MB.csv, C3: min_spiffs.csv)
CHIPS = {"esp32s3": (9, 3342336), "esp32c3": (5, 1966080)}


class ReleaseError(Exception):
    pass


def parse(version: str) -> tuple[int, ...]:
    if not VERSION.fullmatch(version):
        raise ReleaseError(f"Hibás verzió: {version!r}. A helyes alak például 1.2.3.")
    return tuple(int(part) for part in version.split("."))


def current_version(root: Path = ROOT) -> str:
    found = re.findall(r'^#define HANGSZORO_VERSION "(.*)"$', (root / "include/version.h").read_text(encoding="utf-8"), re.M)
    if len(found) != 1:
        raise ReleaseError("Az include/version.h-ban pontosan egy HANGSZORO_VERSION kell.")
    parse(found[0])
    return found[0]


def git(root: Path, *args: str) -> list[str]:
    return subprocess.run(["git", *args], cwd=root, check=True, capture_output=True, encoding="utf-8").stdout.split("\n")[:-1]


def plan(root: Path = ROOT) -> bool:
    """Igaz, ha a mostani verziót ki kell adni; hamis, ha már kiadtuk, és a firmware azóta nem változott."""
    version = current_version(root)
    released = {tag[1:] for tag in git(root, "tag", "--list", "v*") if VERSION.fullmatch(tag[1:])}
    if version in released:
        changed = git(root, "diff", "--name-only", f"v{version}", "HEAD", "--", *FIRMWARE)
        if changed:
            raise ReleaseError(f"A(z) {version} már ki van adva, de a firmware azóta változott ({', '.join(changed)}). "
                               "Növeld a verziót az include/version.h-ban.")
        return False
    newest = max(released, key=parse, default=None)
    if newest and parse(version) < parse(newest):
        raise ReleaseError(f"A(z) {version} régebbi a már kiadott {newest} verziónál. Növeld a verziót az include/version.h-ban.")
    return True


def check_image(data: bytes, chip: str, version: str) -> None:
    """A fájl ehhez a chiphez való, ép, elfér, és tényleg ezt a verziót tartalmazza."""
    chip_id, limit = CHIPS[chip]
    if len(data) < 64 or data[0] != 0xE9:
        raise ReleaseError("Ez nem ESP32 firmware.")
    if int.from_bytes(data[12:14], "little") != chip_id:
        raise ReleaseError(f"A firmware nem {chip} chiphez készült.")
    if len(data) > limit:
        raise ReleaseError(f"A firmware nem fér el: {len(data)} bájt, legfeljebb {limit} lehet.")
    if data[23] != 1 or hashlib.sha256(data[:-32]).digest() != data[-32:]:
        raise ReleaseError("A firmware sérült: az ellenőrző összege hibás.")
    marked = re.findall(rb"HANGSZORO_FW=([^;\0]*);", data)
    if marked != [version.encode()]:
        raise ReleaseError(f"A firmware verziója {[m.decode(errors='replace') for m in marked]}, nem {version}.")


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description="A kiadás szabályai")
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("version")
    commands.add_parser("plan")
    image = commands.add_parser("image")
    image.add_argument("file", type=Path)
    image.add_argument("--chip", choices=CHIPS, required=True)
    args = parser.parse_args(argv)
    try:
        version = current_version()
        if args.command == "version":
            print(version)
        elif args.command == "plan":
            needed = plan()
            print(f"{version}: {'új verzió, ki kell adni' if needed else 'már ki van adva, nincs teendő'}")
            if output := os.environ.get("GITHUB_OUTPUT"):
                with open(output, "a", encoding="utf-8") as file:
                    file.write(f"version={version}\nneeded={str(needed).lower()}\n")
        else:
            check_image(args.file.read_bytes(), args.chip, version)
            print(f"{args.file}: rendben ({args.chip}, {version})")
    except ReleaseError as error:
        # a GitHub ebből piros üzenetet csinál a futás oldalán
        print(f"::error::{error}" if os.environ.get("GITHUB_ACTIONS") else f"HIBA: {error}")
        return 1
    return 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main(sys.argv[1:]))
