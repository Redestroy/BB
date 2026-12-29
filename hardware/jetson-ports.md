# Jetson port and pin usage

This file tracks which ports and pins of BB's Jetson are in use. The board is the **Jetson Nano 2GB Developer Kit** (carrier board P3542). The 4GB kit has different connectors, so do not use its layout here.

When something is connected, change the status of the port or pin and fill in "Used by". For HDMI, camera and USB ports, also change [`software/config/ports.txt`](../software/config/ports.txt), which BB's port scan reads.

## Status meanings

| Status | Meaning |
| --- | --- |
| **Internal** | Used by a part of BB itself, inside its own build, such as the display. |
| **External** | Leads out of BB, such as to the robot body, a power supply or a network. |
| **Unused** | Nothing is assigned to it. |

## Still open

- **Robot body status and command port:** planned for "J11", but on this board J11 is a set of holes for power and reset buttons. This file assumes J13, the Micro-USB connector, until that is confirmed. On J13 the Jetson acts as the USB device, so the body must be the USB host. A scan of the Jetson's own USB ports cannot see the body there, so the body has to send its device tree itself.
- **Bluetooth adapter:** J9 is for the robot and may take the adapter later, but it has one socket. Using both at once needs a USB hub, or the adapter in the free socket of J10.
- **Power for the internal display:** its own 5 V feed, routed separately. See [internal display](#internal-display-hdmi-on-j4).
- **External power supply:** J2 (USB-C), or the 5 V pins of J6 (2 and 4). Never both at once.
- **Power and ground pins** for the UART, PWM and microphone connectors.
- **Battery level (later):** the Jetson has no analog input, so a GPIO pin can only show a low-battery signal as on or off. Reading a level needs a battery gauge or analog converter, for example on I2C (pins 3 and 5).

## Connectors

| Ref | Connector | Notes | Status | Used by |
| --- | --- | --- | --- | --- |
| J1 | SO-DIMM socket | Holds the Jetson module, pre-assembled | Internal | Jetson module |
| - | microSD slot | Push-push slot | Internal | System card |
| J2 | USB-C, power only | 5 V, 3 A supply | Unused | |
| J3 | Ethernet (RJ45) | Gigabit | External | Network |
| J4 | HDMI | Only video output connector on the board | Internal | [3.2 inch display](#internal-display-hdmi-on-j4). Not wired yet |
| J5 | Camera connector | MIPI CSI-2 input. Cannot drive a display | Unused | |
| J6 | 40-pin header | See [pin table](#40-pin-header-j6) | Per pin | |
| J7 | 4-pin fan header | 5 V fans only. Not fitted on some units. See [pin table](#fan-header-j7) | Unused | |
| J8 | Coin-cell socket | Optional | Unused | |
| - | USB hub | On the board, between the Jetson module and J10. Linux: `1-3` | Internal | J10 |
| J9 | USB 3.0 Type-A | Linux: `1-2`, and `2-1` for USB 3 devices. Host. Limited to 1 A. NVIDIA recommends it for a Wi-Fi or Bluetooth adapter | External | Robot, fast communication. Bluetooth adapter possible later |
| J10 (upper) | USB 2.0 Type-A | Linux: `1-3.2`. Host only | External | Keyboard, or nothing connected |
| J10 (lower) | USB 2.0 Type-A | Linux: `1-3.1`. Host only | External | Keyboard, or nothing connected |
| J11 | 8-pin button header | Optional alternative to J12. See [pin table](#optional-button-header-j11) | Unused | |
| J12 | 12-pin button header | See [pin table](#button-header-j12) | Per pin | |
| J13 | Micro-USB 2.0 | Device mode and recovery mode. Cannot power the board | External | Robot body status and commands ([assumed](#still-open)) |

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
| 4 | 5 V | Power | - | External | External SPI: 5 V supply (VCC) |
| 5 | I2C1_SCL | I2C | 74 | Unused | |
| 6 | GND | Ground | - | Unused | |
| 7 | GPIO09 (audio clock) | GPIO | 216 | Unused | |
| 8 | UART1_TX | UART | 48 | External | External UART transmit |
| 9 | GND | Ground | - | Unused | |
| 10 | UART1_RX | UART | 49 | External | External UART receive |
| 11 | UART1_RTS | GPIO | 50 | Unused | |
| 12 | I2S0_SCLK | GPIO | 79 | External | External microphone clock (I2S) |
| 13 | SPI1_SCK | GPIO | 14 | Internal | Internal SPI: clock |
| 14 | GND | Ground | - | Unused | |
| 15 | GPIO12 | GPIO | 194 | Unused | |
| 16 | SPI1_CS1 | GPIO | 232 | Internal | Internal SPI: second chip select |
| 17 | 3.3 V | Power | - | External | External SPI: 3.3 V for the backlight (LED) |
| 18 | SPI1_CS0 | GPIO | 15 | Internal | Internal SPI: chip select |
| 19 | SPI0_MOSI | GPIO | 16 | External | External SPI: data to the display (MOSI) |
| 20 | GND | Ground | - | Unused | |
| 21 | SPI0_MISO | GPIO | 17 | External | External SPI: data from the display (MISO) |
| 22 | SPI1_MISO | GPIO | 13 | Internal | Internal SPI: data in (MISO) |
| 23 | SPI0_SCK | GPIO | 18 | External | External SPI: clock (SCK) |
| 24 | SPI0_CS0 | GPIO | 19 | External | External SPI: chip select (CS) |
| 25 | GND | Ground | - | External | External SPI: ground |
| 26 | SPI0_CS1 | GPIO | 20 | External | External SPI: second chip select, such as for the SD card slot |
| 27 | I2C0_SDA | I2C | - | Unused | |
| 28 | I2C0_SCL | I2C | - | Unused | |
| 29 | GPIO01 | GPIO | 149 | External | External SPI: data/command (DC) |
| 30 | GND | Ground | - | Unused | |
| 31 | GPIO11 | GPIO | 200 | External | External SPI: reset |
| 32 | GPIO07 (PWM) | GPIO | 168 | External | External PWM |
| 33 | GPIO13 (PWM) | GPIO | 38 | External | External PWM |
| 34 | GND | Ground | - | Unused | |
| 35 | I2S0_FS | GPIO | 76 | External | External microphone frame select (I2S) |
| 36 | UART1_CTS | GPIO | 51 | Unused | |
| 37 | SPI1_MOSI | GPIO | 12 | Internal | Internal SPI: data out (MOSI) |
| 38 | I2S0_DIN | GPIO | 77 | External | External microphone data (I2S) |
| 39 | GND | Ground | - | Unused | |
| 40 | I2S0_DOUT | GPIO | 78 | Unused | |

Pins 8 and 10 are `/dev/ttyTHS1` in Linux. The pins marked "External SPI" are reserved for the [external SPI interface](#external-spi-interface-j6) and are not wired yet.

- **Internal SPI** (pins 13, 16, 18, 22 and 37) has nothing on it yet. A CAN to SPI module may be added later. Such modules usually also need a GPIO pin for their interrupt signal. Pins 7, 11, 15 and 36 are free. Its signals must be 3.3 V.
- **Microphone:** it must be a digital I2S one. Pin 40 is the I2S output, which a microphone does not need. It stays unused, but switches to I2S together with the other three.
- **UART:** only transmit and receive are assigned. The flow control pins (11 and 36) stay unused.
- **Shared pins:** none of these roles share a pin.

## Button header (J12)

| Pin | Signal | Level | Status | Used by |
| --- | --- | --- | --- | --- |
| 1 | Power LED - | 5 V | Unused | |
| 2 | Power LED + | 5 V | Unused | |
| 3 | UART2_RXD (receive) | 3.3 V | External | Debug port: receive |
| 4 | UART2_TXD (transmit) | 3.3 V | External | Debug port: transmit |
| 5 | Latch set | 5 V | Unused | |
| 6 | Latch set button | 5 V | Unused | |
| 7 | GND | - | External | Debug port: ground |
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

## Displays

NVIDIA's guide lists no DisplayPort or DSI display connector on this board. The internal display uses HDMI, and a second display can be connected to the external SPI interface.

### Internal display (HDMI on J4)

The screen is the [Waveshare 3.2inch HDMI LCD (H)](https://www.waveshare.com/product/raspberry-pi/displays/lcd-oled/3.2inch-hdmi-lcd-h.htm): 480 x 800, portrait, no touch.

- **Power:** a separate 5 V feed to its "Only Power" port, sharing its ground with the Jetson. No USB port of the Jetson is needed.
- **Without a separate feed:** JB ran it on a Raspberry Pi with no separate USB connection. Whether J4 alone can power it on this board is not known, so try that before leaving the feed out.
- **Current:** Waveshare publishes no figure. Measure it before sizing the supply.
- **Picture:** the screen has not been tried on this board. Test it before fixing it in place, because the Jetson only outputs modes that the screen reports, and 480 x 800 is an unusual one.

### External SPI interface (J6)

Meant for a second display, such as the [Elecrow 3.5 inch, 480 x 320, ILI9488](https://www.elecrow.com/3-5inch-480x320-mcu-spi-serial-tft-lcd-module-display.html) (SKU DIS03501R, no touch). It takes 3.3 V to 5 V supply and 3.3 V signals, which matches J6.

| Display pin | J6 pin | Notes |
| --- | --- | --- |
| VCC | 4 (5 V) | |
| GND | 25 | |
| CS | 24 | |
| RESET | 31 | |
| DC/RS | 29 | |
| MOSI | 19 | |
| SCK | 23 | |
| LED | 17 (3.3 V) | Backlight always on. Do not drive it straight from a GPIO pin, which is too weak. To dim it, use a transistor and a PWM pin, which takes one of the two external ones (32 or 33) |
| MISO | 21 | Only for reading from the display or its SD card |
| SD card CS | 26 | Only for the SD card slot |

- **Check the pin names on the module.** Elecrow gives them only in a picture. The names here come from similar Elecrow 3.5 inch modules.
- **Current:** Elecrow lists it as "TBD". Similar modules are listed at about 90 to 95 mA.
- **Cable:** the level shifters behind J6 are weak and made for short connections. Since this interface leads out of BB, keep the cable short, or put a buffer such as SN74LVC1G34 on each output, close to J6.
- **Setup:** switch the pins to SPI with Jetson-IO. It calls this port **SPI1**, while this file calls it SPI0, as the signal names do. Some users report that Jetson-IO fails on JetPack 4.6, which this board runs, so try it before wiring the connector.

## Sources

- [NVIDIA: Jetson Nano 2GB Developer Kit User Guide](https://developer.nvidia.com/embedded/learn/jetson-nano-2gb-devkit-user-guide): connectors, J7, J11 and J12 pins, power and signal levels.
- [NVIDIA: Jetson.GPIO pin data](https://github.com/NVIDIA/jetson-gpio/blob/master/lib/python/Jetson/GPIO/gpio_pin_data.py): J6 GPIO pins and Linux GPIO numbers.
- [NVIDIA: Jetson Nano Developer Kit User Guide (4GB kit)](https://developer.download.nvidia.com/embedded/L4T/r32-3-1_Release_v1.0/Jetson_Nano_Developer_Kit_User_Guide.pdf): which 40-pin header pins default to I2C and UART.
- [JetsonHacks: Jetson Nano 2GB J6 pinout](https://jetsonhacks.com/nvidia-jetson-nano-2gb-j6-gpio-header-pinout/): J6 power, ground, I2C and UART pins, which NVIDIA's 2GB guide does not list by number. Not an NVIDIA source. Its GPIO numbers for pins 27 and 28 repeat those of pins 22 and 23, so they are left out here.
- [NVIDIA forum: UART2 on the 2GB kit](https://forums.developer.nvidia.com/t/jetson-nano2gb-uart2-doesnt-work/169890): J12 serial console.
- [Waveshare wiki: 3.2inch HDMI LCD (H)](https://www.waveshare.com/wiki/3.2inch_HDMI_LCD_(H)): resolution, ports and use with a Jetson Nano.
- [Elecrow wiki: 3.5 inch SPI display](https://www.elecrow.com/wiki/35inch-480x320-mcu-spi-serial-tft-lcd-module-display.html): supply and signal levels.
- [Elecrow: MSP3520 manual](https://manuals.plus/elecrow/msp3520-3-5inch-spi-module-manual) and [DLS30035B specification](https://www.elecrow.com/download/product/DLS30035B/3.5inch_SPI_Module_Specification.pdf): pin names and current of similar modules.
- [TI forum: TXB0108 on Jetson SPI ports](https://e2e.ti.com/support/logic-group/logic/f/logic-forum/990189/txb0108-txb0108-on-nvidia-jetson-spi-ports): limits of the level shifters and the buffer.
- [NVIDIA forum: HDMI display with unusual modes](https://forums.developer.nvidia.com/t/override-edid-data-to-connect-to-hdmi-display/76905): the Jetson only outputs modes that the display reports.
- [JetsonHacks: SPI with Jetson-IO](https://jetsonhacks.com/2020/05/04/spi-on-jetson-using-jetson-io/): name of the SPI port, setup and reported problems.
