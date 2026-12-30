# Sound

BB treats sound as MRS does any other measurement. A microphone is a sensor, its sound arrives as views, and view processors turn it into world fields.

```
microphone node  --V_AUD views-->  AudioStore  the last 30 s of sound
(or a file)                        Speech      world fields audio.*
```

[`listen`](../voice/README.md) turns the recent sound into commands.

There is no driver for a real microphone yet. The **virtual microphone** hears a file instead, so everything behind it can be tried:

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

In [`audio.conf`](../config/audio.conf). They are read when the agent starts.

| Setting | Meaning |
| --- | --- |
| `[store]` `seconds` | How much sound BB remembers, from 5 to 300. It stays in memory and is never written to the SD card |
| `[speech]` `above` | How many dB louder than the room speech has to be |
| `quietest` | Below this many dB, nothing is speech |
| `silence` | Seconds without speech that end it |

## In code

- **Recent sound:** `RecentAudio(agent.Head()).Between(from, to)` in [`Audio.h`](include/bb/Audio.h) gives the sound between two times, such as `audio.speech_start` and `audio.speech_end`.
- **Another algorithm** for the raw sound is one more view processor that subscribes to `V_AUD`. A module adds it with `HeadNode::AddProcessor`. [`Processors.h`](Processors.h) has the two that are there.
- **Another microphone** is a class derived from `MicrophoneNode`. Nothing behind it changes. BB can listen to only one at a time so far, so choosing between several is still to do.
- **Why the sound is not a world field:** MRS fields hold single values. So the views carry the sound, and the store keeps it beside the world model.

`V_AUD` is not in MRS. Its first value is the number of samples a second, and the rest are the samples.
