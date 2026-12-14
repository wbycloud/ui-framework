# 从 GitHub 开发 Windows x64 App

**使用 `main` 的 SDK 0.10.0 开发版、框架 API 10、开发标准 10。** 应用 ABI 和包格式均为 1。已在用 API 9 的项目请同时看[迁移步骤](migration-v0.9-to-v0.10.md)。交给其他开发者或代码助手时，可直接分享[接入指令](application-upgrade-prompt.md)。

## 取得同一版工具和运行库

日常开发使用 `main`。如需精确复现 2026-12-14 的源码验证，在下方 `Set-Location ui-framework` 之后、记录版本之前执行 `git checkout --detach 120208ab3dfa3b9393e30eed234521b15f716c5b`。这个值是 Git 提交号。联验记录里的 `1ba7539b` 是本机文件清单摘要前缀，不能用于 Git 检出。

准备 x64 的 MSVC C/C++ 工具、Windows SDK、Git、CMake 3.20+ 和 Ninja。在 **x64 Developer PowerShell** 里执行以下命令。首次获取需要下载框架和两份固定依赖。已有干净检出时可以复用同一提交的依赖目录。

```powershell
git clone --branch main https://github.com/wbycloud/ui-framework.git
Set-Location ui-framework
git rev-parse HEAD
New-Item -ItemType Directory -Path .deps -Force | Out-Null
git clone --no-checkout https://github.com/lexbor/lexbor.git .deps/lexbor
git -C .deps/lexbor checkout --detach 7fb22cf5664a331d7c24b113489e566767c9c25a
git clone --no-checkout https://github.com/quickjs-ng/quickjs.git .deps/quickjs
git -C .deps/quickjs checkout --detach 2f0aa72a6b09cf69ff06399bcf9f4c083ac1a278
cmake -S . -B build/app -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/app --target framework_host uapp_pack web_counter_package passage_package palette_package ui_general_catalog_example ui_public_headers_c_test ui_public_headers_cpp_test
ctest --test-dir build/app -R '^ui_public_headers_(c|cpp)$' --no-tests=error --output-on-failure
```

将 `git rev-parse HEAD` 输出的框架提交号记入 App 的依赖清单。团队复现时在配置前执行 `git checkout --detach <记录的完整提交号>`。更新时用新构建目录重建整套文件。API 10 开发期会追加接口，只比对 API 数字无法保证某个 DLL 导出了新函数。

## 跑通一个应用

在同一 PowerShell 窗口执行。点计数按钮，确认数字增加。关闭标签，再打开同一包，确认新实例可以独立工作。默认 Light 路径不需要 WebView2、OSMesa、模型或密钥。

```powershell
& .\build\app\framework_host.exe .\build\app\web_counter.uapp
```

想检查 App 对助手公开了哪些能力，可以用下面的本地示例。它为此次检查使用新库，打印目录后退出，不调用模型。应看到 `counter.read` 和 `counter.increment`。

```powershell
$db = Join-Path (Resolve-Path build/app) ("catalog-" + [guid]::NewGuid() + ".sqlite")
& .\build\app\ui_general_catalog_example.exe .\build\app\web_counter.uapp $db
```

## 从仓库外编译自己的模块

开发时引用同一提交的 `include/ui_framework/` 和 `build/app/ui_framework_runtime.lib`。运行端将同一构建的 `framework_host.exe` 和 `ui_framework.dll` 放在一起，安装相容的 MSVC v14 x64 运行库。用同一构建的 `uapp_pack.exe` 打包。发布时另核对依赖许可和实际使用的可选后端。

下面从当前检出复制一份[潮汐手记](../examples/passage/app.c)到全新的临时项目。它复用示例适配文件和 yyjson，二者是此示例的源码依赖。自己的应用可直接按[公共头](../include/ui_framework)实现。中间文件和导入库留在打包输入目录之外，只把应用 DLL 和页面放进包。

```powershell
$fw = (Get-Location).Path
$bin = Join-Path $fw 'build/app'
$project = Join-Path ([IO.Path]::GetTempPath()) ("ui-app-" + [guid]::NewGuid())
New-Item -ItemType Directory -Path "$project/package" -Force | Out-Null
Copy-Item examples/passage "$project/passage" -Recurse
Copy-Item examples/p2_support.h,examples/p4_transactions.inc $project
Copy-Item third_party/yyjson "$project/yyjson" -Recurse
Push-Location $project
try {
    cl.exe /nologo /utf-8 /std:c11 /MT /O2 /c /DUI_FRAMEWORK_BUILD_SHARED "/I$fw/include" /Iyyjson passage/app.c yyjson/yyjson.c
    if ($LASTEXITCODE) { throw 'compile' }
    link.exe /nologo /dll /out:package/passage_app.dll /implib:passage_app.lib app.obj yyjson.obj "$bin/ui_framework_runtime.lib"
    if ($LASTEXITCODE) { throw 'link' }
    Copy-Item passage/page.html package/
    & "$bin/uapp_pack.exe" passage/manifest.ini package passage.uapp
    if ($LASTEXITCODE) { throw 'pack' }
    & "$bin/framework_host.exe" "$project/passage.uapp"
} finally { Pop-Location }
```

新项目请替换[清单](../examples/passage/manifest.ini)中的应用标识、名称、版本与模块文件名，确保包内 DLL 和 `module` 一致。清单保留 `architecture=x64`、`abi_version=1` 和 `framework_api_version=10`。导出 C 入口 `ui_app_query_v1`，在 `create` / `mount` 建立实例、在关闭时释放回调和资源。完整约定见[应用开发标准](application-development-standard.md)。

## 本次离线核对

Windows x64 在独立的 Git 文件导出目录完成默认 Release 构建，使用固定版本的本机 Lexbor 和 QuickJS-NG。仓库外项目按上述命令编译、链接、打包。通过 `ui_general_catalog_example` 分别加载仓库内的计数器、手记、色卡和仓库外的手记，四次都取得目录并正常退出。此项核对使用离屏工作区，未操作用户的主宿主。

首次外部编译缺少 `p4_transactions.inc`，已补入复制清单。首次应用合同测试仍期待旧入口能直接写入，纳入配套的 C2 测试后，公共头、应用合同、命名视图及控件等 16 项通过。另启用 OSMesa 和隔离计量组件，应用授权写入、助手对话、选区、草稿和计价等 18 项通过。两组均为本机定向回归。早期本机候选的[桌面与助手联验](validation/desktop-core-20261214.md)单独记录。

## 按应用需要接入

| 需要的功能 | 从哪里开始 |
| --- | --- |
| 窗口、菜单和控件 | [表单与布局](dialog-layout.md)、[共同控件间距](visual-design.md#控件间距)。任意类型的 App 均可用 `ui_component_set_density(component, UI_DENSITY_FOLLOW_HOST)` 跟随宿主。未选择跟随的既有组件保留原布局。 |
| 同一个包有多个入口 | [命名视图](standalone-host.md#命名视图和独立应用窗口)。用 `.\framework_host.exe palette.uapp --view reader palette.uapp` 打开[四时色卡](../examples/palette/app.c)的编辑和只读实例。运行前先进入 `build/app`。 |
| 共用聊天助手 | 普通主宿主提供[玄枢](xuanshu-chat-turns.md)，按 Ctrl+Shift+J 展开。无业务注册也能使用已就绪的普通问答。独立 `--app-window` 不启动第二份服务。自建窗口参见[原生嵌入示例](../examples/general_assistant/README.md)。 |
| 助手读取或修改业务数据 | 依次选择[只读能力和受控事务](application-capability-contract.md#当前公共接口索引)、[选区文字修改](assistant-selected-text.md)或[草稿预览与采用](../examples/palette/app.c)。由应用提供真实对象、版本、授权范围及回读，验证已提交的效果与撤销。 |

源码构建只保证提供相应入口。实际外发还需匹配的生产计量器、有效计价描述、模型配置和用户原生凭据。材料不齐时保留停止保护。隔离测试替身不能随应用发行。详见[构建与验证](build-and-validation.md)和[助手接入指南](xuanshu-general-assistant-integration.md)。
