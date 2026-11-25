# Capture 空间测量增量架构交接

## 范围与任务拆分

以 06 为唯一需求正文。新 run 由 `result.md`、`spatial.json`、`run.json` 和现有 `frames/` 组成。历史 run 留在原目录。正式技能请求、准入、准备、事件窗口、四视图及采集生命周期沿用现有实现。本文给出实现落点和验证入口。[06 Capture 空间测量与迭代阅读增量需求](../../../../Planning/SkillSystem/Batches/HeadlessSkillActivation/06-CaptureSpatialMeasurementEvidence.md)

建议由**同一实现单元**交付 UE 事实、诊断标记和 Python 发布。对象、事件和帧必须贯通两端，漏帧后还要一起收敛帧链接与投影引用。UE 观察和投影、Python 发布各有独立的代码边界和定向测试。如需并行，可先约定 facts 载荷、缺失语义及关联样例，并由同一负责人完成真实 run 联调。

## 已核对的运行链

- `tools/export_skill_spatial.py` 的 `run` 标准化请求后调用 `capture_session`，通过 `skill_capture_v1` 的 UTF-8 行消息启动 UE。UE 解析实际 Pawn 后发 `identity_ready`，Python 排他创建最终 run 目录并回 `output_directory_ready`。token、握手、目录所有权和总期限可直接复用。
- `USkillLabSpatialExportSubsystem` 的 `AdvanceSession` 订阅 Runtime、投射物、表现和 Notify，`SubmitRequest` 走既有正式请求入口。观察按 World、Runtime generation、RequestId 和 CastId 过滤。Capture 复用事件窗口、前帧环、微秒去重、四视图同步读回和异步 PNG 编码。窗口可在事件回调现场取锚帧，后续帧走既有采样。
- `Finish` 进入 `SendCaptureFacts`，先等待 PNG 队列、收敛窗口，再经单条 `facts` 回传结构数据。UE 拥有 PNG，Python 校验 facts 和物理 PNG 后独占发布 `spatial.json`、`run.json` 与摘要。`skill_capture_projection.py` 按 06 从校验后的 facts 投影两份 JSON 和精简摘要，`skill_capture_output.py` 保留进程、路径、期限、校验与发布生命周期。IPC 信封与落盘文件是两个边界，两端按同一载荷版本更新严格校验和失败兜底。

## 增量落点

### UE 事件事实与归因

- 在真实空间求值调用点随观察事件传回实际选用的参照。投射物经 `ExecuteDeclaredAction` 求值，在 `FinishSpawning` 后广播创建观察，现有观察只保留生成变换和身份。可让 `FSkillLabSpatialTransform::Resolve` 交出本次已求值的 `FSkillLabSpatialResolvedReference`，由调用点冻结参照身份、类型、世界变换和求值时刻。复用当前 `ResolveReference/Evaluate`，确保地面、Actor、Socket/Bone 等语义跟随实际分支。按 `Evaluate` 的语义复算参照局部偏移时使用逆旋转处理世界差值，参照缩放不参与该偏移求值。缺省放置和缺失参照各自记录实际来源或缺失。
- 投射物从已初始化实例读取实际对象原点、视觉组件变换或有依据的 bounds 中心、碰撞组件或半径。复用 `GetProjectileVisual`、`GetCollisionShape` 和 `Initialize` 时使用的有效参数。资源路径取实际组件，原始尺寸取资源 bounds 并标明依据。基础视觉比例、空间视觉比例、实际组合比例和视觉旋转分别归因。区分配置方向、对象轴/飞行方向以及视觉组件朝向。未配置、未取得和不适用要可辨。
- 地面或目标反馈的权威放置点在表现路由 `ShowSpatial`。复用 `FSkillLabFeedbackObservationBus` 的创建观察和现有归属过滤，给 Capture 增加有真实空间放置事实的记录。目前反馈创建广播早于 `SetSpatialMesh`，且 `RecordFeedbackObservation` 未把事实送入 Capture IPC。增量观察应覆盖实际资源赋值后的同次放置，保持表现初始化、跟随和清理语义。AreaBurst 的地面标记来自 `TargetSelected`，当前 IPC 事件映射缺少这一类型。应给实际放置事实提供可追溯的事件 ID，保留既有窗口调度。随后多个命中与效果各有目标身份。使用事件、对象和有证据的 TargetUnitId/Actor 路径、SubmissionKey 或 EffectInstanceId 关联。时间、Cast 或窗口可以共享。投射物去重需结合对象或生产身份区分生成与交付重复，效果去重也需区分同刻同目标的不同效果。坐标是否存在以来源证据判定，合法世界原点保留为实值。
- 空间事实投影/序列化已在 `SkillLabSpatialExportCaptureSpatial.cpp`，当前 476 行；`SkillLabSpatialExportCapture.cpp` 当前 691 行，负责 IPC、事件关联和 facts envelope。两个文件共享 subsystem 状态、事件 ID、窗口归属和清理。WorldTickEnd 先冻结该 tick 事件回调登记的 pending anchor，再推进常规采样，并在 AdvanceSession 后补收束同步产生的 pending anchor，以免无事件帧先占据锚点时间戳。

### UE 同帧诊断证据

- `CaptureCompositeFrame` 从提交的相机冻结逐帧 transform、投影和 pane 矩形，随帧进入 `run.json`。正交 pane 显示实际轴向和尺度标尺，空间事实投影使用相同相机数据保存 pane 像素、对象基准和越界状态。正面/侧面诊断相机分别沿角色水平轴和世界竖直轴对齐，地面参照投影位于脚部区域。玩家 pane 不绘制诊断标记。按当前用户收窄要求，不绘制角色中心、投射物发射点中心、连接线或 Actor 名称；Target/Effect 对象的空间事实仍逐事件保存，同一世界位置的叠加符号按位置去重。PNG worker 仍只处理冻结后的输入。
- 事件观测时刻、参照取值时刻和画面采样时刻分别可查。现有 union 和微秒去重允许多个真实事件共享一帧，首个事件可能已完成拍摄。只有同一画面状态确有对应数据时才记录精确同步。若只能关联邻帧，保留实际时间差和依据。同一时间戳但回调阶段不同且无法证明同状态时，披露限制。帧索引以成功落地及校验结果为准。

### Python 校验与发布

- 复用 `validate_facts`、`frame_inventory`、`empty_facts` 和 `publish` 所在流程。按 06 从校验后的事实生成两个 JSON 和精简摘要。事件、对象、帧交叉引用以同一 RunId 校验，PNG 缺失时一起核对摘要链接、窗口计数和投影帧索引，对无法链接的证据保留真实缺失说明。以实存 PNG 和三个文本收敛 storage，发布失败沿用现有失败入口。未握手时交付 CLI 失败原因，已获可信身份和目录但缺 facts 时用已知信息和限制发布。
- `resolve_test_policy` 当前会拒绝 `test_intent.intent`，而 UE facts 已预留该字段。实现时核对从调用端到摘要的来源。若沿用该字段接收调用者填写的文本，将它作为独立于有效测试策略、正式请求和场景准备的可选观察元数据。未提供的自然语言意图留空，目标类别用调用者确实提供的值。
- Python 输出投影已拆到 `skill_capture_projection.py`，输出契约由 `test_skill_capture_output.py` 与 `test_export_skill_spatial.py` 覆盖。定向套件验证成功输出、帧缺失、拒绝/缺 facts、空间事件/锚帧/视图关联及 storage 字节收敛。

## 实现首轮必读

先读 06、本文和[程序分层约定](../../../../ProjectContext/ProgramArchitectureContract.md)，再按改动位置直达以下符号。路径相对工作区根目录。

| 职责 | 首轮文件和符号 |
| --- | --- |
| 正式请求、观察入口与 IPC | `ue/SkillLab/Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportSubsystem.cpp` 的 `AdvanceSession`、`SubmitRequest`、`Finish`。同目录 `SkillLabSpatialExportObservations.cpp` 的 `RecordSkillEvent`、`RecordProjectile`、`RecordFeedbackObservation`，以及 `SkillLabSpatialExportCapture.cpp` 的握手、`RecordCaptureSkillEvent`、`RecordCaptureProjectile` 和 `SendCaptureFacts`。 |
| 权威空间与视觉来源 | `ue/SkillLab/Source/SkillLabSkills/Private/` 下的 `SkillLabSpatialTransform.cpp`、`SkillLabSkillBehaviorProduction.cpp` 和 `SkillLabFireballProjectile.cpp`，以及该模块 `Public/SkillLabSkillObservation.h`。地面/目标反馈直达 `ue/SkillLab/Source/SkillLabPresentation/Private/` 下的 `SkillLabSkillPresentationRouter.cpp` 和 `SkillLabSkillFeedbackActor.cpp`。Lua 声明与 JSON 配置按样例核对 `ue/SkillLab/Config/Skill_Fireball.lua`、`Skill_AreaBurst.lua` 和 `SkillDefinitions.json`。 |
| 帧、相机与诊断渲染 | `ue/SkillLab/Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportRendering.cpp` 的 `CaptureCompositeFrame`、`BuildCaptureViews`、`CaptureQueueCompositeFrame` 和 `DrainCaptureAsyncFrames`，同目录 `SkillLabSpatialExportCapture.cpp` 的 `CaptureEnsureWindow`，以及该模块 `Public/SkillLabSpatialExportSubsystem.h` 的环缓冲和异步结果结构。 |
| Python 发布与两端联调 | `tools/export_skill_spatial.py` 的 `normalize_request`、`resolve_test_policy` 和 `run` 的 Capture 分支，`tools/skill_capture_output.py` 的 `capture_session`、校验及发布函数，`tools/tests/test_skill_capture_output.py` 的模拟 UE facts 与进程桩。 |

## 验证入口与剩余核验

- 重建 `SkillLabEditor Win64 Development`。复用 `SkillLab.SpatialExport.CaptureFactsProjection`、`ScenarioPreparation` 验证参照换算、关联和窗口回归。运行 `python -m unittest tools.tests.test_skill_capture_output tools.tests.test_export_skill_spatial -v` 校验文件集合、摘要和代表项上限、PNG 丢失后的引用、真实零坐标、拒绝/无 facts 与 storage 字节。 [现有构建与 UE 自动化入口](../../../../ProjectContext/Modules/TestAndVerification.md#空间数据导出工具)
- 用实际 DX11 RHI 运行 `python tools/export_skill_spatial.py capture --request <请求绝对路径>`。使用 `tools/examples/spatial-capture-fireball-test-request.json` 检查生成位置可独立复算、比例/资源/碰撞依据各自成立，并逐 pane 对照释放锚图、投影点和标尺。使用 `spatial-capture-areaburst-test-request.json` 核验 Ground 标记和多个目标的归属，用 `spatial-capture-ground-request.json` 检查普通固定时长和无命中收束。再用拒绝及缺失场景检查无伪造事件或图片，并对照正常请求、命中、效果、窗口和寿命证据。玩家 pane 和标记可见性需要真实图像检查。
- UE 5.8 Win64 Development 构建、`CaptureFactsProjection` 与 `ScenarioPreparation` 自动化，以及 Python 66 项定向测试均已通过。真实 DX11 AreaBurst `20261125T232809-83959165` 和 Fireball `20261125T232959-e2fbf397` 已验证目标投影、事件/帧/视图关联和最终诊断相机；ground `20261125T231506-179e4cef` 记录真实 `AreaEmpty`，拒绝请求 `20261125T231542-256dc4b7` 与握手前缺失 Actor `20261125T231613-87ee36d3` 未生成伪造坐标或帧。运行明细、路径和日志见 `ImplementationSummary.md`。仍缺“正式 Cast 已受理但运行时未生成空间对象”的独立终态 Capture；普通 ground 的 `AreaEmpty`、拒绝和握手前失败不能替代该样本。
