# HeadlessSkillActivation UE 实现摘要

## 06 Capture 增量实现与验证

唯一当前需求为 [06 Capture 空间测量与迭代阅读增量需求](../../../../Planning/SkillSystem/Batches/HeadlessSkillActivation/06-CaptureSpatialMeasurementEvidence.md)，实现落点依据[当前输出架构交接](CaptureOutputArchitectureHandoff.md)。现有请求、测试准备、事件窗口、四视图、技能执行和 Capture 生命周期继续沿用原路径。此前超出 06 的 `bHasRange`/`bHasRadius` 和 Capture 专用准入、准备、清理 Runtime API 已从当前源码移除，正式 Capture 仍走 `SubmitSkillRequest()`；没有 `SkillLabCaptureAdmissionTests.cpp`。

空间事实采集/序列化落在 `SkillLabSpatialExportCaptureSpatial.cpp`，Capture IPC、事件关联和 facts envelope 落在 `SkillLabSpatialExportCapture.cpp`，分别为 476 行和 691 行。WorldTickEnd 在常规采样前先冻结事件回调登记的同刻锚帧，再推进会话并收束同步触发的锚点，避免无事件帧先占用时间戳。投影数据仍按事件逐项保存；同一对象同一位置的 Hit/EffectApplied 截图符号按位置去重。玩家视角没有诊断覆盖，未绘制角色中心、投射物发射点中心、对象连线或 Actor 名称。正面/侧面正交诊断相机分别沿角色水平轴和世界竖直轴对齐，使地面参照投影保留在脚部区域。

UE 5.8 `SkillLabEditor Win64 Development` 构建日志为 [`HeadlessSkillActivationFinalBuild.log`](../../../../../Saved/Logs/HeadlessSkillActivationFinalBuild.log)。`SkillLab.SpatialExport.CaptureFactsProjection` 与 `ScenarioPreparation` 均 Success，日志为 [`HeadlessSkillActivationFinalTests.log`](../../../../../Saved/Logs/HeadlessSkillActivationFinalTests.log)。`python -m unittest tools.tests.test_skill_capture_output tools.tests.test_export_skill_spatial -v` 为 66/66。

| DX11 Capture | 结果与证据 |
| --- | --- |
| AreaBurst 多目标，最终 RunId `20261125T232809-83959165` | [`run`](../../../../../Docs/ArtWorkflow/SkillCaptures/Game_SkillLab_BP_SkillLabCharacter_BP_SkillLabCh-502772f75d73e2bb/Skill_AreaBurst/20261125T232809-83959165/run.json) 与 [`spatial`](../../../../../Docs/ArtWorkflow/SkillCaptures/Game_SkillLab_BP_SkillLabCharacter_BP_SkillLabCh-502772f75d73e2bb/Skill_AreaBurst/20261125T232809-83959165/spatial.json)。3 个 Hit、3 个效果、7/7 帧。目标 60255、60281、60307 各有 Hit/EffectApplied 空间事实，每条投影关联各自事件 ID、共同同刻 `frame-0004` 及 front/side/top。最终相机对齐版本已检查帧图。
| Fireball，最终 RunId `20261125T232959-e2fbf397` | [`run`](../../../../../Docs/ArtWorkflow/SkillCaptures/Game_SkillLab_BP_SkillLabCharacter_BP_SkillLabCh-502772f75d73e2bb/Skill_Fireball/20261125T232959-e2fbf397/run.json) 与 [`spatial`](../../../../../Docs/ArtWorkflow/SkillCaptures/Game_SkillLab_BP_SkillLabCharacter_BP_SkillLabCh-502772f75d73e2bb/Skill_Fireball/20261125T232959-e2fbf397/spatial.json)。成功生成、命中和 40 点效果，释放/命中窗口均 7/7。对象相对 Actor 根参照为 `[80,0,70] cm`，可按记录复算；视觉资源、比例和碰撞半径分别有来源。最终锚帧已检查，没有角色中心、发射点中心、连线或 Actor 名称覆盖。
| 普通 ground，RunId `20261125T231506-179e4cef` | [`run`](../../../../../Docs/ArtWorkflow/SkillCaptures/Game_SkillLab_BP_SkillLabCharacter_BP_SkillLabCh-502772f75d73e2bb/Skill_AreaBurst/20261125T231506-179e4cef/run.json)。实际 `AreaEmpty`，无效果，submission/failure 窗口各 7/7，状态 partial；未伪造目标坐标。 |
| 请求拒绝，RunId `20261125T231542-256dc4b7` | [`run`](../../../../../Docs/ArtWorkflow/SkillCaptures/Game_SkillLab_BP_SkillLabCharacter_BP_SkillLabCh-502772f75d73e2bb/Skill_NotInCatalog/20261125T231542-256dc4b7/run.json)。`Skill_NotInCatalog` failed，0 帧、0 事件和 0 效果，仅保留摘要与 JSON。 |
| 缺失目标，RunId `20261125T231613-87ee36d3` | 身份握手前因 actor path 不存在失败，`output_dir=null`，没有生成 Capture 目录、帧、坐标或事件。 |
| AreaBurst 时序回归试跑，RunId `20261125T230530-ceb049eb` | [`run`](../../../../../Docs/ArtWorkflow/SkillCaptures/Game_SkillLab_BP_SkillLabCharacter_BP_SkillLabCh-502772f75d73e2bb/Skill_AreaBurst/20261125T230530-ceb049eb/run.json)。修复前同刻无事件帧先占时间戳，facts 校验拒绝投影关联并发布 failed。中间迭代 `20261125T230910-a4645618`、`20261125T231300-759dfe6e`、`20261125T231413-85ba3dac` 均被最终相机版本的 `232809` AreaBurst 和 `232959` Fireball 取代，仍保留各自原目录。 |

`CaptureFactsProjection` 与 `ScenarioPreparation` 自动化日志不包含构建输出，构建与测试分文件保存。失败/缺失路径均保留真实限制，不将 Capture 状态解释为技能或视觉质量通过。

本轮尚未取得“正式 Cast 已受理、但运行时没有生成空间对象”的独立终态 Capture。普通 ground 请求真实运行至 `AreaEmpty`，请求拒绝与握手前缺失 Actor 也分别覆盖；它们不能代替上述已受理 Cast 终态样本。

## 历史修改文件

- `Source/SkillLab/Public/SkillLabSpatialExportSubsystem.h`
- `Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportSubsystem.cpp`
- `Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportConfiguration.cpp`
- `Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportObservations.cpp`
- `Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportSampling.cpp`
- `Source/SkillLabSkills/Public/SkillLabSkillTypes.h`
- `Source/SkillLabSkills/Private/SkillLabSkillEntryParsing.cpp`
- `Source/SkillLabSkills/Public/SkillLabSkillRuntimeComponent.h`
- `Source/SkillLabSkills/Private/SkillLabSkillRuntimeRequests.cpp`
- `Source/SkillLabSkills/Private/SkillLabSkillRuntimeExecution.cpp`
- `Source/SkillLabSkills/Public/SkillLabSkillLoadout.h` 与 `Private/SkillLabSkillLoadout.cpp`
- `Source/SkillLabSkills/Private/SkillLabSkillRuntimeComponent.cpp`
- `Source/SkillLabSkills/Public/SkillLabTargetingService.h` 与 `Private/SkillLabTargetingService.cpp`
- `Source/SkillLabSkills/Public/SkillLabCastExecution.h`
- `Source/SkillLabSkills/Public/SkillLabUnconfirmedSubmissions.h` 与 `Private/SkillLabUnconfirmedSubmissions.cpp`
- 新增 `SkillLabSpatialExportScenarioPreparationTests.cpp`
- 新增 `Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportCapture.cpp`、`SkillLabSpatialExportCaptureSpatial.cpp`
- `tools/export_skill_spatial.py` 与对应 Python 测试
- 本批程序入口与架构交接同步更新

## 历史验证结果（旧 Capture 输出）

以下运行来自 2026-11-22 及更早的历史实现和 `capture.json` 输出契约，仅作为旧 Run 的事实留存，不代表 06 的当前输出或当前 Runtime 准入实现。

最新 RHI 实测：Fireball `20261122T081259-5a885756` 为 partial，release 5/7、impact 6/7（25.38/27.10 fps），11 张 PNG 的 SHA-256 均不同，四视图标签和布局可见，物理目录/JSON storage 一致：13 个文件、8,632,650 bytes。Hit/Effect 的目标 60255 均为 `[868,-92,89.5]`；活动定义空间偏移 `spatial_tempSpatialProjectile_offset_cm=[80,0,70]`。AreaBurst 最新 `20261122T081708-caa26124` 保留 3 个 target_hit、3 条 effects、一个 union window；目标 60255/60281/60307 的 World 位置分别为 `[883,-92,89.5]`、`[620.5,59.5544,89.5]`、`[620.5,-243.5545,89.5]`，Hit/Effect 位置成对一致，窗口 6/7，六张 PNG 哈希均不同，storage 8 files/4,797,063 bytes。普通 Mend 最新 `20261122T081749-590bd0a7` 的 Capture IPC observation 时长为 2.9695 秒，对照输入固定 duration 3 秒，按时收束但窗口 2/7、status partial。旧 `070451` run 早于 observation bounds 修复，不作新代码回归证据。早期 `065907` 14 张哈希相同的缓存 PNG 保留为失败试跑，不作为逐时刻证据。

实际工程 UE 5.8 `SkillLabEditor Win64 Development` 构建 Succeeded。`SkillLab.SpatialExport.CaptureFactsProjection` 和 `ScenarioPreparation` 定向自动化 Success；Python `python -m unittest tools.tests.test_export_skill_spatial -v` 为 39/39，`git diff --check` 通过。新 Capture facts 自动化覆盖两个不同非原点目标 Actor 的位置解析、同目标 Hit/Effect 坐标一致、无 Actor 的默认零位置不当作事实，以及活动技能定义空间偏移值的 schema 投影。

| 真实 CLI/RHI 场景 | 证据目录 | 结果 |
| --- | --- | --- |
| Fireball unit，默认 80% 射程 | `ue/SkillLab/Saved/SpatialExports/20261121T170442-80355273/` | 目标 960 cm，真实投射物、Notify、提交、Hit、EffectApplied 40 点与 Completed；10 秒 post-cast，manifest/receipt complete，96 个样本与帧图。 |
| Fireball 显式超距 | `ue/SkillLab/Saved/SpatialExports/20261121T182455-6ed46ef4/` | 最终二进制下目标 1300 cm、定义 Range 1200 cm；仅记录本请求 `target_range` 放宽。真实效果 40 点，提交后 `cost_committed=true`、能量 90、冷却剩余 1 秒；post-cast 10 秒，manifest/receipt complete。 |
| AreaBurst ground，三目标 | `ue/SkillLab/Saved/SpatialExports/20261121T180238-452b0a06/` | 落点前方 800 cm，记录显式布局半径 175 cm，三个 Enemy 目标均派生 TeamId=2；三组 Hit/EffectApplied，各 25 点；post-cast 10 秒，manifest/receipt complete，100 个样本与帧图。 |
| 普通 ground capture 回归 | `ue/SkillLab/Saved/SpatialExports/20261121T181122-a2c45575/` | 最终二进制下非测试请求仍按 `duration_seconds=2` 固定窗口结束，manifest/receipt complete。 |
| WaitingWorld 预算收束 | `ue/SkillLab/Saved/SpatialExports/20261121T175049-f26fddc9/` | 12 秒总预算下，UE 在累计 9.84 秒等待 World BeginPlay 时写 `complete=false` receipt，`failure_phase=waiting_for_world`；Python manifest failed，UE 退出码 0。 |
| Cast 未终态预算收束 | `ue/SkillLab/Saved/SpatialExports/20261121T175218-2e465cc2/` | 请求已受理且 Cast Started，截止时无 Completed/Cancelled；receipt `complete=false`、`failure_phase=capture_sampling`，manifest partial，7 个样本与帧图。 |
| post-cast 预算不足 | `ue/SkillLab/Saved/SpatialExports/20261121T174846-9a0ac536/` | Cast 已 Completed，但不足以完成 10 秒观察；receipt `complete=false`、`failure_phase=post_cast_observation`，manifest partial，12 个末尾样本与帧图。 |

历史正向 run 的技能执行经过当时实现的场景准备和正式请求路径。其 RunId 不构成当前 06 验证，也不能用来描述当前源码仍含 Capture 专用准入或 Runtime 条件准备 API。

首次在 `/Game/SkillLab/L_SkillLab_NavTest` 运行 Fireball 时，正式投射物撞上 `StaticMeshActor_7`，产生真实 Blocked 命中但没有效果。此运行保留于 `ue/SkillLab/Saved/SpatialExports/20261121T164000-8e3336c2/`，说明采集状态 complete 不代表技能效果成功；障碍未被关闭。成功验收改用 Test_Box。

## 30 fps 候选实验

2026-11-22 按 `CaptureOutputArchitectureHandoff.md` 的 A/B/C 矩阵，在相同 UE 5.8 Win64 Development、`-game -d3d11`、`/Game/SkillLab/L_SkillLab_NavTest`、1280×720 四视图和请求样例下复测。`SKILLLAB_CAPTURE_EXPERIMENT` 只给 Capture 子进程追加私有实验参数，不改变 Python IPC 或项目配置。A/B 各有三次 Fireball；C fixed 1/30 的不 paced、有 paced 两组分开记录。最初仅设置 `bUseFixedFrameRate` 的 `C-paced` 试跑实际上仍约 4 ms/tick，不能算 paced；修正后在 Capture-only WorldTickEnd 回调完成正常 tick/采样后 sleep 到 1/30 墙钟间隔，不手动 tick 或重入 World。

| 候选 | Fireball 重复结果 | World tick/采样结论 |
| --- | --- | --- |
| A：可变 dt + 墙钟门控 | `093925-aaf4725b` 5/7+6/7；`093954-5ea03d41` 5/7+6/7；`094021-850ee963` 5/7+5/7，全部 partial | tick start interval p50 4.02–4.37 ms、p95 5.33–5.84 ms；actual World dt p50约4.10–4.46 ms。锚点驱动的 30 Hz 窗口错过端点，非稳定 30 Hz World step。 |
| B：可变 dt + World-time 调度 | `094049-d87b6924` 5/7+6/7；`094115-affe09ca` 6/7+7/7；`094143-94095acc` 6/7+7/7，全部 partial | tick start interval p50 4.36–4.42 ms、p95 5.78–5.97 ms；有 run 记录 1 个 missed sim step。去掉墙钟门控改善部分窗口，但 variable dt 仍错过精确端点/栅格。 |
| C：fixed 1/30，无 pacing | `20261122T091749-ca7dfbf2`、`091814-a9a1495b`、`091840-601c619c` 均 14/14，release/impact 各 7/7、30 fps、栅格误差 0；各自总目录 16 files，10,982,547 / 10,991,364 / 10,982,658 bytes | sim dt 每步 `0.033333335` 秒，但 tick start interval p50约4.3 ms，墙钟运行快于模拟时间；10 秒 post-cast 墙钟窗口对应约74.3–74.7秒模拟推进，不适合作为保持墙钟谓词时间尺度的候选。 |
| C-paced：fixed 1/30 + Capture-only pacing | `20261122T092404-c27bab20`、`092536-5b0570c6`、`092605-b6804149` 均 14/14，两个窗口各 7/7、30 fps、每帧偏移精确 `k/30`；三次总目录分别 10,988,562 / 10,982,962 / 10,989,278 bytes，均低于 15 MB | `092404` tick start interval p50/p95 34.03/34.79 ms，固定 sim dt 0.033333335 秒、missed step 0；启动/加载长尾约500 ms，汇总全量统计时计入。后置观察仍以既有墙钟谓词结束，约为10秒墙钟/约9.5秒模拟跨度。 |

胜出候选 C-paced 补测：AreaBurst 三目标测试 `20261122T093028-7b3a433c`、`093235-78633f1f`、`093305-e0a61965` 均记录3个 target_hit、3条 effects、一个 impact union 和7/7帧；Mend 普通 `duration_seconds=3` 的 `093055-075a70be`、`093334-7189e464`、`093353-39cc15a7` 均按模拟时长3.00秒结束并记录完整7/7窗口；普通 ground `duration_seconds=2` 的 `093113-c64b9355`、`093412-0e4be70a`、`093429-de890b12` 均在2.00秒模拟时长收束，status partial 的明确原因是 `AreaEmpty` 无权威目标位置，不是 duration 超时。A/B/C 无 pacing 的 AreaBurst、Mend 和 ground 各另有一轮，run 状态/时长见架构交接。

DX11 阶段计时来自 `Saved/Logs/SkillLab.log` 常规引擎日志，不进入 Capture run。C-paced 普通 ground run 的 47 次四视图读回中，GameThread `ReadPixels` p50/p95：player 3.846/6.647 ms，其余视图各约0.38–0.43/0.50–0.61 ms；总读回约5 ms p50。44次 render-stage 样本 `CaptureScene` GT 提交 p50/p95 0.209/0.312 ms，RenderThread marker 延迟15.607/19.007 ms，同步 Flush 等待16.367/19.829 ms；标签提交0.065/0.088 ms，标签 Flush 0.396/0.501 ms。四视图合成采集总段 p50/p95约18.203/20.642 ms。PNG encode 在线程池 p50/p95约105.272/106.726 ms，write约0.666/0.767 ms；队列高水位7。GPU execution time没有可用的RHI timestamp query，记为 unavailable；Flush/ReadPixels墙钟不能冒充GPU执行耗时。同步读回保留，当前证据表明 fixed step 下仍可生成所需时刻，不据此推断其他 GPU、机器或地图负载。

新 Fireball C-paced 每个目录均为 `capture.json`、`result.md` 和14个 PNG（总16文件），storage 与实际文件字节一致，唯一 PNG SHA-256 为14/14，capture 两窗口7/7，PNG总量约10.97 MB。每窗锚帧 offset 为0，其余六帧为准确 `k/30`；四个视图在同一次模拟step冻结并同步读回。C-paced AreaBurst 每次有六个权威 Hit/Effect 事件和一个共享帧窗口，UnitId 60255/60281/60307 位置分别为 `[883,-92,89.5]`、`[620.5,59.5544,89.5]`、`[620.5,-243.5545,89.5]`；JSON 中 Hit/Effect 对及三效果一致。Fireball facts 继续包含 ActiveDefinition 的 `[80,0,70] cm` projectile offset；本轮请求未给自然语言 intent，因此仍为 null 并明确 limitation。

构建与验证：修正后的 UE 5.8 Win64 Development 构建成功；`SkillLab.SpatialExport.CaptureFactsProjection`、`ScenarioPreparation` 各 Success；`python -m unittest tools.tests.test_export_skill_spatial -v` 41/41；`git diff --check` 待本次文档编辑完成后复核。

## 仍有限定

### 默认 Capture IPC 入口与失败终态修复

`CaptureExperimentMode` 默认值已改为 `C-paced`。未设置 `SKILLLAB_CAPTURE_EXPERIMENT`、也未传 `-SkillLabSpatialExportExperiment` 的标准 capture 入口会在隔离 Capture 子进程内启用 fixed `1/30` 与 tick-end pacing；A/B 仍可显式传参作为对照，普通 legacy inspect/capture 不受影响。默认入口 Fireball `20261122T095951-63574a28`、`20261122T100019-506b7ee0` 均 complete、release/impact 各7/7、14 PNG、总量10,989,214/10,988,090 bytes；AreaBurst `20261122T100045-6d9dc0bc` complete，3 hits/3 effects、impact 7/7、5,590,658 bytes；Mend `20261122T100112-b955fa24` complete、duration=3、7/7、5,544,566 bytes。五次日志均显示 `experiment=C-paced fixed_step=true fixed_dt=0.033333333 paced=true`，目录为新 RunId，未覆盖旧产物。

`AreaEmpty`/无目标 Runtime Hit 不再投影为 `target_hit`，也不创建 impact 窗口；当会话没有权威 target/effect 时，真实 `cast_completed`、`cast_cancelled` 或 `cast_failed` 才创建 `failure` 窗口。默认 ground `20261122T100131-c7b5c901` 为 partial，7/7 failure 帧，锚点 `cast_completed` 约1.833秒，result=`AreaEmpty`，timeline 无 `target_hit`、effects为空，目标位置 limitation 保留。普通2秒 duration仍按模拟时钟约2秒收束。合法目标 Hit/Effect 仍要求实际 TargetUnitId 或有效 TargetActor，不因失败场景规则误滤。

Capture window 对不相交同类窗口分配唯一 ID（如 `impact-2`）；PNG 队列以模拟时间微秒键去重。union 会重映射已提交和 in-flight frame owner，drain 时按最终窗口重新计算 anchor-relative offset，保证连续 frame index、唯一模拟时间和最终链接一致。新增自动化覆盖链式 union、吸收不相交窗口和实际异步队列重复时间拒绝。World tick benchmark 的 start interval 改由相邻 trace 的 `StartWall` 重算；旧 `093429` 重算 p50/p95 为34.912/36.052ms，B `094143` 为4.445/5.932ms。

默认 run 的 `png_drain` 为0ms，未观察到接近总墙钟期限时丢失已完成事实、额外文件或路径回退；Python 41项 timeout/失败/乱序测试通过。尚无真实 deadline 压力下的人为 worker 延迟注入证据，该边界仍列为限制。

最终版本失败/隔离证据：未知技能 `20261122T101306-01ae5108` 在 Pawn identity_ready 和 output_directory_ready 后失败，最终目录仅有 `capture.json` 与 `result.md`，无 `frames/` 目录、无 PNG，facts 为 `failed`；日志显示默认 `C-paced`。此前 `20261122T100858-4801589d` 在身份前请求校验失败且 `output_dir=null`，作为早期协议失败保留。两类失败均未回退到 Saved 或临时目录。

无独立生成对象技能的 release 窗口最终复测：ground `20261122T101904-65d5fa71` 为两个分开的完整窗口，`release/submission_committed` 约1.2秒7/7，`failure/cast_completed` result=`AreaEmpty`约1.833秒7/7，总14帧、status partial、duration=2仍按时结束。AreaBurst `20261122T101924-5e68409c` 同刻 submission/release 与真实 target_hit 共用一个7帧窗口；Mend `20261122T101952-a77f848f` 同刻 submission/release 与 target_hit 共用一个7帧窗口。Fireball 仍以唯一 `object_spawned` 作为 release anchor。

Review 收束后的最终源码版本复测：Fireball `20261122T103225-ad48e579` 14/14、release object_spawned + impact target_hit 各7/7、10,981,816 bytes；AreaBurst `20261122T103253-c8b62319` 3命中/3效果、7/7、5,594,842 bytes；Mend `20261122T103321-010ecab3` duration=3、7/7，effects 明确 `actual_amount=0`、`value_before=100`、`value_after=100`、5,540,270 bytes；ground `20261122T103340-8d329875` 两窗口各7/7、release约1.2秒、failure AreaEmpty约1.833秒、14帧、10,957,624 bytes；未知技能 `20261122T103358-fd574c3d` failed，目录2 files/0 frames，limitations 包含 `UE failure phase=warmup: selected skill is not granted with an active definition: Skill_NotInCatalog`。所有 final storage 与物理文件一致。

本轮修复还确保唯一队列键重复不会消耗 frame index；定向测试验证合法1、重复微秒、合法2提交连续索引且 pending/completed/owner map 清空。Actor-backed `Blocked` 结果不再成为 target_hit，合法 `bEffectApplied` 的零数值保留。`Finish` 不再在 async drain 前 finalize windows，ground 的 final 实跑未出现旧的 drain 前漏帧。

GPU readback 仍同步，尚未运行 D/E 异步/atlas 候选，也没有 GPU timestamp、队列满/人为 GPU 延迟与原总期限 drain 压力证据；旧 A/B 和更早的 partial run 均保留，不能被 C-paced 样本覆盖。普通 ground 时长回归有三次2秒证据，但测试地图的 AreaBurst 返回 `AreaEmpty` 且无权威目标位置，因此产物仍 partial。完整策划八项验收、独立 Reviewer 复查和 Planning Agent 产物验收尚未完成；本摘要只陈述采样实验和当前限制。

缺失 Range 的解析、普通入口拒绝及 capture 专用 Runtime 请求已由自动化覆盖，显式超距 Fireball 另有真实 RHI 证据。缺失 Radius 的解析、显式布局半径使用及实际 `Definition.Radius` 不变已由自动化覆盖；项目现有技能都声明了 Radius，因此没有缺失 Radius 定义的真实 CLI 技能结算样本。Ally/Any 队伍推导已由自动化覆盖，真实 AreaBurst 样本覆盖 Enemy。超距 ground coordinate 的真实 RHI、地形净空失败、Cast 自然 Cancel、预算截止时仍存活投射物，以及 `self`/`direction` 场景尚未运行。

`Docs/ProjectContext/Modules/SpatialDataExportTool.md` 与 `TestAndVerification.md` 已根据本轮源码和实际 RHI 证据同步 Capture IPC 入口、三类文件契约、自动化命令及未通过范围。独立 Reviewer/Planner 仍需复查这些结论；后续发现证据变化时再更新项目事实。
