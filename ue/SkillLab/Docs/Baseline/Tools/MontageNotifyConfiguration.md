# Montage Notify 配置

Notify 配置工具读取并修改已保存的持久 Montage，可以通过结构化 Patch 写入受支持的 Notify，保存并重载回读，再以差异报告核对目标改动和无关 Notify 的保留。配置前根据实际技能绑定核对目标 Montage。源 AnimSequence 和兼容路径上的动态 Montage 均不属于该写回入口。 [配置工具交付](../../ProgramWorkflow/CharacterPresentation/Batches/Batch03-MontageNotifyPlacement/README.md)

## 配置与证据

- 以实际 Montage 时间定位事件。源动作帧和观察峰值提供视觉依据，先用已建立的源动作到 Montage 映射核对时间，再依据技能需求确定事件用途和时点。实际播放资产以技能定义绑定为准。 [动作总览](ActionOverview.md)
- 保存、重载回读与差异校验用于证明资产写入结果。技能定义加载核对用于证明绑定和声明可读取。实际播放、运行事件归属和游戏内时序须以对应场景核对。 [施法生命周期](../SkillSystem/02-RequestLifecycle.md) · [技能动作与表现事件](../CharacterPresentation/02-SkillActionPresentation.md)
- 四个代表技能的持久 Montage、Notify 和定义绑定已有写入、独立进程回读、差异校验及定义重载证据。该次配置交付未覆盖游戏内动作和事件时序验收。 [配置交付说明](../../../Config/Animation/SkillContentDelivery.md)

配置输入和行为依据见[Montage Notify 需求](../../Planning/CharacterPresentation/Batches/Batch03-MontageNotifyPlacement/MontageNotifyPlacementRequirements.md)，接口、回读与运行接入见[架构交接](../../ProgramWorkflow/CharacterPresentation/Batches/Batch03-MontageNotifyPlacement/ArchitectureHandoff.md)。
