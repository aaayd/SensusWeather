# Whose work this is

`LICENSE.md` covers this project's own code. These parts keep their own licences.

| Part | By | Licence |
|---|---|---|
| The forecasts, air quality and the search on the internet (fetched while running, not in the package) | [Open-Meteo](https://open-meteo.com/), from the national weather services | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); its free service is for non-commercial use |
| `qml/wx/`, `assets/` | [Meteocons](https://github.com/basmilius/meteocons) by Bas Milius, cropped and with lighter rain by `tools/make-icons.py` | MIT, `licenses/meteocons.txt` |
| `content/places.tsv` | [GeoNames](https://www.geonames.org/), a selection put into another form by `tools/make-places.py` | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `content/map.bin` | [Natural Earth](https://www.naturalearthdata.com/) 1:10m, land, lakes and borders, simplified by `tools/make-map.py` | public domain |
| the radar pictures (not in the app) | [RainViewer](https://www.rainviewer.com/api.html) | free for personal use, with its name on the screen |
| `qml/icons/` | Google's [Material Icons](https://github.com/google/material-design-icons) | Apache 2.0, `licenses/material-icons.txt` |
| `third_party/bearssl/` | [BearSSL](https://www.bearssl.org/) by Thomas Pornin | MIT, `licenses/bearssl.txt` |
| `content/cacert.pem` | Mozilla's list of certificate roots, as [certifi](https://github.com/certifi/python-certifi) has it | [MPL 2.0](https://www.mozilla.org/MPL/2.0/) |
| `ihu/openihu/` | [OpenIHU](https://github.com/x119/OpenIHU) (X119) | MIT, `licenses/openihu.txt` |
| start-up, HMI, network and toolchain code in `view/`, `core/` and `ihu/` | [Homebrew / SPAppstore](https://github.com/aaayd/SPAppstore); the HMI sequence follows sls13n's [sensus-sdk](https://github.com/sls13n/sensus-sdk) | PolyForm Noncommercial 1.0.0, as this project |
