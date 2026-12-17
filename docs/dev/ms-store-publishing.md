# Microsoft Store Publishing Guide

> For distribution *without* the Store (sideloaded MSIX with automatic
> updates via `.appinstaller`), see
> [sideload-update.md](sideload-update.md). This guide covers the
> Store route only.

## Prerequisites

1. **Python** - Required for MSIX packaging (fallback when MakeAppx.exe unavailable)
2. **Developer Account** - Register at [Partner Center](https://partner.microsoft.com/dashboard)
   - Individual account: $19 (one-time fee)
3. **Python + Pillow** (for placeholder icon generation)
   - `uv pip install Pillow --system`

Optional:
- **Windows SDK** - If installed, MakeAppx.exe is used for packaging instead of Python

## Build Steps

### 1. Generate Icons

```bash
mise run generate-icons
```

Creates placeholder icons in `packaging/assets/`. Replace these with proper artwork before submission.

### 2. Build Package

```bash
mise run package
```

This runs `build-all` then creates `dist/msix/EasyDisplaySwitcher.msix`.

### 3. Before Submission

Update `packaging/AppxManifest.xml`:

- **Publisher**: Replace `CN=PUBLISHER_PLACEHOLDER` with your Partner Center publisher ID
  (found in Partner Center > Account settings > Windows publisher ID)
- **PublisherDisplayName**: Replace `PUBLISHER_NAME_PLACEHOLDER`
- **Version**: Update to match release version

### 4. Submit to Store

1. Go to [Partner Center](https://partner.microsoft.com/dashboard)
2. Create new app submission
3. Upload the MSIX package
4. Fill in store listing (description, screenshots, etc.)
5. Submit for review

## Required Store Assets

| Asset | Size | Format |
|-------|------|--------|
| Store Logo | 50x50 | PNG |
| Square 44x44 | 44x44 | PNG |
| Square 150x150 | 150x150 | PNG |
| Wide 310x150 | 310x150 | PNG |
| Splash Screen | 620x300 | PNG |
| Screenshots | 1366x768 or 1920x1080 | PNG |

## Notes

- The app uses `runFullTrust` capability (required for DisplayConfig API)
- Profile data is stored in `%APPDATA%\easy-display-switcher\` (no special handling needed for MSIX)
- Both `display_menu.exe` (GUI) and `display_toggle.exe` (CLI) are included in the package
- Static linking ensures no external DLL dependencies
