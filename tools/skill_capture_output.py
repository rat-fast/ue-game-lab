"""Capture IPC v1：只在最终身份目录发布事实、Markdown 和 UE PNG。"""
from __future__ import annotations

from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import queue
import re
import secrets
import subprocess
import threading
import time
import uuid

try:
    from . import skill_capture_projection
except ImportError:
    import skill_capture_projection

PROTOCOL = "skill_capture_v1"
PREFIX = b"SKILLCAPTURE/1 "
REQUEST_LIMIT = 1024 * 1024
FACTS_LIMIT = 16 * 1024 * 1024
RUN_PATTERN = re.compile(r"[0-9]{8}T[0-9]{6}-[0-9a-f]{8}\Z")
FRAME_PATTERN = re.compile(r"frames/frame-([0-9]{4,})\.png\Z")
EVENTS = {"request_accepted", "request_rejected", "cast_started", "release_notify",
          "submission_committed", "object_spawned", "target_selected", "target_hit", "effect_applied",
          "cast_completed", "cast_cancelled", "cast_failed", "observation_ended"}
ROOT_FIELDS = {"schema_version", "run_id", "status", "started_at", "ended_at", "identity",
               "request", "effective_parameters", "timeline", "effects", "spatial_observations",
               "capture", "missing_events", "limitations", "storage"}


class CaptureError(ValueError):
    pass


def encoded(value):
    return (json.dumps(value, ensure_ascii=False, indent=2, allow_nan=False) + "\n").encode("utf-8")


def new_run_id():
    return datetime.now().strftime("%Y%m%dT%H%M%S") + "-" + secrets.token_hex(4)


def safe_segment(value, *, character=False):
    # ASCII slug 避免 Windows Unicode/大小写折叠差异；原始身份仅保留在 JSON。
    slug = re.sub(r"[^A-Za-z0-9_-]+", "_", value).strip(" ._")[:48] or "identity"
    if re.fullmatch(r"(?i:CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])", slug):
        slug = "_" + slug
    if character or slug != value:
        slug += "-" + hashlib.sha256(value.encode("utf-8")).hexdigest()[:16]
    return slug


def checked_path(path, root):
    # 不接受 junction/reparse，即使当前链接目标恰好仍在根内。
    for part in (path, *path.parents):
        if part.exists() or part.is_symlink():
            info = part.lstat()
            if part.is_symlink() or getattr(info, "st_file_attributes", 0) & 0x400:
                raise CaptureError(f"输出路径包含 symlink/reparse: {part}")
    resolved = path.resolve()
    if not resolved.is_relative_to(root.resolve()):
        raise CaptureError("输出路径越过固定 Capture 根目录")
    return resolved


def create_output(project, identity, run_id):
    root = project.parent / "Docs/ArtWorkflow/SkillCaptures"
    parent = root / safe_segment(identity["full_character_identity"], character=True) / safe_segment(identity["skill_id"])
    checked_path(parent, root)
    parent.mkdir(parents=True, exist_ok=True)
    checked_path(parent, root)
    for _ in range(64):
        output = parent / run_id
        checked_path(output, root)
        try:
            output.mkdir(exist_ok=False)
        except FileExistsError:
            run_id = run_id[:16] + secrets.token_hex(4)
            continue
        return checked_path(output, root)
    raise CaptureError("RunId 排他创建连续冲突")


def fields(value, names, label):
    if not isinstance(value, dict) or set(value) != set(names.split() if isinstance(names, str) else names):
        raise CaptureError(f"{label} 字段不符合 schema v1")


def schema_fields(value, required, optional, label):
    required = set(required.split() if isinstance(required, str) else required)
    optional = set(optional.split() if isinstance(optional, str) else optional)
    if not isinstance(value, dict) or not required <= value.keys() or value.keys() - required - optional:
        raise CaptureError(f"{label} 字段不符合 schema v1")


def number(value, label, minimum=None):
    if type(value) not in (int, float) or not math.isfinite(value) or (minimum is not None and value < minimum):
        raise CaptureError(f"{label} 必须是有效有限数值")
    return value


def text(value, label, nullable=False):
    if nullable and value is None:
        return
    if not isinstance(value, str) or not value.strip() or any(ord(c) < 32 for c in value):
        raise CaptureError(f"{label} 必须是非空且无控制字符的字符串")


def vector(value, label, nullable=True, length=3):
    if value is None and nullable:
        return
    if not isinstance(value, list) or len(value) != length:
        raise CaptureError(f"{label} 必须是 {length} 分量数组或 null")
    for component in value:
        number(component, label)


def validate_transform(value, label, *, scale=True):
    names = "position_cm rotation_pitch_yaw_roll_deg scale" if scale else "position_cm rotation_pitch_yaw_roll_deg"
    fields(value, names, label)
    for key in names.split():
        vector(value[key], f"{label}.{key}", nullable=False)


def validate_component_sample(component, label):
    schema_fields(component, "status world_transform",
                  "component_id local_bounds_center_cm local_bounds_extent_cm sphere_radius_cm capsule_radius_cm capsule_half_height_cm",
                  label)
    if component["status"] not in {"available", "unavailable", "not_applicable"}:
        raise CaptureError(f"{label}.status 错误")
    text(component.get("component_id"), f"{label}.component_id", nullable=True)
    if component["world_transform"] is not None:
        validate_transform(component["world_transform"], f"{label}.world_transform")
    if component["status"] == "available" and component["world_transform"] is None:
        raise CaptureError(f"{label} available 时必须有 world_transform")
    if component["status"] == "available":
        text(component.get("component_id"), f"{label}.component_id")
    for key in ("local_bounds_center_cm", "local_bounds_extent_cm"):
        if key in component and component[key] is not None:
            vector(component[key], f"{label}.{key}", nullable=False)
    for key in ("sphere_radius_cm", "capsule_radius_cm", "capsule_half_height_cm"):
        if component.get(key) is not None:
            number(component[key], f"{label}.{key}", 0)


def validate_frame_spatial_sample(sample, run_id, label):
    schema_fields(sample,
                  "event_id event_type object_id object_basis time_from_request_seconds world_simulation_time_seconds run_id measurement status actor_origin visual collision reference",
                  "actor_origin_status missing_reason", label)
    for key in ("event_id", "event_type", "object_id", "run_id", "measurement"):
        text(sample[key], f"{label}.{key}")
    text(sample["object_basis"], f"{label}.object_basis", nullable=True)
    text(sample.get("actor_origin_status"), f"{label}.actor_origin_status", nullable=True)
    text(sample.get("missing_reason"), f"{label}.missing_reason", nullable=True)
    if sample["run_id"] != run_id or sample["status"] not in {"available", "unavailable"}:
        raise CaptureError(f"{label} RunId 或 status 错误")
    number(sample["time_from_request_seconds"], f"{label}.time_from_request_seconds")
    number(sample["world_simulation_time_seconds"], f"{label}.world_simulation_time_seconds")
    if sample["actor_origin"] is not None:
        validate_transform(sample["actor_origin"], f"{label}.actor_origin")
    if sample["status"] == "available" and sample["actor_origin"] is None:
        raise CaptureError(f"{label} available 时必须有 actor_origin")
    validate_component_sample(sample["visual"], f"{label}.visual")
    validate_component_sample(sample["collision"], f"{label}.collision")
    reference = sample["reference"]
    schema_fields(reference, "status world_transform", "type identity measurement", f"{label}.reference")
    if reference["status"] not in {"available", "unavailable", "not_applicable"}:
        raise CaptureError(f"{label}.reference.status 错误")
    for key in ("type", "identity", "measurement"):
        if key in reference:
            text(reference[key], f"{label}.reference.{key}", nullable=True)
    if reference["world_transform"] is not None:
        validate_transform(reference["world_transform"], f"{label}.reference.world_transform")
    if reference["status"] == "available" and reference["world_transform"] is None:
        raise CaptureError(f"{label}.reference available 时必须有 world_transform")


def validate_orthographic_width(value, label):
    if number(value, label) <= 0:
        raise CaptureError(f"{label} 必须为正数")


def validate_camera_view(camera, label):
    schema_fields(camera, "view_id projection pane_rect_px camera_transform horizontal_axis vertical_axis horizontal_fov_deg orthographic_width_cm",
                  "center_cm center_explicit orthographic_width_explicit", label)
    if camera["view_id"] not in {"player", "front", "side", "top"}:
        raise CaptureError(f"{label}.view_id 未知")
    expected_rects = {"player": [0, 0, 640, 360], "front": [640, 0, 640, 360],
                      "side": [0, 360, 640, 360], "top": [640, 360, 640, 360]}
    if camera["pane_rect_px"] != expected_rects[camera["view_id"]]:
        raise CaptureError(f"{label}.pane_rect_px 错误")
    validate_transform(camera["camera_transform"], f"{label}.camera_transform", scale=False)
    if camera["view_id"] == "player":
        if (camera["projection"] != "perspective" or camera["orthographic_width_cm"] is not None
                or camera["horizontal_axis"] not in (None, "")
                or camera["vertical_axis"] not in (None, "")):
            raise CaptureError(f"{label} player 投影字段错误")
        number(camera["horizontal_fov_deg"], f"{label}.horizontal_fov_deg", 0.000001)
        if camera["horizontal_fov_deg"] >= 180:
            raise CaptureError(f"{label}.horizontal_fov_deg 超出范围")
    else:
        axes = {"front": ("character_right", "world_up"), "side": ("character_forward", "world_up"),
                "top": ("character_right", "character_forward")}
        if (camera["projection"] != "orthographic" or camera["horizontal_fov_deg"] is not None
                or (camera["horizontal_axis"], camera["vertical_axis"]) != axes[camera["view_id"]]):
            raise CaptureError(f"{label} 诊断视图投影/轴向错误")
        validate_orthographic_width(camera["orthographic_width_cm"], f"{label}.orthographic_width_cm")
        vector(camera.get("center_cm"), f"{label}.center_cm", nullable=False)
        if type(camera.get("center_explicit")) is not bool or type(camera.get("orthographic_width_explicit")) is not bool:
            raise CaptureError(f"{label} 取景覆盖标记必须为布尔值")


def identity_message(message, request, run_id):
    identity = message.get("identity")
    fields(identity, "project map full_character_identity character_label skill_id", "identity_ready.identity")
    for key, value in identity.items():
        text(value, "identity." + key)
    if (message.get("run_id") != run_id or not RUN_PATTERN.fullmatch(run_id)
            or identity["project"] != Path(request["project_path"]).stem
            or identity["map"] != request["map"] or identity["skill_id"] != request["skill_id"]
            or not identity["full_character_identity"].startswith("/")):
        raise CaptureError("identity_ready 与当前请求/RunId/完整角色路径不匹配")
    return identity


class LinePump:
    """有界行缓存；普通引擎日志即时丢弃，不进入消息队列或磁盘。"""
    def __init__(self, stream):
        self.messages = queue.Queue(maxsize=8)
        self.done = threading.Event()
        self.error = None
        self.stream = stream
        self.thread = threading.Thread(target=self.read, daemon=True)
        self.thread.start()

    def read(self):
        try:
            while True:
                line = self.stream.readline(FACTS_LIMIT + len(PREFIX) + 2)
                if not line:
                    break
                protocol_line = line.startswith(PREFIX)
                if not line.endswith(b"\n"):
                    if protocol_line:
                        raise CaptureError("协议行超长或未以换行结束")
                    # 超长普通日志也持续排空，不累积整个日志行。
                    while line and not line.endswith(b"\n"):
                        line = self.stream.readline(65536)
                    continue
                if not protocol_line:
                    continue
                payload = line[len(PREFIX):].rstrip(b"\r\n")
                if len(payload) > FACTS_LIMIT:
                    raise CaptureError("facts 消息超过 16 MiB")
                message = json.loads(payload.decode("utf-8"))
                if not isinstance(message, dict):
                    raise CaptureError("协议消息必须是对象")
                try:
                    self.messages.put_nowait(message)
                except queue.Full as exc:
                    raise CaptureError("协议消息数量超限") from exc
        except (OSError, ValueError, RecursionError) as exc:
            self.error = str(exc)
        finally:
            self.done.set()


def send(stream, token, kind, **values):
    data = (json.dumps({"protocol": PROTOCOL, "type": kind, "run_token": token, **values},
                       ensure_ascii=False, allow_nan=False) + "\n").encode("utf-8")
    if len(data) > REQUEST_LIMIT:
        raise CaptureError("stdin 消息超过 1 MiB")
    stream.write(data)
    stream.flush()


def send_before_deadline(stream, token, kind, deadline, **values):
    # UE 启动后可能尚未读 stdin；管道写本身也必须受同一总墙钟期限约束。
    finished = threading.Event()
    errors = []
    def write():
        try:
            send(stream, token, kind, **values)
        except (OSError, ValueError) as exc:
            errors.append(exc)
        finally:
            finished.set()
    thread = threading.Thread(target=write, daemon=True)
    thread.start()
    if not finished.wait(max(0, deadline - time.monotonic())):
        raise CaptureError(f"UE 墙钟超时：stdin {kind} 未完成")
    if errors:
        raise errors[0]


def empty_facts(identity, request, run_id, started):
    facts = {"schema_version": 1, "run_id": run_id, "status": "failed", "started_at": started,
            "ended_at": datetime.now(timezone.utc).isoformat(),
            "identity": {"project": identity["project"], "map": identity["map"],
                         "character_id": identity["full_character_identity"],
                         "character_label": identity["character_label"], "skill_id": identity["skill_id"]},
            "request": {"target_category": request.get("test_intent", {}).get("target_category"),
                        "intent": None, "overrides": request.get("test_intent", {})},
            "effective_parameters": [], "timeline": [], "effects": [], "spatial_observations": [],
            "capture": {"views": [], "composite_resolution": [1280, 720], "windows": [], "frames": [],
                        "observation_started_at_seconds": None, "observation_ended_at_seconds": None},
            "missing_events": ["未取得可信的完整 facts；运行事件与视图未知"],
            "limitations": [], "storage": {}}
    for index, vid in enumerate(("player", "front", "side", "top")):
        facts["capture"]["views"].append({
            "view_id": vid, "view_type": "player_game_view" if index == 0 else "diagnostic_orthographic",
            "projection": "game" if index == 0 else "orthographic",
            "pane_rect_px": [[0, 0, 640, 360], [640, 0, 640, 360], [0, 360, 640, 360], [640, 360, 640, 360]][index],
            "horizontal_axis": None if index == 0 else "character_forward" if vid == "side" else "character_right",
            "vertical_axis": None if index == 0 else "character_forward" if vid == "top" else "world_up",
            "camera_transform": {"position_cm": None, "rotation_pitch_yaw_roll_deg": None},
            "horizontal_fov_deg": None, "orthographic_width_cm": None,
            **({"center_cm": None,
                "center_source": "frame_caster_actor_origin_or_request_override",
                "orthographic_width_source": "frame_default_or_request_override"} if index else {})})
    return facts


def validate_facts(facts, identity, run_id):
    fields(facts, ROOT_FIELDS, "facts")
    if type(facts["schema_version"]) is not int or facts["schema_version"] != 1:
        raise CaptureError("facts.schema_version 必须为整数 1")
    if facts["run_id"] != run_id or facts["status"] not in {"complete", "partial", "failed"}:
        raise CaptureError("facts RunId 或 status 错误")
    expected_identity = {"project": identity["project"], "map": identity["map"],
                         "character_id": identity["full_character_identity"],
                         "character_label": identity["character_label"], "skill_id": identity["skill_id"]}
    if facts["identity"] != expected_identity:
        raise CaptureError("facts identity 与握手身份不一致")
    for key in ("started_at", "ended_at"):
        if facts[key] is not None:
            text(facts[key], key)
            try:
                if datetime.fromisoformat(facts[key].replace("Z", "+00:00")).tzinfo is None:
                    raise ValueError("缺少时区")
            except ValueError as exc:
                raise CaptureError(f"{key} 必须为带时区的 ISO 8601") from exc
    fields(facts["request"], "target_category intent overrides", "facts.request")
    if facts["request"]["target_category"] not in {None, "unit", "ground", "self", "direction"}:
        raise CaptureError("facts.request.target_category 错误")
    text(facts["request"]["intent"], "intent", nullable=True)
    if not isinstance(facts["request"]["overrides"], dict):
        raise CaptureError("request.overrides 必须为对象")
    record_fields = {
        "effective_parameters": "name label value unit meaning source",
        "timeline": "event_id event_type time_from_request_seconds request_id cast_id target_id result target_actor_path submission_id effect_instance_id effect_operation_id",
        "effects": "event_id request_id cast_id target_id target_actor_path submission_id effect_instance_id effect_operation_id effect_type requested_amount actual_amount value_before value_after time_from_request_seconds",
        "spatial_observations": "event_id event_type time_from_request_seconds object_id position_cm rotation_pitch_yaw_roll_deg direction_vector coordinate_space reference_description object_basis reference relative_transform effective_configuration visual collision diagnostic_projections frame_samples",
    }
    for key, names in record_fields.items():
        if not isinstance(facts[key], list):
            raise CaptureError(f"{key} 必须为数组")
        for item in facts[key]:
            fields(item, names, key)
    for parameter in facts["effective_parameters"]:
        for key in ("name", "label", "meaning", "source"):
            text(parameter[key], "parameter." + key)
        text(parameter["unit"], "parameter.unit", nullable=True)
    for key in ("missing_events", "limitations"):
        if not isinstance(facts[key], list) or any(not isinstance(item, str) for item in facts[key]):
            raise CaptureError(f"{key} 必须为字符串数组")
    events, previous = {}, -math.inf
    for event in facts["timeline"]:
        text(event["event_id"], "event_id")
        t = number(event["time_from_request_seconds"], "event.time")
        if event["event_id"] in events or event["event_type"] not in EVENTS or t < previous:
            raise CaptureError("timeline 事件重复、枚举错误或未按时间排序")
        for key in ("request_id", "cast_id", "target_id"):
            if event[key] is not None and type(event[key]) not in (int, str):
                raise CaptureError(f"timeline.{key} 必须是整数、字符串或 null")
        for key in ("target_actor_path", "submission_id", "effect_instance_id", "effect_operation_id"):
            text(event[key], "timeline." + key, nullable=True)
        events[event["event_id"]] = event
        previous = t
    for effect in facts["effects"]:
        text(effect["effect_type"], "effect_type")
        source_event = events.get(effect["event_id"])
        if (not source_event or source_event["event_type"] != "effect_applied"
                or source_event["time_from_request_seconds"] != effect["time_from_request_seconds"]
                or source_event["request_id"] != effect["request_id"]
                or source_event["cast_id"] != effect["cast_id"]):
            raise CaptureError("effects 未对应同一事件、请求和 Cast")
        for key in ("target_actor_path", "submission_id", "effect_instance_id", "effect_operation_id"):
            text(effect[key], "effect." + key, nullable=True)
        for key in ("requested_amount", "actual_amount", "value_before", "value_after"):
            if effect[key] is not None:
                number(effect[key], key)
        number(effect["time_from_request_seconds"], "effect.time")
    spatial_by_identity = {}
    for spatial in facts["spatial_observations"]:
        event = events.get(spatial["event_id"])
        if not event or any(spatial[k] != event[k] for k in ("event_type", "time_from_request_seconds")):
            raise CaptureError("spatial_observations 未对应真实 timeline 事件")
        identity_key = (spatial["event_id"], spatial["object_id"])
        if identity_key in spatial_by_identity:
            raise CaptureError("spatial_observations event/object 身份重复")
        spatial_by_identity[identity_key] = spatial
        for key in ("position_cm", "rotation_pitch_yaw_roll_deg", "direction_vector"):
            vector(spatial[key], key)
        if spatial["position_cm"] is not None:
            text(spatial["coordinate_space"], "coordinate_space")
        for key in ("object_id", "reference_description", "coordinate_space"):
            text(spatial[key], key, nullable=True)
        text(spatial["object_basis"], "object_basis", nullable=True)
        reference = spatial["reference"]
        if reference is not None:
            fields(reference, "identity type semantic world_transform time_from_request_seconds time_delta_seconds measurement", "spatial.reference")
            text(reference["identity"], "reference.identity", nullable=True)
            text(reference["type"], "reference.type")
            text(reference["semantic"], "reference.semantic")
            text(reference["measurement"], "reference.measurement")
            number(reference["time_from_request_seconds"], "reference.time")
            number(reference["time_delta_seconds"], "reference.time_delta_seconds")
            if reference["world_transform"] is not None:
                fields(reference["world_transform"], "position_cm rotation_pitch_yaw_roll_deg scale", "reference.world_transform")
                for key in ("position_cm", "rotation_pitch_yaw_roll_deg", "scale"):
                    vector(reference["world_transform"][key], "reference." + key, nullable=False)
        relative = spatial["relative_transform"]
        if relative is not None:
            fields(relative, "position_cm rotation_pitch_yaw_roll_deg", "spatial.relative_transform")
            vector(relative["position_cm"], "relative.position_cm", nullable=False)
            vector(relative["rotation_pitch_yaw_roll_deg"], "relative.rotation", nullable=False)
        for key in ("effective_configuration", "visual", "collision"):
            if spatial[key] is not None and not isinstance(spatial[key], dict):
                raise CaptureError(f"spatial.{key} 必须是对象或 null")
        if not isinstance(spatial["diagnostic_projections"], list):
            raise CaptureError("spatial.diagnostic_projections 必须是数组")
        if not isinstance(spatial["frame_samples"], list):
            raise CaptureError("spatial.frame_samples 必须是数组")
        seen_sample_frames = set()
        for sample_ref in spatial["frame_samples"]:
            schema_fields(sample_ref,
                          "frame_id frame_index frame_time_from_request_seconds sample_time_from_request_seconds time_delta_seconds measurement",
                          "status", "spatial.frame_sample")
            text(sample_ref["frame_id"], "spatial.frame_sample.frame_id")
            text(sample_ref["measurement"], "spatial.frame_sample.measurement")
            if type(sample_ref["frame_index"]) is not int or sample_ref["frame_index"] < 1:
                raise CaptureError("spatial.frame_sample.frame_index 必须为正整数")
            if sample_ref["frame_id"] in seen_sample_frames:
                raise CaptureError("spatial.frame_samples frame_id 重复")
            seen_sample_frames.add(sample_ref["frame_id"])
            frame_time = sample_ref["frame_time_from_request_seconds"]
            sample_time = sample_ref["sample_time_from_request_seconds"]
            time_delta = sample_ref["time_delta_seconds"]
            number(frame_time, "spatial.frame_sample.frame_time")
            if sample_ref.get("status") == "not_sampled":
                if sample_time is not None or time_delta is not None:
                    raise CaptureError("not_sampled frame_sample 的样本时间和差值必须为 null")
            else:
                if "status" in sample_ref or sample_time is None or time_delta is None:
                    raise CaptureError("已采样 frame_sample 必须带样本时间和差值")
                number(sample_time, "spatial.frame_sample.sample_time")
                number(time_delta, "spatial.frame_sample.time_delta")
                if abs(sample_time - frame_time - time_delta) > 1e-6:
                    raise CaptureError("frame_sample 时间差与帧/样本时间不一致")
        for projection in spatial["diagnostic_projections"]:
            fields(projection, "view_id frame_time_from_request_seconds event_id coordinate_system object_position_px object_in_front_of_camera object_inside_pane reference_position_px frame_id frame_index", "spatial.diagnostic_projection")
            if projection["view_id"] not in {"front", "side", "top"} or projection["coordinate_system"] != "pane_local_pixels":
                raise CaptureError("diagnostic projection 视图或像素坐标语义错误")
            number(projection["frame_time_from_request_seconds"], "projection.frame_time")
            vector(projection["object_position_px"], "projection.object_position_px", nullable=False, length=2)
            vector(projection["reference_position_px"], "projection.reference_position_px", length=2)
            text(projection["event_id"], "projection.event_id")
            text(projection["frame_id"], "projection.frame_id")
            if type(projection["frame_index"]) is not int or projection["frame_index"] < 1:
                raise CaptureError("projection.frame_index 必须为正整数")
            if type(projection["object_in_front_of_camera"]) is not bool or type(projection["object_inside_pane"]) is not bool:
                raise CaptureError("projection 可见状态必须为布尔值")
    capture = facts["capture"]
    fields(capture, "views composite_resolution windows frames observation_started_at_seconds observation_ended_at_seconds", "capture")
    if capture["composite_resolution"] != [1280, 720]:
        raise CaptureError("合成图必须为 1280×720")
    for key in ("views", "windows", "frames"):
        if not isinstance(capture[key], list):
            raise CaptureError(f"capture.{key} 必须为数组")
    for key in ("observation_started_at_seconds", "observation_ended_at_seconds"):
        if capture[key] is not None:
            number(capture[key], key)
    view_ids = []
    views_by_id = {}
    for view in capture["views"]:
        schema_fields(view,
                      "view_id view_type projection pane_rect_px horizontal_axis vertical_axis camera_transform horizontal_fov_deg orthographic_width_cm",
                      "center_cm center_source orthographic_width_source", "view")
        vid = view["view_id"]
        if vid not in ("player", "front", "side", "top"):
            raise CaptureError("未知视图")
        view_ids.append(vid)
        views_by_id[vid] = view
        index = ("player", "front", "side", "top").index(vid)
        expected_rect = [[0, 0, 640, 360], [640, 0, 640, 360], [0, 360, 640, 360], [640, 360, 640, 360]][index]
        if view["pane_rect_px"] != expected_rect or view["view_type"] != ("player_game_view" if index == 0 else "diagnostic_orthographic"):
            raise CaptureError("视图类型或窗格不符合四视图契约")
        if index == 0:
            if view["projection"] != "game" or view["horizontal_axis"] is not None or view["vertical_axis"] is not None:
                raise CaptureError("player 公共视图定义错误")
        else:
            axes = {"front": ("character_right", "world_up"), "side": ("character_forward", "world_up"),
                    "top": ("character_right", "character_forward")}
            if (view["projection"] != "orthographic"
                    or (view["horizontal_axis"], view["vertical_axis"]) != axes[vid]
                    or view["horizontal_fov_deg"] is not None):
                raise CaptureError("诊断公共视图投影/轴向错误")
            if view.get("center_cm") is not None:
                raise CaptureError("capture.views center_cm 不能冒充逐帧生效中心")
            for key in ("center_source", "orthographic_width_source"):
                text(view.get(key), f"view.{vid}.{key}")
            if view["orthographic_width_cm"] is not None:
                validate_orthographic_width(view["orthographic_width_cm"], f"view.{vid}.orthographic_width_cm")
        if view["camera_transform"] is not None:
            validate_transform(view["camera_transform"], "view.camera_transform", scale=False)
        if index == 0 and (view["orthographic_width_cm"] is not None or view["horizontal_fov_deg"] is not None):
            raise CaptureError("player 静态视图不能承载逐帧相机数据")
    if (capture["frames"] or facts["status"] == "complete") and sorted(view_ids) != ["front", "player", "side", "top"]:
        raise CaptureError("缺少四个唯一视图")
    windows = {}
    issues = []
    for window in capture["windows"]:
        fields(window, "window_id anchor_event anchor_event_id anchor_time_from_request_seconds start_offset_seconds end_offset_seconds target_fps expected_frame_count actual_frame_count actual_fps", "window")
        text(window["window_id"], "window_id")
        if window["window_id"] in windows:
            raise CaptureError("重复 window_id")
        anchor = events.get(window["anchor_event_id"])
        if not anchor or anchor["event_type"] != window["anchor_event"] or anchor["time_from_request_seconds"] != window["anchor_time_from_request_seconds"]:
            raise CaptureError("窗口锚点未对应真实事件")
        for key in ("anchor_time_from_request_seconds", "start_offset_seconds", "end_offset_seconds", "target_fps", "actual_fps"):
            number(window[key], key)
        for key in ("expected_frame_count", "actual_frame_count"):
            if type(window[key]) is not int or window[key] < 0:
                raise CaptureError(f"{key} 必须是非负整数")
        if window["target_fps"] != 30 or window["start_offset_seconds"] > -0.1 + 1e-6 or window["end_offset_seconds"] < 0.1 - 1e-6:
            raise CaptureError("窗口必须覆盖锚点 ±0.1 秒并以 30 fps 为目标")
        windows[window["window_id"]] = window
    intervals = sorted((w["anchor_time_from_request_seconds"] + w["start_offset_seconds"],
                        w["anchor_time_from_request_seconds"] + w["end_offset_seconds"])
                       for w in windows.values())
    if any(start <= end + 1e-6 for (_, end), (start, _) in zip(intervals, intervals[1:])):
        raise CaptureError("相交/同刻窗口必须合并为唯一 union window")
    files, times = set(), set()
    frames_by_index = {}
    frames_by_id = {}
    frame_samples_by_identity = {}
    previous = -math.inf
    previous_index = 0
    for frame in capture["frames"]:
        fields(frame, "file window_id frame_index frame_id time_from_request_seconds world_simulation_time_seconds time_from_anchor_seconds event_id event_ids camera_metadata spatial_samples", "frame")
        if (not isinstance(frame["file"], str) or not FRAME_PATTERN.fullmatch(frame["file"])
                or type(frame["frame_index"]) is not int or frame["frame_index"] <= previous_index
                or frame["file"] != f"frames/frame-{frame['frame_index']:04d}.png"
                or frame["frame_id"] != f"frame-{frame['frame_index']:04d}"
                or frame["file"] in files or frame["window_id"] not in windows):
            raise CaptureError("帧文件/序号/窗口索引错误")
        t = number(frame["time_from_request_seconds"], "frame.time")
        world_time = number(frame["world_simulation_time_seconds"], "frame.world_simulation_time")
        delta = number(frame["time_from_anchor_seconds"], "frame.offset")
        window = windows[frame["window_id"]]
        if (round(t * 1_000_000) in times or t < previous
                or abs(t - window["anchor_time_from_request_seconds"] - delta) > 2e-6
                or not window["start_offset_seconds"] - 2e-6 <= delta <= window["end_offset_seconds"] + 2e-6):
            raise CaptureError("帧时间重复、乱序或越过窗口边界")
        for key, lower in (("observation_started_at_seconds", True), ("observation_ended_at_seconds", False)):
            bound = capture[key]
            if bound is not None and (t < bound - 2e-6 if lower else t > bound + 2e-6):
                raise CaptureError("帧时间越过 observation 边界")
        if frame["event_id"] is not None:
            event = events.get(frame["event_id"])
            if not event or round(event["time_from_request_seconds"] * 1e6) != round(t * 1e6):
                raise CaptureError("帧 event_id 未精确对应同刻事件")
        if (not isinstance(frame["event_ids"], list) or len(frame["event_ids"]) != len(set(frame["event_ids"]))
                or any(event_id not in events or round(events[event_id]["time_from_request_seconds"] * 1e6) != round(t * 1e6)
                       for event_id in frame["event_ids"])):
            raise CaptureError("帧 event_ids 必须只引用同一模拟时刻的唯一事件")
        if frame["event_id"] is not None and frame["event_id"] not in frame["event_ids"]:
            raise CaptureError("帧主 event_id 必须包含在 event_ids 中")
        if not isinstance(frame["spatial_samples"], list):
            raise CaptureError("frame.spatial_samples 必须为数组")
        for sample_index, sample in enumerate(frame["spatial_samples"]):
            sample_label = f"frame[{frame['frame_id']}].spatial_samples[{sample_index}]"
            validate_frame_spatial_sample(sample, run_id, sample_label)
            event = events.get(sample["event_id"])
            spatial = spatial_by_identity.get((sample["event_id"], sample["object_id"]))
            if not event or not spatial or sample["event_type"] != event["event_type"]:
                raise CaptureError(f"{sample_label} 未对应同一事件、对象和采样帧")
            if "same_world_tick" in sample["measurement"]:
                if (abs(sample["world_simulation_time_seconds"] - world_time) > 1e-5
                        or abs(sample["time_from_request_seconds"] - t) > 1e-6):
                    raise CaptureError(f"{sample_label} 声称同 World Tick 但时间未与 PNG 对齐")
            sample_key = (sample["event_id"], sample["object_id"], frame["frame_id"])
            if sample_key in frame_samples_by_identity:
                raise CaptureError(f"{sample_label} 重复")
            frame_samples_by_identity[sample_key] = sample
        camera_metadata = frame["camera_metadata"]
        if camera_metadata is None:
            issues.append(f"帧 {frame['file']} 缺少相机快照")
        else:
            fields(camera_metadata, "camera_views", "frame.camera_metadata")
            if not isinstance(camera_metadata["camera_views"], list) or len(camera_metadata["camera_views"]) != 4:
                raise CaptureError("帧相机快照必须包含四个视图")
            camera_view_ids = []
            for camera in camera_metadata["camera_views"]:
                validate_camera_view(camera, "frame.camera_view")
                camera_view_ids.append(camera["view_id"])
                view = views_by_id.get(camera["view_id"])
                horizontal_axis = None if camera["view_id"] == "player" and camera["horizontal_axis"] == "" else camera["horizontal_axis"]
                vertical_axis = None if camera["view_id"] == "player" and camera["vertical_axis"] == "" else camera["vertical_axis"]
                if (not view or camera["pane_rect_px"] != view["pane_rect_px"]
                        or horizontal_axis != view["horizontal_axis"]
                        or vertical_axis != view["vertical_axis"]
                        or camera["projection"] != ("perspective" if view["projection"] == "game" else view["projection"])):
                    raise CaptureError("帧相机快照与公共视图定义不一致")
            if camera_view_ids != ["player", "front", "side", "top"]:
                raise CaptureError("帧相机快照视图集合不完整")
        times.add(round(t * 1e6))
        files.add(frame["file"])
        frames_by_index[frame["frame_index"]] = frame
        frames_by_id[frame["frame_id"]] = frame
        previous = t
        previous_index = frame["frame_index"]
    for spatial in facts["spatial_observations"]:
        references_by_frame = {sample_ref["frame_id"]: sample_ref for sample_ref in spatial["frame_samples"]}
        event = events[spatial["event_id"]]
        anchor = next((frame for frame in capture["frames"]
                       if spatial["event_id"] in frame["event_ids"]
                       and abs(frame["time_from_request_seconds"] - event["time_from_request_seconds"]) <= 1e-6), None)
        if anchor is None:
            issues.append(f"空间事件 {spatial['event_id']} 缺少同刻 PNG 锚点帧")
        else:
            window_frames = [frame for frame in capture["frames"] if frame["window_id"] == anchor["window_id"]]
            anchor_index = window_frames.index(anchor)
            required_frames = window_frames[max(0, anchor_index - 1):anchor_index + 2]
            for required_frame in required_frames:
                reference = references_by_frame.get(required_frame["frame_id"])
                if reference is None:
                    issues.append(f"空间事件 {spatial['event_id']} 缺少必需帧引用 {required_frame['frame_id']}")
                elif (required_frame["frame_id"] == anchor["frame_id"]
                      and reference.get("status") == "not_sampled"):
                    issues.append(f"空间事件 {spatial['event_id']} 的锚点帧没有空间样本")
        for sample_ref in spatial["frame_samples"]:
            frame = frames_by_id.get(sample_ref["frame_id"])
            if (not frame or frame["frame_index"] != sample_ref["frame_index"]
                    or abs(frame["time_from_request_seconds"] - sample_ref["frame_time_from_request_seconds"]) > 1e-6):
                raise CaptureError("spatial.frame_sample 未关联当前 Capture 的有效 frame_id")
            sample_key = (spatial["event_id"], spatial["object_id"], sample_ref["frame_id"])
            sample = frame_samples_by_identity.get(sample_key)
            if sample_ref.get("status") == "not_sampled":
                if sample is not None:
                    raise CaptureError("not_sampled frame_sample 不应存在实测空间样本")
            elif (sample is None
                  or abs(sample["time_from_request_seconds"] - sample_ref["sample_time_from_request_seconds"]) > 1e-6
                  or sample["measurement"] != sample_ref["measurement"]):
                raise CaptureError("spatial.frame_sample 与 PNG 帧时刻空间样本不匹配")
            elif "same_world_tick" in sample["measurement"] and (
                    abs(sample["time_from_request_seconds"] - frame["time_from_request_seconds"]) > 1e-6
                    or abs(sample["world_simulation_time_seconds"] - frame["world_simulation_time_seconds"]) > 1e-5):
                raise CaptureError("同 World Tick 空间样本必须与 PNG 模拟时间一致")
            else:
                request_delta = sample_ref["time_delta_seconds"]
                world_delta = sample["world_simulation_time_seconds"] - frame["world_simulation_time_seconds"]
                if abs(request_delta) > 1e-6 or abs(world_delta) > 1e-5:
                    issues.append(f"空间样本 {spatial['event_id']} 与 PNG 时间差：请求时间 {request_delta:+.6f}s，模拟时间 {world_delta:+.6f}s")
    for event_id, object_id, frame_id in frame_samples_by_identity:
        spatial = spatial_by_identity[(event_id, object_id)]
        if not any(ref["frame_id"] == frame_id and ref.get("status") != "not_sampled"
                   for ref in spatial["frame_samples"]):
            raise CaptureError("帧空间样本缺少 spatial_observations.frame_samples 反向关联")
    for spatial in facts["spatial_observations"]:
        for projection in spatial["diagnostic_projections"]:
            frame = frames_by_index.get(projection["frame_index"])
            sample = frame_samples_by_identity.get((spatial["event_id"], spatial["object_id"], projection["frame_id"]))
            if (not frame or frame["camera_metadata"] is None or frame["file"] != f"frames/{projection['frame_id']}.png"
                    or round(frame["time_from_request_seconds"] * 1e6) != round(projection["frame_time_from_request_seconds"] * 1e6)
                    or projection["event_id"] != spatial["event_id"]
                    or sample is None
                    or projection["view_id"] not in {"front", "side", "top"}
                    or projection["view_id"] not in {view["view_id"] for view in frame["camera_metadata"]["camera_views"]}):
                raise CaptureError("空间投影未关联同一对象样本、PNG 帧与相机视图")
    for window in windows.values():
        frames = [f for f in capture["frames"] if f["window_id"] == window["window_id"]]
        offsets = [f["time_from_anchor_seconds"] for f in frames]
        span = window["end_offset_seconds"] - window["start_offset_seconds"]
        minimum_expected = math.ceil(span * 30 - 1e-6) + 1
        standard_window = abs(span - 0.2) < 2e-6
        actual_fps = (len(frames) - 1) / (offsets[-1] - offsets[0]) if len(frames) > 1 and offsets[-1] > offsets[0] else 0
        if window["actual_frame_count"] != len(frames):
            raise CaptureError("窗口 actual_frame_count 与帧索引不一致")
        if (window["expected_frame_count"] < minimum_expected
                or (standard_window and window["expected_frame_count"] != 7)
                or len(frames) < window["expected_frame_count"]
                or not any(abs(t) <= 1e-6 for t in offsets)
                or not offsets or offsets[0] > window["start_offset_seconds"] + 0.001
                or offsets[-1] < window["end_offset_seconds"] - 0.001
                or any(b - a > 1 / 30 + 0.001 for a, b in zip(offsets, offsets[1:]))
                or abs(window["actual_fps"] - actual_fps) > 0.05):
            issues.append(f"窗口 {window['window_id']} 不完整或实际帧率/帧数不符")
    important = [event for event in facts["timeline"] if event["event_type"] in {"target_hit", "effect_applied"}]
    release = next((event for event in facts["timeline"] if event["event_type"] == "object_spawned"), None)
    if release:
        important.append(release)
    if not important:
        terminal = next((event for event in facts["timeline"] if event["event_type"] in {"cast_cancelled", "cast_failed"}), None)
        if terminal:
            important.append(terminal)
    for event in important:
        t = event["time_from_request_seconds"]
        if not any(start <= t - 0.1 + 1e-6 and end >= t + 0.1 - 1e-6 for start, end in intervals):
            issues.append(f"事件 {event['event_id']} 缺少完整 ±0.1 秒窗口")
    # 即使输入 JSON 来自 mock/嵌入调用，也拒绝 NaN、Infinity 和任意对象。
    encoded(facts)
    return issues


def frame_inventory(output, png_size):
    frames = {}
    for path in output.rglob("*"):
        relative = path.relative_to(output).as_posix()
        checked_path(path, output)
        if path.is_dir():
            if relative != "frames" or not any(path.iterdir()):
                raise CaptureError(f"不允许的目录: {relative}")
        elif not FRAME_PATTERN.fullmatch(relative):
            raise CaptureError(f"不允许的 Capture 文件: {relative}")
        elif png_size(path) != (1280, 720):
            raise CaptureError(f"PNG 无效或分辨率不符: {relative}")
        else:
            frames[relative] = path.stat().st_size
    return frames


DETAIL_FILES = {"spatial.json", "run.json"}
markdown = skill_capture_projection.markdown
detail_documents = skill_capture_projection.documents


def publish(output, facts, inventory):
    frame_bytes = sum(inventory.values())
    facts["storage"] = {"file_count": len(inventory) + len(DETAIL_FILES) + 1, "total_bytes": 0,
                        "frame_count": len(inventory), "frame_bytes": frame_bytes}
    for _ in range(32):
        documents = detail_documents(facts)
        result_bytes = markdown(facts)
        total = frame_bytes + sum(map(len, documents.values())) + len(result_bytes)
        if total == facts["storage"]["total_bytes"]:
            if (facts["identity"]["skill_id"] == "Skill_Fireball" and len(inventory) == 14
                    and total > 15_000_000 and "Fireball 总产物超过 15 MB 预算" not in facts["limitations"]):
                facts["limitations"].append("Fireball 总产物超过 15 MB 预算")
                if facts["status"] == "complete":
                    facts["status"] = "partial"
                continue
            break
        facts["storage"]["total_bytes"] = total
    else:
        raise CaptureError("storage.total_bytes 未收敛")
    # Python 独占发布结构化细节与摘要；UE 只拥有 frames/ 下的 PNG。
    for filename, data in documents.items():
        with (output / filename).open("xb") as stream:
            stream.write(data)
    with (output / "result.md").open("xb") as stream:
        stream.write(result_bytes)


def capture_session(request, engine, png_size, stop_process):
    output = identity = facts = process = pump = None
    errors = []
    run_id, token = new_run_id(), str(uuid.uuid4())
    request = dict(request, run_id=run_id, mode="capture", protocol_version=1)
    request.pop("output_root", None)
    started = datetime.now(timezone.utc).isoformat()
    try:
        # 在启动前检查 request 大小和可序列化性，避免留下未受控子进程。
        initial = {"protocol": PROTOCOL, "type": "request", "run_token": token, "request": request}
        if len((json.dumps(initial, ensure_ascii=False, allow_nan=False) + "\n").encode("utf-8")) > REQUEST_LIMIT:
            raise CaptureError("request 消息超过 1 MiB")
        deadline = time.monotonic() + request["timeout_seconds"]
        command = [str(engine), request["project_path"], request["map"], "-game", "-windowed", "-d3d11",
                   "-ResX=1280", "-ResY=720", "-nosplash", "-nop4", "-nolog", "-stdout", "-FullStdOutLogOutput", "-UTF8Output",
                   "-SkillLabSpatialExportMode=capture", "-SkillLabSpatialExportIPC=skill_capture_v1",
                   f"-SkillLabSpatialExportRunId={run_id}", f"-SkillLabSpatialExportStartUnixMs={time.time_ns() // 1_000_000}"]
        experiment = os.environ.get("SKILLLAB_CAPTURE_EXPERIMENT")
        if experiment is not None:
            if experiment not in {"A", "B", "C", "C-paced"}:
                raise CaptureError("SKILLLAB_CAPTURE_EXPERIMENT must be A, B, C, or C-paced")
            command.append(f"-SkillLabSpatialExportExperiment={experiment}")
        kwargs = {"stdin": subprocess.PIPE, "stdout": subprocess.PIPE, "stderr": subprocess.STDOUT,
                  "cwd": Path(request["project_path"]).parent}
        if os.name == "nt":
            kwargs["creationflags"] = subprocess.CREATE_NEW_PROCESS_GROUP
        else:
            kwargs["start_new_session"] = True
        process = subprocess.Popen(command, **kwargs)
        pump = LinePump(process.stdout)
        send_before_deadline(process.stdin, token, "request", deadline, request=request)
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise CaptureError(f"UE 墙钟超时：限制 {request['timeout_seconds']} 秒")
            try:
                message = pump.messages.get(timeout=min(0.05, remaining))
            except queue.Empty:
                if pump.done.is_set():
                    if pump.error:
                        raise CaptureError(pump.error)
                    break
                continue
            if message.get("protocol") != PROTOCOL or message.get("run_token") != token:
                raise CaptureError("Capture protocol/run_token 不匹配")
            kind = message.get("type")
            if kind == "identity_ready" and identity is None and facts is None:
                candidate = identity_message(message, request, run_id)
                try:
                    output = create_output(Path(request["project_path"]), candidate, run_id)
                except (OSError, CaptureError) as exc:
                    send_before_deadline(process.stdin, token, "output_directory_failed", deadline, reason=str(exc))
                    raise CaptureError(f"无法创建最终目录: {exc}") from exc
                identity = candidate
                run_id = output.name
                send_before_deadline(process.stdin, token, "output_directory_ready", deadline, output_dir=str(output))
            elif kind == "facts" and identity is not None and facts is None:
                candidate = message.get("facts")
                issues = validate_facts(candidate, identity, run_id)
                facts = candidate
                errors.extend(issues)
            else:
                raise CaptureError(f"Capture 消息次序/类型错误: {kind}")
        process_code = process.wait(timeout=max(0.001, deadline - time.monotonic()))
        if process_code != 0:
            errors.append(f"UE 进程退出码: {process_code}")
        if facts is None:
            errors.append("UE 未返回可信 facts")
    except (OSError, ValueError, TypeError, OverflowError, RecursionError, subprocess.SubprocessError) as exc:
        errors.append(str(exc))
    finally:
        if process is not None:
            try:
                stop_process(process)
                process.wait(timeout=10)
            except (OSError, subprocess.SubprocessError) as exc:
                errors.append(f"UE 进程清理失败: {exc}")
            for stream in (process.stdin, process.stdout):
                if stream is not None:
                    stream.close()
            if pump is not None:
                pump.thread.join(timeout=1)
    status = "failed"
    if output is not None and identity is not None:
        try:
            inventory = frame_inventory(output, png_size)
            if facts is None:
                facts = empty_facts(identity, request, run_id, started)
            indexed = {f["file"] for f in facts["capture"]["frames"]}
            if indexed != set(inventory):
                errors.append("PNG 与 capture.frames 不一一对应（缺失或未索引帧）")
                valid_frame_ids = {Path(relative).stem for relative in inventory}
                facts["capture"]["frames"] = [f for f in facts["capture"]["frames"] if f["file"] in inventory]
                for spatial in facts["spatial_observations"]:
                    spatial["frame_samples"] = [ref for ref in spatial["frame_samples"]
                                                 if ref["frame_id"] in valid_frame_ids]
                    spatial["diagnostic_projections"] = [projection for projection in spatial["diagnostic_projections"]
                                                          if projection["frame_id"] in valid_frame_ids]
                limitation = "PNG 缺失或未索引；已移除对应帧引用、空间样本关联和诊断投影"
                if limitation not in facts["limitations"]:
                    facts["limitations"].append(limitation)
                for window in facts["capture"]["windows"]:
                    frames = [f for f in facts["capture"]["frames"] if f["window_id"] == window["window_id"]]
                    window["actual_frame_count"] = len(frames)
                    window["actual_fps"] = ((len(frames) - 1) / (frames[-1]["time_from_anchor_seconds"] - frames[0]["time_from_anchor_seconds"])) if len(frames) > 1 else 0
            accepted = any(e["event_type"] == "request_accepted" for e in facts["timeline"])
            usable_frames = bool(facts["capture"]["frames"])
            if not inventory or not usable_frames:
                errors.append("没有可用关键帧 PNG")
            if errors or facts["missing_events"] or facts["status"] != "complete":
                facts["status"] = "partial" if accepted and usable_frames else "failed"
            elif not accepted:
                facts["status"] = "failed"
                errors.append("complete facts 缺少 request_accepted")
            facts["limitations"].extend(error for error in errors if error not in facts["limitations"])
            publish(output, facts, inventory)
            status = facts["status"]
            if "Fireball 总产物超过 15 MB 预算" in facts["limitations"]:
                errors.append("Fireball 总产物超过 15 MB 预算")
        except (OSError, ValueError, TypeError) as exc:
            errors.append(f"Capture 发布失败: {exc}")
    result = {"status": status, "run_id": run_id, "output_dir": str(output) if output else None, "errors": errors}
    return {"complete": 0, "partial": 2, "failed": 1}[status], result
