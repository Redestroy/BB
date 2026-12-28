# Tasks

A harness for trying out sets of MRS tasks on BB. It feeds tasks to the MRS controller from outside and adds nothing to what the controller or a task can do. A task is written in the MRS text format: specs [01](https://github.com/Redestroy/MRS/blob/spatial-3d/MRS_Projects/Spatial3D/spec/01_Protocol_Grammar.md) (text), [02](https://github.com/Redestroy/MRS/blob/spatial-3d/MRS_Projects/Spatial3D/spec/02_Actions.md) (actions) and [03](https://github.com/Redestroy/MRS/blob/spatial-3d/MRS_Projects/Spatial3D/spec/03_Tasks_and_Execution.md) (tasks). [`demo.mrst`](../../config/tasks/demo.mrst) is an example that needs no devices.

```sh
bb run task load tasks/demo.mrst   # a relative path starts at the config folder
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
- BB has no MRS behaviours yet, so a task whose start condition is false fails at once. Put a wait in the actions (`A_W`), not in the start condition.
- A condition can ask how another task of the set ended: `C_S op.1 DONE`.
- Tasks come only from the local command line. BB commands inside tasks are not possible yet.

## Code

| File | Contents |
| --- | --- |
| [`TaskReader.h`](TaskReader.h) | Makes a `TaskSet` from text or a file. Knows nothing about running it |
| [`TaskRunner.h`](TaskRunner.h) | Hands the tasks of a `TaskSet` to the controller, and writes `Status::task`. Knows nothing about files |
| [`TaskSelector.h`](TaskSelector.h) | The selection algorithms. So far only `order`; add others here |
| [`TaskModule.cpp`](TaskModule.cpp) | The commands, which join these parts |

A new source of tasks, such as the network later, makes a `TaskSet` and gives it to `TaskRunner::Load` or `Add`.
