# F4SRF 重建规划与新会话入口

状态：本目录为长期项目目标与新会话交接入口；最新开发进度须以实际分支、PR、CI、用户实机证据为准，不以本目录历史记录代替。
暂定名称：Fallout 4 Stylized Rendering Framework (F4SRF) / 辐射4风格化渲染框架。
初始记录：2026-11-26；项目目标与交接规则更新：2026-12-04。

## 必须保持的项目总目标

**以 Fallout 4 为宿主，实现《明日方舟：终末地》（Arknights: Endfield）与《少女前线2：追放》（Girls' Frontline 2: Exilium）的角色、环境与整体视觉风格复刻/逼近。** 两种参考风格是并列的长期产品目标，不是先后替代关系；实际实施采用 Endfield-first（终末地优先），不要求同步开发。Face SDF、角色着色与环境渲染都只是这一框架的组成部分。

- 共享技术沉淀为可复用的框架能力，不为两种风格重复实现相同基础设施。
- 风格差异通过可切换的 Style Profile、模型选择、参数、Ramp/色彩资源及必要的专用算法表达。整体预设与 Character / Environment / Color 独立选择均为目标。
- 角色先行是实施顺序，不是将环境永久限制为写实 PBR 的产品边界。原生世界与上游 PBR 作为 Native/兼容基准；后续两种风格均须覆盖环境。
- Owner 已确认先完成终末地路线：收尾 V4-10，以 EndfieldRace 为优先研究案例，验证共享核心与引擎适配，推进终末地角色、环境、色彩及整体整合；待该路线经用户认可后，再启动少前2的独立研究与复用评估。少前2不是当前阶段的交付或验收门槛，不要求为其提前实现未经验证的功能。
- 最近 EndfieldRace 的专用角色 Forward 方案属于架构参考；不将单个参考 Mod 的范围、资源格式或渲染路径变成整个框架的强制要求。

## 阅读顺序
1. [架构与产品目标](ARCHITECTURE.md)
2. [实施路线与验收门禁](ROADMAP.md)
3. [历史项目交接与迁移](LEGACY-HANDOFF.md)
4. [技术研究索引](RESEARCH.md)
5. [上游复用审查](UPSTREAM-REUSE-AUDIT.md)
6. [历史最终审查](LEGACY-B4-FINAL-AUDIT.md)
7. [开发与发布流程](DEVELOPMENT-WORKFLOW.md)

## 已确认的用户决策
- 旧 Endfield 项目最终源码审查已完成，仓库 Private + Archived。保留精简源码历史与独有源码修改，不继承旧生产代码或完整构建环境。
- 新实现从届时最新、干净的 Fallout 4 Community Shaders 上游开始；不是在旧 Endfield 生产代码上继续重构。旧成果作为证据和设计参考，不自动移植。
- 目标为明日方舟：终末地（Endfield）和少女前线2：追放（Exilium）的风格化渲染复刻/视觉逼近，共享基础能力，支持风格切换。
- 首先解决角色表现，再正式扩展场景；渲染色调、色彩管理、曝光与 tone mapping 从初期纳入设计，不等场景阶段才考虑。
- Native / Endfield / Exilium / Custom 为候选顶层风格；全局预设和角色、场景、全局色调分模块选择为设计目标。具体参数和算法按视觉证据确定。
- 视觉效果优先：Face、Hair、Skin、Cloth/Metal 优先；Eye NPR 暂缓。
- 支持 OG、NG、AE 及上游后续支持的版本；OG 1.10.163 是当前实机参考，不是唯一产品目标。
- 新仓库已公开；ChatGPT / Codex 分工开发与独立审查，GitHub Actions 云端构建，用户实机验证。合并、部署及正式发布必须经用户授权；不覆盖原始资源。

## 分支性质与上游记录
原始规划来自旧项目，当前 F4SRF 从上游 northaxosky/fallout4-community-shaders 的 e2bf99f632664435d34dd6612cf1f191cadd1405 建立干净基线。CI-01 R1 的 PR HEAD 为 38c1ac7bc2e0d982e5c5a8164d2affedcb707b7a，完整 CI 与用户实机验收已通过。后续上游更新单独审查，不将此版本固定为唯一支持目标。

## 新对话交接提示
请按上述顺序阅读文档，至少先读 ARCHITECTURE、ROADMAP、RESEARCH 和当前任务的阶段报告，再检查最新远端 HEAD、PR、CI 与用户实机证据。明确区分已确认目标、候选设计、阶段状态和尚未验证的事实。即使近期任务只涉及一种参考风格或一个材质，也不得据此缩减长期产品目标；变更目标、合并、部署及发布须经 Owner 明确授权。开发以实际正常渲染的 Off/On 视觉证据作为阶段完成标准。

### 当前开发交接快照（2026-12-04，非 main 功能声明）

- 开发栈 Draft PR #13（`feature/face-sdf-v4-01b-02a`）：V4-09 的 OG 实验性 Face SDF 与 Independent Cascade Receiver 已有用户实机视觉及日志证据，验证过保留 Main Cascade、仅绕过 Independent Cascade 的测试场景。不是生产级覆盖或所有场景/版本认证。
- V4-10-R4 在提交 `4a46287f8c097b1bf831156f564ef9a3670c9d29` 已接入设置持久化、直接光 Tint 与 Composite Ambient Receiver 源码；运行时 Ambient 仍未取得实机证据。该提交 CI 47165518522 在 DFComposite.hlsl 格式检查失败，未产生通过验收的候选包。接手时重查最新状态。
- 先收尾 V4-10 可运行基线，再优先开展 EndfieldRace/Endfield 研究、共享角色着色模型与接入路线对比，推进终末地角色、环境及色彩整合。待用户认可终末地技术路线后，再开展 Exilium 研究与复用评估；不把当前 Composite 近似算法冻结为最终光照模型。详见 ROADMAP、RESEARCH。
- 历史 CI-01/CI-02、ARCH-01、旧 B4 记录保留为来源和经验，不要求重跑已经完成的阶段。
