# Configuration

The agent reads these files when it runs. It finds this folder through `--config`, then `$BB_CONFIG`, then `../share/bb` from the program.

| File | Contents |
| --- | --- |
| [`bb.mrsd`](bb.mrsd) | BB's MRS device tree without anything connected ([format](https://github.com/Redestroy/MRS/blob/spatial-3d/MRS_Projects/Spatial3D/spec/04_Devices_and_Ports.md)) |
| [`commands.conf`](commands.conf) | What the commands `play`, `exec` and `api` may use |
| `commands.local.conf` | Your own additions to `commands.conf`. Git ignores it |
| [`display.conf`](display.conf) | How the [display](../display/README.md) looks, and which face goes with which command and state |
| `display.local.conf` | Your own settings for the display, over those in `display.conf`. Git ignores it |
| [`face.txt`](face.txt) | The pictures, animations and expressions of BB's face |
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
