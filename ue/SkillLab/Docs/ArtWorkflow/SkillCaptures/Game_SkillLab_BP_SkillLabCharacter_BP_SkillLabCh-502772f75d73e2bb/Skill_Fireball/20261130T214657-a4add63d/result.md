# Skill_Fireball Capture

- 角色：BP_SkillLabCharacter_C_0（/Game/SkillLab/BP_SkillLabCharacter.BP_SkillLabCharacter_C）｜关卡：/Game/SkillLab/L_SkillLab_NavTest
- RunId：20261130T214657-a4add63d｜状态：complete｜目标类别：unit｜观察意图：核验 Fireball 生成参照、空间偏移和四视图尺度证据
- 生成：t=0.400s，projectile_created。
- 命中：t=1.067s，目标 60255，effect_applied。
- 终态：t=1.267s，cast_completed，EffectApplied。
- 空间 `event-object_spawned-1-1-4`：相对位置 [40, 10, 55] cm（实际参照 Actor 根节点，同刻）。
- 视觉比例：基础比例 0.62，空间比例 0.5，组合比例 0.31。
- 资源尺寸半边界：[50, 50, 50] cm（loaded_static_mesh_local_bounds）。
- 视觉资源：Sphere.Sphere。
- 独立碰撞球半径：18 cm。
- 帧时刻样本：可读 7，不可用 4，未采样 3。
- 帧 Actor 原点：+0.400s [-10.43, -82.45, 149.80]；+0.433s [31.13, -82.90, 146.94] cm。
- 另有 2 个空间对象记录见 spatial.json。
- 目标结果：1 个唯一目标，1 条效果；Damage×1。
- 目标 SkillLabCharacter_3 (60255)：Damage×1。

## 事件窗口
- object_spawned 窗口 7/7 帧，[-0.033s](frames/frame-0003.png)、[+0.000s](frames/frame-0004.png)、[+0.033s](frames/frame-0005.png)
- target_hit 窗口 7/7 帧，[-0.033s](frames/frame-0010.png)、[+0.000s](frames/frame-0011.png)、[+0.033s](frames/frame-0012.png)

## 缺失与限制
- 无

## 按需读取
- [空间与视觉事实](spatial.json)
- [运行、事件、效果、窗口与帧索引](run.json)
