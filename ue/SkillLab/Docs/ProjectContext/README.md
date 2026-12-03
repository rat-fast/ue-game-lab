# SkillLab 项目上下文

本目录是 SkillLab 当前项目事实与程序约定的导航入口。第一次进入时从本页开始，再按任务只读取相关地图或模块正文。

## 文档分类与权威职责

| 页面 | 职责 | 适用场景 |
| --- | --- | --- |
| [当前代码架构地图](SkillLabCodeArchitecture.md) | 项目角色、模块关系、主要运行链、配置/资产入口和验证路由 | 初次了解项目，跨模块改动，或不确定事实落点 |
| [程序分层约定](ProgramArchitectureContract.md) | 程序职责分层、复用边界和架构交接要求 | 程序架构、实现、集成与 Review |
| [模块文档索引](Modules/README.md) | 各模块正文的目录，以及跨模块能力的阅读组合 | 已知问题领域后选择具体上下文 |
| `Modules/<模块>.md` | 对应模块的入口、运行职责、事实、验证范围与限制 | 改动或核查单个模块 |
| [AI Native 工作流上下文](AI-NativeWorkflow.md) | 项目级角色分工和工作流文档路由 | 明确需要理解或维护 SkillLab AI 协作流程时 |

代码、配置、资产和运行结果才是底层事实来源。架构地图负责总览与指向，模块正文负责相应职责内的细节；两者重复的简要说明用于导航，不构成第二份详细事实。业务语义由 `../Baseline/` 中对应领域的共享基线维护，任务方案与过程交接由 `../Planning/` 和 `../ProgramWorkflow/` 维护。

## 按问题选择阅读路径

- **刚进入 SkillLab 或问题横跨多个模块**：读[架构地图](SkillLabCodeArchitecture.md)，再从[模块索引](Modules/README.md)选择涉及的正文。
- **程序实现、架构、集成或 Review**：读[架构地图](SkillLabCodeArchitecture.md)中相关关系、[程序分层约定](ProgramArchitectureContract.md)，以及当前任务涉及的模块正文。已知具体模块时，不必通读所有模块。
- **技能请求、Cast、提交点、目标与技能结果来源**：读 [SkillLabSkills](Modules/SkillLabSkillsRuntime.md)。涉及费用、属性或效果时补读 [SkillLabGAS](Modules/SkillLabGAS.md)；涉及动画、反馈或空间表现时补读 [SkillLabPresentation](Modules/CharacterPresentation.md)。
- **输入、地面选点、快捷键或 HUD**：读 [PlayerInteraction](Modules/PlayerInteraction.md)，再按技能请求或显示数据的来源补读 Skills、GAS 或表现模块。
- **角色动画、技能动作、Marker 或表现生命周期**：读 [SkillLabPresentation](Modules/CharacterPresentation.md)，并按事件来源补读 Skills；空间声明与参数另读 Skills 的[可选空间配置](Modules/SkillLabSkillsRuntime.md#可选空间配置)。
- **Lua VM、脚本宿主或业务模块依赖边界**：读 [SkillLabLuaRuntime](Modules/SkillLabLuaRuntime.md)，再读使用该 facade 的具体模块。
- **空间 Capture、导出协议或采集产物**：读 [空间数据导出工具](Modules/SpatialDataExportTool.md)；采集对象的生产语义查 Skills/表现模块，验证证据查 [测试与验证](Modules/TestAndVerification.md)。
- **自动化入口、复现步骤、已有证据及未验证项**：读 [测试与验证](Modules/TestAndVerification.md)，再回到证据所涉及的模块正文。
- **共享业务含义或玩家体验要求**：从 `../Baseline/README.md` 进入对应基线；当前任务的明确需求从 `../Planning/` 查找。不要用项目事实文档替代这些内容。
- **AI Native 角色分工或工作流路由**：按需读 [AI Native 工作流上下文](AI-NativeWorkflow.md)。它不属于普通程序任务的默认附加阅读。

## 跨模块能力关系

模块说明的是职责归属，不表示一项能力只经过一个模块。常见链路和推荐阅读组合如下：

| 能力链 | 事实归属与阅读组合 |
| --- | --- |
| 玩家输入到技能结果 | [玩家交互](Modules/PlayerInteraction.md)负责输入与请求入口；[技能运行时](Modules/SkillLabSkillsRuntime.md)负责定义、仲裁、Cast 与提交；[GAS](Modules/SkillLabGAS.md)负责属性和效果结算；[表现](Modules/CharacterPresentation.md)消费技能事件 |
| 资源费用与 Reset | [技能运行时](Modules/SkillLabSkillsRuntime.md)管理请求和 Reset 业务状态；[GAS](Modules/SkillLabGAS.md)是属性、能量预留、写入协调和最终资源回执的权威 |
| 空间技能与可视反馈 | [技能运行时](Modules/SkillLabSkillsRuntime.md)定义空间声明、参数快照与执行来源；[表现](Modules/CharacterPresentation.md)消费事件并管理反馈对象；[空间导出工具](Modules/SpatialDataExportTool.md)观察并采集运行事实 |
| Lua 行为与表现宿主 | [Lua Runtime](Modules/SkillLabLuaRuntime.md)提供业务无关 VM/facade；Skills 和 Presentation 分别拥有自己的业务宿主与 Lua 状态 |
| 验证与证据定位 | 各模块说明自身验证入口和局限；[测试与验证](Modules/TestAndVerification.md)汇总跨版本证据、复现入口与未覆盖范围 |

## 事实边界

本目录记录当前项目上下文，不把未来方案、策划要求或历史工作记录写成当前实现事实。核查事实时应沿相关模块正文指向的源产物和证据进行；历史日志需按正文标明的版本与范围理解，不能把不同版本的结果拼成当前全量通过结论。结构整理或导航本身不构成对正文技术断言的重新核验。
