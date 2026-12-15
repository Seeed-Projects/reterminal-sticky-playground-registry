# seeed_epaper2

The `seeed_epaper` component from
[Sticky Bunny](https://github.com/limengdu/reTerminal_Sticky_Bunny) 0.1.3,
commit `084ad9c0218544e250f11d96a1de9061db9f1f0c` (MIT, © 2026 limengdu; see
`LICENSE`). Sticky Bunny integrates a Seeed-supplied reference for the
reTerminal Sticky's two panel controllers, SSD1677 and SSD2677, and detects
which one is fitted.

The only change is mechanical, made so it can sit beside Pip's older copy in
`components/seeed_epaper`:
- the identifiers are renamed from `seeed_epaper_` / `SEEED_EPAPER_` to
  `seeed_epaper2_` / `SEEED_EPAPER2_`;
- the files are renamed from `epaper_panel*` to `epaper2_panel*`.

Pip uses it in `bsp_sticky/display.cpp` in two ways:
- **The probe:** at start-up it reads the controller's ID (command `0x70`)
  over the 3-wire SPI device at 2 MHz.
- **SSD2677 panels:** drives them, keeping that device.

SSD1677 panels keep the older copy and Pip's 10 MHz device, unchanged.
