# Pip

Pip is an original little creature who lives on your reTerminal Sticky, with a
real toolkit around it.

- **A companion, not a mascot.** Pip's moods follow your day. It's always glad
  to see you back (no guilt, no dying pet), keeps a journal of your time
  together, and dresses up for ten occasions, your birthday included.
- **Everyday tools:** an EPUB and TXT reader with covers and bookmarks, notes
  and lists, a focus timer, indoor and outdoor weather, Sudoku and a
  multi-touch life counter for 2 to 4 players.
- **Lists you can talk to.** Hold OK and say "add milk to the shopping list".
  Pip records offline, your own transcription server writes it down, and the
  items land on the list.
- **A Wi-Fi lab that only listens:** a survey of every channel, a step-by-step
  connection check, and a monitor that charts busy channels, counts
  disconnects and handshakes, and saves PCAP files for Wireshark.
- **Pip meets Pip.** Two Pips that see each other over Bluetooth say hello and
  remember each other. Pip also recognizes Pwnagotchis from their beacons.
- **No app, no account.** A page Pip serves on your Wi-Fi (the *phone page*)
  adds books, pictures and notes from a phone or computer, makes backups and
  installs updates.

The project, with screenshots and the full user guide:
<https://github.com/Velidoran/pip-sticky>

## Controls

The buttons follow Seeed's own firmware:

| Action | Does |
| --- | --- |
| Press OK | Press the highlighted item, or go home to Pip |
| Hold OK | Record a voice note until you let go |
| Press Up / Down | Move the highlight (in a book: turn the page) |
| Hold Up | Back |
| Hold Up and Down (2 s) | Sleep |
| Any button | Wake |

Touch works everywhere. Pip starts upright, as Seeed's firmware does;
Settings → Screen changes it.

## Setup

1. **Wi-Fi:** Settings → Wi-Fi → *Set up Wi-Fi*.
   - Pip starts its own hotspot. Scan the QR code on its screen with your
     phone, enter your Wi-Fi details and the PIN from Pip's screen.
   - Pip works with 2.4 GHz networks only.
2. **The phone page:** Settings → Phone page → *Open*. Scan its QR code and
   enter the PIN.
3. **A microSD card** holds books, pictures and voice notes.

## Services

Pip works offline. With Wi-Fi it uses:
- `time.cloudflare.com` for the clock;
- [Open-Meteo](https://open-meteo.com) for the weather (CC BY 4.0; free for
  non-commercial use);
- in the Wi-Fi tool's connection test only, a ping to `1.1.1.1` and Mozilla's
  captive-portal check.

Text for voice notes is optional and needs your own transcription service:
the small Whisper bridge in the project's `bridge/` folder, or an OpenAI API
key.

## Good to know

- **A permanent eFuse key:** the first time you save Wi-Fi details, Pip burns
  an encryption key into eFuse `BLOCK_KEY5`. Other firmware, Seeed's
  included, still installs and runs afterwards.
- **The phone page** is open only while you start it, needs the PIN on Pip's
  screen, and closes after 10 quiet minutes. Firmware updates through it
  aren't signed.
- **The Wi-Fi monitor is passive:** it receives only and never transmits
  while listening. It can record what it hears to a PCAP file on the card,
  which may include other people's traffic. Only monitor networks you're
  entitled to.
- **Displays:** Pip detects the panel controller (SSD1677 or SSD2677) at
  start-up. The SSD2677 uses Sticky Bunny's driver (MIT, from Seeed's
  reference code) and hasn't been tested with Pip yet.

## Package provenance

- **Source:** `source/` is the `firmware/` folder of
  [Velidoran/pip-sticky](https://github.com/Velidoran/pip-sticky) at version
  0.9.0, built with ESP-IDF v5.4.4 from its `sdkconfig.defaults`.
  `version.txt` sets the app version.
- **Flash layout:** `0x0` bootloader, `0x8000` partition table, `0xF000` OTA
  data, `0x20000` application; 32 MB, DIO, 80 MHz.
- **License:** MIT (`source/LICENSE`). Third-party code and fonts are listed
  in `source/THIRD_PARTY.md`.

## Hardware test record

Tested 2026-12-15 on 0.9.0, built locally from this source with ESP-IDF
v5.4.4, then installed with `esptool` at the offsets above.

| Check | Result |
| --- | --- |
| Device | reTerminal Sticky, ESP32-S3, 32 MB flash, SSD1677 panel (one unit) |
| First boot from Seeed's factory firmware 1.2.0, no erase | Passed: clean first boot, first frame in 3.3 s |
| Main workflow | Passed: Wi-Fi setup through the hotspot and QR code, the clock sync, the phone page (time zone, weather), the tools |
| Touch and buttons | Passed: taps, sleep with Up and Down, wake |
| Reboot and saved state | Passed: settings and the pet kept through sleep, wake and reboot |
| USB reconnection and repeated installation | Passed: unplugging was fine, and a reinstall without erasing kept all data |
| Installation after a full erase | Passed: a fresh start, upright, with the panel detected |
| Back to Seeed's factory firmware 1.2.0 | Passed: it boots to its own interface |

Not covered: SSD2677 panels, the Playground's own flashing page, and a Sticky
that has never had an eFuse key.
