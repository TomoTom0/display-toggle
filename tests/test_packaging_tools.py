"""Unit tests for the packaging tools and the one-file installer.

(make-appinstaller.py / set-version.py / Install-EasyDisplaySwitcher.bat)

Run from the repository root:

    python3 -m unittest tests.test_packaging_tools

These are platform-independent: they only exercise XML generation and
version rewriting, never MakeAppx/signtool.
"""
import base64
import hashlib
import importlib.util
import re
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
APPINSTALLER_NS = "http://schemas.microsoft.com/appx/appinstaller/2018"


def load_module(name, filename):
    spec = importlib.util.spec_from_file_location(
        name, ROOT / "packaging" / filename
    )
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


make_appinstaller = load_module("make_appinstaller", "make-appinstaller.py")
set_version = load_module("set_version", "set-version.py")

MANIFEST_TEMPLATE = """<?xml version="1.0" encoding="utf-8"?>
<Package
  xmlns="http://schemas.microsoft.com/appx/manifest/foundation/windows10"
  xmlns:uap="http://schemas.microsoft.com/appx/manifest/uap/windows10"
  IgnorableNamespaces="uap">
  <Identity
    Name="EasyDisplaySwitcher"
    Version="{version}"
    Publisher="{publisher}"
    ProcessorArchitecture="x64" />
  <Properties>
    <DisplayName>Easy Display Switcher</DisplayName>
    <PublisherDisplayName>Test</PublisherDisplayName>
    <Logo>assets\\StoreLogo.png</Logo>
  </Properties>
</Package>
"""


class PackagingToolsTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def write_manifest(self, version="0.1.0.0", publisher="CN=Muse Test"):
        path = self.dir / "AppxManifest.xml"
        path.write_text(
            MANIFEST_TEMPLATE.format(version=version, publisher=publisher),
            encoding="utf-8",
        )
        return path

    # --- make-appinstaller.py ---

    def test_generated_appinstaller_matches_manifest(self):
        manifest = self.write_manifest(version="0.2.3.4")
        out = self.dir / "EasyDisplaySwitcher.appinstaller"
        make_appinstaller.generate(manifest, out)
        root = ET.parse(out).getroot()
        self.assertEqual(root.tag, f"{{{APPINSTALLER_NS}}}AppInstaller")
        self.assertEqual(
            root.get("Uri"), make_appinstaller.DEFAULT_APPINSTALLER_URI
        )
        main = root.find(f"{{{APPINSTALLER_NS}}}MainPackage")
        self.assertEqual(main.get("Name"), "EasyDisplaySwitcher")
        self.assertEqual(main.get("Publisher"), "CN=Muse Test")
        self.assertEqual(main.get("Version"), "0.2.3.4")
        self.assertEqual(main.get("ProcessorArchitecture"), "x64")
        self.assertEqual(
            main.get("Uri"), make_appinstaller.DEFAULT_PACKAGE_URI
        )
        # No UpdateSettings at all: an OnLaunch entry makes App
        # Installer front every launch with its own window. Update
        # checks belong to the app (background check + menu badge).
        self.assertIsNone(root.find(f"{{{APPINSTALLER_NS}}}UpdateSettings"))
        self.assertIsNone(root.find(f".//{{{APPINSTALLER_NS}}}OnLaunch"))

    def test_uri_overrides(self):
        manifest = self.write_manifest()
        out = self.dir / "x.appinstaller"
        make_appinstaller.generate(
            manifest,
            out,
            appinstaller_uri="http://localhost:8765/app.appinstaller",
            package_uri="http://localhost:8765/app.msix",
        )
        root = ET.parse(out).getroot()
        self.assertEqual(
            root.get("Uri"), "http://localhost:8765/app.appinstaller"
        )
        main = root.find(f"{{{APPINSTALLER_NS}}}MainPackage")
        self.assertEqual(main.get("Uri"), "http://localhost:8765/app.msix")

    def test_placeholder_publisher_refused(self):
        manifest = self.write_manifest(publisher="CN=PUBLISHER_PLACEHOLDER")
        with self.assertRaises(ValueError):
            make_appinstaller.generate(
                manifest, self.dir / "x.appinstaller"
            )

    def test_bad_version_refused(self):
        manifest = self.write_manifest(version="1.2")
        with self.assertRaises(ValueError):
            make_appinstaller.generate(
                manifest, self.dir / "x.appinstaller"
            )

    # --- set-version.py ---

    def test_set_version_updates_manifest_and_appinstaller(self):
        manifest = self.write_manifest(version="0.1.0.0")
        appinstaller = self.dir / "x.appinstaller"
        make_appinstaller.generate(manifest, appinstaller)
        rc = set_version.main(
            ["0.1.1.0", "--manifest", str(manifest),
             "--appinstaller", str(appinstaller)]
        )
        self.assertEqual(rc, 0)
        self.assertEqual(
            set_version.manifest_version(manifest), (0, 1, 1, 0)
        )
        root = ET.parse(appinstaller).getroot()
        main = root.find(f"{{{APPINSTALLER_NS}}}MainPackage")
        self.assertEqual(main.get("Version"), "0.1.1.0")
        # The root Version is the file-format version, not the app's.
        self.assertEqual(root.get("Version"), "1.0.0.0")

    def test_set_version_rejects_non_increasing(self):
        manifest = self.write_manifest(version="0.1.1.0")
        rc = set_version.main(["0.1.0.0", "--manifest", str(manifest)])
        self.assertEqual(rc, 2)
        self.assertEqual(
            set_version.manifest_version(manifest), (0, 1, 1, 0)
        )

    def test_bump(self):
        self.assertEqual(
            set_version.bump_version((0, 1, 2, 3), "build"), (0, 1, 3, 0)
        )
        self.assertEqual(
            set_version.bump_version((0, 1, 2, 3), "major"), (1, 0, 0, 0)
        )
        manifest = self.write_manifest(version="0.1.0.0")
        rc = set_version.main(
            ["--bump", "minor", "--manifest", str(manifest)]
        )
        self.assertEqual(rc, 0)
        self.assertEqual(
            set_version.manifest_version(manifest), (0, 2, 0, 0)
        )


# --- Install-EasyDisplaySwitcher.bat (the one-file installer) ---
#
# Each check below pins a failure that actually shipped in
# December 2026 and was only caught on a PC where the signing
# certificate was not already trusted (the test machine had both
# certificates registered, so none of them reproduced there):
#   * the embedded certificate was a different "CN=Muse Test"
#     certificate than the one signing the MSIX (0x800B0109);
#   * the file used LF line endings and a certutil decode step,
#     which failed on the user's PC;
#   * an echo inside an if-block contained parentheses, which
#     cmd.exe parses as the end of the block, aborting the script
#     after the install step.

# Thumbprint of the certificate that actually signs the released
# MSIX (measured with Get-AuthenticodeSignature on v0.3.1,
# 2026-12-20). If the signing certificate is ever rotated, update
# this pin and the bat's embedded certificate + EXPECTED together.
SIGNING_CERT_THUMBPRINT = "81DAF56B77936EE9886D44DBAB7561A1B3AFD57B"


class InstallBatTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.bat_path = ROOT / "packaging" / "Install-EasyDisplaySwitcher.bat"
        cls.raw = cls.bat_path.read_bytes()
        cls.text = cls.raw.decode("ascii")

    def test_crlf_line_endings_only(self):
        # cmd.exe parses LF-only batch files unreliably.
        self.assertNotIn(b"\r\r", self.raw)
        self.assertEqual(self.raw.count(b"\n"), self.raw.count(b"\r\n"))
        self.assertGreater(self.raw.count(b"\r\n"), 0)

    def test_embedded_certificate_is_the_signing_certificate(self):
        match = re.search(r"\$b64 = '([A-Za-z0-9+/=]+)'", self.text)
        self.assertIsNotNone(match, "embedded certificate not found")
        der = base64.b64decode(match.group(1), validate=True)
        thumbprint = hashlib.sha1(der).hexdigest().upper()
        self.assertEqual(thumbprint, SIGNING_CERT_THUMBPRINT)
        self.assertIn(b"Muse Test", der)
        expected = re.search(r'set "EXPECTED=([0-9A-F]+)"', self.text)
        self.assertIsNotNone(expected, "EXPECTED thumbprint not found")
        self.assertEqual(expected.group(1), SIGNING_CERT_THUMBPRINT)

    def test_no_certutil_decode(self):
        # The certutil decode path failed on a real PC; the decode
        # is PowerShell [Convert]::FromBase64String.
        self.assertNotIn("certutil", self.text.lower())
        self.assertIn("FromBase64String", self.text)

    def test_no_parentheses_in_echo_inside_if_blocks(self):
        # cmd.exe ends a parenthesized block at the first ")" it
        # sees while pre-parsing, even inside an echo line, and
        # then executes the rest of the line as a command.
        depth = 0
        for lineno, line in enumerate(self.text.splitlines(), 1):
            stripped = line.strip()
            if depth > 0 and stripped.lower().startswith("echo "):
                self.assertNotIn(
                    "(", stripped, f"line {lineno}: {stripped!r}"
                )
                self.assertNotIn(
                    ")", stripped, f"line {lineno}: {stripped!r}"
                )
            if stripped.endswith("("):
                depth += 1
            elif stripped == ")":
                depth -= 1
        self.assertEqual(depth, 0, "unbalanced parentheses in bat")

    def test_installs_via_latest_appinstaller(self):
        # One file, and it must register the update source by
        # installing through the .appinstaller URL.
        self.assertIn(
            "releases/latest/download/EasyDisplaySwitcher.appinstaller",
            self.text,
        )


try:
    from PIL import Image
except ImportError:  # pragma: no cover - Pillow is a packaging prerequisite
    Image = None


@unittest.skipUnless(Image, "Pillow not available")
class LogoAssetsTest(unittest.TestCase):
    """The packaged app's taskbar button and Start tile come from
    packaging/assets, not from the window icon. The v0.3.0/v0.3.1
    releases shipped the pre-fix outline placeholder (a hollow
    square on a dark plate) because the release build packed a
    stale staging copy of the assets, so the taskbar kept showing
    the placeholder even though the repo assets had been redrawn
    as the app monitor. Pin the artwork itself: the centre of the
    logo is the monitor's filled screen, the plated corner is the
    plate colour, and the unplated variant is transparent at the
    corner. If the placeholder ever comes back, these fail."""

    ASSETS = ROOT / "packaging" / "assets"
    FILL = (80, 120, 200)   # monitor screen, generate-placeholder-icons.py
    PLATE = (30, 30, 46)    # plated background

    def pixel(self, name, xy):
        with Image.open(self.ASSETS / name) as im:
            return im.convert("RGBA").getpixel(xy)

    def test_square44_centre_is_the_filled_monitor(self):
        self.assertEqual(self.pixel("Square44x44Logo.png", (22, 22))[:3],
                         self.FILL)
        self.assertEqual(self.pixel("Square44x44Logo.png", (0, 0))[:3],
                         self.PLATE)

    def test_unplated_centre_is_the_monitor_corner_transparent(self):
        px = self.pixel("Square44x44Logo.targetsize-48_altform-unplated.png",
                        (24, 24))
        self.assertEqual(px[:3], self.FILL)
        corner = self.pixel(
            "Square44x44Logo.targetsize-48_altform-unplated.png", (0, 0))
        self.assertEqual(corner[3], 0)

    def test_generator_still_draws_the_same_artwork(self):
        gen = load_module("generate_placeholder_icons",
                          "generate-placeholder-icons.py")
        img = gen.make_icon(44, plated=True)
        self.assertEqual(img.getpixel((22, 22))[:3], self.FILL)
        self.assertEqual(img.getpixel((0, 0))[:3], self.PLATE)


if __name__ == "__main__":
    unittest.main()
