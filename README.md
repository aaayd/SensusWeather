# Weather for the Sensus

A weather app for the Volvo Sensus head unit (IHU, Windows Embedded Compact 7 with Qt 5.1, software 3.0 and 3.2). It fits the half screen on the home screen and full screen.

**0.2.0-beta.** The rain radar is new and has not been tried in a car. The rest works in one with an IHU 3.2. Nobody has tried it in one with a 3.0 yet. Versions before 0.1.2 crash on a 3.0.

> [!CAUTION]
> Unofficial software can damage the head unit; you use this at your own risk. Do not use it while driving.

| Half screen | Full screen |
|---|---|
| ![half](docs/half.png) | ![full](docs/full.png) |
| ![The rain radar in the half screen](docs/radar-half.png) | ![The rain radar in full screen](docs/radar.png) |

* The weather now, the next 24 hours, 10 days, and every day hour by hour
* Rain in the next 3 hours by quarters of an hour, and one line with what matters on the road: ice, fog, gusts, when the rain starts or stops
* Rain radar: the last hour on a map, at three zooms, wherever [RainViewer](https://www.rainviewer.com/) has radars
* Wind, humidity, visibility, UV, pressure, sunrise and sunset, air quality
* Up to 8 places, found without a connection, and "Where the car is"
* The temperature on the collapsed tile
* The units of the car's own settings, or your own choice
* Shows the last forecast when there is no connection

The app asks before it goes online. Open-Meteo then gets the position of the place shown, rounded to about 1 km. RainViewer gets the same position when you open the radar, and only then. The map under it is in the app. There is no account and no key.

## Installing

For IHU 3.0 and 3.2. Whether it runs on a 3.1 is not known. The car needs an internet connection that lets apps out, such as a phone's hotspot.

**With [Homebrew](https://github.com/aaayd/SPAppstore) on the unit:** install **Weather** from its app list. Or download the `.vbf` from the [releases](../../releases), copy it to a USB stick, and in Homebrew open **Repositories** → **Install from USB**.

**Without Homebrew** you need a USB stick formatted as **FAT32**:

1. Download the `.vbf` from the [releases](../../releases).
2. Copy it to the **root** of the USB stick, not into a folder. Remove any other `.vbf` files from the stick.
3. Plug the stick into the car.
4. The car offers a **Gracenote** update. That is this app: install it.
5. When it has finished installing, leave the USB stick in, lock the car and leave it for **4-5 minutes**.
6. Unlock the car and turn it back on. Check that **Weather** is among your apps, then take out the stick.

If the car says *"a newer version is installed"*, it has had a `.vbf` with higher version letters, such as Homebrew's or Doom's. The released file has `AC`. Install it with Homebrew, which does not look at the letters, or [build it](#building) with higher ones.

## Building

    pip install ziglang
    python build.py all            the service for the PC, and build/pkg for the unit
    python build.py car <XX>       build/car/*.vbf; XX = two capital letters, higher every time
    python tools/preview.py        try it on the PC with the real weather (needs PySide6)

Tests: `tests/test_service.py`, `tests/test_places.py`, `tests/test_screens.py` (PySide6), `tests/usb_install.py` (Homebrew next to this folder), and with the internet `tests/test_live.py` and `tests/emulate.py`, which runs the unit's own ARM program (unicorn, pefile; `CPU=A9` as on a 3.0, `CPU=A15` as on a 3.2). [docs/technical.md](docs/technical.md) has the rest.

## Licences

This project's code: PolyForm Noncommercial 1.0.0, `LICENSE.md`. Forecasts by [Open-Meteo](https://open-meteo.com/) (CC BY 4.0, free for non-commercial use), pictures by [Meteocons](https://github.com/basmilius/meteocons) (MIT), places by [GeoNames](https://www.geonames.org/) (CC BY 4.0), radar by [RainViewer](https://www.rainviewer.com/) (free for personal use), map outlines by [Natural Earth](https://www.naturalearthdata.com/) (public domain). All of it: [THIRD-PARTY.md](THIRD-PARTY.md).
