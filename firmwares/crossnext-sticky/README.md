# CrossNext for Sticky

CrossNext adapted for Seeed reTerminal Sticky, with English, Spanish and
Vietnamese menus. This is a firmware-only community contribution using the
v2.1.1 release built on CrossNext 2.1.0, featuring BookOrbit sleep/wake sync,
inline dictionary lookup popups, an integrated App Store (22 apps, 28 games,
54 StarDict dictionaries), SHT40 climate overlays, Power Off wallpapers,
SSD2677 anti-ghosting, and automatic display controller detection for both
screen revisions.
The source remains in the maintained upstream repository.

## Features

- Read EPUB, TXT, Markdown and XTC/XTCH books with bookmarks, chapter reuse, 22 pt vector font, dotted line guides, and saved passages.
- **BookOrbit (`2.1.0`)**: automatic sleep/wake reading progress sync with sleep-screen preview and remote catalog downloads.
- **Inline dictionary popup**: compact definitions directly over the reading page with chained lookups and StarDict offline dictionaries.
- **Redesigned Quotes & Library tools**: revamped Quotes reader/sleep highlights and per-book statistics reset.
- Integrated App Store with native modules: 22 utility apps, 28 CrossDesign-styled games, 54 StarDict dictionaries, language packs, and card resources.
- Bluetooth LE remote & keyboard support (`MicroNotes` BLE writerdeck, BLE page turner pairing, Home button timing gestures).
- SHT40 climate sensor readings on Clock, Sleep screens, and Quick Settings, plus Power Off custom wallpaper support.
- Display saved book highlights on the sleep screen with customizable font and alignment.
  The optional rotation interval is 1–240 minutes; 0 disables scheduled changes.
- Automatic runtime detection and support for both screen controller revisions (SSD1677 & SSD2677) with idle panel power-off and anti-ghosting refresh improvements.
- Use basic reading offline. Wi-Fi is used only for OTA updates, App Store downloads, BookOrbit sync, and chosen online integrations.

## Setup and controls

Use a reTerminal Sticky, a USB data cable and a FAT32 microSD card for books and
application data. Back up settings and card contents before changing firmware.
Install the merged image at **0x0** using the Registry manifest. It includes the
bootloader, partition table and application; do not write this factory image
at the application-only offset 0x10000.

If the device stays in USB charging standby after reset, hold the physical
Power button to open the interface. Use touch to select shelf items and the
physical page keys to navigate. Configure the language in Settings > System >
Language. See the [upstream installation guide](https://github.com/loitq07/CrossNext-for-Sticky#readme)
for device setup and recovery.

For the highlight screen, save passages while reading and choose Settings >
Display > Sleep screen > Book highlights. It reads `/My Clippings.txt` on the
card. Timed rotation is configurable; physical timer wake behavior, refresh
quality and sleep current still need verification.

## Package origin

- Release: [v2.1.1](https://github.com/loitq07/CrossNext-for-Sticky/releases/tag/v2.1.1).
- Source reference: `2c64f7193cca4f19beb162d1a054001b67b5e63d`.
- Build environment: PlatformIO `gh_release_sticky` (module ABI `179a735d`, `119/119` App Store modules published).
- Binary: `CrossNext-Sticky-v2.1.1-factory.bin`.
- Size: **6,245,536 bytes**.
- SHA-256: `1c2025661885426dc5c8558c8a2bb8437be8dfa1099a14f93445da23547d316f`.
- Flash offset: **0x0**; chip family: **ESP32-S3**.

The source license is MIT. The included LICENSE preserves the upstream notice.
Credit goes to [manuelx900/CrossNext](https://github.com/manuelx900/CrossNext),
[CrossPlay](https://github.com/ma-r-s/crossplay),
[CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader),
and Seeed Studio's hardware and FreeInk SDK. Loi Tran maintains the Sticky fork.

## Physical device test

The maintainer supplied `assets/preview.jpg`, a real photo of CrossNext running on
reTerminal Sticky showing the reading shelf with the Vietnamese title "DÁM BỊ GHÉT".
Prior release `v2.0.5` passed physical hardware checks (reading, touch/buttons, reboot
with position preserved, USB reconnection, App Store modules & CDS games); `v2.1.1`
has been compiled cleanly with `gh_release_sticky` (`119/119` ABI modules published)
and awaits on-device installation verification.

- Hardware: reTerminal Sticky (ESP32-S3).
- Target firmware version: v2.1.1 (previous verified hardware baseline: v2.0.5).
- [ ] Main reading workflow on v2.1.1.
- [ ] Touch and physical buttons on v2.1.1.
- [ ] Reboot with reading position preserved on v2.1.1.
- [ ] USB reconnection on v2.1.1.
- [ ] Display initialization and detection on screen hardware (v2.1.1).
- [ ] App Store native modules, BookOrbit sync & Pocket Play games on v2.1.1.
- [ ] Repeated clean installation of the exact submitted factory image.
- [ ] Scheduled highlight wake, refresh quality and sleep-current measurement.

The factory release package hash is verified above. The entry is marked experimental
while physical-device and extended acceptance checks for v2.1.1 remain open.

## Support

Report issues at <https://github.com/loitq07/CrossNext-for-Sticky/issues>.
