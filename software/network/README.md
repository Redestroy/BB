# Commands over the network

`bb-network` lets other devices on your home network send commands and tasks to BB over HTTPS. Each device has its own key. The program is a client of the agent, like the [display](../display/README.md): the agent has no network port, and a fault here does not stop it.

## Set it up

On the Jetson, make a key for each device. The port opens when there is a first key, and closes when the last one is removed.

```sh
bb key add laptop control   # prints the key, once
bb key list
bb key remove laptop        # stops working at once, and cancels what it is running
```

| Level | Allowed |
| --- | --- |
| `watch` | `status`, `tree`, `task list`, `behaviour list` and `help` |
| `control` | Every command, and sending tasks and files |

`bb-network` has to run. [`autostart/`](../autostart/README.md) starts it at power-on; by hand it is `bb-network`, as the same user as the agent. When it first opens the port it makes `~/.config/bb/network/bb.crt`. Copy that file to each device, for example with `scp`. With it the device can tell that it is talking to BB. The file is not secret.

## Use it

```sh
curl --cacert bb.crt -H "Authorization: Bearer KEY" --data-binary 'show "Hello from the PC"' https://BB:8443/v1/run
curl --cacert bb.crt -H "Authorization: Bearer KEY" --data-binary @demo.mrst https://BB:8443/v1/tasks
curl --cacert bb.crt -H "Authorization: Bearer KEY" https://BB:8443/v1/status
```

In place of `BB`, use the Jetson's IPv4 address. A new address from the router needs no new `bb.crt`. Its name works too if your network knows it. The name with `.local` needs the service `avahi-daemon` on the Jetson.

**On Windows**, add `--ssl-no-revoke` to `curl`. Without it, curl stops with "the revocation status is unknown", because it looks for a list of withdrawn certificates, and BB has none. The certificate is still checked. In the Command Prompt, use `"` in place of `'` and write `\"` for a quote inside the command: `--data-binary "show \"Hello from the PC\""`.

| Request | Body | What it does |
| --- | --- | --- |
| `POST /v1/run` | One command line, as after `bb run`, up to 64 KB | Runs the command. The answer comes when it ends. Closing the connection cancels it |
| `POST /v1/tasks` | [MRS tasks](../agent/tasks/README.md), up to 1 MB | Adds them to the task set, as `task add` does |
| `PUT /v1/tasks` | The same | Puts them in place of the task set, as `task load` does. Not while tasks run |
| `GET /v1/status` | | What BB is doing |
| `GET /v1/assets` | | The [files that devices sent](#send-files), with size and SHA-256 |
| `PUT /v1/assets/PATH` | A file, up to 50 MB | Keeps the file under that path, in place of an old one |
| `DELETE /v1/assets/PATH` | | Deletes it |

- Tasks begin with `task start`, sent to `/v1/run`, and go on without a connection.
- Use `--data-binary` for tasks: with `--data`, curl removes the line breaks of a file, and a comment then hides all that follows.
- 1 MB is the limit of a task file too. It holds about 6000 tasks of five steps.

Every answer is JSON. For commands and tasks:

```json
{"ok":true,"message":"3 tasks added","output":[]}
```

| HTTP status | Meaning |
| --- | --- |
| 200 | BB took the command. `ok` says whether it worked, so programs have to check it |
| 400, 404, 405, 409, 413, 415 | Not a request that BB understands, or too long |
| 401 | No valid key |
| 403 | The key may only watch |
| 429 | More than 10 requests without a valid key in a minute |
| 503 | The agent does not run, 8 commands from the network are already running, or another file is being sent |
| 507 | No room for the file |

## Send files

Audio, task sets and other files go into BB's assets folder, `~/bb-assets` on the Jetson. New versions of BB do not touch it. In commands, their paths start with `assets/`:

```sh
bb run play assets/sounds/hello.wav
bb run task load assets/tasks/morning.mrst
```

[`tools/bb-sync.py`](tools/bb-sync.py) keeps that folder the same as one on your PC, and sends only what changed. It needs Python 3.6 or newer, and also runs on Windows.

1. Make a folder `.bb` in your home folder on the PC (`C:\Users\YOU\.bb`).
2. On the Jetson, run `bb key add pc control`. Save the key in `.bb` as a text file called `key`, without an ending such as `.txt`.
3. Copy `bb.crt` from the Jetson into `.bb`: `scp YOU@BB:.config/bb/network/bb.crt .bb/`
4. Copy the script as well, into the folder you are in: `scp YOU@BB:bb/share/bb-network/bb-sync.py .`

For `--to`, give the Jetson's address. A short name from your SSH settings works for `ssh` and `scp`, but not for the script or `curl`; `ssh -G NAME` shows the address behind it, after `hostname`.

```sh
python bb-sync.py FOLDER --to BB            # once
python bb-sync.py FOLDER --to BB --watch    # keeps running, and sends each change after a few seconds
```

- **Deleting:** files that you delete on the PC stay on BB, unless you add `--delete`. Then BB's folder becomes an exact copy: files that came from elsewhere go too. An empty folder on the PC deletes nothing.
- **At login on Windows:** press Win-R, open `shell:startup`, and make a shortcut there to `pythonw C:\PATH\bb-sync.py C:\PATH\FOLDER --to BB --watch`. It runs without a window, so try the command with `python` first.
- **Room:** all files together can take 200 MB, and 300 MB of the SD card always stay free. The limits are in [`src/Assets.h`](src/Assets.h).
- **While BB works:** a file is replaced in one step, when it has arrived completely. A sound that is playing goes on with the old file.
- **Left out:** files and folders whose names start with a dot.
- **Behaviour libraries** (`.mrsb`) are used after `behaviour load`, or when the agent starts ([behaviours](../agent/tasks/README.md#behaviours)).

## What a device cannot do

- **Files:** `play` and `task load` open only files in the [config folder](../config/README.md), the assets folder and the photos folder, also when they are steps of a task or behaviour that came over the network or is in the assets folder.
- **Settings and programs:** files that a device sends go only into the assets folder, and BB runs none of them as a program.
- **Pictures:** `look` and `photo` work, but a photo is saved only in the [photos folder](../camera/README.md#look-and-photo), and no picture is sent to a device. A device whose key may control BB can still learn what is in one, with `look QUESTION` and `investigate`, and can have it sent to a cloud model with `investigate --model`.
- **Programs and addresses:** `exec` and `api` run only what `commands.conf` lists. If a program there has `arguments = yes`, devices can choose its arguments too.
- **From the internet:** only local IPv4 addresses are let in (10.x, 172.16 to 172.31, 192.168.x and 169.254.x). A VPN such as ZeroTier often uses these ranges as well, so its members can reach the port, but they still need a key. Do not forward the port on your router: some routers make visitors look like local devices.

A request that takes longer than 20 seconds to arrive is cut off; a file can take 10 minutes. The log names the key and the command, but never shows the key: `journalctl -u bb-network`.

`~/.config/bb/network` also holds `ca.key`, which signs BB's certificates. Keep it on the Jetson. Do not install `bb.crt` as trusted for a whole computer or browser: whoever gets `ca.key` could then pose as other websites.

## Code

| File | Contents |
| --- | --- |
| [`src/Server.cpp`](src/Server.cpp) | The requests |
| [`src/Assets.h`](src/Assets.h) | The assets folder and its limits |
| [`src/Connections.h`](src/Connections.h) | Who may connect, and how long a request may take |
| [`src/Keys.h`](src/Keys.h) | The keys, also for `bb key` |
| [`src/Certificates.h`](src/Certificates.h) | `bb.crt`, and the server's certificate that it vouches for |
| [`src/Json.h`](src/Json.h) | The answers |

[`cmake/Network.cmake`](../cmake/Network.cmake) downloads the two libraries at fixed versions: [cpp-httplib](https://github.com/yhirose/cpp-httplib) (MIT) and [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) (Apache 2.0). Security fixes for them arrive only when the versions there are raised.
