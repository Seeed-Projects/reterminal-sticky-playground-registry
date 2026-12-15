# CrossNext for Sticky

CrossNext adapted for Seeed reTerminal Sticky, with English, Spanish and
Vietnamese menus. This is a firmware-only community contribution using the
v2.1.6 release built on CrossNext 2.1.0. It fixes newer SSD2677-screen units
freezing on the Power off screen after powering off or sleeping, and adds
multi-user reading profiles, EPUB footnote popups and on-device plugin setup
guides, alongside BookOrbit sleep/wake sync, inline dictionary lookup popups,
an integrated App Store (22 apps, 28 games, 54 StarDict dictionaries), SHT40
climate overlays, Power Off wallpapers, SSD2677 anti-ghosting, and automatic
display controller detection for both screen revisions.
The source remains in the maintained upstream repository.

## Features

- Read EPUB, TXT, Markdown and XTC/XTCH books with bookmarks, chapter reuse, 22 pt vector font, dotted line guides, and saved passages.
- **SSD2677 power-off fix (`2.1.6`)**: units with the newer screen controller wake normally after Power off or sleep instead of freezing on the Power off screen.
- **Multi-user profiles**: separate reading progress, settings, stats and app saves per reader, with a profile switcher in Quick Settings and a Netflix-style Power menu.
- **EPUB footnote popup**: read notes over the current page, with multi-page notes, *Show in book* and *Return*.
- **Plugin setup guides**: a Guide button on Dropbox and Google Drive sign-in screens, missing `config.json` detection, and plugin cards in Web Settings.
- **Optional Clean UI refresh** (Settings > Display) to reduce ghosting and banding.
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

- Release: [v2.1.6](https://github.com/loitq07/CrossNext-for-Sticky/releases/tag/v2.1.6).
- Source reference: `d3699858f33dbe9477893b5b5514e7a54a7d929e`.
- Build environment: PlatformIO `gh_release_sticky` (module ABI `82fed287`, `119/119` App Store modules published).
- Binary: `CrossNext-Sticky-v2.1.6-factory.bin`.
- Size: **6,372,528 bytes**.
- SHA-256: `43978d44823a60e58ae56fbdb911e6649550af6d661a464925d35347b3262de6`.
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
with position preserved, USB reconnection, App Store modules & CDS games); `v2.1.6`
has been compiled cleanly with `gh_release_sticky` (`119/119` ABI modules published)
and awaits on-device installation verification.

- Hardware: reTerminal Sticky (ESP32-S3).
- Target firmware version: v2.1.6 (previous verified hardware baseline: v2.0.5).
- [ ] Main reading workflow on v2.1.6.
- [ ] Touch and physical buttons on v2.1.6.
- [ ] Reboot with reading position preserved on v2.1.6.
- [ ] USB reconnection on v2.1.6.
- [ ] Display initialization and detection on screen hardware (v2.1.6).
- [ ] Power off and sleep, then wake, on an SSD2677 (newer screen) unit (v2.1.6).
- [ ] App Store native modules, BookOrbit sync & Pocket Play games on v2.1.6.
- [ ] Repeated clean installation of the exact submitted factory image.
- [ ] Scheduled highlight wake, refresh quality and sleep-current measurement.

The factory release package hash is verified above. The entry is marked experimental
while physical-device and extended acceptance checks for v2.1.6 remain open.

## Support

Report issues at <https://github.com/loitq07/CrossNext-for-Sticky/issues>.
