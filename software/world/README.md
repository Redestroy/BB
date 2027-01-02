# What BB is aware of

Three commands follow what BB knows from the device to the field that a task can use. They only read, so they also work with a key for the network that may not control BB. Programs can [draw it](#draw-it-with-a-program) too.

Three more list the devices that BB can use: [`actuators`](#actuators), [`storage`](#storage) and [`communication`](#communication). They have pages in the same way.

```
sensors  --views-->  processors  --fields-->  world  -->  tasks, warn
```

## On the display

Each of these commands also opens a page on [BB's display](../display/README.md), which goes on being updated while it is open. Page Up and Page Down choose a line, and Enter opens it. Esc goes back one page, and End goes straight to the face.

Orange marks what is wrong: a sensor that fails, or a field that is too old. Beside each field is its last minute, as a line for a number and as a bar for yes and no. `sensors NAME`, `processors NAME` and `world FIELD` open the page of one.

The page of a sensor shows its newest view, twice a second:

- **A camera:** the picture.
- **A microphone:** how loud the last 10 seconds were, with a bar below where BB heard speech. The height is in decibels, so that a quiet voice can be seen too: nothing is -72 dB or less, and the full height is as loud as the microphone can tell.
- **Any other sensor:** its numbers with their names and last minute.

The page of a field shows its last minute: a number as a line, with the limits of active [warnings](../camera/README.md#watch-and-warn) in orange; yes or no as a bar; and words as a list with their times. Below it are the conditions to copy.

`--with PROGRAM` [draws it in another way](#draw-it-with-a-program).

Pictures and sound do not leave BB this way: `sensors raw NAME` leaves them out for a command from the network.

## Sensors

```sh
bb run sensors             # every sensor in the device tree
> virtual_microphone  waits  V_AUD  -      never      hears the files of 'hear'
> virtual_camera      waits  V_IMG  -      never      sees the files of 'see'
> camera              works  V_IMG  5.0/s  0.1 s ago
> robot_camera        fails  V_IMG  -      12 s ago   late: it gave views regularly, and has stopped
bb run sensors camera      # its port, newest view, the processors that read it, and its fields
```

The columns are the name, whether it works, the [views](https://github.com/Redestroy/MRS/blob/spatial-3d/MRS_Projects/Spatial3D/spec/05_Worldview.md#6-views) that it gives, how many a second, and when the last one came.

| State | Meaning |
| --- | --- |
| `works` | It gives views |
| `waits` | It gives none, and that is right: it is not used, or needs a command such as `see` |
| `fails` | It should give views and does not, or they cannot be right |

Beside what a sensor says about itself, BB notices two faults from its views:

- **late:** they came regularly, and none came for 3 seconds, or 5 times the usual time if that is longer. A sensor that gives views only when something happens is never late.
- **stuck:** for 5 seconds every picture was identical, or the sound did not move at all, not even with noise. Other sensors are not judged, because a temperature may well stay the same.

## Processors

```sh
bb run processors
> V_IMG  ->  Scene             0.1 s ago, 4.8 ms  -> camera
> V_BAT  ->  BatteryProcessor  waits              -> battery, battery.low, battery.critical
```

What each view processor reads, when it last got a view, how long it takes for one on average, and what it writes. MRS does not tell the times of its own processors. `processors NAME` tells more about one. Those that wait have nothing to read: they show what BB could know with another sensor.

## World

```sh
bb run world               # every field: value, age, and who writes it
bb run world camera        # those that start with camera
bb run world camera.light  # one field
> value        25 %, 0.1 s ago
> old          after 3 s
> from         Scene, reads V_IMG
> warns        dark: < 10
> last minute  24.1 to 67.3 %, 300 values
> in a task    C_m camera.light lt 25.2 0
> in warn      camera.light < 25.2
```

- **`old`:** tasks and `warn` do not use the value of such a field any more.
- **`not known yet`:** a processor can write the field, and has not done it.
- **`in a task`, `in warn`:** a condition to copy. Put your own number in it, and `gt` or `>` for more than.
- **The past** starts again when `scan` finds a change, because the world is then a new one.

## Actuators

```sh
bb run actuators           # what BB can act with
> commands  ready  robot controller  A_RUN "COMMAND"  api, emote, exec, ...
> display   ready  bb-display        show TEXT        any text, on 1920x1080 pixels
>                                    emote FACE       idle, whistle, listen, ...
> speaker   busy   ALSA              play FILE        mp3, wav; 2 channels, 44100 to 48000 Hz
bb run actuators speaker   # its port, what it does now, and each action with its whole range
```

The columns are the name, the state, the controller, and a line for each action with its range. The state is `ready`, `busy` or `fails`.

- **Actions** are BB commands, such as `play`, and MRS actions, such as `A_PXY`. The display and the speaker have only commands, because MRS has no actions for text and sound.
- **The range** of an MRS action is what its numbers mean, and the limits of the device (`K_A` in MRS).
- **The controller** is what gives the device its orders: another actuator that works through it, such as the flight controller for the motors of a drone; a driver or program; or else `robot controller`, the one of MRS, which does the steps of tasks.
- **`busy`** is known for commands in tasks and for speakers, also when another program plays the sound.

## Storage

```sh
bb run storage             # where BB can store things
> disk     disk    15.5 GB  1.6 GB left  90 % used
> memory   memory  2.1 GB   911 MB left  56 % used
> storage  disk    32.0 GB  -            -          not mounted, so BB cannot use it
bb run storage disk        # also how much the photos and assets take
```

`disk` is the one that Linux runs from, the SD card on the Jetson. `storage` is one on USB, which BB does not mount by itself. A battery of a robot body is in this list too, with its energy. It is orange when less than 5 percent is left.

## Communication

```sh
bb run communication       # what BB can communicate with
> network  works  J3 NET, eth0                 1000 Mbit/s  receives 5.1 KB/s  sends 890 B/s
> serial   waits  J10-upper USB 1-3.2, ttyUSB0  -           -                  -              found, but BB does not use it yet
bb run communication network  # its address, and how much went over it in all
```

These are network, CAN, serial and Bluetooth devices. Network and CAN devices show their traffic, on the display with its last minute. BB does not send MRS messages to other robots over any of them yet. Interfaces without hardware, such as those of a VPN or of Docker, are left out.

## Draw it with a program

`--with` gives the newest data to a program on the Jetson. It gives back text and, if it wants, a picture, which BB shows over the page of the sensor or field. Esc goes back to that page.

```sh
bb run sensors microphone --with spectrum  # which pitches were in the last 10 seconds
> strongest: 440 Hz, about A4
bb run sensors camera --with edges         # a tool of 'investigate'
```

The line `draw` of a sensor or field lists the programs for it.

| Program | For | What it draws | Needs |
| --- | --- | --- | --- |
| `spectrum` | sound | Time from left to right, pitch from bottom to top, and the brighter, the louder. A hum is a level line, and a voice a stack of wavy ones | `python3`, its OpenCV |
| the [tools of `investigate`](../camera/README.md#run-a-photo-through-a-program) | pictures | as for `investigate` | |

Your own go in `config/world.local.conf`, which Git ignores. Both files are read for every command, so a change needs no restart.

```ini
[visualizer trend]
for = values
run = python3 /home/me/trend.py {data} {result}
help = draws where a value is heading
```

| Setting | Meaning |
| --- | --- |
| `for` | What it can draw, one or more of `sound`, `picture` and `values`, with commas between them |
| `run` | The program. `{data}` becomes the file with the data, and `{result}` where it can put a picture, as a `.jpg` file. 784x330 pixels just fit on the page |
| `timeout` | Seconds until it is stopped, 30 if not set |
| `help` | What it does |

| Data | File |
| --- | --- |
| `sound` | `.wav`, one channel of 16-bit samples: up to the last 10 seconds of the microphone, without gaps |
| `picture` | `.jpg`, the newest one of the camera |
| `values` | `.csv`, the last minute of the field, or of all numbers of the sensor. The first line has the names. The first column is the time in seconds, where 0 is now. Yes is 1 and no is 0, with a line for each change, and words are in quotes |

As for `investigate`, no shell is involved, the files are in memory and gone afterwards, and the program runs in the config folder. What it prints is the text. A key for the network that may only watch cannot start one. With one that may control BB, the text goes back over the network, but no picture or sound.

## In code

- **A display** gets the same as data from `sensors raw`, `processors raw`, `world raw`, `actuators raw`, `storage raw` and `communication raw`, which [`Awareness.h`](../client/include/bb/Awareness.h) reads.
- **A sensor** can say why it gives nothing with [`SensorState.h`](../agent/include/bb/SensorState.h). It should put its name into `View::source`; without that, BB can only tell its views when no other sensor gives the same kind.
- **An actuator, a storage or a communication device** can tell more than its MRS capabilities with [`DeviceState.h`](../agent/include/bb/DeviceState.h): actions, controller, what is left, and traffic. Without that, BB shows the capabilities.
- **[`Records.h`](Records.h)** keeps what MRS does not: how regular the views are, and the past of fields without a number. It knows nothing about BB, so that it can move to MRS.
- **`HeadNode::Processors`** lists the processors, also those that MRS leaves out.
