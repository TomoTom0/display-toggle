"""
Set or bump the package version in AppxManifest.xml (and, when asked,
in an .appinstaller file's MainPackage entry) in one step.

MSIX updates only apply when the new package version is strictly
greater than the installed one, so this tool refuses a version that
is not greater than the manifest's current version unless --force is
given.

Usage:
    python set-version.py 0.2.0.0
    python set-version.py --bump build
    python set-version.py 0.2.0.0 --appinstaller dist/msix/EasyDisplaySwitcher.appinstaller

The version is four-part (Major.Minor.Build.Revision), each part
0-65535. --bump increments one part and zeroes the parts after it.

Note: the Version attribute on the root <AppInstaller> element is the
.appinstaller *file format* version, not the app version, and is
deliberately left untouched; only <MainPackage Version="..."> tracks
the package.
"""
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
MANIFEST_NS = "http://schemas.microsoft.com/appx/manifest/foundation/windows10"
PART_INDEX = {"major": 0, "minor": 1, "build": 2, "revision": 3}


def parse_version(text):
    parts = text.strip().split(".")
    if len(parts) != 4:
        return None
    try:
        values = tuple(int(p) for p in parts)
    except ValueError:
        return None
    if any(v < 0 or v > 65535 for v in values):
        return None
    return values


def format_version(values):
    return ".".join(str(v) for v in values)


def bump_version(current, part):
    values = list(current)
    idx = PART_INDEX[part]
    values[idx] += 1
    if values[idx] > 65535:
        raise ValueError(f"cannot bump {part}: already at 65535")
    for i in range(idx + 1, 4):
        values[i] = 0
    return tuple(values)


def manifest_version(manifest_path):
    tree = ET.parse(manifest_path)
    identity = tree.getroot().find(f"{{{MANIFEST_NS}}}Identity")
    if identity is None or not identity.get("Version"):
        raise ValueError(f"no Identity Version in {manifest_path}")
    version = parse_version(identity.get("Version"))
    if version is None:
        raise ValueError(
            f"Identity Version {identity.get('Version')!r} in "
            f"{manifest_path} is not a valid four-part version."
        )
    return version


def _replace_attr_in_tag(text, tag, new_version, path):
    pattern = re.compile(
        r"(<" + tag + r"\b[^>]*?\bVersion=\")[^\"]+(\")", re.DOTALL
    )
    replaced, count = pattern.subn(
        lambda m: m.group(1) + new_version + m.group(2), text, count=1
    )
    if count == 0:
        raise ValueError(f"no <{tag} ... Version=\"...\"> found in {path}")
    return replaced


def set_manifest_version(manifest_path, new_version):
    text = Path(manifest_path).read_text(encoding="utf-8")
    text = _replace_attr_in_tag(text, "Identity", new_version, manifest_path)
    Path(manifest_path).write_text(text, encoding="utf-8")


def set_appinstaller_version(appinstaller_path, new_version):
    text = Path(appinstaller_path).read_text(encoding="utf-8")
    text = _replace_attr_in_tag(
        text, "MainPackage", new_version, appinstaller_path
    )
    Path(appinstaller_path).write_text(text, encoding="utf-8")


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    manifest = SCRIPT_DIR / "AppxManifest.xml"
    appinstallers = []
    bump = None
    force = False
    positional = []
    i = 0
    while i < len(argv):
        arg = argv[i]
        if arg == "--manifest" and i + 1 < len(argv):
            manifest = Path(argv[i + 1])
            i += 2
        elif arg == "--appinstaller" and i + 1 < len(argv):
            appinstallers.append(Path(argv[i + 1]))
            i += 2
        elif arg == "--bump" and i + 1 < len(argv):
            bump = argv[i + 1]
            i += 2
        elif arg == "--force":
            force = True
            i += 1
        else:
            positional.append(arg)
            i += 1

    try:
        current = manifest_version(manifest)
        if bump is not None:
            if positional:
                raise ValueError("pass either a version or --bump, not both")
            if bump not in PART_INDEX:
                raise ValueError(
                    f"--bump must be one of: {', '.join(PART_INDEX)}"
                )
            new = bump_version(current, bump)
        elif len(positional) == 1:
            new = parse_version(positional[0])
            if new is None:
                raise ValueError(
                    f"{positional[0]!r} is not a valid four-part version "
                    "(a.b.c.d, each 0-65535)."
                )
        else:
            raise ValueError(
                "usage: set-version.py <a.b.c.d> | --bump "
                "{major|minor|build|revision} [--manifest PATH] "
                "[--appinstaller PATH ...] [--force]"
            )
        if not force and new <= current:
            raise ValueError(
                f"new version {format_version(new)} is not greater than "
                f"current {format_version(current)}; MSIX would not treat "
                "it as an update. Use --force to set it anyway."
            )
        new_text = format_version(new)
        set_manifest_version(manifest, new_text)
        for appinstaller in appinstallers:
            set_appinstaller_version(appinstaller, new_text)
    except (ValueError, ET.ParseError, OSError) as exc:
        print(f"ERROR: {exc}")
        return 2

    print(f"{manifest}: {format_version(current)} -> {new_text}")
    for appinstaller in appinstallers:
        print(f"{appinstaller}: MainPackage -> {new_text}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
