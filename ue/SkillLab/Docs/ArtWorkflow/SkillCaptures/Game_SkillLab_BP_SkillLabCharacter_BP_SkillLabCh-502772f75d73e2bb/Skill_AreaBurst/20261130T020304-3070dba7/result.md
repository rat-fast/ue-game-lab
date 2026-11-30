# Skill_AreaBurst Capture

- 角色：BP_SkillLabCharacter_C_0（/Game/SkillLab/BP_SkillLabCharacter.BP_SkillLabCharacter_C）｜关卡：/Game/SkillLab/L_SkillLab_NavTest
- RunId：20261130T020304-3070dba7｜状态：complete｜目标类别：ground｜观察意图：核验 AreaBurst 地面参照、空间标记和三个目标效果归属
- 生效空间/视觉配置：tempSpatialGroundMarker 空间偏移=[450, 0, 10] cm；空间偏移坐标空间=world ；空间方向来源=world ；视觉旋转修正=[0, 0, 0] degree；空间对象视觉比例=0.20000000298023224 ratio
- 命中：t=1.200s，目标 60255，effect_applied。
- 终态：t=1.833s，cast_completed，EffectApplied。
- 空间 `event-target_selected-1-1-3`：相对位置 [450, 0, 10] cm（本次选定的地面点，同刻）。
- 视觉比例：空间比例 0.20000000298023224。
- 资源尺寸半边界：[50, 50, 8.040613564774899e-15] cm（loaded_static_mesh_local_bounds）。
- 视觉资源：Plane.Plane。
- 帧时刻样本：可读 4，不可用 0，未采样 3。
- 帧 Actor 原点：+1.200s [1158, -92, 9.5]；+1.233s [1158, -92, 9.5] cm。
- 另有 6 个空间对象记录见 spatial.json。
- 目标结果：3 个唯一目标，3 条效果；Damage×3。
- 目标 /Game/SkillLab/L_SkillLab_NavTest.L_SkillLab_NavTest:PersistentLevel.SkillLabCharacter_3：Damage×1。
- 目标 /Game/SkillLab/L_SkillLab_NavTest.L_SkillLab_NavTest:PersistentLevel.SkillLabCharacter_4：Damage×1。
- 目标 /Game/SkillLab/L_SkillLab_NavTest.L_SkillLab_NavTest:PersistentLevel.SkillLabCharacter_5：Damage×1。

## 事件窗口
- target_selected 窗口 7/7 帧，[-0.033s](frames/frame-0003.png)、[+0.000s](frames/frame-0004.png)、[+0.033s](frames/frame-0005.png)

## 缺失与限制
- 无

## 按需读取
- [空间与视觉事实](spatial.json)
- [运行、事件、效果、窗口与帧索引](run.json)
