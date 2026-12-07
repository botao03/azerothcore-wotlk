# P1：WoW 可靠移动闭环

本阶段加入 WoW Adapter、单动作执行器、原子保存的动作记录，以及两个程序入口共用的命令行。
没有修改 SynthiqBots、Playerbot 或服务器配置。游戏侧桥接仍默认关闭，独立运行方式保持原样。
本阶段不接入模型，也不将游戏聊天自动转成计划；自然语言入口属于 P2。

## 依赖与边界

- C++20、CMake 3.20+、libcurl 开发包（带 HTTPS 支持）及 nlohmann/json 头文件。
- CMake 默认查找当前仓库 `modules/mod-ollama-chat/deps/nlohmann/json.hpp`，不复制第三方代码。
  独立迁出工程时可用 `AGENTPLAYER_JSON_INCLUDE_DIR` 指定包含 `nlohmann/` 的目录。
- HTTP 客户端开启证书验证，不跟随重定向，不自动重试 POST；连接与单次请求均有超时。
- Core 的通用执行器只使用会话、能力、动作、租约和事件接口；GUID 与 WoW RPC 字段由适配器处理。
- 本阶段采用单进程内的 Core/Adapter 组合，没有启动额外 HTTP 服务或进程间 RPC。
  `agentplayer-core` 与 `agentplayer-adapter` 暂时执行相同命令。
- 每次命令处理一个 Bot、一个动作。一个动作使用一个新的记录文件；保留旧文件以便查询与审计。
  不支持多个 AgentPlayer 进程协同管理同一 Bot；游戏侧租约仍是最终仲裁点。

游戏侧必须具备 [桥接接口](../../modules/mod-ollama-chat/docs/agentplayer-bridge.md)，
启用 MCP、动作权限、AgentBridge 并明确允许 Bot GUID。玩家须在线，是该 Bot 的实际主人且在同一队伍。
本实现不自动启用这些设置，也不支持无玩家主人的无人队伍。

## 配置

复制 `config/wow.example.json` 到被忽略的 `config/local.wow.json`，更换端口、实例、绑定与 GUID。
示例端口和角色均为占位值；以服务器实际 MCP 监听地址为准。
`game_instance_id` 和 `binding_id` 是稳定的逻辑标识，不应在不同服务器或角色间重复使用。

凭据只从环境变量 `AGENTPLAYER_MCP_TOKEN` 读取，不写入命令行参数、配置示例或动作记录。
令牌须对应现有 MCP bearer。跨主机连接使用 HTTPS 或已有受保护的隧道。
动作记录包含角色、位置与动作信息，存放到私有的本地目录；不要提交到仓库。

## 操作

2026-11-27 已完成 P2 程序与游戏服务器的构建、安装和启动；真实动作验收仍待完成，详见
[P2 验收状态](P2_MANAGED_TASKS.md#验收边界)。
从 `AgentPlayer/` 目录运行（Windows/多配置生成器调整程序路径）：

```sh
build/agentplayer-core observe --config config/local.wow.json
build/agentplayer-core move --config config/local.wow.json \
  --journal state/gather-001.json --request protocol/examples/wow-move.json
```

先修改移动示例中的 `action_id`、地图、实例、坐标和期限。目标必须在当前地图和实例内。
`observe` 输出协商的 epoch、适配器支持的能力和当前观察，不获取控制权。
`move` 检查能力与观察，获取 30 秒租约，保存请求，再提交动作；每 500 ms 核对回执。
剩余租期不足 20 秒时续期。成功必须来自游戏侧的真实抵达回执，受理与执行中均不算成功。

Ctrl+C 或 SIGTERM 会保存取消意图，并请求游戏侧取消；程序等待实际终态后释放控制。
网络等待受单次 HTTP 超时限制，信号不能立即打断正在进行的 HTTP 请求。
强制结束进程或断线时，游戏侧租约最终到期，旧动作失效。

进程停止后，使用同一记录文件核对、继续监督或取消：

```sh
build/agentplayer-core status --config config/local.wow.json --journal state/gather-001.json
build/agentplayer-core resume --config config/local.wow.json --journal state/gather-001.json
build/agentplayer-core cancel --config config/local.wow.json --journal state/gather-001.json
```

- `status` 核对一次并保存状态，必要时续租、落实已保存的取消或释放终态租约；不是纯离线读取。
- `resume` 持续核对原动作，不重新提交，也不自动获取新控制权。
- `cancel` 先保存取消意图，再请求取消并核对结果；如果动作已成功，保留成功事实。
- 文件使用操作系统独占锁，进程崩溃后自动释放，不依赖删除锁文件。
  命令运行中不能由另一个命令同时操作同一文件；取消运行中的命令使用 Ctrl+C。
- 退出码：`0` 表示成功（`status` 的已知状态也返回 0），`1` 表示已确认的失败/取消，
  `2` 表示用法或输入错误，`3` 表示操作异常或需要继续核对。

## 恢复规则

| 情况 | 处理 |
| --- | --- |
| 动作提交回复丢失或 WorldTask 超时 | 保存 unknown；查询原 action_id，绝不自动重发 |
| 提交前进程退出 | 不自动继续旧请求；取消尚未派发的本地动作，释放已记录的租约 |
| 获取租约的回复丢失 | 不认领未记录的租约；停止执行，等待过期并人工核对 |
| 取消回复丢失 | 保留取消意图；先查询，必要时重复幂等取消 |
| 玩家接管或租约失效 | 查询原动作的取消回执；不获取新租约、不恢复旧指令 |
| 事件环出现缺口 | 取得新基准，重新观察并查询原动作，再保存游标 |
| 服务器 epoch 改变 | 保留旧请求，读取新观察，进入 unknown；不跨 epoch 重放 |
| 原动作不存在 | unknown，停止续租和自动推进，等待人工核对 |
| 已保存的终态之后服务器重启 | 保留历史结果和完成证据，旧租约视为已释放 |

游戏端账本仅在服务器进程内保存。unknown 不是失败，也不能仅凭“现在已在目标位置”推断旧动作成功。
确认需要新动作时，人工核对状态、旧租约与任务意图，使用新的 action_id 和记录文件重新发起。
`resume` 不自动重试连接；暂时的网络错误退出后，可在连接恢复时再次运行同一命令。

动作记录先保存发送意图，再允许网络提交；通过临时文件、磁盘刷新和原子替换提交。
记录文件损坏、锁冲突或磁盘写入失败时停止；不会因本地记录缺失而自动猜测执行进度。
记录放在支持文件锁、原子替换和磁盘刷新的本地文件系统，不在多主机共享目录使用。

## 验证

本阶段新增离线测试源码 `tests/BridgeTests.cpp`，使用内存 JSON-RPC 对端，不启动游戏或数据库。
覆盖抵达证据、续租与释放、丢失提交回复、WorldTask 超时、取消回复丢失、epoch 改变、事件缺口、
动作未知、玩家接管、租约回复丢失、提交前磁盘失败、RPC/事件身份校验与文件恢复/互斥。

已按用户授权完成 GCC 13 RelWithDebInfo 构建（警告视为错误），CTest 离线测试全部通过。
另通过本地模拟 HTTP 服务验证 bearer 认证、JSON-RPC 会话及 observe 命令，未使用真实游戏接口。
部署位置为 `/home/yy/ACServer/agentplayer`，附带示例配置、使用文档与部署记录。

本机构建缺少 libcurl 开发头文件，已从 Ubuntu 软件源下载 `libcurl4-openssl-dev 8.5.0-2ubuntu10.16`，
解压至 `build/dependencies/curl/` 并链接现有系统 `libcurl.so.4`，没有安装或替换系统软件包。
当前构建缓存已记录该头文件路径；在其他环境安装开发包后，可按下列通用命令构建与运行：

```sh
cmake -S . -B build -DAGENTPLAYER_BUILD_TESTS=ON -DAGENTPLAYER_WARNINGS_AS_ERRORS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

真实游戏验收还需按桥接文档检查：正常移动、实际抵达、取消、玩家接管、战斗中断、租约到期、
断线恢复与服务器重启。尚未执行这些操作，因此 P1 的游戏验收退出条件仍待验证。
