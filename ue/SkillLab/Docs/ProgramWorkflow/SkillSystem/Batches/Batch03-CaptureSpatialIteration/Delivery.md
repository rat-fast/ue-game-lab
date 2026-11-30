# Batch03 Capture 程序交付与验证

## 使用入口

从工作区根运行：

```powershell
python -B tools/export_skill_spatial.py capture --request tools/examples/spatial-capture-fireball-test-request.json --project ue/SkillLab/SkillLab.uproject --engine D:/Epic/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe
```

相对请求和项目路径按启动工作目录解析。需要自行取景时，在请求的 `views` 保留 `game`，并为 `front`、`side` 或 `top` 添加 `diagnostic` 项。各项独立支持 `center_cm` 和 `orthographic_width_cm`。可从 `result.md` 打开代表帧，再按需读两个 JSON。 [请求和事实示例](UECaptureProtocolExamples.md) · [Capture 模块](../../../../ProjectContext/Modules/SpatialDataExportTool.md)

## 实现

- UE 采集在 Game Thread 提交 Scene Capture 前冻结对象、参照、模拟时刻及相机。先前帧来自同一采样时刻的快照，成功 PNG 按帧编号关联。目标保留运行时 UnitId，绑定到实际 Actor，生成前未观测到对象时保留 `not_sampled`。诊断窗格的标尺随视野调整，投影留在数据中。
- Python 在 UE 启动前校验路径、UTF-8、JSON、字段与取景数值。发布时校验事件、对象、帧时刻和 PNG，摘要按目标归组，完整空间变换写入 `spatial.json`，`run.json` 的公共相机定义和帧覆盖值可还原每帧相机。

## 已验证场景

| 场景 | 核验结果和证据 |
| --- | --- |
| Fireball 移动投射物 | DX11 complete，14 PNG，摘要 1,117 字符。生成锚点 `frame-0004` 与后帧 `frame-0005` 的投射物 X 坐标分别约 −10.43 和 31.13 cm。前帧尚未生成。命中与效果的 `frame-0010/0011/0012` 都可读取同一实际目标。 [运行摘要](../../../../ArtWorkflow/SkillCaptures/Game_SkillLab_BP_SkillLabCharacter_BP_SkillLabCh-502772f75d73e2bb/Skill_Fireball/20261130T215706-79db6cc0/result.md) |
| AreaBurst 固定标记及三目标 | DX11 complete，7 PNG。固定标记生成于 `frame-0004`，后一帧仍为 `[1158,-92,9.5]` cm。三个目标的命中、效果、空间样本各自对应，`frame-0003/0004/0005` 均可读取各自 Actor 原点、参照、视觉组件和胶囊尺寸，三目标共享锚点 PNG。 [运行摘要](../../../../ArtWorkflow/SkillCaptures/Game_SkillLab_BP_SkillLabCharacter_BP_SkillLabCh-502772f75d73e2bb/Skill_AreaBurst/20261130T215628-78993042/result.md) |
| 空区域终态 | DX11 partial，14 PNG。仍有固定标记和终态帧，`AreaEmpty`、无命中和终态无权威对象位置均记录。 [运行摘要](../../../../ArtWorkflow/SkillCaptures/Game_SkillLab_BP_SkillLabCharacter_BP_SkillLabCh-502772f75d73e2bb/Skill_AreaBurst/20261130T220220-0742da56/result.md) |
| 独立诊断取景 | 默认视图 800 cm。真实取景分别验证 front 只给中心、side 只给 430 cm 宽度、top 给中心和 130 cm 宽度。640 px 窗格可复算横向尺度。100 cm 与 10 cm 标尺完整显示，窗外坐标保留。 [运行摘要](../../../../ArtWorkflow/SkillCaptures/Game_SkillLab_BP_SkillLabCharacter_BP_SkillLabCh-502772f75d73e2bb/Skill_Fireball/20261130T215739-9b6bcc3e/result.md) · [PNG](../../../../ArtWorkflow/SkillCaptures/Game_SkillLab_BP_SkillLabCharacter_BP_SkillLabCh-502772f75d73e2bb/Skill_Fireball/20261130T215739-9b6bcc3e/frames/frame-0004.png) |
| BurningBuff 代理与参照 | DX11 complete，7 PNG。代理归属实际 `BurningStarted` 事件，锚点到 `frame-0007` 读到同一代理和同一实际参照的同刻变换。 [运行摘要](../../../../ArtWorkflow/SkillCaptures/Game_SkillLab_BP_SkillLabCharacter_BP_SkillLabCh-502772f75d73e2bb/Skill_BurningBuff/20261130T215551-8cadd180/result.md) |
| 相对路径和 UTF-8 错误 | 从 `tools/` 使用相对请求及相对项目路径运行 Fireball 和 AreaBurst 成功。不存在的中文文件名返回退出码 1、规范化路径和可读诊断，`run_id` 与 `output_dir` 均为 null。Python 用例还覆盖无效编码、JSON 格式和结构、字段错误及 UE 启动前拒绝。 |

## 独立复查与验证范围

独立 Review 对话 `01a2287b-0516-71d2-b86b-3123965b861b` 结论为通过，可以交付。目标身份、前置帧快照和 BurningBuff 代理的事件归属缺陷已关闭。复查指出的资源尺寸显示精度也已修复，重跑 AreaBurst 验证摘要简化为 `[50, 50, 0] cm`，空间数据保留实测精度。 [显示精度回归](../../../../ArtWorkflow/SkillCaptures/Game_SkillLab_BP_SkillLabCharacter_BP_SkillLabCh-502772f75d73e2bb/Skill_AreaBurst/20261130T220605-cd3d70de/result.md)

最终 UE Win64 Development 构建成功，`CaptureFactsProjection`、`ScenarioPreparation`、`AnimationNotifyGeneration` 和 `SpatialLifecycle` 四项 NullRHI 自动化通过。Python 两个定向模块的 84 次用例执行全部通过，去重后为 54 项，覆盖相机还原、目标与时间身份、窗口边界 `not_sampled`、窄宽度校验和摘要。 [UE 构建](../../../../../Saved/Logs/Batch03DeliveryBuild.log) · [NullRHI](../../../../../Saved/Logs/Batch03DeliveryAutomation.log)

BurningBuff 的 DX11 预置训练目标静止，现有 Capture 请求没有可触发该目标在此窗口移动或转向的入口。真实运行覆盖到代理与参照的连续变换和正确事件身份，移动中的同帧跟随仍未覆盖。既有 `SpatialLifecycle` 自动化独立验证了参照移动后代理跟随。帧级 bone/socket 参照目前按 `unavailable` 记录。
