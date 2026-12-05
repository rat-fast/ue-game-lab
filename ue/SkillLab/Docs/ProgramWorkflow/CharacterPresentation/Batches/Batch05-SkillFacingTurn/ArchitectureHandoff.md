# Batch05 技能施法转向架构交接

## 范围与结论

本文服务于“角色释放指向性技能时转向”的程序实现与独立 Review。策划来源为 [技能快速转向需求](../../../../Planning/CharacterPresentation/Batches/Batch05-SkillFacingTurn/SkillFacingTurnRequirements.md)，共享语义见 [角色基础表现](../../../../Baseline/CharacterPresentation/01-CharacterPresentation.md)、[技能动作与表现事件](../../../../Baseline/CharacterPresentation/02-SkillActionPresentation.md) 及 [施法生命周期](../../../../Baseline/SkillSystem/02-RequestLifecycle.md)。

当前代码没有施法朝向能力，也没有 Batch05 的 Firebolt/ArcStrike 生产技能内容。建议作为一个跨 `SkillLabSkills` 与 `SkillLabPresentation` 的集成实现任务推进，因为定义/请求快照、Cast token 生命周期和角色转动需要共用一个窄接口并一起验证。实现可在接口定型后按文件职责分工，不需要先拆成互相等待的独立能力任务。

策划明确要求正式施法开始后并行转向且不改释放时点；拒绝和预览不触发；目标/方向来源遵循技能确认事实；取消、打断、死亡、Reset 和终态收回；旧 Cast 事件不能覆盖新意图；失败不阻断技能结果。具体组件、事件字段、朝向计算和角色转动驱动方式是实现选择。

## 当前运行链

1. 玩家输入由 `USkillLabSkillInputComponent` 取得单位目标或地面位置。地面预览只更新预览对象，确认后才调用 `CastSkill`。当前请求结构含 `Target`、`TargetLocation`，没有通用的已确认方向字段。
2. `USkillLabSkillRuntimeComponent::TryActivateRequest` 完成门控、目标验证并创建含定义/请求快照的 `USkillLabCastExecution`，再激活 `USkillLabSkillGameplayAbility`。Ability 激活成功且执行仍有效后 Runtime 才发 `Started`，事件有完整 `FSkillLabCastExecutionToken`，并携带当前目标/位置快照。
3. Runtime 按定义的 Timer 或 GameplayEvent 释放。GameplayEvent 由 Ability 校验完整 Cast 身份后送回 Runtime，Runtime 再验证目标和释放门控，转入 Active 并执行技能行为。动画 Notify 只推进释放时点，不负责转向。转向接入不能等待完成后才放行此链。
4. `FinishCast` 清除 Cast 计时器并发布 `Cancelled` 或 `Completed`。受击/控制中断、死亡门控、Reset 和 EndPlay 最终沿 Runtime 取消/清理路径处理。终态事件保留 Cast token，可供表现按身份撤销朝向意图。
5. `ASkillLabCharacter` 当前配置 `CharacterMovement->bOrientRotationToMovement = true` 且 `bUseControllerRotationYaw = false`。移动转向归 CharacterMovement。表现组件创建的 Router 订阅 Runtime 事件，Started/终态经 `CharacterPresentation.lua` 决定播放/停止 Montage；`USkillLabSkillAnimationComponent` 按完整 token 播放及停止动作。

## 复用能力与缺口

- 复用 Runtime 的 Started/Cancelled/Completed 事件和完整 Cast token，不从输入预览或松散 CastId 推断施法有效性。已有表现订阅与 Cast 身份校验提供直接接入模式。
- 复用每 Cast 的已验证目标和配置/请求快照。目标身份、释放合法性、效果和提交时点仍由 Skills 负责，朝向能力不得重新选目标或对技能结果作裁定。
- 角色当前只有面向移动的旋转设置，没有技能意图优先级、施法转速或 Cast 级朝向所有权。新意图需要短时压过移动朝向，结束后恢复基础驱动，不能额外锁定输入或持续争夺 yaw。
- 当前 `FSkillLabSkillDefinition`、`FSkillLabSkillRequest` 与 `FSkillLabSkillResult` 未表达“是否请求转向、朝向来源、确认方向快照”。Firebolt/ArcStrike 仅见于策划技能稿，当前实际定义为 Fireball、AreaBurst 等，现行 Config 与资产没有同名样本。接入前需由程序 PM 确认本批样本映射或承接对应技能内容任务，不能把策划稿直接描述为已有运行配置。
- Firebolt 的“面向确认目标”不等于目标追踪规则。是否在前摇中根据目标移动持续更新朝向仍未定。ArcStrike 所需的方向快照当前也无运行字段。本交接不推导这两项规则。

## 职责与建议落点

- `SkillLabSkills` 保留技能策略和朝向来源事实。候选修改入口是 `SkillLabSkillTypes.h` 的定义/请求/事件快照类型、`SkillLabSkillEntryParsing.cpp`/`SkillLabSkillDefinitionParsing.h` 的内容解析及 `SkillLabSkillRuntimeRequests.cpp` 的 Started 结果构造。由正式定义和确认请求构造一次只读意图，避免 Presentation 按 SkillId 写特例。字段命名与承载层级由实现根据当前请求入口核对后决定。
- `SkillLabPresentation` 持有角色级短时转向能力，候选新增 `USkillLabSkillFacingTurnComponent`，由 `ASkillLabCharacter` 组装。它消费 Started 意图并在对应终态结束意图，管理自己的平滑转动和移动朝向协调，不改变目标或施法阶段。`USkillLabCharacterPresentationLuaComponent`/Router 当前是动作与空间表现通路，是否将新能力接入同一订阅者或单独订阅属于实现选择，不把转向塞入 Lua 动画脚本或 Montage 播放组件。
- 转向请求应以完整 Cast token 关联。新 Started 替换当前有效意图；终态只有 token 与当前意图相符时才可清理，旧 Cast 的延迟终态不得撤销新意图。Reset/死亡导致的有效 Cast 终态应使用相同收束路径。EndPlay 清理本组件自身的事件绑定与临时移动朝向状态。
- 现有 `SkillLabSkillRuntimeExecution.cpp` 约 559 行，超过约 400 行上下文参考值。若实现确需改它，仅触及 `ReleaseCast`/`CancelExecution`/`FinishCast` 附近的身份与终止事实，先评估可否使用现有事件而不扩写该文件。不要为了施法转向搬动技能生命周期或在其中实现角色旋转。`SkillLabSkillRuntimeRequests.cpp` 约 332 行，`SkillLabSkillTypes.h` 约 247 行，角色类文件较小。

## 实现首轮必读

- 本文引用的策划需求与两份表现/技能生命周期基线，用于行为边界。
- `Source/SkillLab/Private/SkillLabSkillInputComponent.cpp`，核对单位目标/地面确认入口。
- `Source/SkillLabSkills/Public/SkillLabSkillTypes.h`、`Private/SkillLabSkillRuntimeRequests.cpp`、`Private/SkillLabSkillRuntimeExecution.cpp`、`Private/SkillLabSkillRuntimeOwnership.cpp`、`Private/SkillLabSkillGameplayAbility.cpp`，核对快照、Started 和身份化终态链。
- `Source/SkillLab/SkillLabCharacter.h/.cpp`，核对角色组装及移动朝向当前值。
- `Source/SkillLabPresentation/Public/SkillLabCharacterPresentationLuaComponent.h`、`Private/SkillLabCharacterPresentationLuaComponent.cpp`、`Private/SkillLabSkillPresentationRouter.cpp`、`Public/SkillLabSkillAnimationComponent.h`、`Private/SkillLabSkillAnimationComponent.cpp` 及 `Config/CharacterPresentation.lua`，核对事件订阅和表现身份模式。
- `Config/SkillDefinitions.json`、现有 `Config/Skill_*.lua` 与 `SkillLabSkillEntryParsing.cpp`，核对当前权威内容入口及样本差异。
- 项目地图见 [技能运行时模块](../../../../ProjectContext/Modules/SkillLabSkillsRuntime.md)、[角色表现模块](../../../../ProjectContext/Modules/CharacterPresentation.md)；验证路由见 [测试与验证](../../../../ProjectContext/Modules/TestAndVerification.md)。

## 验证入口与依赖

复用 `SkillLab.Skills.CastLifecycle`、`SkillLab.Skills.CastControlAndRules`、`SkillLab.Skills.CastControlTransitions`、`SkillLab.Skills.DeathReset`，以及 Presentation 的 `SkillLab.Presentation.SubmissionIdentity`、`SkillLab.Presentation.CastAnimationResources` 自动化入口。新增针对朝向请求的测试应沿正式 Started 和终态事件入口，覆盖拒绝/预览不触发、token 匹配、旧终态不能清理新意图、终态与 Reset/死亡恢复移动朝向；实现摘要记录实际测试名和工程目标。

自动化断言不能证明连续转动观感。按策划场景用当前对应的正式技能内容，在 DX11 游戏窗口或 PIE 可见验收约 50、90、180 度起始夹角，观察转动连续性、前摇并行、原释放时点、朝向正确性和结束后移动恢复。具体样本映射及可运行入口需在实现任务中核实。此次只完成静态源码/文档核对，未构建、运行自动化或进行可见验收。

## 未决项

以下事项不阻碍职责和接入点交接，但不得在实现中静默定为产品规则。

- Firebolt 前摇中是否随确认目标的位置变化继续追转。选择快照朝向或持续追踪会改变前摇朝向语义及验证场景。
- 正式施法终态发出后，角色精确在何时交还移动朝向。事件处理立即恢复还是平滑衔接会改变终态后的观感和移动恢复验收。
- “预览是否转身”需求正文明确只有正式受理后才转向，故预览不得触发本能力。
- 确认 Firebolt/ArcStrike 与当前项目实际技能内容的映射/落地范围。它决定本批修改哪些技能定义、目标请求字段及可执行样本，不改变转向能力本身的职责边界。
