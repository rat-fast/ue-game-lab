"""Request validation and result integrity checks for the spatial export CLI."""
import importlib.util
import contextlib
import io
import json
import os
from pathlib import Path
import struct
import tempfile
import unittest
import zlib
from types import SimpleNamespace
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("export_skill_spatial", Path(__file__).parents[1] / "export_skill_spatial.py")
exporter = importlib.util.module_from_spec(spec)
spec.loader.exec_module(exporter)


class SpatialExportInputs(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.project = self.root / "Fixture.uproject"
        self.project.write_text("{}", encoding="utf-8")
        self.base = {"map": "/Game/Test/L_Test", "caster": {"player_index": 0}, "skill_id": "Skill_Test",
                     "duration_seconds": 1, "target": {"ground_location": [1, 2, 3]}}

    def tearDown(self):
        self.temp.cleanup()

    def normalize(self, request=None):
        return exporter.normalize_request(request or self.base, "capture", self.project)

    def skill_test_request(self, category="unit", **intent):
        return {"map": self.base["map"], "caster": self.base["caster"], "skill_id": self.base["skill_id"],
                "test_intent": {"target_category": category, **intent}}

    def test_skill_test_uses_shared_defaults_by_category(self):
        for category, category_policy in (
            ("unit", {"target_count": 1, "forward_range_ratio": 0.8}),
            ("ground", {"target_count": 3, "forward_range_ratio": 0.8, "area_radius_ratio": 0.5}),
            ("self", {"target_count": 1}),
            ("direction", {"target_count": 1}),
        ):
            with self.subTest(category=category):
                raw = self.skill_test_request(category)
                request = self.normalize(raw)
                self.assertEqual(request["effective_test_policy"],
                                 {"version": 1, "target_category": category, "max_run_seconds": 120,
                                  "post_cast_seconds": 10, **category_policy})
                self.assertEqual(request["test_intent"], raw["test_intent"])
                self.assertEqual(request["timeout_seconds"], 120)
                self.assertNotIn("duration_seconds", request)

    def test_skill_test_rereads_shared_config(self):
        config = self.root / "test-policy.json"
        defaults = exporter.read_json(exporter.SKILL_EXECUTION_TEST_CONFIG)
        defaults["unit_target"]["forward_range_ratio"] = 0.6
        defaults["ground_target"]["forward_range_ratio"] = 0.7
        defaults["area_targets"].update(default_count=5, radius_ratio=0.4)
        defaults["observation"].update(post_cast_seconds=2, max_run_seconds=12)
        exporter.write_json(config, defaults)
        with patch.object(exporter, "SKILL_EXECUTION_TEST_CONFIG", config):
            ground = self.normalize(self.skill_test_request("ground"))["effective_test_policy"]
            self.assertEqual(ground, {"version": 1, "target_category": "ground", "target_count": 5,
                                      "forward_range_ratio": 0.7, "area_radius_ratio": 0.4,
                                      "post_cast_seconds": 2, "max_run_seconds": 12})
            defaults["unit_target"]["forward_range_ratio"] = 0.3
            exporter.write_json(config, defaults)
            self.assertEqual(self.normalize(self.skill_test_request())["effective_test_policy"]["forward_range_ratio"], 0.3)

    def test_skill_test_resolves_request_overrides(self):
        raw = self.skill_test_request("ground", target_count=4, forward_range_ratio=0.7, area_radius_ratio=0.6,
                                      direction_xy=[2, -3], post_cast_seconds=0, max_run_seconds=25)
        request = self.normalize(raw)
        self.assertEqual(request["effective_test_policy"], {"version": 1, **{key: value for key, value in raw["test_intent"].items() if key != "intent"}})
        self.assertEqual(request["timeout_seconds"], 25)
        raw["test_intent"].update(distance_cm=600, placement_radius_cm=125)
        policy = self.normalize(raw)["effective_test_policy"]
        self.assertEqual(policy["distance_cm"], 600)
        self.assertEqual(policy["placement_radius_cm"], 125)
        self.assertNotIn("forward_range_ratio", policy)
        self.assertNotIn("area_radius_ratio", policy)
        raw["test_intent"]["ground_location_cm"] = [-10, 10, 12.5]
        request = self.normalize(raw)
        self.assertEqual(request["effective_test_policy"]["ground_location_cm"], [-10, 10, 12.5])
        self.assertNotIn("distance_cm", request["effective_test_policy"])
        self.assertEqual(request["test_intent"], raw["test_intent"])
        raw["test_intent"]["target_count"] = 1
        self.assertNotIn("placement_radius_cm", self.normalize(raw)["effective_test_policy"])
        self.assertNotIn("area_radius_ratio", self.normalize(raw)["effective_test_policy"])
        unit = self.normalize(self.skill_test_request(distance_cm=0, direction_xy=[0, -2]))["effective_test_policy"]
        self.assertEqual(unit["distance_cm"], 0)
        self.assertEqual(unit["direction_xy"], [0, -2])

    def test_observation_intent_is_preserved_without_changing_test_policy(self):
        raw = self.skill_test_request("unit", intent="Check Fireball release offset")
        request = self.normalize(raw)
        self.assertEqual(request["test_intent"]["intent"], "Check Fireball release offset")
        self.assertNotIn("intent", request["effective_test_policy"])
        raw["test_intent"]["intent"] = "bad\nintent"
        with self.assertRaisesRegex(exporter.ExportError, "intent"):
            self.normalize(raw)

    def test_skill_test_rejects_invalid_intent(self):
        cases = (
            ("test_intent", []),
            ("target_category", ["ground"]), ("target_category", "Ground"), ("target_category", None),
            ("target_count", 0), ("target_count", -2), ("target_count", 2.0),
            ("target_count", 2**31), ("target_count", True),
            ("distance_cm", -1), ("distance_cm", "1"), ("distance_cm", float("nan")),
            ("forward_range_ratio", 0), ("forward_range_ratio", 1), ("forward_range_ratio", float("inf")),
            ("direction_xy", [0, 0]), ("direction_xy", [1, 0, 0]), ("direction_xy", [1, False]),
            ("ground_location_cm", [0, 1]), ("ground_location_cm", [0, 1, float("inf")]),
            ("placement_radius_cm", -1), ("placement_radius_cm", None), ("placement_radius_cm", -(10**400)),
            ("area_radius_ratio", -1), ("area_radius_ratio", float("nan")),
            ("post_cast_seconds", -1), ("post_cast_seconds", float("inf")),
            ("max_run_seconds", 0), ("max_run_seconds", -1), ("max_run_seconds", True),
            ("max_run_seconds", float("inf")), ("max_run_seconds", exporter.MAX_TEST_RUN_SECONDS + 1),
            ("target_relation", "enemy"),
        )
        for field, value in cases:
            with self.subTest(field=field, value=value):
                raw = self.skill_test_request("ground")
                if field == "test_intent":
                    raw[field] = value
                else:
                    raw["test_intent"][field] = value
                with self.assertRaisesRegex(exporter.ExportError, field):
                    self.normalize(raw)
        with self.assertRaisesRegex(exporter.ExportError, "target_count"):
            self.normalize(self.skill_test_request(target_count=2))
        with self.assertRaisesRegex(exporter.ExportError, "ground_location_cm"):
            self.normalize(self.skill_test_request(ground_location_cm=[0, 1, 2]))

    def test_skill_test_rejects_invalid_shared_config(self):
        config = self.root / "test-policy.json"
        with patch.object(exporter, "SKILL_EXECUTION_TEST_CONFIG", config):
            with self.assertRaisesRegex(exporter.ExportError, "test-policy.json"):
                self.normalize(self.skill_test_request())
            config.write_text("{", encoding="utf-8")
            with self.assertRaisesRegex(exporter.ExportError, "test-policy.json"):
                self.normalize(self.skill_test_request())
        defaults = exporter.read_json(exporter.SKILL_EXECUTION_TEST_CONFIG)
        for overrides, field in (
            ({"version": True}, "version"), ({"version": 2}, "version"),
            ({"ground_target": {}}, "forward_range_ratio"),
            ({"unit_target": {"forward_range_ratio": 1.2}}, "forward_range_ratio"),
            ({"area_targets": {"default_count": 0, "radius_ratio": 0.3}}, "default_count"),
            ({"observation": {"post_cast_seconds": 4, "max_run_seconds": 3}}, "max_run_seconds"),
        ):
            with self.subTest(overrides=overrides):
                exporter.write_json(config, dict(defaults, **overrides))
                with patch.object(exporter, "SKILL_EXECUTION_TEST_CONFIG", config):
                    with self.assertRaisesRegex(exporter.ExportError, field):
                        self.normalize(self.skill_test_request())

    def test_skill_test_budget_and_legacy_timeout_override(self):
        raw = self.skill_test_request(max_run_seconds=11.25)
        with self.assertRaisesRegex(exporter.ExportError, "max_run_seconds"):
            self.normalize(raw)
        raw["test_intent"]["max_run_seconds"] = 11.5
        request = self.normalize(raw)
        self.assertEqual(request["timeout_seconds"], 11.5)
        raw["timeout_seconds"] = 12
        with self.assertRaisesRegex(exporter.ExportError, "一致"):
            self.normalize(raw)
        raw["timeout_seconds"] = 11.5
        self.assertEqual(self.normalize(raw)["timeout_seconds"], 11.5)
        del raw["test_intent"]["max_run_seconds"]
        self.assertEqual(self.normalize(raw)["effective_test_policy"]["max_run_seconds"], 11.5)

    def test_legacy_capture_and_inspect_do_not_load_test_defaults(self):
        with patch.object(exporter, "SKILL_EXECUTION_TEST_CONFIG", self.root / "missing.json"):
            raw = dict(self.base, target={"actor": {"level_actor_path": "/Game/Test.Target"}}, timeout_seconds=4)
            request = self.normalize(raw)
            self.assertEqual(request["target"], raw["target"])
            self.assertEqual(request["duration_seconds"], 1)
            self.assertEqual(request["timeout_seconds"], 4)
            self.assertNotIn("effective_test_policy", request)
            with self.assertRaisesRegex(exporter.ExportError, "已知时间预算"):
                self.normalize(dict(raw, timeout_seconds=2.25))
            del raw["duration_seconds"]
            with self.assertRaisesRegex(exporter.ExportError, "duration_seconds"):
                self.normalize(raw)
            inspected = exporter.normalize_request(raw, "inspect", self.project)
            self.assertEqual(inspected["duration_seconds"], 0)
            self.assertNotIn("effective_test_policy", inspected)

    def test_skill_test_keeps_explicit_mode_and_generated_fields(self):
        raw = self.skill_test_request()
        with self.assertRaisesRegex(exporter.ExportError, "只适用于 capture"):
            exporter.normalize_request(raw, "inspect", self.project)
        for key, value in (("target", None), ("duration_seconds", 1), ("effective_test_policy", {})):
            with self.subTest(key=key):
                with self.assertRaisesRegex(exporter.ExportError, key):
                    self.normalize(dict(raw, **{key: value}))

    def test_skill_test_cli_passes_normalized_policy_to_capture_transport(self):
        raw = self.skill_test_request("ground", ground_location_cm=[-1, 2, 3], max_run_seconds=21)
        request_path = self.root / "run.json"
        request_path.write_text(json.dumps(raw), encoding="utf-8")
        def transport(request, engine, png_size, stop_process):
            self.assertEqual(request["test_intent"], raw["test_intent"])
            self.assertEqual(request["effective_test_policy"]["ground_location_cm"], [-1, 2, 3])
            self.assertEqual(request["timeout_seconds"], 21)
            self.assertNotIn("duration_seconds", request)
            return 1, {"status": "failed", "output_dir": None, "run_id": None, "errors": ["fixture"]}
        stdout = io.StringIO()
        with patch.object(exporter.skill_capture_output, "capture_session", side_effect=transport), contextlib.redirect_stdout(stdout):
            self.assertEqual(exporter.main(["capture", "--request", str(request_path), "--project", str(self.project),
                                            "--engine", str(self.project)]), 1)
        self.assertNotIn("manifest_path", json.loads(stdout.getvalue()))

    def test_invalid_skill_test_returns_json_without_launching_ue(self):
        raw = self.skill_test_request(distance_cm=-1)
        request_path = self.root / "bad-run.json"
        exporter.write_json(request_path, raw)
        stdout = io.StringIO()
        with patch.object(exporter.subprocess, "Popen") as popen, contextlib.redirect_stdout(stdout):
            code = exporter.main(["capture", "--request", str(request_path), "--project", str(self.project),
                                  "--engine", str(self.project)])
        popen.assert_not_called()
        self.assertEqual(code, 1)
        result = json.loads(stdout.getvalue())
        self.assertEqual(result["status"], "failed")
        self.assertIsNone(result["output_dir"])
        self.assertNotIn("manifest_path", result)
        self.assertIn(request_path.name, result["errors"][0])
        self.assertIn("test_intent.distance_cm", result["errors"][0])

    def test_capture_resolves_request_and_project_paths_from_launch_directory(self):
        project_dir = self.root / "project"
        project_dir.mkdir()
        relative_project = project_dir / "Fixture.uproject"
        relative_project.write_text("{}", encoding="utf-8")
        request_dir = self.root / "requests"
        request_dir.mkdir()
        request = dict(self.base, project_path="project/Fixture.uproject")
        (request_dir / "capture.json").write_text(json.dumps(request), encoding="utf-8")
        other_project = self.root / "Other.uproject"
        other_project.write_text("{}", encoding="utf-8")
        observed = {}

        def transport(normalized, engine, png_size, stop_process):
            observed["request"] = normalized
            return 1, {"status": "failed", "output_dir": None, "run_id": None, "errors": ["fixture"]}

        original_cwd = Path.cwd()
        stdout = io.StringIO()
        try:
            os.chdir(self.root)
            with patch.object(exporter.skill_capture_output, "capture_session", side_effect=transport), \
                    contextlib.redirect_stdout(stdout):
                code = exporter.main(["capture", "--request", "requests/capture.json", "--project", "Other.uproject",
                                      "--engine", str(self.project)])
        finally:
            os.chdir(original_cwd)

        self.assertEqual(code, 1)
        self.assertEqual(observed["request"]["project_path"], str(relative_project.resolve()))

        cli_request_path = request_dir / "cli-project.json"
        cli_request_path.write_text(json.dumps(self.base), encoding="utf-8")
        observed.clear()
        stdout = io.StringIO()
        try:
            os.chdir(self.root)
            with patch.object(exporter.skill_capture_output, "capture_session", side_effect=transport) as capture, \
                    contextlib.redirect_stdout(stdout):
                code = exporter.main(["capture", "--request", "requests/cli-project.json", "--project",
                                      "project/Fixture.uproject", "--engine", str(self.project)])
            capture.assert_called_once()
        finally:
            os.chdir(original_cwd)
        self.assertEqual(code, 1)
        self.assertIn("request", observed)
        self.assertEqual(observed["request"]["project_path"], str(relative_project.resolve()))

    def test_capture_input_errors_include_request_path_and_do_not_start_ue(self):
        request_path = self.root / "invalid-utf8.json"
        request_path.write_bytes(b'{"map":"/Game/Test","label":"\xff"}')
        stdout = io.StringIO()
        with patch.object(exporter.subprocess, "Popen") as popen, \
                patch.object(exporter.skill_capture_output, "capture_session") as capture, \
                contextlib.redirect_stdout(stdout):
            code = exporter.main(["capture", "--request", str(request_path), "--project", str(self.project),
                                  "--engine", str(self.project)])
        popen.assert_not_called()
        capture.assert_not_called()
        self.assertEqual(code, 1)
        result = json.loads(stdout.getvalue())
        self.assertEqual(result["status"], "failed")
        self.assertIn(request_path.name, result["errors"][0])
        self.assertIsNone(result["output_dir"])

        request_path.write_text('{"map":NaN}', encoding="utf-8")
        stdout = io.StringIO()
        with patch.object(exporter.skill_capture_output, "capture_session") as capture, \
                contextlib.redirect_stdout(stdout):
            code = exporter.main(["capture", "--request", str(request_path), "--project", str(self.project),
                                  "--engine", str(self.project)])
        capture.assert_not_called()
        self.assertEqual(code, 1)
        result = json.loads(stdout.getvalue())
        self.assertIn(request_path.name, result["errors"][0])
        self.assertIn("NaN", result["errors"][0])

        request_path.write_text("{", encoding="utf-8")
        stdout = io.StringIO()
        with patch.object(exporter.skill_capture_output, "capture_session") as capture, \
                contextlib.redirect_stdout(stdout):
            code = exporter.main(["capture", "--request", str(request_path), "--project", str(self.project),
                                  "--engine", str(self.project)])
        capture.assert_not_called()
        self.assertEqual(code, 1)
        result = json.loads(stdout.getvalue())
        self.assertIn(request_path.name, result["errors"][0])
        self.assertIn("JSON", result["errors"][0])

    def test_capture_error_output_is_utf8_with_legacy_stdout_encoding(self):
        request_path = self.root / "缺失请求.json"
        stdout_bytes = io.BytesIO()
        stdout = io.TextIOWrapper(stdout_bytes, encoding="cp1252")
        with patch.object(exporter.sys, "stdout", stdout):
            code = exporter.main(["capture", "--request", str(request_path), "--project", str(self.project),
                                  "--engine", str(self.project)])
        stdout.flush()
        output = stdout_bytes.getvalue().decode("utf-8")
        self.assertEqual(code, 1)
        result = json.loads(output)
        self.assertIn("无法读取请求文件", result["errors"][0])
        self.assertIn(request_path.name, result["errors"][0])

    def test_defaults_are_filled_without_changing_ground_target(self):
        request = self.normalize()
        self.assertEqual(request["resolution"], [1280, 720])
        self.assertEqual(request["views"], [{"id": "game", "type": "game"}])
        self.assertEqual(request["target"]["ground_location"], [1.0, 2.0, 3.0])

    def test_self_cast_can_omit_target(self):
        request = dict(self.base)
        request.pop("target")
        request["duration_seconds"] = 0.2
        self.assertNotIn("target", self.normalize(request))

    def test_rejects_fuzzy_actor_locator_and_invalid_sampling(self):
        request = dict(self.base, caster={"player_index": 0, "level_actor_path": "/Game/A"})
        with self.assertRaisesRegex(exporter.ExportError, "只能包含"):
            self.normalize(request)
        request = dict(self.base, sample_hz=float("inf"))
        with self.assertRaisesRegex(exporter.ExportError, "有限数字"):
            self.normalize(request)

    def test_custom_views_require_perspective_parameters_and_unique_safe_ids(self):
        request = dict(self.base, views=[{"id": "game", "type": "game"},
                                        {"id": "../other", "type": "game"}])
        with self.assertRaisesRegex(exporter.ExportError, "路径分隔符"):
            self.normalize(request)
        request["views"] = [{"id": "custom", "type": "custom", "location_cm": [0, 0, 0],
                             "rotation_deg": [0, 0, 0], "fov_deg": 90}]
        self.assertEqual(self.normalize(request)["views"][0]["fov_deg"], 90)

    def test_diagnostic_views_accept_independent_center_and_width_overrides(self):
        request = dict(self.base, views=[
            {"id": "game", "type": "game"},
            {"id": "front", "type": "diagnostic", "center_cm": [120, 0, 90],
             "orthographic_width_cm": 600},
            {"id": "side", "type": "diagnostic", "orthographic_width_cm": 900},
            {"id": "top", "type": "diagnostic", "center_cm": [120, 0, 0]},
        ])
        normalized = self.normalize(request)
        self.assertEqual(normalized["views"], request["views"])

        for view, message in (
            ({"id": "front", "type": "diagnostic", "center_cm": [0, float("inf"), 0]}, "有限数字"),
            ({"id": "side", "type": "diagnostic", "orthographic_width_cm": 0}, "大于 0"),
            ({"id": "top", "type": "diagnostic", "orthographic_width_cm": 1e100}, "UE 正交宽度"),
            ({"id": "front", "type": "diagnostic", "center_world_cm": [0, 0, 0]}, "未知取景字段"),
        ):
            with self.subTest(view=view):
                request["views"] = [{"id": "game", "type": "game"}, view]
                with self.assertRaisesRegex(exporter.ExportError, message):
                    self.normalize(request)

    def test_png_index_requires_png_header_and_dimensions(self):
        image = self.root / "frame.png"
        def chunk(kind, body):
            return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
        header = struct.pack(">IIBBBBB", 1280, 720, 8, 2, 0, 0, 0)
        rows = (b"\x00" + b"\x00" * (1280 * 3)) * 720
        image.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))
        self.assertEqual(exporter.png_size(image), (1280, 720))
        image.write_bytes(image.read_bytes()[:-1] + b"\x01")
        self.assertIsNone(exporter.png_size(image))

    def test_configure_saves_project_local_default(self):
        output = self.root / "exports"
        args = SimpleNamespace(project=str(self.project), output_root=str(output))
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(exporter.configure(args), 0)
        settings = json.loads((self.root / "Saved/SpatialExportTool/settings.json").read_text(encoding="utf-8"))
        self.assertEqual(settings["output_root"], str(output.resolve()))

    def test_argument_errors_return_json_protocol(self):
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            with self.assertRaises(SystemExit) as raised:
                exporter.main(["capture"])
        self.assertEqual(raised.exception.code, 1)
        self.assertEqual(json.loads(output.getvalue())["status"], "failed")

    def test_capture_with_real_materials_and_declared_limitations_is_partial(self):
        output = self.root / "run"
        (output / "frames/game").mkdir(parents=True)
        for name in ("request.json", "events.jsonl", "samples.jsonl"):
            (output / name).write_text("{}\n", encoding="utf-8")
        (output / "configuration.json").write_text(json.dumps({"selected_skill_id": "Skill_Test", "granted_skills": [{"skill_id": "Skill_Test"}], "caster_runtime": {"actor_path": "/Game/Test.Player", "runtime_component_path": "/Game/Test.Player.Runtime", "generation": 1}, "scene_preservation": {"skill_lab_dummy_tag_count": 0, "protected_actors": []}}), encoding="utf-8")
        (output / "references.json").write_text(json.dumps({"caster_path": "/Game/Test.Player", "actors": [{"role": "caster"}]}), encoding="utf-8")
        def chunk(kind, body):
            return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
        header = struct.pack(">IIBBBBB", 1280, 720, 8, 2, 0, 0, 0)
        rows = (b"\x00" + b"\x00" * (1280 * 3)) * 720
        png = output / "frames/game/000001.png"
        png.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))
        exporter.write_json(output / "ue_receipt.json", {"complete": True, "request_accepted": True,
                                                          "limitations": ["pose/render identity unavailable"]})
        request = {"resolution": [1280, 720], "project_path": str(self.project), "map": "/Game/Test",
                   "caster": {"player_index": 0}, "skill_id": "Skill_Test"}
        manifest = exporter.finalize_manifest(output, request, "capture", "fixture", 0, [])
        self.assertEqual(manifest["status"], "partial")
        self.assertIn("frames/game/000001.png", manifest["files"])

    def test_manifest_requires_each_requested_view_and_indexed_marked_png(self):
        output = self.root / "multi"
        for directory in ("frames/game", "frames/custom", "marked/game", "marked/custom"):
            (output / directory).mkdir(parents=True)
        for name in ("request.json", "request.original.json", "samples.jsonl", "ue.log"):
            (output / name).write_text("{}\n", encoding="utf-8")
        (output / "configuration.json").write_text(json.dumps({"selected_skill_id": "Skill_Test", "granted_skills": [{"skill_id": "Skill_Test"}], "caster_runtime": {"actor_path": "/Game/Test.Player", "runtime_component_path": "/Game/Test.Player.Runtime", "generation": 1}, "scene_preservation": {"skill_lab_dummy_tag_count": 0, "protected_actors": []}}), encoding="utf-8")
        (output / "references.json").write_text(json.dumps({"caster_path": "/Game/Test.Player", "actors": [{"role": "caster"}]}), encoding="utf-8")
        events = [
            {"event": "ESkillLabSkillEvent::Started", "request_id": 1, "cast_id": 1, "runtime_generation": 1},
            {"event": "request_return", "accepted": True},
        ]
        (output / "events.jsonl").write_text("\n".join(json.dumps(event) for event in events) + "\n", encoding="utf-8")
        def chunk(kind, body):
            return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
        header = struct.pack(">IIBBBBB", 1280, 720, 8, 2, 0, 0, 0)
        rows = (b"\x00" + b"\x00" * (1280 * 3)) * 720
        png_data = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")
        for directory in ("frames/game", "frames/custom", "marked/game", "marked/custom"):
            (output / directory / "000001.png").write_bytes(png_data)
        sample = {"sample_id": "000001", "world_time_seconds": 1.0, "since_request_world_seconds": None,
                  "request_time_relation": "before_request", "game_frame": 1,
                  "views": [{"view_id": "game", "image": "frames/game/000001.png", "game_frame": 1, "render_capture_id": "fixture:game"},
                            {"view_id": "custom", "image": "frames/custom/000001.png", "game_frame": 1, "render_capture_id": "fixture:custom"}]}
        (output / "samples.jsonl").write_text(json.dumps(sample) + "\n", encoding="utf-8")
        exporter.write_json(output / "ue_receipt.json", {"complete": True, "request_accepted": True, "limitations": []})
        request = {"resolution": [1280, 720], "project_path": str(self.project), "map": "/Game/Test",
                   "caster": {"player_index": 0}, "skill_id": "Skill_Test", "markers": True,
                   "views": [{"id": "game", "type": "game"}, {"id": "custom", "type": "custom"}]}
        manifest = exporter.finalize_manifest(output, request, "capture", "fixture", 0, [])
        self.assertEqual(manifest["status"], "complete")
        self.assertIn("marked/custom/000001.png", manifest["files"])
        (output / "events.jsonl").write_text('{"event":\n', encoding="utf-8")
        manifest = exporter.finalize_manifest(output, request, "capture", "fixture", 0, [])
        self.assertEqual(manifest["status"], "partial")
        self.assertTrue(any("events.jsonl 无法解析" in error for error in manifest["errors"]))
        (output / "events.jsonl").write_text("", encoding="utf-8")
        manifest = exporter.finalize_manifest(output, request, "capture", "fixture", 0, [])
        self.assertEqual(manifest["status"], "partial")
        self.assertTrue(any("缺少 accepted request_return" in error for error in manifest["errors"]))


from tools.tests.test_skill_capture_output import CaptureOutputTests


if __name__ == "__main__":
    unittest.main()
