# 技术研究索引

以下为此前对话中收集的候选参考入口，不等于全部已核验的原版实现。正式实施时重新检查来源、版本、许可证、可复现性；区分官方开发者说明、社区分析、仿制项目、自己的推断。不复制专有游戏资源，不以第三方复刻证明官方精确公式。

## Endfield
- https://github.com/Morgana-lgtm/Arknights-Endfield-Inspired-Perlica-Character-Shader
- https://github.com/congyuxiaoyoudao/Endfield_Character_Rendering
- https://github.com/blurfeng/arknights-endfield-npr
- https://zhuanlan.zhihu.com/p/2078163827716375618 （西池，UE5 仿终末地 Face SDF 贴图制作与使用；已阅读正文）
- 既有 ENMS-A/B0/B1、EndfieldRace 研究记录（本地）。独立渲染器案例不能直接证明 FO4 原生生产路径；尊重作者许可。

## Exilium / 少前2
- https://cg-x.com/1565.html （此前收集的维普蕾角色渲染分析入口）
- https://www.gcores.com/articles/192957 （制作团队采访候选）
- https://game.xiaomi.com/viewpoint/1392697565_1644457607820_11 （美术团队观点候选）
- https://fenglvv.github.io/pages/3r2_cn.html （Toon Shader 技术参考）
- https://github.com/ColinLeung-NiloCat/UnityURPToonLitShaderExample

## 作者工具
- https://github.com/Yu-ki016/SDFTool
- https://github.com/fenglyu1314/MyaSDFTools
- https://github.com/ousnius/BodySlide-and-Outfit-Studio/wiki/MCP-Server-for-AI-agents
Face SDF 使用多角度二值阴影图、距离变换和插值生成方向阈值图；使用实际头部坐标系并匹配生成/运行角度编码。核验 UV、纹理线性色彩空间、工具输出精度和许可证。工具候选不等于已安装或运行成功。

## 研究重点
先建立 Endfield 技术矩阵；待其路线获得用户认可后，再建立 Exilium 矩阵并比较共同算法、特有模型/资源、证据等级、目标视觉样例、实现阶段和 FO4 管线差异。重点包括面部 SDF、头发 Ramp/高光、皮肤、服装金属、刘海、自阴影、描边、眼部、透明、色彩管理与场景。视觉参考需控制场景和光照差异；不预设未经测量的色调或精确参数。上游：https://github.com/northaxosky/fallout4-community-shaders ；开始重建时重查最新源码及 CI。

## EndfieldRace v1.4 — FO4 实现案例（2026-12-04）

来源：Owner 提供的本地参考 Mod 压缩包。仅记录技术观察；第三方包、CSO 字节码、DLL/PDB、模型、贴图和专有资产不进入公开仓库。作者聊天说明其重新实现着色器并使用 FO4 环境及纹理参数；这不是对官方原始算法、授权范围或精确复刻程度的证明。

已读取的资源包 `lizhiyan/pack.json` 声明角色 PreGBuffer、深度复制、ForwardLitOpaque、Outline 和按队列/距离排序的透明阶段；其 screenShadow 合同声明 X 为 FO4 sun visibility，Y 为中性的角色自阴影。该字段不能证明所有自阴影和外部投射物已被严格分离。配置 EndfieldRender.ini 的 Lighting Mode 为 host，存在太阳/环境/局部光、阴影、参考强度和色相/方向跟随参数。文件包含编译后的 DXBC、材质/纹理绑定描述和原生插件及调试符号；此前静态清点识别了皮肤、通用材质、头发、眼睛等专用 Shader 家族，以及 Diff Ramp、SDF/Mask、Shadow LUT 等输入。具体计算公式、实际 draw 顺序、光照归一化、遮挡采样与版本覆盖仍需指令分析和受控捕获确认。

研究问题：

- 独立角色绘制的接入时机、深度/遮挡和场景合成；能否保留原生 NIF、骨骼、动画、任意自定义头模与服装，而不继承固定角色 Pack。
- Host Lighting、Sun Shadow、环境光、Ramp/LUT、材质角色和输入语义；将数学模型和 Host Adapter 分离。
- 对比当前 F4SRF deferred 路径，评估 dedicated forward 与 hybrid；不为迁移而牺牲已经通过实机验证的 Face SDF。
- Exilium 的正式研究延后至 Endfield 技术路线获 Owner 认可后，届时独立建立角色、环境、色彩证据。EndfieldRace 仅为 Endfield/FO4 适配案例，不能替代 Exilium 研究，也不能证明官方两款游戏实现相同。

## 分阶段双风格研究产出约定

当前只推进 Endfield / EndfieldRace 研究；保留 Exilium 链接供后续使用，不要求同步核验、实现或建立双风格对照门禁。Endfield 先产出可验证的技术矩阵及运行时路径，后续再逐项评估 Exilium 对共享核心的复用能力和差异。

技术矩阵至少区分 Character / Environment / Color 三个域：具体目标视觉样例、来源与证据等级、共同技术、特有参数或模型、资源语义/颜色空间、FO4/CS 适配方案、性能和验证方式。环境研究包括场景材质、地形、植被、水体、天空、天气、大气、直接/间接光与反射，不仅是角色背景。色彩研究区分材质颜色、照明颜色与图像管线，使用受控曝光/光照参考，不从不同截图直接推导精确数值。只复用许可证允许的参考代码/资源；未获授权的材料只用于本地研究，公开实现采用原创或获准资源。
