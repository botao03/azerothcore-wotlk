# BotMinds: Qwen companions

Chat-only adaptation of [Tom Glenn's mod-bot-minds](UPSTREAM.md), for the local
Playerbot core. This module supports human-to-bot whispers and opt-in nearby/party
conversations in simplified Chinese, deterministic personalities, bounded
conversation history and persistent notes. With travel chat enabled, a nearby
party companion can start a conversation when a human enters a new zone.
It executes no game actions, never turns in quests and never starts bot-to-bot chat.

## Location-aware conversation

Whisper, nearby and party replies are spoken one sentence at a time. Ordinary
answers can stay at one or two sentences; location questions and follow-up stories
can naturally expand to three or four. `BotMinds.MaxReplySentences` caps each answer
at 1–6 sentences (default 4). `BotMinds.MaxReplyChars` now limits each sentence,
up to 80 characters, rather than cutting the entire answer after 80 characters.
`BotMinds.SentenceDelaySec` controls the ordinary pause (2–10 seconds, default 3).
Ambient travel keeps its separate `BotMinds.AmbientSentenceDelaySec` setting.
These changes require a later build/install to take effect.

A new accepted whisper or nearby question interrupts that human's remaining
sentences in the same conversation; a human party message interrupts remaining
party speech. Existing cooldowns and request limits still apply. Follow-up prompts
use recent history to resolve references such as “这条龙” and add details rather
than repeat the introduction. Interrupted generated replies may remain in model
history, so the prompt warns that the human may not have received every sentence.

Prompts supply both characters' current map, zone and subarea from server data,
with Chinese names and English fallback. For example, a location answer can name
“龙骨荒野的加拉克隆之墓” instead of only “龙骨荒野”. The bot distinguishes the
human's location from its own and uses “我们” only when they share the specific
place, phase and proximity. Each ordinary answer sentence rechecks both original
locations, including subareas; moving to another location discards the remaining
answer. Spontaneous travel stories discuss the wider zone and allow movement
between its subareas while preserving the map, zone and proximity checks.

Up to four relevant quest templates from the human's current area/zone enrich
the prompt with localized titles, objectives, background excerpts and actual
fixed/choice item rewards. Subarea matches rank before zone-wide examples.
Race restrictions filter examples; the excerpts do not establish level, class,
prerequisite or other eligibility. The module reads already loaded game data,
without querying the database or exposing either character's quest log.
Zone-wide quests are not presented as proof of events at a specific subarea,
and quest rewards are not presented as creature drops or owned equipment.

The model can connect local lore, factions, tasks and rewards when relevant,
framing hearsay and uncertainty naturally and staying within WotLK-era knowledge.
Lore and conversational continuity still depend on the model; the location and
quest excerpts supply grounding, not a complete verified lore database.

## Addressing a class

Public party and nearby chat recognize the following class names and aliases:

| Class | Aliases |
| --- | --- |
| Death knight | DK, 死骑, 死亡骑士 |
| Druid | XD, 德鲁伊, 小德 |
| Mage | FS, 法师 |
| Warrior | ZS, 战士 |
| Shaman | SM, 萨满, 萨满祭司 |
| Rogue | DZ, 盗贼, 潜行者 |
| Priest | MS, 牧师 |
| Hunter | LR, 猎人 |
| Paladin | QS, 圣骑士 |
| Warlock | SS, 术士 |

ASCII aliases are case-insensitive and match whole ASCII words, so ordinary
words such as "boss" or "small" do not address a class. An explicit character
name takes priority over class aliases; class aliases take priority over a
selected target, the previous speaker and automatic single-human-party replies.
For example, `DK在哪` only selects a death knight, even if a druid spoke last.
If the addressed bot/class is offline, unavailable or outside nearby-chat range,
another class does not answer instead. With several matching bots, at most one
answers, preferring a matching recent speaker. Private whispers retain their
explicit recipient. Party prompts include the replying bot's actual distance
and shared-phase state when the human speaker is on the same map.

## Nearby conversations

Enable `BotMinds.NearbyChat = 1` alongside `BotMinds.Enable = 1` after installing
the updated module. Humans can address bots outside their party using `/s`:

- Mention exactly one nearby bot's name in the message, or select the bot and speak.
- An explicit name mention takes priority over the selected target. Mentioning
  multiple eligible bots does not trigger a reply.
- With no selected target and no name/class mention, messages can continue that human's
  most recent nearby bot conversation for two minutes after the bot replies.
  Selecting a human, NPC or unavailable bot blocks this fallback.
- If there is no recent nearby conversation and the human is the only online
  human in an ordinary party, one eligible nearby party bot answers without a
  name/class mention or selected target. Other nearby bots are not selected for this
  fallback. Parties with multiple online humans still require addressing a bot
  or continuing a recent conversation.

Only one bot answers, using `/say`, so other players nearby can hear it. The bot
must be friendly, alive, mutually visible and within the server's `ListenRange.Say`;
both participants must be neither flying nor teleporting. The same proximity and
visibility checks run again before delivery, along with the original map/zone.
The input hook captures the selected target's GUID at speech time rather than
using a later selection. Bot speech never triggers a new model request.

Nearby history and public player notes use separate bot/human/map/zone keys.
They never load private whispers or party history. Continuation remembers only
the last bot that replied to that human in this channel. Existing request rate,
cooldown and queue limits also apply; nearby failures remain silent.

## Proactive travel and party chat

Enable `BotMinds.PartyChat = 1` and `BotMinds.AmbientTravel = 1` alongside
`BotMinds.Enable = 1`. These options require installing a server built with this
version of the module; adding configuration alone does not update an existing binary.

The first zone observation establishes a baseline. On a later zone change, the
module waits 15 seconds by default for the human and a bot to settle in the same
zone within 60 yards. It chooses one companion in an ordinary five-player party,
never a raid or battleground group. Both must be alive, out of combat, not flying
or teleporting. Pending arrivals expire two minutes after arrival or after the
existing travel cooldown ends, whichever is later. Travel replies are
discarded if either companion moves away, leaves the party, or the party roster
changes; travel stories also require the original map and zone at delivery.

`BotMinds.TravelDelaySec` controls the settling delay (5–60 seconds), and
`BotMinds.TravelCooldownSec` controls the party cooldown (60–3600 seconds; default
300). Ordinary party replies do not start this cooldown. Ambient requests get at
most one quarter of the global per-minute budget,
rounded down with a minimum of one, and failures stay silent. A bot will not
repeat its zone topic for 24 hours within the same party history, including
across restarts. It may also return an empty reply rather than force a story.
Empty generated replies do not mark the zone topic as spoken.
New stories also wait for 20 seconds of quiet after human party chat and 30
seconds after the triggering human's model request. Combat and travel are
rechecked before a story is delivered.

The `playerbots` log records travel baselines, arrivals, waiting reasons, expiry,
queued requests, empty or failed responses, topic suppression and delivery.
Waiting reasons are logged only when they change, rather than on every update.

Spontaneous travel comments are delivered one sentence at a time, with a
`BotMinds.AmbientSentenceDelaySec` pause between sentences (2–10 seconds; default
3). Every sentence rechecks the party roster, map, zone, distance and combat
conditions. A human party message interrupts the remaining sentences so the
bot can answer normally.

Humans can reply in `/p`, regardless of the bot's map, zone or distance.
Mention an online party bot's name to choose it; otherwise,
the bot that last spoke continues for two minutes. With only one human, a bot
can also answer without a recent speaker. With multiple humans and no recent
speaker, a name or class mention is required. One bot answers each message. Bot-originated
messages, addon traffic and configured command prefixes do not trigger model
requests. The model receives server-supplied human/bot identity labels.

Party conversation keys include the bot, group and complete member GUID roster.
They share public history between human speakers but never load whisper history
or private notes. Changing the roster starts a separate public context. Existing
whisper keys and notes remain compatible. The shared conversation limit applies
to both private and party contexts.

Each conversation saves up to 32 server-observed map/zone visits during successful
chat requests (and suppressed repeat travel requests). A visit proves the bot's
presence, not a player's presence, quests, battles or the route taken. The model
can recall a recorded visit with its actual elapsed time; an unrecorded visit
cannot justify an invented "long ago" story. Local lore is framed as something
heard or read. These are model instructions rather than a verified lore database.
Level changes clear dialogue history but preserve visit records; race or class
changes clear visits. Ambient event text is never saved as a human utterance,
and ambient replies cannot add personal notes about players.

## Character backgrounds

Each whisper uses the bot's current race, class, faction, level and zone. All ten
WotLK races and ten classes have cultural and class backgrounds, with separate
traditions for blood elf/draenei paladins and night elf/troll/Forsaken priests.
Death knights use their freed-knight background rather than an ordinary novice's
story. Level bands restrict stories from local beginner life through level 80;
Outland expeditions require level 58 and Northrend expeditions require level 68.
Being eligible to visit a region never establishes that the bot actually visited
it, completed a quest or defeated a boss. The current zone establishes location
only; persistent server-observed visits additionally establish earlier presence.
These are model instructions, so generated replies still need in-game checking.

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
faction, configuration revision and request age before delivery. Party requests
also recheck group identity, roster, proximity and travel state. Zone hooks queue
only GUIDs, zone IDs and timestamps; the world update evaluates up to 256 tracked
humans and parties every two seconds. It does not scan every bot each tick.

One bot has at most one outstanding request. The worker queue, global request
rate, per-player cooldown, input/output lengths, history, notes and number of
conversations are bounded. Context is isolated by bot/player GUID pair. Memory
I/O happens only in the worker, with private atomic replacement; no map-thread
database queries are introduced. Delete the memory file while the server is
stopped to reset stored conversations.

## Prior deployment validation (whispers only)

Website offline tests mock all MySQL calls. Run from the website directory:

```sh
.venv/bin/python -m unittest discover -s tests -v
```

The Playerbot preset has been configured, built and installed into ACServer.
The production network client also passed two real Qwen requests, including
history recall after restarting the client. The website passed 36 offline tests,
its real database schema check and unauthenticated-access checks. Game servers
were not started as part of deployment; in-game chat has not been exercised.
Party, nearby and proactive travel chat were compiled and installed on 2026-10-31.
The installed programs passed version checks, runtime-library resolution and
code/read-only-data comparison against the build. Active configurations and
existing conversation memory were preserved, with all three chat modes enabled.
Game services remained stopped; in-game behavior has not been exercised.
Build/install logs and artifact hashes are in
`/home/yy/ACServer/playerbot/logs/builds/20261031-212619-bot-minds-chat/`.
Do not treat a saved API key or the configured indicator as proof that the game
module is running. Build/install logs and artifact hashes are in
`/home/yy/ACServer/playerbot/logs/builds/20261026-bot-minds/`.
