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
from tools import skill_capture_projection as projection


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
                           "size_basis": "loaded_static_mesh_local_bounds",
                           "resource_local_bounds_extent_cm": [50, 50, 50]},
                   collision={"sphere_radius_cm": 18, "transform": {"position_cm": [81, 2, 73]}},
                   diagnostic_projections=[], frame_samples=[])
    facts["spatial_observations"] = [spatial]
    c = facts["capture"]
    c.update(views=[], observation_started_at_seconds=-0.25, observation_ended_at_seconds=3)
    for index, vid in enumerate(("player", "front", "side", "top")):
        c["views"].append({"view_id": vid, "view_type": "player_game_view" if index == 0 else "diagnostic_orthographic",
                           "projection": "game" if index == 0 else "orthographic",
                           "pane_rect_px": [[0, 0, 640, 360], [640, 0, 640, 360], [0, 360, 640, 360], [640, 360, 640, 360]][index],
                           "horizontal_axis": None if index == 0 else "character_forward" if vid == "side" else "character_right",
                           "vertical_axis": None if index == 0 else "character_forward" if vid == "top" else "world_up",
                           "camera_transform": None, "horizontal_fov_deg": None,
                           "orthographic_width_cm": None if index == 0 else 800,
                           **({"center_cm": None,
                               "center_source": "frame_caster_actor_origin_or_request_override",
                               "orthographic_width_source": "frame_default_or_request_override"} if index else {})})
    for wid, eid, kind, anchor in (("release", "spawn", "object_spawned", 0.5), ("impact", "hit", "target_hit", 1.5)):
        c["windows"].append(dict(window_id=wid, anchor_event=kind, anchor_event_id=eid,
                                  anchor_time_from_request_seconds=anchor, start_offset_seconds=-0.1,
                                  end_offset_seconds=0.1, target_fps=30, expected_frame_count=7,
                                  actual_frame_count=7, actual_fps=30))
        for step in range(-3, 4):
            index = len(c["frames"]) + 1
            frame_time = anchor + step / 30
            camera_views = []
            for view_index, view in enumerate(c["views"]):
                camera = {key: view[key] for key in ("view_id", "projection", "pane_rect_px", "horizontal_axis", "vertical_axis")}
                camera["projection"] = "perspective" if view_index == 0 else "orthographic"
                if view_index == 0:
                    camera["horizontal_axis"] = ""
                    camera["vertical_axis"] = ""
                camera["camera_transform"] = {"position_cm": [1, 2, 3], "rotation_pitch_yaw_roll_deg": [0, 0, 0]}
                camera["horizontal_fov_deg"] = 90 if view_index == 0 else None
                camera["orthographic_width_cm"] = None if view_index == 0 else 800
                if view_index:
                    camera.update(center_cm=[0, 0, 90], center_explicit=False,
                                  orthographic_width_explicit=False)
                camera_views.append(camera)
            spatial_samples = []
            for observation in facts["spatial_observations"]:
                if frame_time + 1e-6 < observation["time_from_request_seconds"]:
                    observation["frame_samples"].append({
                        "frame_id": f"frame-{index:04d}", "frame_index": index,
                        "frame_time_from_request_seconds": frame_time,
                        "sample_time_from_request_seconds": None, "time_delta_seconds": None,
                        "status": "not_sampled", "measurement": "not_sampled_before_observation_or_outside_lifetime"})
                    continue
                sample = {
                    "event_id": observation["event_id"], "event_type": observation["event_type"],
                    "object_id": observation["object_id"], "object_basis": observation["object_basis"],
                    "time_from_request_seconds": frame_time,
                    "world_simulation_time_seconds": 100 + frame_time,
                    "run_id": run_id, "measurement": "same_world_tick_before_scene_capture",
                    "status": "available", "actor_origin_status": "available",
                    "actor_origin": {"position_cm": [81 + frame_time, 2, 73],
                                     "rotation_pitch_yaw_roll_deg": [0, 10, 0], "scale": [1, 1, 1]},
                    "visual": {"status": "available", "component_id": "/Game/Test/Projectile.Mesh",
                               "world_transform": {"position_cm": [81 + frame_time, 2, 73],
                                                   "rotation_pitch_yaw_roll_deg": [0, 10, 0], "scale": [1, 1, 1]},
                               "local_bounds_center_cm": [0, 0, 0], "local_bounds_extent_cm": [50, 50, 50]},
                    "collision": {"status": "available", "component_id": "/Game/Test/Projectile.Collision",
                                  "world_transform": {"position_cm": [81 + frame_time, 2, 73],
                                                      "rotation_pitch_yaw_roll_deg": [0, 0, 0], "scale": [1, 1, 1]},
                                  "sphere_radius_cm": 18},
                    "reference": {"status": "available", "type": "actor_root", "identity": "/Game/Test/Caster",
                                  "measurement": "same_world_tick",
                                  "world_transform": {"position_cm": [1, 2, 3],
                                                      "rotation_pitch_yaw_roll_deg": [0, 0, 0], "scale": [1, 1, 1]}}
                }
                spatial_samples.append(sample)
                observation["frame_samples"].append({
                    "frame_id": f"frame-{index:04d}", "frame_index": index,
                    "frame_time_from_request_seconds": frame_time,
                    "sample_time_from_request_seconds": frame_time, "time_delta_seconds": 0,
                    "measurement": sample["measurement"]})
            c["frames"].append(dict(file=f"frames/frame-{index:04d}.png", window_id=wid, frame_index=index,
                                     frame_id=f"frame-{index:04d}", time_from_request_seconds=frame_time,
                                     world_simulation_time_seconds=100 + frame_time,
                                     time_from_anchor_seconds=step / 30, event_id=eid if step == 0 else None,
                                     event_ids=[eid] if step == 0 else [],
                                     camera_metadata={"camera_views": camera_views}, spatial_samples=spatial_samples))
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
for frame in facts['capture']['frames']:
    for sample in frame['spatial_samples']:
        sample['run_id'] = out.name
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
        self.assertLessEqual(len(md), 1200)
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

    def test_camera_definitions_and_frame_overrides_reconstruct_each_png(self):
        frames = self.facts["capture"]["frames"]
        changed = frames[1]["camera_metadata"]["camera_views"]
        changed[0]["camera_transform"]["position_cm"] = [10, 20, 30]
        changed[1]["center_cm"] = [120, 0, 90]
        changed[1]["orthographic_width_cm"] = 600

        code, result = self.session()
        self.assertEqual((code, result["status"]), (0, "complete"), result)
        _, documents = self.load(result)
        run = documents["run.json"]
        definitions = {view["view_id"]: view for view in run["capture"]["views"]}
        source_frames = {frame["frame_id"]: frame for frame in self.facts["capture"]["frames"]}
        for frame in run["capture"]["frames"]:
            self.assertNotIn("spatial_samples", frame)
            metadata = frame["camera_metadata"]
            self.assertEqual(set(metadata["view_definitions"]), set(definitions))
            overrides = {item["view_id"]: item for item in metadata["overrides"]}
            for view_id, definition in definitions.items():
                invariant = {key: copy.deepcopy(value) for key, value in definition.items()
                             if key not in {"view_id", "view_type", "center_source",
                                            "orthographic_width_source", "camera_baseline"}}
                restored = {"view_id": view_id, **invariant, **copy.deepcopy(definition["camera_baseline"])}
                restored.update(overrides.get(view_id, {}))
                restored.pop("view_id", None)
                expected = next(view for view in source_frames[frame["frame_id"]]["camera_metadata"]["camera_views"]
                                if view["view_id"] == view_id)
                expected = copy.deepcopy(expected)
                if view_id == "player":
                    expected["horizontal_axis"] = None
                    expected["vertical_axis"] = None
                self.assertEqual(restored, {key: value for key, value in expected.items() if key != "view_id"})
        spatial = documents["spatial.json"]
        self.assertEqual(spatial["observations"][0]["frame_samples"][3]["sample"]["run_id"], run["run_id"])

    def test_publish_accepts_positive_sub_micrometre_width_and_capsule_dimensions(self):
        view = self.facts["capture"]["views"][1]
        view["orthographic_width_cm"] = 5e-7
        frames = self.facts["capture"]["frames"]
        for frame in frames:
            camera = frame["camera_metadata"]["camera_views"][1]
            camera["orthographic_width_cm"] = 5e-7
            camera["orthographic_width_explicit"] = True
        collision = frames[3]["spatial_samples"][0]["collision"]
        collision.pop("sphere_radius_cm")
        collision.update(capsule_radius_cm=48, capsule_half_height_cm=88)

        code, result = self.session()
        self.assertEqual((code, result["status"]), (0, "complete"), result)
        _, documents = self.load(result)
        self.assertEqual(documents["run.json"]["capture"]["views"][1]["camera_baseline"]["orthographic_width_cm"], 5e-7)
        self.assertEqual(documents["spatial.json"]["observations"][0]["frame_samples"][3]["sample"]["collision"], collision)

    def test_anchor_at_window_boundary_reports_missing_neighbours_without_frame_ids(self):
        facts = copy.deepcopy(self.facts)
        anchor = facts["capture"]["frames"][3]
        facts["capture"]["frames"] = [anchor]
        observation = facts["spatial_observations"][0]
        observation["frame_samples"] = [x for x in observation["frame_samples"]
                                        if x["frame_id"] == anchor["frame_id"]]

        spatial = json.loads(projection.documents(facts)["spatial.json"])
        result = spatial["observations"][0]
        self.assertEqual([x["frame_id"] for x in result["frame_samples"]], [anchor["frame_id"]])
        missing = {"frame_id": None, "status": "not_sampled", "reason": "window_boundary"}
        self.assertEqual(result["missing_anchor_neighbours"], {"previous": missing, "next": missing})

    def test_default_summary_stays_bounded_for_many_targets_and_frames(self):
        facts = copy.deepcopy(self.facts)
        template = facts["timeline"][2]
        facts["timeline"].extend(dict(template, event_id=f"hit-{i}", target_id=100 + i,
                                      target_actor_path=f"/Game/Test/Target{i}") for i in range(19))
        spatial = dict(event_id="spawn", event_type="object_spawned", time_from_request_seconds=0.5,
                       object_id="projectile", position_cm=[1, 2, 3], rotation_pitch_yaw_roll_deg=[0, 0, 0],
                       direction_vector=[1, 0, 0], coordinate_space="world", reference_description="fixture",
                       object_basis="projectile_actor_origin", reference=None, relative_transform=None,
                       effective_configuration=None, visual=None, collision=None, diagnostic_projections=[])
        facts["spatial_observations"] = [dict(spatial, object_id=f"target-{i}") for i in range(20)]
        facts["effects"] = [dict(event_id="hit", request_id=1, cast_id=1, target_id=7,
                                 target_actor_path="/Game/Test/Enemy", submission_id=None,
                                 effect_instance_id=None, effect_operation_id="effect-0",
                                 effect_type="Damage", requested_amount=20, actual_amount=20,
                                 value_before=100, value_after=80, time_from_request_seconds=1.5)]
        facts["effects"].extend(dict(event_id="hit", request_id=1, cast_id=1, target_id=100 + i,
                                     target_actor_path=f"/Game/Test/Target{i}", submission_id=None,
                                     effect_instance_id=None, effect_operation_id=f"effect-{i + 1}",
                                     effect_type="Damage", requested_amount=20, actual_amount=20,
                                     value_before=100, value_after=80, time_from_request_seconds=1.5)
                                for i in range(19))
        facts["effective_parameters"] = [dict(name=f"p{i}", label=f"Parameter {i}", value=i,
                                                unit="cm", meaning="test", source="fixture")
                                         for i in range(20)]
        facts["capture"]["windows"] = [dict(facts["capture"]["windows"][0], window_id=f"w{i}")
                                        for i in range(20)]
        summary = capture.markdown(facts).decode("utf-8")
        self.assertLessEqual(len(summary), 1200)
        self.assertIn("20 个唯一目标，20 条效果", summary)
        self.assertIn("另有 19 个空间对象记录", summary)
        self.assertEqual(sum(line.startswith("- 目标 ") and not line.startswith("- 目标结果")
                             for line in summary.splitlines()), 5)

    def test_projectile_summary_uses_short_target_identity_and_preserves_limits(self):
        facts = copy.deepcopy(self.facts)
        target_path = ("/Game/SkillLab/L_SkillLab_NavTest.L_SkillLab_NavTest:"
                       "PersistentLevel.SkillLabCharacter_3")
        for record in facts["timeline"] + facts["effects"]:
            if record["target_id"] == 7:
                record["target_actor_path"] = target_path
        spawn_frame = facts["capture"]["frames"][3]
        spawn_frame["spatial_samples"][0]["actor_origin"]["position_cm"] = [
            -10.43397466619696, -82.45180462319351, 149.91620998014923,
        ]
        bounds = [50, 50, 8.040613564774899e-15]
        facts["spatial_observations"][0]["visual"]["resource_local_bounds_extent_cm"] = bounds

        summary = capture.markdown(facts).decode("utf-8")
        self.assertLessEqual(len(summary), 1200)
        self.assertIn("目标 SkillLabCharacter_3 (7)", summary)
        self.assertIn("[-10.43, -82.45, 149.92]", summary)
        self.assertIn("[50, 50, 0] cm", summary)
        spatial = json.loads(projection.documents(facts)["spatial.json"])
        self.assertEqual(spatial["observations"][0]["visual"]["resource_local_bounds_extent_cm"], bounds)
        self.assertNotIn(target_path, summary)

        limitation = "真实采样限制" * 200
        facts["limitations"] = [limitation]
        summary = capture.markdown(facts).decode("utf-8")
        self.assertIn("摘要超过 1200 字符", summary)
        self.assertIn(limitation, summary)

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
            if "missing" in options:
                valid_ids = {frame["frame_id"] for frame in facts["run.json"]["capture"]["frames"]}
                self.assertNotIn("frame-0002", valid_ids)
                observations = facts["spatial.json"]["observations"]
                self.assertTrue(all(ref["frame_id"] in valid_ids for ref in observations[0]["frame_samples"]))
                self.assertTrue(all(projection["frame_id"] in valid_ids
                                    for projection in observations[0]["diagnostic_projections"]))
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

    def test_schema_checks_frame_sample_identity_time_and_reference(self):
        mutations = [
            lambda f: f["capture"]["frames"][3]["spatial_samples"][0].update(run_id="other-run"),
            lambda f: f["capture"]["frames"][3]["spatial_samples"][0].update(object_id="other-object"),
            lambda f: f["capture"]["frames"][3]["spatial_samples"][0].update(time_from_request_seconds=0.6),
            lambda f: f["capture"]["frames"][3]["spatial_samples"][0].update(world_simulation_time_seconds=999),
            lambda f: f["spatial_observations"][0]["frame_samples"][3].update(frame_id="missing-frame"),
            lambda f: f["spatial_observations"][0]["frame_samples"][3].update(frame_time_from_request_seconds=0.7),
            lambda f: f["spatial_observations"][0]["frame_samples"].pop(3),
            lambda f: f["spatial_observations"][0]["diagnostic_projections"][0].update(frame_index=5),
        ]
        for mutate in mutations:
            facts = copy.deepcopy(self.facts)
            mutate(facts)
            with self.subTest(mutation=mutate):
                with self.assertRaises(capture.CaptureError):
                    capture.validate_facts(facts, self.identity, RUN_ID)

    def test_spatial_associations_are_limited_to_anchor_and_adjacent_frames(self):
        facts = copy.deepcopy(self.facts)
        observation = facts["spatial_observations"][0]
        frames = facts["capture"]["frames"]
        sample_template = copy.deepcopy(frames[10]["spatial_samples"][0])
        observation.update(event_id="hit", event_type="target_hit", time_from_request_seconds=1.5,
                           object_id="target-7", object_basis="target_actor_origin", diagnostic_projections=[])
        observation["frame_samples"] = []
        for frame in frames:
            frame["spatial_samples"] = []
            if frame["frame_id"] not in {"frame-0010", "frame-0011", "frame-0012"}:
                continue
            if frame["frame_id"] == "frame-0010":
                observation["frame_samples"].append({
                    "frame_id": frame["frame_id"], "frame_index": frame["frame_index"],
                    "frame_time_from_request_seconds": frame["time_from_request_seconds"],
                    "sample_time_from_request_seconds": None, "time_delta_seconds": None,
                    "status": "not_sampled", "measurement": "not_sampled_before_observation_registration"})
                continue
            sample = copy.deepcopy(sample_template)
            sample.update(event_id="hit", event_type="target_hit", object_id="target-7",
                          object_basis="target_actor_origin",
                          time_from_request_seconds=frame["time_from_request_seconds"],
                          world_simulation_time_seconds=frame["world_simulation_time_seconds"])
            frame["spatial_samples"].append(sample)
            observation["frame_samples"].append({
                "frame_id": frame["frame_id"], "frame_index": frame["frame_index"],
                "frame_time_from_request_seconds": frame["time_from_request_seconds"],
                "sample_time_from_request_seconds": sample["time_from_request_seconds"],
                "time_delta_seconds": 0, "measurement": sample["measurement"]})
        neighbor = frames[11]
        projection = dict(self.facts["spatial_observations"][0]["diagnostic_projections"][0],
                          event_id="hit", frame_time_from_request_seconds=neighbor["time_from_request_seconds"],
                          frame_id=neighbor["frame_id"], frame_index=neighbor["frame_index"])
        observation["diagnostic_projections"].append(projection)
        self.assertNotIn("hit", neighbor["event_ids"])
        self.assertEqual(capture.validate_facts(facts, self.identity, RUN_ID), [])

        facts["spatial_observations"][0]["frame_samples"] = [
            ref for ref in facts["spatial_observations"][0]["frame_samples"] if ref["frame_id"] != "frame-0010"]
        issues = capture.validate_facts(facts, self.identity, RUN_ID)
        self.assertTrue(any("缺少必需帧引用 frame-0010" in issue for issue in issues))

    def test_approximate_frame_sample_preserves_real_time_delta(self):
        facts = copy.deepcopy(self.facts)
        frame = facts["capture"]["frames"][3]
        sample = frame["spatial_samples"][0]
        sample["measurement"] = "approximate_world_sample_before_scene_capture"
        sample["time_from_request_seconds"] += 0.001
        sample["world_simulation_time_seconds"] += 0.001
        sample_ref = facts["spatial_observations"][0]["frame_samples"][3]
        sample_ref["sample_time_from_request_seconds"] += 0.001
        sample_ref["time_delta_seconds"] = 0.001
        sample_ref["measurement"] = sample["measurement"]

        issues = capture.validate_facts(facts, self.identity, RUN_ID)
        self.assertTrue(any("+0.001000s" in issue for issue in issues))
        summary = capture.markdown(facts).decode("utf-8")
        self.assertIn("PNG +0.500s/实测 +0.501s (差 +0.001000s)", summary)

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
            frame_id=f"frame-{i + 1:04d}", world_simulation_time_seconds=100 + 0.4 + i / 30,
            time_from_request_seconds=0.4 + i / 30, time_from_anchor_seconds=-0.1 + i / 30,
            event_id="spawn" if i == 3 else "hit" if i == 6 else None,
            event_ids=["spawn"] if i == 3 else ["hit"] if i == 6 else [],
            camera_metadata=copy.deepcopy(facts["capture"]["frames"][0]["camera_metadata"]),
            spatial_samples=[]) for i in range(10)]
        facts["spatial_observations"] = []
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
