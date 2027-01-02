# BB software

The BB agent: a background process that takes commands and runs them. It is written in C++17 on top of [`libmrs`](https://github.com/Redestroy/MRS/tree/spatial-3d/MRSlib/libmrs), and is the MRS head node of the robot.

`bb run help` lists the commands; the [task commands](agent/tasks/README.md) and the [display](display/README.md) have pages of their own, and so do [commands over the network](network/README.md) and [commands and questions in plain words](llm/README.md) and [by voice](voice/README.md), and [what BB is aware of](world/README.md).

## Build and run

You need GCC 11 or newer, CMake 3.20 or newer and an internet connection for the first build. The command `api` and its tests also need `curl` 7.55 or newer, the package `curl` on Ubuntu. A microphone needs the package `alsa-utils`, and so does the command `play` for wav files; for mp3 files it needs `mpg123`.

```sh
software/tools/build.sh          # builds into software/build and runs the tests
software/build/bin/bb-agent      # the agent; keep it running
software/build/bin/bb run help   # in another terminal, as the same user
software/build/bin/bb-display    # the face, on a text console of the monitor
```

- `build.sh` uses at most 2 cores, because the Jetson Nano 2GB runs out of memory with more. Set `BB_JOBS` to change it.
- MRS is not part of this repository, and is not changed there. BB's build adds one action to it, `A_RUN`. The build downloads the files it needs, about 1 MB, from the commit in [`cmake/mrs-files.txt`](cmake/mrs-files.txt) and checks each one. To use a local copy instead, pass `-DBB_MRS_DIR=/path/to/MRSlib/libmrs`. To move to another commit, use `tools/update-mrs.sh`.
- `cmake --install build --prefix FOLDER` collects what BB needs to run: `bin/bb`, `bin/bb-agent`, `bin/bb-display`, `bin/bb-network`, `bin/bb-llm`, `share/bb/`, `share/bb-autostart/`, `share/bb-network/` and `share/bb-voice/`.
- The network part needs Mbed TLS and cpp-httplib. The build downloads fixed versions (6 MB) and checks them, and nlohmann/json (1 MB) for the language models. Pictures need libjpeg-turbo (3 MB), which it downloads the same way.
- To start BB when the Jetson powers on, see [`autostart/`](autostart/README.md).

## Folders

| Folder | Contents |
| --- | --- |
| [`agent/`](agent/) | The agent. `src/` is its core, `commands/`, `tasks/`, `face/` and `llm/` hold modules |
| [`devices/`](devices/) | The module for the port scan and the MRS device tree |
| [`audio/`](audio/README.md) | The module for sound: microphones, the recent sound, and telling when someone speaks |
| [`camera/`](camera/README.md) | The module for pictures: cameras, the recent pictures, photos, light and motion |
| [`client/`](client/) | `bb`, and the library that talks to the agent. Does not need MRS |
| [`display/`](display/) | The [display program](display/README.md): BB's face, and drawing on screens |
| [`network/`](network/README.md) | The program that takes commands and tasks from the local network |
| [`llm/`](llm/README.md) | The program that asks a language model or a speech service, for `do`, `ask` and `listen` |
| [`voice/`](voice/README.md) | The module for commands by voice, and the speech server for your own computer |
| [`world/`](world/README.md) | The module that shows what BB is aware of: sensors, view processors and world fields, and the devices that it can use |
| [`config/`](config/) | What the agent reads when it runs |
| [`autostart/`](autostart/README.md) | Starting the agent and the display at power-on |
| [`tests/`](tests/) | Tests |
| [`tools/`](tools/) | Build scripts |

## How it works

```
bb run, display, bb-network
                 --local socket-->  SocketServer -> CommandRunner -> Command
                                                         ^             |
                                    task steps ----------+             v
                                                          modules, HeadNode (MRS), Status
```

The agent has one thread, which goes round about 20 times a second. Each round it ticks the MRS robot controller, then the running commands, then every module. Nothing needs a lock, and nothing may block. Work that takes long is a job: usually another program, started with `StartProcess`.

Commands come in only through a local socket that the agent's own user can open. The agent has no network port: [`bb-network`](network/README.md) is a program of its own, which checks each request and passes it on through that socket.

## Interfaces

Each header explains its own part. These are the ones that parts of BB share:

| Header | What it is for |
| --- | --- |
| [`Command.h`](agent/include/bb/Command.h) | What a command is, its result, and jobs for commands that take time |
| [`Module.h`](agent/include/bb/Module.h) | A part of the agent: where it adds commands and does its work |
| [`Agent.h`](agent/include/bb/Agent.h) | What a module can reach: commands, the runner, the head node, the status, config files |
| [`HeadNode.h`](agent/include/bb/HeadNode.h) | The MRS robot and its controller, and how to replace the device tree |
| [`Devices.h`](devices/include/bb/Devices.h) | The display and speaker nodes, and how to find one |
| [`SensorState.h`](agent/include/bb/SensorState.h) | What a sensor says about itself: why it gives nothing |
| [`DeviceState.h`](agent/include/bb/DeviceState.h) | What an actuator, a storage or a communication device says about itself |
| [`Audio.h`](audio/include/bb/Audio.h) | Sound as MRS views, the microphone node, and the recent sound |
| [`Camera.h`](camera/include/bb/Camera.h) | Pictures as MRS views, the camera node, and the recent pictures |
| [`Jpeg.h`](camera/include/bb/Jpeg.h) | Reading JPEG pictures; the display uses it too |
| [`Picture.h`](client/include/bb/Picture.h) | How a picture goes from the agent to a display |
| [`TaskSelector.h`](agent/tasks/TaskSelector.h) | How the next task is chosen ([task commands](agent/tasks/README.md)) |
| [`Process.h`](agent/include/bb/Process.h) | Running another program as a job |
| [`TaskCommands.h`](agent/include/bb/TaskCommands.h) | Commands as steps of tasks ([how to write them](agent/tasks/README.md#bb-commands-in-tasks)) |
| [`CommandRunner.h`](agent/include/bb/CommandRunner.h) | Running a command line from inside the agent |
| [`Status.h`](client/include/bb/Status.h) | Everything a display shows, and which module writes which field |
| [`Awareness.h`](client/include/bb/Awareness.h) | What the [pages](world/README.md#on-the-display) of the display show |
| [`Client.h`](client/include/bb/Client.h) | Talking to the agent from another program |
| [`KeyFile.h`](client/include/bb/KeyFile.h) | Reading a file with a service's key |
| [`Protocol.h`](client/include/bb/Protocol.h) | The text that goes over the socket |

### The device tree

At startup, and with `scan`, BB looks at the USB, HDMI, camera and network ports and builds an MRS device tree of what it finds. `tree` shows it, for example:

```
bb
  jetson
    commands            (virtual)
    virtual_microphone  (virtual)
    virtual_camera      (virtual)
    disk                (virtual)
    memory              (virtual)
    display             J4 HDMI, 1920x1080, default (virtual)
    hub                 HUB USB 1-3, USB 2.0 Hub (virtual)
  external
    device              J9 USB 1-2, USB Headset
      microphone        J9 USB 1-2, hw:1,0
      speaker           J9 USB 1-2, hw:1,0
    keyboard            J10-lower USB 1-3.1, USB Keyboard
    network             J3 NET, eth0
```

- **Inside or outside:** [`config/ports.txt`](config/ports.txt) lists the ports. Parts on internal ports go under `jetson` as virtual nodes, because they are fixed in the design. Everything else goes under `external`. The display on an internal HDMI port stays in the tree when it is not connected.
- **`commands`** is not hardware. It takes the BB commands in tasks, as an MRS actuator.
- **`virtual_microphone`** and **`virtual_camera`** are not hardware either. They [hear](audio/README.md) and [see](camera/README.md) files.
- **`disk`** and **`memory`** are where BB can [store](world/README.md#storage) things.
- **[Cameras on the network](camera/README.md#a-camera-on-the-network)** come from `camera.local.conf`, because no port scan finds them. A module adds such a sensor with `HeadNode::AddNetworkSensor`.
- **During a task:** the tree cannot change, so `scan` reports what changed and the tree follows when no task is active.
- **Default speaker:** every speaker is an actuator. The one marked `default` is the one ALSA uses. A default that is only set in PulseAudio is not seen.
- **Unknown devices** are listed with their USB number. Serial numbers are never read.
- **For commands:** [`Devices.h`](devices/include/bb/Devices.h) has the display and speaker nodes and `FindDevice`.
- **Without the hardware:** set `BB_SCAN_ROOT` to a folder with a made-up `/sys` and `/proc`, as [`test_devices.cpp`](tests/test_devices.cpp) does.

To recognise another kind of device, extend `Scan.cpp`, and `Tree.cpp` if it needs a new node type.

### Adding a command

Add it in the `Setup` of the module it belongs to. It then shows up in `help` and works from every input:

```cpp
void Setup(Agent& agent) override {
	agent.Commands().Add({"greet", "NAME", "says hello", [](const Call& call) -> Outcome {
		if (call.args.size() != 1) return Result::Error("usage: greet NAME");
		call.print("hello " + call.args[0]);
		return Result::Ok();
	}});
}
```

A command that runs a program returns `StartProcess({{"aplay", file}})` instead of a result. `bb run` then waits for it, prints its output and gets its result. Ctrl-C stops it.

A name can have several words, such as `task load`. A command that tasks may use too has `in_tasks` set.

### Where new work goes

Each part has its own folder with its own `CMakeLists.txt`, so that parts can be built side by side without editing the same files.

| Part | Files | Writes |
| --- | --- | --- |
| Device tree: `tree`, `scan` | `devices/`, `tests/test_devices.cpp` | `Status::devices`, the tree through `HeadNode::Rebuild` |
| Tasks: `task ...`, `behaviour ...` | `agent/tasks/`, `tests/test_tasks.cpp`, `tests/test_behaviours.cpp` | `Status::task`, the tasks on `HeadNode::Controller`, `HeadNode::SetLibrary` |
| Commands: `show`, `play`, `exec`, `api` | `agent/commands/BasicModule.cpp`, `tests/test_basic.cpp`; settings in [`config/commands.conf`](config/README.md) | Nothing: `show` uses the display node |
| Sound: `hear`, `microphone` | `audio/`, `tests/test_audio.cpp`; settings in [`config/audio.conf`](audio/README.md#settings) | The world fields `audio.*` |
| Pictures: `see`, `camera`, `look`, `photo`, `investigate`, `warn` | `camera/`, `tests/test_camera.cpp`; settings in [`config/camera.conf`](camera/README.md#settings) | The world fields `camera.*` and `seen.*`, `Status::looks` and `warnings`, the photos folder |
| Plain words: `do`, `yes`, `ask`, `llm ...` | `agent/llm/`, `llm/`, `tests/test_llm.cpp`; settings in [`config/llm.conf`](config/README.md#llmconf) | Nothing |
| Voice: `listen` | `voice/`, `tests/test_voice.cpp`; settings in [`config/voice.conf`](config/README.md#voiceconf) | The world field `audio.cue`; the subtitle through the display node |
| Awareness: `sensors`, `processors`, `world` | `world/`, `tests/test_world.cpp`; programs in [`config/world.conf`](world/README.md#draw-it-with-a-program) | `Status::looks` |
| Devices: `actuators`, `storage`, `communication` | `world/HardwareModule.cpp`, `tests/test_hardware.cpp` | Nothing |
| What the face needs: `emote` and the machine's temperature and memory | `agent/face/`, `tests/test_face.cpp` | `Status::metrics`, `Status::face` |
| Commands over the network | `network/`, `tests/test_network.cpp` | Nothing: it is a client |
| Display | `display/`, `tests/test_display.cpp`; settings in `config/display.conf` and `config/face.txt` | Nothing: it is a client |

A test program gets one line in the `CMakeLists.txt` of the part it tests, for example `bb_add_test(test_tasks test_tasks.cpp bb_modules)`.

Notes for these parts:

- **Task selection:** the MRS robot controller runs its list in the order it was given. To choose with another algorithm, keep the waiting tasks in the task module and hand the controller one at a time. `Status::task.selection` names the algorithm.
- **Display:** `Status` holds data, not layout, so a text display and a graphical one can use the same record.
- **Paths:** a relative path in a command starts at the config folder, not where `bb run` was typed; one that starts with `assets/`, at the [assets folder](network/README.md#send-files), and one that starts with `photos/`, at the [photos folder](camera/README.md#look-and-photo). Use `Agent::Path`.
- **Same user:** the agent and `bb run` must run as the same user, or as root with `BB_SOCKET` set to the agent's socket.
