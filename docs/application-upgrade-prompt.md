# 应用项目接入当前API10的提示词

2026-12-14 更新。新建 App、升级旧 App 或委托代码助手时可复制下方文本。先看[从零编译与仓库外打包](app-quickstart.md)，再按所需能力查阅[开发标准](application-development-standard.md)、[助手接入指南](xuanshu-general-assistant-integration.md)与[迁移说明](migration-v0.9-to-v0.10.md)。

## 分享与版本选择

新 App 从框架仓库默认分支 `main` 获取当前开发源码，记录实际提交。已有 App 从 API 9 升级时使用同一入口。使用维护方单独分发的二进制 SDK 时，按该包的清单配套使用头、导入库、DLL 和宿主。

## 可直接分享的当前提示词

```text
请按本项目的实际需求完成 Windows x64 应用的 API 10 接入或升级，验证并更新应用文档。下面的助手业务能力、可撤销编辑、专业角色和自建宿主均按需接入。普通 .uapp 共用正式主宿主的聊天入口，无须另建助手或注册与业务无关的读写能力。

框架源码仓库为https://github.com/wbycloud/ui-framework。
直接克隆仓库默认分支 main。目标是 SDK 0.10.0 开发版、框架 API 10、开发标准 10，应用 ABI 1、入口 ui_app_query_v1、包格式 1。

1. 先读 docs/app-quickstart.md。用 git rev-parse HEAD 记录实际提交。核对 CMake 0.10.0、ui.h 的 UI_FRAMEWORK_API_VERSION 10u 和清单的 framework_api_version=10。从同一提交构建公共头对应的 ui_framework_runtime.lib、ui_framework.dll、framework_host.exe、uapp_pack.exe 及应用。依赖锁定 2026-12-14 这版实现时，源码提交为 120208ab3dfa3b9393e30eed234521b15f716c5b。

2. 阅读README.md、docs/application-development-standard.md、docs/application-capability-contract.md当前索引、docs/migration-v0.9-to-v0.10.md、docs/build-and-validation.md、docs/xuanshu-general-assistant-integration.md及include/ui_framework实际公共头。旧API10只读头和后续P4/P5/通用助手独立头有具体差异，按所需接口迁移。

3. 盘点应用窗口、文档、业务对象、资源、线程和关闭路径。保留现有业务和数据。按需使用 docs/standalone-host.md 中的命名视图、docs/dialog-layout.md 中的字段布局和 docs/visual-design.md 中的间距。--app-window 是仅挂载应用的窗口。普通主宿主和所有标签共用玄枢。

4. 在create/mount适用阶段登记稳定资源、open_epoch、真实revision及Schema。对象ID使用稳定十进制字符串。read用capability.h的register/bind/prepare/dispatch/complete/get_result/forget，结构完整size/version=1。元数据注册时复制，应用持有callback/user_data至注销完成。严格Schema及预算以公共头为准。

5. 普通菜单、Light输入、表单和共同组件使用capability_ui/inputs/forms/component_inputs的对应绑定。v2结构按头设version=2，独立绑定/P4结构按version=1。程序页面消息、source字符串或角色文本均不能授予人工来源。迁移后同一能力保持单一目录和执行器。

6. 需要写能力时沿capability_edit.h的P4事务、真实效果/回读、revision及transaction/undo回执实现。UNKNOWN保持原门和错误。取消请求、终态及最终保存分别判断。危险审批、具体有限计划和后续撤销按相应可信确认合同处理。

7. 用ui_ai_agent_profile_register登记复制的专业说明和允许能力。实际权限取APP角色、目标、根范围及能力描述交集。Profile中只列本APP已存在且适用的能力。浏览器state是完整顶层对象，正文使用browser.body；模型后继结果按明确选择的顶层字段过滤。

8. 正式宿主使用ai_assistant.h的catalog/propose/get/get_disclosure/control。APP提供能力和业务，不调用宿主私有实现。实现独立宿主时按接入指南先create Service并在open前enable通用策略，等待READY和P4/Coordinator可用，继续UI poll，关闭至允许destroy。每个根策略的次数/期限/费用取具体配置。

9. 按 docs/xuanshu-chat-turns.md 区分问答和实际读写。普通追问可显示并移除最近最多三轮文字引用，带应用对象、附件或动作时不自动带入。检查发送前可见范围、固定实例、host/open epoch、revision 和可信交互。选区修改参考 examples/passage 和 docs/assistant-selected-text.md，只读与可撤销预览参考 examples/palette。采用或授权具体动作时检查展示版本、回执、回读和撤销。失效、解绑或切换对象不继承旧授权。

10. worker只通过app_data等复制接口将稳定ID和数据交付UI线程。complete必须对应执行者真实退出，运行中的cancel继续等待。get_result借用至forget，capability分配用ui_capability_release，Service/图/Profile分配用ui_ai_release。外部UI回调按application.h的enter/leave scope保护。资源注销、UI解绑、调用及callback全部排空后才可卸载。

11. 手动接管先停止新冲突派发，等待网络/业务/P4、图保存和所属引用排空后才报告可手动操作。交回AI重新核对身份和revision。重开只恢复记录，旧授权和执行保持失效。请求数、期限、费用及计量由宿主同一根账本控制，覆盖所有专业续轮。

12. 从examples/general_assistant/README.md、examples/web_counter/README.md开始，再读examples/stateful_components/README.md及apps/browser/README.md。例子只代表其实际能力。浏览器九项导航/设置副作用、完整EDA及其他未接入业务依实际范围另案。私有测试可信事件、替身及注入接口只用于隔离验证。

13. 在独立目录编译、打包，在匹配宿主中加载、执行一次可观察操作、关闭卸载并重开。按实际接入能力核对多实例隔离、版本失效、取消、回读和撤销。测试数据和生产数据分开，分别报告实测与未验项目。

14. 更新本APP README、SDK/API/标准/源码及文件身份、迁移和验证记录。交付实际支持、未接入能力、失败与未验项。构建、人工和真实服务请求各需相应授权。本提示词不授予凭据访问、Provider请求或真实验证包执行权限。
```

## 历史版本

维护旧项目时，可查阅 [API 9 时期的原始接入指令](https://github.com/wbycloud/ui-framework/blob/b6a36fee3f4c1a73818cdb01ea7271ad5abd30db/docs/application-upgrade-prompt.md)。
