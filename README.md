# HUNTERLINK / 猎域中枢

HUNTERLINK 是为 Windows 版《怪物猎人：世界》制作的 Stracker’s Loader 原生模组平台。它把准星、屏幕朝向攻击、一触采集、自动拾取和物品袋整理集中到一个 DLL 与游戏内配置面板中。

**当前版本：** `0.5.9-dev`
**目标游戏构建：** Monster Hunter: World Iceborne `421810`
**图形模式：** DirectX 11

[下载 Releases 中的安装包](https://github.com/thy990316/MHW-HunterLink/releases) · [查看版本记录](CHANGELOG.md) · [第三方声明](THIRD_PARTY_NOTICES.md)

## 管理界面

下图由项目自带的 DX11 调试器捕获，展示左侧功能分类、模块开关和齿轮入口。面板以 Dear ImGui 在 DX11 Present 流程中绘制。

![HUNTERLINK 管理界面的采集与物品分类](docs/images/hunterlink-modules.png)

左侧按大类组织功能。点击模块行右侧开关可即时启停，齿轮进入该功能的参数页。主题切换与“设置”入口位于左下方。设置页管理平台快捷键、界面缩放、透明度、窗口尺寸和本地聊天提示。点击“保存全部模块配置”后写入插件目录中的 `HunterLink.ini`。

## 前置需求

- Windows x64 版《怪物猎人：世界》及 Iceborne，当前原生模块适配并验证于 `421810` 构建。磁盘 PE 时间戳为 `0x66D13CB6`。
- 已安装并能正常加载插件的 [Stracker’s Loader](https://www.nexusmods.com/monsterhunterworld/mods/1982)。HUNTERLINK 不包含或替换加载器。
- 游戏使用 **DirectX 11**。DX12 模式不提供本项目的 DX11 配置面板。
- 运行时不需要 SharpPluginLoader、.NET 或 WebView。Zig 仅用于从源码构建。

游戏更新后请先确认版本兼容性。采集和物品模块在运行时检查游戏构建与关键地址，校验失败时保持关闭。其他构建不属于当前支持范围。

## 安装

1. 从 [Releases](https://github.com/thy990316/MHW-HunterLink/releases) 下载 `HunterLink-v0.5.9-dev-*.zip`。
2. 退出游戏，将压缩包内的 `nativePC` 文件夹合并到包含 `MonsterHunterWorld.exe` 的游戏根目录。
3. 确认文件位于以下位置。

```text
<游戏根目录>/nativePC/plugins/HunterLink.dll
<游戏根目录>/nativePC/plugins/HunterLink.ini
<游戏根目录>/nativePC/plugins/textures/*.png
```

4. 启动游戏，并确认使用 DX11 模式。游戏中按 F9 打开 HUNTERLINK。

**升级时保留已有的 `HunterLink.ini`。** 新包中的配置是默认示例，覆盖它会重置个人设置。通常退出游戏后替换 `HunterLink.dll` 即可，若更新包包含新的纹理，再合并 `textures` 文件夹。

如果仍安装旧版 `ScreenCrosshair.dll` 或独立的 `CameraFacingAttack.dll`，请停用或移除旧插件，避免功能重复。HUNTERLINK 已集成 E 键采集动画加速，建议关闭单独的 `quick_gathering.dll`，避免重复处理。

## 功能与默认按键

| 功能 | 默认状态 | 默认按键 | 说明 |
| --- | --- | --- | --- |
| 准星系统 | 开启 | F8 | 切换准星显示。支持七种几何样式和透明 PNG。 |
| 准星样式 | — | F10 | 循环切换准星样式。 |
| PNG 准星 | — | F11 | 切换到配置中指定的透明 PNG。 |
| 刷新图片 | — | Insert | 重新读取当前 PNG 文件。 |
| 屏幕朝向攻击 | 开启 | F6 | 攻击输入期间将猎人水平朝向与镜头方向对齐。默认左键、右键触发，可在战斗齿轮页调整。 |
| 一触采集 | 关闭 | F1 | 先按游戏原版交互键并完成首次原版动作，再补完同一采集点的剩余次数。走近或出现提示不会自动开始采集。 |
| E 加速采集 | 开启 | E | 按住时加速正在进行的已验证采集动画，松开后恢复。不会自行开始采集，也不会额外消耗采集次数。 |
| 自动拾取 | 关闭 | F2 | 只处理游戏当前选中的有效提示和原版近距离目标，不扫描或吸取远处物品。 |
| 物品袋整理与补充 | 关闭 | PageDown | 恢复本次区域开始时记录的道具袋和弹药袋状态。 |
| 重新记录背包状态 | — | Ctrl + PageDown | 将当前道具袋和弹药袋内容重新设为本次整理基准。 |
| 打开配置平台 | — | F9 | 显示或隐藏游戏内管理面板。 |

除面板按键外，各功能快捷键都能在对应模块的齿轮页修改。平台内重复按键会提示冲突并阻止保存。与其他 MOD 的按键冲突需要分别检查。

### 一触采集

一触采集保留玩家的第一次原版交互动作。模组确认该动作已实际获得物品后，才继续同一个目标的剩余次数。已验证的有限多次采集点包括植物、矿脉和骨冢。取消动作、切换目标、物品袋已满或原生请求拒绝时会停止。剥取保留原版流程。

同时开启自动拾取时，一触采集优先处理采集点，自动拾取仍可独立处理其他已勾选类别。

### 自动拾取

自动拾取只使用游戏当前选中的原生交互提示和近距离标记。可在自动拾取齿轮页分别选择怪物掉落、痕迹、采集点与地面物品、虫点。营地、帐篷、NPC、机关、剥取及没有物品的交互由原版处理。

### 物品袋整理与补充

启用后，模块在进入可操作区域时记录道具袋和弹药袋基准。PageDown 恢复基准，Ctrl + PageDown 更新基准。整理会改动物品袋、弹药袋及物品箱内容，使用前请备份存档。

## 配置与图片

- F9 打开管理面板。显示、战斗、采集与物品等分类中的模块行提供开关和齿轮参数入口。
- 面板修改即时生效。点击底部“保存全部模块配置”后写入与 DLL 同目录的 `HunterLink.ini`。
- 本地聊天提示只显示在本机游戏界面，不会发送联机聊天消息。可在“设置”页关闭全局提示或面板开关提示。
- 透明 PNG 放在 `nativePC/plugins/textures/`。准星齿轮页可选择文件、调整宽度和旋转，并重新加载图片。图片模式沿用 PNG 自身透明通道。
- `config/HunterLink.ini` 是源码仓库中的默认配置示例，不是当前安装实例的个人配置。

## 常见问题

### 按 F9 没有面板

确认 DLL 位于 `nativePC/plugins`，Stracker’s Loader 已加载，游戏运行在 DX11 模式。检查 `HunterLink.log` 是否有 `HUNTERLINK initialized in the game DX11 render path.`。若正在使用其他覆盖层或输入类 MOD，可暂时停用后再试。

### 采集或物品模块没有生效

确认游戏为 Iceborne `421810` 构建，并查看 `HunterLink.log` 中的原生模块初始化和版本校验记录。非目标构建会关闭相关原生模块。自动拾取要求游戏本身已经选中有效提示，一触采集要求玩家先执行原版交互动作。

### E 加速没有生效

检查“E 加速采集”是否启用。启动日志应包含 `Animation-layer update hook active.`。E 只影响已开始且通过目标校验的采集动画。

### 发送日志进行排查

日志位于 `nativePC/plugins/HunterLink.log`。日志可能包含运行状态、地址和任务阶段等诊断信息。公开反馈前请先检查并遮盖不希望公开的内容。

## 从源码构建

需要 Windows x64、PowerShell、Python 3，以及网络访问以下载锁定版本的 Zig。MinHook、Dear ImGui 和界面参考代码随源码提供。

```powershell
.\scripts\SetupDependencies.ps1
.\scripts\Build.ps1
.\scripts\Package.ps1
```

`SetupDependencies.ps1` 下载 Zig `0.14.1` 并校验 SHA-256。`Build.ps1` 编译 x64 DLL 和 DX11 调试宿主，运行配置、屏幕朝向、采集生产路径、PE 和加载入口测试。可选地传入本机游戏程序进行静态预检。

```powershell
.\scripts\Build.ps1 -MhwExecutable "<游戏根目录>\MonsterHunterWorld.exe"
```

静态 PE 预检和自动化模拟测试不等同于对所有任务、采集对象、显卡驱动及其他 MOD 组合的实机验证。

## 许可与致谢

HUNTERLINK 按 GNU GPL v3 分发，详见 [LICENSE](LICENSE)。第三方源码、适配内容及各自许可见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。采集实现及测试边界另见 [采集策略与诊断记录](docs/gathering-policy-v4.md)。
