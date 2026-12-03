# 技能系统能力与验证状态

## 职责

汇总会影响下游使用判断的当前能力、验证范围和限制，并提供稳定依据入口。技能业务规则由各主题正文维护；空间定义、表现对象和视觉验证由 [CharacterPresentation 基线](../CharacterPresentation/README.md)负责。本篇不另行定义业务语义或实现方案。

## 能力与验证状态

| 能力 | 当前可依赖的范围 | 下游使用时的验证边界 |
| --- | --- | --- |
| 内容定义与正式释放 | Lua 内容定义、JSON 参数、有效定义加载以及 Notify/Ability 释放链已接入，并有局部运行核验。 | 不足以推断所有定义组合、失败场景、迁移兼容或完整玩家体验均已验证。 |
| 代表性技能执行 | Fireball 投射物伤害、AreaBurst 地面范围伤害、Mend 自疗、BurningBuff 目标持续伤害均有基本执行路径。AreaBurst 有多目标样本证据。 | 不覆盖所有目标组合、异常清理、受伤治疗或正式数值批准。样本业务语义见[目标与执行语义](03-TargetingAndExecution.md)，持续效果见[效果与状态](04-EffectsAndStates.md)。 |
| 操作仲裁与输入缓存 | 已确认的施法仲裁、受击分类、控制状态消费和单槽输入缓存有实现及定向核验。 | 未证明生产攻击来源会选择普通/重击类别，也未证明沉默/硬直的生产授予链或可游玩端到端体验已接通。规则正文见[请求与施法生命周期](02-RequestLifecycle.md)及[输入意图与请求](01-InputIntent.md)。 |
| 空间配置 | 配置已接入真实投射物生成位置及适用表现事件上的对象定位、方向、视觉尺寸和持续跟随。 | 不代表各技能的空间适配、生产绑定和完整视觉效果均已验收。唯一状态页见 [表现资产与验证边界](../CharacterPresentation/03-AssetsAndVerification.md)。 |

用户关于技能可正常释放的观察只支持基本可释放，不扩展为所有边界或完整玩家体验验收。

## 影响使用判断的限制

- **Fireball**：已有既有障碍阻挡及真实生成点偏移的局部核验。偏移后近墙/遮挡、重叠出生、真实释放前移动后采样和生产 Socket 尚未充分验证。
- **AreaBurst**：已有空区域局部可见表现及多目标命中/效果归属的样本证据。有效敌人范围、更广目标组合、无效位置及不同视角仍缺完整验收。
- **Mend**：受伤治疗路径仍缺运行验证。
- **清理与释放**：异常/死亡清理、死亡后 Reset 组合，以及 Notify 缺失、中断、延迟和 Timer 分支仍未充分验证。
- **扩展组合**：差异化时序窗口、多提交内容和更广规则组合的使用范围未获充分验证。定义重载原子保持、脚本快照及 Lua 受限环境的全部边界也缺少充分证据。
- **产品范围**：正式技能参数和内容版本的批准状态尚未确认。网络多人及未来技能和效果规则仍超出本版承诺。

脚本失败时面向玩家的反馈与终态映射，以及内容批准、回退和变更记录是否需要产品规则，仍待确认。

完整 PIE、技能动作与空间观感尚未全面验收。跨技能视觉限制由 [表现资产与验证边界](../CharacterPresentation/03-AssetsAndVerification.md)维护。

技能运行采集的覆盖、输出和限制见[技能 Capture](../Tools/SkillCapture.md)。

## 依据入口

- **内容定义与正式释放**： [技能定义需求](../../Planning/SkillSystem/Batches/SkillChainRefactor/README.md)、[实现摘要](../../ProgramWorkflow/SkillSystem/Batches/SkillChainRefactor/ImplementationSummary.md)、[内容迁移摘要](../../ProgramWorkflow/SkillSystem/Batches/SkillChainRefactor/Implementation/ContentMigrationSummary.md)、[基础设施 Review](../../ProgramWorkflow/SkillSystem/Batches/SkillChainRefactor/Review/InfrastructureReview.md)、[内容 Review](../../ProgramWorkflow/SkillSystem/Batches/SkillChainRefactor/Review/ContentMigrationReview.md)及[运行验证摘要](../../ProgramWorkflow/SkillSystem/Batches/SkillChainRefactor/Implementation/RuntimeValidationSummary.md)。
- **操作仲裁与输入缓存**：业务依据为[操作规则需求](../../Planning/SkillSystem/Batches/SkillCombatRules/SkillCombatRulesRequirements.md)，实现和验证范围见[实现摘要](../../ProgramWorkflow/SkillSystem/Batches/SkillCombatRules/Implementation/CombatRulesImplementationSummary.md)及[独立 Review](../../ProgramWorkflow/SkillSystem/Batches/SkillCombatRules/Review/CombatRulesReview.md)。
- **空间配置**：业务语义和验证状态分别由 [CharacterPresentation 基线](../CharacterPresentation/README.md)及[表现资产与验证边界](../CharacterPresentation/03-AssetsAndVerification.md)负责；实现依据见[空间配置需求](../../Planning/CharacterPresentation/Batches/Batch04-OnDemandSpatialAdaptation/01-SkillSpatialConfigurationSupport.md)、[实现摘要](../../ProgramWorkflow/CharacterPresentation/Batches/Batch04-OnDemandSpatialAdaptation/ImplementationSummary.md)和[独立 Review](../../ProgramWorkflow/CharacterPresentation/Batches/Batch04-OnDemandSpatialAdaptation/Review.md)。

上述交付材料仅支持其明确范围。它们不因被引用而成为新的业务规则或完整验收结论。
