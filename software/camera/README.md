# Pictures

BB treats pictures as MRS does any other measurement. A camera is a sensor, its pictures arrive as views, and view processors turn them into world fields.

```
camera nodes  --V_IMG views-->  PictureStore  the last 10 s of each camera
(or files)                      Scene         world fields camera.*
```

## A USB webcam

Plug it in and use `scan`, or restart the agent. BB then takes 5 pictures of 640x480 a second from it, and `camera` shows whether it works:

```sh
bb run camera
> virtual_camera  no picture yet
> camera  main  640x480, light 43 %, no motion
```

- **Which ones work:** webcams that make JPEG pictures themselves (MJPG). The Logitech C920 is the one that was tried on the Jetson.
- **What it needs:** the program `gst-launch-1.0`, which JetPack has. It brings the pictures, so a camera that hangs cannot stop BB. When it fails or is unplugged, BB tries again every 2 seconds.
- **One webcam at a time** is in use, unless `use` in `camera.conf` names more. While BB uses a camera, other programs cannot.
- **Not yet:** the camera connector J5.

## A camera on the network

Many network cameras, and robots with a camera, send an RTSP stream. Give each one a name in `camera.local.conf`, and restart the agent:

```ini
[stream robot_camera]
url = rtsp://192.0.2.20:554/stream1
key_file = ~/.config/bb/robot_camera.key
```

The camera is then in the `tree` under `external`, and works as any other: `look --on robot_camera`. Every stream is in use, beside the webcam, unless `use` says otherwise.

If the camera wants a login, put it into a file of its own that only BB's user can read:

```sh
mkdir -p ~/.config/bb
(umask 077 && cat > ~/.config/bb/robot_camera.key)   # type these two lines, then Ctrl-D
user: NAME
password: PASSWORD
```

- **The login** is never in the device tree or in BB's messages. While the stream runs, other users of the Jetson can see it in the list of processes.
- **To try it without a camera,** run [`tools/test-stream.py`](../tools/test-stream.py)` 8654` on the Jetson and use `rtsp://127.0.0.1:8654/eye`.
- **`rtsp://` is not encrypted.** Use it only in your own network, or `rtsps://` if the camera has it.
- **When it cannot be reached,** `camera` says so, and BB tries again every 2 seconds.

## The virtual camera

It sees files, so everything behind the camera can be tried without one:

```sh
bb run see assets/pictures          # a .jpg file, or all in a folder, by name
> motion at 0.4 s
```

While it sees something it is the main camera; then a real one is again. A folder is shown at 5 pictures a second, and Ctrl-C stops it. Use pictures of about the size that a camera gives: one of 12 megapixels takes BB noticeably longer to read.

## Look and photo

```sh
bb run look            # the newest picture, on BB's display in place of the face
bb run photo           # saves it as photos/2026-12-30_21-15-00.jpg
bb run photo desk      # as photos/desk.jpg; snap does the same as photo
```

- **`look`** shows one picture, with the time when it was taken, until `emote`, `exit` or Esc. Use it again for a newer one.
- **`photo`** never replaces a file. It saves nothing when less than 500 MB would stay free on the SD card.
- **The photos folder** is `~/bb-photos`, or `$BB_PHOTOS`. Only BB's user can open it. In commands, its paths start with `photos/`, as in `see photos/desk.jpg`. A path from `/` saves a photo elsewhere.
- **An old picture** is used too, for example after `see` has ended. The result then says how old it is.
- **Another camera:** `look --on NAME`, and the same for `photo`.
- **Tasks** can use all three commands, and `do` can use `look` and `photo`.

## Ask about a picture

```sh
bb run look "what is on the table?"
> A red mug and an open notebook.
```

The picture appears on the display, and the answer below it. Only the language models with `private = yes` in [`llm.conf`](../config/README.md#llmconf) get the picture, so it stays in your network. The model has to be one that takes pictures; `qwen3.5:9b` is. On an RTX 4060 an answer took about a second, and 25 seconds when the model had to load first. The question is about one picture, and BB does not remember the last one.

**Do not trust it with small text.** In a test it made up the name on a badge that was too small to read, and asking it not to guess did not help.

## Run a photo through a program

`investigate` gives a photo to a program on the Jetson. The program gives back text and, if it wants, a changed photo, which BB shows on its display:

```sh
bb run investigate                # lists the programs
bb run investigate faces          # the newest picture
> faces: 1
> face: left, 18 % of the width
bb run investigate edges desk     # the photo photos/desk.jpg
```

| Tool | What it does | Needs |
| --- | --- | --- |
| `faces` | Finds faces and draws a box around each. It does not know whose they are | OpenCV for Python 3, which JetPack has |
| `edges` | Draws the edges of everything | GStreamer |

Add your own in `camera.local.conf`. No restart is needed:

```ini
[tool plants]
run = python3 /home/me/plants/find.py {photo} {result}
timeout = 60
help = names the plants in the picture
```

- **`{photo}`** is a `.jpg` file for the program to read. **`{result}`** is where it can write a changed one, also as `.jpg`. Both are in memory and are deleted when it ends.
- **What it prints** is the text. When it ends with an error, `investigate` fails.
- **No shell** is involved. The program runs in the config folder, so relative paths start there.
- **From `do`,** it needs your `yes`.

### With a cloud model

```sh
bb run investigate --model haiku "what kind of plant is this?"
bb run investigate --model haiku desk.jpg "is the lamp on?"
```

**This is the only way a picture leaves your network,** and only a person, a task or a device with a key that may control BB can use it: a language model behind `do` cannot. `NAME` is a backend in `llm.conf`, and [its limits](../llm/README.md#paid-services) count. Without a question it says what is in the picture.

## Watch, and warn

`warn` watches until you stop it. Each time the condition becomes true, BB looks alarmed for a moment and shows the warning with its time as a subtitle, for 30 seconds:

```sh
bb run warn motion                 # one of the names in camera.conf: motion, dark, face
bb run warn "camera.light > 80"    # or a condition of your own
bb run warn                        # what is watched, whether it is true now, and how often it warned
bb run warn stop motion            # ends one; without a name, all
```

- **A condition** is a [world field](#world-fields) that is true or false, `not FIELD`, or a comparison of a field and a number with `<`, `<=`, `=`, `!=`, `>=` or `>`. Join several with `and`, or with `or`. BB turns it into an MRS condition, so any world field will do, such as `audio.speech`.
- **Quotes:** in a shell, `<` and `>` need them.
- **Not too often:** at least 10 seconds are between two warnings of one watch. Without pictures nothing is known, and BB does not warn.
- **Small or distant things** do not count as motion with the usual settings. A lower `area` in `[motion]` finds more.
- **A restart of the agent** ends all watches.

A watch can run a [tool](#run-a-photo-through-a-program) on a new picture every few seconds, as `warn face` does with `faces`. On the Jetson that takes about a quarter of one core; a longer `every` takes less. When the tool prints a name and a number, such as `faces: 2`, that is in the field `seen.faces` for conditions and tasks. Add your own in `camera.local.conf`:

```ini
[warning crowd]
condition = seen.faces >= 3
text = so many people
tool = faces
every = 10
```

## Several cameras

- **The main camera** is the one that commands and fields mean when they name none. With `main = auto` it is the first real camera in use. Without one, it is the virtual camera that `see` used last.
- **Each camera has its own** pictures and fields, under its name in the `tree`.
- **Another virtual camera** is one more line in [`bb.mrsd`](../config/bb.mrsd), such as `D_4: D_S robot_camera camera.file 0/`. `see --on robot_camera FILE` shows it something.

## World fields

| Field | Meaning |
| --- | --- |
| `camera.light` | How bright the picture is, in percent |
| `camera.motion` | Whether something moves. Short pauses count as motion |
| `camera.motion_at` | When the last motion began, in seconds since the agent started |
| `seen.NAME` | A number that a tool found, while a [watch](#watch-and-warn) runs it |

These are of the main camera. Those of each camera have its name in them, such as `camera.virtual_camera.light` or `seen.virtual_camera.faces`. Three seconds after the last picture, light is no longer known, and nothing moves. A camera that starts again is not motion either, although it may see everything a bit brighter.

Motion is a change of brightness between two pictures, after taking away what changed everywhere. So a lamp that lights the whole picture evenly is no motion, but a shadow is, and so is a camera that moves.

A task can wait until something moves:

```
T: T_A eye.1 1 0 C_1 C_2 A_1/
C_1: C_? ?_1/
?_1: camera.motion T/
C_2: C_N/
A_1: A_RUN "show 'I see you'"/
```

## Settings

In [`camera.conf`](../config/camera.conf). Your own go in `camera.local.conf`, which wins. They are read when the agent starts, but tools and warnings for every `investigate` and `warn`.

| Setting | Meaning |
| --- | --- |
| `[camera]` `main` | `auto`, or the name of the main camera in the `tree` |
| `use` | The real cameras that BB uses: `auto` for the main one or else the first, `none`, or names with commas between them. `auto` also takes every stream |
| `[webcam]` `width`, `height`, `rate` | The size of the pictures, which the camera has to know, and how many a second |
| `[store]` `seconds`, `megabytes` | How much BB remembers of each camera. It stays in memory; only `photo` writes to the SD card |
| `[stream NAME]` `url`, `key_file`, `width`, `rate` | A [camera on the network](#a-camera-on-the-network). The height follows from the shape of its picture |
| `[motion]` `difference` | By how many percent of full brightness a point has to change |
| `area` | How many percent of the picture have to change. With 1, something small or far away goes unnoticed; 0.1 finds more, but noise may count as motion in the dark |
| `still` | Seconds without a change that end a motion |
| `[virtual]` `rate` | Pictures a second from a folder |
| `[tool NAME]` `run`, `timeout`, `help` | A [program for `investigate`](#run-a-photo-through-a-program). `timeout` is in seconds, 30 if not set |
| `[warning NAME]` `condition`, `text`, `tool`, `every`, `on` | What [`warn NAME`](#watch-and-warn) watches. `every` is in seconds, 5 if not set. `on` is the camera for the tool, if not the main one |
| `[photo]` `keep_free` | Megabytes that stay free on the disk with the photos |

## In code

- **Recent pictures:** `RecentPictures(agent.Head()).Newest(camera)` in [`Camera.h`](include/bb/Camera.h) gives the newest picture, and `At(camera, time)` the one at a time. A picture that you hold stays, also when the store has dropped it.
- **Another algorithm** is one more view processor that subscribes to `V_IMG`. A module adds it with `HeadNode::AddProcessor`. [`Jpeg.h`](include/bb/Jpeg.h) unpacks a picture.
- **Another camera** is a class derived from `CameraNode`, or from [`PipelineCameraNode`](PipelineCamera.h) when GStreamer can bring its pictures. Nothing behind it changes.
- **Another way to store pictures**, such as in the memory of the graphics processor for CUDA, is one more `PictureFormat`.

`V_IMG` is not in MRS. Its values are the width, the height and the format, its text is the JPEG file, and its source is the name of the camera.
