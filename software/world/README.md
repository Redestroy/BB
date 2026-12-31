# What BB is aware of

Three commands follow what BB knows from the device to the field that a task can use. They only read, so they also work with a key for the network that may not control BB.

```
sensors  --views-->  processors  --fields-->  world  -->  tasks, warn
```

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

What each view processor reads, when it last got a view, how long it takes for one on average, and what it writes. MRS does not tell the times of its own processors. Those that wait have nothing to read: they show what BB could know with another sensor.

## World

```sh
bb run world               # every field: value, age, and who writes it
bb run world camera        # those that start with camera
bb run world camera.light  # one field
> value        25 %, 0.1 s ago
> old          after 3 s
> from         Scene, reads V_IMG
> last minute  24.1 to 67.3 %, 300 values
> in a task    C_m camera.light lt 25.2 0
> in warn      camera.light < 25.2
```

- **`old`:** tasks and `warn` do not use the value of such a field any more.
- **`not known yet`:** a processor can write the field, and has not done it.
- **`in a task`, `in warn`:** a condition to copy. Put your own number in it, and `gt` or `>` for more than.
- **The past** starts again when `scan` finds a change, because the world is then a new one.

## In code

- **A sensor** can say why it gives nothing with [`SensorState.h`](../agent/include/bb/SensorState.h). It should put its name into `View::source`; without that, BB can only tell its views when no other sensor gives the same kind.
- **[`Records.h`](Records.h)** keeps what MRS does not: how regular the views are, and the past of fields without a number. It knows nothing about BB, so that it can move to MRS.
- **`HeadNode::Processors`** lists the processors, also those that MRS leaves out.
