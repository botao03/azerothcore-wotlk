# AgentPlayer

使用 C++ 编写的跨游戏 AI 玩家系统，目标是共享规划、记忆、人格与协作能力，
通过游戏适配包使用各游戏自身的执行能力。首个适配目标为当前 Playerbot + SynthiqBots。

本目录是当前仓库中的独立工程，没有单独创建嵌套 Git 仓库，也没有加入 AzerothCore 根构建。
实现语言为 C++20。P1 增加 libcurl 与 nlohmann/json，用于独立的 HTTP 桥接与动作记录。

## 当前状态

已实现：

- 独立 CMake 工程、核心静态库及 `agentplayer-core` / `agentplayer-adapter` 两个程序入口。
- AI 玩家、人格、游戏绑定、会话、能力、动作与观察的基础 C++ 类型。
- 按游戏与实例区分的适配器注册表，重复注册不会替换现有实例。
- 游戏适配、模型 Provider 与状态存储的初始异步接口。
- AIP/0.1 文档和 JSON 示例，以及整体架构、适配协议、实施路线。
- WoW 适配器：认证 HTTP JSON-RPC、会话与能力查询、观察、租约、移动回执和取消。
- 单动作执行器：先保存再发送、续租、终态释放、事件缺口核对及跨进程重启恢复。
- 本地原子动作记录与独占文件锁；结果不明不自动重发。
- `observe`、`move`、`status`、`resume`、`cancel` 命令，两个入口共用同一执行路径。

源码新增持续技能任务、六种状态与真实进度保存、托管聊天 `serve`、动态能力选择和兼容聊天模型 Provider。
首版每条消息选择一个动作或已注册技能；通用多步骤计划图、数据库与多人协作仍待后续开发。
当前不启动额外 HTTP 服务，模型调用只在明确运行 serve 并配置 Provider 后启用。
每个命令处理一个 Bot 的一个动作，异步接口由命令工作线程等待，不构成多角色 I/O 调度器。
已通过 GCC 13 的 RelWithDebInfo 构建（警告视为错误）、离线恢复测试及本地模拟 HTTP 连接检查。
2026-11-27 已将 P2 程序部署到 `/home/yy/ACServer/agentplayer`，并编译安装、启动游戏侧桥接。
已用 Tuut 与 Daedraan 验证真实托管、自然语言跳舞与停止跳舞，以及附近猎杀三只狼，完成回执为 3/3，聊天后租约保持。
其他能力和故障恢复场景的验收状态见 P2 说明。

## 文档

- [账号记忆与登录 AI 伙伴](docs/P3_ACCOUNT_COMPANIONS.md)：已部署的统一模型设置、随机同级配装伙伴、
  入队自动托管、账号长期记忆与网页绑定。新增 SQLite3 开发依赖；本机已完成配套构建、离线检查与启动验证。

- [持续任务与托管聊天首版](docs/P2_MANAGED_TASKS.md)：六项计划核对、技能任务、serve 与恢复边界。

- [P1 使用与恢复说明](docs/P1_MOVEMENT.md)：配置、移动、取消、恢复、退出码与验收。
- [整体架构](docs/ARCHITECTURE.md)：模块、身份记忆、游戏适配、协作、部署与恢复。
- [适配协议](docs/ADAPTER_PROTOCOL.md)：会话、能力、动作、控制权与回执的业务边界。
- [实施路线](docs/IMPLEMENTATION_PLAN.md)：分阶段范围与退出条件。
- [开发计划梳理](docs/DEVELOPMENT_PLAN_SUMMARY.md)：分享对话总结、首轮范围与关键里程碑。
- [协议示例](protocol/README.md)：与协议文档对应的 JSON 示例。
- [SynthiqBots 桥接说明](../modules/mod-ollama-chat/docs/agentplayer-bridge.md)：可选控制租约、移动回执、事件恢复与聊天路由。

文档中的目标功能不能视为已经验收。当前推进 P2 首版，P1 的真实游戏验收仍需完成。

- [SynthiqBots 能力补齐计划](docs/SYNTHIQBOTS_CAPABILITY_PLAN.md)：统一目录、动作回执、完整交互与结构化技能。

## 目录

```text
AgentPlayer/
    apps/core/                 核心程序入口
    apps/adapter-worker/       游戏适配进程入口
    include/AgentPlayer/       Core、Protocol、Ports 与 App 的公开类型和接口
    src/                      基础实现
    protocol/examples/        协议示例，不含实际账号、密钥或运行配置
    docs/                     设计、实施计划与使用说明
    CMakeLists.txt             独立构建入口
```

## 构建与使用

需要支持 C++20 的编译器和 CMake 3.20 或更新版本。
另需安装 libcurl 开发包，JSON 头文件默认复用仓库现有依赖，详见 P1 使用说明。
以下为供开发者使用的命令；当前已完成本机配置、构建及 ACServer 独立目录安装。

在仓库根目录执行，仅构建本项目：

```sh
cmake -S AgentPlayer -B AgentPlayer/build -DCMAKE_BUILD_TYPE=Debug
cmake --build AgentPlayer/build --config Debug
```

单配置生成器的程序示例：

```sh
AgentPlayer/build/agentplayer-core --help
AgentPlayer/build/agentplayer-core --version
AgentPlayer/build/agentplayer-core --describe
AgentPlayer/build/agentplayer-adapter --describe
```

Visual Studio 等多配置生成器的程序位于对应的配置子目录，Windows 程序带 `.exe` 后缀。
可使用 `-DAGENTPLAYER_WARNINGS_AS_ERRORS=ON` 将本项目的编译器警告视为错误。

## 开发边界

Core 不包含 WoW GUID、法术或数据库等游戏专属逻辑；这些内容通过适配接口进入。
协议 JSON 在基础类型中以字符串保存；WoW 适配器校验首批移动参数，游戏侧执行最终授权与规则校验。
动作超时先查状态，不直接重试；`unknown` 是待对账状态，不是可以继续下一步的终态。
取消请求与真正停止分别记录；新增能力必须说明权限、完成证据和恢复方式。

项目遵循仓库 C++ 格式约定。AgentPlayer 自身使用独立命名空间和标准库，
不链接 AzerothCore 的日志、配置、数据库或调度实现，便于后续独立部署。

构建产物、本地密钥、日志和运行状态不提交。许可证沿用仓库的 GPL-2.0-or-later，见 [LICENSE](LICENSE)。
