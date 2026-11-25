"""使用独立临时项目和模拟 UE 管道验证 Capture 发布，不启动 Unreal。"""
import contextlib
import copy
import io
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import zlib

from tools import export_skill_spatial as exporter
from tools import skill_capture_output as capture


RUN_ID = "20261122T120000-12345678"


def png():
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xffffffff)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 1280, 720, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress((b"\0" + b"\0" * 3840) * 720)) + chunk(b"IEND", b""))


def fixture_facts(identity, request, run_id):
    facts = capture.empty_facts(identity, request, run_id, "2026-11-22T04:00:00Z")
    facts.update(status="complete", missing_events=[], limitations=[])
    def event(eid, kind, time):
        return dict(event_id=eid, event_type=kind, time_from_request_seconds=time,
                    request_id=1, cast_id=1, target_id=None, result=None,
                    target_actor_path=None, submission_id=None, effect_instance_id=None, effect_operation_id=None)
    facts["timeline"] = [event("accepted", "request_accepted", 0), event("spawn", "object_spawned", 0.5),
                         event("hit", "target_hit", 1.5), event("effect", "effect_applied", 1.5),
                         event("end", "observation_ended", 3)]
    facts["timeline"][2].update(target_id=7, target_actor_path="/Game/Test/Enemy")
    facts["timeline"][3].update(target_id=7, target_actor_path="/Game/Test/Enemy", effect_instance_id="effect-1",
                                effect_operation_id="operation-1", submission_id="submission-1")
    facts["effects"] = [dict(event_id="effect", request_id=1, cast_id=1, target_id=7,
                             target_actor_path="/Game/Test/Enemy", submission_id="submission-1",
                             effect_instance_id="effect-1", effect_operation_id="operation-1",
                             effect_type="Damage", requested_amount=20, actual_amount=20,
                             value_before=100, value_after=80, time_from_request_seconds=1.5)]
    spatial = dict(event_id="spawn", event_type="object_spawned", time_from_request_seconds=0.5,
                   object_id="/Game/Test/Projectile", position_cm=[81, 2, 73],
                   rotation_pitch_yaw_roll_deg=[0, 10, 0], direction_vector=[1, 0, 0],
                   coordinate_space="world", reference_description="source actor root",
                   object_basis="projectile_actor_origin",
                   reference={"identity": "/Game/Test/Caster", "type": "actor_root",
                              "semantic": "source actor root world transform",
                              "world_transform": {"position_cm": [1, 2, 3],
                                                  "rotation_pitch_yaw_roll_deg": [0, 0, 0], "scale": [1, 1, 1]},
                              "time_from_request_seconds": 0.5, "time_delta_seconds": 0,
                              "measurement": "same_observation_callback"},
                   relative_transform={"position_cm": [80, 2, 70], "rotation_pitch_yaw_roll_deg": [0, 10, 0]},
                   effective_configuration={"spatial_definition_configured": True,
                                            "offset_cm": [80, 0, 70], "offset_space": "reference",
                                            "direction_source": "execution_direction", "base_visual_scale": 0.62,
                                            "spatial_visual_scale": 1.1, "combined_visual_scale": 0.682},
                   visual={"resource_status": "loaded", "resource_path": "/Engine/BasicShapes/Sphere",
                           "size_basis": "loaded_static_mesh_local_bounds"},
                   collision={"sphere_radius_cm": 18, "transform": {"position_cm": [81, 2, 73]}},
                   diagnostic_projections=[])
    facts["spatial_observations"] = [spatial]
    c = facts["capture"]
    c.update(views=[], observation_started_at_seconds=-0.25, observation_ended_at_seconds=3)
    for index, vid in enumerate(("player", "front", "side", "top")):
        c["views"].append({"view_id": vid, "view_type": "player_game_view" if index == 0 else "diagnostic_orthographic",
                           "projection": "game" if index == 0 else "orthographic",
                           "pane_rect_px": [[0, 0, 640, 360], [640, 0, 640, 360], [0, 360, 640, 360], [640, 360, 640, 360]][index],
                           "horizontal_axis": None if index == 0 else "character_forward" if vid == "side" else "character_right",
                           "vertical_axis": None if index == 0 else "character_forward" if vid == "top" else "world_up",
                           "camera_transform": {"position_cm": [1, 2, 3], "rotation_pitch_yaw_roll_deg": [0, 0, 0]},
                           "horizontal_fov_deg": 90 if index == 0 else None, "orthographic_width_cm": None if index == 0 else 400})
    for wid, eid, kind, anchor in (("release", "spawn", "object_spawned", 0.5), ("impact", "hit", "target_hit", 1.5)):
        c["windows"].append(dict(window_id=wid, anchor_event=kind, anchor_event_id=eid,
                                  anchor_time_from_request_seconds=anchor, start_offset_seconds=-0.1,
                                  end_offset_seconds=0.1, target_fps=30, expected_frame_count=7,
                                  actual_frame_count=7, actual_fps=30))
        for step in range(-3, 4):
            index = len(c["frames"]) + 1
            c["frames"].append(dict(file=f"frames/frame-{index:04d}.png", window_id=wid, frame_index=index,
                                     time_from_request_seconds=anchor + step / 30,
                                     time_from_anchor_seconds=step / 30, event_id=eid if step == 0 else None,
                                     event_ids=[eid] if step == 0 else [],
                                     camera_metadata={"camera_views": [
                                         {"view_id": view["view_id"], "projection": view["projection"],
                                          "pane_rect_px": view["pane_rect_px"], "camera_transform": view["camera_transform"],
                                          "horizontal_axis": view["horizontal_axis"], "vertical_axis": view["vertical_axis"],
                                          "horizontal_fov_deg": view["horizontal_fov_deg"],
                                          "orthographic_width_cm": view["orthographic_width_cm"]}
                                         for view in c["views"]]}))
    facts["spatial_observations"][0]["diagnostic_projections"] = [
        {"view_id": view, "frame_time_from_request_seconds": 0.5, "event_id": "spawn",
         "coordinate_system": "pane_local_pixels", "object_position_px": [320, 180],
         "object_in_front_of_camera": True, "object_inside_pane": True,
         "reference_position_px": [250, 180], "frame_id": "frame-0004", "frame_index": 4}
        for view in ("front", "side", "top")]
    return facts


# 代码通过 -c 启动真实 Python 管道，作为 Popen 的 UE 替身；不写脚本/IPC sidecar。
CHILD = r'''
import json, sys, time
from pathlib import Path
cfg = json.loads(Path(sys.argv[1]).read_text(encoding='utf-8'))
if cfg.get('ignore_stdin'):
    time.sleep(10)
request = json.loads(sys.stdin.buffer.readline())
assert request['type'] == 'request' and request['protocol'] == 'skill_capture_v1'
assert '\n' not in json.dumps(request)
assert len(request['run_token']) == 36
assert 'output_root' not in request['request']
if cfg.get('duration') is not None:
    assert request['request']['duration_seconds'] == cfg['duration']
token = request['run_token']
def send(kind, **values):
    print('SKILLCAPTURE/1 ' + json.dumps(dict(protocol='skill_capture_v1', type=kind, run_token=token, **values)), flush=True)
print('ordinary UE log, never persist me', flush=True)
if cfg.get('early'):
    sys.exit(3)
if cfg.get('timeout') == 'before':
    time.sleep(10)
if cfg.get('bad_token') == 'identity':
    token = 'wrong'
identity = cfg['identity']
send('identity_ready', identity=identity, run_id=request['request']['run_id'])
ack = json.loads(sys.stdin.buffer.readline())
assert ack['run_token'] == request['run_token']
if cfg.get('directory_failed'):
    assert ack['type'] == 'output_directory_failed' and ack['reason']
    sys.exit(0)
assert ack['type'] == 'output_directory_ready'
out = Path(ack['output_dir'])
assert out.is_absolute() and out.exists()
facts = cfg['facts']
facts['run_id'] = out.name
frames = facts['capture']['frames']
if frames:
    (out / 'frames').mkdir()
for frame in frames:
    if frame['file'] == cfg.get('missing'):
        continue
    (out / frame['file']).write_bytes(bytes.fromhex(cfg['png']))
if cfg.get('timeout') == 'after_identity':
    time.sleep(10)
if not cfg.get('no_facts'):
    if cfg.get('bad_token') == 'facts':
        token = 'wrong'
    send('facts', facts=facts)
if cfg.get('duplicate'):
    send('facts', facts=facts)
if cfg.get('timeout') == 'after_facts':
    time.sleep(10)
sys.exit(cfg.get('exit_code', 0))
'''


class CaptureOutputTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.project = self.root / "Fixture.uproject"
        self.project.write_text("{}", encoding="utf-8")
        self.request = exporter.normalize_request({"map": "/Game/Test/L_Test", "caster": {"player_index": 0},
                                                   "skill_id": "Skill_Fireball", "duration_seconds": 1}, "capture", self.project)
        self.identity = dict(project="Fixture", map=self.request["map"],
                             full_character_identity="/Game/Characters/BP_Caster.BP_Caster_C",
                             character_label="实际施法角色", skill_id="Skill_Fireball")
        self.facts = fixture_facts(self.identity, self.request, RUN_ID)

    def session(self, **options):
        cfg = dict(identity=self.identity, facts=self.facts, png=png().hex(), **options)
        real_popen = subprocess.Popen
        def popen(command, **kwargs):
            if command[0] == "taskkill":
                return real_popen(command, **kwargs)
            self.assertIn("-SkillLabSpatialExportIPC=skill_capture_v1", command)
            self.assertIn("-nolog", command)
            self.assertFalse(any(x.startswith("-SkillLabSpatialExportRequest=") for x in command))
            experiment = os.environ.get("SKILLLAB_CAPTURE_EXPERIMENT")
            if experiment is None:
                self.assertFalse(any(x.startswith("-SkillLabSpatialExportExperiment=") for x in command))
            else:
                self.assertIn(f"-SkillLabSpatialExportExperiment={experiment}", command)
            self.assertIs(kwargs["stderr"], subprocess.STDOUT)
            self.assertIs(kwargs["stdin"], subprocess.PIPE)
            config_path = self.root / "ue-stub-config.json"
            config_path.write_text(json.dumps(cfg), encoding="utf-8")
            return real_popen([sys.executable, "-u", "-c", CHILD, str(config_path)], **kwargs)
        with patch.object(capture.subprocess, "Popen", side_effect=popen), patch.object(capture, "new_run_id", return_value=RUN_ID):
            return capture.capture_session(self.request, self.project, exporter.png_size, exporter.process_tree_stop)

    def load(self, result):
        output = Path(result["output_dir"])
        return output, {name: json.loads((output / name).read_bytes()) for name in ("spatial.json", "run.json")}

    def test_pipe_request_identity_ack_facts_and_final_projection(self):
        code, result = self.session(duration=1)
        self.assertEqual((code, result["status"]), (0, "complete"), result)
        output, facts = self.load(result)
        spatial, run = facts["spatial.json"], facts["run.json"]
        self.assertEqual(run["identity"]["character_id"], self.identity["full_character_identity"])
        self.assertEqual(spatial["run_id"], run["run_id"])
        self.assertEqual((output / "result.md").read_bytes(), capture.markdown(self.facts))
        md = (output / "result.md").read_text(encoding="utf-8")
        self.assertIn("## 按需读取", md)
        self.assertNotIn("完整事件时间线", md)
        for window in run["capture"]["windows"]:
            anchor = next(frame for frame in run["capture"]["frames"] if frame["event_id"] == window["anchor_event_id"])
            self.assertIn("](" + anchor["file"] + ")", md)
        files = [p for p in output.rglob("*") if p.is_file()]
        self.assertEqual(run["storage"], {"file_count": 17, "frame_count": 14,
                                          "frame_bytes": 14 * len(png()), "total_bytes": sum(p.stat().st_size for p in files)})
        self.assertLessEqual(run["storage"]["total_bytes"], 15_000_000)
        self.assertEqual({p.relative_to(output).as_posix() for p in files},
                         {"result.md", *capture.DETAIL_FILES,
                          *(f"frames/frame-{i:04d}.png" for i in range(1, 15))})
        self.assertFalse((self.root / "Saved").exists())
        self.assertNotIn("manifest_path", result)

    def test_default_summary_stays_bounded_for_many_targets_and_frames(self):
        facts = copy.deepcopy(self.facts)
        template = facts["timeline"][2]
        facts["timeline"].extend(dict(template, event_id=f"hit-{i}", target_id=i) for i in range(20))
        spatial = dict(event_id="spawn", event_type="object_spawned", time_from_request_seconds=0.5,
                       object_id="projectile", position_cm=[1, 2, 3], rotation_pitch_yaw_roll_deg=[0, 0, 0],
                       direction_vector=[1, 0, 0], coordinate_space="world", reference_description="fixture",
                       object_basis="projectile_actor_origin", reference=None, relative_transform=None,
                       effective_configuration=None, visual=None, collision=None, diagnostic_projections=[])
        facts["spatial_observations"] = [dict(spatial, object_id=f"target-{i}") for i in range(20)]
        facts["effects"] = [dict(event_id="hit", request_id=1, cast_id=1, target_id=i, target_actor_path=f"target-{i}",
                                 submission_id=None, effect_instance_id=None, effect_operation_id=f"effect-{i}",
                                 effect_type="Damage", requested_amount=20, actual_amount=20,
                                 value_before=100, value_after=80, time_from_request_seconds=1.5)
                            for i in range(20)]
        facts["effective_parameters"] = [dict(name=f"p{i}", label=f"Parameter {i}", value=i,
                                                unit="cm", meaning="test", source="fixture")
                                         for i in range(20)]
        facts["capture"]["windows"] = [dict(facts["capture"]["windows"][0], window_id=f"w{i}")
                                        for i in range(20)]
        summary = capture.markdown(facts).decode("utf-8")
        self.assertLessEqual(len(summary), 1200)
        self.assertIn("20 个目标，20 条效果", summary)
        self.assertIn("另有 19 个空间对象记录", summary)
        self.assertEqual(sum(line.startswith("- 目标 ") for line in summary.splitlines()), 4)

    def test_capture_experiment_mode_is_private_to_the_child_process_command(self):
        with patch.dict(os.environ, {"SKILLLAB_CAPTURE_EXPERIMENT": "C-paced"}):
            code, result = self.session(duration=1)
        self.assertEqual((code, result["status"]), (0, "complete"), result)

    def test_unknown_capture_experiment_mode_is_rejected_before_launch(self):
        with patch.dict(os.environ, {"SKILLLAB_CAPTURE_EXPERIMENT": "untrusted"}):
            code, result = self.session(duration=1)
        self.assertEqual(code, 1)
        self.assertEqual(result["status"], "failed")
        self.assertIn("must be A, B, C, or C-paced", result["errors"][0])

    def test_legacy_output_root_and_settings_cannot_redirect_capture(self):
        self.request["output_root"] = str(self.root / "redirect")
        setting = self.root / exporter.SETTINGS_RELATIVE
        setting.parent.mkdir(parents=True)
        setting.write_text(json.dumps({"output_root": str(self.root / "redirect-setting")}), encoding="utf-8")
        _, result = self.session()
        self.assertTrue(Path(result["output_dir"]).is_relative_to((self.root / "Docs/ArtWorkflow/SkillCaptures").resolve()))
        self.assertFalse((self.root / "redirect").exists())
        self.assertFalse((self.root / "redirect-setting").exists())

    def test_path_segments_hash_and_no_overwrite(self):
        for name in ("CON", "NUL.txt", "..", "a/b\\c:*? .", "中文", "LPT1", "a" * 400):
            segment = capture.safe_segment(name, character=True)
            self.assertRegex(segment, r"^[A-Za-z0-9_-]{1,82}$")
        self.assertNotEqual(capture.safe_segment("/A:b", character=True), capture.safe_segment("/A?b", character=True))
        self.assertNotEqual(capture.safe_segment("/ABC", character=True).lower(), capture.safe_segment("/abc", character=True).lower())
        first = capture.create_output(self.project, self.identity, RUN_ID)
        (first / "result.md").write_bytes(b"old")
        with patch.object(capture.secrets, "token_hex", return_value="87654321"):
            second = capture.create_output(self.project, self.identity, RUN_ID)
        self.assertEqual(second.name, "20261122T120000-87654321")
        self.assertEqual((first / "result.md").read_bytes(), b"old")

    def test_reparse_or_symlink_parent_is_rejected(self):
        root = self.root / "Docs/ArtWorkflow/SkillCaptures"
        root.parent.mkdir(parents=True)
        target = self.root / "outside"
        target.mkdir()
        if os.name == "nt":
            subprocess.run(["cmd", "/c", "mklink", "/J", str(root), str(target)], check=True, stdout=subprocess.DEVNULL)
        else:
            root.symlink_to(target, target_is_directory=True)
        with self.assertRaisesRegex(capture.CaptureError, "reparse"):
            capture.create_output(self.project, self.identity, RUN_ID)
        self.assertEqual(list(target.iterdir()), [])

    def test_unknown_identity_failure_and_wrong_token_create_no_directory(self):
        for options in ({"early": True}, {"bad_token": "identity"}):
            code, result = self.session(**options)
            self.assertEqual((code, result["status"], result["output_dir"]), (1, "failed", None))
            self.assertFalse((self.root / "Docs").exists())

    def test_identity_must_match_request_and_fields(self):
        for key, bad in (("project", "Other"), ("map", "/Game/Other"), ("skill_id", "Other"),
                         ("full_character_identity", "../bad"), ("character_label", "bad\nlog")):
            identity = dict(self.identity, **{key: bad})
            with self.assertRaises(capture.CaptureError):
                capture.identity_message({"identity": identity, "run_id": RUN_ID}, self.request, RUN_ID)

    def test_directory_failure_sends_negative_ack_without_fallback(self):
        with patch.object(capture, "create_output", side_effect=PermissionError("not writable")):
            code, result = self.session(directory_failed=True)
        self.assertEqual((code, result["status"], result["output_dir"]), (1, "failed", None))
        self.assertIn("not writable", str(result["errors"]))
        self.assertFalse((self.root / "Docs").exists())

    def test_rejected_and_post_identity_missing_facts_publish_only_texts(self):
        self.facts["timeline"] = []
        self.facts["capture"].update(frames=[], windows=[], views=[])
        self.facts["status"] = "failed"
        code, result = self.session()
        self.assertEqual(code, 1)
        output, facts = self.load(result)
        self.assertEqual(facts["run.json"]["status"], "failed")
        self.assertEqual({p.name for p in output.iterdir()}, {"spatial.json", "run.json", "result.md"})
        code, result = self.session(no_facts=True)
        self.assertEqual(code, 1)
        output, facts = self.load(result)
        self.assertEqual(facts["run.json"]["capture"]["frames"], [])
        self.assertTrue(facts["run.json"]["missing_events"])

    def test_runtime_failure_missing_png_and_wrong_facts_token(self):
        for options in ({"exit_code": 3}, {"missing": "frames/frame-0002.png"}, {"duplicate": True}):
            code, result = self.session(**options)
            self.assertEqual((code, result["status"]), (2, "partial"), result)
            output, facts = self.load(result)
            self.assertEqual(facts["run.json"]["storage"]["total_bytes"], sum(p.stat().st_size for p in output.rglob("*") if p.is_file()))
            self.assertTrue(facts["run.json"]["limitations"])
        code, result = self.session(bad_token="facts")
        self.assertEqual((code, result["status"]), (1, "failed"))

    def test_timeout_before_identity_and_after_facts(self):
        self.request["timeout_seconds"] = 0.4
        code, result = self.session(timeout="before")
        self.assertEqual((code, result["output_dir"]), (1, None))
        self.assertIn("超时", str(result["errors"]))
        self.request["timeout_seconds"] = 1
        code, result = self.session(timeout="after_facts")
        self.assertEqual((code, result["status"]), (2, "partial"), result)
        _, facts = self.load(result)
        self.assertIn("超时", str(facts["run.json"]["limitations"]))

    def test_stdin_write_is_covered_by_total_deadline(self):
        self.request.update(timeout_seconds=0.4, large_input="x" * 200000)
        code, result = self.session(ignore_stdin=True)
        self.assertEqual((code, result["output_dir"]), (1, None))
        self.assertIn("stdin request", str(result["errors"]))

    def test_invalid_facts_after_identity_publish_failure_without_fabricated_events(self):
        self.facts["capture"]["frames"][0]["time_from_anchor_seconds"] = -9
        code, result = self.session()
        self.assertEqual((code, result["status"]), (1, "failed"))
        output, facts = self.load(result)
        self.assertEqual(facts["run.json"]["timeline"], [])
        self.assertEqual(facts["run.json"]["capture"]["frames"], [])
        self.assertEqual(len(facts["run.json"]["capture"]["views"]), 4)
        self.assertTrue((output / "result.md").is_file())

    def test_budget_exceedance_preserves_frames_and_converges_actual_bytes(self):
        output = capture.create_output(self.project, self.identity, RUN_ID)
        (output / "frames").mkdir()
        data = png()
        body = b"budget\0" + b"x" * 1_100_000
        chunk = struct.pack(">I", len(body)) + b"tEXt" + body + struct.pack(">I", zlib.crc32(b"tEXt" + body) & 0xffffffff)
        data = data[:-12] + chunk + data[-12:]
        for frame in self.facts["capture"]["frames"]:
            (output / frame["file"]).write_bytes(data)
        inventory = capture.frame_inventory(output, exporter.png_size)
        capture.publish(output, self.facts, inventory)
        run = json.loads((output / "run.json").read_bytes())
        self.assertEqual(run["status"], "partial")
        self.assertIn("15 MB", str(run["limitations"]))
        self.assertEqual(run["storage"]["total_bytes"], sum(p.stat().st_size for p in output.rglob("*") if p.is_file()))

    def test_schema_rejects_frame_traversal_bounds_nan_bad_event_and_dimensions(self):
        mutations = [lambda f: f["capture"]["frames"][0].update(file="../outside.png"),
                     lambda f: f["capture"]["frames"][0].update(time_from_anchor_seconds=-9),
                     lambda f: f["capture"]["frames"][0].update(event_id="hit"),
                     lambda f: f["capture"].update(composite_resolution=[640, 360]),
                     lambda f: f["timeline"][0].update(time_from_request_seconds=float("nan")),
                     lambda f: f.update(ue_raw_fields={}),
                     lambda f: f["capture"]["windows"][0].update(actual_frame_count=99)]
        for mutate in mutations:
            value = copy.deepcopy(self.facts)
            mutate(value)
            with self.assertRaises(capture.CaptureError):
                capture.validate_facts(value, self.identity, RUN_ID)

    def test_dropped_frame_density_and_real_fps_are_not_complete(self):
        self.facts["capture"]["windows"][0]["actual_fps"] = 24
        code, result = self.session()
        self.assertEqual((code, result["status"]), (2, "partial"))
        self.assertIn("不完整", str(result["errors"]))

    def test_overlapping_events_share_union_window_and_unique_microsecond_frames(self):
        facts = copy.deepcopy(self.facts)
        facts["timeline"] = [event for event in facts["timeline"] if event["event_type"] != "effect_applied"]
        facts["effects"] = []
        facts["timeline"][2]["time_from_request_seconds"] = 0.6
        window = facts["capture"]["windows"][0]
        window.update(end_offset_seconds=0.2, expected_frame_count=10, actual_frame_count=10)
        facts["capture"]["windows"] = [window]
        facts["capture"]["frames"] = [dict(
            file=f"frames/frame-{i + 1:04d}.png", window_id="release", frame_index=i + 1,
            time_from_request_seconds=0.4 + i / 30, time_from_anchor_seconds=-0.1 + i / 30,
            event_id="spawn" if i == 3 else "hit" if i == 6 else None,
            event_ids=["spawn"] if i == 3 else ["hit"] if i == 6 else [],
            camera_metadata=copy.deepcopy(facts["capture"]["frames"][0]["camera_metadata"])) for i in range(10)]
        self.assertEqual(capture.validate_facts(facts, self.identity, RUN_ID), [])
        facts["capture"]["frames"][1]["time_from_request_seconds"] = facts["capture"]["frames"][0]["time_from_request_seconds"]
        with self.assertRaises(capture.CaptureError):
            capture.validate_facts(facts, self.identity, RUN_ID)

    def test_line_pump_discards_logs_and_rejects_oversized_or_unframed_protocol(self):
        for data in (b"SKILLCAPTURE/1 {bad}\n", b"SKILLCAPTURE/1 {}", capture.PREFIX + b"x" * (capture.FACTS_LIMIT + 1) + b"\n"):
            pump = capture.LinePump(io.BytesIO(data))
            pump.thread.join(timeout=2)
            self.assertIsNotNone(pump.error)
        pump = capture.LinePump(io.BytesIO(b"ordinary log\n" * 10000))
        pump.thread.join(timeout=2)
        self.assertIsNone(pump.error)
        self.assertTrue(pump.messages.empty())
        with self.assertRaisesRegex(capture.CaptureError, "1 MiB"):
            capture.send(io.BytesIO(), "token", "request", request={"oversized": "x" * capture.REQUEST_LIMIT})

    def test_second_text_write_failure_preserves_first_and_no_sidecar(self):
        original = Path.open
        def opened(path, *args, **kwargs):
            if path.name == "result.md" and args and args[0] == "xb":
                raise PermissionError("result write failed")
            return original(path, *args, **kwargs)
        with patch.object(Path, "open", opened):
            code, result = self.session()
        self.assertEqual((code, result["status"]), (1, "failed"))
        output = Path(result["output_dir"])
        self.assertTrue((output / "spatial.json").is_file())
        self.assertFalse((output / "result.md").exists())
        self.assertEqual(len([p for p in output.rglob("*") if p.is_file()]), 16)
        self.assertIn("result write failed", str(result["errors"]))

    def test_inventory_rejects_extra_files_empty_frames_and_invalid_png(self):
        for relative, data in (("request.json", b"{}"), ("frames/frame-0001.png", b"bad")):
            output = self.root / ("bad" + str(len(data)))
            (output / relative).parent.mkdir(parents=True)
            (output / relative).write_bytes(data)
            with self.assertRaises(capture.CaptureError):
                capture.frame_inventory(output, exporter.png_size)
        output = self.root / "empty"
        (output / "frames").mkdir(parents=True)
        with self.assertRaises(capture.CaptureError):
            capture.frame_inventory(output, exporter.png_size)

    def test_inspect_cli_retains_request_file_transport(self):
        request_path = self.root / "request.json"
        request_path.write_text(json.dumps({"map": self.request["map"], "caster": {"player_index": 0}}), encoding="utf-8")
        def fake_ue(command, **kwargs):
            self.assertTrue(any(arg.startswith("-SkillLabSpatialExportRequest=") for arg in command))
            self.assertIn("-SkillLabSpatialExportMode=inspect", command)
            class Finished:
                def wait(self, **kwargs):
                    return 0
            return Finished()
        with patch.object(exporter.subprocess, "Popen", side_effect=fake_ue), contextlib.redirect_stdout(io.StringIO()) as stdout:
            code = exporter.main(["inspect", "--request", str(request_path), "--project", str(self.project), "--engine", str(self.project)])
        self.assertEqual(code, 1)  # mock 不伪造 inspect 的配置/receipt。
        result = json.loads(stdout.getvalue())
        self.assertTrue(Path(result["manifest_path"]).exists())
        self.assertEqual(exporter.read_json(Path(result["output_dir"]) / "request.json")["duration_seconds"], 0)
