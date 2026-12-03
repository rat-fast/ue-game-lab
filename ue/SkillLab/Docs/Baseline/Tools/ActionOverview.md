# AnimSequence 动作总览

以源 AnimSequence 的完整 UE 对象路径标识资产，按资产查找 `overview.json` 和分页图。当前可观察已保存、源数据可读、与预览 Mesh 使用相同 Skeleton 的受支持骨骼 Sequence，Additive 等条件见交付文档。完整总览的分页图用于观察源动作，`overview.json` 用于定位页与源帧。资产目录可通过动作索引找到。 [动作资源归档](../../ArtWorkflow/Actions/README.md)

## 观察与证据

- 观察指定资产的全部分页图，按源帧或帧段记录动作阶段和峰值，分别描述身体动作与白光、颜色等可见线索。允许多个峰值、无明显峰值或含义不确定。
- `observation.md` 记录观察与证据。建立实际播放映射后，`source-to-montage.json` 说明源动作与 Montage 的时间对应；实际技能绑定仍从对应技能定义核实。
- 动作总览记录指定取景下的源骨骼姿势。实际运行时的姿势、特效、技能释放与命中，需要各自的游戏内证据。动作峰值用于后续内容选择和 Notify 配置。
- 正式分页与索引发布后可作为视觉观察材料。仅元数据、失败或中断的结果进入诊断归档，只有元数据时缺少可供判断动作的图片。工具发布状态与独立视觉判断分别记录。

工具调用、支持范围和验证见[动作总览实现](../../ProgramWorkflow/CharacterPresentation/Batches/Batch03-MontageNotifyPlacement/ActionOverviewImplementation.md)，观察约定见[动作总览需求](../../Planning/CharacterPresentation/Batches/Batch03-MontageNotifyPlacement/AnimSequenceActionOverviewRequirements.md)。下一步配置工作见[Montage Notify 配置](MontageNotifyConfiguration.md)。
