#ifndef BOT_MINDS_CONTEXT_H
#define BOT_MINDS_CONTEXT_H

#include <string>

class Player;

namespace BotMinds
{
std::string MakeLocationContext(Player const* bot, Player const* player);
std::string MakeLocalQuestContext(Player const* player);
}

#endif
