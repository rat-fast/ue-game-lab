"""Capture facts 的文件投影与精简默认摘要。"""
from __future__ import annotations

import json
import copy


def encoded(value):
    return (json.dumps(value, ensure_ascii=False, indent=2, allow_nan=False) + "\n").encode("utf-8")


def documents(facts):
    spatial_parameters = [item for item in facts["effective_parameters"]
                          if item["name"].startswith(("spatial_", "visual_", "collision_", "projectile_visual_", "projectile_collision_"))]
    run_parameters = [item for item in facts["effective_parameters"] if item not in spatial_parameters]
    frames = facts["capture"]["frames"]
    frame_by_id = {frame["frame_id"]: frame for frame in frames}
    event_times = {event["event_id"]: event["time_from_request_seconds"] for event in facts["timeline"]}
    anchors = {}
    window_edges = {}
    for frame in frames:
        edges = window_edges.setdefault(frame["window_id"], [frame["frame_id"], frame["frame_id"]])
        edges[1] = frame["frame_id"]
        for event_id in frame["event_ids"]:
            if abs(frame["time_from_request_seconds"] - event_times[event_id]) <= 1e-6:
                anchors[event_id] = frame
    observations = []
    for source in facts["spatial_observations"]:
        observation = copy.deepcopy(source)
        anchor = anchors.get(observation["event_id"])
        if anchor is not None:
            edges = window_edges[anchor["window_id"]]
            missing_neighbours = {
                side: {"frame_id": None, "status": "not_sampled", "reason": "window_boundary"}
                for side, edge in zip(("previous", "next"), edges)
                if anchor["frame_id"] == edge
            }
            if missing_neighbours:
                observation["missing_anchor_neighbours"] = missing_neighbours
        for frame_sample in observation["frame_samples"]:
            frame = frame_by_id.get(frame_sample["frame_id"])
            if frame is None:
                continue
            sample = next((item for item in frame["spatial_samples"]
                           if item["event_id"] == observation["event_id"]
                           and item["object_id"] == observation["object_id"]), None)
            if sample is not None:
                frame_sample["sample"] = copy.deepcopy(sample)
        observations.append(observation)

    camera_fields = ("camera_transform", "center_cm", "center_explicit", "orthographic_width_explicit",
                     "horizontal_fov_deg", "orthographic_width_cm")
    camera_baselines = {}
    for frame in frames:
        metadata = frame["camera_metadata"]
        if metadata is None:
            continue
        for camera in metadata["camera_views"]:
            camera_baselines.setdefault(camera["view_id"], {
                key: copy.deepcopy(camera[key]) for key in camera_fields if key in camera
            })

    capture = copy.deepcopy(facts["capture"])
    public_views = []
    for view in facts["capture"]["views"]:
        definition = {key: copy.deepcopy(view[key]) for key in (
            "view_id", "view_type", "pane_rect_px", "horizontal_axis", "vertical_axis"
        )}
        definition["projection"] = "perspective" if view["view_id"] == "player" else view["projection"]
        if "center_source" in view:
            definition["center_source"] = view["center_source"]
            definition["orthographic_width_source"] = view["orthographic_width_source"]
        definition["camera_baseline"] = camera_baselines.get(view["view_id"])
        public_views.append(definition)
    capture["views"] = public_views
    for frame in capture["frames"]:
        metadata = frame["camera_metadata"]
        if metadata is None:
            continue
        overrides = []
        for camera in metadata["camera_views"]:
            view_id = camera["view_id"]
            baseline = camera_baselines[view_id]
            changed = {key: copy.deepcopy(camera.get(key)) for key in camera_fields
                       if (key in camera) != (key in baseline) or camera.get(key) != baseline.get(key)}
            if changed:
                overrides.append({"view_id": view_id, **changed})
        frame["camera_metadata"] = {"view_definitions": [view["view_id"] for view in public_views],
                                     "overrides": overrides}
        frame.pop("spatial_samples", None)

    spatial = {
        "schema_version": 1,
        "run_id": facts["run_id"],
        "effective_spatial_visual_configuration": spatial_parameters,
        "observations": observations,
    }
    run = {
        "schema_version": 1,
        "run_id": facts["run_id"],
        "status": facts["status"],
        "started_at": facts["started_at"],
        "ended_at": facts["ended_at"],
        "identity": facts["identity"],
        "request": facts["request"],
        "effective_parameters": run_parameters,
        "timeline": facts["timeline"],
        "effects": facts["effects"],
        "capture": capture,
        "missing_events": facts["missing_events"],
        "limitations": facts["limitations"],
        "storage": facts["storage"],
    }
    return {"spatial.json": encoded(spatial), "run.json": encoded(run)}


def _cell(value):
    if value is None:
        value = "未知"
    elif not isinstance(value, str):
        value = json.dumps(value, ensure_ascii=False)
    return value.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace("\n", " ").replace("\r", " ")


def _summary_vector_cm(values):
    return "[" + ", ".join(f"{round(value, 2) + 0.0:g}" for value in values) + "]"


def _event(facts, event_type):
    return next((item for item in facts["timeline"] if item["event_type"] == event_type), None)


def _semantic_label(value):
    if value in {"selected ground world point; object origin is the same point", "actual selected ground world point"}:
        return "本次选定的地面点"
    if value in {"runtime target actor root world transform; object basis is actor origin",
                 "target actor origin, same event observation"}:
        return "目标 Actor 原点"
    if value == "selected reference actor root world transform":
        return "实际参照 Actor 根节点"
    if value == "resolved by the same FSkillLabSpatialTransform reference selector used for spatial placement":
        return "本次空间求值所用参照"
    return value or "参照语义未知"


def _window_lines(facts):
    frames = facts["capture"]["frames"]
    lines = []
    windows = facts["capture"]["windows"]
    for window in windows[:5]:
        window_frames = [frame for frame in frames if frame["window_id"] == window["window_id"]]
        anchor = next((frame for frame in window_frames if frame["event_id"] == window["anchor_event_id"]), None)
        if anchor is None and window_frames:
            anchor = min(window_frames, key=lambda frame: abs(frame["time_from_anchor_seconds"]))
        if anchor:
            earlier = [frame for frame in window_frames if frame["time_from_request_seconds"] < anchor["time_from_request_seconds"]]
            later = [frame for frame in window_frames if frame["time_from_request_seconds"] > anchor["time_from_request_seconds"]]
            before = max(earlier, key=lambda frame: frame["time_from_request_seconds"], default=None)
            after = min(later, key=lambda frame: frame["time_from_request_seconds"], default=None)
            links = [f"[{frame['time_from_anchor_seconds']:+.3f}s]({frame['file']})"
                     for frame in (before, anchor, after) if frame]
            images = "、".join(links)
        else:
            images = "锚点图缺失"
        lines.append(f"- {window['anchor_event']} 窗口 {len(window_frames)}/{window['expected_frame_count']} 帧，{images}")
    if len(windows) > 5:
        lines.append(f"- 另有 {len(windows) - 5} 个窗口及完整帧索引见 run.json。")
    return lines or ["- 未采到事件窗口或帧"]


def _target_groups(facts):
    records = [item for item in facts["timeline"] if item["event_type"] in {"target_selected", "target_hit"}]
    records.extend(facts["effects"])
    paths_by_id = {item["target_id"]: item["target_actor_path"] for item in records
                   if item.get("target_id") is not None and item.get("target_actor_path")}
    groups = {}
    for record in records:
        target_id = record.get("target_id")
        target_path = record.get("target_actor_path") or paths_by_id.get(target_id)
        if target_id is None and target_path is None:
            continue
        key = ("path", target_path) if target_path else ("id", target_id)
        actor_name = target_path.rsplit(".", 1)[-1] if target_path else None
        label = f"{actor_name} ({target_id})" if actor_name and target_id is not None else actor_name or target_id
        group = groups.setdefault(key, {"label": label, "hits": 0, "effects": {}})
        if record.get("event_type") == "target_hit":
            group["hits"] += 1
        effect_type = record.get("effect_type")
        if effect_type:
            name = effect_type.split("::")[-1]
            group["effects"][name] = group["effects"].get(name, 0) + 1
    return list(groups.values())


def _frame_samples_for(facts, observation):
    samples_by_frame = {frame["frame_id"]: frame.get("spatial_samples", [])
                        for frame in facts["capture"]["frames"]}
    matches = []
    for reference in observation.get("frame_samples", []):
        sample = next((item for item in samples_by_frame.get(reference["frame_id"], [])
                       if item["event_id"] == observation["event_id"]
                       and item["object_id"] == observation["object_id"]), None)
        matches.append((reference, sample))
    return matches


def _spatial_summary_lines(facts, observation):
    lines = []
    reference = observation.get("reference") or {}
    relative_transform = observation.get("relative_transform")
    relative = relative_transform.get("position_cm") if isinstance(relative_transform, dict) else None
    if relative is None:
        relation = f"相对位置未知（{_semantic_label(reference.get('semantic'))}）"
    else:
        delta = reference.get("time_delta_seconds", 0.0)
        certainty = "同刻" if abs(delta or 0.0) <= 1e-6 else f"参照差 {delta:+.6f}s"
        relation = f"相对位置 {_cell(relative)} cm（{_semantic_label(reference.get('semantic'))}，{certainty}）"
    lines.append(f"- 空间 `{observation['event_id']}`：{relation}。")

    configuration = observation.get("effective_configuration") or {}
    scales = [("基础比例", configuration.get("base_visual_scale")),
              ("空间比例", configuration.get("spatial_visual_scale")),
              ("组合比例", configuration.get("combined_visual_scale"))]
    obtained_scales = [f"{label} {value:.4g}" for label, value in scales if value is not None]
    if configuration.get("spatial_definition_configured") is False:
        lines.append("- 空间配置：本次未配置。")
    if obtained_scales:
        lines.append("- 视觉比例：" + "，".join(obtained_scales) + "。")

    visual = observation.get("visual") or {}
    resource = visual.get("resource_path")
    resource_label = f"{resource.rsplit('/', 1)[-1]}" if isinstance(resource, str) else None
    extent = visual.get("resource_local_bounds_extent_cm")
    if extent is not None:
        size_basis = visual.get("size_basis")
        basis = f"（{_cell(size_basis)}）" if size_basis else ""
        lines.append(f"- 资源尺寸半边界：{_summary_vector_cm(extent)} cm{basis}。")
    elif visual.get("size_basis") and visual.get("size_basis") not in {"loaded_static_mesh_local_bounds", "unknown"}:
        lines.append(f"- 资源尺寸未取得：{_cell(visual['size_basis'])}。")
    if resource_label:
        lines.append(f"- 视觉资源：{_cell(resource_label)}。")

    collision = observation.get("collision") or {}
    if collision.get("sphere_radius_cm") is not None:
        lines.append(f"- 独立碰撞球半径：{_cell(collision['sphere_radius_cm'])} cm。")

    samples = _frame_samples_for(facts, observation)
    if samples:
        unavailable = sum(1 for _, sample in samples if sample and sample["status"] == "unavailable")
        not_sampled = sum(1 for reference, sample in samples
                          if reference.get("status") == "not_sampled" or sample is None)
        available = sum(1 for _, sample in samples if sample and sample["status"] == "available")
        lines.append(f"- 帧时刻样本：可读 {available}，不可用 {unavailable}，未采样 {not_sampled}。")
        measured = [(reference, sample) for reference, sample in samples
                    if sample and sample.get("actor_origin") is not None]
        if measured:
            event_time = observation["time_from_request_seconds"]
            anchor = min(measured, key=lambda pair: abs(pair[0]["frame_time_from_request_seconds"] - event_time))
            earlier = [pair for pair in measured if pair[0]["frame_time_from_request_seconds"] < event_time]
            later = [pair for pair in measured if pair[0]["frame_time_from_request_seconds"] > event_time]
            selected = [pair for pair in (max(earlier, key=lambda pair: pair[0]["frame_time_from_request_seconds"], default=None),
                                          anchor,
                                          min(later, key=lambda pair: pair[0]["frame_time_from_request_seconds"], default=None))
                        if pair is not None]
            positions = []
            for reference, sample in selected:
                frame_time = reference["frame_time_from_request_seconds"]
                sample_time = sample["time_from_request_seconds"]
                if abs(sample_time - frame_time) <= 1e-6:
                    time_label = f"{frame_time:+.3f}s"
                else:
                    time_label = (f"PNG {frame_time:+.3f}s/实测 {sample_time:+.3f}s "
                                  f"(差 {sample_time - frame_time:+.6f}s)")
                position = _summary_vector_cm(sample["actor_origin"]["position_cm"])
                positions.append(f"{time_label} {position}")
            lines.append("- 帧 Actor 原点：" + "；".join(positions) + " cm。")
    return lines


def markdown(facts):
    identity = facts["identity"]
    request = facts["request"]
    observations = facts["spatial_observations"]
    release = _event(facts, "object_spawned")
    hit = _event(facts, "target_hit")
    terminal = next((item for item in reversed(facts["timeline"])
                     if item["event_type"] in {"cast_completed", "cast_cancelled", "cast_failed", "request_rejected"}), None)
    lines = [f"# {identity['skill_id']} Capture", "",
             f"- 角色：{identity['character_label']}（{identity['character_id']}）｜关卡：{identity['map']}",
             f"- RunId：{facts['run_id']}｜状态：{facts['status']}｜目标类别：{_cell(request['target_category'])}｜观察意图：{_cell(request['intent'])}"]
    if release:
        lines.append(f"- 生成：t={release['time_from_request_seconds']:.3f}s，{_cell(release['result'])}。")
    if hit:
        lines.append(f"- 命中：t={hit['time_from_request_seconds']:.3f}s，目标 {_cell(hit['target_id'])}，{_cell(hit['result'])}。")
    if terminal:
        lines.append(f"- 终态：t={terminal['time_from_request_seconds']:.3f}s，{terminal['event_type']}，{_cell(terminal['result'])}。")
    target_groups = _target_groups(facts)
    if observations:
        representative = [item for item in observations if item["event_type"] in {"object_spawned", "target_selected"}]
        if not representative:
            representative = observations[:1]
        visible_spatial = representative[:1] if len(target_groups) > 1 else representative[:2]
        for item in visible_spatial:
            lines.extend(_spatial_summary_lines(facts, item))
        if len(observations) > len(visible_spatial):
            lines.append(f"- 另有 {len(observations) - len(visible_spatial)} 个空间对象记录见 spatial.json。")
    if target_groups:
        effect_count = sum(sum(group["effects"].values()) for group in target_groups)
        result_counts = {}
        for group in target_groups:
            for effect_name, count in group["effects"].items():
                result_counts[effect_name] = result_counts.get(effect_name, 0) + count
        result_text = "，".join(f"{_cell(name)}×{count}" for name, count in result_counts.items()) or "无已记录效果"
        lines.append(f"- 目标结果：{len(target_groups)} 个唯一目标，{effect_count} 条效果；{result_text}。")
        for group in target_groups[:5]:
            outcomes = "，".join(f"{_cell(name)}×{count}" for name, count in group["effects"].items())
            details = outcomes or f"命中 {group['hits']} 次，无已记录效果"
            lines.append(f"- 目标 {_cell(group['label'])}：{details}。")
        if len(target_groups) > 5:
            lines.append(f"- 另有 {len(target_groups) - 5} 个唯一目标见 run.json。")
    lines += ["", "## 事件窗口", *_window_lines(facts), "",
              "## 缺失与限制"]
    lines.extend(f"- 缺失：{_cell(value)}" for value in facts["missing_events"])
    lines.extend(f"- 限制：{_cell(value)}" for value in facts["limitations"])
    if not facts["missing_events"] and not facts["limitations"]:
        lines.append("- 无")
    lines += ["", "## 按需读取", "- [空间与视觉事实](spatial.json)", "- [运行、事件、效果、窗口与帧索引](run.json)", ""]
    summary = "\n".join(lines)
    if len(summary) > 1200 and (facts["missing_events"] or facts["limitations"]):
        lines.insert(lines.index("## 缺失与限制") + 1, "- 摘要超过 1200 字符，保留本次缺失与限制详情。")
        summary = "\n".join(lines)
    return summary.encode("utf-8")
