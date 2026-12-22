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

- Version: 1.28.0
- `sticky-os-full.bin` at 0x0 (4872288 bytes)
- SHA-256: `7ae9d09131e883bb0857de7f15a54ddfd7a76a49bfad2d2735130667474a74fe`
- Origin: unchanged from the project's [v1.28.0 GitHub Release](https://github.com/Sticky-OS/sticky-os/releases/tag/v1.28.0), built by GitHub Actions
- Flash and chip: 32 MB, ESP32-S3
- Tested hardware: reTerminal Sticky (ESP32-S3R8, SSD1677 panel, GT911 touch)

Submitted by [Sticky OS](https://github.com/Sticky-OS/sticky-os).
