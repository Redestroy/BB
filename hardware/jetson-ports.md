# Jetson port and pin usage

This file tracks which ports and pins of BB's Jetson are in use. The board is the **Jetson Nano 2GB Developer Kit** (carrier board P3542). The 4GB kit has different connectors, so do not use its layout here.

When something is connected, change the status of the port or pin and fill in "Used by". For HDMI, camera and USB ports, also change [`software/config/ports.txt`](../software/config/ports.txt), which BB's port scan reads.

## Status meanings

| Status | Meaning |
| --- | --- |
| **Internal** | Used by a part of BB itself, inside its own build, such as the display. |
| **External** | Leads out of BB, such as to the robot body, a power supply or a network. |
| **Unused** | Nothing is assigned to it. |

## Decided, but port not chosen

These connections are planned, but the ports they could use stay marked as unused until one is chosen.

| Connection | Status it will have | Ports that could serve it |
| --- | --- | --- |
| Robot body over USB | External | J9 or J10 if the Jetson is the USB host. J13 if the body is the host and the Jetson is the device. |
| External power supply | External | J2 (USB-C), or the 5 V pins of J6 (2 and 4). Never both at once. |

## Connectors

| Ref | Connector | Notes | Status | Used by |
| --- | --- | --- | --- | --- |
| J1 | SO-DIMM socket | Holds the Jetson module, pre-assembled | Internal | Jetson module |
| - | microSD slot | Push-push slot | Internal | System card |
| J2 | USB-C, power only | 5 V, 3 A supply | Unused | |
| J3 | Ethernet (RJ45) | Gigabit | Unused | |
| J4 | HDMI | Only video output connector on the board | Internal | Display (exact model to be chosen) |
| J5 | Camera connector | MIPI CSI-2 input. Cannot drive a display | Unused | |
| J6 | 40-pin header | See [pin table](#40-pin-header-j6) | Per pin | |
| J7 | 4-pin fan header | 5 V fans only. Not fitted on some units. See [pin table](#fan-header-j7) | Unused | |
| J8 | Coin-cell socket | Optional | Unused | |
| - | USB hub | On the board, between the Jetson module and J10. Linux: `1-3` | Internal | J10 |
| J9 | USB 3.0 Type-A | Linux: `1-2`, and `2-1` for USB 3 devices. Host. Limited to 1 A. NVIDIA recommends it for a Wi-Fi or Bluetooth adapter | Unused | |
| J10 (upper) | USB 2.0 Type-A | Linux: `1-3.2`. Host only | Unused | |
| J10 (lower) | USB 2.0 Type-A | Linux: `1-3.1`. Host only | Unused | |
| J11 | 8-pin button header | Optional alternative to J12. See [pin table](#optional-button-header-j11) | Unused | |
| J12 | 12-pin button header | See [pin table](#button-header-j12) | Per pin | |
| J13 | Micro-USB 2.0 | Device mode and recovery mode. Cannot power the board | Unused | |

"Linux" is the port's address, as `bb run tree` shows it. Those of the USB 2 side were found by plugging a keyboard into each connector. `2-1` comes from NVIDIA's device tree on the board and has not been tried with a USB 3 device.

The board has no CAN connector. A CAN link would need an adapter, such as USB to CAN.

## 40-pin header (J6)

- Signals are 3.3 V. The I2C lines have 2.2 kOhm pull-ups to 3.3 V, and the other signals pass through level shifters.
- "Default" is how the pin is set up out of the box. Pins named after SPI, I2S, PWM or UART flow control start as GPIO and must be switched with Jetson-IO before they work as that interface.
- "Linux GPIO" is the number used by the older sysfs interface. The Jetson.GPIO library can use the header pin number instead.
- The power pins are always on while the board has power. Each 5 V pin is rated for 2.5 A when used to power the board.

| Pin | Signal | Default | Linux GPIO | Status | Used by |
| --- | --- | --- | --- | --- | --- |
| 1 | 3.3 V | Power | - | Unused | |
| 2 | 5 V | Power | - | Unused | |
| 3 | I2C1_SDA | I2C | 75 | Unused | |
| 4 | 5 V | Power | - | Unused | |
| 5 | I2C1_SCL | I2C | 74 | Unused | |
| 6 | GND | Ground | - | Unused | |
| 7 | GPIO09 (audio clock) | GPIO | 216 | Unused | |
| 8 | UART1_TX | UART | 48 | Unused | |
| 9 | GND | Ground | - | Unused | |
| 10 | UART1_RX | UART | 49 | Unused | |
| 11 | UART1_RTS | GPIO | 50 | Unused | |
| 12 | I2S0_SCLK | GPIO | 79 | Unused | |
| 13 | SPI1_SCK | GPIO | 14 | Unused | |
| 14 | GND | Ground | - | Unused | |
| 15 | GPIO12 | GPIO | 194 | Unused | |
| 16 | SPI1_CS1 | GPIO | 232 | Unused | |
| 17 | 3.3 V | Power | - | Unused | |
| 18 | SPI1_CS0 | GPIO | 15 | Unused | |
| 19 | SPI0_MOSI | GPIO | 16 | Unused | |
| 20 | GND | Ground | - | Unused | |
| 21 | SPI0_MISO | GPIO | 17 | Unused | |
| 22 | SPI1_MISO | GPIO | 13 | Unused | |
| 23 | SPI0_SCK | GPIO | 18 | Unused | |
| 24 | SPI0_CS0 | GPIO | 19 | Unused | |
| 25 | GND | Ground | - | Unused | |
| 26 | SPI0_CS1 | GPIO | 20 | Unused | |
| 27 | I2C0_SDA | I2C | - | Unused | |
| 28 | I2C0_SCL | I2C | - | Unused | |
| 29 | GPIO01 | GPIO | 149 | Unused | |
| 30 | GND | Ground | - | Unused | |
| 31 | GPIO11 | GPIO | 200 | Unused | |
| 32 | GPIO07 (PWM) | GPIO | 168 | Unused | |
| 33 | GPIO13 (PWM) | GPIO | 38 | Unused | |
| 34 | GND | Ground | - | Unused | |
| 35 | I2S0_FS | GPIO | 76 | Unused | |
| 36 | UART1_CTS | GPIO | 51 | Unused | |
| 37 | SPI1_MOSI | GPIO | 12 | Unused | |
| 38 | I2S0_DIN | GPIO | 77 | Unused | |
| 39 | GND | Ground | - | Unused | |
| 40 | I2S0_DOUT | GPIO | 78 | Unused | |

Pins 8 and 10 are `/dev/ttyTHS1` in Linux.

## Button header (J12)

| Pin | Signal | Level | Status | Used by |
| --- | --- | --- | --- | --- |
| 1 | Power LED - | 5 V | Unused | |
| 2 | Power LED + | 5 V | Unused | |
| 3 | UART2_RXD (receive) | 3.3 V | Unused | |
| 4 | UART2_TXD (transmit) | 3.3 V | Unused | |
| 5 | Latch set | 5 V | Unused | |
| 6 | Latch set button | 5 V | Unused | |
| 7 | GND | - | Unused | |
| 8 | Reset button | 1.8 V | Unused | |
| 9 | GND | - | Unused | |
| 10 | Recovery mode button | 1.8 V | Unused | |
| 11 | GND | - | Unused | |
| 12 | Power button | 5 V | Unused | |

- Joining pins 5 and 6 turns off automatic power-on, so the board waits for the power button.
- The reset, recovery and power buttons connect pins 8, 10 and 12 to the ground pin before each one.
- A user on NVIDIA's forum reports that pins 3 and 4 are `/dev/ttyS0` and that Linux uses them as a serial console by default. Check this on the board before using them for anything else.

## Optional button header (J11)

J11 is an alternative to J12 that can be soldered on. It carries the same button signals but no LED or UART.

| Pin | Signal | Level | Status | Used by |
| --- | --- | --- | --- | --- |
| 1 | Power button | 5 V | Unused | |
| 2 | GND | - | Unused | |
| 3 | Recovery mode button | 1.8 V | Unused | |
| 4 | GND | - | Unused | |
| 5 | Reset button | 1.8 V | Unused | |
| 6 | GND | - | Unused | |
| 7 | Latch set button | 5 V | Unused | |
| 8 | Latch set | 5 V | Unused | |

## Fan header (J7)

| Pin | Signal | Status | Used by |
| --- | --- | --- | --- |
| 1 | GND | Unused | |
| 2 | 5 V | Unused | |
| 3 | Tachometer | Unused | |
| 4 | PWM | Unused | |

## Display options

BB's first display is an HDMI one on J4; the exact model is not decided. These ports could serve a display:

| Display type | Ports |
| --- | --- |
| HDMI panel | J4 for video. A touch panel usually also needs a USB port (J9 or J10). |
| Small SPI panel | J6: SPI0 (pins 19, 21, 23, 24, 26) or SPI1 (pins 13, 16, 18, 22, 37), plus power, ground and usually one or two GPIO pins. |
| Small I2C panel | J6: pins 3 and 5, or 27 and 28, plus power and ground. |
| USB display | J9 or J10. Needs a driver that works on the Jetson. |

NVIDIA's guide lists no DisplayPort or DSI display connector on this board.

## Sources

- [NVIDIA: Jetson Nano 2GB Developer Kit User Guide](https://developer.nvidia.com/embedded/learn/jetson-nano-2gb-devkit-user-guide): connectors, J7, J11 and J12 pins, power and signal levels.
- [NVIDIA: Jetson.GPIO pin data](https://github.com/NVIDIA/jetson-gpio/blob/master/lib/python/Jetson/GPIO/gpio_pin_data.py): J6 GPIO pins and Linux GPIO numbers.
- [NVIDIA: Jetson Nano Developer Kit User Guide (4GB kit)](https://developer.download.nvidia.com/embedded/L4T/r32-3-1_Release_v1.0/Jetson_Nano_Developer_Kit_User_Guide.pdf): which 40-pin header pins default to I2C and UART.
- [JetsonHacks: Jetson Nano 2GB J6 pinout](https://jetsonhacks.com/nvidia-jetson-nano-2gb-j6-gpio-header-pinout/): J6 power, ground, I2C and UART pins, which NVIDIA's 2GB guide does not list by number. Not an NVIDIA source. Its GPIO numbers for pins 27 and 28 repeat those of pins 22 and 23, so they are left out here.
- [NVIDIA forum: UART2 on the 2GB kit](https://forums.developer.nvidia.com/t/jetson-nano2gb-uart2-doesnt-work/169890): J12 serial console.
