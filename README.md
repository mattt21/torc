![Torc, an open source health band](docs/images/band.jpg)

*Concept render of the finished band.*

# Torc

**An open source health band.**

It will come ready to wear, with our algorithms built in. If you want to go deeper, you can read every raw signal and change the hardware and firmware. When someone in the community improves an algorithm, everyone wearing a band can use it.

![Heart rate, heart rate variability, blood oxygen, breathing rate, sleep, stress response, heart rhythm, pulse arrival time, blood pressure trends, recovery, skin temperature, cycle tracking, activity, fall detection, hydration, and whatever you build](docs/images/signals.jpg)

## What it senses

| Signal | How |
|---|---|
| **Pulse and blood oxygen** | Green, red and infrared light with three photodiodes (AS7058A, SFH 7074) |
| **ECG** | From the wrist, on the same chip and clock as the pulse signal, for pulse arrival time (AS7058A) |
| **Skin conductance and body impedance** | Impedance from 1 kHz to 1 MHz (AS7058A) |
| **Motion** | Always on, drawing 0.89 µA at 100 Hz (ADXL367) |
| **Skin temperature** | Accurate to ±0.08 °C (TMP119) |

Bluetooth Low Energy (nRF54L15), 256 MB of storage for recording without a phone, and a haptic motor round it out. Figures come from the [chip datasheets](docs/DATASHEETS.md).

**Design targets:** 10 days of continuous raw pulse and motion recording per charge, at least 7 days stored on the band, and a full charge in 2 hours or less. The full list is in the [specification](docs/SPEC.md).

## Where it is today

- **Sensors:** running together on evaluation boards. [19 of 19 checks passed](docs/bench/stage2-full-stack.md), with a real fingertip pulse.
- **Board:** Rev D is designed, routed and ready to fabricate, at 46 × 24 mm and six layers. The first boards are next.
- **Firmware:** board support and a full hardware self-test.
- **Next:** Bluetooth streaming, recording on the band, and the first algorithms.

![The six copper layers of the Rev D board](docs/images/layers.jpg)

*Rendered from the design files in this repo.*

## Contribute

There are far more algorithms to write than one team can manage. Sleep, stress, recovery, heart rhythm and blood pressure trends are good places to start, and so is anything else you can read from the raw signals. See [CONTRIBUTING.md](CONTRIBUTING.md).

## Get started

| I want to | Start with |
|---|---|
| Try the sensors on evaluation boards | [Wiring guide](firmware/band/KIT_WIRING.md) |
| Build the firmware | [Firmware](firmware/band/README.md) |
| Open, change or order the board | [Hardware](hardware/README.md) |
| Understand the design | [Specification](docs/SPEC.md) and [board architecture](hardware/band/band-d/ARCHITECTURE.md) |
| Work on blood pressure | [Research note](docs/research/blood-pressure.md) |
| Improve something | [Contributing](CONTRIBUTING.md) |

You can run the firmware's self-test logic right now with only a C compiler:

```sh
sh firmware/band/tests/host/run.sh
```

## License

Use it, build it, change it, sell it. Hardware is [CERN-OHL-S v2](LICENSES/CERN-OHL-S-2.0.txt), so changes to the hardware stay open. Firmware is [Apache 2.0](LICENSES/Apache-2.0.txt), and docs and images are [CC BY 4.0](LICENSES/CC-BY-4.0.txt). What you build on top is yours. Details are in [LICENSE.md](LICENSE.md).

Copyright © 2026 Matt Tawil and contributors.
