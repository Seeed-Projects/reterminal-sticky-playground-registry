# PocketPlay

## What it is

Games only firmware for the Seeed reTerminal Sticky

## Source

- Project: https://github.com/jsrijith/pocketplay
- License: GPL-2.0-or-later for the firmware image. PocketPlay's own code is MIT, but the image links wolfSSL, which is GPL-2.0-or-later, so the image as a whole is under the GPL. Each release's tag is its source.

## Package

- Version: 0.15.0 (latest), from the [v0.15.0 release](https://github.com/jsrijith/pocketplay/releases/tag/v0.15.0)
- `pocketplay-full.bin` at 0x0 (3216480 bytes)
- SHA-256: `30fd7bf99a647b7a8be059469107ce6bfcb6ba4d1e738ebd0e6f645be0f1a8cb`
- 0.12.0 stays available: `pocketplay-full.bin` at 0x0 (3109072 bytes)
- 0.7.0 stays available: `pocketplay-full.bin` at 0x0 (2898960 bytes)
- 0.4.0 stays available: `pocketplay-full.bin` at 0x0 (2830592 bytes)

Submitted by Srijith.

## What's new since 0.12.0

Seven new games, so the home page now holds 50:

- **Board games:** Four Queens, two players lining up four queens on a 5x5 board, on one Sticky or against a second one nearby.
- **Puzzles:** Shikaku, Akari, Slitherlink, Knight's Tour and Code Breaker.
- **Companions:** Settler Dice, six resource dice with a build table for the CATAN Dice Game.

And for games already listed:

- **Play nearby against a second Sticky** in Farkle and Knucklebones.
- **Polyomino Panic:** a second-chance card (`SC`), and `DECK` to see every shape in the deck.
- **PocketBGG:** log plays at the table, offline, and upload them to BoardGameGeek later.
- **Reversi:** scores drawn smaller, so a two-digit score no longer runs into the name.

Saves from 0.12.0 are kept when updating to 0.15.0.

## Physical-device test record: 0.15.0

Reported by the project author, Srijith. These are the author's results, not an independent maintainer retest.

- Hardware: Seeed Studio reTerminal Sticky.
- Firmware: PocketPlay 0.15.0, `pocketplay-full.bin` from the v0.15.0 release, installed at `0x0`.
- SHA-256: `30fd7bf99a647b7a8be059469107ce6bfcb6ba4d1e738ebd0e6f645be0f1a8cb`.
- Toolchain: ESP-IDF 5.5.5 (Arduino core 3.3.11, pioarduino platform 55.03.311), built by GitHub Actions from the tag.

| Check | Author-reported result |
| --- | --- |
| Power-on: boots to the splash screen (`VERSION 0.15.0`), then the home page | PASS |
| Main workflow: open a game from the home page and play it | PASS |
| Touch and buttons: taps, Up/Down to page, OK to sleep and wake | PASS |
| Reboot and saved state: sleep, wake, the same game and position come back | PASS |
| USB reconnection and repeat install over the same image | PASS |

## What's new since 0.7.0

Thirteen new games, so the home page now holds 43:

- **Board and card games:** Yacht Dice, Hearts, Checkers, Sea Battle, Reversi, Dots and Boxes and Farkle.
- **Puzzles:** 2048, Hashi and Mine Sudoku.
- **Party games and companions:** Secret Keeper, Karuba Tiles and Sensei Duel.

Saves from 0.7.0 are kept when updating to 0.12.0.

## Physical-device test record: 0.12.0

Reported by the project author, Srijith. These are the author's results, not an independent maintainer retest.

- Hardware: Seeed Studio reTerminal Sticky.
- Firmware: PocketPlay 0.12.0, `pocketplay-full.bin` from the v0.12.0 release, installed at `0x0`.
- SHA-256: `ab33a3df622cba84521b125e78b5e99b0903bf97140656a6992e3df1ee38fee6`.
- Toolchain: ESP-IDF 5.5.5 (Arduino core 3.3.11, pioarduino platform 55.03.311), built by GitHub Actions from the tag.

| Check | Author-reported result |
| --- | --- |
| Power-on: boots to the splash screen (`VERSION 0.12.0`), then the home page | PASS |
| Main workflow: open a game from the home page and play it | PASS |
| Touch and buttons: taps, Up/Down to page, OK to sleep and wake | PASS |
| Reboot and saved state: sleep, wake, the same game and position come back | PASS |
| USB reconnection and repeat install over the same image | PASS |

## What's new since 0.4.0

- **PocketBGG (0.7.0)**, a new app on the APPS page: your BoardGameGeek collection on the device. Put your BGG username and your own API token in `/pocketbgg/config.txt` on the card, and `SYNC` downloads your collection, each game's last-played date and each game's cover, dithered to black and white. It all stays on the card, so the list works offline. Filter by status, played or not and player count, sort by name or last played, and step through games' details with Up and Down.
- **Dice Roller (0.6.0):** a count of your rolls under the total, and a `RESET` button that clears the dice and starts the count again from 0.
- **Crown & Crest (0.6.0):** a count of the rolls under the dice, and a `RESET` button that starts a new game. Tap it twice to confirm.
- **D&Diagrams (0.5.0):** the chosen dungeon's name shows at the top of the map, and Up and Down step through the dungeons.

Saves from 0.4.0 are kept when updating to 0.7.0.

## Physical-device test record: 0.7.0

Reported by the project author, Srijith. These are the author's results, not an independent maintainer retest.

- Hardware: Seeed Studio reTerminal Sticky.
- Firmware: PocketPlay 0.7.0, `pocketplay-full.bin` from the v0.7.0 release, installed at `0x0`.
- SHA-256: `d5529ee4fe470f6e88abce8bf945667026c52cb03b83f4435a716b94033352ec`.
- Toolchain: ESP-IDF 5.5.5 (Arduino core 3.3.11, pioarduino platform 55.03.311), built by GitHub Actions from the tag.

| Check | Author-reported result |
| --- | --- |
| Power-on: boots to the splash screen (`VERSION 0.7.0`), then the home page | PASS |
| Main workflow: open a game from the home page and play it | PASS |
| Touch and buttons: taps, Up/Down to page, OK to sleep and wake | PASS |
| Reboot and saved state: sleep, wake, the same game and position come back | PASS |
| USB reconnection and repeat install over the same image | PASS |

## Physical-device test record: 0.4.0

Reported by the project author, Srijith, in [PR #137](https://github.com/Seeed-Projects/reterminal-sticky-playground-registry/pull/137#issuecomment-6952527861). These are the author's results, not an independent maintainer retest.

- Hardware: Seeed Studio reTerminal Sticky.
- Firmware: PocketPlay 0.4.0, `pocketplay-full.bin` installed at `0x0`.
- SHA-256: `aac0b1710ba118223709b29fb57605459a77dd7ddc1ae52177273598c3d13625`.
- Toolchain: ESP-IDF 5.5.5 (Arduino core 3.3.11, pioarduino platform 55.03.311).

| Check | Author-reported result |
| --- | --- |
| Power-on: boots to the splash screen, then the home page | PASS |
| Main workflow: open a game from the home page and play it | PASS |
| Touch and buttons: taps, Up/Down to page, OK to sleep and wake | PASS |
| Reboot and saved state: sleep, wake, the same game and position come back | PASS |
| USB reconnection and repeat install over the same image | PASS |

The preview is the author's on-device photo of 0.15.0, showing the last page of the games home page and the About screen.
