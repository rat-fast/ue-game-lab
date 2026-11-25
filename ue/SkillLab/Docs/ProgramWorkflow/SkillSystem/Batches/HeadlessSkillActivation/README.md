# HeadlessSkillActivation 程序任务入口

## 范围

批次主体通过隔离运行准备测试场景及施法条件，经正式技能请求、Cast、Notify、提交、命中与效果链执行，并在 Cast 终态后有限观察。新增 Capture 输出改造只调整产物路径、结构化事实、关键窗口同步帧与默认读取入口；不改场景准备、技能准入/执行、命中/效果规则或普通 Capture 固定时长语义。策划需求见[批次入口](../../../../Planning/SkillSystem/Batches/HeadlessSkillActivation/README.md)及[Capture 输出需求](../../../../Planning/SkillSystem/Batches/HeadlessSkillActivation/05-CaptureOutputAndAIReading.md)。

## 交接映射与状态

| 工作项 | 状态 | 权威交接 |
| --- | --- | --- |
| Python CLI 与测试请求协议 | 已交付，19 项单测通过 | [Python 协议交接](PythonCaptureProtocolHandoff.md) |
| UE 场景准备、正式执行与收束 | 已实现并完成定向构建、自动化及真实 Capture 验证 | [实现摘要](ImplementationSummary.md)、[UE 运行编排交接](HeadlessSkillActivationArchitectureHandoff.md) |
| 既有批次独立 Review | 通过，结论已同步 | [实现摘要](ImplementationSummary.md) |
| Capture 输出改造架构核查 | 已完成，只读工程核查 | [Capture 输出架构交接](CaptureOutputArchitectureHandoff.md) |
| Python 身份握手、run 目录和最终文件发布 | 已实现；本轮 Python 回归 41/41 | CLI 分流至 `tools/skill_capture_output.py`，完成 Capture IPC v1、目录安全/唯一性、facts 校验、Markdown 投影及 storage 固定点；[Capture 输出架构交接](CaptureOutputArchitectureHandoff.md)、[Python 交付说明](PythonCaptureProtocolHandoff.md#capture-输出改造交付) |
| UE 身份握手、关键窗口四视图与 facts | 默认 Capture IPC 入口已交付。隔离子进程按 1/30 秒模拟步长采集 | 最终版 Fireball `20261122T103225-ad48e579` 与 `20261122T103706-43ed32b6` 各 14 帧、约 10.99 MB，两个窗口均为 7 帧、30 fps，两次运行目录独立。其余实跑与验证见[实现摘要](ImplementationSummary.md) |
| Capture 输出独立 Review | 程序侧通过。Reviewer `01a20025-6670-7f92-8403-2501653d491e` | 序号连续性、阻挡事件归类、已知零值、队列排空后的统计和失败原因投影均已复查关闭。带 Actor 的 `Blocked` 有源码和定向自动化证据，真实场景尚未单独复跑 |
| Capture 输出组合验收与项目事实同步 | 程序侧验证完成，待原总控安排策划实物验收 | AreaBurst `20261122T103253-c8b62319` 三目标共享一个 7 帧窗口，Mend `20261122T103321-010ecab3` 在模拟 3 秒结束并保留实际治疗 0，ground `20261122T103340-8d329875` 在模拟 2 秒结束且释放与 `AreaEmpty` 终态各 7 帧。未知技能 `20261122T103358-fd574c3d` 只保留两份文本并记录阶段和原因。真实 18 秒墙钟超时保留了已完成 PNG 和 facts，worker 卡住时的截止收束仍未验证 |
