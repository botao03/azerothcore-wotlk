# 在新电脑构建全新的 Playerbot 服务

本目录保存与现有玩法配套的配置模板及跨平台 Python 启动入口。
用途是在新电脑建立空白玩家服务，保留核心、机器人行为、网站和世界内容修改。
不恢复旧账号、角色、会话、机器人账号、聊天记忆或 API 密钥。

## 仓库与版本

| 内容 | 来源 |
| --- | --- |
| 服务器核心与本部署目录 | `botao03/azerothcore-wotlk` 的 `codex/agentplayer` 分支 |
| 机器人模块 | `botao03/mod-playerbots` 的 `codex/personal-changes` 分支 |
| SynthiqBots | `synthiq-ai/synthiqbots` 的 `7c1d5ff22b8139b393485b356af60c2f669e65fd` |
| 玩家中心网站 | `botao03/azerothcore-playerbot-website` |
| 世界内容快照 | `botao03/azerothcore-playerbot-database` |
| 官方客户端数据仓库 fork | `botao03/client-data`，上游 `wowgaming/client-data` |

世界快照以核心 `5e907e93fd264ea08ca994da3247190267f90c26` 和
Playerbots `57213ca7d909e36ee9f2940f8c0e68e5e31669d8` 为起点。启动时数据库更新器会应用后续更新。

## 1. 获取源码

在新电脑建立工作目录，例如 Windows 的 `C:/ACServer` 或 macOS 的 `~/ACServer`。
以下命令在该目录运行。把模块放在核心的 `modules/mod-playerbots`，不能只下载核心。

```sh
git clone --branch codex/agentplayer https://github.com/botao03/azerothcore-wotlk.git core
git clone --branch codex/personal-changes https://github.com/botao03/mod-playerbots.git core/modules/mod-playerbots
git -C core/modules/mod-playerbots checkout 4c5183adc6bbcb5018c22c2c3d3264722208394d
git -c core.autocrlf=false clone https://github.com/synthiq-ai/synthiqbots.git core/modules/mod-ollama-chat
git -C core/modules/mod-ollama-chat -c core.autocrlf=false checkout 7c1d5ff22b8139b393485b356af60c2f669e65fd
git -C core/modules/mod-ollama-chat -c core.whitespace=cr-at-eol apply ../../deploy/fresh-server/synthiqbots.patch
git clone https://github.com/botao03/azerothcore-playerbot-website.git website
git clone https://github.com/botao03/azerothcore-playerbot-database.git database
```

使用带有账号伙伴功能的玩家中心（`website/bot_control.py`）时，在该网站仓库应用
`core/deploy/fresh-server/website-companion-actions.patch`，让新组队会话使用完整的伙伴动作列表。

SynthiqBots 使用 `mod-ollama-chat` 作为模块目录名。补丁接入网站保存的千问密钥，并适配此分支的核心接口。

## 2. 安装依赖并在目标系统编译

按官方的 [Windows](https://www.azerothcore.org/wiki/windows-requirements) 或
[macOS](https://www.azerothcore.org/wiki/macos-requirements) 要求安装工具链、MySQL、
CMake、Boost、OpenSSL 等依赖。网站和部署工具需要 Python 3.10+。
Linux 编译产物不能复制到 Windows/macOS 直接运行；Python 虚拟环境也应重新创建。

在完成对应系统的依赖配置后，使用以下构建参数，安装目录改为目标电脑的绝对路径：

```sh
cmake -S core -B core/build -DCMAKE_INSTALL_PREFIX="目标电脑的绝对路径/server" -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSCRIPTS=static -DMODULES=static -DTOOLS_BUILD=all
cmake --build core/build --config RelWithDebInfo --parallel 4
cmake --install core/build --config RelWithDebInfo
```

具体生成器及依赖路径按官方 [核心安装说明](https://www.azerothcore.org/wiki/core-installation) 设置。
不要使用原电脑的 `CMakeUserPresets.json`，它包含原电脑路径和编译器位置。
本次仅整理与上传发布资料，没有执行核心构建；Windows/macOS 尚未完成实机运行验证。

## 3. 获取匹配的地图与游戏数据

代码要求 MMAP v20。`client-data.json` 固定官方 v20.0 enUS 数据包的来源、大小和 SHA-256。
官方文件约 1.2 GB；fork 只保存 Git 仓库，不会复制上游 Release 的二进制附件。
部署工具因此从官方 Release 下载并校验，不从空的个人 Release 页面下载。

```sh
python core/deploy/fresh-server/download-client-data.py --server-root server
```

已经下载官方 `Data.zip` 时可添加 `--archive /path/to/Data.zip`。
目标 `server/data/` 必须为空。DBC、maps、vmaps、mmaps 和 Cameras 都放在该目录下。
如需其他 DBC 语言，使用配套版本的提取工具自行提取，并对应修改 `DBC.Locale`。

## 4. 建立全新数据库

先阅读 `database/README.md`。创建只在新电脑保存的管理员 MySQL 客户端配置后执行：

```sh
python database/create-empty.py --defaults-extra-file /path/to/mysql-admin.cnf
python database/restore-world.py --defaults-extra-file /path/to/mysql-admin.cnf --database playerbot_world
```

四个库分别为 `playerbot_auth`、`playerbot_characters`、`playerbot_world`、`playerbot_playerbots`。
只有世界库导入静态游戏内容；其余数据库从配套源码的空白结构和静态初始数据创建。
创建工具拒绝更改已有数据库或已有服务账号，恢复工具拒绝覆盖非空世界库。

## 5. 生成配置

保留本目录的模板；先将编译安装产生的 `server/etc/*.conf`、
`server/etc/modules/*.conf` 示例副本移到备份位置，模板渲染器不会覆盖已有文件。
网站的 `config.json` 也应尚未创建。然后执行：

```sh
python core/deploy/fresh-server/configure.py --server-root server --source-root core --website-root website
```

填写第 4 步为新 MySQL 服务账号设置的密码。若 mysql 不在 PATH，添加
`--mysql "MySQL客户端的完整路径"`。可用 `--db-prefix`、`--db-user` 等参数更换新库命名。
生成的实际配置包含新密码，只保存在目标电脑，不要提交到 GitHub。

模板保留现有的玩法选项，包括人口调度、协同战场、PvP 技能、空副本清理和网站快照；
本机目录、数据库凭据、进程文件和共享密钥已替换。
默认端口为登录 3725、世界 8086、网站 8089。

## 6. 初始化数据库并启动游戏

从工作目录运行已安装的 dbimport；Windows 程序名后加 `.exe`：

```sh
server/bin/dbimport -c server/etc/dbimport.conf
```

dbimport 初始化 auth、characters 和适用的数据库更新，包括 SynthiqBots 的角色库表。
将 `database/realm.example.sql` 中的地址改成新电脑地址，再在新的 `playerbot_auth` 库执行。
本机测试可以保留 127.0.0.1，世界端口保持 8086，与配置一致。

```sh
python core/deploy/fresh-server/run.py --server-root server
```

首次启动时机器人模块会初始化自己的新库并按人口配置创建新机器人；
这些是新服务生成的角色，并非导入旧角色。启动前无需任何旧的完成标记、FIFO 或 PID 文件。
两项服务在当前终端运行；可使用 worldserver 控制台命令或 Ctrl+C 请求关闭。

## 7. 安装并启动网站

进入 `website` 后创建 Python 虚拟环境。Windows 用 `py -3`，macOS/Linux 用 `python3`：

```sh
python -m venv .venv
```

Windows 激活 `.venv/Scripts/activate`；macOS/Linux 激活 `source .venv/bin/activate`。

```sh
python -m pip install -r requirements.txt
python manage.py check
python manage.py run
```

网站默认只监听 `127.0.0.1:8089`。需要局域网访问时调整网站配置的 `host`，
并在新系统放行需要的端口。
在新网站注册账号，再由新服务管理员授予所需的 GM 权限；不会恢复旧 GM 账号。
游戏客户端连接地址设为新服务 IP 和登录端口 3725。

## 8. 重新配置机器人对话

以当前区服 GM 等级 >= 3 的新账号登录网站，在“机器人对话设置”重新填写 API key。
网站会创建新的私有状态目录，游戏模块读取该目录中的密钥文件。
`OllamaChat.Qwen.ApiKeyFile` 指向这个文件。SynthiqBots 会在每次千问请求时读取当前密钥。
在 `server/etc/modules/mod_ollama_chat.conf` 的 `OllamaChat.Gateway.WhitelistAccountIds` 中填入允许对话的游戏账号 ID，
多个 ID 用逗号分隔。重启服务后用密语联系在线 Playerbot。默认同时最多有两个被唤起的高级机器人。

千问可以查询机器人的状态、金币、背包、装备、技能、宠物、任务和附近环境。常用动作包括跟随、待命、
移动、攻击玩家选中的敌对生物、施法、拾取、任务互动和控制宠物。由队伍中的控制者发出动作指令。
邀请机器人入队后，可以密语“离我远点”“停止跳舞”，或在选中一个敌对生物后说“攻击我选中的目标”。
中文回复按客户端语言使用简体或繁体。任务和物品采用游戏数据库中对应语言的名称，缺少对应译名时显示原名。
启用的工具见 `OllamaChat.Gateway.AllowedTools`。拍卖、交易、邮寄、公会管理和服务器管理需要另行配置。

## 不需要迁移的内容

旧 auth/characters 库、旧 playerbots 库的运行记录、数据库备份、实际配置密码、
API key、网站会话、聊天记忆、日志、PID 文件、FIFO、虚拟环境和原电脑构建目录均不上传。
