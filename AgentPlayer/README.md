# AgentPlayer

使用 C++ 编写的跨游戏 AI 玩家系统，目标是共享规划、记忆、人格与协作能力，
通过游戏适配包使用各游戏自身的执行能力。首个适配目标为当前 Playerbot + SynthiqBots。

本目录是当前仓库中的独立工程，没有单独创建嵌套 Git 仓库，也没有加入 AzerothCore 根构建。
实现语言为 C++20，初始化阶段仅依赖标准库与 CMake。

## 当前状态

已初始化：

- 独立 CMake 工程、核心静态库及 `agentplayer-core` / `agentplayer-adapter` 两个程序入口。
- AI 玩家、人格、游戏绑定、会话、能力、动作与观察的基础 C++ 类型。
- 按游戏与实例区分的适配器注册表，重复注册不会替换现有实例。
- 游戏适配、模型 Provider 与状态存储的初始异步接口。
- AIP/0.1 文档和 JSON 示例，以及整体架构、适配协议、实施路线。

两个程序目前只提供帮助、版本和初始化状态说明，不启动 HTTP 服务、不连接游戏、不调用模型。
网络传输、JSON 编解码、数据库、持久计划、游戏侧租约与执行器仍属于后续开发范围。
`std::future` 接口只是初始边界，尚未提供 I/O 调度器或生产级异步实现。

## 文档

- [整体架构](docs/ARCHITECTURE.md)：模块、身份记忆、游戏适配、协作、部署与恢复。
- [适配协议](docs/ADAPTER_PROTOCOL.md)：会话、能力、动作、控制权与回执的业务边界。
- [实施路线](docs/IMPLEMENTATION_PLAN.md)：分阶段范围与退出条件。
- [协议示例](protocol/README.md)：与协议文档对应的 JSON 示例。

文档中的目标功能不能视为当前代码已经实现。后续以实施路线的 P0–P1 作为首轮开发范围。

## 目录

```text
AgentPlayer/
    apps/core/                 核心程序入口
    apps/adapter-worker/       游戏适配进程入口
    include/AgentPlayer/       Core、Protocol、Ports 与 App 的公开类型和接口
    src/                      基础实现
    protocol/examples/        协议示例，不含实际账号、密钥或运行配置
    docs/                     三份设计文档
    CMakeLists.txt             独立构建入口
```

## 构建与使用

需要支持 C++20 的编译器和 CMake 3.20 或更新版本。
以下为供开发者使用的命令；初始化过程中没有执行配置、编译或安装。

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
协议 JSON 在基础类型中暂以字符串保存，不能当作已经校验或授权的数据执行。
动作超时先查状态，不直接重试；`unknown` 是待对账状态，不是可以继续下一步的终态。
取消请求与真正停止分别记录；新增能力必须说明权限、完成证据和恢复方式。

项目遵循仓库 C++ 格式约定。AgentPlayer 自身使用独立命名空间和标准库，
不链接 AzerothCore 的日志、配置、数据库或调度实现，便于后续独立部署。

构建产物、本地密钥、日志和运行状态不提交。许可证沿用仓库的 GPL-2.0-or-later，见 [LICENSE](LICENSE)。
