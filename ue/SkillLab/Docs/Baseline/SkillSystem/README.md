# SkillSystem 共享业务基线

本目录维护跨策划、程序和表现任务共同使用的技能业务语义。这里只冻结已确认的共享规则；本次需求读 `../Planning/`，项目实现事实读 `../ProjectContext/`，单项任务交接读 `../ProgramWorkflow/`。

## 按问题查找

| 需要回答的问题 | 阅读正文 |
| --- | --- |
| 技能业务中有哪些对象，它们是什么关系？ | [领域模型](00-DomainModel.md) |
| 输入、候选目标和正式请求有什么区别？ | [输入意图与请求](01-InputIntent.md) |
| 请求何时成为施法，哪些事实构成施法阶段和终态？ | [请求与施法生命周期](02-RequestLifecycle.md) |
| 当前四个代表性技能各自作用于什么目标、执行什么效果？ | [目标与执行语义](03-TargetingAndExecution.md) |
| 哪些结果算作伤害、治疗、持续效果或状态变化？ | [效果与状态](04-EffectsAndStates.md) |
| 施法、持续效果和重置的寿命边界是什么？ | [持续效果与清理边界](05-OwnershipAndCleanup.md) |
| 哪些运行事实可以被 HUD、日志、Capture 或表现消费？ | [反馈与可观察事实](06-FeedbackAndObservability.md) |
| 怎样读取一次技能采集并判断空间或画面证据？ | [技能 Capture](../Tools/SkillCapture.md) |
| 当前能力和验证范围是否足以支撑我的下游任务？ | [能力与验证状态](07-ContentBoundary.md) |

## 下游使用判断

内容定义、正式释放、操作仲裁和输入缓存已有实现及局部核验。生产控制状态与攻击类别来源、完整 Notify 异常路径和玩家可见体验仍有验证缺口。使用判断和稳定依据入口汇总于[能力与验证状态](07-ContentBoundary.md)。

空间执行语义与表现对象的配置规则由 [CharacterPresentation 基线](../CharacterPresentation/02-SkillActionPresentation.md)唯一维护；SkillSystem 只定义目标、结算与效果事实。当前空间能力和验证限制见[表现资产与验证边界](../CharacterPresentation/03-AssetsAndVerification.md)。

## 职责边界

本基线不定义程序架构、Lua API、配置 Schema、具体技能数值或批次验收方案。各主题正文维护其唯一业务规则；本入口负责导航和提示会影响下游判断的验证状态。实现证据不自动成为业务承诺，未决事项继续保持未决。
