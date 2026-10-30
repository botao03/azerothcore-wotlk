# Upstream attribution

This chat-only adaptation derives the `bot_turn` structured reply, deterministic
persona, durable memory and reply-cleanup mechanisms from **mod-bot-minds** by
**Tom Glenn <hello@tomglenn.co.uk>**:

- https://github.com/tomglenn/mod-bot-minds
- Source revision: `3af0d3996fb49842b9f159d7f778b164e49e32f4` (2026-08-30).
- License: AGPL-3.0, retained in `LICENSE`.

The upstream project credits Dustin Hendrickson's mod-ollama-chat for its original
HTTP, configuration and event-hook foundations. Bundled cpp-httplib and
nlohmann/json retain their upstream license notices in their headers.

Local changes intentionally include only direct human-to-bot whispers, with no
game actions, ambient chatter, quest reporting, gifts or bot-to-bot conversations.
Game objects are accessed on the world thread; a joined worker owns network
requests and file-backed conversation memory. No upstream SQL is installed.

If committed, credit Tom Glenn as the original author and retain this provenance.
