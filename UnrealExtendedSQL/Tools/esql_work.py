"""The CLI and the Unreal workbench share one retained base, draft and reconciliation path."""
from contextlib import closing, contextmanager
from importlib import import_module
import json
import sqlite3

import esql_cache as cache
from esql_checks import links
from esql_live import Live, is_rows, possible
from esql_publish import (BASE, DB_FILES, DRAFT, fingerprint, hold_database, hold_source, inspect, install, lock_file, publish,
                          read, recover, require_settled, status, sweep)
import esql_rows as rows
import esql_schema as schema
from esql_cache import manifest
from esql_source import build, digest, encoded, fork, inserts, parse, require, rows_path, work_image

# Every action is a function do_<action>(session) in the module named here. To add one, write it and add its name.
# A read returns its reply. An edit changes session.state or session.files, and what it returns is added to the reply.
READS = dict(
    esql_work="init page properties discard",
    esql_projection="projection_open",
    esql_rows="row_references",
    esql_design="schema_info",
    esql_exchange="export import_preview",
    esql_json="json_tree",
    esql_relationships="relationships",
    esql_references="path_review",
    esql_studio="profile_table suggest_columns",
    esql_contract="contract_text",
    esql_query="visual_info visual_compile query_info query_run",
    esql_policy="policy_data",
    esql_preview="query_preview query_cost",
    esql_review="overview changes file_read validate export_file migration_run release_info")
EDITS = dict(
    esql_work="undo redo",
    esql_projection="projection_apply",
    esql_rows="edit row_apply",
    esql_design="schema_preview schema_apply table_rename table_drop",
    esql_exchange="import",
    esql_json="json_edit paste",
    esql_studio="apply_suggestions",
    esql_query="visual_save",
    esql_preview="query_save",
    esql_review="file_save change_revert",
    esql_merge="resolve")
WHOLE = "status recover handoff sync preview merge"  # These handle the workspace itself.
EDITED = {name for names in EDITS.values() for name in names.split()}
ACTIONS = {name: (module, edits) for table, edits in ((READS, False), (EDITS, True)) for module, names in table.items()
           for name in names.split()}


STATE = b',"state":'


def checkpoint(state, files, image):
    """The same bytes as encoding all four at once, without encoding a large state twice."""
    body = cache.body(state)
    head = encoded(dict(digest=digest(body), format=2, image=digest(image), manifest=manifest(files)))
    return head[:-2] + STATE + body[:-1] + b"}\n"


def retained(data):
    """Read the base. Its digest covers the exact text of the state, so encode it again only if somebody reformatted it."""
    base = json.loads(data)
    require(base["digest"] == digest(data.partition(STATE)[2][:-2] + b"\n") or
            base["digest"] == digest(encoded(base["state"])), "Damaged retained base")
    return base


def pack(state, base):
    """Store only the rows between the first and the last difference from the retained base."""
    tables = {}
    for table, info in state["tables"].items():
        info = dict(info)  # The caller goes on to give a changed table another list of rows.
        if table in base["tables"]:
            kept, _, info = rows.split(base["tables"][table], info)
            info["kept"] = kept
        tables[table] = info
    return dict(state, tables=tables)


def unpack(state, base):
    tables = {}
    for table, info in state["tables"].items():
        if "kept" in info:
            (start, end), rows = info["kept"], base["tables"][table]["rows"]
            info = dict(info, rows=rows[:start] + info["rows"] + rows[len(rows) - end:])
            del info["kept"]
        tables[table] = info
    return dict(state, tables=tables)


def history(frames, frame):
    # A bulk paste or a whole schema migration is one undo step. Budget snapshots
    # together so each finite draft cannot grow without bound as editing continues.
    result, size = [], 0
    for item in reversed(frames[-15:] + [frame]):
        size += len(encoded(item))
        if result and size > 8 * 1024**2:
            break
        result.insert(0, item)
    return result


def complete(state, tracked):
    """A workspace from before world rows has none of them. Nobody could edit them there, so they are as in the source."""
    if any(info.get("storage") == "world" for info in state["tables"].values()):
        return state
    world = {t: info for t, info in tracked["tables"].items() if info.get("storage") == "world"}
    own = {row[1] for row in state["schema"]}
    added = [row for row in tracked["schema"] if row[2] in world and row[1] not in own]
    return dict(schema=sorted(state["schema"] + added, key=lambda row: row[:2]), tables={**state["tables"], **world})


def modern(frame, files, state):
    """A draft of an earlier version lists designs, graphs and suggestions. Now it holds the files they make."""
    from esql_design import describe_columns, edit_profile, list_table
    from esql_query import visual_sources
    from esql_studio import apply_metadata
    result = dict(files)
    for table, design in sorted(frame.get("designs", {}).items()):
        describe_columns(result, design, table if table in schema.owners(files) else "", {f["name"]: f["name"] for f in design["columns"]})
        edit_profile(result, lambda profile: list_table(profile, table, "catalog"))
        result[f"schema/{table}.generated.sql"] = schema.generated(design, schema.owners(result))
    result = visual_sources(apply_metadata(result, frame.get("accepted", {})), state, frame.get("visuals", {}))
    return dict(state=frame["state"], files=difference(files, result), moves={})


def difference(before, after):
    """What a draft stores of the source files. Generated rows live in its state, only the header of a new file does not."""
    return {path: [before.get(path), after.get(path)] for path in sorted(before.keys() | after.keys())
            if before.get(path) != after.get(path) and not (is_rows(path) and path in before)}


def structural(path):
    return path == "profile.json" or path.startswith(("schema/", "views/"))


def texts(s, tracked, merged):
    """Every file that the draft stands for."""
    result = dict(s.files)
    owned = {rows_path(table, info): (table, info) for table, info in merged["tables"].items()}
    for path in [p for p in result if is_rows(p) and p not in owned]:
        del result[path]
    for path, (table, info) in owned.items():
        before = tracked["tables"].get(table)
        if before is info or before == info or info.get("seeded") and table in s.moves:
            continue  # A script fills a seeded table again, also after a change to its columns.
        reason = rows.locked(s, table)
        require(not reason, f"{table} cannot be edited. {reason}")
        text = rows.header(s.files.get(path, "")) + inserts(table, info)
        if text:
            result[path] = text
        else:
            result.pop(path, None)
    return result


def rebuild(s, tracked, merged, structure=False):
    """Compile the draft from text alone, and refuse it if the text does not say what the draft holds."""
    for table, info in merged["tables"].items():
        if info["rows"] is not tracked["tables"].get(table, {}).get("rows"):
            rows.drop_negative_zero(info)
    result = texts(s, tracked, merged)
    built = build(result)
    if structure:
        merged["schema"] = built.state["schema"]
    expected = merged
    if "seeds/world.sql" in result:
        # A catalog edit can change the rows calculated by the world seed. They are
        # build outputs, so keep them out of the draft and its undo/merge history.
        # Never exempt an authored edit, a changed schema or a rows file.
        expected = dict(merged, tables=dict(merged["tables"]))
        for table, info in merged["tables"].items():
            if info.get("storage") != "world" or rows_path(table, info) in result:
                continue
            fresh = built.state["tables"].get(table)
            if (fresh and (info.get("seeded") or fresh.get("seeded"))
                    and info == tracked["tables"].get(table) and rows.shape_of(info) == rows.shape_of(fresh)):
                expected["tables"][table] = fresh
    require(built.state == expected, "Rebuild differs from intended schema or typed rows. No files published")
    return result, built


def decorate(result, state, files, req):
    result["profile"] = parse(files["profile.json"])["id"]
    result["candidate_metadata"] = schema.metadata(files, state)
    if req.get("include_candidate"):
        result["candidate"] = state
        if req.get("candidate_tables") == "declared":  # Only these have a column that Unreal itself has to check.
            result["candidate"] = dict(state, tables={t: info for t, info in state["tables"].items() if any(
                c.get("type") not in (None, "json") for c in result["candidate_metadata"][t]["columns"].values())})
        result["candidate_digest"] = digest(cache.body(state))
    return result


def describe_page(req, state, files, base, sql, revision, undo, redo, all_tables=False, view=None, shown=None):
    result = decorate(dict(revision=revision, can_undo=bool(undo), can_redo=bool(redo)), state, files, req)

    def context(table, shown=None):
        info = state["tables"][table]
        original = base["tables"].get(table)
        saved = []
        if original and original["keys"] == info["keys"] and info["keys"]:
            # The caller marks the rows it shows. A page does not need the keys of all others.
            saved = [rows.key(row, original) for row in original["rows"]] if shown is None else [
                values for values in (rows.key(row, info) for row in shown) if rows.place(original, values) >= 0]
        return dict(metadata=result["candidate_metadata"][table], saved_keys=saved)

    if all_tables:
        tables = sorted(state["tables"])
        result["pages"] = [dict(state["tables"][t], table=t, tables=tables, **context(t)) for t in tables]
        if req.get("include_links"):
            from esql_relationships import validate as validate_relationships
            found = result["links"] = []
            validate_relationships(state, files, visitor=lambda target, value, where, _:
                                   found.append(dict(table=target, key=[rows.cell(value)], location=where)))
    else:
        result.update(rows.page(req, state, sql, bool(sql), view, shown))
        if not view:
            result.update(context(result["table"], result["rows"]))
        if "only" in req:
            result = rows.narrow(result, req["only"])
    return result


def execute(action, source, work, req, after_replace=None):
    require(action in ACTIONS or action in WHOLE.split(), f"Unknown action {action}")
    work.mkdir(parents=True, exist_ok=True)
    with lock_file(work / ".lock", create=True):
        if action == "status":
            return status(source, work)
        for folder in (work, work / "base", work / "drafts", work / "exchange"):
            sweep(folder)
        if action == "recover":
            with hold_source(source), hold_database(work) as data:
                return recover(source, work, req, data, after_replace)
        waiting = status(source, work)
        if waiting["pending"] and action == "overview":
            return waiting
        require(not waiting["pending"], "Recover the interrupted publication before reopening")
        with hold_database(work) as data:
            if action == "handoff":
                require(data.fingerprints()["work.db"], "Initialize the working database first")
                return dict(path=str(work / "work.db"), draft=(work / DRAFT).exists())
            with hold_source(source):
                if action in ("projection_open", "projection_apply"):
                    require_settled(source, work)
                files = cache.tree(source)
            spec = manifest(files)
            if action in ("init", "overview", "projection_open") and not (work / BASE).exists():
                require(not any(data.fingerprints().values()) and not (work / DRAFT).exists(),
                        "Missing retained base. Never rebuild over an unpublished working file")
                built = build(files)
                image = work_image(built)
                updates = {"work.db": image, BASE: checkpoint(built.state, files, image)}
                publish(source, work, req, files, data, updates, spec["revision"], after_replace)
                data["work.db"] = image
            require((work / BASE).exists(), "Retained base is missing. Recover it before reconciling")
            require((work / BASE).resolve() == work / BASE, f"Refusing a linked path {work / BASE}")
            base = cache.base(work, work / BASE, retained)
            require(spec["id"] == base["manifest"]["id"], "Different profile")
            local = inspect(data, req["recovered"], base) if "recovered" in req else cache.local(
                work, data.fingerprints(), base, lambda: inspect(data, None, base))
            result = Session(source, work, req, data, local, files, spec, base, after_replace).run(action)
            if action == "discard":
                (work / DRAFT).unlink(missing_ok=True)
            return result  # A Later goes on when nothing of the workspace is locked any more.


class Session:
    """One request against the retained base, the working database and the draft."""

    def __init__(self, source, work, req, data, local, files, spec, base, after_replace):
        self.source, self.work, self.req, self.after_replace = source, work, req, after_replace
        self.data, self.source_files, self.spec, self.base = data, files, spec, base
        self.original, self.local = base["state"], local
        self.conflicts, self.choices = [], req.get("choices", {})
        self.pending, self.drafted = [], {}  # Conflicts of a merge that wait for a decision, and the files of the draft.
        self.only_review, self.reply = False, None
        self.owned = set()  # The tables whose list of rows belongs to this request.

    # What a request starts from

    def tracked_build(self):
        revision = self.spec["revision"]
        return cache.SOURCES.recall(revision) or cache.SOURCES.keep(revision, build(self.source_files))

    def tracked(self):
        """The base was compiled from exactly the files its manifest lists. Build only if they changed since."""
        return self.original if self.spec == self.base["manifest"] else self.tracked_build().state

    def load(self, action):
        draft = None if action == "discard" else read(self.work / DRAFT)
        saved = json.loads(draft) if draft else {}
        if self.base.get("format") != 2:
            tracked = self.tracked_build().state
            packed, self.original = self.original, complete(self.original, tracked)
            self.local = complete(self.local, tracked)
            if draft and saved.get("format") != 2:
                for frame in [dict(state=saved[side]) for side in ("before", "after")] + saved["undo"] + saved["redo"]:
                    frame["state"].update(complete(unpack(frame["state"], packed), tracked))
        self.inputs = [self.spec, self.base["digest"], self.data.fingerprints(), self.choices]
        self.revision = digest(encoded([self.inputs, fingerprint(draft)]))
        known = cache.DRAFTS.recall((self.work, self.revision))
        if known:
            self.original, self.local, state, self.files, self.moves, self.start, self.drafted, undo, redo, conflicts, pending = known
            self.state, self.undo, self.redo, self.conflicts, self.pending = fork(state), list(undo), list(redo), list(conflicts), list(pending)
            return self.admit(action)
        start = unpack(saved["before"], self.original) if draft else None
        after = unpack(saved["after"], self.original) if draft else None
        current = start == self.local and saved.get("source_revision") == self.spec["revision"]
        if draft and "files" not in saved:
            old = any(saved.get(k) for k in ("designs", "visuals", "accepted"))
            require(current or not old, "Source or database changed during design. Review or discard the draft")
            saved.update(modern(dict(saved, state=after), self.source_files, after))
            for stack in ("undo", "redo"):
                saved[stack] = [modern(frame, self.source_files, unpack(frame["state"], self.original))
                                for frame in saved.get(stack, [])] if current else []
        overlay = self.drafted = saved.get("files", {})
        self.pending = saved.get("conflicts", [])
        self.undo, self.redo = (saved.get("undo", []), saved.get("redo", [])) if current else ([], [])
        if any(map(structural, overlay)):
            self.state = fork(after)
        elif draft:
            self.state = rows.merge(start, after, self.local, self.choices, self.conflicts, "draft")
        else:
            self.state = fork(self.local)
        self.files, self.moves, self.start = self.apply(overlay), saved.get("moves", {}), start
        self.remember()
        self.admit(action)

    def admit(self, action):
        """A draft that changes tables cannot go on while the project underneath is another one. Merging brings them together."""
        if any(map(structural, self.drafted)):
            require(self.local["schema"] == self.original["schema"], "Another program changed the tables of the working database. "
                    "Discard the draft, or undo that change there")
            require(self.start == self.local and not self.incoming or action in ("merge", "overview"),
                    "The project changed while the draft changes tables. Merge the changes first")

    def remember(self):
        """The next request starts from here if nothing changed. It copies what it changes, so this stays as it is."""
        cache.DRAFTS.keep((self.work, self.revision), (self.original, self.local, fork(self.state), self.files, self.moves, self.start,
                                                       self.drafted, list(self.undo), list(self.redo), list(self.conflicts), list(self.pending)))

    def apply(self, overlay):
        """Put the draft's files over the source. A file that both sides changed is a conflict of its own."""
        files = dict(self.source_files)
        for path, (before, after) in overlay.items():
            current = files.get(path)
            if current != before and current != after:
                conflict = digest(encoded(["file", path, before, after, current]))
                chosen = self.choices.get(conflict)
                if chosen == "source":
                    continue
                if chosen != "local":
                    self.conflicts.append(dict(id=conflict, table="", key=[], column=path, base=before or "(absent)",
                                               local=after or "(absent)", source=current or "(absent)", stage="file"))
            if after is None:
                files.pop(path, None)
            else:
                files[path] = after
        return dict(sorted(files.items()))

    @property
    def incoming(self):
        """The source files that changed on disk since the last publication or merge."""
        now, before = self.spec["files"], self.base["manifest"]["files"]
        return sorted(p for p in now.keys() | before.keys() if now.get(p) != before.get(p))

    @property
    def behind(self):
        """Somebody else changed the project since the draft was saved. Merging puts the draft on top of it."""
        return bool(self.incoming or self.conflicts or self.drafted and self.start != self.local)

    @property
    def profile(self):
        return parse(self.files["profile.json"])

    def overlay(self):
        return difference(self.source_files, self.files)

    def frame(self):
        return dict(state=pack(self.state, self.original), files=self.overlay(), moves=self.moves, conflicts=self.pending)

    def restore(self, frame):
        self.owned = set()
        self.state = fork(unpack(frame["state"], self.original))
        self.conflicts, self.moves, self.pending = [], frame["moves"], frame.get("conflicts", [])
        self.files = self.apply(frame["files"])
        if self.req.get("table") not in self.state["tables"]:
            self.show(None)

    def show(self, table):
        """Name the table of the reply. None is the first one."""
        self.req = dict(self.req, table=table, after=None)

    # What actions ask for

    def unchanged_database(self):
        return self.base.get("format") == 2 and bool(self.base.get("image")) and self.data.fingerprints() == {
            **dict.fromkeys(DB_FILES), "work.db": self.base["image"]}

    def unpublished(self):
        """False if the source and the working file are exactly what the last publication wrote. A draft does not count."""
        return not (self.unchanged_database() and self.spec == self.base["manifest"])

    def compiled(self):
        """Every source file as a publication would leave it, and everything that a build makes of them."""
        return rebuild(self, self.tracked(), self.state)

    def built(self, structure=False):
        """The compiled draft. A few changed rows go into the databases that the last build left open."""
        live = cache.LIVES.recall(self.work)
        self.owned = set()  # What is open now shares the rows. A later change needs a new list.
        if not live and self.unpublished() is False and possible(self.source_files, self.original):
            live = cache.LIVES.keep(self.work, Live.published(self.source_files, self.original, self.data["work.db"]))
        built = live.move(self.files, self.state) if live and not structure else None
        if built is None:
            built = rebuild(self, self.tracked(), self.state, structure)[1]
            cache.LIVES.drop(self.work)
            if possible(self.files, self.state):
                cache.LIVES.keep(self.work, Live.built(self.files, built, built.state))
        return built

    def canonical(self, tracked):
        """Every line of a generated file is known to give its row. SQLite read the changed ones back when they came into the open
        databases, and all others are lines of the source, which was compiled. That needs a source with exactly these lines."""
        for table, info in self.state["tables"].items():
            path, before = rows_path(table, info), tracked["tables"].get(table)
            text = self.source_files.get(path)
            if text and before and before is not info and before != info:
                if before["columns"] != info["columns"] or rows.header(text) + inserts(table, before) != text:
                    return False
        return True

    @contextmanager
    def catalog(self):
        """A connection that reads the compiled catalog of the draft under the name catalog."""
        built = self.built()
        live = cache.LIVES.recall(self.work)
        if live:
            yield live.db
            return
        with closing(sqlite3.connect(":memory:", isolation_level=None)) as db:
            db.execute("PRAGMA trusted_schema=OFF")
            db.execute("ATTACH ':memory:' AS catalog")
            db.deserialize(built.image, name="catalog")
            yield db

    def links(self):
        return links(self.files, self.state)

    # What the query page asks. esql_file_query.py answers the same for an opened file.
    free = False  # A project has rules for names, types and functions.

    def graph(self):
        """The tables that a visual query can read."""
        from esql_visual import relations
        return relations(self.state, self.files)

    def facts(self, table):
        from esql_review import described_columns
        return described_columns(self, table, schema.structures(self.state)[table], self.links())

    def copy(self, benchmark=False):
        """Opens a private copy of both databases. It takes everything now, because the slow part of a read has a thread of its own."""
        from esql_query import private
        built, files, profile = self.built(), self.files, self.profile
        image, ddl = built.image, built.ddl  # Read from the kept databases, which belong to this thread.
        return lambda later=None: private(image, ddl, files, profile, later, benchmark)

    def can_try_indexes(self):
        return True

    def record_move(self, table, source, origin):
        """Remember which published table and columns a changed table comes from."""
        known = self.moves.get(source)
        if source and not known and source in self.original["tables"]:
            known = dict(table=source, columns={c: c for c in self.original["tables"][source]["columns"]})
        known = known or dict(table="", columns={})
        self.moves = {k: v for k, v in self.moves.items() if k != source}
        self.moves[table] = dict(table=known["table"] if source else "", columns={
            column: known["columns"][old] for column, old in origin.items() if source and old in known["columns"]})

    def published(self, table):
        """The published name of a table and of each of its columns. Empty for a new table."""
        if table in self.moves:
            return self.moves[table]["table"], self.moves[table]["columns"]
        if table in self.original["tables"]:
            return table, {c: c for c in self.original["tables"][table]["columns"]}
        return "", {}

    def sql(self, base=None):
        from esql_review import script
        return script(self, base or self.local)

    def summary(self):
        return dict(revision=self.revision, source_revision=self.spec["revision"], can_undo=bool(self.undo), can_redo=bool(self.redo),
                    draft=bool(self.overlay()) or self.state != self.local)

    def page(self, all_tables=False, view=None):
        """What the caller shows after this request. "marks" asks which of the rows differ from the published ones."""
        table = self.req.get("table") or min(self.state["tables"], default="")
        plain = not all_tables and not view and table in self.state["tables"]
        result = describe_page(self.req, self.state, self.files, self.original, self.sql(), self.revision, self.undo, self.redo, all_tables, view,
                               rows.labels(self, table) if plain else None)
        if plain and self.req.get("marks"):
            result["marked"] = rows.marked(self, table, result["rows"])
        return dict(result, source_revision=self.spec["revision"])

    # Running one

    def run(self, action):
        self.load(action)
        reviewed = {k: self.req[k] for k in ("design", "source", "copy", "storage", "renames", "drops", "convert", "with_rows")
                    if k in self.req}
        proposal = digest(encoded([self.revision, reviewed.get("design") if set(reviewed) == {"design"} else reviewed]))
        if action in ("schema_apply", "visual_save"):
            require("expected_revision" in self.req, "Review the proposed change first")
        expected = proposal if action in ("schema_apply", "visual_save") else self.revision
        require(self.req.get("expected_revision", expected) == expected, "Reviewed inputs changed")
        if action == "merge":
            return self.merge()
        require(not self.pending or action not in EDITED or action in ("resolve", "undo", "redo"), "Resolve the conflicts in Changes first")
        if action in ("sync", "preview"):
            require(action != "sync" or not self.pending, "Resolve the conflicts in Changes first")
            return self.publish(action)
        require(not self.conflicts or action in ("overview", "changes"), "The draft conflicts with disk. Review the merge first")
        module, edits = ACTIONS[action]
        call = getattr(import_module(module), "do_" + action)
        if not edits:
            return call(self)
        before = self.frame()
        files = self.files
        self.files = dict(files)
        extra = call(self) or {}
        if self.reply is not None:
            return self.reply
        return self.finish(action, before, files, extra, proposal)

    def finish(self, action, before, files, extra, proposal):
        """Compile the changed draft, record one undo step and save it."""
        tracked = self.tracked()
        changed = [path for path in files.keys() | self.files.keys() if files.get(path) != self.files.get(path)]
        structure = any(map(structural, changed))
        if any(map(structural, self.overlay())):
            require(tracked == self.original, "Reconcile the source before changing schema")
            require(self.local["schema"] == self.original["schema"], "Reconcile the working schema first")
        elif not structure:
            require(self.state["schema"] == tracked["schema"], "Incompatible schema")
        texts = rebuild(self, tracked, self.state, structure)[0] if self.only_review else self.built(structure)
        if "expected_candidate_digest" in self.req:
            require(self.req["expected_candidate_digest"] == digest(cache.body(self.state)), "Candidate changed after validation")
        if self.only_review:
            paths = sorted(p for p in texts.keys() | self.source_files.keys() if texts.get(p) != self.source_files.get(p))
            result = dict(extra, revision=proposal, files=[str(self.source / rel) for rel in paths])
            return decorate(result, self.state, self.files, self.req)
        updated = before != self.frame()
        if action not in ("undo", "redo") and updated:
            self.undo, self.redo = history(self.undo, before), []
        pending = None
        if updated and not self.req.get("validate_only"):
            pending = self.draft(self.local)
            self.revision = digest(encoded([self.inputs, fingerprint(pending)]))
            self.start, self.drafted = self.local, self.overlay()
        result = dict(self.page(), **extra)
        if "overview" in self.req and not self.req.get("validate_only"):
            from esql_review import do_overview
            self.req = self.req["overview"]
            result["overview"] = do_overview(self)
        if pending:
            install(self.work / DRAFT, pending)
            self.remember()
        return result

    def draft(self, before):
        """The bytes of the draft file. before is what the working database holds."""
        return encoded(dict(format=2, before=pack(before, self.original), after=pack(self.state, self.original),
                            files=self.overlay(), moves=self.moves, conflicts=self.pending, undo=self.undo, redo=self.redo,
                            source_revision=self.spec["revision"]))

    def merge(self, refresh=False):
        """Take what changed on disk, and what another program changed in the working database, and keep the draft on top of it.
        No source file is written."""
        from esql_merge import of_rows, rebase
        result = dict(incoming=self.incoming, conflicts=len(self.pending), notes=[])
        if not self.behind:
            return result
        if refresh:
            require(self.incoming and self.start is None and self.unchanged_database() and not self.pending
                    and not self.conflicts and self.local == self.original and not self.overlay(),
                    "Finish pending changes in the SQL Workbench before refreshing")
        self.pending = self.pending + [of_rows(c, self.state["tables"][c["table"]]["columns"]) for c in self.conflicts if c["stage"] == "draft"]
        if any(map(structural, self.drafted)) and self.start != self.local:
            result["notes"] += rebase(self, self.start, self.local, False)
        self.undo, self.redo = [], []
        if not self.incoming:
            rebuild(self, self.original, self.state, True)
            install(self.work / DRAFT, self.draft(self.local))
            return dict(result, conflicts=len(self.pending))
        tracked = self.tracked_build()
        if refresh:
            # The source alone moved. There is nothing to merge onto its already checked build.
            self.state = fork(tracked.state)
        else:
            result["notes"] += rebase(self, self.original, tracked.state, True)
            rebuild(self, tracked.state, self.state, True)
        self.original = tracked.state
        kept = self.state != tracked.state or self.overlay() or self.pending
        image = work_image(tracked)
        updates = {k: None for k in DB_FILES[1:]}
        updates.update({"work.db": image, DRAFT: self.draft(tracked.state) if kept else None,
                        BASE: checkpoint(tracked.state, self.source_files, image)})
        with hold_source(self.source):
            require_settled(self.source, self.work)
            publish(self.source, self.work, self.req, self.source_files, self.data, updates, self.spec["revision"], self.after_replace)
        if refresh:
            # The caller continues under the same workspace lock with the newly published revision.
            self.data["work.db"] = image
            self.base = dict(json.loads(updates[BASE].partition(STATE)[0] + b"}"), state=tracked.state)
            cache.wrote_base(self.work, updates[BASE], self.base)
            self.local = self.original
            self.load("projection_open")
        return dict(result, conflicts=len(self.pending))

    def publish(self, action):
        tracked = self.tracked()
        if any(map(structural, self.overlay())):
            require(self.original == tracked, "Reconcile the source before changing schema")
            merged = self.state
        else:
            merged = rows.merge(self.original, self.state, tracked, self.choices, self.conflicts, "source")
        result = dict(revision=self.revision, conflicts=self.conflicts, files=[], sql="", digest=digest(cache.body(merged)))
        self.state = merged
        result["sql"] = self.sql(tracked)
        if self.conflicts:
            require(action != "sync", "Resolve all field conflicts before publishing")
            return result
        if self.canonical(tracked):
            built = self.built()  # First, because it also takes the signs off zeros.
            proposed = texts(self, tracked, merged)
        else:
            proposed, built = rebuild(self, tracked, merged)
        updates = {rel: None if rel not in proposed else proposed[rel].encode()
                   for rel in sorted(proposed.keys() | self.source_files.keys()) if proposed.get(rel) != self.source_files.get(rel)}
        result["files"] = [str(self.source / rel) for rel in updates]
        result["written"] = [[rel, "Deleted" if text is None else "Changed" if rel in self.source_files else "New"] for rel, text in updates.items()]
        # The published checkpoint must describe the same freshly seeded rows as work.db.
        merged = built.state
        result["digest"] = digest(cache.body(merged))
        decorate(result, merged, proposed, self.req)
        if action == "sync":
            if any(c.get("type") == "extension" for meta in result["candidate_metadata"].values()
                   for c in meta["columns"].values()):
                require(self.req.get("extensions_validated_revision") == self.revision,
                        "Validate project extensions in the editor or its commandlet before sync")
            image = work_image(built)
            base = checkpoint(merged, proposed, image)
            updates.update({k: None for k in DB_FILES[1:]})
            updates.update({"work.db": image, DRAFT: None, BASE: base})
            result["published_revision"] = manifest(proposed)["revision"]
            with hold_source(self.source):
                require_settled(self.source, self.work)
                publish(self.source, self.work, self.req, self.source_files, self.data, updates, result["published_revision"],
                        self.after_replace)
            cache.wrote_base(self.work, base, dict(json.loads(base.partition(STATE)[0] + b"}"), state=fork(merged)))
        return result


# The actions of this module


def do_page(s, all_tables=False):
    view = None
    if s.req.get("view"):
        from esql_review import view_rows
        view = view_rows(s, s.req["view"])
    return s.page(all_tables, view)


def do_init(s):
    return do_page(s)


def do_discard(s):
    if s.req.get("table") not in s.state["tables"]:
        s.show(None)
    return do_page(s)


def do_properties(s):
    if s.req.get("compare_base"):
        # Fetch both immutable inputs under the same workspace lock.
        draft = describe_page(s.req, s.state, s.files, s.original, "", s.revision, s.undo, s.redo, True)
        return dict(draft=draft, baseline=s.original, profile=s.spec["id"])
    return do_page(s, True)


def do_undo(s):
    require(s.undo, "Nothing available to undo")
    s.redo = history(s.redo, s.frame())
    s.restore(s.undo.pop())


def do_redo(s):
    require(s.redo, "Nothing available to redo")
    s.undo = history(s.undo, s.frame())
    s.restore(s.redo.pop())
