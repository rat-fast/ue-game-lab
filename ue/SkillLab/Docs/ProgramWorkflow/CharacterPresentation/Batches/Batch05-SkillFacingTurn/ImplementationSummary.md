# Batch05 公共施法转向能力实现阶段记录

## 当前状态

公共角色级施法朝向能力已实现并通过上一阶段的定向组件自动化。本轮继续接入技能定义与正式 Cast Started 事件，但该接入尚未通过完整工程构建和运行自动化，因此 Batch05 整体仍未完成验收。

当前 `SkillDefinitions.json` 暂配置 `Skill_Fireball` 为 `Target`、`Skill_AreaBurst` 为 `Direction`。这是将现有技能作为代表样本的临时映射，尚未得到 PM/用户对样本范围的明确选择。`Target` 在当前代码中按请求受理时已确认目标的位置生成方向快照，目标在前摇期间移动后的追转策略仍待确认。

需求入口为 [技能快速转向需求](../../../../Planning/CharacterPresentation/Batches/Batch05-SkillFacingTurn/SkillFacingTurnRequirements.md)，结构交接为 [架构交接](ArchitectureHandoff.md)。

## 公共能力实现

- 新增 `USkillLabSkillFacingTurnComponent`，由 `ASkillLabCharacter` 组装。组件接收已受理 Cast 的完整 token 和水平世界方向，平滑旋转角色。
- 转向期间临时关闭 `CharacterMovement->bOrientRotationToMovement`，到达方向后保持该朝向控制权直至 Cast 终态。匹配的 `Cancelled`/`Completed` 事件恢复原值；`EndPlay` 清理订阅并恢复。移动输入和技能释放/效果路径不由此组件锁定或裁定。
- 新 Started 替换较早 Cast 的意图；旧 token 的 Started/终态不能覆盖或结束较新意图。初始公共转速为组件可编辑默认值 900 度/秒，作为首轮可见调校起点，仍需试玩确认。
- 朝向意图只在对应技能正式 Started 后进入组件。公共组件阶段结束时，技能侧尚未提供意图字段或调用。

## 技能策略接入（本轮，待验证）

- `SkillDefinitions.json` 增加每技能 `facingPolicy` 配置。技能定义解析器校验策略枚举和目标形状约束，未配置技能默认为 `None`。
- Runtime 在成功激活后、发布 `Started` 时把完整 Cast token 和水平朝向快照附在事件上。`Target` 使用已验证目标在受理时的位置，`Direction` 使用已确认地面位置。Presentation 组件只消费事件，不按技能 ID 分支。
- 本轮新增定义校验、Started 快照和表现订阅相关自动化。自动化尚未运行。样本映射与目标移动后的追转策略仍是待决策项，当前配置不能视为已确认产品规则。
- 这说明 CPP 是稳定运行机制与配置之间的桥接，逐技能策略值仍由 JSON 承载。配置本身无法解析字段、取得已验证请求快照、随 Cast token 发出事件或驱动角色组件。

## 验证

- 实际工程 `SkillLabEditor Win64 Development` 构建成功，使用 UE 5.8 `Build.bat`。
- 定向自动化 `SkillLab.Presentation.SkillFacingTurn` 通过。覆盖 Cast 身份、新 Cast 替换、旧 Started/终态隔离、平滑 yaw 步进、匹配 Completed/Cancelled 清理和原移动转向设置恢复。日志为 `Saved/Logs/Batch05FacingTurnAutomationPassed.log`。
- 本轮 `git diff --check` 通过，JSON 可解析。修复了 DefinitionValidation 自动化夹具将 Lua map 传入字符串参数的三个类型错误。
- UE 5.8 `SkillLabEditor Win64 Development` 构建成功，包含 Skills、Presentation、角色组装代码和本轮新增自动化测试的编译与链接。该 Editor 目标是当前 PIE 测试可用的构建结果。
- 本轮完整 Game 构建未通过，阻断于既有 SpatialExport 源码对 UE 5.8 的 API 编译错误，位置为 `Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportConfiguration.cpp`、`SkillLabSpatialExportObservations.cpp`、`SkillLabSpatialExportSampling.cpp`。本任务未修改这些文件。
- `GetPersistentGuid()` 仅在 UE 5.8 `Package.h` 的 `WITH_EDITORONLY_DATA` 区块声明，因此上述 Game 目标兼容失败与本转向改动无关。SpatialExport 修复不属于本功能范围。
- 本轮定向技能自动化未运行，之前的组件自动化通过结果不能替代技能策略接入后的运行证据。
- 测试使用临时 World 和直接 Tick 调用验证旋转计算及身份/清理行为；没有运行真实技能请求链或可见游戏/PIE，因此不构成玩家手感验收。

## 未完成与交接

- 等待 PM/用户确认临时样本映射是否可作为本批内容范围，或改为新增策划样本技能。
- 等待 Firebolt 前摇中锁定受理时朝向，或持续面向同一确认目标当前位置的体验决定。
- 需在实现接入后补充正式请求链、释放时点、取消/打断、死亡/Reset 和可见场景验证。当前自动化只直接广播模拟 Runtime 终态，没有验证真实死亡/Reset 生成路径。
- `SkillLabPresentation` 当前项目文档记录动作与表现职责。新增角色朝向能力会扩展其实现范围；由 PM 决定是否派发项目代码文档更新，本实现阶段不编辑 ProjectContext。
