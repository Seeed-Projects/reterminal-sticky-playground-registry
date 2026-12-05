# Draftling

This community entry publishes the Draftling 1.0.34 build for reTerminal
Sticky for installation from the browser, in four language-pack variants:

| Variant | Keyboard input |
|---|---|
| Default | US English, UK, Ukrainian, Hebrew, German, French (classic, AFNOR, and Linux AZERTY), Belgian, BEPO, Dvorak, Swiss German, Swiss French, Italian, Portuguese, Spanish, Swedish / Finnish, Norwegian, Danish, Polish, Czech, Slovak, Hungarian, Romanian, Croatian / Slovenian, Turkish Q, Canadian French, and Crimean Tatar (two variants) |
| Chinese | US English and Simplified Chinese pinyin |
| JKV | US English, Japanese romaji input with kana-kanji conversion, Korean 2-set Hangul (Dubeolsik), and Vietnamese Telex; Ctrl+L cycles through them |
| Indic | US English, Hindi / Marathi / Nepali (Devanagari), Bengali, Telugu, and Tamil layouts |

In 1.0.34 the separate Japanese, Korean, and Vietnamese images of 1.0.30 are
replaced by the single JKV pack. All three input methods are active at first;
F1 -> Settings -> Keyboard -> Active layouts turns off the ones you do not need.

Draftling is a writerdeck firmware. Its minimalist interface lets you edit
Markdown files with no distractions, using any Bluetooth Low Energy keyboard.
Project homepage: [draftling.art](https://draftling.art/).

## Package origin

The binaries come unchanged from the upstream web flasher
([clackups/draftling-flasher](https://github.com/clackups/draftling-flasher),
`main` branch, commit `e9d407dbd95dbeee4522d7e319c3922b0d061cbd`,
`firmware/v1.0.34/draftling-seeed_reterminal_sticky*.bin`). They were built
from [clackups/draftling](https://github.com/clackups/draftling) release tag
`v1.0.34` (commit `6e3b77433de0dcd4cfeba84893357eb736ca2967`) and are distributed under the upstream MIT license.

Each variant lives in its own directory under `firmware/1.0.34/<variant>/`.
The upstream file names carry a `-<variant>` suffix for every variant except
`default` (shown here for `chinese`):

| Part | Offset | Upstream file (`default/`) | Upstream file (`<variant>/`, e.g. `chinese/`) |
|---|---|---|---|
| `bootloader.bin` | `0x0` | `draftling-seeed_reterminal_sticky-bootloader.bin` | `draftling-seeed_reterminal_sticky-chinese-bootloader.bin` |
| `partition-table.bin` | `0x8000` | `draftling-seeed_reterminal_sticky-partition-table.bin` | `draftling-seeed_reterminal_sticky-chinese-partition-table.bin` |
| `otadata.bin` | `0xd000` | `draftling-seeed_reterminal_sticky-otadata.bin` | `draftling-seeed_reterminal_sticky-chinese-otadata.bin` |
| `draftling.bin` | `0x10000` | `draftling-seeed_reterminal_sticky.bin` | `draftling-seeed_reterminal_sticky-chinese.bin` |

The partition table uses the standard ESP-IDF dual-OTA layout. Draftling runs
from `ota_0`, so the device can switch to other Sticky firmware that expects an
`otadata` partition, and back again, without rewriting the partition table.

## Features

- WYSIWYG Markdown editing: headings, lists, blockquotes, code fences, and
  inline styles appear formatted, and the markup shows only on the cursor line.
- Fountain screenplay mode for `.fountain` files and unformatted plain text
  for `.txt` files.
- A file browser to open, create, and rename files on the microSD card.
- Split-screen editing of two files, or two views of the same file.
- Portrait or landscape orientation.
- Built-in Git sync over Wi-Fi (commit, fetch, rebase or merge, push) with
  GitHub or any smart-HTTP Git server.
- Cursor and scroll position saved for each file.
- Writing timer: Ctrl+T starts a 15, 25, or 50 minute timer, shown as a line
  growing along the right edge of the screen.
- New in 1.0.34: undo and redo (Ctrl+Z, Ctrl+Y), word deletion
  (Ctrl+Backspace, Ctrl+Delete), jump to the start or end of the document
  (Ctrl+PgUp, Ctrl+PgDn), and swapping split-screen panes (Ctrl+4).
- New in 1.0.34: an EPUB reader for books on the microSD card, with chapters,
  contents, pictures, and a saved reading position.
- New in 1.0.34: a password-protected web file server (F1 -> Connectivity ->
  Web file server) to browse, edit, upload, and download documents from a
  phone or computer, on the configured Wi-Fi network or on the device's own
  access point.
- New in 1.0.34: optional rounded screen corners, a "Cursor on opening"
  setting, and files that may stay outside projects.
- Language packs with input methods: Chinese pinyin, a combined Japanese
  (romaji with kana-kanji conversion), Korean (Dubeolsik), and Vietnamese
  (Telex) pack, and Indic (Devanagari, Bengali, Telugu, and Tamil) layouts. See the upstream
  [language pack guide](https://github.com/clackups/draftling/blob/main/docs/language-packs.md).

## Controls on reTerminal Sticky

| Input | Action |
|---|---|
| Bluetooth keyboard | Text entry and all shortcuts; F1 opens the main menu, F10 shows help |
| Up / Down buttons | Page Up / Page Down |
| Power button, short press | Deep sleep (asks first about unsaved changes) |
| Power button, 2 s hold | Forget every stored BLE keyboard |
| Touchscreen | GT911 touch input |

The full keyboard shortcut list is in the
[upstream README](https://github.com/clackups/draftling#keyboard-shortcuts).

## Hardware notes

- Units ship with an SSD1677 or SSD2677 panel controller. The firmware detects
  which one at boot.
- The USB-C port connects through a CH343 USB-to-UART bridge, so the
  "SD card via USB" feature is not available on this board.
- A microSD card is required for documents and for the `wifi.cfg` and
  `git.cfg` settings files.

More hardware details are in the upstream
[HARDWARE.md](https://github.com/clackups/draftling/blob/main/HARDWARE.md#seeed-reterminal-sticky).

## Physical device test

- Hardware: reTerminal Sticky production unit
- Firmware version: 1.0.34, Default, Chinese, JKV, and Indic variants
- Package: the four parts listed above for each variant, at the offsets in
  its `manifest.json`
- Result: passed for all four variants: first boot, Bluetooth keyboard
  editing, touch and hardware buttons, reboot with saved state, USB
  reconnection, and repeated installation.
