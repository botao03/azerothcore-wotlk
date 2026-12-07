# AI 玩家与游戏适配协议：AIP/0.1 草案

- 日期：2026-11-25
- 状态：本项目内部业务协议设计，尚未实现；不属于 MCP 标准的一部分。
- 关联：`ARCHITECTURE.md`、`IMPLEMENTATION_PLAN.md`。
- 范围：Core ↔ Adapter 的稳定业务边界；游戏内 Bridge 执行最终校验。

## 1. 传输、身份与版本

首版使用 HTTP + JSON。逻辑方法可以映射为 HTTP 路由，事件采用有游标的有界读取。
HTTP 客户端连接失败、超时和 HTTP 成功均不能直接决定游戏动作是否完成。
当前 P1 WoW Adapter 通过认证 `POST /mcp` 的私有 `agentplayer/*` JSON-RPC 方法调用 Bridge，
将 `synthiq-agent/0.1` 映射为内部类型，保留 action_id 与 epoch。
本阶段没有实现独立的 AIP HTTP 服务；下文仍是完整业务协议设计，具体可用范围见 [P1 使用说明](P1_MOVEMENT.md)。

每个请求验证绑定到受信服务 Principal 的凭据，再检查允许的实例、ActorRef 与能力范围。
消息里的 principal_id、playerGuid 或 actor_ref 只是引用，不能自行证明调用者拥有权限。
协议 major 不兼容时拒绝连接；同一 major 新增字段需兼容，未知能力不能猜测执行。
游戏能力与规则版本另行协商，不因 AIP 版本一致而假定游戏行为一致。

## 2. 业务方法

| 方法 | 核心输入 | 核心输出 |
| --- | --- | --- |
| session.open | game_instance、请求的绑定/主体、协议版本 | session、epoch、实际授权范围与时间模型 |
| session.describe | session_id | 版本、支持特性、权限、队列/日志限制 |
| session.heartbeat | session_id | 存活、epoch、连接状态；不自动获得或续期控制权 |
| session.close | session_id | 停止新操作，按协议释放或等待已有控制资源 |
| capabilities.list | session_id、actor_ref、游标 | 参数/结果 schema、条件、资源、取消和去重语义 |
| observation.get | session_id、actor_ref、视图范围 | 快照、版本、epoch、事件基准游标与未知字段 |
| events.read | session_id、actor_ref、after、limit、wait_ms | 增量事件、next_cursor、是否存在缺口 |
| control.acquire | actor_ref、资源范围、目的、期限 | 游戏侧租约、fence token、失效条件 |
| control.renew | lease_id、fence token | 新有效期或明确拒绝 |
| control.release | lease_id、fence token | 释放结果与尚未结束的不可取消动作说明 |
| actions.submit | 动作信封与技能参数 | action_id、业务状态和查询信息 |
| actions.get | action_id | 当前状态、效果、错误与证据 |
| actions.cancel | action_id、reason | 取消请求状态；终态另查或由事件通知 |

Bridge 可按能力集合逐步实现；首个版本不要求所有游戏都支持主动暂停、撤销或批量原子动作。
控制资源释放时立即禁止旧租约产生新动作；在途引擎动作按声明的取消能力处理。

## 3. 会话描述

示意响应，不代表当前 SynthiqBots 已返回这些字段：

```json
{
  "protocol": "aip/0.1",
  "session_id": "session-42",
  "game_id": "wow",
  "game_instance_id": "realm-local",
  "world_epoch": "boot-c73",
  "adapter_version": "0.1.0",
  "game_ruleset": "wotlk-local-r1",
  "actor_refs": ["character:opaque-001"],
  "clock": {"mode": "realtime", "unit": "tick"},
  "features": {
    "event_cursor": true,
    "action_status": true,
    "control_fencing": true
  },
  "ledger": {"durability": "world_epoch", "retry_window_seconds": 600}
}
```

示例中的窗口用于说明字段，实际数值必须由实现声明并通过资源测量确定。
world_epoch 由游戏权威端产生；游戏重启、读档或状态权威重建后改变。
角色重新登录、实体失效等可使用额外 actor_generation 防止引用指向新的对象。
核心只比较和转发不透明 ID，不解析或自行拼接游戏内部 GUID。

## 4. 能力描述

一个能力至少包含：

- name、version、game_ruleset、description、input_schema、result_schema。
- actor_types、required_permissions、资源占用类型。
- 前置状态要求、完成语义和提供证据的方式。
- immediate/long_running/persistent 行为种类。
- cancellation：unsupported、before_start 或 cooperative。
- retry：read_safe、deduplicated、reconcile_required 或 not_retryable。
- 可用地图/场景/角色限制，以及支持的时间模式。

示意：

```json
{
  "name": "wow.move_to",
  "version": "1",
  "execution": "long_running",
  "resources": ["movement"],
  "cancellation": "cooperative",
  "retry": "reconcile_required",
  "completion": "bridge_verified_arrival",
  "input_schema": {
    "type": "object",
    "required": ["destination_ref", "arrival_radius"],
    "properties": {
      "destination_ref": {"type": "string"},
      "arrival_radius": {"type": "number", "exclusiveMinimum": 0}
    },
    "additionalProperties": false
  }
}
```

半径单位、destination_ref 解析规则与适用场景必须在该游戏 schema/描述中明确。
前置/完成条件使用已注册的游戏规则或验证器；首版不接受任意字符串表达式作为执行代码。
能力未开放、不存在或版本不符时拒绝，不能降级为任意控制台命令。

## 5. 观察与事件

快照至少包括：session/actor/epoch、snapshot_revision、observed_at、游戏时间、数据完整性、事件基准游标。
实体属性和游戏状态放在带 schema 的命名空间数据中，核心不要求所有主体都有 hp 或 inventory。
字段可区分 known、unknown、not_observed 和 unsupported，不能统一用空列表表示。

观察只包含主体合法可见的信息。核心、Worker 和模型不能通过管理工具扩大视野。
游戏知识包可包含一般规则，不能据此推断未知位置的实时敌人状态。

快照与基准游标必须来自一致的观察点：读取快照后从该游标继续接收新事件。
事件包含 event_id、epoch、单调序号、主体、游戏时间、事件类型、payload 版本和关联 action_id。
聊天内容同时包含可信发送者身份和频道，不把文本里的“我代表管理员”解释为授权。

事件至少分为：

- 生命周期：session_changed、actor_unavailable、world_reset。
- 控制：control_revoked、lease_expired、player_takeover。
- 动作：action_updated、action_completed。
- 领域：wow.quest_progress、wow.encounter_reset 等命名空间事件。
- 对话：message_received 与对应输出的 delivery_receipt。

控制与动作终态事件不得被普通遥测合并覆盖；高频位置/血量遥测可合并为最新状态。
事件缓冲有容量与保留期；缺口返回 gap/cursor_expired，核心读取新快照并对账未决动作。
无法重建的历史信息保持未知，不声称事件流提供永不丢失的完整世界历史。

## 6. 动作请求信封

action_id 由 Core 在持久化待发送记录时生成；网络重试保留同一个 ID 与请求摘要。

```json
{
  "protocol": "aip/0.1",
  "request_id": "request-110",
  "action_id": "action-110",
  "session_id": "session-42",
  "binding_id": "binding-7",
  "actor_ref": "character:opaque-001",
  "world_epoch": "boot-c73",
  "plan_ref": {"id": "plan-5", "revision": 3, "task_id": "task-2"},
  "control": {"lease_id": "lease-9", "fence_token": 12},
  "capability": {"name": "wow.move_to", "version": "1"},
  "arguments": {"destination_ref": "poi:meeting-1", "arrival_radius": 4},
  "guards": {"required_map_ref": "map:current", "require_alive": true},
  "latest_start_at": "2026-11-25T02:00:10Z",
  "max_duration_ms": 120000
}
```

时间和数量仅为示例。latest_start_at 使用经协商的时钟语义，避免跨主机时差导致错误执行。
Bridge 将相对执行期限转换为本地单调时钟检查；回合模式另外提供 turn_token 和 phase_token。
若跨主机时间误差超出允许范围，拒绝时效敏感请求并重同步，不能默默放宽期限。

顺序：认证 → 历史动作去重 → 能力/schema/授权检查 → 控制与状态检查 → 记账受理 → 开始执行。
游戏更新线程中再次验证当前 epoch、fence、期限和相关前置条件。
查询历史动作不能重新获得控制权；同 action_id 异参或跨权限范围复用返回 conflict。
args 中的 actor_ref 不得覆盖信封中已验证的实际受控主体。

状态版本仅用于相关并发保护；位置、血量等普通变化不应无差别拒绝所有动作。
回合结束、游戏读档和主体控制变化则必须让对应旧动作失效。

## 7. 动作回执与取消

```json
{
  "action_id": "action-110",
  "world_epoch": "boot-c73",
  "status": "succeeded",
  "status_revision": 4,
  "evidence": {
    "verifier": "wow.arrival/v1",
    "actor_ref": "character:opaque-001",
    "destination_ref": "poi:meeting-1",
    "distance": 2.1,
    "observed_tick": 19420
  },
  "effects": {"movement_stopped": true},
  "error": null
}
```

| 状态 | 含义 |
| --- | --- |
| accepted | 已记录并受理，可能仍在队列中 |
| running | 已开始执行，尚未满足完成条件 |
| succeeded | 对应完成条件有游戏证据 |
| failed | 已确定无法完成，包含错误、部分效果和可重试性 |
| cancelled | 已停止后续可控制步骤；不保证撤回已发生效果 |
| expired | 已过开始期限且没有开始执行 |
| unknown | 无法确定执行/效果，进入对账，禁止直接重放 |

unknown 是需处理的未决状态；冻结相关任务，查询账本与真实状态后转成确定状态。
执行中超过持续期限时先请求停止并确认效果；不能在仍有动作运行时直接标记 expired。
取消请求先设置 cancel_requested，立即禁止计划继续发新步骤；取消结果可能与成功完成竞争。
不能把 HTTP 取消应答、MCP 请求取消或模型任务取消当作游戏动作已经终止。
不可取消的原子引擎操作等待结果，报告已发生效果；上层目标保持 stopping/等待而非声称已停止。

示例错误码：unsupported_capability、permission_denied、control_lost、stale_world、stale_turn、
invalid_arguments、precondition_failed、queue_full、path_unreachable、deadline_exceeded、result_unknown。
错误包含 retry_policy；权限/版本/条件错误需要更新状态或授权，不能机械重试。

## 8. 权威、幂等与恢复

游戏侧按实例、epoch、主体与 action_id 保存去重记录和请求摘要。
ledger 需声明持久性、容量与保留窗口；未决动作不能被静默清理，满载应拒绝新动作。
超过去重窗口或 game epoch 变化后，不认为同 ID 重发仍安全。
即使账本已持久化，游戏效果与日志通常仍无法共同提交，重启时仍可能出现 unknown。

Core 的 outbox 确保发出前有可恢复记录，不证明游戏一定执行或只执行一次。
Core 保存回执与任务状态的原子更新；游戏资产仍以引擎为准。
Worker 不自动重试所有写操作，重试必须满足该能力和当前账本的声明。

恢复流程：

1. 重连验证协议、游戏版本、epoch、授权和能力变化。
2. 获取一致快照与事件基准游标。
3. 查询未决 action_id，重新核对角色控制权和租约。
4. 核实效果；可确认完成则推进，未开始且仍合法才可重新发起。
5. 旧 epoch 中结果不明的不可重复副作用进入人工/领域对账流程。
6. 计划需要新授权或重新选择目标时明确暂停并通知玩家。

## 9. WoW 首版映射与能力等级

Native Bridge 增加受控的 session、lease、动作账本、状态观察器和事件读取入口。
可通过一组明确的 MCP 工具或等价本机接口提供，不新增任意命令执行后门。
所有读写游戏对象的处理回到合法执行上下文，跨线程只传 GUID/不透明引用和不可变值。
WorldTask 增加容量、单 tick 处理预算、开始期限和取消检查。

现有只返回 submitted 的工具先声明为 dispatch_only，只可用于有限人工监督试验。
纳入自动重试、复合任务或自主模式前，必须升级为 tracked/verified 并实现必要的停止与对账。
持续动作缺少必要停止路径，或写动作缺少权限与完成证据时，不得声明可用于对应自主场景。
立即生效且不可撤销的原子动作由显式授权与对账策略约束，不能伪装为可取消操作。
工具允许列表在执行入口展开后再检查；空配置或错误选择器不得默认授予全部动作。

最小能力集：状态、受限对话输出、移动、待命、已支持的施法/物品动作与各自完成观察。
无人自主控制、更多经济动作和 encounter.configure 分阶段扩展，不能直接继承 GM 管理权限。

## 10. 协议验收

后续实施需验证：schema 和版本拒绝、重复/异参动作、迟到命令、过期未执行、取消竞争、
控制接管、事件缺口、重启 epoch、unknown 对账、回合切换及不同游戏字段的隔离。
离线协议/状态机验证与游戏内手工场景分别记录；本次未执行这些验证或修改游戏服务。
