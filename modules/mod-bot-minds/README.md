# BotMinds: Qwen whispers

Chat-only adaptation of [Tom Glenn's mod-bot-minds](UPSTREAM.md), for the local
Playerbot core. This module supports human-to-bot whispers in simplified Chinese,
deterministic personalities, bounded conversation history and persistent notes.
It executes no game actions, reports no quests and initiates no ambient or bot-to-bot chat.

## Character backgrounds

Each whisper uses the bot's current race, class, faction, level and zone. All ten
WotLK races and ten classes have cultural and class backgrounds, with separate
traditions for blood elf/draenei paladins and night elf/troll/Forsaken priests.
Death knights use their freed-knight background rather than an ordinary novice's
story. Level bands restrict stories from local beginner life through level 80;
Outland expeditions require level 58 and Northrend expeditions require level 68.
Being eligible to visit a region never establishes that the bot actually visited
it, completed a quest or defeated a boss. The current zone establishes location
only. These are model instructions, so generated replies still need in-game checking.

Legacy conversation histories and notes are retired on the next successful reply
because they may contain invented biographies. New notes retain only facts the
human player shared about themselves. Changing race, class or level discards the
old dialogue history while retaining these player notes. Pending replies are
discarded if the bot's character profile changed before delivery.

## Configuration

The normal AzerothCore module loader discovers `Addmod_bot_mindsScripts` and
`conf/mod_bot_minds.conf.dist`. After a user-authorized server build/install, copy
the template to the runtime `etc/modules/mod_bot_minds.conf` and set
`BotMinds.Enable = 1`. No SQL migration is needed.

For `/home/yy/ACServer/playerbot`, the defaults resolve to:

- Key: `/home/yy/ACServer/playerbot/website/state/playerbots-ai.json`.
- Conversations: `/home/yy/ACServer/playerbot/run/bot-minds-memory.json`.

Paths resolve against the loaded `worldserver.conf`, not the current directory.
The existing website's **机器人对话设置** page permits GM level 3 or greater to set,
replace or clear the key. The backend checks current realm privileges on every
request, applies session/CSRF checks and never returns the key to the browser.
The private file is atomically replaced with mode 0600. The website and
worldserver must run under the same OS user or have deliberately configured access.
An alternate website `state_dir` must be matched by `BotMinds.ApiKeyFile`.

The worker reads the key before each queued request. Rotation affects subsequent
requests; clearing it prevents new API calls, but an already-running request can
still finish. A key marked configured has been saved, not verified against Qwen.

The default endpoint is `maas.qianwenaiapi.com` on HTTPS port 443, path
`/compatible-mode/v1/chat/completions`, model `qwen3.8-flash`. Requests explicitly
disable thinking and streaming and force a single `bot_turn` structured reply.
Provider error bodies, messages and credentials are never logged. Network failures
return a short fallback whisper; HTTP 429 applies a 30-second cooldown.

Ordinary Playerbots commands remain available. The chat module ignores the configured
Playerbots command prefix and `BotMinds.CommandPrefix` (default `!`). If ordinary
English sentences conflict with legacy commands, configure Playerbots' own command
prefix accordingly. Set `Playerbots.RandomBotTalk = 0` to prevent the legacy
canned reply handler from replying to the same whisper. This has been set in the
local Playerbot runtime configuration; other existing command settings are retained.

## Runtime ownership and limits

Chat hooks queue GUIDs and message values. The world update resolves objects and
constructs prompts after map updates; the joined worker touches no game objects.
Results return to the world update, which rechecks object lifetime, account,
faction, configuration revision and request age before whispering.

One bot has at most one outstanding request. The worker queue, global request
rate, per-player cooldown, input/output lengths, history, notes and number of
conversations are bounded. Context is isolated by bot/player GUID pair. Memory
I/O happens only in the worker, with private atomic replacement; no map-thread
database queries are introduced. Delete the memory file while the server is
stopped to reset stored conversations.

## Validation

Website offline tests mock all MySQL calls. Run from the website directory:

```sh
.venv/bin/python -m unittest discover -s tests -v
```

The Playerbot preset has been configured, built and installed into ACServer.
The production network client also passed two real Qwen requests, including
history recall after restarting the client. The website passed 36 offline tests,
its real database schema check and unauthenticated-access checks. Game servers
were not started as part of deployment; in-game chat has not been exercised.
Do not treat a saved API key or the configured indicator as proof that the game
module is running. Build/install logs and artifact hashes are in
`/home/yy/ACServer/playerbot/logs/builds/20261026-bot-minds/`.
