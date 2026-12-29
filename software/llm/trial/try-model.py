#!/usr/bin/env python3
"""Tries how well a model turns plain text into BB commands. Nothing is run: the answers are only compared.

  python try-model.py qwen3.5:4b qwen3.5:9b --out results.json

Needs Python 3.8 or newer and an OpenAI-style server, by default Ollama on this computer. Uses no keys.
"""
import argparse
import json
import os
import re
import statistics
import time
import urllib.request

parser = argparse.ArgumentParser()
parser.add_argument("models", nargs="+")
parser.add_argument("--url", default="http://127.0.0.1:11434/v1")
parser.add_argument("--effort", default="none", help="reasoning_effort, or 'default' to leave it out")
parser.add_argument("--phrases", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "phrases.json"))
parser.add_argument("--out", help="file for every answer, as JSON")
options = parser.parse_args()

with open(options.phrases, encoding="utf-8") as file:
    data = json.load(file)

system = """You turn what a person says to the robot BB into BB commands. Reply with JSON only.
kind "commands": the person wants something the commands below can do. List them in order, at most 5.
kind "question": a general question that no command answers.
kind "unclear": BB has no command for it, or you cannot tell what is meant. Never pick a command that only seems close.
"commands" is empty unless kind is "commands". "args" holds only the arguments, as separate texts; leave out optional ones that were not asked for.

Commands:
""" + "\n".join(f"{name} {usage}: {text}".replace(" :", ":") for name, usage, text in data["commands"]) + "\n\nValid names:\n" + "\n".join(
    f"{kind}: {', '.join(names)}" for kind, names in data["names"].items())

schema = {
    "type": "object",
    "properties": {
        "kind": {"type": "string", "enum": ["commands", "question", "unclear"]},
        "commands": {"type": "array", "items": {
            "type": "object",
            "properties": {"name": {"type": "string", "enum": [c[0] for c in data["commands"]]},
                           "args": {"type": "array", "items": {"type": "string"}}},
            "required": ["name", "args"], "additionalProperties": False}},
    },
    "required": ["kind", "commands"], "additionalProperties": False,
}


def plain(text):
    return re.sub(r"\s+", " ", re.sub(r"[\"'!?,]|\.(?=\s|;|$)", "", text)).strip().lower()


def ask(model, text):
    body = {"model": model, "temperature": 0, "max_tokens": 1000,
            "messages": [{"role": "system", "content": system}, {"role": "user", "content": text}],
            "response_format": {"type": "json_schema", "json_schema": {"name": "bb", "strict": True, "schema": schema}}}
    if options.effort != "default":
        body["reasoning_effort"] = options.effort
    request = urllib.request.Request(options.url + "/chat/completions", json.dumps(body).encode(),
                                     {"Content-Type": "application/json"})
    start = time.monotonic()
    with urllib.request.urlopen(request, timeout=300) as reply:
        answer = json.load(reply)
    return answer["choices"][0]["message"]["content"], time.monotonic() - start, answer.get("usage", {})


report = {}
for model in options.models:
    _, first, _ = ask(model, "Hello")  # loads the model; not counted
    rows = []
    for language, text, expected in data["phrases"]:
        got, seconds, usage = "", 0.0, {}
        try:
            raw, seconds, usage = ask(model, text)
            reply = json.loads(raw)
            got = reply["kind"]
            if got == "commands":
                got = "; ".join(" ".join([c["name"], *c["args"]]).strip() for c in reply["commands"]) or "no command"
        except Exception as error:  # noqa: BLE001, any failure is a wrong answer
            got = f"error: {error}"
        rows.append({"language": language, "text": text, "expected": expected, "got": got,
                     "ok": plain(got) in [plain(e) for e in expected], "seconds": round(seconds, 2),
                     "in": usage.get("prompt_tokens", 0), "out": usage.get("completion_tokens", 0)})
    report[model] = {"first_load_seconds": round(first, 1), "rows": rows}
    print(f"\n{model}: first answer with loading {first:.1f} s")
    for language in ("en", "lv"):
        part = [r for r in rows if r["language"] == language]
        times = sorted(r["seconds"] for r in part)
        print(f"  {language}: {sum(r['ok'] for r in part)} of {len(part)} right, median {statistics.median(times):.2f} s, "
              f"slowest {times[-1]:.2f} s, tokens in {statistics.mean(r['in'] for r in part):.0f}, "
              f"out {statistics.mean(r['out'] for r in part):.0f}")
    for r in rows:
        if not r["ok"]:
            print(f"  WRONG [{r['language']}] {r['text']}\n        got: {r['got']}\n        expected: {' OR '.join(r['expected'])}")

if options.out:
    with open(options.out, "w", encoding="utf-8") as file:
        json.dump(report, file, ensure_ascii=False, indent=1)
