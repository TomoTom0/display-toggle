"""
MSIX packager - creates MSIX package without Windows SDK.

MSIX is an OPC (Open Packaging Convention) ZIP archive containing:
- AppxManifest.xml
- AppxBlockMap.xml (SHA256 block hashes)
- [Content_Types].xml
- Application payload

Usage: python make-msix.py [--output path.msix]
                           [--appinstaller-uri URI] [--package-uri URI]
                           [--skip-appinstaller]

Also writes an .appinstaller file next to the MSIX (same Identity as
the staged manifest) so the package can be installed with automatic
updates; see make-appinstaller.py and docs/dev/sideload-update.md.
"""
import hashlib
import importlib.util
import os
import sys
import zipfile
import base64
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
PROJECT_ROOT = SCRIPT_DIR.parent
STAGING_DIR = PROJECT_ROOT / "dist" / "msix" / "staging"

BLOCK_SIZE = 65536  # 64KB blocks as per MSIX spec


def sha256_b64(data: bytes) -> str:
    """Base64-encoded SHA256 hash."""
    return base64.b64encode(hashlib.sha256(data).digest()).decode("ascii")


def compute_block_map(file_path: Path, rel_path: str) -> str:
    """Generate BlockMap XML entry for a single file."""
    data = file_path.read_bytes()
    size = len(data)
    blocks = []

    for i in range(0, max(size, 1), BLOCK_SIZE):
        block = data[i : i + BLOCK_SIZE]
        blocks.append(sha256_b64(block))

    # Ensure at least one block for empty files
    if not blocks:
        blocks.append(sha256_b64(b""))

    block_entries = "\n      ".join(f'<Block Hash="{h}" />' for h in blocks)
    return f"""    <File Name="{rel_path}" Size="{size}" LfhSize="0">
      {block_entries}
    </File>"""


def generate_block_map(staging: Path) -> str:
    """Generate complete AppxBlockMap.xml."""
    files = []
    for f in sorted(staging.rglob("*")):
        if f.is_file():
            rel = str(f.relative_to(staging)).replace("\\", "/")
            files.append(compute_block_map(f, rel))

    file_entries = "\n".join(files)
    return f"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<BlockMap xmlns="http://schemas.microsoft.com/appx/2010/blockmap" HashMethod="http://www.w3.org/2001/xmlenc#sha256">
{file_entries}
</BlockMap>"""


def generate_content_types(staging: Path) -> str:
    """Generate [Content_Types].xml based on file extensions."""
    extensions = set()
    for f in staging.rglob("*"):
        if f.is_file():
            extensions.add(f.suffix.lower())

    ext_map = {
        ".xml": "application/vnd.ms-appx.manifest+xml",
        ".png": "application/vnd.ms-appx.image",
        ".exe": "application/vnd.ms-appx.executable",
        ".dll": "application/vnd.ms-appx.dll",
    }

    defaults = []
    for ext in sorted(extensions):
        mime = ext_map.get(ext, "application/octet-stream")
        defaults.append(f'  <Default Extension="{ext}" ContentType="{mime}" />')

    return (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">\n"
        + "\n".join(defaults)
        + "\n</Types>"
    )


def create_msix(staging: Path, output: Path):
    """Create MSIX (OPC ZIP) from staging directory."""
    # Write [Content_Types].xml to staging first so it is included in the block map
    content_types = generate_content_types(staging)
    (staging / "[Content_Types].xml").write_text(content_types, encoding="utf-8")

    # Write AppxBlockMap.xml to staging
    block_map = generate_block_map(staging)
    (staging / "AppxBlockMap.xml").write_text(block_map, encoding="utf-8")

    # Create ZIP (MSIX is stored uncompressed for payload, compressed for metadata)
    with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED) as zf:
        for f in sorted(staging.rglob("*")):
            if f.is_file():
                arcname = str(f.relative_to(staging)).replace("\\", "/")
                zf.write(f, arcname)

    print(f"Created: {output}")
    print(f"Size: {output.stat().st_size / 1024:.1f} KB")


def generate_appinstaller(manifest_path, output_path, appinstaller_uri,
                          package_uri):
    """Generate the .appinstaller for this package via make-appinstaller.py."""
    spec = importlib.util.spec_from_file_location(
        "make_appinstaller", SCRIPT_DIR / "make-appinstaller.py"
    )
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module.generate(
        manifest_path,
        output_path,
        appinstaller_uri=appinstaller_uri,
        package_uri=package_uri,
    )


def main():
    output_arg = None
    appinstaller_uri = None
    package_uri = None
    skip_appinstaller = False
    for i, arg in enumerate(sys.argv[1:]):
        if arg == "--output" and i + 1 < len(sys.argv[1:]):
            output_arg = sys.argv[i + 2]
        elif arg == "--appinstaller-uri" and i + 1 < len(sys.argv[1:]):
            appinstaller_uri = sys.argv[i + 2]
        elif arg == "--package-uri" and i + 1 < len(sys.argv[1:]):
            package_uri = sys.argv[i + 2]
        elif arg == "--skip-appinstaller":
            skip_appinstaller = True

    output_path = Path(output_arg) if output_arg else PROJECT_ROOT / "dist" / "msix" / "EasyDisplaySwitcher.msix"
    output_path.parent.mkdir(parents=True, exist_ok=True)

    if not STAGING_DIR.exists():
        print(
            f"ERROR: Staging directory not found: {STAGING_DIR}\n"
            "Run make-package.bat first to prepare staging files."
        )
        sys.exit(1)

    # Refuse to package a manifest that still carries placeholders: such a
    # package can never be installed or signed meaningfully, and reporting
    # success for it hid exactly that in the past.
    manifest = STAGING_DIR / "AppxManifest.xml"
    if not manifest.exists():
        print("ERROR: AppxManifest.xml not found in staging directory.")
        sys.exit(2)
    if "PLACEHOLDER" in manifest.read_text(encoding="utf-8", errors="ignore"):
        print(
            "ERROR: AppxManifest.xml still contains PLACEHOLDER values.\n"
            "Set the real Publisher / PublisherDisplayName in "
            "packaging/AppxManifest.xml before packaging."
        )
        sys.exit(2)

    create_msix(STAGING_DIR, output_path)
    if not skip_appinstaller:
        appinstaller_path = generate_appinstaller(
            manifest,
            output_path.with_name("EasyDisplaySwitcher.appinstaller"),
            appinstaller_uri,
            package_uri,
        )
        print(f"Created: {appinstaller_path} "
              "(install through this file to enable automatic updates)")
    print("NOTE: this package is UNSIGNED. Windows will refuse to install "
          "it until it is signed with a certificate matching the manifest "
          "Publisher (signtool / MakeAppx sign).")


if __name__ == "__main__":
    main()
