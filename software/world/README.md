# What BB is aware of

Three commands follow what BB knows from the device to the field that a task can use. They only read, so they also work with a key for the network that may not control BB.

```
sensors  --views-->  processors  --fields-->  world  -->  tasks, warn
```

## On the display

Each of the three commands also opens a page on [BB's display](../display/README.md), which goes on being updated while it is open. Page Up and Page Down choose a line, and Enter opens it. Esc goes back one page, and End goes straight to the face.

Orange marks what is wrong: a sensor that fails, or a field that is too old. Beside each field is its last minute, as a line for a number and as a bar for yes and no. `sensors NAME`, `processors NAME` and `world FIELD` open the page of one.

The page of a sensor shows its newest view, twice a second:

- **A camera:** the picture.
- **A microphone:** how loud the last 10 seconds were, with a bar below where BB heard speech. The height is in decibels, so that a quiet voice can be seen too: nothing is -72 dB or less, and the full height is as loud as the microphone can tell.
- **Any other sensor:** its numbers with their names and last minute.

The page of a field shows its last minute: a number as a line, with the limits of active [warnings](../camera/README.md#watch-and-warn) in orange; yes or no as a bar; and words as a list with their times. Below it are the conditions to copy.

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

## In code

- **A display** gets the same as data from `sensors raw`, `processors raw` and `world raw`, which [`Awareness.h`](../client/include/bb/Awareness.h) reads.
- **A sensor** can say why it gives nothing with [`SensorState.h`](../agent/include/bb/SensorState.h). It should put its name into `View::source`; without that, BB can only tell its views when no other sensor gives the same kind.
- **[`Records.h`](Records.h)** keeps what MRS does not: how regular the views are, and the past of fields without a number. It knows nothing about BB, so that it can move to MRS.
- **`HeadNode::Processors`** lists the processors, also those that MRS leaves out.
