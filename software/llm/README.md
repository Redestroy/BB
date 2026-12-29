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

## What a model gets to know

The text, the commands it may use, and the names of faces, audio files, task files, programs and APIs. A backend with `private = yes` also gets the names of displays and speakers. What a command prints never goes to a model.

## Code

`bb-agent` starts `bb-llm` for each request, so that waiting for a model holds nothing up. [`Request.h`](src/Request.h) has the format between the two. The agent checks every command again before it runs it ([`LlmModule.cpp`](../agent/llm/LlmModule.cpp)).

[`trial/`](trial/) has 75 test phrases and a script that tries them on a model, without running anything. `qwen3.5:9b` on an RTX 4060 got 57 of the 60 English ones right, in 0.6 seconds each, and 13 of the 15 Latvian ones.

```sh
python trial/try-model.py qwen3.5:9b
```

`trial/prompt.json` is what BB tells the model. After a change to it, make it again in `trial/` with `bb-llm --prompt < request.txt > prompt.json`; a test fails when it is out of date.
