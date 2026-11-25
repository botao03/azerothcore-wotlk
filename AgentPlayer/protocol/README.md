# AIP/0.1 协议示例

完整业务定义见 [适配协议](../docs/ADAPTER_PROTOCOL.md)。AIP 是本项目的协议草案，不是 MCP 标准扩展。

| 文件 | 内容 |
| --- | --- |
| [session-description.json](examples/session-description.json) | 会话、版本、时间模型与动作日志能力 |
| [capability.json](examples/capability.json) | 一个移动能力的参数、完成与重试声明 |
| [action-request.json](examples/action-request.json) | 动作、会话、计划、租约和执行期限 |
| [action-receipt.json](examples/action-receipt.json) | 动作成功及其游戏侧完成证据 |

示例只用于设计和接口开发，ID、时间和数量均为演示值。
初始化阶段尚未实现网络协议、序列化或 JSON Schema 校验，不应直接发送这些文件控制游戏。
公开 C++ 类型覆盖初始接口的部分语义；完整协议的授权、会话建立、租约、持久动作和恢复分阶段实现。
