# Skill_BurningBuff Capture

- 角色：BP_SkillLabCharacter_C_0（/Game/SkillLab/BP_SkillLabCharacter.BP_SkillLabCharacter_C）｜关卡：/Game/SkillLab/L_SkillLab_NavTest
- RunId：20261130T213641-14a74b87｜状态：complete｜目标类别：unit｜观察意图：Verify target-following presentation samples
- 生效空间/视觉配置：tempSpatialBuffMarker 空间偏移=[0, 160, 130] cm；空间偏移坐标空间=reference ；空间方向来源=reference ；视觉旋转修正=[0, 45, 0] degree；空间对象视觉比例=1.25 ratio
- 命中：t=0.533s，目标 60255，effect_applied。
- 终态：t=1.033s，cast_completed，BurningStarted。
- 空间 `event-target_hit-1-1-4`：相对位置 [0, 0, 0] cm（目标 Actor 原点，同刻）。
- 帧时刻样本：可读 0，不可用 4，未采样 3。
- 另有 3 个空间对象记录见 spatial.json。
- 目标结果：1 个唯一目标，1 条效果；DamageOverTime×1。
- 目标 /Game/SkillLab/L_SkillLab_NavTest.L_SkillLab_NavTest:PersistentLevel.SkillLabCharacter_3：DamageOverTime×1。

## 事件窗口
- target_hit 窗口 7/7 帧，[-0.033s](frames/frame-0003.png)、[+0.000s](frames/frame-0004.png)、[+0.033s](frames/frame-0005.png)

## 缺失与限制
- 无

## 按需读取
- [空间与视觉事实](spatial.json)
- [运行、事件、效果、窗口与帧索引](run.json)
