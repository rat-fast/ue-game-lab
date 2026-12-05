# 角色与技能表现共享基线

本目录维护跨任务共用的表现业务语义及其能力边界。技能目标、结算和效果事实归 [SkillSystem 基线](../SkillSystem/README.md)维护，表现只消费这些事实。

## 按问题查找

| 需要回答的问题 | 阅读正文 |
| --- | --- |
| 角色基础行动状态可以表达什么，当前体验证据到哪里？ | [角色基础表现](01-CharacterPresentation.md) |
| 表现如何消费技能事实，空间对象有哪些已确认语义？ | [技能动作与表现事件](02-SkillActionPresentation.md) |
| 当前资产和表现能力经过哪些验证，使用时有哪些限制？ | [资产与验证边界](03-AssetsAndVerification.md) |
| 怎样看源动作、配置 Montage Notify 或查看游戏内采集？ | [动作总览](../Tools/ActionOverview.md)、[Montage Notify 配置](../Tools/MontageNotifyConfiguration.md)、[技能 Capture](../Tools/SkillCapture.md) |

## 下游使用判断

基础角色状态、事件驱动技能动作、施法转向能力和可配置空间对象已有接入及局部核验。施法转向的独立 Review 仅覆盖公共组件切片，技能策略接入自动化、端到端请求链和 PIE 可见验收仍未完成；Fireball/AreaBurst 策略映射仍是临时配置。AreaBurst 空区域有局部可见确认；基础五态、生产模型绑定、技能动作质量、其他样本空间观感和完整交互仍未全面验收。能力状态与使用限制由[资产与验证边界](03-AssetsAndVerification.md)唯一维护。

## 职责边界

本基线不规定程序架构、Lua API、动画资产方案、状态机或视觉资源规范。空间配置的技能侧定义与参数读取由 ProjectContext 的技能运行时事实文档记录；本基线维护共享业务含义，项目实现细节留在[技能运行时模块](../../ProjectContext/Modules/SkillLabSkillsRuntime.md)和[表现模块](../../ProjectContext/Modules/CharacterPresentation.md)。策划需求中的目标不自动成为已实现能力。
