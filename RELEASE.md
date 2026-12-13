# Release Guide

This guide explains how to create nightly and stable releases for SonosESP.

## Table of Contents

- [Release Channels](#release-channels)
- [Prerequisites](#prerequisites)
- [Creating a Nightly Release](#creating-a-nightly-release)
- [Creating a Stable Release](#creating-a-stable-release)
- [Transitioning from Nightly to Stable](#transitioning-from-nightly-to-stable)
- [OTA Update Channels](#ota-update-channels)
- [Troubleshooting](#troubleshooting)
- [Quick Reference](#quick-reference)
- [Workflow Decision Tree](#workflow-decision-tree)
- [Changes over time](#changes-over-time)

---

## Release Channels

SonosESP has two release channels:

- **Stable**: Production-ready releases for end users
  - Auto-triggered when a push to `main` changes `version.json` to a stable version
  - Marked as regular releases (not prerelease)
  - Accessible via OTA "Stable" channel

- **Nightly**: Development/testing builds
  - Manually triggered workflow
  - Marked as prereleases
  - Accessible via OTA "Nightly" channel
  - Version format: `X.Y.Z-nightly.COMMITHASH`

### Screen variants (one codebase, four builds)

Since the multi-screen work (#89), every release is built for **both** screens, and
since #203 for both generations of ESP32-P4 silicon, from the same source via
PlatformIO envs (see `platformio.ini`):

| Variant | Env | Board | App binary |
|---|---|---|---|
| **4″** | `esp32_4inch` | GUITION JC4880P443C (ST7701, 800×480) | `firmware-4inch.bin` |
| **4″**, P4 rev 3.x | `esp32_4inch_r3` | same board, rev 3.x silicon | `firmware-4inch-r3.bin` |
| **7″** | `esp32_7inch` | GUITION JC1060P470C (JD9165, 1024×600) | `firmware-7inch.bin` |
| **7″**, P4 rev 3.x | `esp32_7inch_r3` | same board, rev 3.x silicon | `firmware-7inch-r3.bin` |

- `partitions.bin` is **identical across all four**, and `bootloader.bin` across the two pre-rev3 envs; rev3 has its own `bootloader-r3.bin`, shared by the two rev3 envs. A release ships one copy of each, and every workflow `cmp`s them before publishing.
- `boot_app0.bin` (otadata reset at `0xe000`) ships as its own asset and inside every zip.
- OTA picks its asset by exact name (`src/ui_handlers.cpp`): **renaming an asset breaks updates for that variant.**
- Each `firmware-*.bin` header declares the chip revisions its SDK supports (`scripts/stamp_chip_window.py`): pre-rev3 **v0.1–v1.99**, rev3 **v3.1–v3.99**. A wrong-family image is refused by the panel's OTA (`Update failed: Could Not Activate The Firmware`, nothing installed), by the bootloader, and by esptool. Releases up to v2.4.0 declared 0..65535, i.e. no limit. `bootloader*.bin` are not stamped.

---

## Prerequisites

### Required Tools

1. **Git** - Version control
2. **Python 3.11+** - For version management scripts
3. **GitHub CLI (`gh`)** - For triggering workflows
   - Install from: https://cli.github.com/
   - Authenticate: `gh auth login`

### Verify Installation

```bash
git --version
python --version
gh --version
```

---

## Creating a Nightly Release

Nightly releases are for testing new features before they're ready for production.

### Step 1: Make Your Changes

```bash
# Make code changes
git add .
git commit -m "feat: Your feature description"
```

### Step 2: Bump to Nightly Version

```bash
python scripts/bump_version.py nightly
```

**What this does:**
- Reads current version from `version.json` (e.g., `2.4.1`)
- Appends `-nightly.COMMITHASH` (e.g., `2.4.1-nightly.abc1234`)
- Updates all version files:
  - `version.json`
  - every `web-installer/manifest*.json` (found by glob, so a new variant's manifest is never missed)
  - `include/ui_common.h`

**Output:**
```
Current version: 2.4.1
New version: 2.4.1-nightly.abc1234

Updating files:
  [OK] version.json
  [OK] include/ui_common.h
  [OK] web-installer/manifest-4inch-r3.json
  ...                                   (one line per manifest)

[SUCCESS] Version bumped to 2.4.1-nightly.abc1234

[NIGHTLY] Next steps:
  1. Build and test locally: pio run
  2. git add -A && git commit -m "chore: Nightly build 2.4.1-nightly.abc1234"
  3. git push origin main
  4. python scripts/create_nightly.py  # Creates GitHub nightly release

[NOTE] Nightly versions won't trigger auto-release workflow
```

### Step 3: Test Locally (Optional but Recommended)

```bash
pio run
```

Verify the build succeeds and test on your device if possible.

### Step 4: Commit and Push

```bash
git add -A
git commit -m "chore: Nightly build 2.4.1-nightly.abc1234"
git push origin main
```

**Important:** Pushing a nightly version will **NOT** trigger automatic releases:
- Auto Release (skipped - nightly detected)
- Deploy Web Installer (skipped - nightly detected)

Build Firmware (`build.yml`) still runs. It is plain CI on every push to `main`
and every PR, and never publishes anything.

### Step 5: Trigger Nightly Release Workflow

```bash
python scripts/create_nightly.py
```

**What this does:**
1. Reads current version from `version.json`
2. Generates nightly tag: `X.Y.Z-nightly.COMMITHASH`
3. Shows commit info for confirmation
4. Triggers `nightly-release.yml` workflow via GitHub CLI

**Interactive Prompt:**
```
[CONFIRM] This will create a nightly prerelease:
  - Tag:    v2.4.1-nightly.abc1234
  - Branch: main (default)
  - Commit: chore: Nightly build 2.4.1-nightly.abc1234
  - Author: Your Name
  - Marked as: Prerelease (unstable)

Continue? [y/N]: y
```

**Output:**
```
[SUCCESS] Nightly release workflow triggered!

[INFO] Monitor progress:
  gh run list --workflow=nightly-release.yml
  gh run watch

[INFO] Or visit: https://github.com/OpenSurface/SonosESP/actions
```

### Step 6: Monitor Workflow

```bash
# List recent workflow runs
gh run list --workflow=nightly-release.yml

# Watch the running workflow
gh run watch
```

**Workflow Steps:**
1. Validate version tag format (`X.Y.Z-nightly.<7 hex chars>`)
2. Check if release already exists
3. Stamp the nightly tag into `FIRMWARE_VERSION`
4. Build all four variants with PlatformIO
5. Check scan-out ISR placement (`tools/check_isr_placement.py`, every variant)
6. Create the per-variant release ZIPs
7. Create GitHub prerelease with binaries

**Expected Duration:** about 7 minutes

### Step 7: Verify Release

```bash
# View the release
gh release view v2.4.1-nightly.abc1234

# Or visit GitHub
https://github.com/OpenSurface/SonosESP/releases
```

**Release should contain:**
- `firmware-4inch.bin`, `firmware-4inch-r3.bin`, `firmware-7inch.bin`, `firmware-7inch-r3.bin` - what the Nightly OTA channel installs, by exact name
- `firmware.bin` - the pre-rev3 4″ image again, for 4″ panels still on a nightly from before per-variant assets
- `bootloader.bin`, `bootloader-r3.bin`, `partitions.bin`, `boot_app0.bin`
- `sonos-controller-nightly-<variant>-v2.4.1-nightly.abc1234.zip` - one complete set per variant

The workflow stamps the tag into `FIRMWARE_VERSION` before building, so the binary reports exactly the version it was published as. Without that, a nightly made from a stable `version.json` (v2.3.2-nightly.5a1626c shipped reporting 2.3.1) is offered again after every install.

### Step 8: Test OTA Update

1. On your device, go to **Settings → Update**
2. Set the **Channel** dropdown to **Nightly**
3. Tap **Check for Updates**
4. The **AVAILABLE** card should show `v2.4.1-nightly.abc1234 (pre)`, and the
   status line `Update available: v2.4.1-nightly.abc1234`
5. Tap **Install Update** to test OTA

---

## Creating a Stable Release

Stable releases are for production deployment and trigger automatically.

### When to Create a Stable Release

- Feature is complete and tested
- All tests pass
- Ready for end users
- After successful nightly testing (optional)

### Step 1: Bump to Stable Version

Choose the appropriate version bump:

```bash
# Patch release (2.4.1 -> 2.4.2) - Bug fixes
python scripts/bump_version.py patch

# Minor release (2.4.1 -> 2.5.0) - New features (backward compatible)
python scripts/bump_version.py minor

# Major release (2.4.1 -> 3.0.0) - Breaking changes
python scripts/bump_version.py major

# Or specify exact version
python scripts/bump_version.py 2.5.0
```

**Output:**
```
Current version: 2.4.1-nightly.abc1234
New version: 2.5.0

Updating files:
  ...

[SUCCESS] Version bumped to 2.5.0

[STABLE] Next steps:
  1. Build and test locally
  2. git add -A && git commit -m "v2.5.0: <description>"
  3. git push origin main
  4. Auto-release workflow will trigger automatically

[NOTE] Pushing version.json without '-nightly' triggers stable release
```

### Step 2: Test Locally (Recommended)

```bash
pio run
```

### Step 3: Commit and Push

```bash
git add -A
git commit -m "v2.5.0: <one-line summary of the release>"
git push origin main
```

Merging a pull request that changes `version.json` into `main` counts as the same
push and triggers the same workflows.

**What happens automatically:**
1. **Auto Release** workflow triggers (it runs only when `version.json` changes on `main`)
2. **Build Firmware** workflow triggers (CI, on every push)
3. **Deploy Web Installer** workflow triggers

Auto Release and Deploy Web Installer detect the stable version and proceed with
build and deployment.

### Step 4: Monitor Auto-Release Workflow

```bash
# Watch the auto-release workflow
gh run list --workflow=auto-release.yml
gh run watch
```

**Workflow Steps:**
1. Read version from `version.json`
2. Guard: `version.json`, every manifest and `FIRMWARE_VERSION` must agree
3. Check if nightly (skip if nightly)
4. Check if release already exists
5. Build all four variants with PlatformIO
6. Check scan-out ISR placement (`tools/check_isr_placement.py`, every variant)
7. Assemble the release assets and per-variant ZIPs (the shared bootloaders and
   partition table are `cmp`-checked here)
8. Create GitHub release (NOT marked as prerelease)

**Expected Duration:** about 7 minutes

### Step 5: Verify Release

```bash
# View the release
gh release view v2.5.0

# List all releases
gh release list
```

**Release should contain (every variant — built by `auto-release.yml`):**
- `firmware-4inch.bin`, `firmware-4inch-r3.bin`, `firmware-7inch.bin`, `firmware-7inch-r3.bin` — per-variant app binaries
- `bootloader.bin`, `bootloader-r3.bin`, `partitions.bin`, `boot_app0.bin` — shared
- `sonos-controller-firmware-{4inch,4inch-r3,7inch,7inch-r3}-v2.5.0.zip`
- Auto-generated release notes

### Step 6: Test OTA Update

1. On your device, go to **Settings → Update**
2. Set the **Channel** dropdown to **Stable**
3. Tap **Check for Updates**
4. The **AVAILABLE** card should show `v2.5.0`, and the status line
   `Update available: v2.5.0`
5. Tap **Install Update**

---

## Transitioning from Nightly to Stable

Common workflow: Test with nightly, then promote to stable.

### Scenario: You've tested v2.4.1-nightly.abc1234 and want to release v2.5.0

**Current state:**
- `version.json`: `2.4.1-nightly.abc1234`
- Last commit: "chore: Nightly build 2.4.1-nightly.abc1234"

**Steps:**

1. **Bump to stable version:**
   ```bash
   python scripts/bump_version.py 2.5.0
   ```

2. **Commit with release notes:**
   ```bash
   git add -A
   git commit -m "v2.5.0: <one-line summary of the release>

   What's new:
   - ...

   Fixes:
   - ...
   "
   ```

3. **Push to trigger auto-release:**
   ```bash
   git push origin main
   ```

4. **Monitor release:**
   ```bash
   gh run watch
   ```

5. **Verify both channels work:**
   - **Stable channel:** Should show `v2.5.0`
   - **Nightly channel:** Should still show last nightly or "No nightly releases found"

---

## OTA Update Channels

### How Channels Work

**Stable Channel:**
- Uses GitHub API: `/releases/latest`
- Filters out versions with `-nightly` in tag name
- Only shows production releases

**Nightly Channel:**
- Uses GitHub API: `/releases?per_page=5`
- Filters to only show versions with `-nightly` in tag name
- Offers the most recently published nightly among those five

### User Experience

Users can switch channels with the **Channel** dropdown in **Settings → Update**:
- **Stable** (default): Production releases only
- **Nightly**: Latest test builds

Channel preference is saved to NVS (persists across reboots).

---

## Troubleshooting

### Problem: Nightly release shows in Stable channel

**Cause:** Release was created with `prerelease: false`

**Fix:**
```bash
# Delete the incorrectly marked release
gh release delete v2.4.1-nightly.abc1234 --yes

# Recreate with correct settings
python scripts/create_nightly.py
```

### Problem: `scripts/create_nightly.py` fails - "gh not found"

**Cause:** GitHub CLI not installed or not in PATH

**Fix:**
1. Install from https://cli.github.com/
2. Authenticate: `gh auth login`
3. Verify: `gh --version`

### Problem: Stable release not triggering

**Check:**
1. Version doesn't contain `-nightly`
   ```bash
   cat version.json
   # Should be: {"version": "2.5.0"}
   # NOT: {"version": "2.5.0-nightly.abc1234"}
   ```

2. Workflow logs:
   ```bash
   gh run list --workflow=auto-release.yml
   gh run view <run-id>
   ```

### Problem: Release already exists error

**Cause:** Trying to create duplicate release

**Fix:** bump to the next patch version and let the normal flow run.

```bash
python scripts/bump_version.py patch
git add -A && git commit -m "v2.5.1: ..."
git push origin main
```

> **Do not amend and force-push `main` to re-trigger a release.** The advice that
> used to be here (`git commit --amend --no-edit && git push -f origin main`) is
> wrong twice over. It would fail — branch protection sets
> `allow_force_pushes: false` — and if it succeeded it would rewrite published
> history on a public repository, breaking every clone, fork and checked-out
> branch.
>
> If the release genuinely has to go, delete that release and its tag
> deliberately, then re-run — never by rewriting the branch:
>
> ```bash
> gh release delete v2.5.0 --yes --cleanup-tag
> ```
>
> A version number is cheap. Published history is not.

### Problem: OTA shows "No stable releases found"

**Cause:** No stable releases exist yet, only nightly releases

**Solution:** Create your first stable release following the [Creating a Stable Release](#creating-a-stable-release) guide.

---

## Quick Reference

### Version Bump Commands

```bash
python scripts/bump_version.py patch      # 2.4.1 -> 2.4.2
python scripts/bump_version.py minor      # 2.4.1 -> 2.5.0
python scripts/bump_version.py major      # 2.4.1 -> 3.0.0
python scripts/bump_version.py nightly    # 2.4.1 -> 2.4.1-nightly.abc1234
python scripts/bump_version.py 2.5.0      # Set specific version
```

### Release Creation

```bash
# Nightly (manual)
python scripts/bump_version.py nightly
git add -A && git commit -m "chore: Nightly build X.Y.Z-nightly.HASH"
git push origin main
python scripts/create_nightly.py

# Stable (automatic)
python scripts/bump_version.py patch
git add -A && git commit -m "vX.Y.Z: Description"
git push origin main
# Auto-release workflow triggers automatically
```

### Monitoring

```bash
gh run list                              # List all runs
gh run list --workflow=nightly-release   # List nightly runs
gh run list --workflow=auto-release      # List stable runs
gh run watch                             # Watch current run
gh release list                          # List all releases
gh release view vX.Y.Z                   # View specific release
```

---

## File Structure

```
SonosESP/
├── version.json                          # Version source of truth
├── scripts/
│   ├── bump_version.py                   # Version bump script (updates every manifest)
│   └── create_nightly.py                 # Nightly release trigger
├── platformio.ini                        # esp32_{4,7}inch + esp32_{4,7}inch_r3 envs
├── web-installer/
│   ├── manifest-4inch.json               # 4" installer manifest (canonical)
│   ├── manifest-4inch-r3.json            # 4" on ESP32-P4 rev 3.x
│   ├── manifest-7inch.json               # 7" installer manifest
│   ├── manifest-7inch-r3.json            # 7" on ESP32-P4 rev 3.x
├── include/
│   └── ui_common.h                       # Firmware version constant
└── .github/workflows/
    ├── auto-release.yml                  # Stable release (auto) — builds all four in parallel, attaches all assets, then deploys the installer
    ├── nightly-release.yml               # Nightly release (manual) — all four variants, in parallel
    ├── build.yml                         # CI verification (push/PR) — matrix builds all four; skipped for docs-only changes; "Build OK" is the required check
    └── deploy-pages.yml                  # Site + web installer — serves the LATEST RELEASE's binaries (no build); daily stats refresh
```

---

## Workflow Decision Tree

```
Push to main
    │
    ├─ version.json contains "-nightly"?
    │   │
    │   ├─ YES → Auto Release and Deploy Web Installer SKIP
    │   │         Build Firmware (CI) still runs
    │   │         Manual: python scripts/create_nightly.py
    │   │         Result: Nightly prerelease created
    │   │
    │   └─ NO → If version.json changed: Auto Release creates the stable release
    │            Deploy Web Installer deploys (if the push touched version.json,
    │              docs/, web-installer/ or firmware code)
    │            Build Firmware runs as CI (every push; publishes nothing)
```

---

## Changes over time

History that explains why the release assets look the way they do. None of it
is a step you need to follow.

- **v1.15.1: legacy `firmware.bin` and the `firmware-merged*.bin` images were
  removed from stable releases.** Both showed 0 downloads on every release from
  v1.13.0 onward, while the per-screen assets in those same releases saw real
  traffic, so the ≤v1.8.4 fleet they existed for is gone. A **nightly** still
  carries `firmware.bin`, as a fallback for pre-rev3 4″ panels on older
  nightlies.
- **Why the merged images were dropped rather than fixed.** They were built by
  `esptool merge-bin` at `0x0 bootloader / 0x8000 partitions / 0x10000
  firmware`, which is wrong twice: the P4 ROM reads the bootloader at
  **0x2000**, and **boot_app0.bin at 0xe000 was omitted** (the same omission
  fixed for the web installer, which `deploy-pages.yml` now guards against).
  Nothing consumed them; the installer flashes the multi-part manifest. If a
  single-file image is needed again, do **not** reintroduce esptool: PlatformIO
  already emits `firmware.factory.bin` with the correct layout on every build.

---

## Support

For issues or questions:
- GitHub Issues: https://github.com/OpenSurface/SonosESP/issues
- Check workflow logs: `gh run list` → `gh run view <id>`
