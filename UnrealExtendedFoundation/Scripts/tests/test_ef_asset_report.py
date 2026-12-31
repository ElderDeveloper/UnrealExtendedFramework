"""Offline Asset Inspector regression fixtures. Run with unittest discovery, without Unreal."""
from __future__ import annotations

import json
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import unittest
from contextlib import closing
from copy import deepcopy
from unittest.mock import patch

SCRIPTS = Path(__file__).resolve().parents[1]
FIXTURES = SCRIPTS / "tests" / "fixtures"
V4 = SCRIPTS.parent.parent / "Tests" / "PluginPlans" / "Fixtures" / "PerfSentinelV4" / "evidence.sql"
sys.path.insert(0, str(SCRIPTS))
try:
    from ef_asset_cook import compare_cook_manifests, publish, read_json
    from ef_asset_inventory import manifest_v1, produce
    from ef_asset_report import analyze, cycles, summary_html
    from ef_asset_usage import load_usage, runtime_usage
finally:
    sys.path.pop(0)


MIB = 1 << 20
MENU = "/Game/Maps/L_Menu"
HARBOR = "/Game/Maps/L_Harbor"
TEXTURE = "/Game/UI/T_Menu"
WIDGET = "/Game/UI/WBP_Menu"
UNUSED = "/Game/UI/T_Unused"


def by_name(rows):
    return {row["package"]: row for row in rows}


def codes(report):
    return {row["code"] for row in report["findings"]}


class AssetReportTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.graph = read_json(FIXTURES / "graph.json")
        self.profile = read_json(FIXTURES / "profile.json")
        self.current = FIXTURES / "current.json"
        self.baseline = FIXTURES / "baseline.json"
        self.runtime = FIXTURES / "runtime.json"
        self.loads = FIXTURES / "loads.json"

    def write(self, name, data):
        path = self.root / name
        path.write_text(data if isinstance(data, str) else json.dumps(data), encoding="utf-8")
        return path

    def report(self, **changes):
        args = dict(graph=self.graph, profile=self.profile, inventory=self.current, baseline=self.baseline,
                    traces=[self.runtime])
        return analyze(**dict(args, **changes))

    def cli(self, code, *args, script="ef_asset_report.py"):
        result = subprocess.run([sys.executable, "-B", str(SCRIPTS / script), *map(str, args)],
                                cwd=self.root, capture_output=True, text=True, timeout=15)
        self.assertEqual(result.returncode, code, result.stderr)
        self.assertNotIn("Traceback", result.stderr)

    def test_two_roots_diamond_cycle_and_sql(self):
        report = self.report()
        self.assertEqual(report["schema"], "Extended.AssetReport.1")
        self.assertEqual(report["coverage"]["gaps"], [])
        self.assertEqual(report["coverage"]["activeSources"], ["Maps", "SQL"])
        self.assertEqual(len(report["edges"]), 7)
        self.assertEqual({e["kind"] for e in report["edges"] if e["to"] == TEXTURE}, {"Hard", "Soft", "Manage"})
        packages, roots = by_name(report["packages"]), by_name(report["roots"])
        self.assertEqual(packages[TEXTURE]["cycle"], packages[WIDGET]["cycle"])
        self.assertNotIn("cycle", packages[MENU])
        self.assertEqual(packages[TEXTURE]["classes"], ["/Script/Engine.Texture2D"])
        self.assertTrue(roots[MENU]["required"])
        self.assertFalse(roots[HARBOR]["required"])
        self.assertEqual(roots["/Game/Data/D_Quest"]["source"], "SQL")
        for name in (MENU, HARBOR):
            self.assertEqual(roots[name]["packageCount"], 4)
            self.assertEqual(roots[name]["knownBytes"], 86 * MIB)
            self.assertEqual(roots[name]["unknownSizes"], 0)
        self.assertNotIn("root_budget", codes(report))

    def test_uncompressed_growth_is_distinct_from_chunk_membership_and_compression(self):
        comparison = self.report()["comparison"]
        self.assertTrue(comparison["budgetEligible"])
        totals = comparison["summary"]
        self.assertEqual(totals["package_count"], 6)
        self.assertEqual(totals["total_bytes"], 88 * MIB)
        self.assertEqual(totals["baseline_bytes"], 24 * MIB)
        self.assertEqual(totals["delta_bytes"], 64 * MIB)
        self.assertEqual((totals["grown"], totals["moved"], totals["unchanged"]), (1, 1, 4))
        self.assertEqual(totals["known_compressed_bytes"], MIB // 2)
        self.assertEqual(totals["unknown_compressed_sizes"], 1)
        self.assertIsNone(totals["delta_compressed_bytes"])
        self.assertIsNone(totals["compressed_bytes"])
        self.assertEqual([r["delta_bytes"] for r in comparison["chunks"]], [61 * MIB, 67 * MIB])
        self.assertEqual(by_name(comparison["rows"])[TEXTURE]["chunks"], [0, 2])
        self.assertIsNone(self.report(baseline=None)["comparison"]["summary"]["delta_bytes"])

    def test_two_instances_share_request_number_without_losing_rows(self):
        report = self.report()
        rows = report["usage"][0]["events"]
        self.assertEqual(len(rows), 2)
        self.assertEqual({row["requestId"] for row in rows}, {"9007199254740993"})
        self.assertNotEqual(rows[0]["session"], rows[1]["session"])
        self.assertEqual([row["durationMs"] for row in rows], [125, 250])
        self.assertNotIn("queueMs", rows[0])
        self.assertEqual(rows[1]["queueMs"], 0)
        self.assertEqual(rows[1]["platformSeconds"] - rows[0]["platformSeconds"], .125)
        self.assertEqual(rows[0]["items"][0]["path"], WIDGET + ".WBP_Menu_C")
        self.assertTrue(rows[0]["items"][0]["classReference"])
        self.assertEqual(rows[0]["items"][0]["package"], WIDGET)
        refs = by_name(report["packages"])[TEXTURE]["usage"]
        self.assertEqual([(ref["row"], ref["sameBuild"]) for ref in refs], [(0, True), (1, True)])

    def test_manual_candidates_require_positive_coverage(self):
        candidate, = [f for f in self.report()["findings"] if f["code"] == "cleanup_candidate"]
        self.assertEqual((candidate["package"], candidate["severity"]), (UNUSED, "info"))
        for key in ("allTargetsCovered", "sourcesComplete", "usageComplete"):
            with self.subTest(key=key):
                self.assertNotIn("cleanup_candidate", codes(self.report(profile=dict(self.profile, **{key: False}))))
        used = read_json(self.runtime)
        used["events"][0]["items"][0]["path"] = UNUSED + ".T_Unused"
        for streams in ([], [self.write("empty.json", dict(used, events=[]))], [self.write("used.json", used)]):
            self.assertNotIn("cleanup_candidate", codes(self.report(traces=streams)))

    def test_lost_events_or_unmatched_build_suppress_negative_claims(self):
        partial = read_json(self.runtime)
        partial["droppedEvents"] = 7
        partial["events"][0].update(totalItems=4, omittedItems=2)
        partial["events"][1].pop("buildId")
        report = self.report(traces=[self.write("partial.json", partial)])
        self.assertNotIn("cleanup_candidate", codes(report))
        self.assertEqual(report["usage"][0]["droppedEvents"], 7)
        self.assertTrue({"Dropped runtime events", "Omitted runtime items"} <= set(report["coverage"]["gaps"]))
        self.assertEqual([ref["sameBuild"] for ref in by_name(report["packages"])[TEXTURE]["usage"]], [True, False])
        self.assertNotIn("root_budget", codes(self.report(graph=dict(self.graph, buildId="Other"))))

    def test_missing_source_filter_and_limits_keep_positive_evidence(self):
        inv = read_json(self.current)
        inv["packages"].append(dict(package="/Game/Unknown", bytes=1, distributed=True))
        path = self.write("extra.json", inv)
        self.assertIn("unexplained", codes(self.report(inventory=path)))
        for changes in (dict(activeSources=["Maps"]), dict(candidates=TEXTURE),
                        dict(gaps=["Depth limit reached.", "Edge limit reached.", "Package limit reached."])):
            with self.subTest(changes=changes):
                report = self.report(graph=dict(self.graph, **changes), inventory=path)
                self.assertTrue(report["coverage"]["gaps"])
                self.assertFalse({"unexplained", "cleanup_candidate"} & codes(report))
                self.assertIn("growth_budget", codes(report))

    def test_previous_audit_chain_is_not_a_dependency_graph(self):
        old = dict(schema="Extended.AssetAudit.1", gaps=[], notes=[], visitedPackages=6,
                   packages=[self.graph["packages"][-1]])
        report = self.report(graph=old)
        row = by_name(report["packages"])[TEXTURE]
        self.assertIn("[Manage]", row["chain"])
        self.assertIsNone(row["reachable"])
        self.assertEqual(report["edges"], [])
        self.assertEqual(report["roots"], [])
        self.assertNotIn("cleanup_candidate", codes(report))

    def test_deterministic_order_and_reusing_scan_after_profile_change(self):
        original = deepcopy(self.graph)
        report = self.report()
        self.assertEqual(self.graph, original)
        self.report(profile={"version": 1, "sourcesComplete": True})
        self.assertTrue(by_name(report["roots"])[MENU]["required"])
        for array in ("edges", "roots", "packages", "activeSources"):
            self.graph[array].reverse()
        self.assertEqual(report, self.report())

    def test_deep_graph_and_self_loop_do_not_recurse(self):
        n = 4000
        forward = {i: [i + 1] for i in range(n)}
        reverse = {i + 1: [i] for i in range(n)}
        forward[n] = [n]
        reverse[n].append(n)
        self.assertEqual(cycles(range(n + 1), forward, reverse), [[n]])

    def test_eligibility_unknown_sizes_and_target_mismatch(self):
        base = read_json(self.baseline)
        for key in ("engine", "method"):
            before = self.write("change.json", dict(base, **{key: "Different"}))
            report = self.report(baseline=before, profile=dict(self.profile, growthBudget=0))
            self.assertFalse(report["comparison"]["budgetEligible"])
            self.assertNotIn("growth_budget", codes(report))
            self.assertIn("incomplete", codes(report))
        for key in ("platform", "compression", "packaging", "configuration", "distribution"):
            with self.subTest(key=key), self.assertRaises(ValueError):
                self.report(baseline=self.write("bad.json", dict(base, **{key: "Different"})))
        data = read_json(self.current)
        data["packages"][-1]["bytes"] = None
        report = self.report(inventory=self.write("unknown.json", data))
        totals = report["comparison"]["summary"]
        self.assertEqual((totals["known_bytes"], totals["unknown_sizes"]), (8 * MIB, 1))
        self.assertIsNone(totals["delta_bytes"])
        self.assertEqual(by_name(report["roots"])[MENU]["unknownSizes"], 1)
        self.assertNotIn("cleanup_candidate", codes(report))

    def test_policy_requires_verified_distribution_and_shipping_target(self):
        inv = dict(read_json(self.current), configuration="Shipping")
        profile = dict(self.profile, configuration="Shipping", required=["/Game/Missing"], forbidden=[TEXTURE])
        report = self.report(profile=profile, inventory=self.write("shipping.json", inv), baseline=None, traces=[])
        self.assertTrue({"required_missing", "forbidden_shipping"} <= codes(report))
        inv.update(complete=False, gaps=["DLC not mounted"])
        partial = self.report(profile=profile, inventory=self.write("dlc.json", inv), baseline=None, traces=[])
        self.assertIn("forbidden_shipping", codes(partial))
        self.assertNotIn("required_missing", codes(partial))
        self.assertIn("DLC not mounted", partial["coverage"]["gaps"])
        self.assertNotIn("forbidden_shipping", codes(self.report(profile=dict(self.profile, forbidden=[TEXTURE]))))

    def test_load_tables_match_all_packages_and_exports_in_the_same_session(self):
        report = self.report(traces=[self.loads])
        usage, = report["usage"]
        self.assertEqual([r["packages"] for r in usage["load_requests"]], [[0, 1], [2]])
        self.assertEqual([r["exports"] for r in usage["package_loads"]], [[], [0], [1]])
        self.assertFalse(any(r["partial"] for r in usage["load_requests"]))
        warning, = [f for f in report["findings"] if f["code"] == "asset_loading"]
        self.assertEqual(warning["package"], TEXTURE)
        self.assertEqual(warning["evidence"]["row"], 1)
        self.assertTrue(warning["evidence"]["sameBuild"])

    def test_partial_ambiguous_unmatched_and_invalid_package(self):
        data = read_json(self.loads)
        data["load_requests"].append(dict(data["load_requests"][0]))
        packages = data["package_loads"]
        packages.extend([dict(packages[1], request_id="unknown"), dict(packages[0], package="Unknown")])
        stream = load_usage(self.write("broken-joins.json", data))
        self.assertEqual([p["match"] for p in stream["package_loads"]],
                         ["ambiguous", "ambiguous", "matched", "unmatched", "unresolved"])
        self.assertTrue(stream["load_requests"][0]["partial"])
        self.assertEqual(stream["export_loads"][0]["match"], "ambiguous")
        self.assertEqual(stream["export_loads"][1]["match"], "matched")
        self.assertTrue(stream["gaps"])
        for field in ("runId", "processId", "sessionId", "buildId"):
            data = read_json(self.loads)
            data["package_loads"][0][field] = "another"
            stream = load_usage(self.write("wrong-identity.json", data))
            self.assertEqual(stream["package_loads"][0]["match"], "unmatched")

    @unittest.skipUnless(V4.is_file(), "The archived v4 fixture lives in the framework test project")
    def test_v4_evidence_is_read_only_partial_and_asset_scoped(self):
        db = self.root / "evidence.sqlite"
        with closing(sqlite3.connect(db)) as conn:
            conn.executescript(V4.read_text(encoding="utf-8"))
        before = db.read_bytes()
        report = self.report(traces=[db])
        self.assertEqual(before, db.read_bytes())
        usage, = report["usage"]
        self.assertTrue(usage["load_requests"][0]["partial"])
        self.assertEqual(usage["load_requests"][0]["duration_ms"], 65)
        self.assertEqual(usage["load_requests"][0]["packages"], [0])
        self.assertEqual(usage["package_loads"][0]["total_ms"], 42)
        self.assertEqual(usage["package_loads"][0]["exports"], [0])
        self.assertEqual(usage["cook_packages"][0]["package"], "/Game/Boat")
        self.assertEqual(usage["cook_packages"][0]["chunks"], [1, 2])
        self.assertFalse({"game_frames", "telemetry_events", "blueprint_owners"} & set(usage))
        self.assertIn("asset_loading", codes(report))
        self.assertNotIn("cleanup_candidate", codes(report))
        self.assertFalse(by_name(report["packages"])["/Game/Boss"]["usage"][0]["sameBuild"])

    def test_inventory_import_container_ids_mounts_and_duplicate_chunks(self):
        cook = read_json(self.current)
        for i, row in enumerate(cook["packages"]):
            row["id"] = i
        csv = self.write("io.csv", "PackageId,Chunk\n5,2\n5,2\n5,0\n")
        pak = self.write("pak.log", 'LogPakFile: "../../../Demo/Content/Maps/L_Menu.umap" offset: 0\n')
        staged = self.write("stage.txt", "Demo\\Content\\UI\\WBP_Menu.uasset\t1200\n")
        sources = [(csv, "Menu-42", 99), (pak, "Menu-42", 0), (staged, "Menu-42", 1)]
        mounts = {"../../../Demo/Content/": "/Game/", "Demo/Content/": "/Game/"}
        inv = produce(cook, sources, True, mounts)
        self.assertTrue(inv["complete"])
        rows = by_name(inv["packages"])
        self.assertEqual(rows[TEXTURE]["chunks"], [0, 2])
        self.assertEqual(rows[MENU]["chunks"], [0])
        self.assertEqual(rows[WIDGET]["chunks"], [1])
        self.assertEqual((rows[HARBOR]["cooked"], rows[HARBOR]["distributed"]), (True, False))
        v1 = manifest_v1(inv)
        old = self.write("legacy.json", v1)
        self.assertFalse(compare_cook_manifests(old, old)["budgetEligible"])
        self.assertNotIn("distributed", by_name(v1["packages"])[HARBOR])
        with self.assertRaises(ValueError):
            produce(cook, [(csv, "Menu-41", 0)], True, mounts)
        wrong = self.write("bad.csv", "PackageId,PackageName\n5,/Game/Other\n")
        with self.assertRaises(ValueError):
            produce(cook, [(wrong, "Menu-42", 0)], True, mounts)

    def test_v1_with_profile_cannot_inherit_build_or_budget_eligibility(self):
        current = self.write("now.json", manifest_v1(read_json(self.current)))
        previous = self.write("previous.json", manifest_v1(read_json(self.baseline)))
        report = self.report(inventory=current, baseline=previous, profile=dict(self.profile, growthBudget=0))
        self.assertEqual(report["comparison"]["summary"]["delta_bytes"], 64 * MIB)
        self.assertFalse(report["context"]["sameBuild"])
        self.assertFalse(report["comparison"]["budgetEligible"])
        self.assertFalse(codes(report) & {"growth_budget", "root_budget", "cleanup_candidate", "required_missing"})

    def test_unsigned_container_ids_and_separate_distribution_totals(self):
        cook = read_json(self.current)
        cook["packages"][0]["id"] = "18446744073709551615"
        csv = self.write("ids.csv", "PackageId,Chunk\n0xFFFFFFFFFFFFFFFF,2\n")
        inv = produce(cook, [(csv, "Menu-42", 1)], True, {})
        summary = compare_cook_manifests(self.write("inventory", inv))["summary"]
        self.assertEqual(summary["distribution"]["bytes"], MIB)
        self.assertEqual(summary["total_bytes"], 88 * MIB)
        cook["packages"][0]["id"] = "18446744073709551616"
        with self.assertRaises(ValueError):
            produce(cook, [(csv, "Menu-42", 1)], True, {})

    def test_unreadable_dlc_unknown_id_and_unmeasured_distribution(self):
        csv = self.write("dlc.csv", "PackageId,PackageName\n12345,\n,/Game/Extra\n")
        missing = self.root / "missing.csv"
        inv = produce(read_json(self.current), [(csv, "Menu-42", 2), (missing, "Menu-42", 3)], True, {})
        self.assertFalse(inv["complete"])
        self.assertTrue(any("Unreadable" in gap for gap in inv["gaps"]))
        self.assertTrue(any("unresolved" in gap for gap in inv["gaps"]))
        rows = by_name(inv["packages"])
        self.assertIsNone(rows[MENU]["distributed"])
        self.assertIsNone(rows["/Game/Extra"]["bytes"])
        self.assertTrue(rows["/Game/Extra"]["distributed"])
        self.assertFalse(rows["/Game/Extra"]["cooked"])
        with self.assertRaisesRegex(ValueError, "/Game/Extra"):
            manifest_v1(inv)
        old = self.write("prior.json", "keep")
        self.cli(2, self.current, "--listing", csv, "Menu-42", 2, "--v1", "--out", old,
                 script="ef_asset_inventory.py")
        self.assertEqual(old.read_text(), "keep")

    def test_cli_matches_analyzer_and_policy_exit_codes(self):
        target, html = self.root / "out" / "report.json", self.root / "summary.html"
        args = ["--report", target, "--graph", FIXTURES / "graph.json", "--inventory", self.current,
                "--baseline", self.baseline, "--trace", self.runtime]
        self.cli(0, *args, "--profile", FIXTURES / "profile.json", "--html", html, "--require-complete", "--fail-on-policy")
        self.assertEqual(read_json(target), self.report())
        self.assertEqual(html.read_text(encoding="utf-8"), summary_html(self.report()))
        strict = self.write("strict.json", dict(self.profile, growthBudget=64 * MIB - 1, rootBudgets={MENU: 86 * MIB - 1}))
        self.cli(0, *args, "--profile", strict)
        self.assertTrue({"growth_budget", "root_budget"} <= codes(read_json(target)))
        self.cli(1, *args, "--profile", strict, "--fail-on-policy")
        self.cli(1, *args, "--require-complete")
        self.assertIn("incomplete", codes(read_json(target)))
        self.cli(0, *args, "--fail-on-policy")

    def test_invalid_inputs_never_replace_last_successful_report(self):
        target = self.write("prior.json", "previous")
        invalid = self.write("truncated.json", '{"schema":')
        wrong = self.write("wrong.json", dict(self.profile, platform="Android"))
        for args in ([], ["--graph", invalid], ["--graph", self.write("empty.json", {})],
                     ["--inventory", self.current, "--profile", wrong], ["--trace", self.runtime, "--baseline", self.baseline],
                     ["--inventory", self.current, "--html", target], ["--trace", target]):
            with self.subTest(args=args):
                self.cli(2, "--report", target, *args)
                self.assertEqual(target.read_text(), "previous")
        with patch("ef_asset_cook.os.replace", side_effect=OSError("read only")):
            original_files = set(self.root.iterdir())
            with self.assertRaises(OSError):
                publish(target, "partial")
            self.assertEqual(set(self.root.iterdir()), original_files)
            self.assertEqual(target.read_text(), "previous")

    def test_report_write_failure_preserves_previous_html_and_removes_temp(self):
        html = self.write("summary.html", "last successful summary")
        occupied = self.root / "report.json"
        occupied.mkdir()
        self.write("report.json/reference", "keep")
        original_files = set(self.root.iterdir())
        self.cli(2, "--inventory", self.current, "--report", occupied, "--html", html)
        self.assertEqual(html.read_text(), "last successful summary")
        self.assertEqual((occupied / "reference").read_text(), "keep")
        self.assertEqual(set(self.root.iterdir()), original_files)

    def test_old_process_events_remain_unattributed(self):
        event = dict(scope="Process", session="", stage="Sync", requestId="0", leaseId="0", durationMs=3.5,
                     items=[dict(path=TEXTURE + ".T_Menu", code="Ready")])
        path = self.write("old-trace.json", dict(schema="Extended.Assets.1", events=[event]))
        report = self.report(traces=[path])
        reference, = by_name(report["packages"])[TEXTURE]["usage"]
        self.assertFalse(reference["sameBuild"])
        saved = report["usage"][0]["events"][0]
        self.assertEqual(saved["session"], "")
        self.assertNotIn("queueMs", saved)
        self.assertNotIn("cleanup_candidate", codes(report))

    def test_profile_boundaries_and_numeric_type_validation(self):
        for bad in (dict(maxPackages=50001), dict(maxEdges=0), dict(maxDepth=33), dict(sourcesComplete="true"),
                    dict(allTargetsCovered=1), dict(usageComplete=0), dict(version=True), dict(growthBudget=-1)):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                self.report(profile=dict(self.profile, **bad))

    def test_html_escapes_diagnostics_and_input_paths(self):
        unsafe = '<script>alert("bad")</script>'
        html = summary_html(self.report(graph=dict(self.graph, gaps=[unsafe])))
        self.assertNotIn(unsafe, html)
        self.assertIn("&lt;script&gt;", html)

    def test_playtest_runtime_and_file_readers_share_one_contract(self):
        data = read_json(self.runtime)
        data["droppedEvents"] = 0.0
        event = data["events"][0]
        event.update(omittedItems=0.0, totalItems=float(len(event["items"])))
        path = self.write("playtest.json", data)
        self.assertEqual(load_usage(path), runtime_usage(data))
        self.assertEqual(event["items"][0]["package"], WIDGET)
        for invalid in (dict(data, droppedEvents=False), dict(data, schema="Extended.AssetLoads.1"),
                        dict(data, events=[None]), dict(data, events=[dict(event, totalItems=2.5)]),
                        dict(data, events=[dict(event, items=[None, None])])):
            with self.assertRaises(ValueError):
                runtime_usage(invalid)

    def test_invalid_structure_and_trace_values_are_rejected(self):
        for graph in (dict(self.graph, visitedPackages=7), dict(self.graph, edges=None),
                      dict(self.graph, edges=[dict(self.graph["edges"][0], kind="Invalid")])):
            with self.assertRaises(ValueError):
                self.report(graph=graph)
        for bad in (dict(queueMs=-1), dict(durationMs="250"), dict(totalItems=8), dict(requestId=9007199254740993)):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                trace = read_json(self.runtime)
                trace["events"][0].update(bad)
                load_usage(self.write("bad-runtime.json", trace))
        for bad in (dict(duration_ms=False), dict(start_seconds=-1), dict(package_count=0.3)):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                trace = read_json(self.loads)
                trace["load_requests"][0].update(bad)
                load_usage(self.write("bad-load.json", trace))


if __name__ == "__main__":
    unittest.main()
