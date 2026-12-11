# web-installer/

**Not a web page.** This directory holds the four ESP Web Tools manifests, and it
is the staging area the release workflow builds firmware into.

| File | Purpose | Installer choice that picks it |
|---|---|---|
| `manifest-4inch.json` | the 4″ panel, ESP32-P4 v1.x or older | 4-inch → "Revision v1.x or older" |
| `manifest-4inch-r3.json` | the 4″ panel on ESP32-P4 rev 3.x silicon | 4-inch → "Revision v3.x" |
| `manifest-7inch.json` | the 7″ panel, ESP32-P4 v1.x (board sticker -V2 or none) | 7-inch → "Board V1 or V2" |
| `manifest-7inch-r3.json` | the 7″ panel on ESP32-P4 rev 3.x silicon (sticker -V3) | 7-inch → "Board V3 (P4V3X)" |

Each manifest writes four parts: the bootloader at `0x2000`, `partitions.bin` at
`0x8000`, `boot_app0.bin` at `0xe000` and the app at `0x10000`. The rev3 pair use
`bootloader-r3.bin`; the rest of their parts are shared. All four set
`new_install_prompt_erase: true`, so ESP Web Tools offers to erase the device
first; settings survive only if the user leaves that unticked.

The 7″ rev3 build has not yet been confirmed on a rev 3.x 7″ panel (see the
`_note` in its manifest).

## How it fits together

`.github/workflows/deploy-pages.yml` compiles all four variants and copies the
artefacts here (`bootloader.bin`, `bootloader-r3.bin`, `partitions.bin`,
`boot_app0.bin`, `firmware-4inch.bin`, `firmware-4inch-r3.bin`,
`firmware-7inch.bin`, `firmware-7inch-r3.bin`), verifies that every part each
manifest names actually exists at the offset it claims, then stages the binaries
**and these manifests** into `docs/public/`. VitePress copies `docs/public/`
verbatim to the site root, so the manifests keep the exact `/manifest-4inch.json`
URLs that anything already linking to them expects.

The `.bin` files are build output and are gitignored — they only exist here
during a deploy run. The workflow builds `main` as it stands on that push, and
skips everything while `version.json` holds a nightly version, so the installer
never serves a nightly.

## Where the installer UI lives

`docs/guide/install.md`, which renders `<InstallPanel />`
(`docs/.vitepress/theme/InstallPanel.vue`). That component fetches these
manifests to read the version and to hand them to `<esp-web-install-button>`;
`HomeHero.vue` fetches `manifest-4inch.json` for the version badge.

There used to be a standalone `index.html` here. It was never published — the
workflow only ever uploads `docs/.vitepress/dist`, and copying it in would have
collided with the site's own home page — so it sat unreachable while drifting out
of step with the real install page. Deleted once that drift was noticed.
