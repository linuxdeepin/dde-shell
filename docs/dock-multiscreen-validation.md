# Dock 多屏实现与验收记录

## 构建和部署顺序

1. 先构建 [dde-tray-loader #594](https://github.com/linuxdeepin/dde-tray-loader/pull/594)，安装开发包中的 `src/protocol/plugin-manager-v1.xml`。Shell 配置阶段会检查 `parent_popup`。
2. 再构建 [dde-shell #1986](https://github.com/linuxdeepin/dde-shell/pull/1986)，安装 libdde-shell 开发包、QML 模块、Dock 插件及配置。运行环境需要 Qt Wayland Compositor QML 模块。
3. 用这版共享库构建 [dde-launchpad #882](https://github.com/linuxdeepin/dde-launchpad/pull/882)。安装时同时复制 package 目录中的 metadata.json、实例 QML 和 Service QML。控制中心见 [dde-control-center #3772](https://github.com/linuxdeepin/dde-control-center/pull/3772)。
4. 同步升级或回退 Shell 和 tray loader。私有套接字改为 `dockplugin-v2`，防止旧进程错误解码新消息。原有协议 XML 的接口名和文件名保留。下游打包仍需同步确定两个发布版本的最低依赖。

## 宿主和共享库的边界

`shell/main.cpp` 读取启动参数和禁用列表，选择根插件，准备根容器和创建回调。宿主私有的 `shell/appletmanager.cpp` 负责组合插件树、翻译、初始化、实例视图及目标变化订阅。`main.cpp` 组装 DAppletManager。libdde-shell 提供加载、服务与实例协调 API，不安装管理器头文件。其他宿主可以自行组合这些 API。下面的代码要求宿主先创建 Qt 应用，并保证 manager 存活至事件循环退出。

```cpp
auto loader = ds::DPluginLoader::instance();
auto root = qobject_cast<ds::DContainment *>(loader->rootApplet());
if (!root)
    return EXIT_FAILURE;
ds::DAppletManager manager(root, [loader](ds::DContainment *parent,
                                          const ds::DAppletData &declaration) {
    return loader->reconcile(parent, declaration);
});
manager.compose({ds::DAppletData(QStringLiteral("org.deepin.ds.dock"))});
```

实际桌面还应传入所需的同级服务插件，例如启动器使用的 dde-apps。宿主退出时调用 `loader->destroy()`。每个父容器独立核对同一插件的完整目标快照。发现重复目标时保留现有视图。下线时先通知实例、递归移除子实例、移出模型，再依次延迟销毁视图和实例，保证 QML 销毁回调期间上下文仍有效。

### 插件如何使用 Panel

本轮入口适配范围为 dde-shell 内置插件和 dde-launchpad。外部项目的入口及此前已有的压测问题不在验收范围内。

- 入口直接读取 Panel.itemMaxSize、Panel.iconSize 和 Panel.geometry，并监听本面板的弹窗事件。托盘通过 DockCompositor 更新协议几何信息。Dock 持有窗口和 WaylandOutput。共享合成器解析交互来源后，DockService 只向匹配的 Panel 派发弹窗。
- 任务模型通过 TaskPanel 取得筛选和排序策略。Panel 判断窗口归属并为平台后端解析预览锚点。任务项只提交模型索引和偏移。
- 启动器的各个入口独立持有 LauncherHost、窗口模式和全屏模式的原生窗口。点击仅调用本地 host.toggle()。LauncherService 共享应用模型与 D-Bus，并协调当前入口。无来源唤起优先上次成功显示的输出，其次选主屏或其他可用入口。注销后忽略旧点击。

### Panel.screen 与 LayerShell

`DPanel.screen` 转发面板根窗口的 Qt Quick 屏幕对象和变更通知。Applet 内的独立窗口可以直接绑定 `screen: Panel.screen`。Dock 原有的 `dockScreen` 是给 C++ 使用的 QScreen 指针，在 Qt 6.8 上直接赋给 Window.screen 未能选中副屏。

下面示例适用于底部 Dock 上的独立窗口。

```qml
import QtQuick
import org.deepin.ds 1.0

AppletItem {
    Window {
        id: popup
        width: 360
        height: 420
        transientParent: null
        screen: Panel.screen
        DLayerShellWindow.scope: "example/panel-popup"
        DLayerShellWindow.keyboardInteractivity: DLayerShellWindow.KeyboardInteractivityOnDemand
        DLayerShellWindow.anchors: DLayerShellWindow.AnchorBottom
        DLayerShellWindow.bottomMargin: Panel.popupOffset + 10
    }
    TapHandler {
        onTapped: popup.visible = !popup.visible
    }
}
```

- 默认的 ScreenFromQWindow 策略从窗口取输出。Wayland 在目标输出变化时调度 LayerSurface 重建。X11 使用已有的 LayerShell 模拟层换算窗口几何。
- 启动器入口将 `Panel.screen` 绑定到本屏 LauncherHost 的 panelScreen，窗口模式和全屏模式共用该绑定。显示或布局变化时把图标映射为面板内坐标，沿停靠边加上面板居中偏移，并把位置限制在屏幕内。垂直于停靠边的 `Panel.popupOffset` 包含任务栏厚度与浮动边距，Wayland 下扣除合成器已预留的空间。全屏窗口保持四边锚定和原有排他区配置。
- 托盘的 PanelPopup、PanelMenu 和 PanelToolTip 沿用 DPanel 附属窗口及 transientParent 机制。

### 两种 QML 入口

```json
{
    "Plugin": {
        "Id": "org.deepin.ds.dock",
        "Version": "1.0",
        "ContainmentType": "Panel",
        "ServiceUrl": "DockService.qml",
        "Url": "main.qml"
    }
}
```

`ServiceUrl` 可选，使用相对插件目录的本地路径。加载器为每个插件准备一个服务。在 C++ 的 load 和 init 成功后、对外发布前，同步创建服务 QML 根对象。上下文提供 `appletService`，不绑定某块屏幕。加载失败时撤销服务初始化。实例通过 `Applet.service.rootObject` 访问共享 QML。服务首次创建后可跨越实例数为零的时段。服务退出时先销毁 QML 根对象，再执行 C++ 的 destroy。

| 模块 | 共享职责 | 每块屏幕的职责 |
| --- | --- | --- |
| Dock | DockService 管理屏幕快照、配置约束、D-Bus 和兼容输出。DockService.qml 持有 WaylandCompositor、PluginManager、缩放和 XEmbed 分派 | DockPanel 和 main.qml 维护本屏窗口、保留区、布局、缩放、拖动、菜单和显隐 |
| 托盘 | TrayService.qml 将 Surface 列表接入共享排序模型。DockCompositor 保留共享索引和弹窗归属 | WaylandOutput、TrayLayout、拖动预览和收纳弹窗跟随对应窗口 |
| 多任务和显示桌面 | 共享系统动作、KWin 特效配置和合成能力监听 | 本屏入口接收事件，调用一次系统动作 |
| 启动器 | C++ 接入应用模型和 D-Bus。LauncherService.qml 协调当前入口和快捷键回退 | LauncherHost 持有本屏窗口，LayerShell 根据锚边和边距定位。焦点、快捷键和收起清理由本屏窗口的可见性控制 |

### 托盘协议

输入发生时，服务端记录当前连接、Surface、实际输入视图、Panel 窗口、对应 wl_output 和序号。客户端以插件及条目身份保存来源。序号为零的布局更新不能覆盖已记录的输入。带父弹窗的请求继续核对父级和输出。子页保留自身的条目键。关闭、重新连接、来源对象销毁或被替换后，旧序号失效。XEmbed 移动使用真实锚点窗口和来源 Panel，过期请求返回失败。共享缓冲区取参与屏幕中的最大缩放，旧客户端所需的单份位置、尺寸和主题由兼容 Panel 提供。

## 自动化和联调

在 Deepin 23、Qt 6.8 容器中构建。Shell 使用对应的 Treeland 协议、应用管理器 API 和新版托盘 XML。以下命令中的目录名代表各仓库已经配置好的构建目录。

```bash
dbus-run-session -- xvfb-run -a ctest --test-dir build-shell --output-on-failure
ctest --test-dir build-shell -R 'frame_multitarget|dock_multiscreen|RetiredPanel' --output-on-failure
env -u DBUS_SESSION_BUS_ADDRESS QT_QPA_PLATFORM=offscreen ctest --test-dir build-tray --output-on-failure
ctest --test-dir build-launcher -R launcher_host_multiscreen --output-on-failure
ctest --test-dir build-search-plugin -R search_multiscreen_service --output-on-failure
bash tests/panels/dock/docktests/switch-modes.sh
```

最后一条命令运行已安装的 dde-shell。需要 dbus-run-session、gdbus、xvfb-run、可发现的插件和 DConfig 元数据。脚本创建临时 HOME，打印日志目录，结束时只停止自己启动的 Shell。Qt offscreen 缺少 X11 和 Wayland 窗口监视器，该脚本显式排除 TaskManager。

| 检查 | 观察结果 |
| --- | --- |
| Shell 全量 CTest | 311 项通过，0 项失败。原有 GlobalsRoundTrip.UnderscoreStaysLiteralWhenUnescaping 被禁用 |
| 双输出服务 | 实际插件在两个虚拟输出下循环 100 轮，核对实例复用、旧配置写入、唯一合成器及销毁 |
| 双输出 Shell 进程 | 运行 10 轮 2 → 1 → 2 → 0，40 次属性写入及回读成功。共创建 61 个 Panel，回收 60 个，最终只保留 1 个。另行验证切换前后 Launcher1.Show、Visible、Hide |
| X11 进程 | Xvfb 下启用 TaskManager，40 次模式切换成功。Qt 在该环境只报告 1 个逻辑输出，共创建 41 个 Panel，回收 40 个 |
| 托盘 | loader 的 5 项 CTest 全部通过。Shell 的 Wayland 回环测试使用真实协议客户端和服务端，覆盖错屏、过期序号、重复关闭、子页迁移、重连及 XEmbed 失败回调 |
| 两端联调 | 真实 trayplugin-loader 接入 DockService 的套接字并加载 libdatetime.so。WAYLAND_DEBUG 显示只创建一个 datetime Surface，在所有屏幕模式收到两路 wl_output 的 geometry。切换时保留上一份主题与位置，没有下发临时默认值。日历数据服务未安装，未核对农历内容 |
| Panel.screen | frame_panelscreen 验证首次绑定副屏、换屏、替换根窗口和断开旧窗口通知 |
| 启动器与实际 Panel 联调 | 临时测试包通过真实 LauncherHost.toggle() 验证双输出归属、窗口独立性、全屏四边锚定和快捷键回退。Qt offscreen 无合成器，验证输出及 LayerShell 参数。另在 Xvfb 的 1280×1024 屏幕测量 610×480 窗口，停靠上、右、左、下时左上角分别为 (636,58)、(612,508)、(58,508)、(636,486)，与 48 像素任务栏间距均为 10 像素 |
| 启动器 | 19 项 CTest 全部通过。双输出测试验证独立窗口、居中、四边停靠、边界限制、同屏收起、移除后的迟到点击和快捷键回退 |
| 控制中心 | 两个代理对接实际 DockService，检查配置同步、旧接口和无效值。未运行完整控制中心界面 |

实测修复了两处进程崩溃。一次来自销毁托盘时重新查询失效的 Panel 上下文，另一次来自旧布局对象销毁后执行的延迟检查。回归测试分别检查视图先于实例销毁，以及复用同一内存地址后旧回调不得触发新对象的布局信号。弹窗的延迟清理也改用窗口自身的 Timer。

### 环境差异

容器的 Qt 和 DTK 较旧，Shell 联调构建副本暂时移除不支持的 Accessible.id，启动器副本另使用上游 DTK 的 dpinyin.cpp 支持 firstLetters 的无声调重载，并适配一处 fillMode。loader 使用上游 dconfig2cpp，生成头在容器内临时使用当前线程。这些临时改动均未提交。软件渲染环境有图标主题和 EGL 警告，不能据此判断真机视觉效果。

## 需求跟踪和剩余验收

| 设计编号 | 已核对 | 仍需验证 |
| --- | --- | --- |
| R01–R03、D01–D03、D06–D07 | 三态、实例差量、设置同步和本屏尺寸提交 | 边缘停留取消、菜单抢占、保留区及拔屏中断拖动 |
| R04 | 启动器窗口独立、键盘回退、失效点击 | Treeland 真实焦点和跨屏点击 |
| R05、R07 | 系统动作共用后端，入口随 Panel 增删 | Treeland 和 KWin 各屏预览内容、进入退出及桌面恢复 |
| R08–R09、T01–T05 | 排序去重、旧接口歧义、拖放提交、冲突和离线恢复、布局隔离 | 零输出冷启动先到的插件、跨区断电恢复、双屏并发拖动、时间与右侧开关组合 |
| R10–R12、D05、D10 | 任务模型筛选、分组、窗口归属及 X11 单输出重建 | 真实窗口跨屏、遮挡和全屏、原生 ID 复用与过期菜单 |
| R13、T06–T08 | Surface 替换、Quick 子页迁移和陈旧请求拒绝 | 卡片乱序重连、真实网络子页、歧义配对及焦点竞争 |
| R14 | 配置键、策略代理以及 D-Bus 回读 | 管控项隐藏、禁用和恢复的整套控制中心 UI 验收 |
| R15–R16、D04、D08–D09 | 目标增删、同键复用、禁用及恢复 | 同 UUID 换屏、真实热插拔、复制加扩展、混合 DPR、旋转和加载故障恢复 |
| R17 | 100 轮服务测试与两种后端的 40 次进程切换 | 真机长时间运行，对比单屏和多屏的内存、CPU、图形资源与交互时延 |
