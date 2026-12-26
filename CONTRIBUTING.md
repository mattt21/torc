# Contributing

Bring anything that makes the band better: an algorithm, a driver, a smaller board, a better strap, a clearer guide, or a measurement that proves us wrong.

## Good places to start

- **Algorithms:** anything on the list in the [README](README.md), or something new. Say what data you tested on, and split it by person rather than by time window.
- **Firmware:** Bluetooth streaming, offline recording and continuous sensing are next.
- **Hardware:** the [open questions](hardware/band/band-d/ARCHITECTURE.md#open-questions-and-good-places-to-help) need measurements.
- **Bench results:** if you wire up the evaluation boards, share your log.

## Sending a change

1. For anything large, open an issue first so we can agree on the approach.
2. Keep each pull request to one change, and say how you tested it.
3. For firmware, run `sh firmware/band/tests/host/run.sh`.
4. For the board, run ERC and DRC as described in the [hardware README](hardware/README.md), and cite the datasheet page behind any part or value you change.
5. Sign off your commits with `git commit -s`. This certifies the [Developer Certificate of Origin](https://developercertificate.org/): you wrote the change, or have the right to submit it.

Your contribution is licensed under the license of the files it touches (see [LICENSE.md](LICENSE.md)). Please don't add supplier datasheets or vendor code; link to them instead. Remove names and anything else that identifies a person from recordings, and only share someone's data with their permission.
