# Licenses

Copyright © 2026 Matt Tawil and contributors.

| Files | License |
|---|---|
| `hardware/`, including the scripts that generate the design | [CERN-OHL-S-2.0](LICENSES/CERN-OHL-S-2.0.txt) |
| `firmware/`, except the documents and drawings in it | [Apache-2.0](LICENSES/Apache-2.0.txt) |
| `docs/`, every other `.md` file, and the drawings in `firmware/band/assets/` | [CC-BY-4.0](LICENSES/CC-BY-4.0.txt) |

[REUSE.toml](REUSE.toml) says the same thing in a form tools can read.

**In short:** you can use, build, change and sell all of it. If you share or sell a changed version of the hardware, share its design files under CERN-OHL-S too. Algorithms and apps you write on top are yours, under any license you like. The license texts decide, not this summary.

## Hardware notice

This source describes Open Hardware and is licensed under the CERN-OHL-S v2.

You may redistribute and modify this source and make products using it under the terms of the CERN-OHL-S v2 (https://ohwr.org/cern_ohl_s_v2.txt).

This source is distributed WITHOUT ANY EXPRESS OR IMPLIED WARRANTY, INCLUDING OF MERCHANTABILITY, SATISFACTORY QUALITY AND FITNESS FOR A PARTICULAR PURPOSE. Please see the CERN-OHL-S v2 for applicable conditions.

Source location: https://github.com/mattt21/health-kit

As per CERN-OHL-S v2 section 4, should you produce hardware based on this source, you must where practicable maintain the Source Location visible on the external case of the product or in its documentation.

## Parts from elsewhere

- The power symbols in `hardware/lib/band-d/healthkit-band-d.kicad_sym` are adapted from the [KiCad libraries](https://www.kicad.org/libraries/license/), as are the standard symbols and footprints embedded in the design files. They stay under CC-BY-SA 4.0 with the KiCad library exception.
- The firmware builds against Nordic's nRF Connect SDK and Zephyr, which are not included here and have their own licenses.
- Product names and logos are not licensed. Chip and company names belong to their owners.
