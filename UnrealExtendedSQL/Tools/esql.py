"""Extended SQL authoring CLI. Only build outputs belong in a staged game."""
import argparse
import json
import os
from pathlib import Path
import queue
import sqlite3
import subprocess
import sys
import threading
import traceback

sys.dont_write_bytecode = True

from esql_source import compile_tree, digest, encoded, manifest, parse, read_tree, require
from esql_file import ACTIONS as FILE_ACTIONS, perform as perform_file
from esql_later import Later
from esql_publish import hold_source, install, read, require_settled
from esql_work import ACTIONS, WHOLE, describe_page, execute

FOLDER_ACTIONS = "build setup_project project_from_db stage_catalog published_properties".split()  # These need no workspace.
WRITERS = ("sync", "recover", "stage_catalog", "setup_project", "project_from_db")  # A caller must not stop these halfway.


def build(source, out, world_out, manifest_out):
    require(out is not None, "Specify --out for the derived catalog")
    with hold_source(source):
        require_settled(source)
        files = read_tree(source)
    checks = []
    state, image, ddl = compile_tree(files, checks)
    spec = manifest(files)
    outputs = [(out, image), (world_out, ddl.encode()), (manifest_out, encoded(spec))]
    paths = [p.resolve() for p, _ in outputs if p is not None]
    require(len(set(paths)) == len(paths) and not any(p.is_relative_to(source) for p in paths),
            "Build outputs must be distinct and outside tracked source")
    for path, data in outputs:
        if path is not None and read(path.resolve()) != data:
            install(path, data)
    return dict(manifest=spec, files=sorted(files), digest=digest(encoded(state)), checks=checks)


def perform(action, given, work, req):
    source = given.resolve()
    require(type(req) is dict, "Request must be a JSON object")
    if action in FILE_ACTIONS:
        return perform_file(action, source, work, req)
    if action == "setup_project":
        from esql_setup import setup_project
        return setup_project(source, req["profile"], req["durable"], req["preview"], req.get("table"))
    if action == "project_from_db":
        from esql_import import project_from_db
        return project_from_db(source, req)
    if action == "stage_catalog":
        from esql_studio import stage_catalog
        return stage_catalog(source, Path(req["content"]), req["source_revision"])
    if action == "published_properties":
        with hold_source(source):
            files = read_tree(source)
        state, _, _ = compile_tree(files)
        return describe_page(req, state, files, state, "", manifest(files)["revision"], [], [], True)
    require(work is not None, "Specify --work for the local workspace")
    work = work.resolve()
    require(not work.is_relative_to(source) and not source.is_relative_to(work), "Separate tracked and local paths")
    result = execute(action, source, work, req)
    if isinstance(result, Later):
        return result
    # The editor only checks out files below the folder it opened. Return its own spelling of a subst drive,
    # a junction or a network share.
    spelled = Path(os.path.abspath(given))
    if spelled != source and type(result.get("files")) is list and action in ("sync", "preview", "status", "recover", "schema_preview", "overview"):
        result["files"] = [str(spelled / Path(path).relative_to(source)) for path in result["files"]]
    return result


def answer(call, *args):
    """Callers read one JSON object, whatever the input was. Keep the trace of a fault nobody expected."""
    try:
        result = call(*args)
        return result if isinstance(result, Later) else {"ok": True, **result}
    except Exception as exc:
        if not isinstance(exc, (OSError, ValueError, TypeError, LookupError, AttributeError, OverflowError,
                                RecursionError, sqlite3.Error, subprocess.SubprocessError)):
            traceback.print_exc()
        response = {"ok": False, "error": str(exc) or type(exc).__name__}
        if hasattr(exc, "conflicts"):
            response["conflicts"] = exc.conflicts
        return response


def serve():
    """Answer each JSON line with one JSON line until the input ends. No workspace stays locked or open between two of them.

    {"call", "action", "source", "work", "request"} starts an action, {"cancel": call} stops the slow part of a read. Requests
    run one after another. Only such slow parts run beside them, so their replies can come later than others."""
    replies = os.fdopen(os.dup(1), "wb")
    os.dup2(2, 1)  # What anything else prints must not look like a reply.
    lines, busy, slow, cancelled, writing = queue.Queue(), [None], {}, set(), threading.Lock()
    gone = threading.Event()

    def useless():
        """The editor is gone. A publication may finish, everything else would run for nobody. Each side sets its mark before it
        looks at the other one, so a request that starts in this moment is not missed."""
        return gone.is_set() and busy[0] and busy[0] not in WRITERS

    def send(identity, response):
        with writing:
            replies.write(encoded(dict(response, call=identity)))
            replies.flush()

    def finish(identity, later):
        response = answer(later)
        slow.pop(identity, None)
        send(identity, response)

    def listen():
        for line in sys.stdin.buffer:
            if line.startswith(b'{"cancel":'):
                identity = json.loads(line)["cancel"]
                cancelled.add(identity)
                if identity in slow:
                    slow[identity].cancel()
            else:
                lines.put(line)
        gone.set()
        if useless():
            os._exit(1)
        lines.put(None)

    threading.Thread(target=listen, daemon=True).start()
    while (line := lines.get()) is not None:
        def one():
            message = parse(line, float)
            busy[0] = message["action"]
            if useless():
                os._exit(1)
            require(busy[0] in FOLDER_ACTIONS and busy[0] != "build" or busy[0] in ACTIONS or busy[0] in WHOLE.split() or busy[0] in FILE_ACTIONS,
                    f"Unknown action {busy[0]}")
            return perform(busy[0], Path(message["source"]), Path(message["work"]) if message.get("work") else None, message["request"])
        try:
            identity = json.loads(line)["call"]
        except (ValueError, TypeError, LookupError):
            identity = None
        response = answer(one)
        busy[0] = None
        if not isinstance(response, Later):
            send(identity, response)
            continue
        slow[identity] = response
        if identity in cancelled:
            response.cancel()
        threading.Thread(target=finish, args=(identity, response), daemon=True).start()
    if slow:
        os._exit(0)  # Python would wait for its turn behind every step of the query that nobody needs any more.
    return 0


def main():
    if sys.argv[1:] == ["serve"]:
        return serve()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=sorted([*FOLDER_ACTIONS, *ACTIONS, *WHOLE.split(), *FILE_ACTIONS]))
    parser.add_argument("--source", required=True, type=Path)
    for opt in ("work", "request", "response", "out", "world-out", "manifest-out"):
        parser.add_argument("--" + opt, type=Path)
    args = parser.parse_args()

    def one():
        if args.action == "build":
            return build(args.source.resolve(), args.out, args.world_out, args.manifest_out)
        return perform(args.action, args.source, args.work,
                       parse(args.request.read_text(encoding="utf-8-sig"), float) if args.request else {})
    response = answer(one)
    if isinstance(response, Later):
        response = answer(response)
    if args.response:
        install(args.response, encoded(response))
    else:
        sys.stdout.buffer.write(encoded(response))
    return 0 if response["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
