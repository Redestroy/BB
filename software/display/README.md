# Display

`bb-display` shows BB's face on a screen and takes commands from the keyboard. It is a client of the agent: it reads the status record and sends typed lines, so tasks go on if it stops.

```sh
bb-agent &                                        # the agent has to run; without it the face sleeps
bb-display                                        # on the screen in display.conf
bb-display --screen 'file /tmp/bb.ppm 800x480'    # or into a picture file
```

**On the Jetson's monitor**, start it on a text console: press Ctrl-Alt-F1, log in and run `bb-display` there. The desktop draws on the same screen, so the two cannot share it. Ctrl-Q ends the program, and Ctrl-Alt-F7 goes back to the desktop. Started over SSH it draws on the monitor too, but takes its keys from the SSH terminal. The user has to be in the group `video`. [`autostart/`](../autostart/README.md) starts it at power-on, on a console of its own.

## Display mode

From top to bottom:

1. **The face**, or a view in its place: the device tree after `tree`, the task after `task list`, a picture after [`look`](../camera/README.md#look-and-photo), and the [pages](../world/README.md#on-the-display) after `sensors`, `processors`, `world`, `actuators`, `storage` and `communication`. Views lie on each other. Esc goes back to the one before; End, `exit`, the command `emote` or a restart of the program give the face back.
2. **Subtitles**: the text of `show`, and the output of a typed command. Long texts go by in pages.
3. **The line that is typed**, or "no keyboard".
4. **The last typed command** and its result.

| Key | What it does |
| --- | --- |
| Enter | Runs the line. `cli` opens the command line mode |
| Up, Down | The lines typed before |
| F1 | [Listens](../voice/README.md), the same as `listen`. What is being typed stays |
| Page Up, Page Down | On a page with a list: choose a line |
| Enter, with nothing typed | On a page with a list: opens the chosen line |
| Esc | Goes back one view, and clears the line and the subtitles of a command |
| End | Goes straight to the face, also from the command line mode. In a line that is being typed, goes to its end |
| Ctrl-C | Cancels the typed command that still runs |
| Ctrl-Q | Ends the program |

In **command line mode** the whole screen is a terminal for BB's commands. Page Up and Page Down scroll, and `exit` gives the face back.

## The face

An expression sets some parts of the face, such as the mouth or the pupils. An eye is a rounded slot, whose shape also shows what eyebrows would, with a pupil that moves and changes shape. Several blend: `idle` is always there, BB's state goes on top of it, and the last command on top of that. So a hot BB sweats while it scans, and a command wins where both want the same part. A [warning](../camera/README.md#watch-and-warn) goes over all of it for three seconds.

| Reason | Expression |
| --- | --- |
| Less memory available: 40, 25, 10 percent | `stress1`, `stress2`, `stress3` |
| Processor below 15 or above 70 degrees Celsius | `cold`, `hot` |
| Battery below 20 percent (nothing measures it yet) | `tired` |
| `play`, `show`, `api`, `exec`, `scan` | `whistle`, `binary`, `question`, `serious`, `scan` |
| `listen` | `listen` |
| `tree`, `status`, `help` | `blink` |

A command keeps its expression until it ends, and for at least 3 seconds. `emote FACE` shows one expression whatever BB does, and `emote` alone goes back to this table.

- `emote` also leaves all views.
- [`display.conf`](../config/display.conf) has the table, the limits and times, the colours, and the size and direction of the picture. `turn` rotates it. Settings for one screen go in `display.local.conf`.
- [`face.txt`](../config/face.txt) has the pictures and animations, made of ellipses, lines and curves, with hard edges and in any size. A new expression there works in `emote` and `display.conf` at once; the display reads both files when it starts.

## How it is built

```
Ui, Face  --draw-->  PixelDisplay: layers -> frame -> resized  -->  ScreenPort: framebuffer, file
```

| Part | What it does |
| --- | --- |
| [`Image.h`](include/bb/display/Image.h) | Draws pixels, rectangles, ellipses, polygons, lines, regions of pictures, and text with or without an outline |
| [`Font.h`](include/bb/display/Font.h) | Two sizes of a fixed-width font, with the letters of Latvian |
| [`PixelDisplay.h`](include/bb/display/PixelDisplay.h) | The device level: puts layers together, turns the frame and resizes it to the screen |
| [`ScreenPort.h`](include/bb/display/ScreenPort.h) | The port level: setting up a screen, bringing a finished picture to it, cleaning up |
| `src/Mood` | From the status record to expressions |
| `src/Face` | From expressions to a picture |
| `src/Ui` | What goes where, and what keys do |
| `src/AwarenessPage` | The [pages](../world/README.md#on-the-display) about what BB is aware of and can use |
| `src/AgentLink` | The connections to the agent |

The drawing parts, `bb_draw`, know nothing about BB or MRS, so a display node in the agent can use them too. **A new kind of screen** needs only a class derived from `ScreenPort` and a name for it in `OpenScreen`.

The font is Terminus by Dimitar Toshkov Zhekov, under the [SIL Open Font License](fonts/OFL.txt); `tools/make-fonts.py` made `FontData.cpp` from it.
