# Pictures

BB treats pictures as MRS does any other measurement. A camera is a sensor, its pictures arrive as views, and view processors turn them into world fields.

```
camera nodes  --V_IMG views-->  PictureStore  the last 10 s of each camera
(or files)                      Scene         world fields camera.*
```

BB cannot use a real camera yet. The **virtual camera** sees files, so everything behind the camera can be tried without one:

```sh
bb run see assets/pictures          # a .jpg file, or all in a folder, by name
> motion at 0.4 s
bb run camera
> virtual_camera  main  640x480, light 43 %, motion
```

A folder is shown at 5 pictures a second, and Ctrl-C stops it. Use pictures of about the size that a camera gives: one of 12 megapixels takes BB noticeably longer to read.

## Several cameras

- **The main camera** is the one that commands and fields mean when they name none. With `main = auto` it is the camera that `see` used last, or else the first one.
- **Each camera has its own** pictures and fields, under its name in the `tree`.
- **Another virtual camera** is one more line in [`bb.mrsd`](../config/bb.mrsd), such as `D_4: D_S robot_camera camera.file 0/`. `see --on robot_camera FILE` shows it something.

## World fields

| Field | Meaning |
| --- | --- |
| `camera.light` | How bright the picture is, in percent |
| `camera.motion` | Whether something moves. Short pauses count as motion |
| `camera.motion_at` | When the last motion began, in seconds since the agent started |

These are of the main camera. Those of each camera have its name in them, such as `camera.virtual_camera.light`. Three seconds after the last picture, light is no longer known, and nothing moves.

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

In [`camera.conf`](../config/camera.conf). Your own go in `camera.local.conf`, which wins. They are read when the agent starts.

| Setting | Meaning |
| --- | --- |
| `[camera]` `main` | `auto`, or the name of the main camera in the `tree` |
| `[store]` `seconds`, `megabytes` | How much BB remembers of each camera. It stays in memory and is never written to the SD card |
| `[motion]` `difference` | By how many percent of full brightness a point has to change |
| `area` | How many percent of the picture have to change |
| `still` | Seconds without a change that end a motion |
| `[virtual]` `rate` | Pictures a second from a folder |

## In code

- **Recent pictures:** `RecentPictures(agent.Head()).Newest(camera)` in [`Camera.h`](include/bb/Camera.h) gives the newest picture, and `At(camera, time)` the one at a time. A picture that you hold stays, also when the store has dropped it.
- **Another algorithm** is one more view processor that subscribes to `V_IMG`. A module adds it with `HeadNode::AddProcessor`. [`Jpeg.h`](Jpeg.h) unpacks a picture.
- **Another camera** is a class derived from `CameraNode`. Nothing behind it changes.
- **Another way to store pictures**, such as in the memory of the graphics processor for CUDA, is one more `PictureFormat`.

`V_IMG` is not in MRS. Its values are the width, the height and the format, its text is the JPEG file, and its source is the name of the camera.
