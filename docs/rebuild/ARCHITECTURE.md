# 架构与产品目标

## 1. 产品定位
F4SRF（暂定）是面向 Fallout 4 的风格化渲染扩展，基于 Community Shaders，不是独立游戏渲染器。第一批参考风格为 Endfield 和 Exilium。最终覆盖角色、场景、色调与后处理。以原创/获准资产和公开技术原理实现视觉逼近，不宣称已获得两款游戏完整专有 Shader 或保证像素级一致。

## 2. 总体设计（候选，待干净上游验证）
- Upstream Integration：上游 Feature 生命周期、Shader Injection、原生 deferred pipeline、版本适配与 ABI。
- Rendering Core：Actor Identity、Material Resolver、Resource Binding、Draw-local/Per-pixel Transport、生命周期、有效性与安全回退。
- Material Models：Face SDF、Hair NPR、Skin/SSS、Cloth/Leather/Metal、Eye、角色阴影、描边、特殊透明/绒毛等。优先共享数学与资源契约，必要时允许风格专用模型。
- Style Profiles：选择各材质模型、纹理/参数/Ramp、光照权重、阴影与色彩响应。Native、Endfield、Exilium、Custom；不将原先全局 Toon/Hybrid 当作产品架构根节点。
- Environment：后续场景材质、地形、植被、水体、天气、天空、间接光和体积效果，优先复用上游。
- Color Pipeline：材质色彩、光照色彩、图像色彩，贯穿全程。
- Composition：统一 HDR 光照、遮挡、反射、曝光、雾效和后处理；避免双重着色或重复 tone mapping。

## 3. 独立身份与职责
Material Role（部位语义）、Material Profile（作者资源/参数）、Material Instance（具体实例）、Shading Model（算法）、Style Profile（模型与参数组合）、Actor Ownership（作用范围）、Render Queue（绘制路径）不可混用。NIF Shape-scoped NiStringExtraData 是已在 OG 验证的作者声明机制，旧 ENMS.Profile 是角色选择器而不是完整 Profile ID；新键名与 schema 尚未冻结。优先明确 opt-in、默认 Native、未知/缺失/冲突/不兼容资源回退；不以 Shinano 名称或纹理文件名作为生产身份。兼容历史声明是否有必要待定。
每类材质只有一个明确的主漫反射/风格阴影决策来源；旧的通用 N·L、双层阴影、Refined Bands 不得重新覆盖 Face SDF 等专用决策。真实几何遮挡、场景阴影、间接光与艺术阴影分开处理。Hybrid/PBR/NPR 权重由模型和风格决定。未适配对象保持 Native，而非默认强制全局 NPR。
生产着色不得依赖诊断开关、日志探针或临时 albedo 标记。

## 4. GPU 数据与资源契约
从最新上游审查实际资源占用、Shader Reflection、宿主分配、绑定、写掩码、清除/混合、采样、原生/注入 Shader 切换和 cache identity。区分 Draw-local 角色、材质参数/纹理与每像素光照决策；按真实消费者需要设计跨阶段数据。Immediate 与 Command-Recorded 必须对应同一 Geometry，录制值正确冻结，动态头骨/参数具有明确刷新策略；不保留未验证的裸指针、不引入无界每 Draw 分配或 GPU 同步等待。独立资源或版本化共享协议均可作为候选，按实证选择；不因不存在现成接口而反复阻断，也不盲目挤入旧 Lane/RT7/t70 或 Material Class ID。明确所有消费者、碰撞、默认值、功能关闭、版本/缓存和混合版本风险。允许合理扩展框架自有 ABI；原生布局修改、新 RT 或共享协议需具体论证。
角色资源与风格切换分离；允许实时切换参数，纹理/变体/录制数据切换须证明生命周期安全，必要时重启或明确刷新。Native 应恢复未启用本框架的上游行为。

## 5. 双风格与材质能力
Face：作者阈值图、真实动画 Head Forward/Right/Up、头部平面光向、左右 UV 采样、阈值/柔化、实际主光和遮挡协调。角度归一化必须匹配生成契约；UV 非对称不得强行镜像；验证相机环绕与头部转动。
Hair：方向性/各向异性高光、Diffuse/Specular Ramp、切线或独立高光法线、发片及刘海阴影，透明路径独立评估。
Skin：稳定肤色、面部身体一致性、柔和阴影、SSS 与物理光照协调。
Cloth/Leather/Metal：分材质漫反射、粗糙度、反射、金属与织物响应，保留质感。
Eye：MatCap、虹膜/角膜、作者高光遮罩、视差等后续；旧 B3A 程序化高光未通过生产视觉验收。
Outline/Character Shadow：角色轮廓、刘海投影、自阴影、透发眉眼等独立能力；验证遮挡和透明合成。
共同技术并不意味着两款游戏具体参数或原版实现相同。先在同一测试资产下验证 Native 与 Endfield 模型/参数切换；Exilium 在后续阶段独立研究及适配。风格特有资源按需提供，不保证任意资产不经适配即可复刻。

## 6. 色彩管理（核心，不是最后加滤镜）
Material Color：线性基础色、材质阴影色、高光色、Ramp、纹理颜色空间；数据纹理（SDF/Mask）不走 sRGB。
Lighting Color：太阳/局部光、天空光、环境/间接光、光照强度、角色与场景统一。
Image Color：HDR 工作空间、曝光、白平衡、tone mapping、highlight roll-off、对比、饱和度、色彩曲线、LUT、Bloom。先查清 FO4 与上游实际管线及 SDR/HDR 输出，避免重复 gamma、曝光或 tone mapping；不以全屏滤镜替代材质光照修复。角色阶段保持中性可重复基准，同时设计和按需验证色调；完整场景风格和全局分级后续实施。
Style Profile 可包含 Character / Environment / Color 子配置；全局预设一键选定三者，允许独立选择和自定义。分模块选择可能形成非目标游戏组合，应明确为自定义。实际色彩曲线与参考素材测量待研究，不能预设两款游戏固定冷暖倾向。

## 7. 性能与兼容
目标版本由上游实际支持范围及用户需求确定（OG、NG、AE、后续最新）；每个版本区分编译/ABI/真实运行证据。保持其他 Community Shaders Feature 和非 opt-in 场景行为。记录 GPU 时间、帧时间分位、VRAM、变体/缓存、资源成本；以真实对照测量确定预算。工具版本遵循项目实际最低/强制锁定，非强制补丁版本差异不单独阻断。

## 8. 双风格产品合同与切换边界（2026-12-04）

本节强化第 1、5、6 节已经确定的目标，不取代此前的通用材质/身份、安全回退及色彩管理契约。

### 不可缩减的产品范围

- Endfield 与 Exilium 是并列的长期参考风格，但采用 Endfield-first 实施顺序。先建立并验收终末地角色、环境、全局色调/后处理的参考与实现；少前2后续独立建立证据并验证复用。不能以一种风格的效果替代另一种的最终验收，也不要求两者同步交付。
- 完整目标包括 Face、Skin、Hair、Eye、Cloth/Leather/Metal、角色阴影、轮廓和透明等角色材质，以及世界建筑、道具、地形、植被、水体、天气、天空、大气、太阳与局部光、间接光、反射、色调与后处理。角色优先不等于环境保持 Native 为最终目标。
- 以通用 NIF/材质/角色定制为重要设计目标，不绑定单一种族、固定角色模型或第三方 Pack。允许作者提供必要的材质声明、Ramp、遮罩与其他资源；不承诺任意模型无适配即获得同等效果。

### Shared Core 与 Style Profile 的职责

| 层 | 框架共享职责 | 风格可选职责 |
|---|---|---|
| Host / Environment Adapter | FO4/CS 的光源、天气、遮挡、摄像机、深度、环境照明与 HDR 输入契约 | 各风格对环境输入的归一化、响应曲线与参考参数 |
| Rendering Core | 角色与材质身份、资源/状态生命周期、Shader 编译/绑定、回退、兼容、性能、诊断 | 选择已支持的 Shading Model 与适用材质范围 |
| Character | 可复用 Face SDF、Ramp 查询、漫反射/高光/环境光、遮挡协调、轮廓及透明基础 | 各部位 Ramp/LUT、颜色、明暗响应、权重、高光形状；证据支持时使用专用模型 |
| Environment | 可复用场景材质、光照、天气、地形、水、植被、大气与合成 | 各风格的环境材质、光照、雾、反射及艺术响应 |
| Color | 线性/HDR 数据契约、颜色空间、曝光与最终合成 | 风格化材质/照明颜色、曝光/色调映射策略、LUT、对比、饱和度等 |

候选顶层配置 Native / Endfield / Exilium / Custom：一键选择 Character、Environment、Color 的一致组合，并允许分模块独立切换或自定义。混合风格组合标记为 Custom。共享同一技术不等于强制使用同一公式；必要的风格专用算法应通过可选择模块表达，不得复制整个渲染核心。色彩差异不是只能用全屏滤镜实现；材质、照明和图像色彩分别处理。具体两种风格差异必须通过可复核参考研究确定，不预设某款游戏固定冷暖、亮度或精确公式。

切换须验证参数/纹理/变体与录制数据的生命周期，能实时更新的实时更新，其他明确刷新/重启要求；Native 恢复框架关闭时的上游行为。此处描述产品合同，不冻结 JSON/TOML schema、GPU ABI 或尚未实现的 UI。

## 9. 角色着色器重建与引擎适配（架构研究方向）

以公开渲染分析、合法可用参考和实测证据为基础，独立重建两种目标风格的角色及环境着色模型。优先提炼共享的数学模型和材质契约，通过 FO4/Community Shaders Host Adapter 驱动，而非仅靠不断调节原生光照滑块或复制商业 Shader/资源。

近期 EndfieldRace v1.4 本地研究表明，独立 Character PreGBuffer、Forward Lighting、Outline、透明和 Host Lighting Adapter 是值得评估的实际 FO4 参考方案（见 RESEARCH）。该方案与 F4SRF 当前 deferred 路径不同，但不是选型结论。后续比较：

- Deferred Injection：复用原生 NIF、骨骼、动画和 CS 光照合成；关注跨阶段像素身份、资源寿命、重建/扣除和重复着色。
- Dedicated Character Forward：可在角色着色阶段直接访问材质纹理、Ramp 与 SDF；重点研究是否能复用原生 NIF/动画提交，正确接入深度、场景阴影、局部光、SSGI/SSS、雾、透明、motion vectors、upscaling/HDR 等，不默认照搬独立 Mesh Pack。
- Hybrid：按真实材质/功能需要组合 Deferred 和专用 Pass，要求确定唯一贡献所有权、合成顺序及原生回退，不重复照明。

三种路线保持候选，以可运行最小垂直切片、视觉质量、角色定制兼容、性能、版本与维护成本选型；Community Shaders 仍是当前框架宿主，不要求所有功能都修改原生 DFLight/DFComposite。保留 V4-09/V4-10 已有工作为实验基线，迁移时复用经过验证的算法与契约，不擅自推翻或承诺全量重构。

## 10. Endfield-first 实施边界（Owner 确认）

近期优先利用已有 EndfieldRace v1.4 的 FO4 适配案例建立经实测的通用渲染路径。先研究真实输入、算法与接入，比较 Deferred / Dedicated Character Forward / Hybrid，保留原生 NIF/动画/定制兼容目标，逐步完成终末地角色、环境、色彩及合成。不得因等待少前2研究、双风格视觉矩阵或第二套配置而阻塞终末地阶段。

当前只要求可复用的技术边界：宿主适配、材质身份、资源管理、共享着色数学、色彩管线与 Style Profile 不硬编码为单一游戏的不可扩展核心；允许先实现 Native / Endfield 与有证据支持的配置。不提前冻结 Exilium 的算法、参数、资源格式或实现空壳作为已支持功能，也不要求当前就有可用的 Exilium 预设。

终末地技术路线获得 Owner 视觉与工程认可后，再启动 Exilium 独立研究。逐项判定已有技术可直接复用、需要参数/资源变化、需要扩展共享模型或需要独立风格模型。若证据表明路线不适用，允许合理调整接口或专用实现，而不是强行假设两款游戏相同。最终双风格、角色与环境及独立色彩选择的产品范围保持不变。
