# 资产与验证边界

## 职责

说明资产可用、程序能力与玩家可见体验之间的区别，集中维护影响使用判断的验证状态和限制。具体证据与验证过程由程序交付文档保存。

## 当前承诺

- 资产存在、资源路径可定位或代码已接入，不证明完整视觉链已通过。
- 构建、自动化及不可见运行核验只能支持对应代码或事件范围，不能替代玩家可见体验验收。
- 目标体验、动作/状态、技能结果和对象清理分别判断，局部通过不能外推为完整体验通过。
- 占位资源和样本配置不构成正式美术标准、最终模型绑定或技能产品参数。

## 当前实现与验证状态

| 功能 | 已有支持与确认 | 验证边界 |
| --- | --- | --- |
| 基础角色表现 | 已有基础行动状态采集和表现接入 | 完整五态视觉及迁移仍未验收 |
| 技能动作 | 已有真实事件消费、按施法身份播放/停止及局部身份核验 | 不代表动作质量、视觉时点、姿势恢复或全部竞态已验收 |
| 施法转向 | 已有角色级转向组件；实现摘要报告技能策略解析及 Started 方向快照接入，Fireball=`Target`、AreaBurst=`Direction` 为临时验证映射 | 独立 Review 通过范围限公共组件切片；定向策略自动化与完整运行链未验证；未确认策划样本到生产技能的映射 |
| 空间配置与对象执行 | 已有配置解析、空间变换、真实生成点、视觉与碰撞隔离、独立关联来源和持续效果表现跟随/清理的局部核验 | 不代表生产模型绑定、全部错误边界或不同内容复用已充分验证 |
| 玩家可见空间表现 | AreaBurst 在空区域下已有局部表现可见的确认 | 不覆盖有效敌人伤害范围、不同遮挡/摄像机距离、其他三技能空间观感或完整 PIE |

实现摘要报告 2026-12-04 实际工程 UE 5.8 `SkillLabEditor Win64 Development` 构建成功。独立 Review 核对的早期公共组件切片中，`SkillLab.Presentation.SkillFacingTurn` 自动化通过；后续技能策略接入版本尚未重跑 `SkillLab.Skills.FacingPolicyStartedSnapshot` 与 `SkillLab.Presentation.SkillFacingTurn`，因此组件阶段测试不能代表当前集成版本通过。

## 当前限制

- 生产模型的骨骼/Socket 唯一匹配尚未运行验证；关联对象跨 World 拒绝的实现边界尚缺专门运行验证。
- Fireball 在施法开始后移动角色/模型/Socket、于真实释放点采样的场景未证明；偏移起点下近墙、遮挡及重叠出生仍未验证。既有阻挡核验不能替代这些场景。
- Fireball 可见方向/尺寸、Mend 反馈、BurningBuff 跟随观感及不同模型/资源替换的完整复用仍缺充分证据。
- 基础五态、四技能差异化动作、视觉释放时点、取消/完成姿势恢复、缺资源降级可读性与旧/新动作竞态仍未全面验收。
- 施法转向尚无已验证的正式请求到 Started 意图端到端、预览/拒绝不触发、技能原释放时点不延迟、真实取消/打断/死亡/Reset 清理或普通移动转向回归证据。PIE/可见角度场景与转身和施法动作的观感仍未验收。
- 样本映射尚待 PM/用户确认。Firebolt 前摇中是否随已确认目标移动而持续追转也未定；临时配置和请求受理时位置快照只说明当前实现行为，不冻结产品规则。
- 当前资源与跟随能力的支持范围以 [技能动作与表现事件](02-SkillActionPresentation.md)为准。最终美术质量、正式 VFX、音频及受击表现没有已验收承诺。

## 依据入口与关系

空间配置的实现、详细验证范围及剩余风险见 [Batch04 实现摘要](../../ProgramWorkflow/CharacterPresentation/Batches/Batch04-OnDemandSpatialAdaptation/ImplementationSummary.md)与 [独立 Review](../../ProgramWorkflow/CharacterPresentation/Batches/Batch04-OnDemandSpatialAdaptation/Review.md)。施法转向的实现状态见 [Batch05 实现摘要](../../ProgramWorkflow/CharacterPresentation/Batches/Batch05-SkillFacingTurn/ImplementationSummary.md)；公共组件切片的独立 Review 尚未形成目录内报告文件，相关验证限制按该摘要及 Review 结论记录。当前表现职责见[表现模块](../../ProjectContext/Modules/CharacterPresentation.md)，运行采集的证据覆盖见[技能 Capture](../Tools/SkillCapture.md)。

基础表现交付见 [角色表现程序入口](../../ProgramWorkflow/CharacterPresentationLuaPilot/README.md)，体验要求见 [角色表现需求](../../Planning/CharacterPresentation/Batches/Batch02-LuaCharacterPresentationPilot/README.md)。本篇只保留功能状态和限制，不由单项交付推定全部体验完成。
