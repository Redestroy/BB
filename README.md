# BB

BB is the repository containing the code and documentation for the BB "brain in a jar" robot.

## Overview

BB is a head node without a body of its own. It is based on a Jetson Nano, is externally powered, and connects to a robot body over a standard interface such as USB or CAN. It acts as a bridge between different robot platforms and Overseer servers, and gives more basic platforms the capabilities of an edge device.

- **Head node (this repository):** the Jetson Nano and the hardware and software around it.
- **Robot body:** any platform that connects to BB over a supported interface.
- **Overseer:** a supervisor server for physical robots, developed as a separate project.

## MRS library

BB is intended to use [MRS](https://github.com/Redestroy/MRS/tree/spatial-3d), a C++ library for multi-robot systems, and generally follow its paradigm, departing from it where needed. The current library is [`libmrs`](https://github.com/Redestroy/MRS/tree/spatial-3d/MRSlib/libmrs) on the `spatial-3d` branch.

In MRS, a robot is a tree of devices with a head node at its root. Devices reach the hardware through typed ports and declare what they can do. The head node runs the robot controller, which carries out tasks using those capabilities. Robots exchange tasks and state as text messages, and each robot can choose its own tasks from a shared pool.

BB is meant to fill the head node role for the robot body it is connected to.

## Repository structure

| Folder | Contents |
| --- | --- |
| [`hardware/`](hardware/) | CAD files and electronics |
| [`software/`](software/) | The BB agent, its command line, and how to build them |

## Status

BB is in early development. The [agent](software/) runs commands and MRS tasks, and shows the devices connected to it. The [display program](software/display/) gives it a face, and devices on the local network can [send it commands](software/network/). Documentation is added as parts are implemented.

## License

BB is released under the [MIT License](LICENSE).
