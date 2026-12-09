# Reader+

Weather, astronomical data, ISS, a calendar with notes and alerts, voice notes, and a CrossPoint reader—all included in the same package.

- Author: Angel Esteban
- Source: https://github.com/estebangel-crypto/reader-plus
- License: MIT
- Destination: https://estebangel-crypto.github.io/reader-plus/instalador/
- Destination domain: estebangel-crypto.github.io
- Status: draft, awaiting maintainer review

## Why a usable .bin cannot be supplied

The installation package is made of five separate parts written at different flash addresses: the bootloader, the partition table, the boot selector, the AstroWeather application (0x10000) and the CrossPoint application (0x650000). A single merged .bin would fill the gaps between these parts with 0xFF, including the NVS area where the user's notes and settings are stored, so flashing it would erase that data. The web installer writes only the program areas and leaves the user's data untouched. The partition table is custom, and the installer must write each part at its own offset, which is why a single .bin cannot be used.

## Complete Sticky workflow and prerequisites

Required: a reTerminal Sticky, a USB-C cable, and a computer with Google Chrome or Microsoft Edge.

1. Open the installer page in Chrome or Edge.
2. Connect the Sticky by USB and press the install button. Choose the serial port when asked.
3. Wait for the installation to finish (a few minutes). Do not disconnect the device during this step.
4. Restart the Sticky. The AstroWeather menu appears.
5. Open Configuracion from the menu. Connect the phone to the WiFi network Sticky-Tiempo and open 192.168.4.1 in the browser. Choose the home WiFi, language, units, date format, week start and city, then press Aceptar. The device restarts.
6. The menu offers Tiempo, Astro, CrossPoint (the book reader), Calendario, Avisos and Recuperar notas.

Expected result: weather and astronomy data update automatically, the calendar works offline with notes and alerts, and the CrossPoint button opens the reader and returns to AstroWeather. Future updates are installed again from the same page.

## Accounts, costs, permissions, data, and third-party services

No account, payment or software subscription is needed to install or use the weather, astronomy, calendar and notes features. Nothing is charged.

Required services and data:
- WiFi, used only to download data and to check for new versions.
- Open-Meteo: weather and UV data for the configured city (its coordinates are sent in the request).
- Open Notify: position of the International Space Station.
- NTP time servers: clock synchronisation.
- GitHub Pages: version check file.

Optional: voice dictation of notes. The user must create an account and an API key with Groq or OpenAI and enter it in the setup page. The recorded audio is sent to that service for transcription. No key is included in the package.

Not needed: no location permission, no camera, no personal account, no payment data, and no third-party software on the computer beyond the browser.

## Review and maintenance

A maintainer reviews the destination, delivery reason, workflow, permissions, and data handling before publication. Destination or service changes are submitted in a new PR.
