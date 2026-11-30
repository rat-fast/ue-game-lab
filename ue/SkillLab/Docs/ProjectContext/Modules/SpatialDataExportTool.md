# SpatialDataExportTool 空间数据导出工具

## Module Responsibility

工作区 Python CLI 驱动 SkillLab 实际游戏 World 的查询或技能 Capture。UE 的 `USkillLabSpatialExportSubsystem` 读取运行中的角色、技能、空间对象和事件，并采集四视图 PNG；Python 管请求协议、UE 进程、输出目录、facts 校验和最终文件发布。工具观察技能生产路径，不替换技能门控、空间求值、效果结算或表现生命周期。

## Code And Assets

- CLI 入口：`tools/export_skill_spatial.py`。Capture IPC 生命周期、facts 校验、PNG 清点和发布：`tools/skill_capture_output.py`。已校验 facts 到 `spatial.json`、`run.json` 及精简 `result.md` 的投影：`tools/skill_capture_projection.py`。
- Python 定向测试：`tools/tests/test_export_skill_spatial.py`、`tools/tests/test_skill_capture_output.py`。Capture 请求样例位于 `tools/examples/spatial-capture-*.json`。
- UE 宿主位于 `Source/SkillLab/Public/SkillLabSpatialExportSubsystem.h` 与 `Source/SkillLab/Private/SpatialExport/`。`SkillLabSpatialExportSubsystem.cpp` 管会话、请求和测试场景准备。`SkillLabSpatialExportCapture.cpp` 管 Capture IPC、窗口、事件归属及 facts envelope。`SkillLabSpatialExportCaptureSpatial.cpp` 管事件空间观察。`SkillLabSpatialExportCaptureFrames.cpp` 管帧时刻快照、关联与空间投影。`SkillLabSpatialExportRendering.cpp` 冻结四视图相机，渲染窗格并采集图像。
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

Capture 的 `--request`、`--project` 和 JSON `project_path` 支持从启动工作目录解析相对路径。路径、请求编码、JSON 格式和字段错误会在启动 UE 前返回 UTF-8 诊断。带 `test_intent` 的请求可省略静态 `target` 和 `duration_seconds`。

Capture 使用 `skill_capture_v1` 行协议。UE 发送身份后，Python 排他创建最终目录并应答。UE 发送事实并写入 PNG，Python 校验后发布以下产物。

- `result.md` 是精简默认摘要，带事件窗口关键帧链接和缺失/限制。
- `spatial.json` 存有效空间/视觉配置、对象和参照的事件时刻与 PNG 帧时刻事实，以及可获得的诊断投影。
- `run.json` 存请求、事件 timeline、effects、四视图公共定义与逐帧相机覆盖、窗口/帧索引、状态、限制和存储统计。
- `frames/` 存 UE 真实 RHI 采集的复合 PNG。图像没有实际采集成功时不以复制帧补齐。

`result.md` 是默认入口，细节按需从两个 JSON 读取。拒绝请求、缺失事实和不完整窗口按实际情况记录为 `failed`/`partial`，不得补造坐标、对象或图像。目录位于 `Docs/ArtWorkflow/SkillCaptures/<safe character>/<safe skill>/<run_id>/`。

## Runtime Flow

`export_skill_spatial.py` 标准化输入并在真实 `-game -d3d11` UE 子进程启动 Capture。UE 在实际 Game World 解析请求角色后完成 `identity_ready` 握手；Python 创建最终目录并回复 `output_directory_ready`。UE 订阅当前 World 中匹配 Runtime generation、RequestId 和 CastId 的运行观察，按事件窗口冻结采样帧、四视图相机元数据和空间投影，异步写入 PNG 并发送 facts。Python 校验事实、PNG 文件清单、事件/帧引用和字节统计，再调用 `skill_capture_projection.py` 生成两个 JSON 和 `result.md`。

请求仍通过正式 `SubmitSkillRequest()`。Capture 测试目标准备只服务请求中明确的测试意图，不授予临时技能、不绕过未授予技能的正式拒绝，也不改变 Cast、Notify、费用/冷却提交、目标查询、效果或清理生命周期。

## Current Behavior

- UE 空间观察记录投射物生成、目标选择、命中、效果和相关反馈对象可取得的实际位置、参照、视觉资源/尺寸/比例、事件身份和取值时刻。不存在的事实保持缺失，不用默认零值充当坐标。
- Capture 在 Game Thread 提交 Scene Capture 前读取空间状态，按成功写盘的 PNG 帧编号和 World 模拟时刻关联。锚点及同窗口相邻帧可读取当时的对象、参照和组件。目标观察绑定实际 Actor，并保留运行时 UnitId、可用的视觉组件和胶囊尺寸。
- Capture 将玩家视角与 front/side/top 三个正交诊断视图合成为 1280×720 图像。请求 `views` 可在 `game` 视图之外为各诊断视图提供 `type: "diagnostic"`、可选的 `center_cm` 和 `orthographic_width_cm`。中心与宽度分别默认为施法者原点和 800 cm。使用 `run.json` 的公共视图定义、相机基准值和帧覆盖值可还原相机变换、窗格、坐标轴和正交尺度。
- 诊断窗格保留标题、轴向和标尺。默认宽度使用 100 cm 标尺，窄视野可使用较短刻度。对象和参照的屏幕坐标仅写入 `spatial.json`，其中保留落在窗格外的投影值。PNG 不叠加角色中心、对象或参照标记及连线。
- 同刻多个事件可归属同一窗口/帧；投影关联保留事件 ID、对象、帧和诊断视图。只有实际同刻可投影时才记入对应帧，越界或没有有效 PNG/事实则按校验结果说明。
- 状态 `complete` 表示协议和所记录输出完整，不代表技能视觉、策划或整体体验验收通过。

## Current Responsibilities And Evolution Boundaries

Python 默认修改入口是三个 CLI/协议模块与对应测试；UE 实际观察和相机渲染入口在 `Source/SkillLab/Private/SpatialExport/`。Skills/Presentation 继续拥有正式技能请求、变换、事件与表现对象生命周期。扩展事实时从生产调用点提供来源，再让 UE Capture 固定同刻数据，Python 投影和校验对应的序列化结果。文件契约以当前需求和真实产物为准，不把内部文件划分冻结为永久 API。

## Verification

从工作区根目录可运行上方 Python 定向测试。UE 当前 Capture 自动化包括 `SkillLab.SpatialExport.CaptureFactsProjection`、`SkillLab.SpatialExport.ScenarioPreparation`、`SkillLab.SpatialExport.AnimationNotifyGeneration` 和 `SkillLab.Presentation.SpatialLifecycle`。Batch03 构建、四项 NullRHI 自动化、Python 执行计数与 DX11 运行证据见 [TestAndVerification](TestAndVerification.md#空间数据导出工具) 和[批次交付](../../ProgramWorkflow/SkillSystem/Batches/Batch03-CaptureSpatialIteration/Delivery.md)。

旧协议演进记录见 [HeadlessSkillActivation 实现摘要](../../ProgramWorkflow/SkillSystem/Batches/HeadlessSkillActivation/ImplementationSummary.md)。

## Current Limitations

- 已有对象的前置快照限于 Capture 在取像时已知的候选。无法读取的对象、组件或参照按各自缺失状态记录。当前帧级 bone/socket 参照记录为 `unavailable`。
- DX11 同步 GPU readback 使用 World 模拟时刻。独立 GPU execution timestamp、其他 GPU、地图和负载尚无对应证据。

## Extension Directions

当 facts、图像或输出角色变化时，保持来源、对象/事件/帧关联和失败缺失语义一起更新，并同步定向自动化与本模块、测试验证文档。不要把工具侧测试准备扩展成 Runtime 专用准入或改写正式技能生命周期。
