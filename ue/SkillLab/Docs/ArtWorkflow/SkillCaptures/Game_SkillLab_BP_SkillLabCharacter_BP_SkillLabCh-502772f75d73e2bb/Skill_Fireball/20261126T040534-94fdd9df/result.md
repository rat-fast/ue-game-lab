# Skill_Fireball Capture

- 角色：BP_SkillLabCharacter_C_0（/Game/SkillLab/BP_SkillLabCharacter.BP_SkillLabCharacter_C）｜关卡：/Game/SkillLab/L_SkillLab_NavTest
- RunId：20261126T040534-94fdd9df｜状态：complete｜目标类别：unit｜观察意图：核验 Fireball 生成参照、空间偏移和四视图尺度证据
- 生效空间/视觉配置：tempSpatialProjectile 空间偏移=[40, 10, 55] cm；空间偏移坐标空间=reference ；空间方向来源=execution_direction ；视觉旋转修正=[0, 0, 0] degree；空间对象视觉比例=0.5 ratio；另有 2 项见 spatial.json
- 生成：t=0.400s，projectile_created，事件 `event-object_spawned-1-1-4`。
- 命中：t=1.067s，目标 60255，effect_applied。
- 终态：t=1.267s，cast_completed，EffectApplied。
- 空间 `event-object_spawned-1-1-4`：相对位置 [40, 10, 55] cm（实际参照 Actor 根节点，同刻），资源 Sphere.Sphere。
- 另有 2 个空间对象记录见 spatial.json。
- 效果：Damage 目标 60255，实际值 40。

## 事件窗口
- object_spawned 窗口 7/7 帧，[-0.033s](frames/frame-0003.png)、[+0.000s](frames/frame-0004.png)、[+0.033s](frames/frame-0005.png)
- target_hit 窗口 7/7 帧，[-0.033s](frames/frame-0010.png)、[+0.000s](frames/frame-0011.png)、[+0.033s](frames/frame-0012.png)

## 缺失与限制
- 无

## 按需读取
- [空间与视觉事实](spatial.json)
- [运行、事件、效果、窗口与帧索引](run.json)
