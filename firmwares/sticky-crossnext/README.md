# Sticky CrossNext

Sticky CrossNext is [CrossNext](https://github.com/manuelx900/CrossNext) 2.1.0 built for Seeed reTerminal Sticky, with features made for the Sticky. Many of its Sticky fixes and features come from [CrossNext for Sticky](https://github.com/loitq07/CrossNext-for-Sticky) by [@loitq07](https://github.com/loitq07), including his SSD2677 screen driver, and the [project README](https://github.com/jahirfiquitiva/sticky-crossnext#readme) lists each one. This is a firmware-only community contribution. The source is in the [Sticky CrossNext repository](https://github.com/jahirfiquitiva/sticky-crossnext).

## Features

- Everything CrossNext 2.1.0 has: the EPUB and XTC reader, the library, reading statistics, BookOrbit catalog browsing and reading position sync, study tools, apps and games.
- **Home Assistant**: control up to six lights, switches and groups from your Home Assistant server, over your home Wi-Fi, with no cloud account. Tap a tile to turn it on or off, long-press a light that dims to set its brightness, and tap a group, such as a power strip, to control each of its members.
- **App Store**: open **Settings > Connectivity > App Store** and tap **Get apps and games** to download games and apps made for the Sticky. They show in **Games** and **Apps**, and you can add them to Home. The catalog shows which ones you already have, and which ones have an update. Each one credits its creator.
- **Key sounds**: a click from the buzzer on every key press and tap, with its volume in **Settings > Controls > Key Sound**. Off by default. **Quiet hours** turn them off between a start and an end time.
- **More games**: CrossNext's Trivia, Insider and Forehead are in **Games**.
- **Quick settings**: swipe down from the top edge to open them. Each tile can be **Home**, **Settings**, **Tilt page turn**, **Power menu** or **None**, set in **Settings > Display > Quick settings**. **Power menu** opens Sleep, Power off and Restart.
- **App Store**: five apps per page, including Weather, which needs this version. Downloaded apps and games show their own icon, keep what they save, and leaving one goes back to the page of Games or Apps it was on.
- **Instafeed**: an endless feed of Game of Life boards to wear out the habit of swiping, in **Apps**. It shows a new feed every time you open it.
- **Tap zones**: choose what a tap does in each of 9 areas of an EPUB page, in **Settings > Controls > Tap zones**.
- **Hide Home text**: Carousel and Carousel 2 can hide the book title, author and menu labels, in **Settings > Display**.
- **Ignore touch**: the screen ignores touch and the buttons keep working. Turn it on with the **Ignore touch** quick settings tile or **Settings > Controls > Ignore touch**, and hold both side buttons for 1 second to use touch again. A chime plays each time it turns on or off.
- **Footnotes**: tapping a footnote in an EPUB shows it in a popup, with **Show in book** to go to it.
- **Clean screen refresh** in **Settings > Display**, off by default. It refreshes Home, lists, sleep screens and images more fully, to reduce ghosting.
- **Power off image**: copy a `poweroff.bmp` to the root of the microSD card to show it when the Sticky powers off.
- **Go Home while reading**: swipe up from the bottom edge, and **Go Home** is next to **Done**.
- **Reader menu**: the options in the power button menu are grouped by what they do, with **Go Home** last, and the **More** tab in the swipe-up menu lists them in the same order.
- **Progress sync fix**: syncing reading progress no longer restarts the device after it reconnects to Wi-Fi.
- **Sticky hardware**: both screen controllers (SSD1677 and SSD2677) are detected at boot, the Sticky stays on when it starts with USB connected, files saved to the card get the device's date and time, and **Settings > System > Check for Updates** finds new Sticky CrossNext releases.

## Setup and controls

Use a reTerminal Sticky, a USB data cable and a FAT32 microSD card for books and app data. Back up the card before changing firmware. Install the merged image at **0x0** using the Registry manifest. It includes the bootloader, the partition table and the application, so it should not be written at the application offset 0x10000.

Use touch to select items and the physical keys to turn pages. Configure the language in **Settings > System > Language**.

To set up Home Assistant, create `/homeassistant/config.json` on the card with your Home Assistant address and a long-lived access token, then open **Apps > Home Assistant**. The [Home Assistant guide](https://github.com/jahirfiquitiva/sticky-crossnext/blob/main/docs/apps/homeassistant.md) has each step.

Reading Adventure, PET and The Intercept need the CrossNext 2.1.0 resources on the card. The [flashing guide](https://github.com/jahirfiquitiva/sticky-crossnext/blob/main/docs/flashing-sticky.md#game-and-app-resources) explains how to install them, and how to back up and restore the Sticky.

## Package origin

- Release: [v2.1.0-sticky.5](https://github.com/jahirfiquitiva/sticky-crossnext/releases/tag/v2.1.0-sticky.5).
- Source reference: [`e0eb70f17bad8104b321baa30741f6c8615fcc28`](https://github.com/jahirfiquitiva/sticky-crossnext/tree/e0eb70f17bad8104b321baa30741f6c8615fcc28).
- Build environment: PlatformIO `gh_release_sticky`, built by the release workflow on GitHub Actions.
- Binary: `sticky-crossnext-2.1.0-sticky.5-factory.bin`, the same file as in the release.
- Size: **8,020,112 bytes**.
- SHA-256: `0da970d319370ea2356cc0db3abbfd05300c44d177cbfe12877719c1ff7f2ac4`.
- Flash offset: **0x0**. Chip family: **ESP32-S3**.

The source license is MIT. The included LICENSE preserves the upstream notices. Credit goes to [manuelx900/CrossNext](https://github.com/manuelx900/CrossNext), [CrossNext for Sticky](https://github.com/loitq07/CrossNext-for-Sticky) by [@loitq07](https://github.com/loitq07), [CrossPlay](https://github.com/ma-r-s/crossplay), [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader), and Seeed Studio's hardware and FreeInk SDK.

## Physical device test

`assets/preview.jpg` shows the Sticky CrossNext logo above six screenshots taken on reTerminal Sticky: Home, quick settings, the Home Assistant tiles, a power strip's outlets, a light's brightness, and the App Store.

- Hardware: reTerminal Sticky (ESP32-S3).
- Tested firmware version: 2.1.0-sticky.5.
- Installation: local PlatformIO `gh_release_sticky` builds of the commits in this version, flashed over USB at **0x0**.
- [x] Power-on and first boot, to Home.
- [x] Main workflow: tap zones and their presets in an EPUB book, Hide Home text, Instafeed, and Weather from the App Store, including choosing a city, the Wi-Fi picker and reopening the app with the city saved.
- [x] Touch.
- [ ] Reboot with reading position preserved. Not repeated for this version.
- [ ] Installation of the exact submitted factory image. This version was tested from a local build of the same source.

## Support

Please report issues at <https://github.com/jahirfiquitiva/sticky-crossnext/issues>.
