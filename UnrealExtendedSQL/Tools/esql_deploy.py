"""Immutable SQL bundle generations. The only activation step replaces Manifest.json."""
from contextlib import suppress
import os
import re
import shutil

from esql_publish import install, lock_file, patiently, private_folder, read, sweep, write_new
from esql_source import digest, encoded, manifest, parse, read_tree, require


def _managed(filename):
    return filename in ("profile.json", "World.sql", "seed.sql", "Catalog.db", "contracts.txt") or (
        re.fullmatch(r"binding_(?:[0-9]{3}|10(?:[01][0-9]|2[0-3]))\.(sql|contract\.json)", filename) is not None)


def _folder(target, generation):
    require(generation == "" or re.fullmatch("g_[0-9a-f]{16}", generation), "Bad catalog generation")
    directory = target / generation
    require(directory.resolve() == directory and not directory.is_symlink(), f"Linked catalog {directory}")
    return directory


def _files(folder, flat=False):
    if not folder.exists():
        return {}
    hashes = {}
    for path in folder.iterdir():
        if flat and path.name == "Manifest.json":
            continue
        require(path.is_file() and not path.is_symlink() and _managed(path.name), f"Unmanaged file {path}")
        hashes[path.name] = digest(read(path))
    return hashes


def _discard(target, entry):
    """Delete only the recorded bytes of a retired generation. Report False while another program holds a file open."""
    directory = _folder(target, entry["generation"])
    if not directory.exists():
        return True
    if directory != target:
        unknown = set(path.name for path in directory.iterdir()) - entry["files"].keys()
        require(not unknown, f"Unmanaged files in {directory}")
    try:
        for filename, expected in entry["files"].items():
            require(_managed(filename), "Invalid generated file in recovery record")
            path = directory / filename
            data = read(path)
            if data is not None:
                require(not path.is_symlink() and digest(data) == expected, f"Preserve changed catalog file {path}")
                patiently(path.unlink)
        if directory != target:
            patiently(directory.rmdir)
    except OSError:
        return False
    return True


def _recover(target, journal, verify_active=True):
    """Keep the side named by the active marker. Return retired generations that could not be deleted yet."""
    raw = read(journal)
    if raw is None:
        return []
    plan = parse(raw)
    entries = plan.get("waiting", [])
    if "new" in plan:
        marker = read(target / "Manifest.json")
        fingerprint = digest(marker) if marker is not None else None
        require(fingerprint in (plan["new"]["marker"], plan["old"]["marker"]), "Catalog changed during recovery")
        active, retired = (plan["new"], plan["old"]) if fingerprint == plan["new"]["marker"] else (plan["old"], plan["new"])
        require(plan["new"]["generation"] and active["generation"] != retired["generation"], "Invalid recovery paths")
        if marker is not None:
            selected = parse(marker)
            require(active["generation"] == selected.get("generation", ""), "Unexpected generation")
            if active is plan["new"] and verify_active:
                # A prior process switched the selector but never completed retirement.
                # Preserve its predecessor if the new files have changed in the meantime.
                current = _folder(target, active["generation"])
                require(_files(current) == active["files"] == selected["generated"],
                        "Active catalog changed during recovery. Preserve both generations")
        entries = [retired, *entries]
    waiting = [entry for entry in entries if not _discard(target, entry)]
    with suppress(OSError):  # The active side is complete. The next deployment repeats what is left to do here.
        install(journal, encoded(dict(waiting=waiting)) if waiting else None)
    return waiting


def deploy(source, target, spec, outputs):
    """The lock and journal are siblings of the configured UFS root, outside the packaged bundle."""
    control = target.parent / (".publish-" + target.name)
    require(control.resolve() == control, "Linked catalog staging directory")
    control.mkdir(parents=True, exist_ok=True)
    with lock_file(control / "writer.lock", create=True):
        journal = control / "pending.json"
        # Only this lock's owner writes here. A stopped process may have left a complete staged bundle.
        sweep(control)
        for stray in control.glob("tmp*"):
            shutil.rmtree(stray, ignore_errors=True)
        waiting = _recover(target, journal) or []
        target.mkdir(exist_ok=True)
        marker = target / "Manifest.json"
        old = read(marker)
        prior = parse(old or b"{}")
        if any(target.iterdir()):
            require(prior.get("id") == spec["id"] and type(prior.get("generated")) is dict,
                    f"Refusing to overwrite an unmanaged catalog at {target}")
        previous = prior.get("generation", "")
        directory = _folder(target, previous)
        if previous:
            known = {marker.name, previous}
            for entry in waiting:
                known.update([entry["generation"]] if entry["generation"] else entry["files"])
            require(all(path.name in known for path in target.iterdir()), f"Unmanaged file in {target}")
        actual = _files(directory, not previous)
        for filename, checksum in actual.items():
            require(filename in prior.get("generated", {}) and
                    (filename in outputs or checksum == prior["generated"][filename]),
                    f"Unmanaged file {filename}")
        hashes = {k: digest(v) for k, v in outputs.items()}
        changed = [k for k, value in hashes.items() if actual.get(k) != value]
        unchanged = dict(spec, generated=hashes, generation=previous)
        result = dict(directory=str(target), source_revision=spec["revision"])
        if previous and not changed and actual == hashes and old == encoded(unchanged):
            require(manifest(read_tree(source)) == spec, "Source changed during staging")
            return dict(result, changed=False, outputs=[], generation=previous)

        generation = "g_" + digest(encoded(dict(spec, generated=hashes)))[:16]
        # Never repair a damaged generation in place. A retired one may also still wait under the same name.
        while (destination := _folder(target, generation)).exists():
            generation = "g_" + digest(generation.encode())[:16]
        new = encoded(dict(spec, generated=hashes, generation=generation))
        if old != new:
            changed.insert(0, "Manifest.json")
        with private_folder(dir=control) as stage:
            bundle = stage / generation
            bundle.mkdir()
            for filename, data in outputs.items():
                write_new(bundle / filename, data)
            write_new(stage / marker.name, new)
            require(_files(bundle) == hashes and read(stage / marker.name) == new, "Staged catalog verification failed")
            plan = dict(old=dict(marker=digest(old) if old else None, generation=previous, files=actual),
                        new=dict(marker=digest(new), generation=generation, files=hashes), waiting=waiting)
            install(journal, encoded(plan))
            try:
                patiently(os.rename, bundle, destination)
                require(read(marker) == old and manifest(read_tree(source)) == spec, "Catalog or source changed during staging")
                patiently(os.replace, stage / marker.name, marker)
            finally:
                waiting = _recover(target, journal, False)  # We just verified the new files before renaming.
        return dict(result, changed=True, generation=generation, outputs=changed,
                    waiting=[entry["generation"] for entry in waiting])
