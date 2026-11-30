# UE Capture 协议示例

本文是 Batch03 UE 侧对 Python 对接的实际字段约定。协议仍使用 `skill_capture_v1` 行消息，UE 发送的 `facts` 保留 `capture.windows`、`capture.frames` 和 `spatial_observations`。

## 请求

`views` 仍保留 `game` 视图。`front`、`side`、`top` 是 Capture 复合图的固定诊断窗格，可在请求中分别省略或提供取景字段。

```json
{
  "map": "/Game/SkillLab/L_SkillLab_NavTest",
  "caster": {"player_index": 0},
  "skill_id": "Skill_Fireball",
  "test_intent": {
    "target_category": "unit",
    "intent": "核验投射物生成、移动和诊断取景"
  },
  "views": [
    {"id": "game", "type": "game"},
    {"id": "front", "type": "diagnostic", "center_cm": [120, 0, 90], "orthographic_width_cm": 600},
    {"id": "side", "type": "diagnostic", "orthographic_width_cm": 900},
    {"id": "top", "type": "diagnostic", "center_cm": [120, 0, 0]}
  ],
  "resolution": [1280, 720],
  "markers": false
}
```

`front`、`side`、`top` 的 `center_cm` 是三维世界坐标，`orthographic_width_cm` 必须是有限正数，两个字段独立回退。缺少中心时使用该帧施法者 Actor 原点，缺少宽度时使用 800 cm。`game` 视图仍读取 PlayerCameraManager，不受诊断取景影响。

## 帧事实

每个成功 PNG 的 `capture.frames[]` 项包含稳定的 `frame_id`、PNG 对应模拟时间和当帧对象样本。`spatial_samples` 是该帧实际读取的对象与参照值，不使用事件时刻坐标回填。示例如下：

```json
{
  "frame_id": "frame-0004",
  "frame_index": 4,
  "file": "frames/frame-0004.png",
  "window_id": "release",
  "time_from_request_seconds": 0.033333,
  "world_simulation_time_seconds": 12.533333,
  "event_id": null,
  "event_ids": [],
  "camera_metadata": {
    "camera_views": [
      {"view_id": "front", "projection": "orthographic", "pane_rect_px": [640, 0, 640, 360],
       "camera_transform": {"position_cm": [-580, 0, 90], "rotation_pitch_yaw_roll_deg": [0, 0, 0]},
       "center_cm": [120, 0, 90], "orthographic_width_cm": 600,
       "center_explicit": true, "orthographic_width_explicit": true}
    ]
  },
  "spatial_samples": [
    {
      "event_id": "event-object_spawned-1-1-2",
      "event_type": "object_spawned",
      "object_id": "/Game/SkillLab/Transient.Fireball_C_0",
      "status": "available",
      "measurement": "same_world_tick_before_scene_capture",
      "time_from_request_seconds": 0.033333,
      "world_simulation_time_seconds": 12.533333,
      "actor_origin": {
        "position_cm": [180, 0, 95],
        "rotation_pitch_yaw_roll_deg": [0, 15, 0],
        "scale": [1, 1, 1]
      },
      "visual": {"status": "available", "world_transform": {"position_cm": [180, 0, 95]}},
      "collision": {"status": "available", "sphere_radius_cm": 12.0},
      "reference": {"status": "available", "type": "socket", "identity": "/Game/SkillLab/Player.Mesh:hand_r",
                    "measurement": "same_world_tick", "world_transform": {"position_cm": [140, 0, 90]}}
    }
  ]
}
```

`spatial_observations[]` 保留事件时刻事实，并新增 `frame_samples[]`。每项引用 `frame_id`、`frame_index`、`frame_time_from_request_seconds`、`sample_time_from_request_seconds` 和 `time_delta_seconds`。同帧同步读取时 `time_delta_seconds` 为 0，样本与 PNG 使用相同模拟时刻。窗口边界没有样本时写入 `status: "not_sampled"`，适用对象在该时刻无法读取时写入 `status: "unavailable"`，该对象类型不适用的基准写入 `status: "not_applicable"`。这些状态不表示 PNG 像素可见性。

诊断投影保留真实世界坐标换算后的像素和 `object_inside_pane`，不在 PNG 中绘制对象点、参照点、连线或中心标记。`camera_metadata.camera_views[]` 是帧级完整相机条件，公共 `capture.views[]` 只描述固定窗格、投影、坐标轴和取景来源。

## 事实缺失

- 有效 PNG 早于事件且其取像 tick 没有对象快照时，`frame_samples` 保留该帧引用并记录 `not_sampled`。窗口边界没有邻帧时，发布的 `spatial.json` 在该观察的 `missing_anchor_neighbours` 用 `previous` 或 `next` 记录 `not_sampled`、`window_boundary` 和空 `frame_id`。
- 目标类观察保留运行时 `TargetUnitId` 作为 `object_id`，以事件目标的实际 Actor 身份关联原 PNG 时刻的快照，`reference.identity` 记录 Actor 路径。命中与效果可共享一帧并保留各自的事件引用。
- 角色的碰撞快照可提供 `capsule_radius_cm` 和 `capsule_half_height_cm`，均为缩放后的世界尺寸，半高含半球。
- 事件发生后，帧时刻无法取得对象时使用 `unavailable`，并用 `missing_reason` 说明该 tick 没有观测到对象。组件、参照和变换各自保留适用性与缺失状态。
- 权威地面点从实际选定时刻起可作为固定世界参照。参照使用 `measurement: "fixed_reference"`，`actor_origin_status` 标记 `not_applicable`。
- `frame_id` 只有 PNG 成功写入后才对外有效。异步编码或写盘失败的预留序号不进入 `capture.frames[]`，也不添加空间样本关联。
