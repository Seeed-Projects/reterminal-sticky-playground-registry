# CrossNext for Sticky

CrossNext adapted for Seeed reTerminal Sticky, with English, Spanish and
Vietnamese menus. This is a firmware-only community contribution using the
v2.2.7 release built on CrossNext. Compared with v2.1.6, it adds Boox-style 3x3
reading Touch Zones (with Tap Anywhere), a redesigned Sticky Tiempo weather app
with 24h & Details view and global city search, a Dot clock sleep screen and
global °C / °F temperature unit, SD UI fonts, per-profile book/app/game hiding,
Hide Home text, No Touch lock (hold Up + Down), Tilt Page Turn, crisp 1:1
pixel-grid UI icons, formatted Markdown rendering for plugin READMEs, and
clearer Vietnamese pixel fonts, alongside the SSD2677 power-off fix, multi-user
profiles, BookOrbit sync, inline dictionary lookup popups, an integrated App
Store, SHT40 climate overlays, and automatic display controller detection for
both screen revisions.
The source remains in the maintained upstream repository.

## Features

- Read EPUB, TXT, Markdown and XTC/XTCH books with bookmarks, chapter reuse, 22 pt vector font, dotted line guides, and saved passages.
- **3x3 Touch Zones (`2.2.4`–`2.2.5`)**: Boox-style 3x3 reading tap grid under Settings > Controls > Touch Zone with presets including *Tap Anywhere (Next)*.
- **Redesigned Sticky Tiempo (`2.2.4`)**: vector e-ink weather icons, *24H & Details* tab, 5-day min/max range bars, and global Open-Meteo city search with automatic local timezone.
- **Dot clock & global °C / °F unit (`2.2.0`)**: dot-matrix sleep clock with date, battery, and SHT40 climate readout, plus unified °C / °F setting across the device.
- **SD UI fonts & per-profile hiding (`2.2.5`)**: use `/fonts/` families for interface menus and hide books, apps, or games per reader profile.
- **Crisp 1:1 UI icons & formatted plugin guides (`2.2.6`–`2.2.7`)**: native-size vector icons across Home, Quick Settings, Settings, Shelf, and Library, plus formatted Markdown viewer for plugin `README.md` files.
- **Home text toggle, No Touch lock & Tilt Page Turn (`2.2.0`)**: hide Home labels in Carousel layouts, toggle *No Touch* by holding Up + Down for 1 s, and use LSM6DS3 tilt page turn.
- **Vietnamese pixel font & reader menu fixes (`2.2.2`–`2.2.3`)**: redrawn Vietnamese diacritics, missing punctuation/arrow glyphs, and SSD1677 swipe-up text menu fix.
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

- Release: [v2.2.7](https://github.com/loitq07/CrossNext-for-Sticky/releases/tag/v2.2.7).
- Source reference: `451d622f579f7a2a0958f1506b05b0393e80ee97`.
- Build environment: PlatformIO `gh_release_sticky` (module ABI `50fe39f5`, `119/119` App Store modules published).
- Binary: `CrossNext-Sticky-v2.2.7-factory.bin`.
- Size: **6,485,072 bytes**.
- SHA-256: `968873dc463b0ed4412bedf6d774fa56c86dc1d9fbec940959a4619f4446ac2f`.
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
with position preserved, USB reconnection, App Store modules & CDS games); `v2.2.7`
has been compiled cleanly with `gh_release_sticky` (`119/119` ABI `50fe39f5` modules
published) with Touch Zone and Sticky Tiempo UI verified on hardware, while clean
Web Flasher factory re-install checks for `v2.2.7` remain open.

- Hardware: reTerminal Sticky (ESP32-S3).
- Target firmware version: v2.2.7 (previous verified hardware baseline: v2.0.5).
- [ ] Main reading workflow on v2.2.7.
- [ ] Touch and physical buttons on v2.2.7.
- [ ] Reboot with reading position preserved on v2.2.7.
- [ ] USB reconnection on v2.2.7.
- [ ] Display initialization and detection on screen hardware (v2.2.7).
- [ ] Power off and sleep, then wake, on an SSD2677 (newer screen) unit (v2.2.7).
- [ ] App Store native modules, BookOrbit sync & Pocket Play games on v2.2.7.
- [ ] Repeated clean installation of the exact submitted factory image.
- [ ] Scheduled highlight wake, refresh quality and sleep-current measurement.

The factory release package hash is verified above. The entry is marked experimental
while full Web Flasher factory install and extended acceptance checks for v2.2.7 remain open.

## Support

Report issues at <https://github.com/loitq07/CrossNext-for-Sticky/issues>.
