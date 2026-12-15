# Toybox

Read, play, plan and pin notes on e-paper: an EPUB reader with Readest and
KOReader sync, notes you write on your phone and pin to the screen, games, the
everyday tools, and new versions over Wi-Fi.

## What it does

- **Reader.** EPUBs off the card, with the book's own contents list, adjustable
  type and spacing, and screen rotation. Every JPEG and PNG in a book is
  prepared on the Sticky the first time the book opens -- no optimizer or PC
  tool -- and a wide picture becomes several pages. Progress and highlights
  sync with Readest or KOReader, and a Readest library can be browsed and
  downloaded on the device.
- **Fonts.** Noto Sans or Prompt built in, or a family off the card in
  CrossInk's `.cpfont` format: the device's own text and one face each for
  books, notes, flashcards and recipes.
- **Notes.** Written on a phone over the Sticky's own Wi-Fi or the home
  network, or read from a Markdown file on the card. A pinned note stays on the
  panel with the power off.
- **Games.** Wordle, Sudoku, 2048, Mines, XO, Ships, Four in a Row, Blackjack,
  Higher or lower, Memory, Codebreaker and Hanoi. Boards and streaks are saved
  as you play.
- **Tools.** Calendar with reminders, timer and stopwatch, focus timer, world
  clock, room climate, level, coin, dice, random number, a picker, flashcards,
  and recipes with step timers.
- **Home.** The time, the room's temperature and humidity, pages read today,
  the reading streak, today's events and the book being read.
- **Updates.** Over Wi-Fi from the project's site, from a computer on the same
  network, or from the SD card. A version that cannot start falls back to the
  previous one.
- **Languages.** English, Thai, Chinese, Japanese, Korean and Vietnamese, with
  optional font packs for the rarer CJK characters installed from the
  project's own page.

## Controls

Touch throughout. Two side buttons page lists, turn book pages and step through
recipe steps; the power button opens the options in the reader. Holding either
side button at power-on reaches the service screen.

## Package origin

Built from [sticky-toybox](https://github.com/z4b333/sticky-toybox) at
`d265f27ee7d10c029e96d1b16bfdee44fc44c51f`, tagged `v2.0.1`, dated 03 Dec 2026. The five binaries here are
the same files the project's own web installer serves at
<https://z4b333.github.io/sticky-toybox/> -- produced by `tools/make_image.sh`
and packaged for this registry by `tools/make_registry.py`, so the two installers
write identical bytes.

Application: 2720496 bytes, SHA-256 `8227354361155ad264d63754b05930de93d46e321814f2bcab3e1e68d23acdcd`.

Firmware-only rather than a source build: besides the PlatformIO application,
v2 writes a base-font partition (`base_font.bin` at `0x5F0000`, the common
Chinese, Japanese and Korean characters) that is produced outside the
PlatformIO build.

## Storage

A FAT32 microSD card holds books (`/books`), pictures (`/wallpapers`), recipes
(`/recipes`), and optionally notes (`/notes`, as `.md` or `.txt`) and flashcard
decks (`/decks`, as `.tsv`, `.csv` or `.txt`) to import. Notes, settings, saved
games and reading positions live in the device's own flash and need no card.

## Physical device test

Preview image: a photograph of the device.

Tested on reTerminal Sticky production hardware with this package:

- [x] Power-on and first boot, through the setup
- [x] Main workflow: a book opened, read and synced; a note written and pinned
- [x] Touch and both side buttons
- [x] Reboot with saved state intact (notes, settings, reading position)
- [x] USB reconnection and one repeated install, erase box unticked
- [x] Update over Wi-Fi offered and refused cleanly when already current
