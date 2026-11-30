# Batch03 Capture 空间事实与迭代支持

当前状态为程序交付完成，独立 Review 已通过。跟随对象的移动中 DX11 验证为条件场景，覆盖限制见交付记录。

共同输入为批次入口、增量需求及 SkillLab 程序分层约定。 [策划批次入口](../../../../Planning/SkillSystem/Batches/Batch03-CaptureSpatialIteration/README.md) · [增量需求](../../../../Planning/SkillSystem/Batches/Batch03-CaptureSpatialIteration/01-CaptureToolIncrement.md) · [程序分层约定](../../../../ProjectContext/ProgramArchitectureContract.md)

前序 06 仅用于查阅四类产物的职责与读取方式。 [前序产物约定](../../../../Planning/SkillSystem/Batches/HeadlessSkillActivation/06-CaptureSpatialMeasurementEvidence.md#2-将完整事实分为两份可按需读取的数据)

| 任务 | 需求范围 | 交接 |
| --- | --- | --- |
| UE 帧时刻空间采样与诊断相机 | §3–4、§5.1/§5.3 的事实来源、§8 对应运行验收与 §9 的 UE 事实 | [UE 架构交接](UECaptureArchitectureHandoff.md) |
| Python 请求校验与输出组织 | §4 的请求校验、§5–6、§8 对应命令与产物验收、§9 的 CLI 事实 | [Python 架构交接](PythonCaptureArchitectureHandoff.md) |
| 跨链路集成验证 | 两端接通后由程序主控组织 §8 复现和验收 | [集成验证入口](PythonCaptureArchitectureHandoff.md#跨链路集成验证) |

CLI 路径和错误处理可先独立推进。两端基于同一个请求与 facts 示例对接取景参数、帧时刻样本、相机条件和缺失语义，随后以完整 Python → UE → PNG/JSON 链路验证。

## 验证与交付

[集成验证与使用入口](Delivery.md) 记录真实运行、独立复查结论和条件场景限制。
