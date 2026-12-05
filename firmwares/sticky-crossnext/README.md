# Sticky CrossNext

Sticky CrossNext is [CrossNext](https://github.com/manuelx900/CrossNext) 2.1.0 built for Seeed reTerminal Sticky, with features made for the Sticky. This is a firmware-only community contribution. The source is in the [Sticky CrossNext repository](https://github.com/jahirfiquitiva/sticky-crossnext).

## Features

- Everything CrossNext 2.1.0 has: the EPUB and XTC reader, the library, reading statistics, BookOrbit catalog browsing and reading position sync, study tools, apps and games.
- **Home Assistant**: control up to six lights, switches and groups from your Home Assistant server, over your home Wi-Fi, with no cloud account. Tap a tile to turn it on or off, long-press a light that dims to set its brightness, and tap a group, such as a power strip, to control each of its members.
- **Downloaded apps**: open **Apps > Downloaded apps** and tap **Get apps** to download apps made for the Sticky. The catalog shows which apps you already have, and which ones have an update. Each app credits its creator.
- **Key sounds**: a click from the buzzer on every key press and tap, with its volume in **Settings > Controls > Key Sound**. Off by default.
- **Quick settings**: swipe down from the top edge to open them. Each tile can be **Home**, **Settings** or **None**, set in **Settings > Display > Quick settings**.
- **Go Home while reading**: swipe up from the bottom edge, and **Go Home** is next to **Done**.
- **Sticky hardware**: both screen controllers (SSD1677 and SSD2677) are detected at boot, the Sticky stays on when it starts with USB connected, and files saved to the card get the device's date and time.

## Setup and controls

Use a reTerminal Sticky, a USB data cable and a FAT32 microSD card for books and app data. Back up the card before changing firmware. Install the merged image at **0x0** using the Registry manifest. It includes the bootloader, the partition table and the application, so it should not be written at the application offset 0x10000.

Use touch to select items and the physical keys to turn pages. Configure the language in **Settings > System > Language**.

To set up Home Assistant, create `/homeassistant/config.json` on the card with your Home Assistant address and a long-lived access token, then open **Apps > Home Assistant**. The [Home Assistant guide](https://github.com/jahirfiquitiva/sticky-crossnext/blob/main/docs/apps/homeassistant.md) has each step.

Reading Adventure, PET and The Intercept need the CrossNext 2.1.0 resources on the card. The [flashing guide](https://github.com/jahirfiquitiva/sticky-crossnext/blob/main/docs/flashing-sticky.md#game-and-app-resources) explains how to install them, and how to back up and restore the Sticky.

## Package origin

- Source reference: [`f038c87fbb57f0820bebb4275bffdadd4efabdf6`](https://github.com/jahirfiquitiva/sticky-crossnext/tree/f038c87fbb57f0820bebb4275bffdadd4efabdf6).
- Build environment: PlatformIO `gh_release_sticky`.
- Binary: `sticky-crossnext-1.0.0-factory.bin`, built as `firmware.factory.bin`.
- Size: **7,836,464 bytes**.
- SHA-256: `7aa265f09851d0150f5455e9f900e7e4a0bda5a1c05e17ca9714bb4f0ce37dca`.
- Flash offset: **0x0**. Chip family: **ESP32-S3**.

The source license is MIT. The included LICENSE preserves the upstream notices. Credit goes to [manuelx900/CrossNext](https://github.com/manuelx900/CrossNext), [loitq07/CrossNext-for-Sticky](https://github.com/loitq07/CrossNext-for-Sticky), [CrossPlay](https://github.com/ma-r-s/crossplay), [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader), and Seeed Studio's hardware and FreeInk SDK.

## Physical device test

`assets/preview.jpg` shows the Sticky CrossNext logo above six screenshots taken on reTerminal Sticky: Home, quick settings, the Home Assistant tiles, a power strip's outlets, a light's brightness, and Downloaded apps.

- Hardware: reTerminal Sticky (ESP32-S3).
- Tested firmware version: 1.0.0.
- Installation: the submitted factory image written at `0x0` with esptool over USB, with the written data verified. Before that, the application image from the same build was installed with **Settings > System > Update firmware**.
- [x] Power-on and first boot.
- [x] Main workflow.
- [x] Touch and physical buttons.
- [x] Reset over USB, booting back to Home.
- [ ] Reboot with reading position preserved.
- [ ] Repeated installation of the exact submitted factory image.

The entry is marked experimental while the remaining checks are pending.

## Support

Please report issues at <https://github.com/jahirfiquitiva/sticky-crossnext/issues>.
