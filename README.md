# BB

BB is the repository containing the code and documentation for the BB "brain in a jar" robot.

## Overview

BB is a head node without a body of its own. It is based on a Jetson Nano, is externally powered, and connects to a robot body over a standard interface such as USB or CAN. It acts as a bridge between different robot platforms and Overseer servers, and gives more basic platforms the capabilities of an edge device.

- **Head node (this repository):** the Jetson Nano and the hardware and software around it.
- **Robot body:** any platform that connects to BB over a supported interface.
- **Overseer:** a supervisor server for physical robots, developed as a separate project.

BB is intended to use the MRS library and generally follow its paradigm, departing from it where needed.

## Repository structure

| Folder | Contents |
| --- | --- |
| [`hardware/`](hardware/) | CAD files and electronics |
| [`software/`](software/) | Binaries, with subfolders added as the software structure develops |

## Status

BB is in early development. There are no implementations yet, and documentation will be added as parts are implemented.

## License

BB is released under the [MIT License](LICENSE).
