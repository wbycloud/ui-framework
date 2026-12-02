# 应用项目接入当前API10的提示词

2026-11-12。供APP开发者或代码助手使用，覆盖统一能力、受控事务和通用助手接入。公共接口基于SDK 0.10.0开发版、API10、标准10、ABI1、包1。当前同API10后续扩展与匹配材料见指南。[接入指南](xuanshu-general-assistant-integration.md)、[迁移说明](migration-v0.9-to-v0.10.md)

## 分享与版本选择

新 App 从框架仓库默认分支 `main` 获取当前开发源码，记录实际提交。已有 App 从 API 9 升级时使用同一入口。使用维护方单独分发的二进制 SDK 时，按该包的清单配套使用头、导入库、DLL 和宿主。

## 可直接分享的当前提示词

```text
请完成已授权APP的当前API10接入。先核对目标源码/SDK和实际应用，再最小实现、验证并更新应用文档。

框架源码仓库为https://github.com/wbycloud/ui-framework。
直接克隆仓库默认分支 main。目标是 SDK 0.10.0 开发版、框架 API 10、开发标准 10，应用 ABI 1、入口 ui_app_query_v1、包格式 1。

1. 用 git rev-parse HEAD 记录这次接入的提交。核对 CMake 版本 0.10.0、公共头 ui.h 的 UI_FRAMEWORK_API_VERSION 10u、应用清单的 framework_api_version=10；从同一提交构建并配套使用公共头、ui_framework_runtime.lib、ui_framework.dll 和 framework_host.exe。

2. 阅读README.md、docs/application-development-standard.md、docs/application-capability-contract.md当前索引、docs/migration-v0.9-to-v0.10.md、docs/build-and-validation.md、docs/xuanshu-general-assistant-integration.md及include/ui_framework实际公共头。旧API10只读头和后续P4/P5/通用助手独立头有具体差异，按所需接口迁移。

3. 盘点本APP的业务数据、UI、文件格式、资源、能力、线程和关闭路径。把已接入、缺失及本次改动列清。保留现有算法和数据，UI、菜单、工具、快捷键与AI复用真实业务函数。普通APP复用正式宿主现有Service、Provider、确认、计量和存储。

4. 在create/mount适用阶段登记稳定资源、open_epoch、真实revision及Schema。对象ID使用稳定十进制字符串。read用capability.h的register/bind/prepare/dispatch/complete/get_result/forget，结构完整size/version=1。元数据注册时复制，应用持有callback/user_data至注销完成。严格Schema及预算以公共头为准。

5. 普通菜单、Light输入、表单和共同组件使用capability_ui/inputs/forms/component_inputs的对应绑定。v2结构按头设version=2，独立绑定/P4结构按version=1。程序页面消息、source字符串或角色文本均不能授予人工来源。迁移后同一能力保持单一目录和执行器。

6. 需要写能力时沿capability_edit.h的P4事务、真实效果/回读、revision及transaction/undo回执实现。UNKNOWN保持原门和错误。取消请求、终态及最终保存分别判断。危险审批、具体有限计划和后续撤销按相应可信确认合同处理。

7. 用ui_ai_agent_profile_register登记复制的专业说明和允许能力。实际权限取APP角色、目标、根范围及能力描述交集。Profile中只列本APP已存在且适用的能力。浏览器state是完整顶层对象，正文使用browser.body；模型后继结果按明确选择的顶层字段过滤。

8. 正式宿主使用ai_assistant.h的catalog/propose/get/get_disclosure/control。APP提供能力和业务，不调用宿主私有实现。实现独立宿主时按接入指南先create Service并在open前enable通用策略，等待READY和P4/Coordinator可用，继续UI poll，关闭至允许destroy。每个根策略的次数/期限/费用取具体配置。

9. 默认历史不选，固定任务绑定实例、host/open epoch、revision及scope。查看旧任务、当前配置和新草稿分离。初始模型请求与后续具体有限计划分别完整展示。run/hash、代次、实际文字、布局及末次回调后的条件共同决定资格。隐藏、失败、旧代次或解绑PENDING使旧资格失效。

10. worker只通过app_data等复制接口将稳定ID和数据交付UI线程。complete必须对应执行者真实退出，运行中的cancel继续等待。get_result借用至forget，capability分配用ui_capability_release，Service/图/Profile分配用ui_ai_release。外部UI回调按application.h的enter/leave scope保护。资源注销、UI解绑、调用及callback全部排空后才可卸载。

11. 手动接管先停止新冲突派发，等待网络/业务/P4、图保存和所属引用排空后才报告可手动操作。交回AI重新核对身份和revision。重开只恢复记录，旧授权和执行保持失效。请求数、期限、费用及计量由宿主同一根账本控制，覆盖所有专业续轮。

12. 从examples/general_assistant/README.md、examples/web_counter/README.md开始，再读examples/stateful_components/README.md及apps/browser/README.md。例子只代表其实际能力。浏览器九项导航/设置副作用、完整EDA及其他未接入业务依实际范围另案。私有测试可信事件、替身及注入接口只用于隔离验证。

13. 在明确授权的开发范围内构建匹配APP，验证精确业务值、revision、固定目标、草稿分离、事务/撤销、异步取消、引用及安全关闭。运行范围与实际结果分开记录。当前设备来源、IME、跨屏DPI及真实服务按具体条件验收。已取消的临时助手页面控件测试保持取消。

14. 更新本APP README、SDK/API/标准/源码及文件身份、迁移和验证记录。交付实际支持、未接入能力、失败与未验项。构建、人工和真实服务请求各需相应授权。本提示词不授予凭据访问、Provider请求或真实验证包执行权限。
```

## 历史版本

维护旧项目时，可查阅 [API 9 时期的原始接入指令](https://github.com/wbycloud/ui-framework/blob/b6a36fee3f4c1a73818cdb01ea7271ad5abd30db/docs/application-upgrade-prompt.md)。
