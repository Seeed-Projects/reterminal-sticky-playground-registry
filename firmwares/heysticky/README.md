# HeySticky

> [!WARNING]
> **Installed HeySticky older than 1.3.1 before 27 November 2026? Update once
> over USB.** Those installs use a flash layout that can't take a Wi-Fi update
> as big as 1.3.1, so Software Update on the Sticky can't install it. 1.2.0 was
> re-packed with the new layout that day, so a 1.2.0 installed from this page
> after it updates over Wi-Fi. Install the latest version
> once from this page; after that, updates come over Wi-Fi again. Settings, to-dos, notes
> and books stay.

This community entry publishes HeySticky `1.9.0` for browser-based installation
on reTerminal Sticky.

HeySticky is a personal assistant firmware. The e-paper screen is a dashboard:
a big clock, weather from Open-Meteo, indoor temperature and humidity, and
today's to-dos. You add things by voice (hold the top button and talk; an AI
turns it into to-dos with deadlines or a note) or from a page on your phone.
It also reads EPUB, TXT and Markdown books from the microSD card, shows a
Bambu Lab printer's progress and alerts, and shows your Claude, Codex and Gemini plan limits.
English and Vietnamese.

Project, full documentation and support:
[TaDuy2005/heysticky](https://github.com/TaDuy2005/heysticky).

## Package origin

The four files are unchanged from the upstream
[v1.9.0 GitHub Release](https://github.com/TaDuy2005/heysticky/releases/tag/v1.9.0),
built with the ESP32 Arduino core 3.3.12 and distributed under the upstream MIT
license. The Reader's layout engine comes from
[CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader) (MIT);
its bundled licences are listed in the upstream `third_party/crosspoint/licenses/`.

| Part | Offset | Upstream file | SHA-256 |
|---|---|---|---|
| `bootloader.bin` | `0x0` | `bootloader.bin` | `6ca3000286a37da6936168f9484b54ed51b24a8c2ea8b3ffb3a77e9bb8dba645` |
| `partition-table.bin` | `0x8000` | `partition-table.bin` | `8b6f55e8a9bb2413792a7383f5c0b93aa197c0af6c2ec3f6d2d4edba1e02a23e` |
| `boot_app0.bin` | `0xe000` | `boot_app0.bin` | `f94c5d786a7a8fab06ac5d10e33bf37711a6697636dc037559ea19cc410a17f0` |
| `heysticky.bin` | `0x10000` | `heysticky.bin` | `3125f95fffd4c3a6994656f875f386f9cae694583ff9f7494d33489d925497e0` |

The partition table uses the 32 MB flash with two 8 MB OTA slots, both below
16 MB, so later versions install over Wi-Fi from **Settings › Software Update**
(GitHub Releases of the upstream project, with rollback if a new version fails
to start). Stickies installed before 1.3.1 need this install once: their
second OTA slot ends past 16 MB, too far for an image as big as 1.3.1.

The 1.2.0 package keeps its application file and now uses the same partition
table, matching the re-packed upstream
[v1.2.0 release](https://github.com/TaDuy2005/heysticky/releases/tag/v1.2.0).

## Features

- **Home:** greeting, clock (built-in RTC, 12-hour AM / PM), weather, indoor
  temperature and humidity, today's to-do count. The **Homepage** app
  picks one of 4 layouts: Original, Desk Almanac, Paper Sticky (with its own
  art) and Split-Flap & Stamp.
- **Choose your apps:** turn off the ones you don't use (Reader, AI Usage,
  Bambu Lab, Poster) under **Settings › Apps** or during Get started. Their
  data stays, and updates keep your choice.
- **Poster:** put a to-do on one of 26 wallpapers (Everyday, Christmas, Lunar
  New Year, 3D Printing) as a reminder. Open the to-do, tap **Wallpaper**, pick
  one and tap **Show on Poster**. The Poster page sits left of Home, shows the
  to-do and its deadline, turns with the Sticky and stays up in deep sleep; a
  short press of the top button wakes it.
- **To-do & Focus:** Day (8-hour timeline with live `now` marker and a flat Day
  list view), Week (seven-day overview), and All (collapsible groups) with
  deadlines. Start Pomodoro, Timer, or Countdown focus sessions from any task,
  logged to `/focus.csv` and rolled up into a Workday summary. Stand the Sticky
  on its long edge to rotate To-do, Focus, and Workday horizontally. Stored as
  plain Markdown in `/todo.md` (with `/focus.csv`) on the Sticky itself or on
  the microSD card (with a card in, the Sticky offers to move To-do and Notes
  there).
- **Notes:** one Markdown file per note in `/notes/`; read and delete on the Sticky.
- **Reader:** EPUB (with pictures), TXT and Markdown books from `/books/`. Opens
  where you left off; Contents, text size S / M, and the built-in Noto Sans or a
  CrossPoint `.cpfont` font uploaded from the phone.
- **AI voice:** hold the top button and talk (up to 60 s) to add to-dos or a note.
  A Zero Data Retention switch (on by default) keeps OpenRouter to providers
  that store nothing.
- **Bambu Lab Monitor:** sign in to your Bambu account on the phone page; the
  Sticky shows the print name, state, progress, layer, time left and a picture
  of the plate, live over Bambu's cloud. Stand it on its long edge for a
  horizontal layout, or turn on **Lock rotate** in Settings. Printer warnings
  and errors pop up with the text from Bambu's error list for your printer
  model; a badge on the picture opens the list of active alerts.
- **AI Usage:** your Claude, Codex and Gemini plan limits as rings (how much of
  each window is used, when it resets), read by HeySticky Helper on a Mac with
  Claude Code, Codex or Gemini signed in. Readings come over the USB cable, or
  over Wi-Fi in Wi-Fi Mode; pairing runs over the cable only and no sign-in token
  leaves the Mac. A Sticky reads from up to 3 Macs, and one Mac serves several
  Stickies. Install the helper with the command on the phone page (macOS only
  for now).
- **Phone pages:** name, city, Wi-Fi, fonts, AI keys, To-do / Notes editing, and
  Reader (upload or delete books and `.cpfont` fonts). Served on the Sticky's own
  hotspot (`192.168.4.1`), or on your home Wi-Fi after a warning.
- **Report a bug:** say what went wrong, or scan a QR code for a pre-filled
  GitHub issue or email. A crash or freeze restarts the Sticky and is logged to
  `/logs/crash.txt`; the report carries the last crash and memory figures
  (numbers and codes only), and the phone page can download the log.
- **Get started:** a new Sticky walks you through language, apps, Wi-Fi,
  name and city (large cities are suggested from the first letter), with a
  mascot that waves while it listens and thinks while the AI works.
- **Sleep** with a live clock, shutdown with UP + DOWN, English / Tiếng Việt.

## Controls on reTerminal Sticky

| Action | How |
|---|---|
| Home | Press the top button |
| Apps | Swipe up from the bottom edge |
| Back | DOWN, or swipe left-to-right (stops at an app's first screen; swipe up for Apps) |
| Next / previous page | Swipe up / down |
| Apps page 2 (with 7 or 8 apps on) | On Apps, swipe right-to-left or press UP |
| Claude / Codex / Gemini page (AI Usage) | Swipe right-to-left or up / down, or DOWN / UP |
| Turn a book page | Tap the right / left third, swipe up / down, or DOWN / UP |
| Reader menu | Tap the middle of the page |
| Tick / open a to-do | Tap its box / tap its title |
| Day list / Day timeline (To-do) | On Day, swipe right-to-left for the flat list; swipe left-to-right or press DOWN to return |
| Put a to-do on the Poster | Open it, tap Wallpaper, pick one, then Show on Poster |
| Poster | On Home, swipe left-to-right (right-to-left back to Home) |
| Talk to AI | Hold the top button while you speak, then let go |
| Turn off | Hold UP + DOWN together for 3 s |
| Turn on | Hold the top button for 2 s |

## First setup

1. Install the firmware. A FAT32 microSD card is optional: books need one;
   to-dos and notes can stay on the Sticky.
2. A new Sticky opens **Get started**. Pick English or Tiếng Việt, choose your
   apps, then scan the QR code to join the Sticky's hotspot.
3. The phone page opens by itself (or open `192.168.4.1`) and walks you through
   your Wi-Fi, then your name and city. Tap **Done** and the hotspot turns off.
   To come back later, open **Settings › Web setup** on the Sticky.
4. For voice, add an OpenAI-compatible API key under **Integrations › AI**
   (OpenRouter by default; about US$1 a month at 20 short memos a day).
   See [AI setup](https://github.com/TaDuy2005/heysticky#ai-setup).
5. For books, upload them on the phone page under **Reader › Books**, or copy
   them into `/books/` with the card in a computer.
6. For AI Usage, open **Apps › AI Usage**, plug the Sticky into a Mac with a USB
   data cable, and run the install command from the phone page
   (**Integrations › AI Usage**) in Terminal. Tap **Pair** on the Sticky.
   See [AI Usage setup](https://github.com/TaDuy2005/heysticky#ai-usage-setup).

Wi-Fi passwords, API keys and the Bambu Lab sign-in are kept only in the
Sticky's flash. They are never part of the firmware files. Voice recordings
and their text are sent over HTTPS to the AI services you choose; with Bambu
Lab Monitor on, the Sticky connects to Bambu's cloud for the print status.
AI Usage talks only to the paired Mac: over the cable, or over TLS pinned to
the helper's certificate on your local network.

## Hardware test

| | |
|---|---|
| Device | reTerminal Sticky (ESP32-S3R8, 8 MB PSRAM, 32 MB flash, 3.97" e-paper, GT911 touch) |
| Firmware | HeySticky 1.9.0 |
| Installation | USB, and the Wi-Fi update |
| Result | Passed |

Upstream device tests for v1.0.0 – v1.4.0 (first boot, Home, To-do, Notes,
Reader, languages, sleep and power, over-the-air update, AI voice, phone pages,
Report a bug, Bambu Lab Monitor, crash log, AI Usage over the cable and over
Wi-Fi) passed; Bambu Lab sign-in with
two-step verification is not tested yet; the record is in the upstream repository history.
