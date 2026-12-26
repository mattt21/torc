# Hardware

![Rev D board](../docs/images/board.jpg)

*Rendered from the design files in this folder.*

| Path | Contents |
|---|---|
| `band/band-d/kicad/` | Schematic and board, made with KiCad 10.0.8. Open `band-d.kicad_pro` |
| `band/band-d/fab/` | Gerbers, drill files, BOM and placement files for JLCPCB |
| `band/band-d/bom/` | Parts list |
| `band/band-d/ARCHITECTURE.md` | Design choices, pin map and open questions |
| `lib/band-d/` | Symbols and footprints |
| `tools/` | Python scripts that generate, route and export the board |

## Before you order

The first Rev D boards have not been built yet. Read the [open questions](band/band-d/ARCHITECTURE.md#open-questions-and-good-places-to-help), then follow [BRINGUP.md](../firmware/band/BRINGUP.md) on one board before powering the rest.

- **Battery:** the battery connector has no reverse-polarity protection. Check polarity with a meter every time.
- **Skin contact:** run from the battery, with no charger, USB or bench equipment connected, whenever the electrodes touch skin.

Board settings: 6 layers, 1.0 mm, JLC06101H-3313 stackup, ENIG, filled and capped vias, 0.09 mm minimum trace and space, assembly on both sides. The six contact springs and the 4-pin debug header are soldered by hand. Leave `C112` and `R301` empty.

## Check your changes

```sh
kicad-cli sch erc --severity-error --exit-code-violations hardware/band/band-d/kicad/band-d.kicad_sch
kicad-cli pcb drc --refill-zones --schematic-parity --severity-error --exit-code-violations hardware/band/band-d/kicad/band-d.kicad_pcb
```

The generator scripts look for KiCad in `/Applications/KiCad/`. On Linux or Windows, change the paths at the top of `kicadgen.py` and `gen_band_d_pcb.py`. The routing and export scripts need the Python that comes with KiCad.
