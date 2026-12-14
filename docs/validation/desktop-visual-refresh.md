# 桌面控件实拍与交互验证

2026-12-14 · Windows x64 · SDK 0.10.0-dev / API 10

## 在自己的机器上看

按[构建说明](../build-and-validation.md)配置支持 Light 的独立宿主。下面的命令在已配置的单配置构建目录中执行。第一条构建宿主、示例包和表单示例，后两条分别打开应用窗口与独立对话框。

```powershell
cmake --build . --target framework_host framework_features_package dialog_layout_example
.\framework_host.exe --app-window .\framework_features.uapp
.\dialog_layout_example.exe
```

从右上角“…”切换浅色和深色。拖动面板标题可浮动或停靠，拖动分隔线可调宽。试着在拖动中按 Esc，再用 Tab 浏览右侧属性和下拉框。要看助手，在普通模式用 `.\framework_host.exe .\framework_features.uapp` 启动，点击右上角 AI。单独应用窗口 `--app-window` 不启动助手服务。

[独立 C 对话框实拍](desktop-visual-refresh/example-dialog.png)来自上面的 `dialog_layout_example.exe`。验证窗口关闭后要等到拥有者恢复输入，再按 Enter 重新打开。示例完成两次关闭并正常退出。

## 正式宿主 · 雾蓝

下图取自隔离配置中的正式宿主进程。核对了加载的宿主、运行库和示例，向自有窗口发送正常关闭请求，进程退出码为 0。底部“API 3 · Web 组件”由演示应用写入状态栏，当前框架的公共接口版本见[版本说明](../../README.md)。

![独立应用窗口，左侧按需树，中间十万行表格，右侧属性表单](desktop-visual-refresh/formal.png)

## 夜蓝与窄窗

下图由实窗测试驱动加载正式页面和应用包。助手在左侧，发送条件显示在输入框下方。窄窗优先给活动文档留出空间。这里仅检查了界面及输入状态，没有录入真实凭据或发送模型请求。

![夜蓝主题的聊天区、树和表格](desktop-visual-refresh/features-assistant-dark.png)

[查看 150% 夜蓝完整窗口](desktop-visual-refresh/features-dark-144.png) · [同一状态示例调整前](desktop-visual-refresh/sample-before.png) · [调整后](desktop-visual-refresh/sample-light-96.png)

“调整前”取自本轮开始时含已有改动的本地工作区。对照时可看标签标题、表头右缘、间隔行、属性区的长标签、帮助文字和滚动滑块。示例里的彩色缩略图、测试图案和 GL 三角形由应用提供。

[空工作区](desktop-visual-refresh/features-empty.png) · [紧凑窗口](desktop-visual-refresh/features-narrow.png) · [深色菜单](desktop-visual-refresh/features-menu-dark.png)

## 表单细节

| 下拉选项 | RGBA 预览 | 150% 键盘焦点 |
| --- | --- | --- |
| ![选项文字和独立箭头](desktop-visual-refresh/features-choice-light.png) | ![深色四通道调色和撤销](desktop-visual-refresh/sample-rgba-dark.png) | ![双语复选框、键盘焦点和长路径](desktop-visual-refresh/form-144-focus.png) |

字段默认按可用空间排列。需要固定宽度或标签位置时，使用 [`ui_component_set_field_placement`](../dialog-layout.md)。仅新增函数和枚举，既有字段描述结构、ABI 1 和包格式 1 保持不变。调用新函数的应用须匹配头文件、库和运行时。使用 CMake 的静态库目标会传递 `dwmapi` 链接依赖。

[WebView2 颜色选择和错误提示](desktop-visual-refresh/wv-color-picker.png) · [WebView2 异步树与缩略图](desktop-visual-refresh/wv-tree-dark.png)

## 为什么要改

| 观察到的问题 | 改动与检查 |
| --- | --- |
| 表格横向溢出时，表头压到右边的滚动条上 | [列宽测试](../../tests/component_widths.c)在 Light 和 WebView2 都复现了 12 个逻辑像素的偏差。修正后以滚动条的左缘为表头右界，并保留列宽拖动区域。 |
| 拖动分隔条时，树、表格或属性区会留下旧位置的条纹 | [停靠与重绘](../../tests/window_motion.c)按松手后的实际矩形检查预览，检查左右拖动、反向、取消和同一位置重复移动时的像素与布局次数。 |
| 键盘焦点与鼠标高亮重叠，长选项挤走箭头 | [表单布局](../../tests/component_layout.c)和[真实输入](../../tests/component_scroll_native.c)检查标签、长短选项、焦点、滚动与捕获。修复了 WebView2 中箭头图形截获点击的问题。 |
| 控件反复刷新时异步缩略图迟迟无法取图 | 同一 WebView2 用例中，重复赋值时浅色取图耗时 6938 毫秒，深色达到 10 秒上限。只在图像标识变化时更新来源后，对照为 125 和 109 毫秒，浅色图逐字节一致。[常规回归](../../tests/visual_ui.c)也检查实际缩略图像素。 |
| 诊断版页面超出轻量解析限制，部分浮动标题或颜色面板刷新时引用了不存在的控件 | 拆分脚本、合并重复规则，按实际节点更新。保留原脚本、节点及内存预算，复查页面日志和控件操作。 |

## 动效与拖动

Light 的悬停和菜单使用 120 毫秒过渡，以实际经过时间计算进度。复测时系统动画已开启。关闭动效的显式路径也做了检查，未更改用户的系统设置。

| 本机观测 | 早期对照 | 最终候选 |
| --- | --- | --- |
| 按钮移入、移出各 3 次，每次采到的不同颜色数，含起始值 | 6 至 7 个 | 每次 9 个 |
| 这 6 次采样中相邻颜色变化的最长间隔 | 44.1 毫秒 | 18.2 毫秒 |
| 右侧栏 10 次移动消息的累计处理时间，浅色 / 深色 | 183.03 / 174.54 毫秒 | 116.66 / 108.64 毫秒 |
| 右侧栏原位置重复移动触发的布局次数 | 0 | 0 |

按钮采样使用自有 Light 子窗口的 `GetPixel` 和高精度计时器。中间轮也出现过 32.1 毫秒的间隔。拖动计时统计输入处理，系统调度和负载会影响数值。这两组结果都不能换算成显示器帧率。对比实时画面与强制完整重绘，右栏伸缩、返回、松手和取消后，检查区域的差异像素均为 0。

另核对了 8 组停靠结果，覆盖左右侧栏、上下插入、合并标签、底部、调宽和 150% 缩放。每组预览外框都和实际落点一致。例如 144 DPI 下，预览与落下后的屏幕外框同为 `[958,111,1410,965]`。主窗口实测了最大化按钮命中、最小化、最大化、还原和关闭。桌面贴靠布局由 Windows 提供，具体选项受系统设置影响。

## 验证范围

从拟提交文件独立构建。下面三组结果单独统计，覆盖本次改动涉及的路径。

| 配置 | 本机结果 | 核对内容 |
| --- | --- | --- |
| Release，Light、OSMesa、WebView2 | 74 项全部通过 | 基础组 50 项、前台输入 6 项、OSMesa 面板拖动与内容 7 项、真实 WebView2 Runtime 11 项。按图形依赖分段，逐项核对 JUnit 名称。 |
| 纯原生配置 | 8 项通过，1 项跳过 | 公共 C / C++ 头、主题、嵌入布局、窗口状态。单显示器下 `ui_monitor_transition` 返回 77，保留物理双屏验证。 |
| MSVC AddressSanitizer，Light | 14 项全部通过 | 布局、输入文字、树表、像素、滚动、菜单、工作区和动态页面。 |

另用配套 DLL 单独核对表单内单行输入框。190 × 28 逻辑像素、左右内距 8、边框 1 时，96、144、192 DPI 下点击文字起点和按 Home 后的光标横坐标分别为 9、14、18 物理像素，按 End 后分别为 179、269、358。长文本滚动后移动指针，正文保持原滚动位置。直接把唯一输入框放在 body 下会触发 Light 的旧版根节点填充规则，对照采用表单容器内的控件。Windows 拒绝创建独立剪贴板窗口站，未运行涉及系统剪贴板的完整 `ui_web_text_edit`。真实中文输入法也未实测。

程序内 96、144、192 DPI 覆盖了对应的组件用例。当前物理显示器为 96 DPI。需要真实输入的用例短时激活测试桌面，执行后还原原桌面。离屏结果、逻辑 DPI 和单机用时各有适用范围。本轮没有重跑仓库全部测试或对其他应用进行人工验收。

详见[主题、尺寸与交互规范](../visual-design.md)。应用自行绘制的页面、GL 内容以及 Windows 系统控件继续使用各自的呈现方式。
