# Skill_AreaBurst Capture

- 角色：BP_SkillLabCharacter_C_0（/Game/SkillLab/BP_SkillLabCharacter.BP_SkillLabCharacter_C）｜关卡：/Game/SkillLab/L_SkillLab_NavTest
- RunId：20261130T020344-59d165e0｜状态：partial｜目标类别：未知｜观察意图：未知
- 生效空间/视觉配置：tempSpatialGroundMarker 空间偏移=[450, 0, 10] cm；空间偏移坐标空间=world ；空间方向来源=world ；视觉旋转修正=[0, 0, 0] degree；空间对象视觉比例=0.20000000298023224 ratio
- 终态：t=1.833s，cast_completed，AreaEmpty。
- 空间 `event-target_selected-1-1-3`：相对位置 [450, 0, 10] cm（本次选定的地面点，同刻）。
- 视觉比例：空间比例 0.20000000298023224。
- 资源尺寸半边界：[50, 50, 8.040613564774899e-15] cm（loaded_static_mesh_local_bounds）。
- 视觉资源：Plane.Plane。
- 帧时刻样本：可读 11，不可用 0，未采样 3。
- 帧 Actor 原点：+1.200s [700, 0, 10]；+1.233s [700, 0, 10] cm。
- 另有 1 个空间对象记录见 spatial.json。

## 事件窗口
- target_selected 窗口 7/7 帧，[-0.033s](frames/frame-0003.png)、[+0.000s](frames/frame-0004.png)、[+0.033s](frames/frame-0005.png)
- cast_completed 窗口 7/7 帧，[-0.033s](frames/frame-0010.png)、[+0.000s](frames/frame-0011.png)、[+0.033s](frames/frame-0012.png)

## 缺失与限制
- 缺失：未观察到 target_hit/effect_applied
- 限制：忽略无效或失败的 target_hit 事件，等待 Cast 终态窗口：AreaEmpty
- 限制：事件 event-cast_completed-1-1-6 没有可用的权威目标位置
- 限制：本次输入未提供自然语言测试意图，判断目的只能依据 target_category/overrides
- 限制：空间事件 event-cast_completed-1-1-6 的锚点帧没有空间样本

## 按需读取
- [空间与视觉事实](spatial.json)
- [运行、事件、效果、窗口与帧索引](run.json)
