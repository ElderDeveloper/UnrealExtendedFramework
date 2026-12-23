"""Extended SQL authoring CLI. Only build outputs belong in a staged game."""
import argparse
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import traceback

sys.dont_write_bytecode = True

from esql_source import compile_tree, digest, encoded, manifest, parse, read_tree, require
from esql_publish import hold_source, install, read, require_settled


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("build init page edit preview handoff sync status recover export import discard "
                                           "undo redo schema_info schema_preview schema_apply json_tree json_edit paste properties "
                                           "visual_info visual_compile visual_save query_info query_run relationships "
                                           "setup_project published_properties path_review stage_catalog profile_table suggest_columns apply_suggestions").split())
    parser.add_argument("--source", required=True, type=Path)
    for opt in ("work", "request", "response", "out", "world-out", "manifest-out"):
        parser.add_argument("--" + opt, type=Path)
    args = parser.parse_args()
    source = args.source.resolve()
    try:
        req = parse(args.request.read_text(encoding="utf-8-sig")) if args.request else {}
        require(type(req) is dict, "Request must be a JSON object")
        if args.action == "setup_project":
            from esql_setup import setup_project
            result = setup_project(source, req["profile"], req["durable"], req["preview"])
        elif args.action == "stage_catalog":
            from esql_studio import stage_catalog
            result = stage_catalog(source, Path(req["content"]), req["source_revision"])
        elif args.action == "published_properties":
            from esql_work import describe_page
            with hold_source(source):
                files = read_tree(source)
            state, _, _ = compile_tree(files)
            result = describe_page(req, state, files, state, "", manifest(files)["revision"], [], [], True)
        elif args.action == "build":
            require(args.out is not None, "Specify --out for the derived catalog")
            with hold_source(source):
                require_settled(source)
                files = read_tree(source)
            checks = []
            state, image, ddl = compile_tree(files, checks)
            spec = manifest(files)
            outputs = [(args.out, image), (args.world_out, ddl.encode()), (args.manifest_out, encoded(spec))]
            paths = [p.resolve() for p, _ in outputs if p is not None]
            require(len(set(paths)) == len(paths) and not any(p.is_relative_to(source) for p in paths),
                    "Build outputs must be distinct and outside tracked source")
            for path, data in outputs:
                if path is not None and read(path.resolve()) != data:
                    install(path, data)
            result = dict(manifest=spec, files=sorted(files), digest=digest(encoded(state)), checks=checks)
        else:
            from esql_work import execute
            require(args.work is not None, "Specify --work for the local workspace")
            work = args.work.resolve()
            require(not work.is_relative_to(source) and not source.is_relative_to(work), "Separate tracked and local paths")
            result = execute(args.action, source, work, req)
            # The editor only checks out files below the folder it opened. Return its own spelling of a subst drive,
            # a junction or a network share.
            given = Path(os.path.abspath(args.source))
            if given != source and "files" in result:
                result["files"] = [str(given / Path(path).relative_to(source)) for path in result["files"]]
        response = {"ok": True, **result}
    except Exception as exc:
        # Callers read one JSON object, whatever the input was. Keep the trace of a fault nobody expected.
        if not isinstance(exc, (OSError, ValueError, TypeError, LookupError, AttributeError, OverflowError,
                                RecursionError, sqlite3.Error, subprocess.SubprocessError)):
            traceback.print_exc()
        response = {"ok": False, "error": str(exc) or type(exc).__name__}
        if hasattr(exc, "conflicts"):
            response["conflicts"] = exc.conflicts
    if args.response:
        install(args.response, encoded(response))
    else:
        sys.stdout.buffer.write(encoded(response))
    return 0 if response["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
