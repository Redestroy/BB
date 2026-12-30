# Sound

BB treats sound as MRS does any other measurement. A microphone is a sensor, its sound arrives as views, and view processors turn it into world fields.

```
microphone node  --V_AUD views-->  AudioStore  the last 30 s of sound
(or a file)                        Speech      world fields audio.*
```

[`listen`](../voice/README.md) turns the recent sound into commands.

## Microphones

BB listens to the first USB microphone that it finds. After plugging one in, run `scan`. Then `microphone` shows what BB hears:

```sh
bb run microphone
microphone  hw:2,0  -62 dB, no speech
```

- **Too quiet?** Linux may have turned the microphone down. `volume = 100` in `audio.local.conf` turns it all the way up. Speech should reach about -30 dB, and has to be 12 dB louder than the room.
- **It listens all the time**, but the sound only stays in memory for 30 seconds. It leaves BB only after a [cue](../voice/README.md#where-the-sound-goes). `use = none` turns the microphone off.
- **One program at a time:** while BB listens, no other program can record from this microphone. "Device or resource busy" means that another one does.
- The sound comes from `arecord`, in the package `alsa-utils`.

The **virtual microphone** hears a file, so everything behind the microphone can be tried without one. A real one is ignored meanwhile:

```sh
bb run hear assets/voice/hello.wav
> speech from 0.4 s to 2.1 s
```

The file plays at normal speed, and Ctrl-C stops it. It has to be an uncompressed wav file with 16, 24 or 32 bits. Several channels are mixed into one.

## World fields

| Field | Meaning |
| --- | --- |
| `audio.level` | Loudness in dB, where 0 is the loudest there can be |
| `audio.speech` | Whether someone speaks. Short pauses count as speech |
| `audio.speech_start` | When that began, in seconds since the agent started |
| `audio.speech_end` | When the last speech ended |

Speech is told from the noise of the room only by its loudness, so music or a door that slams for long enough counts too.

A task can wait until someone speaks:

```
T: T_A ear.1 1 0 C_1 C_2 A_1/
C_1: C_? ?_1/
?_1: audio.speech T/
C_2: C_N/
A_1: A_RUN "show 'I hear you'"/
```

[`audio.cue`](../voice/README.md#from-a-cue-to-a-command) says that BB should listen.

## Settings

In [`audio.conf`](../config/audio.conf). Your own go in `audio.local.conf`, which wins. They are read when the agent starts.

| Setting | Meaning |
| --- | --- |
| `[microphone]` `use` | `auto` for the first microphone that is connected, the name of one in the `tree`, or `none` |
| `rate` | Samples a second. Linux converts when the microphone cannot do it itself |
| `volume` | How far the microphone is turned up, from 0 to 100. Left out: BB does not change it |
| `[store]` `seconds` | How much sound BB remembers, from 5 to 300. It stays in memory and is never written to the SD card |
| `[speech]` `above` | How many dB louder than the room speech has to be |
| `quietest` | Below this many dB, nothing is speech |
| `silence` | Seconds without speech that end it |

## In code

- **Recent sound:** `RecentAudio(agent.Head()).Between(from, to)` in [`Audio.h`](include/bb/Audio.h) gives the sound between two times, such as `audio.speech_start` and `audio.speech_end`.
- **Another algorithm** for the raw sound is one more view processor that subscribes to `V_AUD`. A module adds it with `HeadNode::AddProcessor`. [`Processors.h`](Processors.h) has the two that are there.
- **Another microphone** is a class derived from `MicrophoneNode`. Nothing behind it changes. [`AlsaMicrophone.h`](AlsaMicrophone.h) is the one for USB. Only one may give sound at a time, because the store mixes nothing.
- **Why the sound is not a world field:** MRS fields hold single values. So the views carry the sound, and the store keeps it beside the world model.

`V_AUD` is not in MRS. Its first value is the number of samples a second, and the rest are the samples.
