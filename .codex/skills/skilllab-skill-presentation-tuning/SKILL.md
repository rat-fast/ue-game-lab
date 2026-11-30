---
name: skilllab-skill-presentation-tuning
description: "在 SkillLab 中结合动作观察和实际游戏采集，调优指定技能已有的空间定位与视觉参数。适用于技能逻辑可运行后的独立表现调优任务。"
---

# SkillLab 技能表现调优

根据动作资料和实际技能运行表现，判断指定技能的空间位置、表现方向、投射物外观参数或表现对象视觉参数是否需要调整，并在 SkillLab 已有配置能力范围内验证修改。

本 Skill 与 `skilllab-skill-content-configuration` 是并列、独立的工作能力。两者可能编辑同一份技能 JSON/Lua，但不存在上下级或必须先后调用关系。广义内容配置任务可以提供结构正确的表现起始值，本 Skill 处理以视觉观察、参数校准和运行画面验证为目标的任务。

## 工作范围

- 只处理用户指定技能及授权的 Lua/JSON 表现配置。优先检查 `SkillLabSkill_Spatial` 声明和同名 JSON `spatial` 参数，按目标调整位置参照、偏移、表现方向、视觉旋转、视觉比例、StaticMesh 资源或已支持的 Socket 字段。
- 保留技能目标、目标关系、效果类型、伤害/治疗数值、作用范围、碰撞规则、释放事件与时点、Buff 规则和其他战斗逻辑。不要为了改善外观调整战斗行为。
- 纯表现 Marker 的位置和方向可以按视觉需要适配。真实 Projectile 的 Spawn 位置或执行方向可能改变初始轨迹与碰撞结果。只有用户范围明确包含这类改变时才调整，并用运行事实核对其影响；否则将具体原因交回用户或 PM。
- 不修改 C++、Blueprint、通用系统、导出工具、资源文件或未指定技能。现有配置/资源无法表达所需表现时，报告缺少的字段或资源能力。
- 配置比例只是缩放因子，不能单独说明游戏中的最终尺寸。结合实际加载资源的边界尺寸、运行时组件变换和画面观察判断。
- 没有明确可复现的问题就保留现值，并说明证据和未确认项。不要求每个技能都必须有修改。

## 读取路由

进入 SkillLab 时先按 `ue-project-context` 读取项目文档入口。随后按当前技能和任务范围读取以下材料。

1. `ue/SkillLab/Docs/README.md` 用于确认 SkillLab 文档目录职责和基线路由。
2. `ue/SkillLab/Docs/Baseline/CharacterPresentation/README.md` 用于了解当前表现能力、已验证范围和限制。
3. `ue/SkillLab/Docs/Baseline/CharacterPresentation/02-SkillActionPresentation.md` 用于理解对象/事件、空间参照、偏移、方向、尺寸和跟随的语义边界。
4. `ue/SkillLab/Docs/Baseline/CharacterPresentation/03-AssetsAndVerification.md` 用于区分资源存在、局部技术验证与实际玩家可见验收。
5. `ue/SkillLab/Docs/Baseline/SkillSystem/README.md` 以及必要的目标技能业务正文，用于确认哪些目标和效果事实属于技能逻辑，应保持不变。
6. `ue/SkillLab/Docs/ProjectContext/Modules/SkillLabSkillsRuntime.md` 的“可选空间配置”用于读取 Lua 声明、JSON 参数和实际支持的值域语义；`CharacterPresentation.md` 用于核对对象视觉尺寸、方向及持续表现生命周期。
7. `ue/SkillLab/Config/SkillDefinitions.json` 中目标技能条目和对应 `ue/SkillLab/Config/Skill_<SkillId>.lua` 用于确认当前有效参数、对象声明、响应事件和来源。
8. 从目标定义的 `castMontage` 或动作映射定位 `ue/SkillLab/Docs/ArtWorkflow/Actions/<AnimSequence名>/observation.md`。它记录动作阶段、可见峰值和源帧证据，帮助理解释放时的肢体朝向；它不证明命中、效果或空间对象实际位置。涉及源动画到 Montage 的时点换算时同时查看 `source-to-montage.json` 和 `Config/Animation/SkillContentDelivery.md`。
9. 需要真实游戏采集时读取 `ue/SkillLab/Docs/ProjectContext/Modules/SpatialDataExportTool.md` 与 `ue/SkillLab/Docs/ArtWorkflow/README.md`，了解工具调用、产物路径、文件含义和采集限制。

只读取本次指定技能的材料。动作 `overview.json` 和总览分页图在需要确认 `observation.md` 的具体视觉描述时再补读。不要默认扫描其他技能、其他工作流批次或全量源码。

## 实际采集与证据阅读

需要判断实际位置、方向、资源尺寸、事件关联或表现跟随时，使用 `tools/export_skill_spatial.py capture` 启动真实 SkillLab 运行采集。请求应明确项目、地图、施法者、目标技能和匹配技能类型的 `test_intent`，避免只凭已有静态配置作判断。按实际验证目标选择运行窗口。若要验证 Buff 后续生命周期，应设置足够的 `post_cast_seconds`。

从工作区根目录调用现有工具，示意如下。

```powershell
python tools/export_skill_spatial.py capture --request '<request.json>' --project 'E:/agent/game/ue/SkillLab/SkillLab.uproject' --engine 'D:/Epic/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe'
```

工具将证据写入 `ue/SkillLab/Docs/ArtWorkflow/SkillCaptures/<角色>/<技能>/<run_id>/`。按以下顺序阅读。

- `result.md` 是本次运行摘要入口，查看运行身份、状态、技能结果、缺失/限制及锚点帧链接。
- `frames/` 保存同步四视图图像。检查事件锚点，再按需要检查前后帧，判断真实画面中的位置、朝向和可读性。
- `spatial.json` 提供被运行采纳的配置值、参照及事件时刻对象位置、实际资源和视觉尺寸、组件变换与诊断投影。用它确认空间误差来自哪个参照或参数。
- `run.json` 提供事件时间线、效果记录、采样窗口和相机/帧索引。在需要确认事件顺序、效果归属、持续时间或帧采样限制时读取。

`complete` 只表示该次采集产物完整。它不等同于技能命中、空间判断正确或视觉验收通过。有效配置、实际空间事实、同步画面和技能运行结果应分别核对。缺失数据保持为未确认，不从零值或无效投影补造事实。

## 调参判断

- 先描述动作在相关事件时点的身体朝向和动作范围，再用运行画面判断对象相对角色、目标、地面或飞行方向的具体偏差。
- 先确认配置实际使用的参照、偏移坐标空间和方向来源，再选择调整字段。位置参照与方向来源分别判断，不因位置合理就推断方向也合理。
- 用空间记录检查世界坐标、对象原点、资源边界、组件缩放和诊断视图投影。用玩家视角检查观感。诊断画面中的投影越界不能单独证明玩家视角下不可见。
- 一次改动尽量只解决一个明确问题。新运行确认新配置已加载、对象/资源按预期创建、事件和技能结果仍成立。持续效果需要时检查跟随与真实移除事件。
- 不把动作的视觉亮点直接认作特效语义，不把 Marker 边界当作伤害/治疗范围，也不把技能事件成功当作最终观感通过。
- 不为了得到数字而强行优化。若现有测试资源只显示占位网格，结论仅覆盖其空间和尺寸，不代替正式 VFX、美术或材质验收。

## 结果交付

不新增或改写 Capture 自动生成的 `result.md`、JSON 或帧图。它们是运行证据，位于各自 `run_id` 目录。除非用户另行要求建立长期记录，不新建调优归档文档；在任务交付中引用 Capture 目录和具体证据文件即可。

按技能逐项报告动作观察、采集到的实际表现、是否调整及理由、修改的 Lua/JSON 字段、运行验证结果，以及尚无法确认的问题。未调整的技能也要说明依据。
