# ZEN-Writer

This community entry publishes ZEN-Writer 0.4.0 for reTerminal Sticky for
installation from the browser.

ZEN-Writer turns Sticky into a typewriter and nothing else. There are no
notifications, no browser, no apps: a Bluetooth keyboard, the e-paper screen,
and your text. It is made by [Hermes 3000](https://hermes3000.ai/schreibmaschine),
a writing platform, and also runs on the Elecrow CrowPanel 5.79″, the reTerminal
E1001 and the LilyGo T5 4.7″.

## Features

- Books and texts on the device; texts are saved automatically.
- Notes per book: Menu → Notes shows the notes for the book you are writing in,
  one per page. Swipe on the touch panel (or use the arrow keys) to turn the
  pages; just start typing to begin a new note, Esc finishes it.
- A daily writing goal (characters a day, days in a row).
- German or English interface, German (QWERTZ) or US (QWERTY) keyboard layout.
- Deep sleep after 15 minutes without a key; any device button wakes it.
- Works fully offline.

Optional, with Wi-Fi and a free Hermes 3000 account (Menu → Settings → Online
library, pairing by a code shown at hermes3000.ai/zen-writer):

- Texts and notes are backed up and can be read and downloaded (text, Word, PDF).
- Continue a chapter of a Hermes book on the device.
- Dictation: the reTerminal Sticky's microphone, transcribed through Hermes
  (opt-in, Menu → Settings → Dictation; it tells you before anything is sent).
- Firmware updates over the air.

The user guide is at [hermes3000.ai/zen-writer/guide](https://hermes3000.ai/zen-writer/guide).

## Controls on reTerminal Sticky

| Input | Action |
|---|---|
| Bluetooth keyboard | Text entry; Esc opens the menu |
| Up / Down buttons | Choose in menus; turn and scroll note pages |
| Power button, short | Open in menus; start and stop dictation in the editor |
| Power button, held | Back / menu |
| Swipe left / right | Next / previous note (notes view only) |
| Up button held while switching on | Factory reset: forgets keyboard, Wi-Fi and pairing; texts stay |

## Package origin

The binaries are the release published for over-the-air updates by Hermes 3000
(version 0.4.0, built 2026-12-21 with PlatformIO, environment
`reterminal_sticky`) from the source tagged
[`v0.4.0`](https://github.com/HybridAIOne/zen-writer-firmware/tree/v0.4.0)
(commit `6954166c9f89e154f4fdb441638163c938abafc7`), renamed:

| Part | Offset | Hermes release file |
|---|---|---|
| `bootloader.bin` | `0x0` | `bootloader-0.4.0.bin` |
| `partition-table.bin` | `0x8000` | `partitions-0.4.0.bin` |
| `otadata.bin` | `0xe000` | `bootapp0-0.4.0.bin` |
| `zen-writer.bin` | `0x10000` | `zenwriter-0.4.0.bin` |

The partition table is the ESP32-S3 `default_8MB.csv` dual-OTA layout (two app
slots, LittleFS for the texts).

## Source and license

Source: [HybridAIOne/zen-writer-firmware](https://github.com/HybridAIOne/zen-writer-firmware).
The firmware's own code is MIT. The reTerminal Sticky build links GxEPD2
(GPL-3.0) for the SSD1677 panel, so this binary as a whole is distributed under
GPL-3.0-or-later; see `THIRD_PARTY_NOTICES.md` in the source repository. The
typewriter font is Cutive (SIL Open Font License).

## Physical device test

Tested on a production reTerminal Sticky (3.97″ SSD1677, GT911 touch), firmware
built from the same source as 0.4.0, on 2026-12-20/21:

- Paired a Logitech K650 (six-digit code), typed and saved texts.
- Notes: wrote notes, finished them with Esc, swiped left and right through
  them (direction correct), sent them to a Hermes book over Wi-Fi and loaded the
  book's note board.
- Battery level from the BQ27220 gauge and the clock from the RTC read correctly.

Then, on 2026-12-21, exactly the four parts in `firmware/0.4.0/` were written
to the same Sticky at the offsets above with esptool (all hashes verified). The
device started as `ZEN-Writer 0.4.0 on reTerminal Sticky`, found the touch
controller (GT911, 480x800), read battery and clock, joined Wi-Fi and reached
Hermes; the saved texts and keyboard pairing were kept.
