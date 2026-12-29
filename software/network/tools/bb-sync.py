#!/usr/bin/env python3
"""Sends a folder of audio, tasks and other files to BB, and only what changed in it.

    python bb-sync.py FOLDER --to BB [--watch] [--delete]

It needs Python 3.6 or newer and nothing else. The key and BB's certificate are the files `key` and `bb.crt` in the
folder .bb of your home folder. software/network/README.md in the BB repository explains how to get them.
"""
import argparse
import hashlib
import http.client
import json
import os
import ssl
import sys
import time
import urllib.parse

MAX_SIZE = 50 * 1024 * 1024  # bytes in a file; bb-network has the same limit
SKIP = {"desktop.ini", "thumbs.db"}  # what Windows puts into folders
LOOK = 3  # seconds between looks at the folder with --watch
COMPARE = 600  # seconds after which --watch also asks BB again what it has


class SyncError(Exception):
    """Something that stops the whole run, such as no connection. The text is for the user."""


class Refused(SyncError):
    """BB said no to one request."""

    def __init__(self, status, message):
        super().__init__(message)
        self.status = status


class BB:
    def __init__(self, host, port, key_file, certificate):
        self.host, self.port = host, port
        try:
            with open(key_file, "rb") as file:
                data = file.read()
            # `>` in Windows PowerShell writes UTF-16.
            self.key = data.decode("utf-16" if data[:2] == b"\xff\xfe" else "utf-8-sig", "replace").strip()
        except OSError as error:
            raise SyncError(f"cannot read the key: {error}") from None
        if not self.key or not all("!" <= c <= "~" for c in self.key):
            raise SyncError(f"{key_file} must hold only the key that 'bb key add' printed, saved as plain text")
        try:
            self.context = ssl.create_default_context(cafile=certificate)
        except OSError as error:
            raise SyncError(f"cannot use BB's certificate {certificate}: {error}") from None

    def ask(self, method, path, body=None, size=0):
        connection = http.client.HTTPSConnection(self.host, self.port, timeout=60, context=self.context)
        headers = {"Authorization": "Bearer " + self.key}
        if body is not None:
            headers["Content-Length"] = str(size)
            headers["Content-Type"] = "application/octet-stream"
        try:
            try:
                connection.request(method, path, body, headers)
            except (ConnectionError, ssl.SSLEOFError):
                pass  # BB may refuse a file before all of it is sent; its answer says why
            answer = connection.getresponse()
            status, text = answer.status, answer.read()
        except (OSError, http.client.HTTPException) as error:
            raise SyncError(f"no answer from BB at {self.host}:{self.port}: {error or type(error).__name__}") from None
        finally:
            connection.close()
        try:
            result = json.loads(text)
        except ValueError:
            raise SyncError(f"{self.host}:{self.port} does not answer like BB (HTTP status {status})") from None
        if status != 200:
            raise Refused(status, result.get("message", f"HTTP status {status}"))
        return result

    def files(self):
        return {file["path"]: file["sha256"] for file in self.ask("GET", "/v1/assets")["files"]}

    def send(self, path, full):
        with open(full, "rb") as file:
            size = os.fstat(file.fileno()).st_size
            if size > MAX_SIZE:
                raise Refused(413, f"a file can have at most {MAX_SIZE >> 20} MB")
            try:
                self.ask("PUT", "/v1/assets/" + urllib.parse.quote(path), file, size)
            except Refused:
                raise
            except SyncError as error:
                # When BB refuses a file halfway, its answer can get lost. The other files may still go through.
                raise Refused(0, f"{error}; if only this file fails, BB may have no room for it") from None

    def delete(self, path):
        self.ask("DELETE", "/v1/assets/" + urllib.parse.quote(path))


def scan(folder):
    """Every file in the folder: its path on BB -> (full path, size, time of the last change)."""

    def fail(error):
        raise SyncError(f"cannot read the folder: {error}")

    found = {}
    for top, folders, files in os.walk(folder, onerror=fail):
        folders[:] = sorted(name for name in folders if not name.startswith("."))
        for name in sorted(files):
            if name.startswith(".") or name.lower() in SKIP:
                continue
            full = os.path.join(top, name)
            try:
                info = os.stat(full)
            except OSError:
                continue  # deleted a moment ago
            # Through bytes, because Python 3.6 reads names as ASCII where no language is set.
            path = os.fsencode(os.path.relpath(full, folder)).decode("utf-8", "replace").replace(os.sep, "/")
            found[path] = (full, info.st_size, info.st_mtime_ns)
    return found


def hash_file(full):
    digest = hashlib.sha256()
    with open(full, "rb") as file:
        for data in iter(lambda: file.read(1 << 20), b""):
            digest.update(data)
    return digest.hexdigest()


def say(text, error=False):
    stream = sys.stderr if error else sys.stdout
    if stream:  # pythonw has none
        # A name can have letters that the console cannot show.
        encoding = stream.encoding or "ascii"
        text = text.encode(encoding, "replace").decode(encoding)
        print(time.strftime("%H:%M:%S ") + text, file=stream, flush=True)


def sync(bb, local, hashes, delete):
    """Makes BB's files match. `hashes` remembers what was read, by size and time. Returns whether all of it worked."""
    remote = bb.files()
    ok, sent, deleted = True, 0, 0
    # First, so that there is room for the new files. An empty folder is more likely a mistake or a missing drive.
    if delete and not local and remote:
        say("the folder is empty, so nothing is deleted on BB", error=True)
    elif delete:
        for path in sorted(set(remote) - set(local)):
            try:
                bb.delete(path)
                deleted += 1
                say(f"deleted {path}")
            except Refused as error:
                if error.status in (401, 403, 429):
                    raise
                say(f"cannot delete {path}: {error}", error=True)
                ok = False
    for path, (full, size, changed) in local.items():
        try:
            if hashes.get(path, (None, None))[0] != (size, changed):
                hashes[path] = ((size, changed), hash_file(full))
            if remote.get(path) == hashes[path][1]:
                continue
            bb.send(path, full)
            sent += 1
            say(f"sent {path}")
        except Refused as error:
            if error.status in (401, 403, 429):
                raise
            say(f"cannot send {path}: {error}", error=True)
            ok = False
        except OSError as error:
            say(f"cannot read {path}: {error}", error=True)
            ok = False
    say(f"{sent} sent, {deleted} deleted, {len(local)} in the folder" + ("" if ok else "; not all of it worked"))
    return ok


def watch(bb, folder, delete):
    hashes = {}
    done = seen = None  # what the folder was like at the last sync, and at the last look
    synced, wait, retry, last_error = 0.0, LOOK, 0.0, ""
    say(f"watching {folder}; Ctrl-C ends this")
    while True:
        try:
            now = scan(folder)
            # Wait until two looks are the same: a file may still be being written.
            due = now != done or time.monotonic() - synced > COMPARE
            if now == seen and due and time.monotonic() >= retry:
                ok = sync(bb, now, hashes, delete)
                synced, last_error = time.monotonic(), ""
                done = now if ok else None
                wait = LOOK if ok else min(wait * 2, 300)
                retry = time.monotonic() + (0 if ok else wait)
            seen = now
        except SyncError as error:
            if str(error) != last_error:
                say(f"{error}; trying again", error=True)
            last_error = str(error)
            wait = min(wait * 2, 60)
            retry = time.monotonic() + wait
        time.sleep(LOOK)


def main():
    home = os.path.join(os.path.expanduser("~"), ".bb")
    parser = argparse.ArgumentParser(description="Sends a folder to BB, and only what changed in it.")
    parser.add_argument("folder", help="the folder; a file a/b.wav in it is assets/a/b.wav for BB's commands")
    parser.add_argument("--to", required=True, metavar="BB", help="BB's address or name")
    parser.add_argument("--port", type=int, default=8443)
    parser.add_argument("--key", default=os.path.join(home, "key"), help="the file with the key; else %(default)s")
    parser.add_argument("--cert", default=os.path.join(home, "bb.crt"), help="BB's bb.crt; else %(default)s")
    parser.add_argument("--watch", action="store_true", help="keep running, and send each change")
    parser.add_argument("--delete", action="store_true", help="also delete files on BB that are not in the folder")
    options = parser.parse_args()
    try:
        if not os.path.isdir(options.folder):
            raise SyncError(f"there is no folder {options.folder}")
        bb = BB(options.to, options.port, options.key, options.cert)
        if options.watch:
            watch(bb, options.folder, options.delete)
        return 0 if sync(bb, scan(options.folder), {}, options.delete) else 1
    except SyncError as error:
        print(f"bb-sync: {error}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        return 0


if __name__ == "__main__":
    sys.exit(main())
