# Display

`bb-display` shows BB's face on a screen and takes commands from the keyboard. It is a client of the agent: it reads the status record and sends typed lines, so tasks go on if it stops.

```sh
bb-agent &                                        # the agent has to run; without it the face sleeps
bb-display                                        # on the screen in display.conf
bb-display --screen 'file /tmp/bb.ppm 800x480'    # or into a picture file
```

**On the Jetson's monitor**, start it on a text console: press Ctrl-Alt-F1, log in and run `bb-display` there. The desktop draws on the same screen, so the two cannot share it. Ctrl-Q ends the program, and Ctrl-Alt-F7 goes back to the desktop. Started over SSH it draws on the monitor too, but takes its keys from the SSH terminal. The user has to be in the group `video`.

## Display mode

From top to bottom:

1. **The face**, or the device tree after `tree` and the task after `task list`. These go away after 15 seconds or with any key.
2. **Subtitles**: the text of `show`, and the output of a typed command. Long texts go by in pages.
3. **The line that is typed**, or "no keyboard".
4. **The last typed command** and its result.

| Key | What it does |
| --- | --- |
| Enter | Runs the line. `cli` opens the command line mode |
| Up, Down | The lines typed before |
| Esc | Clears the subtitles of a command, the view or the line |
| Ctrl-C | Cancels the typed command that still runs |
| Ctrl-Q | Ends the program |

In **command line mode** the whole screen is a terminal for BB's commands. Page Up and Page Down scroll, and `exit` gives the face back.

## The face

The expression always starts from `idle`. BB's state goes on top of it, and the last command on top of that:

| Reason | Expression |
| --- | --- |
| Less memory available: 40, 25, 10 percent | `stress1`, `stress2`, `stress3` |
| Processor below 15 or above 70 degrees Celsius | `cold`, `hot` |
| Battery below 20 percent (nothing measures it yet) | `tired` |
| `play`, `show`, `api`, `exec`, `scan` | `whistle`, `binary`, `question`, `serious`, `scan` |
| `tree`, `status`, `help` | `blink` |

A command keeps its expression until it ends, and for at least 3 seconds. `emote FACE` shows one expression whatever BB does, and `emote` alone goes back to this table.

- [`display.conf`](../config/display.conf) has the table, the limits and times, the colours, and the size and direction of the picture.
- [`face.txt`](../config/face.txt) has the pictures and animations, drawn with characters. A new expression there works in `emote` and `display.conf` at once; the display reads both files when it starts.

## How it is built

```
Ui, Face  --draw-->  PixelDisplay: layers -> frame -> resized  -->  ScreenPort: framebuffer, file
```

| Part | What it does |
| --- | --- |
| [`Image.h`](include/bb/display/Image.h) | Draws pixels, rectangles, lines, regions of pictures, and text |
| [`Font.h`](include/bb/display/Font.h) | Two fonts, with the letters of Latvian |
| [`PixelDisplay.h`](include/bb/display/PixelDisplay.h) | The device level: puts layers together, turns the frame and resizes it to the screen |
| [`ScreenPort.h`](include/bb/display/ScreenPort.h) | The port level: setting up a screen, bringing a finished picture to it, cleaning up |
| `src/Mood` | From the status record to expressions |
| `src/Face` | From expressions to a picture |
| `src/Ui` | What goes where, and what keys do |
| `src/AgentLink` | The connections to the agent |

The drawing parts, `bb_draw`, know nothing about BB or MRS, so a display node in the agent can use them too. **A new kind of screen** needs only a class derived from `ScreenPort` and a name for it in `OpenScreen`.

The fonts are the X.Org fonts 6x10 and 8x13, which are in the public domain; `tools/make-fonts.py` made `FontData.cpp` from them.
