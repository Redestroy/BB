# Configuration

The agent reads these files when it runs. It finds this folder through `--config`, then `$BB_CONFIG`, then `../share/bb` from the program.

| File | Contents |
| --- | --- |
| [`bb.mrsd`](bb.mrsd) | BB's MRS device tree without anything connected ([format](https://github.com/Redestroy/MRS/blob/spatial-3d/MRS_Projects/Spatial3D/spec/04_Devices_and_Ports.md)) |
| [`audio.conf`](audio.conf) | The microphone, when [sound](../audio/README.md#settings) counts as speech, and how much of it BB remembers |
| `audio.local.conf` | Your own settings over those in `audio.conf`. Git ignores it |
| [`camera.conf`](camera.conf) | The main camera, how many [pictures](../camera/README.md#settings) BB remembers, and what counts as motion |
| `camera.local.conf` | Your own settings over those in `camera.conf`. Git ignores it |
| [`commands.conf`](commands.conf) | What the commands `play`, `exec` and `api` may use |
| `commands.local.conf` | Your own additions to `commands.conf`. Git ignores it |
| [`display.conf`](display.conf) | How the [display](../display/README.md) looks, and which face goes with which command and state |
| `display.local.conf` | Your own settings for the display, over those in `display.conf`. Git ignores it |
| [`face.txt`](face.txt) | The pictures, animations and expressions of BB's face |
| [`llm.conf`](llm.conf) | The language models for [`do` and `ask`](../llm/README.md), and what they may do |
| `llm.local.conf` | Your own settings over those in `llm.conf`. Git ignores it |
| [`voice.conf`](voice.conf) | How BB [listens](../voice/README.md), and the services that turn speech into text |
| `voice.local.conf` | Your own settings over those in `voice.conf`. Git ignores it |
| [`world.conf`](world.conf) | The programs that [draw](../world/README.md#draw-it-with-a-program) what BB is aware of |
| `world.local.conf` | Your own programs over those in `world.conf`. Git ignores it |
| [`ports.txt`](ports.txt) | The ports the agent scans, and which of them are inside BB |
| [`behaviours/`](behaviours/) | Behaviour libraries, loaded at the start ([behaviours](../agent/tasks/README.md#behaviours)) |
| [`tasks/`](tasks/) | Task sets for `task load` ([commands](../agent/tasks/README.md)) |

This repository is public: no keys, addresses or serial numbers here.

## commands.conf

`play`, `exec` and `api` only use what these files name. A section in `commands.local.conf` replaces the one with the same name in `commands.conf`. Both are read again for every command, so a change needs no restart. A `#` starts a comment line.

```ini
[player ogg]
run = ogg123 -q -d alsa -o dev:{device} {file}

[program backup]
run = ./backup.sh "/data/my files"
folder = /data
timeout = 60
help = copies the data

[api weather]
url = https://api.example.com/v1/weather
key_file = ~/.config/bb/weather.key
help = the weather in CITY
```

Then `bb run exec backup` runs the program, `bb run api weather city=Riga` calls the API, and `bb run exec` and `bb run api` list what there is.

A player is the program for audio files with that ending, in lower case. In its `run`, the word `{file}` becomes the file and `{device}` the ALSA name of the speaker.

| Setting of a program | Meaning |
| --- | --- |
| `run` | The program and its arguments, quoted as in a command. No shell is involved. A name alone is looked up in `$PATH`; a path that does not start with `/` or `~/` starts at this folder |
| `folder` | The folder it runs in; else the agent's |
| `arguments` | `yes` lets the command add arguments; else `no` |
| `timeout` | Seconds until it is stopped; else never |
| `help` | A line for the list |

| Setting of an API | Meaning |
| --- | --- |
| `url` | Starts with `https://` or `http://`. Redirects are not followed |
| `send` | How the `FIELD=VALUE` words of the command are sent: `query` in the address (the default), `form`, or `json` as one object of texts |
| `method` | `GET`, `POST`, `PUT`, `PATCH` or `DELETE`; else `GET` for `query` and `POST` for the others |
| `key_file` | A file with the HTTP header lines that hold the key. Starts with `/` or `~/`, and needs `https://` unless the server is on this machine |
| `timeout` | Seconds until the call is given up; else 30 |
| `help` | A line for the list |

Make a key file that only the agent's user can read, with a line as the API's documentation gives it:

```sh
mkdir -p ~/.config/bb
(umask 077 && cat > ~/.config/bb/weather.key)   # type: Authorization: Bearer YOUR_KEY, then Enter and Ctrl-D
```

## llm.conf

The language models that [`do` and `ask`](../llm/README.md) use. A setting in `llm.local.conf` replaces the same one in `llm.conf`; the others stay. Both are read again for every request. For example, `llm.local.conf` for a model on your PC:

```ini
[backend local]
url = http://192.0.2.10:11434/v1
```

| Setting of a `[backend NAME]` | Meaning |
| --- | --- |
| `type` | `openai` for the OpenAI-style interface that Ollama, Gemini and OpenRouter have (the default), or `claude` for Claude's own |
| `url` | The address, without `/chat/completions` or `/messages` at the end |
| `model` | The model's name there |
| `effort` | How much the model thinks before it answers. `none` is fastest, but some models, such as Gemini 3.1, do not take it. Left out: as the model does by itself |
| `timeout` | Seconds for a whole answer, with the time to load the model; else 30 |
| `private` | `yes` for a server of your own: BB checks that it answers before each request, tells it the names of displays and speakers, and lets it answer questions about [pictures](../camera/README.md#ask-about-a-picture). Else `no` |
| `key_file` | A file with the header line that holds the key, as for an API above. Needs `https://` unless the server is on this machine |
| `price` | Dollars for a million tokens, in and out, such as `0.10 0.50`. Needed unless `private = yes`; `0 0` is for a free one |

`[limits]` holds for each backend with a price, on its own: `day` and `month` in dollars, and `minute` in requests. [How they work](../llm/README.md#paid-services).

`use` in `[route command]` lists the backends for `do`, with commas between them. BB tries them in this order until one gives a usable answer. `[route question]` is for `ask`, and `[route complex]` for an `ask` that is complex. Without them, `ask` uses the backends of `do`.

`[complex]` says when a question is complex: from `points` points. It gets one for more than `longer` characters, two for more than `much_longer`, and one each for `sentences` or more sentences, for one of the `words`, and for code or a list. A phrase from `always` is enough by itself.

`[commands]` says what a model may choose: the commands in `run` start at once, those in `ask` wait for your `yes`. It cannot use a command that is in neither, and never `do`, `ask`, `yes`, `listen`, `llm use` or `llm usage`.

## voice.conf

How BB [listens](../voice/README.md). A setting in `voice.local.conf` replaces the same one in `voice.conf`. Both are read again for every `listen`, except for `loud`.

A `[service NAME]` turns speech into text. `url`, `model`, `timeout`, `private` and `key_file` mean the same as for a backend in `llm.conf`.

| Setting | Meaning |
| --- | --- |
| `price` | Dollars for an hour of sound, such as `0.042`. Needed unless `private = yes` |

The limits are those in `llm.conf`. A service with the same name as a backend there, such as `openrouter`, shares them with it.

| Setting in `[listen]` | Meaning |
| --- | --- |
| `use` | The services, with commas between them. BB tries them in this order until one answers |
| `wait` | Seconds until BB gives up when nobody speaks |
| `longest` | The most seconds of speech that BB takes. With `before`, it has to fit in what [`audio.conf`](../audio/README.md#settings) keeps |
| `before` | Seconds of sound before the speech that are sent too, so that the first word is whole |
| `loud` | `yes`: any speech is a cue. It goes only to services with `private = yes`. Needs a restart |

How long a silence ends the speech is `silence` in `audio.conf`.
