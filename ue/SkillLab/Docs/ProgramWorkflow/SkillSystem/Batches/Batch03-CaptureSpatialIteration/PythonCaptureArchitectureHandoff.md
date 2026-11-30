# Python Capture 请求校验与输出组织

本任务涵盖 §4 的取景输入、§5 的产物组织和 §6 的路径及错误诊断。Python 管理预检、IPC、输出校验与发布，UE 提供实际对象、相机和 PNG 事实。 [增量需求](../../../../Planning/SkillSystem/Batches/Batch03-CaptureSpatialIteration/01-CaptureToolIncrement.md) · [空间导出模块](../../../../ProjectContext/Modules/SpatialDataExportTool.md)

## 请求入口与 §9 核查

- `run` 先处理请求路径和字节，再调用 `parse_json`、`normalize_request`，最后调用 `capture_session`。当前 `--request` 经 `absolute_path` 拒绝相对路径，`--project` 用 `Path.resolve()` 已按进程当前目录处理，JSON 的 `project_path` 优先于 `--project` 但仍要求绝对路径。没有项目参数时默认工程从脚本所在工作区定位。 [CLI 入口](../../../../../../../tools/export_skill_spatial.py#L642) · [请求规范化](../../../../../../../tools/export_skill_spatial.py#L250)
- `parse_json` 使用 `utf-8-sig` 严格解码并要求顶层为对象，读取或语法错误已有路径线索。字段错误通常有字段名或索引，当前 `run` 汇总时未统一附上请求文件位置。Python JSON 解码默认接受非标准 NaN/Infinity，现有已知数字校验和后置序列化兜底没有覆盖所有字段位置。异常捕获返回状态 `failed` 和退出码 1，普通 `print(...ensure_ascii=False)` 仍受 stdout 编码影响。本次用相对请求路径复现了拒绝，强制 Windows 旧式 stdout 与 cp1252 时，同一错误触发 `UnicodeEncodeError`，两次都在启动 UE 前退出。 [JSON 读取与错误](../../../../../../../tools/export_skill_spatial.py#L37) · [最终返回](../../../../../../../tools/export_skill_spatial.py#L737)
- 在 Capture 预检入口保存启动 cwd。按该目录解析 `--request`、`--project` 及请求中的 `project_path`，沿用项目优先关系和绝对路径支持。UE 子进程的工作目录稍后设为项目目录，此时应已经得到规范化的项目路径。请求读取、解析、Capture 字段错误以及选定项目路径检查统一提供具体路径、字段位置和原因，使用现有失败结果形状和明确的 UTF-8 输出手段，覆盖重定向及常见 Windows 终端。引擎路径、旧 inspect/configure 的公共路径处理按原作用域保留。
- Capture IPC 当前固定四 pane，旧 `views` 仍由 `normalize_request` 按透视 game/custom 校验，`CaptureViews` 在 legacy 路径消费它。两端先以一个实际请求示例约定新的诊断取景数据，可复用 `check_vector`、`finite_number` 和位置诊断。限定 front/side/top，每视图可独立省略中心或宽度，显式非法值要报字段位置。校验坐标有限和宽度为有限正数，并核对向 UE 数值类型转换的可用范围。Capture 入口保留既有样例的入参兼容性。当前 Capture 请求结构以 Python 校验和 UE IPC 读取为实际入口，`configs/skill_execution_test.json` 是已有测试策略默认值。 [公共校验与旧视图](../../../../../../../tools/export_skill_spatial.py#L84) · [UE IPC 读取](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportCapture.cpp#L133) · [测试策略默认值](../../../../../../../configs/skill_execution_test.json)

## 协议与产物落点

- 复用 `capture_session` 的请求大小检查、token、墙钟期限、进程收尾和 `identity_ready → output_directory_ready → facts`。预检失败在 `Popen` 之前返回，最终目录仍由 Python 在已核对身份后排他创建。技能是否获授、Actor 是否存在、技能是否受理仍由实际 World 和 Runtime 判定。 [会话与握手](../../../../../../../tools/skill_capture_output.py#L553)
- `validate_facts` 对 v1 各层字段做严格集合校验。新增帧时刻事实与相机拆分需要同时核对 UE `SendCaptureFacts`、Python `validate_facts`、`empty_facts`、投影和 IPC 测试样例。共用一份请求/facts 示例确定字段和格式变化，优先基于现有行协议和文件职责推进。未知、不可用、窗边未采样、无适用基准、确认生成/移除及近似应有清楚语义。旧目录按自身产物读取。 [事实校验](../../../../../../../tools/skill_capture_output.py#L200) · [UE facts 发送](../../../../../Source/SkillLab/Private/SpatialExport/SkillLabSpatialExportCapture.cpp#L677)
- 按 RunId、事件、对象身份、真实 frame_id/模拟时间核对帧样本和对象/参照关系。现有 `timeline`、`effects` 和 `frame.event_ids` 延续原用途。邻帧关联依据最终窗口内实际 PNG 顺序，旁帧无须重复挂锚点事件。对实测和近似分别核验所引用 PNG、样本时刻、PNG 时刻和差值。现有发布在缺 PNG 时会过滤帧索引并更新窗口计数，新增关联及旧投影也要一并对账，保留真实缺失、可访问的代表图及状态原因。 [帧投影校验](../../../../../../../tools/skill_capture_output.py#L410) · [发布前 PNG 对账](../../../../../../../tools/skill_capture_output.py#L634)
- `documents` 用 `spatial.json` 承载对象事件/帧时刻变换与测量，用 `run.json` 承载运行时间线、效果、窗口、帧与相机。相机数据以 UE 冻结的生效条件为权威。公共定义保存不变的 pane、投影、轴定义和适用取景条件，帧按视图关联公共定义，仅记录真实变化。默认中心可随施法者移动，诊断方向可随施法者转向，玩家机位/FOV 也可能变化。按任一单帧可直接还原四视图完整条件来验证去重。 [文件投影](../../../../../../../tools/skill_capture_projection.py#L11)
- `markdown` 当前默认列参数池、首个命中和若干效果。按实际观察基准和类型选取摘要字段，由有来源的实际配置、视觉资源/尺度、独立碰撞等记录驱动。按唯一目标身份汇总目标和结果计数，最多展示五个代表项，避免同一目标的多个效果占多个代表名额。复用事件窗口代表帧链接，确保所示锚点有效，缺失、拒绝和影响判断的限制保留。总字节与文件计数继续通过 `publish` 从最终内容和 PNG 清单计算。 [摘要生成](../../../../../../../tools/skill_capture_projection.py#L65) · [发布与存储统计](../../../../../../../tools/skill_capture_output.py#L526)

## 首轮阅读与局部验证

- 先读 `export_skill_spatial.py` 的 `parse_json`、`normalize_request`、`run/main`，以及 `skill_capture_output.py` 的 `capture_session`、`empty_facts`、`validate_facts` 中对象、窗口和帧部分。输出层读 `skill_capture_projection.py` 的 `documents`、`markdown` 与现有 fixture。`export_skill_spatial.py` 约 777 行，Capture 专用预检可独立放置，共用有限数值/路径基础操作时保留单一实现。legacy manifest 和 configure 无需进入首轮上下文。 [CLI](../../../../../../../tools/export_skill_spatial.py) · [IPC 与发布](../../../../../../../tools/skill_capture_output.py) · [文件投影](../../../../../../../tools/skill_capture_projection.py)
- `skill_capture_output.py` 约 667 行，协议校验可独立阅读和单测。建议新增校验集中到该职责的私有单元，并保留会话与发布入口调用同一规则。协议标识、身份、状态和输出目录所有权仍由现有会话统一持有。`test_skill_capture_output.py` 约 482 行，扩展行为时优先复用同一事实 fixture，按事实校验/投影与进程握手分组。 [CLI 测试](../../../../../../../tools/tests/test_export_skill_spatial.py) · [出图协议测试](../../../../../../../tools/tests/test_skill_capture_output.py)
- 从工作区根执行 `python -B -m unittest tools.tests.test_skill_capture_output tools.tests.test_export_skill_spatial -v`。本次架构核查执行了现有 66 项测试，全部通过。Batch03 实现后的局部验证覆盖从启动 cwd 解析、中文或空格路径、各类非法输入、重定向 UTF-8、单项相机覆盖、缺图对账、失败状态、跨 JSON 身份关联及相机还原。对输入失败使用进程替身断言 UE 未启动，检查没有最终 run 目录。

## 跨链路集成验证

程序主控在两端接通后，用同一构建按测试模块执行 UE 定向自动化和真实 DX11 调用。NullRHI 用于局部逻辑，像素与实测采样以真实 RHI 和当前 run 为证据。 [构建、自动化和现有命令](../../../../ProjectContext/Modules/TestAndVerification.md#空间数据导出工具)

| 现有入口或样本 | 验证证据 |
| --- | --- |
| [Fireball unit 请求](../../../../../../../tools/examples/spatial-capture-fireball-test-request.json) | 投射物事件变换与锚点、前后帧分别可读。生成前缺失和存活后移动由真实事实支撑。记录 PNG 与样本 ID/时间或实际时间差，并比较默认相机与独立覆盖。 |
| [Mend self 请求](../../../../../../../tools/examples/spatial-capture-self-request.json) 或 [AreaBurst 地面请求](../../../../../../../tools/examples/spatial-capture-ground-request.json) | 各帧分别记录实际 fixed marker 变换并复查固定位置。若只产生地面点，检查其适用性标记，并选实际生成 marker 的已有用例完成验证。 |
| [AreaBurst 三目标请求](../../../../../../../tools/examples/spatial-capture-areaburst-test-request.json) | 各目标命中/效果、对象/参照、锚点与邻帧独立关联，同刻共享 PNG 时身份仍可区分。复核目标/结果计数和摘要项。 |
| [BurningBuff 跟随候选](UECaptureArchitectureHandoff.md#跟随场景与验证) | 对同一真实目标和代理核对锚点及邻帧。报告是否实际测到参照改变及代理跟随，缺失时保留具体原因。 |

诊断取景至少比较默认、只给中心、只给宽度和各视图不同设置，从窗格及宽度复算像素尺度，核对窗外投影、干净 PNG、玩家 pane 与技能业务结果。挑选缺帧或拒绝样本检查摘要仍给出限制，确认每个 run 仅发布四类约定产物。使用不同 cwd 的相对路径和绝对路径复验 CLI，失败请求复验退出码、UTF-8 和启动前行为。收集本轮 run 路径、UE/Python 定向结果及未覆盖项。
