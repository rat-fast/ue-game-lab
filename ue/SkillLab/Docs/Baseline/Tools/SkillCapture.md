# 技能 Capture

技能 Capture 可读取有效配置和参照，并沿正式请求与执行链观察当次技能的事件、对象与同步画面。请求可以指定现有支持范围内的测试场景和诊断取景。采集状态描述证据完整度，技能命中、结算和终态各自以对应的运行事实为准。游戏规则见[可观察事实](../SkillSystem/06-FeedbackAndObservability.md)。

## 怎样读一次采集

| 产物 | 用途 |
| --- | --- |
| `result.md` | 默认入口。先确认本次请求身份、关键结果、代表帧、采集状态与限制 |
| `spatial.json` | 按需核对有效空间配置，以及对象和参照的事件时刻、帧时刻、变换与空间投影 |
| `run.json` | 按需核对请求、目标、事件、实际效果、帧索引、诊断相机条件与采集限制 |
| `frames/` | 查看采集原图的锚点和相关前后帧，确认当时的可见表现 |

当前已核实的归档采用上述两份 JSON。历史 run 若含 `capture.json`，按该次摘要和清单读取旧格式；现有证据支持这两种输出，未核实 `details/` 格式的适用版本。

## 怎样判断空间证据

- 以同一次运行、事件、对象身份和帧关联数据与原图。多目标分别核对各自的命中、效果和对象数据。
- 事件时刻描述事件发生时的对象与参照。帧时刻描述锚点和相邻 PNG 采样时可取得的状态。同帧证据要求同一帧编号和模拟时刻，近似证据须注明实际时间和时间差。区分未采样、不可用和不适用。
- 对象原点、视觉中心和碰撞基准分别核对。视觉尺寸、碰撞尺寸和技能作用范围各有自己的来源。对象空间数据与画面可见性需要分别判读。
- 各诊断视图可独立指定世界坐标取景中心和正交宽度，缺省项沿用默认值。运行记录可还原相机和像素尺度。取景只作用于诊断相机，玩家视图沿用实际玩家相机；空间点和投影在数据中核对，PNG 保留采集画面。

## 当前使用边界

真实运行已核对移动投射物、固定标记、独立多目标、静止目标上的持续效果代理和独立诊断取景。已观察到的空区域样本包含固定标记，运行事实为 `AreaEmpty` 且无命中和效果，终态欠缺权威对象位置，采集记录为 `partial`。正式受理但全程未生成空间对象的独立终态采集、移动或转向参照下的同帧跟随、帧级骨骼或 Socket 参照仍有缺口。参照移动后代理跟随另有运行时自动化覆盖。当前范围是采集与人工或 Agent 查看，独立空间解读、自动选点、自动调参和最终表现验收各需要自己的能力或证据。 [交付与验证](../../ProgramWorkflow/SkillSystem/Batches/Batch03-CaptureSpatialIteration/Delivery.md)

产物阅读、帧时刻和诊断取景的依据见[Capture 空间测量需求](../../Planning/SkillSystem/Batches/HeadlessSkillActivation/06-CaptureSpatialMeasurementEvidence.md)及[增量需求](../../Planning/SkillSystem/Batches/Batch03-CaptureSpatialIteration/01-CaptureToolIncrement.md)，诊断画面标记以增量需求为准。早期空间导出交付的验收缺口按当批证据理解，后续 Capture 样本各按实际场景使用。 [早期独立 Review](../../ProgramWorkflow/CharacterPresentation/Batches/Batch04-OnDemandSpatialAdaptation/02-SpatialDataExportTools/Review.md) · [运行入口与输出实现](../../ProjectContext/Modules/SpatialDataExportTool.md)
