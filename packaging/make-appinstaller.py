"""
App Installer (.appinstaller) generator for sideloaded MSIX updates.

Reads the package Identity (Name / Publisher / Version /
ProcessorArchitecture) from an AppxManifest.xml and writes an
.appinstaller file whose MainPackage entry matches it exactly, with
UpdateSettings that check for updates on launch. Installing through
the .appinstaller file (instead of the .msix directly) is what
registers the package for automatic updates with Windows App
Installer; see docs/dev/sideload-update.md.

Usage:
    python make-appinstaller.py [--manifest AppxManifest.xml]
                                [--output EasyDisplaySwitcher.appinstaller]
                                [--appinstaller-uri URI]
                                [--package-uri URI]
                                [--hours-between-update-checks N]

URIs default to the GitHub Releases "latest" URLs below and can be
overridden per invocation or via the DT_APPINSTALLER_URI /
DT_PACKAGE_URI environment variables (useful for local verification
against a test server).

A manifest that still carries PLACEHOLDER values is refused: such a
package can never be installed, and an .appinstaller pointing at it
would be meaningless.
"""
import os
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from xml.sax.saxutils import quoteattr

SCRIPT_DIR = Path(__file__).resolve().parent
PROJECT_ROOT = SCRIPT_DIR.parent

DEFAULT_APPINSTALLER_URI = (
    "https://github.com/TomoTom0/display-toggle/releases/latest/download/"
    "EasyDisplaySwitcher.appinstaller"
)
DEFAULT_PACKAGE_URI = (
    "https://github.com/TomoTom0/display-toggle/releases/latest/download/"
    "EasyDisplaySwitcher.msix"
)

MANIFEST_NS = "http://schemas.microsoft.com/appx/manifest/foundation/windows10"
APPINSTALLER_NS = "http://schemas.microsoft.com/appx/appinstaller/2018"


def parse_version(text):
    """Return a 4-tuple of ints for a 'a.b.c.d' version, or None."""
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


def read_identity(manifest_path):
    """Extract the Identity attributes from an AppxManifest.xml."""
    tree = ET.parse(manifest_path)
    identity = tree.getroot().find(f"{{{MANIFEST_NS}}}Identity")
    if identity is None:
        raise ValueError(f"no <Identity> element in {manifest_path}")
    attrs = {
        "Name": identity.get("Name"),
        "Publisher": identity.get("Publisher"),
        "Version": identity.get("Version"),
        "ProcessorArchitecture": identity.get("ProcessorArchitecture") or "x64",
    }
    missing = [k for k, v in attrs.items() if not v]
    if missing:
        raise ValueError(
            f"Identity is missing attribute(s): {', '.join(missing)}"
        )
    if "PLACEHOLDER" in attrs["Publisher"]:
        raise ValueError(
            "manifest Publisher still contains PLACEHOLDER values. "
            "Set the real Publisher (matching the signing certificate) "
            "before generating an .appinstaller file."
        )
    if parse_version(attrs["Version"]) is None:
        raise ValueError(
            f"Identity Version {attrs['Version']!r} is not a valid "
            "four-part version (a.b.c.d, each 0-65535)."
        )
    return attrs


def build_appinstaller(identity, appinstaller_uri, package_uri,
                       hours_between_update_checks=0):
    """Render the .appinstaller XML text for the given Identity."""
    if hours_between_update_checks < 0:
        raise ValueError("hours_between_update_checks must be >= 0")
    main_package = (
        f"    Name={quoteattr(identity['Name'])}\n"
        f"    Publisher={quoteattr(identity['Publisher'])}\n"
        f"    Version={quoteattr(identity['Version'])}\n"
        f"    ProcessorArchitecture={quoteattr(identity['ProcessorArchitecture'])}\n"
        f"    Uri={quoteattr(package_uri)} />"
    )
    return (
        '<?xml version="1.0" encoding="utf-8"?>\n'
        f'<AppInstaller xmlns="{APPINSTALLER_NS}" Version="1.0.0.0"\n'
        f"  Uri={quoteattr(appinstaller_uri)}>\n"
        "  <MainPackage\n"
        f"{main_package}\n"
        "  <UpdateSettings>\n"
        f'    <OnLaunch HoursBetweenUpdateChecks="{hours_between_update_checks}"'
        ' ShowPrompt="true" />\n'
        "    <AutomaticBackgroundTask />\n"
        "  </UpdateSettings>\n"
        "</AppInstaller>\n"
    )


def generate(manifest_path, output_path, appinstaller_uri=None,
             package_uri=None, hours_between_update_checks=0):
    """Generate an .appinstaller file from a manifest. Returns Path."""
    appinstaller_uri = (
        appinstaller_uri
        or os.environ.get("DT_APPINSTALLER_URI")
        or DEFAULT_APPINSTALLER_URI
    )
    package_uri = (
        package_uri or os.environ.get("DT_PACKAGE_URI") or DEFAULT_PACKAGE_URI
    )
    identity = read_identity(manifest_path)
    text = build_appinstaller(
        identity, appinstaller_uri, package_uri, hours_between_update_checks
    )
    output_path = Path(output_path)
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(text, encoding="utf-8")
    return output_path


def _arg_value(argv, name):
    if name in argv:
        idx = argv.index(name)
        if idx + 1 < len(argv):
            return argv[idx + 1]
    return None


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    manifest = Path(
        _arg_value(argv, "--manifest") or SCRIPT_DIR / "AppxManifest.xml"
    )
    output = Path(
        _arg_value(argv, "--output")
        or PROJECT_ROOT / "dist" / "msix" / "EasyDisplaySwitcher.appinstaller"
    )
    hours_raw = _arg_value(argv, "--hours-between-update-checks")
    hours = int(hours_raw) if hours_raw is not None else 0
    try:
        result = generate(
            manifest,
            output,
            appinstaller_uri=_arg_value(argv, "--appinstaller-uri"),
            package_uri=_arg_value(argv, "--package-uri"),
            hours_between_update_checks=hours,
        )
    except (ValueError, ET.ParseError, OSError) as exc:
        print(f"ERROR: {exc}")
        return 2
    identity = read_identity(manifest)
    print(f"Created: {result}")
    print(
        f"MainPackage: {identity['Name']} {identity['Version']} "
        f"({identity['Publisher']})"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
