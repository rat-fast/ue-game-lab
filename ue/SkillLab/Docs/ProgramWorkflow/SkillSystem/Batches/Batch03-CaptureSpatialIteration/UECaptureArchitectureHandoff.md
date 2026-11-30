# UE 帧时刻空间采样与诊断相机

本任务在既有 Capture IPC 会话中采集用于 PNG 核对的对象和参照状态，并让三个诊断相机分别消费可选取景值。需求 §3–4、§5.1/§5.3 和 §8 给出行为与验收，§9 给出本次事实核查项。 [增量需求](../../../../Planning/SkillSystem/Batches/Batch03-CaptureSpatialIteration/01-CaptureToolIncrement.md) · [可观察事实基线](../../../../Baseline/SkillSystem/06-FeedbackAndObservability.md) · [表现空间基线 §空间配置的当前承诺](../../../../Baseline/CharacterPresentation/02-SkillActionPresentation.md#空间配置的当前承诺)

## 运行链与时钟

- `AdvanceSession` 在同一 World 的 `OnWorldTickEnd` 推进会话。握手完成后由现有流程准备测试场景、注册 Runtime/投射物/反馈/动画观察并经 `SubmitSkillRequest()` 发起正式请求。运行观察沿 World、Runtime generation、RequestId、CastId 过滤，事件链另有 Submission、目标和效果身份。 [会话和正式请求](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportSubsystem.cpp#L121) · [观察入口](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportObservations.cpp)
- 事件回调记录事实并由 `CaptureEnsureWindow` 建立或合并 ±0.1 s 窗口，同刻事件可共享锚点帧。Tick 末尾 `FlushCapturePendingAnchors` 渲染锚点，`CaptureSample` 维护最多 8 项前置像素/时刻/相机环，`CaptureScheduleFrames` 在窗口内按现有节奏采样。环缓存可后续被窗口追认，窗口合并会重映射已排队帧及已写帧的归属。当前前置环在首个命中、效果或指定终态事实后停止补充。 [窗口与锚点](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportCapture.cpp#L237) · [采样入口](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportSampling.cpp#L22)
- `CaptureCompositeFrame` 在 Game Thread 提交四个 `CaptureScene`，刷新渲染命令、同步 `ReadPixels` 并合成像素。已安装的 UE 5.8 源码中，`SceneCaptureComponent.cpp` 的 `USceneCaptureComponent2D::CaptureScene` 会先提交 World 的 end-of-frame 更新，再执行该 Scene Capture。四个调用与读回之间没有额外 World 推进。之后 `CaptureQueueCompositeFrame` 预留文件序号并在线程池编码/写盘，`DrainCaptureAsyncFrames` 按序号提交成功帧。PNG 的模拟时刻属于像素采集，编码和写盘耗时是墙钟。 [采集及异步发布](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportRendering.cpp#L212)
- **§9 判断**。同一 World 模拟状态可在 Game Thread 读取对象并绑定同批同步读回的像素，安排在提交采集附近并核对采样前后 World 时间。当前 `CaptureCompositeFrame` 有读取实际 World 时间到 `CaptureLastCompositeWorldTime`，但帧索引仍来自传入的 `TimeFromRequest`。锚点直接传排队时的事件时间，前置环在请求前还使用墙钟推得的占位相对时间。保留现有窗口调度键，另取实际 PNG 的 World 模拟时刻和对象实测时刻。两者一致时用同一 frame_id 和模拟时刻发布，存在实际差异时发布双时刻、差值及近似限制。同步读回支持关联 World 状态，当前 DX11 路径无 GPU 执行时间戳。 [现有帧时间来源](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportRendering.cpp#L476) · [锚点调用](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportCapture.cpp#L365)

## 空间对象与采样落点

- 保留现有事件时刻证据。投射物复用 `FSkillLabProjectileObservation` 中生产路径取得的生成变换、参照语义、组件数据以及移除通知。帧时刻用存活对象及 `GetProjectileVisual`、`GetCollisionShape` 重读。表现代理复用反馈总线、绑定名及现有静态网格读取。目标沿实际事件的 TargetActor/TargetUnitId 和现有准备目标定位。读取组件时分别记录 Actor 原点、视觉组件世界变换与局部 bounds 中心、碰撞组件变换和实测尺寸。 [投射物观察](../../../../../Source/SkillLabSkills/Public/SkillLabSkillObservation.h) · [投射物组件接口](../../../../../Source/SkillLabSkills/Public/SkillLabFireballProjectile.h) · [事件空间证据](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportCaptureSpatial.cpp)
- 帧采样沿事件实际使用的参照身份与选择规则。优先复用 `FSkillLabSpatialTransform::ResolveReference`、既有 active definition 和 Actor/组件读接口。保留同一配置快照下的参照选择所需上下文。Actor 根节点、真实 bone/socket、权威地面点及 legacy aim point 各按来源取证。投射物观察目前只保留部分参照身份和变换，必须核对能否重新读到同一个组件及 bone/socket，解析不到时按实际缺失上报。权威地面点可作为固定参照，地面点自身的 Actor/视觉/碰撞基准按适用性标注。 [空间参照接口](../../../../../Source/SkillLabSkills/Public/SkillLabSpatialTransform.h) · [投射物生产参照](../../../../../Source/SkillLabSkills/Private/SkillLabSkillBehaviorProduction.cpp#L97)
- 建议将轻量、值类型快照挂在现有像素环与当帧采集路径上。锚点产生前，只采集可从当前 Capture 已知上下文取得的候选，例如施法者、目标、Related、已准备目标及已有弱引用的对象和参照。锚点产生后按实际身份挑出窗口内紧邻的已采像素帧，不回读当前变换补写旧帧。用生成、移除等观察区分已知生命周期与 `unavailable`，窗边缺帧用 `not_sampled`。遇到前置帧未观测到随后才确定的目标或参照，应保留缺失事实。不同事件可映射同一帧，且同一对象可以同时是多个事件的对象或参照。
- 用逻辑采样记录扣住像素、时间与对象事实。前置样本在窗口认领后才拿到现有文件序号，只有 PNG 确认写入时才可对外建立有效 frame_id。按最终窗口及实际发布帧确定事件锚点和两侧邻帧，涵盖同刻多事件、窗口合并和失败写盘。现有事件投影在队列成功时提前写入空间观察，且旧校验要求投影事件出现在帧的 `event_ids`。相邻帧通常没有这个事件标签，应通过实际样本关联表达。 [队列和落盘](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportRendering.cpp#L476) · [窗口最终化](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportCapture.cpp#L434)
- 多目标证据有一处需要先修正的 Capture 归属缺口。`RecordFeedbackObservation` 的后到反馈补接按类型、请求和 Cast 取首个事件，`RecordCaptureSkillEvent` 的反向补接也主要按请求、Cast 和类型找反馈。两边都须按现有目标、Submission/效果实例和事件时刻等可用权威身份核对，歧义时报告缺失。同刻不同目标的反馈、命中与效果分别归属。投射物生成当前按请求、Cast 和近同时去重，扩展采集时若实际出现多个对象，也要保留对象身份。 [反馈补接](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportObservations.cpp#L179) · [事件补接](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportCapture.cpp#L552)

## 诊断视图现状与落点

默认中心为每个采样点的施法者 Actor 原点 `O`，`F` 与 `R` 为当帧 Actor 的 Forward 和 Right。下表窗格为复合图左上角起算的 `[x,y,w,h]`。现有复合分辨率 1280×720，默认诊断比例 640/800 = 0.8 px/cm。源码与现存 Fireball run `20261126T040534-94fdd9df` 的首帧相机记录吻合。顶视朝向按现有向量求转角，保留原有轴标签及其画面方向。 [相机默认与快照](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportRendering.cpp#L156)

| 视图 | 默认相机位置与朝向 | 投影、宽度 | 轴定义 | 窗格 |
| --- | --- | --- | --- | --- |
| player | PlayerCameraManager 缓存的位置、转角和 FOV | 透视 | 无诊断轴 | [0,0,640,360] |
| front | `O − F × 700 cm`，Yaw 为角色 Yaw | 正交，800 cm | 角色 Right / World Up | [640,0,640,360] |
| side | `O + R × 700 cm`，Yaw 为角色 Yaw − 90° | 正交，800 cm | 角色 Forward / World Up | [0,360,640,360] |
| top | `O + WorldUp × 900 cm`，朝 `O` | 正交，800 cm | 角色 Right / Forward | [640,360,640,360] |

在 `LoadCaptureIPCRequest` 接收经 Python 校验的每视图可选值，由 `CaptureCompositeFrame` 为诊断 pane 解析最终中心和宽度。单填任一项时另一项独立回退。相机渲染、结构化投影和已存在的诊断比例标尺共用同一生效相机及窗格数据。移除 Capture IPC 上的空间对象/参照绘制，保留既有纯视图标题及诊断轴/尺度语义并核对窄宽度下的标尺。画面外投影保存真实坐标与越界状态，空间投影读取同帧对象快照。默认中心、朝向及玩家机位可能逐帧变化，将 UE 的实际相机条件交给 Python 处理公共定义和帧级变化。旧 `CaptureViews` 的输入、画面和出图路径属于另一条采集链。 [IPC 请求](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportCapture.cpp#L133) · [复合与投影](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportRendering.cpp#L212)

## 跟随场景与验证

- **§9 候选已定位**。NavTest 中用既有 `Skill_BurningBuff` 和 `test_intent.target_category=unit`、单敌对目标请求。当前 Lua 的 `tempSpatialBuffMarker` 在 `BuffApplied` 绑定 Target，使用 `Follow / FollowRotation`，JSON 提供代理资源和参数。Router 以效果实例跟踪代理，`ASkillLabSkillFeedbackActor::Tick` 更新 Actor 变换。Capture 已监听实际反馈创建/移除且能读取命名代理、目标身份、Actor/网格变换并用现有解析器读目标根变换。当前 checkout 只有 Fireball Capture 产物可直接核对，尚无跟随对象 Capture 证据。准备的普通 unit 目标可能静止，优先在既有运行场景让同一合法目标实际移动或转向，静止三帧仅证明可读与关联，无法核验随参照变化。若无法取得可观察变化，交付具体未覆盖原因。 [Lua 声明](../../../../../Config/Skill_BurningBuff.lua) · [跟随 Tick](../../../../../Source/SkillLabPresentation/Private/SkillLabSkillFeedbackActor.cpp#L206) · [表现路由](../../../../../Source/SkillLabPresentation/Private/SkillLabSkillPresentationRouter.cpp)
- 局部验证复用 `SkillLab.SpatialExport.CaptureFactsProjection` 与 `SkillLab.SpatialExport.ScenarioPreparation`，覆盖事件/帧分离、跨窗口和同刻多目标关联，以及相机默认/覆盖与投影数值。同步像素、默认画面和实际对象生命周期需要真实 DX11 Capture 复核。 [现有构建与自动化入口](../../../../ProjectContext/Modules/TestAndVerification.md#空间数据导出工具)

## 首轮阅读与文件边界

- 先看本交接所链的 `CaptureSample`、`CaptureCompositeFrame`、`CaptureEnsureWindow`、`FlushCapturePendingAnchors` 和子系统头部中 Capture 环、队列及窗口状态。接着按对象读 `CaptureSpatial.cpp` 对应记录函数和 `Observations.cpp` 的登记入口。 `Subsystem.cpp` 只查 `OnWorldTickEnd`、订阅、正式提交与结束调用，直接依赖按需定位。 [子系统声明](../../../../../Source/SkillLab/Public/SkillLabSpatialExportSubsystem.h) · [空间导出模块](../../../../ProjectContext/Modules/SpatialDataExportTool.md)
- `Rendering.cpp` 约 592 行，建议把 Capture IPC 的相机生效和投影计算与复合读回/异步 PNG 分成可独立阅读的私有单元，legacy `CaptureViews` 保留原入口。`CaptureSpatial.cpp` 约 486 行，新增帧采集及事件到帧关联宜放在同一子系统的独立私有实现单元，复用现有事件身份和变换读取。`Capture.cpp` 约 709 行，若本次窗口差异明显增长，优先按窗口/排队方法拆分同一类型。共享 World 生命周期、窗口归属、帧序号、弱引用及资源所有权仍集中于子系统，后台只处理当次已冻结的数据。`Subsystem.cpp` 约 949 行，新增逻辑分别放入现有 Capture 专项入口，避免把改动扩展到会话和场景准备。
