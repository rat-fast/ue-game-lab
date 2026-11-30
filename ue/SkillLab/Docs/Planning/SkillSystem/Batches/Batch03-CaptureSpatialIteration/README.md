# Batch03：Capture 空间事实与迭代支持

## 任务目标

改进现有技能 Capture 工具的空间证据、诊断取景和请求体验，使调用者能将运行事件、对应帧图和对象空间状态相互核对，并按需查看整体或局部画面。

本批次是独立的新策划任务，不属于已完成的 `HeadlessSkillActivation` 批次。旧批次的 [06-CaptureSpatialMeasurementEvidence.md](../HeadlessSkillActivation/06-CaptureSpatialMeasurementEvidence.md) 仅说明前序已交付的输出职责和读取方式；本批次只要求本文档列出的新增与调整，不重新实现旧需求。

## 文档导航

1. [现有 Capture 工具增量需求](01-CaptureToolIncrement.md)：明确需要新增、修改和保持的工具行为，以及逐项验收标准。

## 下游读取

程序主控和实现只需读取本 README 与 `01-CaptureToolIncrement.md`，再按程序职责核对现有 Capture 实际能力。不得把本策划正文理解成 C++/Python 模块设计或具体数据 Schema。
