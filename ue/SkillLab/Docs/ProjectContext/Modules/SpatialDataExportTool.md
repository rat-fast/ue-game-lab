# SpatialDataExportTool 空间数据导出工具

## Module Responsibility

工作区 Python CLI 驱动 SkillLab 实际游戏 World 的查询或技能 Capture。UE 的 `USkillLabSpatialExportSubsystem` 读取运行中的角色、技能、空间对象和事件，并采集四视图 PNG；Python 管请求协议、UE 进程、输出目录、facts 校验和最终文件发布。工具观察技能生产路径，不替换技能门控、空间求值、效果结算或表现生命周期。

## Code And Assets

- CLI 入口：`tools/export_skill_spatial.py`。Capture IPC 生命周期、facts 校验、PNG 清点和发布：`tools/skill_capture_output.py`。已校验 facts 到 `spatial.json`、`run.json` 及精简 `result.md` 的投影：`tools/skill_capture_projection.py`。
- Python 定向测试：`tools/tests/test_export_skill_spatial.py`、`tools/tests/test_skill_capture_output.py`。Capture 请求样例位于 `tools/examples/spatial-capture-*.json`。
- UE 宿主位于 `Source/SkillLab/Public/SkillLabSpatialExportSubsystem.h` 与 `Source/SkillLab/Private/SpatialExport/`。`SkillLabSpatialExportSubsystem.cpp` 管会话、请求和测试场景准备；`SkillLabSpatialExportCapture.cpp` 管 Capture IPC、窗口、事件归属及 facts envelope；`SkillLabSpatialExportCaptureSpatial.cpp` 管空间观察与事实序列化；`SkillLabSpatialExportRendering.cpp` 冻结四视图相机、渲染诊断 pane、计算空间投影并采集图像。
- Skills 与 Presentation 保有技能执行、空间变换和反馈对象的权威语义。Capture 的技能请求通过 `USkillLabSkillRuntimeComponent::SubmitSkillRequest()`；不新增 Runtime 专用技能准入路径。带 `test_intent` 的 Capture 会在导出会话中依现有测试策略准备测试目标/地面位置，再提交正式请求；该场景准备不改变 Runtime 的准入规则或技能生命周期。
- 新 Capture IPC 不使用 `Saved/SpatialExports/` 的 legacy 设置/receipt 输出。`inspect` 和普通 legacy capture 仍保留原协议与入口。

## Runtime Entry

从工作区根目录调用：

```powershell
python tools/export_skill_spatial.py inspect --request 'E:/agent/game/tools/examples/spatial-inspect-request.json' --engine 'D:/Epic/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe'
python tools/export_skill_spatial.py capture --request 'E:/agent/game/tools/examples/spatial-capture-fireball-test-request.json' --engine 'D:/Epic/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe'
python tools/export_skill_spatial.py capture --request 'E:/agent/game/tools/examples/spatial-capture-areaburst-test-request.json' --engine 'D:/Epic/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe'
python -m unittest tools.tests.test_skill_capture_output tools.tests.test_export_skill_spatial -v
```

带 `test_intent` 的请求可不提供静态 `target` 或 `duration_seconds`。Capture 使用 `skill_capture_v1` 行协议；UE 发送身份后，Python 排他创建最终目录并应答，UE 发送事实和 PNG，Python 校验后发布结果。每个 run 目录由以下文件组成：

- `result.md` 是精简默认摘要，带事件窗口关键帧链接和缺失/限制。
- `spatial.json` 存有效空间/视觉配置、参照、对象和空间观察，以及可获得的诊断投影。
- `run.json` 存请求、事件 timeline、effects、四视图/逐帧相机快照、窗口/帧索引、状态、限制和存储统计。
- `frames/` 存 UE 真实 RHI 采集的复合 PNG。图像没有实际采集成功时不以复制帧补齐。

`result.md` 是默认入口，细节按需从两个 JSON 读取。拒绝请求、缺失事实和不完整窗口按实际情况记录为 `failed`/`partial`，不得补造坐标、对象或图像。目录位于 `Docs/ArtWorkflow/SkillCaptures/<safe character>/<safe skill>/<run_id>/`。

## Runtime Flow

`export_skill_spatial.py` 标准化输入并在真实 `-game -d3d11` UE 子进程启动 Capture。UE 在实际 Game World 解析请求角色后完成 `identity_ready` 握手；Python 创建最终目录并回复 `output_directory_ready`。UE 订阅当前 World 中匹配 Runtime generation、RequestId 和 CastId 的运行观察，按事件窗口冻结采样帧、四视图相机元数据和空间投影，异步写入 PNG 并发送 facts。Python 校验事实、PNG 文件清单、事件/帧引用和字节统计，再调用 `skill_capture_projection.py` 生成两个 JSON 和 `result.md`。

请求仍通过正式 `SubmitSkillRequest()`。Capture 测试目标准备只服务请求中明确的测试意图，不授予临时技能、不绕过未授予技能的正式拒绝，也不改变 Cast、Notify、费用/冷却提交、目标查询、效果或清理生命周期。

## Current Behavior

- UE 空间观察记录投射物生成、目标选择、命中、效果和相关反馈对象可取得的实际位置、参照、视觉资源/尺寸/比例、事件身份和取值时刻。不存在的事实保持缺失，不用默认零值充当坐标。
- Capture 将玩家视角与 front/side/top 三个正交诊断视图合成为 1280×720 图像。`run.json` 为每帧记录相机变换、pane、坐标轴和正交尺度。诊断 pane 可显示轴向、100 cm 标尺及与该帧空间观察关联的对象位置标记；诊断投影记录对象屏幕坐标、同刻帧和视图。玩家 pane 不绘制诊断标记。
- 按用户已确认的画面约束，不显示角色中心、投射物发射点中心、对象连接线或 Actor 名称。AreaBurst 的实际目标空间观察标记可以保留。`spatial.json` 中的数值参照事实不依赖截图叠加标记存在。
- 同刻多个事件可归属同一窗口/帧；投影关联保留事件 ID、对象、帧和诊断视图。只有实际同刻可投影时才记入对应帧，越界或没有有效 PNG/事实则按校验结果说明。
- 状态 `complete` 表示协议和所记录输出完整，不代表技能视觉、策划或整体体验验收通过。

## Current Responsibilities And Evolution Boundaries

Python 默认修改入口是三个 CLI/协议模块与对应测试；UE 实际观察和相机渲染入口在 `Source/SkillLab/Private/SpatialExport/`。Skills/Presentation 继续拥有正式技能请求、变换、事件与表现对象生命周期。扩展事实时从生产调用点提供来源，再让 UE Capture 固定同刻数据，Python 投影和校验对应的序列化结果。文件契约以当前需求和真实产物为准，不把内部文件划分冻结为永久 API。

## Verification

从工作区根目录可运行上方 Python 定向测试。UE 当前自动化名为 `SkillLab.SpatialExport.CaptureFactsProjection`、`SkillLab.SpatialExport.ScenarioPreparation` 和 `SkillLab.SpatialExport.AnimationNotifyGeneration`；UE 5.8 Development 构建及 CaptureFactsProjection/ScenarioPreparation 的复现命令见 [TestAndVerification](TestAndVerification.md#空间数据导出工具)。

实现交接报告的最新 Review 运行记录为 AreaBurst `20261125T232809-83959165`、Fireball `20261125T232959-e2fbf397`，以及 ground `20261125T231506-179e4cef`、拒绝 `20261125T231542-256dc4b7` 和握手前缺失 Actor `20261125T231613-87ee36d3` 场景，摘要见 [HeadlessSkillActivation 实现摘要](../../ProgramWorkflow/SkillSystem/Batches/HeadlessSkillActivation/ImplementationSummary.md)。当前 checkout 的 Capture 输出树未包含这些 11 月 25 日目录，不能从这里直接复核其 PNG/JSON。当前可读取的较新 DX11 Fireball run 为 `20261126T040534-94fdd9df`，状态 `complete`，记录 9 个事件、1 条效果、3 个空间观察、release/impact 各 7/7 帧，目录 17 个文件、10,971,839 bytes；它使用当时有效配置的空间偏移 `[40,10,55] cm`。这只作为当前可访问的运行事实，不替代缺失的 AreaBurst 输出目录或规划验收。

## Current Limitations

- 当前 checkout 没有 11 月 25 日 AreaBurst/Fireball 最终 run 目录，仅有实现摘要中的运行记录；摘要所列其他缺失/拒绝运行也需从交接记录核对。
- 当前可访问的 11 月 26 日 run 未覆盖 AreaBurst 多目标截图。没有独立终态 Capture 证明正式 Cast 已受理但运行时未生成空间对象；`AreaEmpty`、请求拒绝和握手前失败都不能替代。
- DX11 同步 GPU readback 没有可用的 GPU execution timestamp。现有运行不构成其他 GPU、地图或负载下的性能承诺，也不等同于策划验收。

## Extension Directions

当 facts、图像或输出角色变化时，保持来源、对象/事件/帧关联和失败缺失语义一起更新，并同步定向自动化与本模块、测试验证文档。不要把工具侧测试准备扩展成 Runtime 专用准入或改写正式技能生命周期。
