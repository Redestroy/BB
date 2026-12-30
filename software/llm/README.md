# Commands and questions in plain words

`do` takes a text in plain words and lets a language model turn it into BB commands:

```sh
bb run do "look serious and say hello on the screen"
> emote serious
> show hello
```

It works the same on BB's keyboard and [over the network](../network/README.md) with a key that may control BB.

`ask` answers a question. The answer is printed and shown on the display:

```sh
bb run ask "why is the sky blue?"
```

An answer is only text, which BB never runs. Each question stands alone: BB does not remember the one before. It gets no command output and no names, only the question.

[`look QUESTION`](../camera/README.md#ask-about-a-picture) asks about what BB's camera sees. `do "what is on the table?"` does the same.

## Set it up

1. Install [Ollama](https://ollama.com) on a computer with a graphics card and get the model: `ollama pull qwen3.5:9b`. It needs about 6 GB of graphics memory; `qwen3.5:4b` needs less and makes more mistakes.
2. Ollama only answers its own computer until you set `OLLAMA_HOST`. It has no login, so let only BB's address through that computer's firewall.
3. Put the address in [`llm.local.conf`](../config/README.md#llmconf). No restart is needed.

## What it may do

- **At once:** `show`, `play`, `emote`, `look`, `photo`, `warn`, `scan`, `status`, `help`, `behaviour list` and `task start`, `pause`, `resume` and `stop`.
- **After your `yes`:** `tree`, `task list`, `exec`, `api`, `task load`, `task select`, `behaviour load` and `investigate`. If one command of a text needs it, all of them wait.
- **Never:** everything else.

`yes` has to be the next command from the same input (terminal, keyboard or network), within 60 seconds. The lists are in [`llm.conf`](../config/llm.conf).

At most five commands come from one text, and they stop at the first that fails. A question, or a text that fits no command, runs nothing. A text that is only the name of a command, such as `do status`, needs no model.

## Which model answers

| Request | Backends, in this order |
| --- | --- |
| `do` | `local`, then `haiku` |
| `ask` | `local`, then `haiku` |
| `ask` with a complex question | `haiku`, then `local` |

A question is complex when it has two of these signs: longer than 400 characters (longer than 1500 counts twice), three or more sentences, a word such as "explain" or "compare", code or a list. A question with "how do I", "how can I", "how to" or "step by step" is always complex, because the local model made mistakes in instructions. All of this is in [`llm.conf`](../config/README.md#llmconf).

To choose by hand:

- `ask --model haiku TEXT` and `do --model haiku TEXT` use only that model, for this one request.
- `llm use question haiku` changes the first choice for every `ask`, also after a restart, until `llm use question default`. `command` and `complex` work the same. `llm use` shows what is used now.

## When the model is off

Before each request BB asks the server which models it has. That tells whether the model can be reached, not whether its computer is on, and it loads nothing into graphics memory. After a second without an answer, or when the request itself fails, BB goes to the next backend in the list, or says why there was no answer.

So to keep graphics memory for something else, quit Ollama. While it runs, the next `do` or `ask` loads the model again.

## Paid services

Claude, Gemini and OpenRouter are in [`llm.conf`](../config/llm.conf). By default Claude Haiku answers complex questions, and everything else when the local model does not answer. Each needs a key of its own; a Claude or Google subscription does not include one.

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

Without its key file, a backend is passed over. To use one by default, name it in a `[route ...]` section.

- **Limits:** $0.25 a day, $10 a month and 10 requests a minute, for each paid backend. Before a request BB adds the most it can cost to what was used. If that goes over a limit, BB does not send it and goes to the next backend.
- **Speech:** what OpenRouter gets from [`listen`](../voice/README.md) counts toward its limits too.
- **Usage:** `bb run llm usage` shows today and this month. BB logs the time, backend, model, tokens and cost of each request in `~/.local/state/bb`, one file for each month, but never the text.
- **Estimates:** BB counts with the prices in `llm.conf`. The provider's page has the exact costs, and its limit is the second stop. If the log cannot be written, BB sends nothing to a paid backend.

## What a model gets to know

For `do`: the text, the commands it may use, and the names of faces, audio files, task files, programs, APIs, tools for photos and warnings. A backend with `private = yes` also gets the names of displays and speakers. What a command prints never goes to a model.

A picture goes only to a backend with `private = yes`, unless you name another one with [`investigate --model`](../camera/README.md#with-a-cloud-model).

## Code

`bb-agent` starts `bb-llm` for each request, so that waiting for a model holds nothing up. [`Request.h`](src/Request.h) has the format between the two. [`Usage.h`](src/Usage.h) is the log and the limits. The agent checks every command again before it runs it ([`LlmModule.cpp`](../agent/llm/LlmModule.cpp)).

[`trial/`](trial/) has 89 test phrases and a script that tries them on a model, without running anything. `qwen3.5:9b` on an RTX 4060 got 67 of the 72 English ones right, in 0.6 seconds each, and 14 of the 17 Latvian ones.

```sh
python trial/try-model.py qwen3.5:9b
```

`trial/prompt.json` is what BB tells the model. After a change to it, make it again in `trial/` with `bb-llm --prompt < request.txt > prompt.json`; a test fails when it is out of date.
