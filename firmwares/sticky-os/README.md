# Sticky OS

## What it is

Calm apps for the fridge door: clock, weather, calendar, notes, photos, books, games and a geometry tutor, in eleven languages.

Optional apps, installed from the setup app, add Home Assistant dashboards, a computer monitor and a calculator. No account is needed. The AI features (voice notes, recipes, quizzes) use your own OpenAI or OpenRouter key.

## Setup and controls

- After flashing, set the board up from a browser at https://stickyos.org/, over USB or Bluetooth.
- Tap to open an app. UP and DOWN move, OK chooses.
- Hold OK for the menu: Turn off, Sleep, Voice note, Home and Screenshot (saved to the microSD card). With an OpenAI key set, holding OK records a voice note instead, unless you change it in Settings > Buttons.
- Updates after the first install come over WiFi: Settings > Software update.

## Source

- Project: https://github.com/Sticky-OS/sticky-os
- Website: https://stickyos.org/
- License: MIT

## Package

- Version: 1.30.0
- `sticky-os-full.bin` at 0x0 (4887616 bytes)
- SHA-256: `bc3e72204986a5abcdc48fe0271f5383e63e80f02e0a9dc4185e4291a7d3750a`
- Origin: unchanged from the project's [v1.30.0 GitHub Release](https://github.com/Sticky-OS/sticky-os/releases/tag/v1.30.0), built by GitHub Actions
- Flash and chip: 32 MB, ESP32-S3
- Tested hardware: reTerminal Sticky (ESP32-S3R8, SSD1677 panel, GT911 touch)

Submitted by [Sticky OS](https://github.com/Sticky-OS/sticky-os).
