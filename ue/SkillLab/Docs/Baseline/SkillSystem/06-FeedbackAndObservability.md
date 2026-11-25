# 反馈与可观察事实

## 职责

说明其他系统可观察并呈现哪些技能事实，以及事实来源边界；不规定 HUD、日志或特效的具体视觉样式。

## 当前承诺

- 请求拒绝、施法阶段、目标/命中、实际效果、持续效果周期/移除、取消和完成是语义不同的事实，不得互相替代。
- 角色表现与其他反馈只消费技能运行层产生的真实事实。动画、特效、声音、Lua 返回值或预览不能产生命中、扣费、伤害、治疗、持续效果或终态。
- 动画 Cast Notify 通过带 Tag 的 Gameplay Event 告知当前 Ability 到达释放时点；该信号本身不代表命中或效果，实际业务结果仍由权威运行机制产生。
- 缺少或延迟表现资源不改变技能业务结果；表现故障也不能补发已不存在的业务事实。
- 技能运行采集沿正式请求与执行链观察当次运行。采集状态只说明观察材料的完整程度，命中、实际效果和施法终态各以对应的运行事实为准。
- 空间证据按当次实际事件、对象身份、参照和取样时刻解读。对象原点、视觉中心、碰撞基准各有来源，视觉尺寸、碰撞尺寸和技能作用范围须分别取证。证据缺失时明确标注，只能使用相邻时刻的数据时注明时间差和近似性质。

## 实现与验证

当前 Notify 已经校验后转为带身份的 Gameplay Event，由当前 Ability 接收并交 Runtime 推进正式释放；基础设施 Review 已通过。有限自动化核验了事件身份/生命周期的若干路径，NullRHI Probe 记录有限目标和效果事实。用户报告当前技能在游戏中能正常释放，作为基本游戏流程观察；它不等同于正式可见 PIE 证据，也不证明全场景行为等价或所有边界验收。覆盖与缺口见 `07-ContentBoundary.md`。

现有 Capture 已能从真实运行采集并关联技能事件、空间观察及对应画面。Fireball 样本支持复核投射物生成事件、当时实际使用的参照及相对位置，并可分别核对命中和效果记录。采集语义与验证覆盖见 [Capture 空间测量需求](../../Planning/SkillSystem/Batches/HeadlessSkillActivation/06-CaptureSpatialMeasurementEvidence.md)、[实现与 Review 证据](../../ProgramWorkflow/SkillSystem/Batches/HeadlessSkillActivation/ImplementationSummary.md)及[项目验证说明](../../ProjectContext/Modules/TestAndVerification.md#verification)。

## 当前限制

正式施法已受理但运行时未生成空间对象的情形，仍缺独立的终态采集证据。采集材料只覆盖当次实际场景及取得的证据，空间适配、视觉质量与完整玩家体验仍需各自的验收证据。

## 关系

角色动作及可见验收证据见 `../../Baseline/CharacterPresentation/README.md` 及其正文；施法和效果事实分别见 `02-RequestLifecycle.md`、`04-EffectsAndStates.md`。
