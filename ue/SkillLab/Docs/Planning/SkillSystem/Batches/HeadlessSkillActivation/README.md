# AI 驱动的技能执行测试

## 一句话说明

在现有 `tools/export_skill_spatial.py` 的 `capture` 基础上补充**解耦的测试场景准备能力**：AI 说要测哪个技能及目标意图，测试流程按 JSON 规则在一次性运行中创建临时测试对象，技能走真实执行逻辑，capture 继续负责观察和导出。不维护静态技能测试地图，不把技能专属规则塞进 capture 或每个 Ability。

```text
AI 测试意图 -> 启动隔离运行 -> 临时摆放目标 -> 开始采集
-> 真实施法和结算 -> 延后停止采集 -> 落盘并退出 -> AI 读取结果
```

## 依据现有工具的改造定位

现有 `capture` 启动单次 SkillLab 运行，使用调用者提供的施法者和目标提交正式技能请求，采集事件、空间样本和同步画面，落盘后关闭进程。新功能位于该流程的测试编排层。它在请求前准备临时目标和施法条件，在请求后设置观察窗口。首轮用 Fireball 和 AreaBurst 跑通从 AI 请求到同次运行证据的完整流程。

职责分开：测试场景准备知道如何按通用 JSON 策略生成有效对象；技能运行产生真实请求/施法/命中/效果事实；capture 只采集事实和画面；AI 读取既有产物。不要求物理上拆成不同进程或模块，程序侧可按现有工程决定组合方式，但不得退化成每技能一份测试代码。

## 文档导航

1. [测试流程与职责边界](01-TestFlowAndBoundaries.md)：现有工具、要补的功能和哪些部分解耦。
2. [测试意图与场景准备](02-ScenarioPreparation.md)：AI 提供什么、目标如何临时生成，以及 JSON 默认位置规则；单位目标默认位于有效施法距离的 80%，AOE 默认 3 个目标位于作用半径的 50%。
3. [真实执行、观察与结果](03-ExecutionAndObservation.md)：前置条件与执行逻辑边界、Cast 后观察窗口和结果读取。
4. [验收场景](04-Acceptance.md)：首轮纵切片与通过标准。
5. [Capture 输出与空间测量需求](06-CaptureSpatialMeasurementEvidence.md)：本批已完成的 Capture 增量需求，定义其输出精简、空间事实、诊断辅助和验收；不涵盖后续独立任务。

`05-CaptureOutputAndAIReading.md` 已废止，仅保留跳转说明。后续通用空间事实与迭代支持见[独立新批次](../Batch03-CaptureSpatialIteration/README.md)，不属于本批次；旧任务的未完成内容不自动继承。

先读本 README，再按工作职责读取相应正文。程序主控重点核实现有技能定义是否提供规则所需的射程/范围语义、临时有效目标的准备方式、准入隔离边界以及 capture 的终态与事件覆盖。具体代码结构和接口留给程序架构交接。

## 基线与状态

2026-11-22 UE Capture IPC 已打通实际 map world。Fireball 最新复测 `20261122T081259-5a885756` 产出 11 张不同哈希的四视图 PNG，release 5/7、impact 6/7，facts 为 `partial`，总产物 8.63 MB；帧时间来自实际 RHI composite/readback 时刻，两个锚帧 `event_id` 对应权威 `object_spawned`/`target_hit`。Hit/Effect 坐标取自目标 Actor 实际 World Transform；`effective_parameters` 含活动定义中的 `spatial_tempSpatialProjectile_offset_cm=[80,0,70]`。AreaBurst 最新复测 `20261122T081708-caa26124` 记录三个不同目标位置、三条效果和一个 impact union window，实际 6/7，6 张 PNG 哈希各异，storage 8 files/4,797,063 bytes。普通 Mend `20261122T081749-590bd0a7` 按输入 `duration_seconds=3` 收束，observation 2.9695 秒，impact 2/7。Capture IPC 固定 30Hz 调度并将 PNG 压缩/写盘移出游戏线程；DX11 世界 tick 仍约 33–38ms，窗口漏帧如实为 partial。上述请求均未提供自然语言 intent，facts 明确说明判断目的只能依据 `target_category/overrides`。完整 30 fps、15 MB Fireball 14 帧、普通 ground fixed duration 与八项整体验收仍未完成；旧 `070451` Mend run 早于 observation bounds 修复，不作为新代码证据。

共享技能业务约束见[技能系统基线](../../../../Baseline/SkillSystem/README.md)。Capture 工具修改的输出与空间测量需求只以本目录 06 为准；其他批次的旧 Capture 文档不构成本批修改要求。本目录其余 01–04 继续说明测试准备、真实执行和相应验收范围。

首轮默认值由仓库根目录的共享 JSON 提供。单位和地面目标沿起始朝向取有效距离区间的 80%，圆形 AOE 默认将 3 个临时目标摆在作用半径的 50% 处，Cast 终态后观察 10 秒。单次请求可覆盖这些设置。配置规格见[测试意图与场景准备](02-ScenarioPreparation.md#json-配置与摆放规则)。Capture IPC v1 已接入 `USkillLabSpatialExportSubsystem`：Capture 模式从 stdin 接收 envelope，在真实 Pawn 身份可用后发送 `identity_ready`，收到 Python 最终目录 ack 后才允许写 PNG，并通过一条 `facts` envelope 回传 schema v1。旧 inspect 与普通 fixed `duration_seconds` 收束语义保持不变。UE Development 构建、CaptureFactsProjection/ScenarioPreparation 自动化和 Python 39 项协议回归通过；新 `-game` RHI 结果仍为 partial，八项端到端验收未完成。
