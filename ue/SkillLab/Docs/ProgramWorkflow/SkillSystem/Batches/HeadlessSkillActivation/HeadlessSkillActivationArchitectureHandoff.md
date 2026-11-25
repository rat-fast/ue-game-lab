# HeadlessSkillActivation UE 运行编排架构交接

## 任务目标

消费[Python 协议交接](PythonCaptureProtocolHandoff.md)定义的标准化请求，在同一次隔离 `-game` World 中生成临时目标、准备本次施法条件、调用正式技能 Runtime，并按 Cast 终态开启有限后置观察，沿用现有 capture 样本、事件、画面、receipt 和 manifest 管线。需求细节以[策划批次](../../../../Planning/SkillSystem/Batches/HeadlessSkillActivation/README.md)及 01–04 正文为准。首轮为 Fireball 单位目标和 AreaBurst 地面范围多目标，不处理表现修复。

## 已核实工程事实

- `USkillLabSpatialExportSubsystem` 只在 `Game` World 且命令行请求、输出目录、模式齐备时启用。它等原角色及 Runtime 初始化和 warmup，在 capture 中订阅技能/投射物/反馈/Notify 观察，再由 `SubmitRequest()` 调用 `USkillLabSkillRuntimeComponent::SubmitSkillRequest()`。`tools/export_skill_spatial.py` 启动真实 UE 进程并负责进程期限、材料校验及 manifest。
- 当前 capture 从请求提交后按 `duration_seconds` 固定采集，不等待 Cast 终态。UE 子系统还有 `timeout_seconds` 墙钟保护，Python 对 UE 进程设独立等待超时；Python 校验 timeout 必须大于 warmup、pre-request 和 duration 的已知预算。
- Fireball 的有效 Lua 定义是 `Unit / Enemy / Damage / Projectile`。`Config/SkillDefinitions.json` 当前提供 `range=1200`、`projectileSpeed=1250`、碰撞半径 18 和飞行寿命 5 秒。AreaBurst 是 `Ground / Enemy / Damage / GroundArea`，当前提供 `range=1000`、`radius=350`。两者有效定义都有施法距离上限，未声明不同的下限；按需求缺省 `Rmin=0` 时可计算默认 80% 距离。AOE 作用半径来自实际 `radius`，不能与表现代理尺寸混用。
- 两个样本的目标形状和关系来自 Lua `SkillLabSkill_Define`，距离、半径、费用、冷却等来自 JSON，有效定义由 `FSkillLabSkillDefinitionProvider` 加载。Capture 已将 Cast 开始时使用的 range、radius、目标形状及脚本指纹写入技能事件快照。
- `ASkillLabCharacter` 带有 Skill Runtime、ASC 和生命/效果承载能力。既有 `USkillLabTestArenaSubsystem` 和 presentation smoke 都用 `SpawnActor<ASkillLabCharacter>()`、`ConfigureAsTrainingDummy()` 及目标 Runtime `TeamId=2` 建立敌方训练目标。训练假人保留 QueryOnly 胶囊的 Pawn 阻挡/动态重叠响应，网格碰撞关闭。工具模式明确跳过 `PrepareForSkillTesting`，避免关闭 NavTest 障碍和生成固定训练目标。可复用假人初始化方式，不宜直接调用会关闭关卡障碍、按固定偏移生成的整套训练场逻辑。
- `FSkillLabTargetingService::ValidateRequest()` 检查单位有效性、目标 Runtime、存活、关系和施法范围；地面请求检查位置和施法范围。AreaBurst 的 `FindAreaTargets()` 依定义半径遍历 World、以目标单位 Runtime 关系筛选并去重。其目标距离检查是从 AOE 中心到 Actor 位置的 2D 距离。
- 正式请求先经过 Runtime 完整准入、技能授予、冷却、可用能量和 Targeting 校验，再激活 `USkillLabSkillGameplayAbility`。Ability 等待带 Cast 身份的 Gameplay Event。动画 Notify 转入该事件后，Runtime 推进正式释放、Behavior 提交、投射物/范围求目标、效果执行及终态。`Hit` 与 `EffectApplied` 独立发出，不能以 `Started`、`TargetSelected` 或 Notify 代替命中/结算。
- 当前 capture 通过 `OnNativeSkillEvent` 关联 RequestId、CastId 和 Runtime generation，记录阶段、Released、提交键、EffectApplied、实际数值、目标路径及位置；投射物、反馈、Notify 观察也按来源身份筛选。多目标的 Hit/EffectApplied 事件可分别记录各目标。提交前拒绝由 `request_return` 记载，通常没有 Cast terminal 事件。
- Runtime 的 Cast 终态由 `FinishCast()` 发出 `Completed` 或 `Cancelled`，并清理该 Cast 执行上下文。提交出的投射物、目标 ASC 上持续效果和未决提交记录可以独立于 Cast 存活，符合 Cast 后继续采集的生命周期需求。
- Runtime 当前默认 Loadout 初始化从已接受的技能目录授予配置技能；Fireball 费用 10、AreaBurst 费用 20。当前 World 的具体玩家角色状态和有效能量值仍需运行核对。空白的新隔离 World 通常可提供初始冷却/状态条件，但这不是本轮运行证据。

## 职责与修改落点建议

本批适合拆成两个有序实现任务。Python 协议可只依赖 JSON 和 Python 单元测试独立完成；UE 任务依赖已冻结字段协议，负责内容定义解析、World 对象、正式请求及生命周期。两者能分别修改和验证，组合后的真实端到端 capture 仍需跨任务验收。

1. **Python CLI 与配置协议**：在独立交接中规定，共享默认配置/请求覆盖的标准化、输入错误处理和总墙钟预算；不读取 UE 资产、不推导技能距离、不创建场景或判定技能成功。
2. **UE 场景准备与运行收束**：本交接覆盖。扩展 `USkillLabSpatialExportSubsystem` 相关的请求/编排、场景准备和事件状态，复用 `FSkillLabSkillDefinitionProvider` 提供的有效定义及 `SubmitSkillRequest` 正式入口。可在 `Source/SkillLab/Private/SpatialExport/` 的职责文件中增加独立实现单元；只有当准备生命周期需要独立所有权时才新增 World subsystem，不为拆文件强造公共接口。

Python 协议必须先冻结后交 UE 实现。UE 内目标摆放、目标身份、临时 Actor 所有权、Cast identity、终态计时器、RHI 读回及收束共享同一个 World/session 生命周期，应该由一个 UE 实现任务完成。请求准备与终态观察虽可落在不同职责文件，仍共享唯一的 capture session 和身份，不建议拆成两个独立 UE 交付。

## 请求与生命周期边界

- 由 UE 根据 `configuration.json` 中的已接受定义计算，不信任 CLI 或 AI 提供的派生 range/radius。单位默认距离为 `0 + 0.8 × range`，Fireball 当前为 960 cm。地面默认距离为 `0 + 0.8 × range`，AreaBurst 当前为 800 cm。AreaBurst 默认 3 个单位以 ground location 为中心、在 `0.5 × radius` 即当前 175 cm 圆周上按 120 度分布，其中一个单位在中心。所有落点沿用策划要求投影地面、检测完整胶囊可放置性和失败可诊断性。
- 为每个临时目标使用真实 `ASkillLabCharacter` 目标能力，调用当前训练假人配置并设敌方 TeamId；保持技能命中所需碰撞、生命与效果可受性，不以 spawn 成功代替对位置、目标 Runtime、关系及真实命中的核验。AOE 单目标布局放在中心，多目标按策划规则从施法方向开始等角分布，例如 3 个目标对应 0/120/240 度，均位于指定半径。对 AOE 记录每个 Actor 稳定路径和位置，观察事件再记录真实被选中/命中/结算对象。
- 优先在隔离 World 自然满足门控：所选技能已在 Loadout 授予、施法者存活且未受阻、能量足够、没有冷却、目标有效且在范围内。Runtime 入口已经实现正式授予检查；当前请求结构没有 `bypass` 或测试准入字段，Runtime/Targeting 也没有专供该 capture 的通用绕过开关。不要改普通玩家规则，不要直接创建投射物或效果，不要伪造结果。
- 若某次测试意图要求只放宽普通目标射程等准入，应以 capture 子系统可信的测试专用调用上下文表达，并在结果中记录实际放宽项。该上下文必须覆盖 Cast windup 阶段的 `CheckGates` 与 `ValidateRequest` 重验，否则会在开始后取消；它不得跨进程、跨请求或由玩家通用请求入口触发。能用测试条件准备满足的资格、资源、冷却和状态优先准备，不应为首轮默认点位增加不必要的 Runtime 绕过。
- 把 capture 采集窗口变为状态驱动：请求拒绝时保留请求回执及此前采样并正常收束；请求受理后持续采样至匹配完整身份的 `Completed`/`Cancelled`，再计时配置的后置窗口。若到总墙钟上限时 Cast 未终态或后置窗口未完成，收束并标记未完成阶段；不能报告为完成。后置窗口截止时按已有投射物/反馈状态记录仍存活或无法确认。
- 总预算从 UE 进程启动开始计，纳入 World/Runtime warmup、pre-request、Cast 等待、后置观察和落盘余量。Python 进程超时、UE session deadline 与 manifest 状态需采用同一个总限值语义，避免 Python 在 UE 计划完成后先杀掉进程。最终样本读回、对象状态快照、receipt 写入应先于 RequestExit。

## 实现首轮必读

- `Source/SkillLab/Public/SkillLabSpatialExportSubsystem.h` 与 `Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportSubsystem.cpp`：capture 状态机、Actor 解析、请求提交、失败/完成、receipt。
- `Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportObservations.cpp`、`SkillLabSpatialExportSampling.cpp`、`SkillLabSpatialExportRendering.cpp`：身份过滤、事件数据、采样和 RHI 读回收束。
- `Source/SkillLabSkills/Public/SkillLabSkillTypes.h`：请求、有效定义、结果、事件类型及身份字段。
- `Source/SkillLabSkills/Private/SkillLabSkillRuntimeRequests.cpp`、`SkillLabSkillRuntimeExecution.cpp`、`SkillLabSkillGameplayAbility.cpp`：正式准入、Ability/Notify、Cast 阶段重验和终态。
- `Source/SkillLabSkills/Private/SkillLabTargetingService.cpp`、`SkillLabSkillEffectExecutor.cpp`、`SkillLabSkillBehaviorProduction.cpp`、`SkillLabFireballProjectile.cpp`：目标、区域查找、效果和投射物事实。
- `Source/SkillLab/SkillLabTestArenaSubsystem.cpp`、`Source/SkillLab/SkillLabCharacter.cpp`：有效训练目标与当前碰撞配置。
- `Config/SkillDefinitions.json`、`Config/Skill_Fireball.lua`、`Config/Skill_AreaBurst.lua`：本批样本的当前内容定义。

## 验证入口

- Python 协议交接中的 `python -m unittest tools.tests.test_export_skill_spatial -v` 覆盖 Python 输入契约、配置合并与进程预算，不证明 UE 行为。
- UE 定向自动化优先覆盖标准化请求解析、单位/地面落点、地面投影与无空间位置失败、临时 Actor 清理、测试准入仅在 capture 请求内生效、请求拒绝和 Cast 终态转换、Cast 后窗口截止及总上限收束。
- 在实际 SkillLab 工程构建后，从工作区根目录通过 `python tools/export_skill_spatial.py capture --request <请求JSON> --engine <UE_5.8 UnrealEditor.exe>` 验证真实 RHI。验收需至少真实运行 Fireball 一个目标与 AreaBurst 三个目标，核对 `request.json`、配置快照、`events.jsonl`、`samples.jsonl`、帧图、`ue_phase.json`、receipt 与 manifest 的同次运行关联和状态。
- 复用 [空间导出工具模块](../../../../ProjectContext/Modules/SpatialDataExportTool.md) 和 [测试验证入口](../../../../ProjectContext/Modules/TestAndVerification.md#空间数据导出工具)中的工程构建及工具要求。架构核查未重新构建或运行自动化。

## 实现期未核实项

- Runtime 的 capture 专用准备 API 已在自动化中从能量 0、被测技能 20 秒冷却开始验证准备、真实 Cast 扣费与冷却建立；死亡/受阻状态未实现自动清除，会按具体门控原因失败。
- Fireball 1300 cm 显式超距真实 capture 经同身份 Test Cast 执行，真实命中造成 40 点效果；提交时记录 cost committed、能量 90、冷却 1 秒。AreaBurst 三个 Enemy 目标的真实效果各为 25 点。
- Test_Box 中 ground projection、胶囊净空和圆周布置通过真实运行。NavTest 的障碍保持启用并真实阻挡 Fireball。显式坐标在此地图的独立超距路径及其他地形尚未覆盖。
- WaitingWorld、Cast 未终态和 post-cast 预算不足的真实短预算运行均写出非 complete receipt 与对应阶段；后置窗口不足保留 12 个末尾样本/帧图。仍存活投射物在截止时的状态分支尚未真实触发。

## UE 实现与验证结果

UE 实现及当前端到端证据见[实现摘要](ImplementationSummary.md)。实现扩展既有 session 消费标准化 v1 策略并回显协议字段；按定义和请求计算落点，投影并做胶囊净空检查，按 Relation 派生临时单位 TeamId。Runtime 的 capture 专用准备 API 可为有效但未授予的技能调用正式 `GiveAbility`，将 spec handle 纳入 Loadout 的 capture-owned 子集；capture session 结束/Runtime Reset 仅撤销此子集，EndPlay 仍由 Loadout 统一撤销。准备 API 还验证存活/阻挡状态、准备可用能量并清理被测技能已确认冷却。另一个 capture 专用请求 API 只在本 Cast execution 身份内放宽距离门控；正式资源结算、投射物、范围查询及效果保持真实执行。匹配完整 Runtime generation/CastId/RequestId 终态后启动 post-cast 窗口。Python 把进程启动 Unix 毫秒通过命令行基准传给 UE，二者按同一 timeout deadline 收束；WaitingWorld、Cast 未终态及观察不足的真实超时 receipt 均已验证。普通 capture 仍使用原固定 duration 分支。

2026-11-21/22 实际 `SkillLabEditor Win64 Development` 构建成功。三项新增自动化 `CaptureTestAdmission`、`DefinitionValidation`、`ScenarioPreparation` Success，Python 协议测试 19 项通过。最终 Fireball 超距、AreaBurst 三目标、普通 ground 回归和三类超时证据见实现摘要及对应 run 目录。

首次 NavTest 真实 Fireball 运行在 `StaticMeshActor_7` 被阻挡并记录零效果；没有关闭或隐藏关卡障碍。正向验收使用已有 Test_Box。仍未覆盖缺失 Radius 定义的真实效果运行、超距 ground-location、净空失败、Cast 自然 Cancel、仍存活投射物的观察截止及 self/direction 全场景。
