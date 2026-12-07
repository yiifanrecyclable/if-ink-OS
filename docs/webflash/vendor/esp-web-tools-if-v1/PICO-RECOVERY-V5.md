# Pico browser recovery transport

Uses the esptool-js 0.5.7 bundle distributed by [PicoNano](https://github.com/windssea/pico_nano/tree/main/installer/vendor/esptool-js-0.5.7), with published Git blob `efa2a3f05ec6471a2820eae7647b4f3aae378473`. The bundle is unchanged. [esptool-js](https://github.com/espressif/esptool-js/tree/v0.5.7) is Apache-2.0 and includes pako 2.1.0. See the licenses in the bundle directory.

The flash MD5, native USB watchdog, and reset helpers are adapted from [PicoNano](https://github.com/windssea/pico_nano/tree/main/installer). They retain its Apache-2.0 license in `PICONANO-LICENSE`. The if-ink adapter uses the existing if-ink installation policy, firmware identity, and image addresses.
