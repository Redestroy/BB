# Commands in plain words

`do` takes a text in plain words and lets a language model turn it into BB commands:

```sh
bb run do "look serious and say hello on the screen"
> emote serious
> show hello
```

It works the same on BB's keyboard and [over the network](../network/README.md) with a key that may control BB.

## Set it up

1. Install [Ollama](https://ollama.com) on a computer with a graphics card and get the model: `ollama pull qwen3.5:9b`. It needs about 6 GB of graphics memory; `qwen3.5:4b` needs less and makes more mistakes.
2. Ollama only answers its own computer until you set `OLLAMA_HOST`. It has no login, so let only BB's address through that computer's firewall.
3. Put the address in [`llm.local.conf`](../config/README.md#llmconf). No restart is needed.

## What it may do

- **At once:** `show`, `play`, `emote`, `scan`, `status`, `help`, `behaviour list` and `task start`, `pause`, `resume` and `stop`.
- **After your `yes`:** `tree`, `task list`, `exec`, `api`, `task load`, `task select` and `behaviour load`. If one command of a text needs it, all of them wait.
- **Never:** everything else.

`yes` has to be the next command from the same input (terminal, keyboard or network), within 60 seconds. The lists are in [`llm.conf`](../config/llm.conf).

At most five commands come from one text, and they stop at the first that fails. A question, or a text that fits no command, runs nothing. A text that is only the name of a command, such as `do status`, needs no model.

## When the model is off

Before each request BB asks the server which models it has. That tells whether the model can be reached, not whether its computer is on, and it loads nothing into graphics memory. After a second without an answer, or when the request itself fails, BB goes to the next backend in the list, or says why there was no answer.

So to keep graphics memory for something else, quit Ollama. While it runs, the next `do` loads the model again.

## Paid services

Claude, Gemini and OpenRouter are in [`llm.conf`](../config/llm.conf). By default `do` uses Claude Haiku when the local model does not answer. Each needs a key of its own; a Claude or Google subscription does not include one.

1. Make a key on the provider's page, set a monthly limit there and turn automatic top-up off.
2. Put it in the file that `key_file` names, as the user who runs BB. This keeps it out of the shell's history:

```sh
mkdir -p ~/.config/bb/llm && cd ~/.config/bb/llm
(umask 077; cat > claude.key)        # type the line, then Enter and Ctrl-D
```

| File | Line |
| --- | --- |
| `claude.key` | `x-api-key: KEY` |
| `gemini.key`, `openrouter.key` | `Authorization: Bearer KEY` |

Without its key file, a backend is passed over. To use one for `do`, name it in `[route command]`.

- **Limits:** $0.25 a day, $10 a month and 10 requests a minute, for each paid backend. Before a request BB adds the most it can cost to what was used. If that goes over a limit, BB does not send it and goes to the next backend.
- **Usage:** `bb run llm usage` shows today and this month. BB logs the time, backend, model, tokens and cost of each request in `~/.local/state/bb`, one file for each month, but never the text.
- **Estimates:** BB counts with the prices in `llm.conf`. The provider's page has the exact costs, and its limit is the second stop. If the log cannot be written, BB sends nothing to a paid backend.

## What a model gets to know

The text, the commands it may use, and the names of faces, audio files, task files, programs and APIs. A backend with `private = yes` also gets the names of displays and speakers. What a command prints never goes to a model.

## Code

`bb-agent` starts `bb-llm` for each request, so that waiting for a model holds nothing up. [`Request.h`](src/Request.h) has the format between the two. [`Usage.h`](src/Usage.h) is the log and the limits. The agent checks every command again before it runs it ([`LlmModule.cpp`](../agent/llm/LlmModule.cpp)).

[`trial/`](trial/) has 75 test phrases and a script that tries them on a model, without running anything. `qwen3.5:9b` on an RTX 4060 got 57 of the 60 English ones right, in 0.6 seconds each, and 13 of the 15 Latvian ones.

```sh
python trial/try-model.py qwen3.5:9b
```

`trial/prompt.json` is what BB tells the model. After a change to it, make it again in `trial/` with `bb-llm --prompt < request.txt > prompt.json`; a test fails when it is out of date.
