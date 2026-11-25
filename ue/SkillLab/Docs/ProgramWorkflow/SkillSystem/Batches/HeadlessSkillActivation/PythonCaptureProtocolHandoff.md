# HeadlessSkillActivation Python CLI 与协议交接

本页定义技能执行测试的 JSON 契约 v1。CLI 复用空间导出 capture 入口，将共享配置和单次覆盖解析为有效策略。UE 消费有效策略，使用当前 World 和实际技能定义完成摆放、正式技能请求、Cast 后观察及收束。依据见[策划批次](../../../../Planning/SkillSystem/Batches/HeadlessSkillActivation/README.md)和[UE 运行编排交接](HeadlessSkillActivationArchitectureHandoff.md)。

Capture 的管道身份握手、最终目录、facts 和发布规则统一以 [Capture 输出架构交接中的冻结 IPC v1](CaptureOutputArchitectureHandoff.md#本批冻结的-capture-ipc-v1) 为准。本页保留测试意图与有效策略的输入语义；下文旧 request/configuration/manifest/receipt 文件描述属于改造前链路，不再是 Capture 产物契约，inspect 继续使用原文件传输。

## 调用方请求

通过 `python tools/export_skill_spatial.py capture --request <JSON 绝对路径>` 提交。顶层沿用 `map`、`caster`、`skill_id` 等现有 capture 字段。提供 `test_intent` 对象即启用测试模式，`target` 和 `duration_seconds` 须省略。有效策略 `effective_test_policy` 由 CLI 生成。

最小单位测试请求如下，关卡路径应换成本次运行的实际关卡。

```json
{
  "map": "/Game/Test/L_Test",
  "caster": {"player_index": 0},
  "skill_id": "Skill_Fireball",
  "test_intent": {"target_category": "unit"}
}
```

| `test_intent` 字段 | 适用类别 | 值及缺省规则 |
| --- | --- | --- |
| `target_category` | 全部 | 必填，严格区分大小写。取 `unit`、`ground`、`self`、`direction` 之一。 |
| `target_count` | 全部 | 正 JSON 整数，最大 2147483647，适配 UE 有符号 32 位计数。地面类缺省取 `area_targets.default_count`。其余类别缺省且只允许 1，表示单次指向或自身目标，纯方向意图仅传达一个方向。 |
| `direction_xy` | `unit`、`ground`、`direction` | 世界水平面方向 `[x, y]`，两个有限分量，至少一个非零。缺省时使用施法者的初始水平朝向，传入值由 UE 归一化。 |
| `distance_cm` | `unit`、`ground` | 从施法者起点量起的水平距离，有限数且 ≥ 0，单位厘米。缺省时用有效施法距离区间及比例。 |
| `forward_range_ratio` | `unit`、`ground` | 有限数且严格在 `(0, 1)`。缺省取共享配置对应类别的同名字段。 |
| `ground_location_cm` | `ground` | 明确地面落点，世界坐标 `[x, y, z]`，分量为有限数，单位厘米。缺省时用方向与距离策略求落点。 |
| `placement_radius_cm` | `ground` | 围绕地面落点布置多个单位的半径，有限数且 ≥ 0，单位厘米。缺省时按技能作用半径及比例。 |
| `area_radius_ratio` | `ground` | 有限数且严格在 `(0, 1)`。缺省取 `area_targets.radius_ratio`。 |
| `post_cast_seconds` | 全部 | 有限数且 ≥ 0，缺省取 `observation.post_cast_seconds`。 |
| `max_run_seconds` | 全部 | 正有限秒数，最高 4294967.294 秒以匹配 Windows 有限进程等待的毫秒范围。缺省取顶层 `timeout_seconds`，两者都省略时取 `observation.max_run_seconds`。若两个请求字段均提供，数值须相等。 |

共享配置来自仓库根目录。每次测试请求重新读取并校验完整 v1 结构。出厂取值为单位和地面距离比例 0.8、地面默认 3 个单位、布局半径比例 0.5、Cast 终态后观察 10 秒、总墙钟预算 120 秒。[skill_execution_test.json](../../../../../../../configs/skill_execution_test.json)

## 标准化请求与 UE 消费

- `request.original.json` 保存调用者文件原始字节。标准化的 `request.json` 顶层保留原 `test_intent` 对象，含所有显式字段。CLI 写入 `effective_test_policy` 和 `timeout_seconds`。外层 `protocol_version` 仍为 1，策略独立带有 `effective_test_policy.version: 1`。
- UE 以 `effective_test_policy` 为场景准备和观察输入。策略固定包含 `version`、`target_category`、`target_count`、`post_cast_seconds`、`max_run_seconds`。适用类别显式给出方向时，策略含 `direction_xy`，分量未做归一化。
- 单位或地面类的落点策略只包含一个字段，优先顺序为 `ground_location_cm`、`distance_cm`、`forward_range_ratio`。地面坐标优先于任何距离输入。若同时提供方向，地面显式坐标仍是落点，方向可用于多目标布局的起始角。
- 地面类多目标策略只包含 `placement_radius_cm` 或 `area_radius_ratio`，显式半径优先。单目标放在落点中心，策略省略两项半径字段。单位、地面几何由 UE 根据策略及当前有效定义求解。多目标沿圆周等角分布，目标个数包含在策略中。其余摆放语义以[场景准备需求](../../../../Planning/SkillSystem/Batches/HeadlessSkillActivation/02-ScenarioPreparation.md)为准。
- UE 将 `test_intent`、`effective_test_policy`、`timeout_seconds` 按请求值回显到 `configuration.json` 顶层，便于关联实际技能定义与本次输入。CLI 查验已有配置快照上的这三项，缺失或不一致时进入现有 manifest 缺失项和状态判断。测试模式的 `manifest.json` 同样携带这三项，来源是标准化请求。UE 的实际临时对象位置、准备结果和技能事件由运行端记录。

## 总墙钟预算

`effective_test_policy.max_run_seconds` 与顶层 `timeout_seconds` 始终相等。该值涵盖 UE 子进程启动、World/Runtime 准备、warmup、pre-request、等待正式 Cast、后置观察、写 receipt 和退出。Python 在启动前建立 monotonic deadline，并将对应启动 Unix 毫秒作为 `-SkillLabSpatialExportStartUnixMs` 命令行参数传给 UE；此为进程启动时基，不改变 JSON v1 字段。Python `Popen.wait` 使用同一 deadline 的剩余时间，UE 用启动时基重建本地 session 起点，在总预算截止前按已知阶段预算预留落盘/退出余量。准入校验要求总值严格大于 `warmup_seconds + pre_request_seconds + post_cast_seconds`，前两项沿用 capture 默认值 1 秒和 0.25 秒。

测试模式的采集停止由 Cast 终态和后置观察窗口驱动。Cast 未终态、观察尚未结束或 World 尚未 BeginPlay 时，UE 按实际阶段收束并写非 complete receipt，Python 继续等待同一个总期限并发布对应失败/partial manifest。外部终止的进程树清理仍属于 Python 超时错误路径。

## 错误与兼容

配置缺失、版本或结构非法、测试意图非法、预算不足，均在分配 run 目录和启动 UE 之前退出。CLI 返回退出码 1，stdout 机器 JSON 的 `status` 为 `failed`，`errors` 包含配置路径或字段，`run_id`、`output_dir` 和 `manifest_path` 为 `null`。新策略字段拒绝未知键、类别不适用字段、类型错误、非有限或越界数值。明确给出但被优先规则遮蔽的值仍参与校验。技能支持的类别、有效几何、落点净空和运行门控由 UE 校验。

省略 `test_intent` 的普通 capture 继续接受 `target.actor`、`target.ground_location` 或省略目标，并要求正的 `duration_seconds`。普通 capture 的 `timeout_seconds` 默认 120 秒，须大于 warmup、pre-request 与 duration 之和。普通 capture 和 inspect 都沿用现有产物校验，独立于共享测试配置。

## 验证

`python -m unittest tools.tests.test_export_skill_spatial -v` 通过 19 项。覆盖共享配置读取和重读、逐项覆盖及优先级、结构版本、非法类型和数值、总预算边界、普通 capture/inspect 兼容、CLI 启动前错误，以及模拟子进程中的请求、配置、manifest 和等待预算。实现与测试见[空间导出 CLI](../../../../../../../tools/export_skill_spatial.py)和[Python 单测](../../../../../../../tools/tests/test_export_skill_spatial.py)。

UE 已按该契约完成解析与配置快照回显、进程启动总预算、真实目标准备、正式技能执行、Cast 后观察、RHI 采集和 receipt/manifest 收束。Fireball、AreaBurst 与普通 capture 回归及预算截止样本见 [UE 实现摘要](ImplementationSummary.md)。UE 构建和定向自动化、Python 协议回归及首轮真实 capture 均已交付；最终 Review 另发现并关闭未授予技能的 capture 专用授予与精确清理缺口。未覆盖场景与证据边界以实现摘要和 [项目空间导出模块](../../../../ProjectContext/Modules/SpatialDataExportTool.md) 为准。

## Capture 输出改造交付

2026-11-22：`tools/export_skill_spatial.py` 的 Capture 路径已分流到 `tools/skill_capture_output.py`。stdin/stdout 全程使用二进制 UTF-8 行；普通日志只排空，request/ack 写入与 stdout 接收受同一进程总墙钟期限约束。启动使用 `-SkillLabSpatialExportIPC=skill_capture_v1`、`-stdout -FullStdOutLogOutput -UTF8Output -nolog`；不再传 Capture 请求文件或输出目录命令行参数。facts 对象从协议消息的 `facts` 字段取得。RunId 碰撞后 UE 应从 ack 的 canonical `output_dir` 末段取得最终 RunId，并用于 facts。

Python 在可信身份后排他创建固定根下的 run，角色目录总带完整身份 SHA-256 短后缀，拒绝 junction/reparse/symlink 路径。发布前检查 schema、事件关联、四视图元数据、窗口合并/密度、帧序号/时间/尺寸、允许文件清单和实际 PNG。缺失 PNG 的事实索引会移除失效项并如实更新窗口实际计数/帧率；完全没有可信 facts 时不补造运行事件或帧时间，只发布失败、未知视图值及限制。Python 仅排他直写最终 `capture.json` 和 `result.md`，不写临时文件；Markdown 从最终 JSON 重读投影。storage 由 PNG 与两个 UTF-8 文本的内存固定点计算，标准 14 帧 Fireball 超过 15 MB 时标 partial 并保留真实字节与全部帧。

验证入口 `python -m unittest tools.tests.test_export_skill_spatial -v`：39/39 通过；其中 Capture 窄测试在 `tools/tests/test_skill_capture_output.py`，通过独立 TemporaryDirectory 与真实 OS 管道中的 Python 子进程模拟 UE，覆盖握手、日志丢弃、token/身份/目录安全、目录冲突、早期失败、运行失败、stdin/stdout 超时、facts/PNG 缺失与越界、Markdown 全模板/逐帧链接、字节收敛、预算超限、文本写入失败及旧 inspect/普通 duration 输入兼容。`git diff --check` 通过，新增文件另按 no-index 检查未发现空白错误。未运行 UE build 或实际 Capture；真实四视图同步、标签、相机事实、30 fps 负载与 Fireball 15 MB 达标仍须 UE 实现后组合验证。
