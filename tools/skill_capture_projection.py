"""Capture facts 的文件投影与精简默认摘要。"""
from __future__ import annotations

import json


def encoded(value):
    return (json.dumps(value, ensure_ascii=False, indent=2, allow_nan=False) + "\n").encode("utf-8")


def documents(facts):
    spatial_parameters = [item for item in facts["effective_parameters"]
                          if item["name"].startswith(("spatial_", "visual_", "collision_", "projectile_visual_", "projectile_collision_"))]
    run_parameters = [item for item in facts["effective_parameters"] if item not in spatial_parameters]
    spatial = {
        "schema_version": 1,
        "run_id": facts["run_id"],
        "effective_spatial_visual_configuration": spatial_parameters,
        "observations": facts["spatial_observations"],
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
        "capture": facts["capture"],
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
    config = [item for item in facts["effective_parameters"]
              if item["name"].startswith(("spatial_", "visual_", "collision_", "projectile_visual_", "projectile_collision_"))]
    config_text = "；".join(f"{item['label']}={_cell(item['value'])} {item['unit'] or ''}" for item in config[:5]) if config else "本次未取得适用配置"
    if len(config) > 5:
        config_text += f"；另有 {len(config) - 5} 项见 spatial.json"
    lines.append("- 生效空间/视觉配置：" + config_text)
    if release:
        lines.append(f"- 生成：t={release['time_from_request_seconds']:.3f}s，{_cell(release['result'])}，事件 `{release['event_id']}`。")
    if hit:
        lines.append(f"- 命中：t={hit['time_from_request_seconds']:.3f}s，目标 {_cell(hit['target_id'])}，{_cell(hit['result'])}。")
    if terminal:
        lines.append(f"- 终态：t={terminal['time_from_request_seconds']:.3f}s，{terminal['event_type']}，{_cell(terminal['result'])}。")
    target_ids = {effect["target_id"] for effect in facts["effects"] if effect["target_id"] is not None}
    if observations:
        representative = [item for item in observations if item["event_type"] in {"object_spawned", "target_selected"}]
        if not representative:
            representative = observations[:1]
        visible_spatial = representative[:1] if len(target_ids) > 1 else representative[:3]
        for item in visible_spatial:
            relative_transform = item.get("relative_transform")
            relative = relative_transform.get("position_cm") if isinstance(relative_transform, dict) else None
            reference = item.get("reference") or {}
            if relative is None:
                relation = f"相对位置未知（{_semantic_label(reference.get('semantic'))}）"
            else:
                delta = reference.get("time_delta_seconds", 0.0)
                certainty = "同刻" if abs(delta or 0.0) <= 1e-6 else f"参照差 {delta:+.6f}s"
                relation = f"相对位置 {_cell(relative)} cm（{_semantic_label(reference.get('semantic'))}，{certainty}）"
            visual = item.get("visual") or {}
            resource = visual.get("resource_path")
            resource_label = f"，资源 {_cell(resource.rsplit('/', 1)[-1])}" if isinstance(resource, str) else ""
            lines.append(f"- 空间 `{item['event_id']}`：{relation}{resource_label}。")
        if len(observations) > len(visible_spatial):
            lines.append(f"- 另有 {len(observations) - len(visible_spatial)} 个空间对象记录见 spatial.json。")
    if facts["effects"]:
        target_ids = {effect["target_id"] for effect in facts["effects"] if effect["target_id"] is not None}
        if len(target_ids) > 1:
            lines.append(f"- 目标结果：{len(target_ids)} 个目标，{len(facts['effects'])} 条效果。")
            for effect in facts["effects"][:4]:
                lines.append(f"- 目标 {_cell(effect['target_id'])} {_cell(effect['effect_type'].split('::')[-1])}，实际值 {_cell(effect['actual_amount'])}。")
            if len(facts["effects"]) > 4:
                lines.append(f"- 另有 {len(facts['effects']) - 4} 条效果记录见 run.json。")
        else:
            effect = facts["effects"][0]
            lines.append(f"- 效果：{_cell(effect['effect_type'].split('::')[-1])} 目标 {_cell(effect['target_id'])}，实际值 {_cell(effect['actual_amount'])}。")
    lines += ["", "## 事件窗口", *_window_lines(facts), "",
              "## 缺失与限制"]
    lines.extend(f"- 缺失：{_cell(value)}" for value in facts["missing_events"])
    lines.extend(f"- 限制：{_cell(value)}" for value in facts["limitations"])
    if not facts["missing_events"] and not facts["limitations"]:
        lines.append("- 无")
    lines += ["", "## 按需读取", "- [空间与视觉事实](spatial.json)", "- [运行、事件、效果、窗口与帧索引](run.json)", ""]
    return "\n".join(lines).encode("utf-8")
