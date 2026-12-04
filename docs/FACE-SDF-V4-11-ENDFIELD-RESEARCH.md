# V4-11 EndfieldRace 技术研究与混合渲染

## 基线与长期方向

[已冻结的 V4-10 实验基线](FACE-SDF-V4-10.md) 为 5e6dd2fc1d76d8a3491b83102be1264ee5658f9a。
已读 main 7abdaaa37d0250d0df298816cb7a210846dfad5b 的 AGENTS、ARCHITECTURE、ROADMAP、
RESEARCH，并比较 PR #15 的 2058bdf12a1efa55b2bbf9baf3dae73016b44506。
该 PR 对 main 开放且为 Draft，提出 Endfield-first。两边长期文档的阶段表仍记载
V4-10 尚未实机验收。后续同步应更新该状态和实施顺序。
[PR #15](https://github.com/wushen233/Fallout4StylizedRenderingFramework/pull/15)

最终范围涵盖 Endfield 与 Exilium 的角色、环境和色彩。当前只推进 Endfield，
以 Hybrid 为重点，保留 Community Shaders 及原生 NIF、骨骼、动画、Morph、服装与物理。
Exilium 模型与参数在独立阶段研究。当前不合并其他 PR。

## 证据与研究范围

安装目录和压缩包均存在。分析取自只读安装目录。FXC SDK 10.0.26100.0 对 466 份
CSO 进行 SHA-256 去重，91 份独立字节码全部得到反射与指令。另对照十份 Pack、
INI、DLL 字符串和 PDB 符号字符串。反汇编和清单留在本地独立研究目录。
本文区分指令实证、Pack 声明和待实测项。该案例无法证明官方 Endfield 生产公式。
[Microsoft Shader 反射接口](https://learn.microsoft.com/en-us/windows/win32/api/d3dcompiler/nf-d3dcompiler-d3dreflect)

## Shader 与材质矩阵

槽位属于具体 PS。以 zhuangfy 的 Pack 样例将变体映射至实际声明用途。

| 材质或阶段 | Pack / DXBC 证据 | 待验证 |
| --- | --- | --- |
| Face Skin | 460 写 PreGBuffer GB0–4；180 Forward 写 HDR/GB1；378 Outline。180 指令读取 t4 Ramp、t7 Highlight、t18 SDF、t19 Mask、t20 屏幕阴影、t21 Shadow LUT。t18 的 U 随比较结果选 U 或 1−U，并读取 RGB；t20 整数读取，t21 两次 LOD0 采样 | 完整阈值、作者通道编码及 LUT 轴 |
| Body Skin | 461 是 PreGBuffer，反射 Base/Normal 与材质、全局、变换及实例 CB；156 是 Forward，366 是 Outline | 身体/面部色彩与宿主 SSS 的一致性 |
| 普通材质 | 829 反射 Diff Ramp t6、MetallicGloss t17、Shadow LUT t21、Spec Ramp t22，另有 Cubemap、Emission、辐照体与雾散射；1831 仅有 Base/Normal 等少量输入 | 各材质分支、金属/织物权重与有效实绑 |
| Hair | 730 是 PreGBuffer。220 Forward 指令读 Diff Ramp t3、Spec Ramp t18，反射还含 Line、SplitNormal 与深度。226 是另一 Forward，反射含级联、角色和云阴影资源 | 高光方向及发片透明 |
| Eye | 69 为虹膜 PreGBuffer；30 Forward 实际采样 MatCap t11；34 反射 Shadow LUT t14 | 角膜、视线和高光的实际混合 |
| Outline | Pack 指派 Face 378、Body 366、Hair 526/517。526 反射有深度、GB1、HairBrowMask，声明 HDR/GB1 输出 | 几何扩张及遮挡关系 |
| 透明与 Overlay | Pack 末段按 queue 再按距离排序。eyeshadow 样例用 OverlayShadow 11 写 HDR；10 指令有深度采样、条件 discard 及 o0 写出 | 混合与场景透明相对次序 |

Skin 180 材质 CB 的 Rim 宽度/强度偏移为 32/36，Skin/Face RimOff 为
112/116，SDF Rim Color 为 128，Highlight 向量为 144。反射证明布局，指令
证明读取，视觉权重仍需受控测试。外部 SDF 编码与现有 Face SDF 分别验证。

## Host Lighting

- INI 选 host，Pack 默认 lab 并支持 host。Pack 将太阳 RGB 归一化、峰值存 W，
  世界方向转 xyz0。样例 EF__LightDataBuffer 偏移为 0 和 16，点光数组从 32
  开始。环境光按 RGB SH 映射；曝光和阴影强度各有宿主字段。
- INI 有太阳/环境的 intensity、minimum、reference 以及 HueFollow、
  DirectionFollow、MinElevation。DLL/PDB 可见 HostLight::Compute、
  LabReference、SpotCone/Attenuation、LightingProbe、PointLights、SunShadow
  线索。符号字符串未验证函数地址或完整公式，曝光、色相和最低值的施加顺序待实测。
- 点光分箱、局部阴影和辐照体在 DXBC 中存在，部分 Pack lab 数据为零。
  screenShadow 的 X 声明为 FO4 太阳可见度，Y 为中性角色自阴影。
  Hair/通用变体声明 CharacterShadowmap 和 CSM，仍需捕获证明实际绑定和遮挡物身份。

## 阶段与资源合同

十份 Pack 都声明 PreGBuffer → copyDepth → ForwardLitOpaque →
copyGB1ForOutline → CharacterOutline → copyDepthAndGB1 → 透明队列。
样例 HDR 和色彩 GB 为 RGBA16F，深度为 R24G8 typeless 配 D24S8 DSV 与深度
SRV，reversed-Z 清 0。PreGBuffer 用独立顶点/索引、骨骼 palette 和 skin matrices，
写 GB0–4。深度复制供后续采样，屏幕阴影在 PreGBuffer 后、Forward 前声明生成。
Forward 写 HDR/GB1；轮廓与透明前各有 GB1 或深度复制。DLL 存在从 FO4
已照明的 R11G11B10 场景绘制初始化角色颜色目标的说明字符串。
Pack 虽关联 body/skeleton NIF 与物理配置，但仍有独立渲染流。
实际隐藏/替代机制、深度合并、场景投影、SSS/SSGI/IBL、雾、局部光、Motion、
超分、插帧和 HDR 的实机兼容性尚未证实。避免以 Pack 声明替代 GPU 调度证据。

## F4SRF 接入点与三条路线

RenderHooks.cpp 的 DrawRouteScope / DeferredComposite_Hook，以及 RenderHooks.h
的 Pre/PostDeferredPrePass、Pre/PostDeferredLightsImpl、Pre/PostDeferredComposite、
PreSecondDeferredComposite 提供可核对的作用域。ShaderInjectionTargets.h 有
DeferredPrepass、BSDF Light、BSDF Composite；注入事件可以绑定变体，
专用角色路由仍需真实 Draw 证据。FaceSdf.cpp 已有 Immediate、CommandBuffer
bake/replay 的身份登记。任何专用路径都应先确认该 Draw 保留 Native VS/IA 和骨骼输入。

| 路线 | 优点与成本 | 回退 |
| --- | --- | --- |
| A Native Deferred | 保留原生几何、阴影、Motion 和 CS 合成；R10 是比较基准。跨阶段材质数据有传输及重建成本 | 原有 Native 不变 |
| B 原生提交 + 专用 Forward | 最大材质控制，保留 NIF/VS/IA；需要精确划分 opaque、透明、阴影，避免额外重复绘制和二次光照 | 无可信 Draw 或配对抑制时整个 Draw 维持 Native |
| C Native GBuffer + 专用光照/合成 | 保留深度、材质、Motion 和下游 CS；需要像素身份载体与单一分量所有权，注意额外带宽和 SSS | 无有效身份或资源时走原生消费者 |

推荐 V4-12 先用 C 验证较小的贡献替换，再以同一原生 Shape 比较 B 的真实
提交点。两条均为候选，无需继承参考 Pack。SharedData 提供太阳与帧环境/曝光数据；
FrameBuffer/RenderExtents 提供帧锁存范围，CanonicalDepth 提供场景深度。
局部光复用前核对 LightLimitFix/ForwardDraw 列表和单位。首轮保留原生场景投影、
间接光和 AO，不额外叠加已有贡献。Scene HDR 在线性空间合成并早于 temporal
采集，曝光/色调只走既有宿主链。保留原生 Motion。
深度读写分离，使用经验证的只读视图或资源副本。
[D3D11 深度只读视图](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/ne-d3d11-d3d11_dsv_flag)

可复用 Face SDF 资产包括 Shape/材质/角色身份，作者阈值资源，动态头部基向量，
左右方向、柔化、Frame/Epoch 与矩阵见证，绑定恢复、Native 回退、持久化和回放方法。
R10 Ambient 近似、Independent Cascade 诊断和当前槽位属于旧路径，迁移前重新认证。

## 共享核心候选

| 层 | 职责 |
| --- | --- |
| Host Lighting Adapter | CS 太阳、局部光、间接、遮挡、帧空间与曝光语义 |
| Material Contract | Actor/Shape/Role/Instance、采样空间及有效性 |
| Stylized Shading Core | 共享线性 Diffuse/Ramp/LUT、SDF、Spec/Rim 和遮挡运算 |
| Character Shading Models | 独立 Face/Skin、Hair、Eye、通用材质；轮廓与透明按需分路径 |
| Style Profile | Native / Endfield 的模型选择和原创或获准 Ramp/LUT/颜色参数 |
| Composition and Color Pipeline | 唯一贡献所有权、遮挡与 Motion、线性 HDR 接入、单次曝光与 tone mapping |

Endfield 专用曲线和权重需实测。共享层可服务后续环境、色彩与其他风格，
专用模型和 ABI 不在本轮冻结。

## V4-12 最小原型计划

1. OG、一个自有不透明 NIF Shape，显式 opt-in，保留邻近非目标对照。
2. 用原生 Prepass、Directional、Composite 与 Velocity 捕获关联实际 Draw，
   核对 IA、骨骼、深度、frame/view 与几何身份，并验证录制回放。
3. C 先用原创单 Ramp 或已有自有 SDF 替代一个直接光分量。抑制与替代
   同一有效性判定内完成。保留原生阴影、间接和其余材质，检查无重复光照。
4. B 在证实的原生提交边界加专用 PS，比较同场景遮挡、角色投影、Motion、
   动态分辨率、HDR 和 GPU 成本。若替代或抑制无法成对，先保留 C 实验。
5. 验收关闭路径与 Native 一致、非目标无变化、遮挡/投影正确、转头和视角
   稳定；记录 GPU 时间、显存与变体成本。未知材质及未认证运行时回退。
   V4-10 保持可复测，之后再扩 Hair、Eye、Outline 和透明。
