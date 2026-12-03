# SkillLab 模块文档索引

模块正文按稳定职责记录当前入口、运行事实、职责边界、验证范围与限制。先通过[架构地图](../SkillLabCodeArchitecture.md)了解整体关系，再按问题选择下列模块；模块中的演进方向不代表已批准的未来设计。

| 模块 | 负责内容 | 常见阅读时机 |
| --- | --- | --- |
| [SkillLabSkills 技能运行时](SkillLabSkillsRuntime.md) | 技能定义、loadout、请求仲裁、Cast 生命周期、提交点、目标与结果来源 | 技能请求、执行、提交或技能侧空间定义 |
| [SkillLabGAS 战斗属性与效果](SkillLabGAS.md) | ASC、战斗属性、伤害/治疗、能量预留与资源写入回执 | 效果结算、能量、资源一致性或 Reset 回执 |
| [PlayerInteraction 玩家交互与 HUD](PlayerInteraction.md) | 角色/控制器、输入、技能选择、快捷键与 HUD | 玩家输入、地面选点或界面 |
| [SkillLabPresentation 角色与技能表现](CharacterPresentation.md) | 动画状态、Lua 表现、AnimBP 适配、Montage/Notify 与反馈对象 | 角色动作、技能表现、Marker 或对象清理 |
| [SkillLabLuaRuntime 公共 Lua 运行时](SkillLabLuaRuntime.md) | Lua 5.4.8 唯一源码、VM 和业务无关 facade | Lua VM、宿主依赖或第三方源码归属 |
| [SpatialDataExportTool 空间数据导出工具](SpatialDataExportTool.md) | Python CLI、UE 运行采集宿主、Capture 协议与导出产物 | 空间观察、Capture 运行或产物格式 |
| [TestAndVerification 测试入口与验证](TestAndVerification.md) | 自动化入口、复现信息、历史证据和验证限制 | 判断已验证范围或定位复现方式 |

## 跨模块阅读

- 玩家技能路径从 [PlayerInteraction](PlayerInteraction.md) 进入，经 [Skills](SkillLabSkillsRuntime.md) 仲裁和提交；效果结算读 [GAS](SkillLabGAS.md)，事件表现读 [Presentation](CharacterPresentation.md)。
- 空间配置在 Skills，事件消费和反馈对象生命周期在 Presentation，运行采集在 [SpatialDataExportTool](SpatialDataExportTool.md)，证据与限制在 [TestAndVerification](TestAndVerification.md)。
- Lua Runtime 只提供共享基础能力。具体 Lua 行为与状态仍归各宿主模块，按需与 [SkillLabLuaRuntime](SkillLabLuaRuntime.md) 一起阅读。
- 模块正文中的验证章节给出本模块入口；跨版本证据和未覆盖范围以 [TestAndVerification](TestAndVerification.md) 为集中索引。
