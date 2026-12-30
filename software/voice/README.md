# Commands by voice

BB listens after a cue, has the speech turned into text, and does what the text says:

```sh
bb run listen
heard: Look serious.  (1.6 s, pc)
> emote serious
```

**F1 on BB's keyboard** does the same as `listen`. The [microphone](../audio/README.md#microphones) has to be connected. To try it without one, let a file speak: run this in another terminal right after `listen`:

```sh
bb run hear assets/voice/look-serious.wav
```

## From a cue to a command

1. The microphone's sound goes into [BB's memory](../audio/README.md) all the time, and old sound is overwritten.
2. A cue appears in the world field `audio.cue`. BB's face shows that it is listening.
3. BB waits for speech, and then until it has been silent for 0.8 s. It gives up after 8 s without speech, and stops after 15 s of it.
4. It takes that part of the sound from its memory, from half a second before the speech, and sends it to the first service that answers.
5. The text appears as a subtitle and goes into [`do`](../llm/README.md). If it is a question, it goes on to `ask`.

| Cue | `audio.cue` | |
| --- | --- | --- |
| `listen`, or F1 | `command` | |
| Any speech | `loud` | Off by default, see below |

A task can use `audio.cue` in a condition too. It stays for 2 seconds. Another cue, such as a wake word, only has to write this field.

## What may be said

- **What `do` may do**, and nothing else. The lists are in [`llm.conf`](../config/llm.conf).
- **"Stop", "pause" and "resume"**, said alone, work without a language model. "Stop" ends the running tasks, sound that plays, and what `do` and `ask` still do.
- **"Yes"**, said alone, gives permission for what the last spoken command asked, within 60 seconds.
- An "um" alone is left out, and BB goes on listening.

BB does not listen while `play` plays something, because it would hear itself. To end a sound, use Ctrl-C or `task stop`.

## Where the sound goes

- **Without a cue, nowhere.** It is never written to the SD card.
- **After a cue, to `pc` first**: a server on your own computer. If it cannot be reached, to OpenRouter, and only to providers there that keep nothing (`zdr`). For your own computer only, set `use = pc`.
- **With `loud = yes`** any speech in the room is a cue, a television's too. That sound never goes to a service in the cloud.

OpenRouter costs at most 4 cents for an hour of speech. It counts toward the same [limits](../llm/README.md#paid-services) as for language models, and `llm usage` shows it.

All settings are in [`voice.conf`](../config/README.md#voiceconf).

## The server on your computer

[`server/bb-speech.py`](server/bb-speech.py) runs Parakeet 0.6B v2, which knows only English, on the processor. It needs Python 3.8 or newer and about 1 GB of memory, and no graphics card.

1. `pip install sherpa-onnx numpy`
2. Get [the model](https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/sherpa-onnx-nemo-parakeet-tdt-0.6b-v2-int8.tar.bz2) (480 MB) and unpack it.
3. Start it with the address of BB: `python bb-speech.py MODEL_FOLDER --host 0.0.0.0 --allow 192.0.2.20`
4. Let only BB's address through the computer's firewall, to port 8772. The server has no login and no encryption, so use it only in a network that you trust or over a VPN.
5. Put the computer's address in `voice.local.conf`:

```ini
[service pc]
url = http://192.0.2.10:8772/v1
```

In a trial with 20 phrases, 15 came out exactly right and all 20 with the right meaning, in 0.17 s each on a Ryzen 7 5700X. Making the recordings louder or taking the noise out did not help, so BB sends them as they are.

## Code

[`VoiceModule.cpp`](VoiceModule.cpp) waits for cues and follows one from the sound to the command. The program [`bb-llm`](../llm/README.md#code) talks to the services, in the form that OpenRouter uses. The tests speak with tones and a server of their own ([`test_voice.cpp`](../tests/test_voice.cpp)).
