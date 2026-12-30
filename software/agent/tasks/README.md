# Tasks

A harness for trying out sets of MRS tasks on BB. It feeds tasks to the MRS controller from outside and adds nothing to what the controller or a task can do; the [BB commands in tasks](#bb-commands-in-tasks) are part of the controller side. A task is written in the MRS text format: specs [01](https://github.com/Redestroy/MRS/blob/spatial-3d/MRS_Projects/Spatial3D/spec/01_Protocol_Grammar.md) (text), [02](https://github.com/Redestroy/MRS/blob/spatial-3d/MRS_Projects/Spatial3D/spec/02_Actions.md) (actions) and [03](https://github.com/Redestroy/MRS/blob/spatial-3d/MRS_Projects/Spatial3D/spec/03_Tasks_and_Execution.md) (tasks). [`demo.mrst`](../../config/tasks/demo.mrst) is an example that needs no devices.

```sh
bb run task load tasks/demo.mrst   # a relative path starts at the config folder, assets/... at the assets folder
bb run task start
bb run task list
```

| Command | What it does |
| --- | --- |
| `task load FILE` | Replaces the task set. Not while tasks run |
| `task add TASK` | Adds a task string to the set, also while it runs. In a shell, put it in quotes |
| `task list` | Every task and subtask, with its state or result |
| `task start` | Runs the set from the beginning, or only the tasks added since it finished |
| `task pause`, `task resume` | Holds the active task, and goes on with it |
| `task stop` | Ends the active task. The next `task start` begins again |
| `task select [NAME]` | Chooses the selection algorithm, or lists them |

What to know:

- Tasks run one at a time. When one fails, the next one still runs.
- A task needs its own id, such as `op.1`. Its subtasks get theirs from it: `op.1.1`, `op.1.2`.
- **Time goes on during a pause.** MRS counts a wait from when it began, so a 5 s wait that is paused for longer ends right after `task resume`.
- When the start condition of a task is false, BB looks for a [behaviour](#behaviours) that makes it true. Without one, the task fails at once.
- A condition can ask how another task of the set ended: `C_S op.1 DONE`.
- Tasks come from the local command line, or [over the network](../../network/README.md) from a device with a key.

## BB commands in tasks

The action `A_RUN` runs a BB command as one step of a task. The next step begins when the command has ended.

```
T: T_A op.1 1 0 C_1 C_2 A_1..4/
C_1: C_N/
C_2: C_N/
A_1: A_RUN "show Hello"/
A_2: A_RUN "play sounds/hello.wav"/
A_3: A_RUN "exec memory"/
A_4: A_N/
```

[`commands.mrst`](../../config/tasks/commands.mrst) is an example to load. `task start` runs it, and `status` shows the step, the result and the last lines that a command printed.

- **Allowed commands:** `show`, `play`, `exec`, `api` and `emote`, with the same rules as on the command line. `exec` and `api` only run what [`commands.conf`](../../config/README.md) lists. Any other command is refused when the task is loaded.
- **Devices:** the default display or speaker, unless the command names another with `--on`.
- **Failure:** when the command fails, the task fails with the command's message.
- **Pause:** the running command goes on to its end. The next step waits for `task resume`.
- **Stop:** the running command is ended at once. So it is when the task ends in another way, such as a condition that becomes false.
- **Quotes:** the command stands in `"..."`. Inside it, group words with `'...'`, and write `\\` for a `\`: `A_RUN "show 'line one\\nline two'"`.
- **With `task add`:** put the whole task in `'...'`, also on BB's keyboard, or the inner quotes are lost. If the command itself needs `'`, use a task file.
- `A_RUN` cannot be inside `A_MAP` or `A_FN`.

`A_RUN` is not in MRS. BB adds it [during its own build](../../cmake/Mrs.cmake), so other MRS programs do not know it. [`TaskCommands.h`](../include/bb/TaskCommands.h) explains how it works.

## Behaviours

A behaviour library, a `.mrsb` file, says what BB can do to make a condition true ([MRS spec 03 §7](https://github.com/Redestroy/MRS/blob/spatial-3d/MRS_Projects/Spatial3D/spec/03_Tasks_and_Execution.md#7-the-behaviour-library)). A task does not name a behaviour. It states its start condition, and BB runs the matching behaviour until that condition is true.

BB has four behaviours of its own, in [`wait.mrsb`](../../config/behaviours/wait.mrsb): they wait for a time condition (`C_W` or `C_T`), or until [someone speaks](../../audio/README.md) (`C_?` with `audio.speech`) or [something moves](../../camera/README.md) (`camera.motion`). [`behaviours.mrst`](../../config/tasks/behaviours.mrst) is a task that uses one.

| Command | What it does |
| --- | --- |
| `behaviour load` | Reads all libraries again. Not while tasks run |
| `behaviour list` | Every library and its behaviours, with what keeps BB from using one |

BB loads every `.mrsb` file in the config folder and the [assets folder](../../network/README.md#send-files), with their subfolders, when it starts. After you send a new or changed file, use `behaviour load`.

This one shows a text on the display while a task waits. Its priority, 20, is higher than the 10 of BB's own `wait`, so BB takes this one:

```
B: B_E wait.shown C_W any 20 T_1/
T_1: T_B 0 1 0 C_1 C_2 C_3 T_1/
C_1: C_N/
C_2: C_N/
C_3: C_N/
T_1: T_A 0 1 0 C_1 C_2 A_1..3/
C_1: C_N/
C_2: C_N/
A_1: A_RUN "show 'One moment'"/
A_2: A_W 1/
A_3: A_N/
```

- **Repeats:** a behaviour starts again from its first action until the condition is true. Put an `A_W` in it, or a short command runs many times a second.
- **Commands:** `A_RUN` works as in a task. A command that still runs when the condition becomes true is ended.
- **What BB knows:** without a robot body, only time (`C_W`, `C_T`), how other tasks ended (`C_S`) and [what it hears](../../audio/README.md#world-fields) (`C_?`, `C_m`). The MRS library for drones loads too, but its behaviours need devices and values that BB does not have; `behaviour list` says so for each.
- **Mistakes:** a file with a mistake is left out as a whole. `behaviour load` and `behaviour list` say what is wrong, and so does the agent's log at the start.
- **Names:** each behaviour needs a name that no other file uses.
- **Functions:** `F_X` can name the functions built into MRS. To add one, use `HeadNode::Functions` in the `Setup` of a module.

## Code

| File | Contents |
| --- | --- |
| [`TaskReader.h`](TaskReader.h) | Makes a `TaskSet` or behaviours from text or a file. Knows nothing about running them |
| [`TaskRunner.h`](TaskRunner.h) | Hands the tasks of a `TaskSet` to the controller, and writes `Status::task`. Knows nothing about files |
| [`TaskSelector.h`](TaskSelector.h) | The selection algorithms. So far only `order`; add others here |
| [`TaskModule.cpp`](TaskModule.cpp) | The `task` commands, which join these parts |
| [`BehaviourModule.cpp`](BehaviourModule.cpp) | The `behaviour` commands: finds the libraries and gives them to the head node |

A new source of tasks makes a `TaskSet` and gives it to `TaskRunner::Load` or `Add`.
