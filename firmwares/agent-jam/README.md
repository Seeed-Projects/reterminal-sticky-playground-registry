# Agent Jam for Claude Code

This community entry provides Agent Jam for Claude Code 0.1.0 for browser-based
installation on reTerminal Sticky.

Agent Jam, by ALXV Labs, turns reTerminal Sticky into a desk companion for
Claude Code. It shows your Claude sessions and sub-agents as they work, your
plan's usage and when it resets, and lets you answer Claude's permission
requests and questions right on the E-Ink display. Claude's pixel mascot acts
out each state: it types while an agent works, hops and waves when one needs
you, spins when you answer and celebrates a finished task, each move with its
own 8-bit sound on the buzzer.

## Requirements

- reTerminal Sticky, V1.0 (SSD1677 panel) or V2.0 (SSD2677 panel): one image
  runs on both
- A Mac running Claude Code, with the Agent Bridge plugin
- A USB data cable for installation and the wired link
- A Wi-Fi network shared with the Mac, to use it without the cable (optional)

## Setup

Install the Agent Bridge inside Claude Code:

```text
/plugin marketplace add alxv2016/alxvlabs-agent-bridge
/plugin install alxvlabs-agent-deck@alxvlabs
```

Then plug in reTerminal Sticky. The bridge starts with the next thing Claude
Code does, finds reTerminal Sticky on its USB port, and the display leaves
`Connecting...` within a few seconds. To use it over Wi-Fi, join the Mac's
network from the Wi-Fi page and pair it once on the cable; after that the bridge
reaches it over the network.

## Controls

| Control | Action |
|---|---|
| UP and DOWN (right edge) | Move the focus ring |
| OK, the AI Voice button (right edge, top) | Press what the ring is on |
| Hold OK | Go back, or dismiss a request and leave it to the terminal |
| Touch | Tap any control |

## Firmware package

- Registry firmware version: `0.1.0`
- Source: <https://github.com/alxv2016/agent-jam-sticky>
- Author: [ALXV Labs](https://www.facebook.com/profile.php?id=61575196307817)
- License: GPL-3.0
- Target: ESP32-S3 with 32 MB flash, DIO, 80 MHz
- Built with ESP-IDF `v6.1.1`
- Package: three parts, never one merged image, so the settings partition is
  only erased when asked

| Part | Offset | Size | SHA-256 |
|---|---|---|---|
| `bootloader.bin` | `0x0` | 22096 | `768335eb059a6f0797548fe6b1f90569b45942ad4f3ee0d3147370e2552e8695` |
| `partition-table.bin` | `0x8000` | 3072 | `fa2007c7d4c5c0ff14036891a562c9f298dbb7ea00253440bfe179a0cebfafa4` |
| `agent-jam.bin` | `0x10000` | 2344848 | `bdf1e5cc0d715fe4cd511f91b8545c202652043edad49279a40b52d067c9e87a` |

The submitted files are byte-for-byte identical to `dist/sticky/` in the
upstream repository at commit `c2ee54e38db0af1a1732f1678cf64722b369165e`, where
`dist/manifest.json` lists the same sizes and SHA-256 values.

## Installation

Open Agent Jam from the reTerminal Sticky Playground, connect the device with a
USB data cable, select version 0.1.0, and start the browser installation.
Erase on a first install. On an update, skip the erase: the Wi-Fi network, the
pairing with the bridge and the settings live in NVS at `0x9000`, which the
three parts do not cover.

The tested command-line equivalent is:

```bash
esptool.py \
  --chip esp32s3 \
  --baud 460800 \
  write_flash \
  --flash_mode dio \
  --flash_freq 80m \
  --flash_size 32MB \
  --verify \
  0x0 bootloader.bin \
  0x8000 partition-table.bin \
  0x10000 agent-jam.bin
```

## Physical-device test record

Tested on 2026-11-29 on two reTerminal Sticky boards, one of each hardware
revision, with the submitted package. Each was installed with esptool 5 at the
manifest's offsets, every write verified, without an erase, so each kept its
Wi-Fi network, pairing and settings.

| Item | V1.0 (SSD1677) | V2.0 (SSD2677) |
|---|---|---|
| Install method | esptool, the three package files, no erase | esptool, the three package files, no erase |
| Firmware version | `0.1.0`, ESP-IDF `v6.1.1` | `0.1.0`, ESP-IDF `v6.1.1` |
| Power-on and first boot | Passed: panel, touch and sensors detected, no errors | Passed: panel, touch and sensors detected, no errors |
| Link to the bridge over USB | Passed | Passed |
| Link to the bridge over Wi-Fi, cable unplugged | Passed | Passed |
| A permission request answered on the device | Passed | Passed |
| A question answered on the device | Passed | Passed |
| UP, DOWN, OK, hold OK and touch | Passed | Passed |
| Reboot keeps Wi-Fi, pairing and settings | Passed | Passed: paired before both installs, reconnected over Wi-Fi after them |
| USB reconnection | Passed | Passed |
| Repeated installation | Passed: installed twice | Passed: installed twice |

Project source and documentation are available from the
[Agent Jam repository](https://github.com/alxv2016/agent-jam-sticky). Support is
provided through the repository's
[issue tracker](https://github.com/alxv2016/agent-jam-sticky/issues).
