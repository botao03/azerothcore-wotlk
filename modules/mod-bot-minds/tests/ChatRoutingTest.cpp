/*
 * Chat-only adaptation of mod-bot-minds by Tom Glenn <hello@tomglenn.co.uk>.
 * Source: 3af0d3996fb49842b9f159d7f778b164e49e32f4. See UPSTREAM.md and LICENSE (AGPL-3.0).
 */

#include <array>
#include <cassert>
#include <string>

#include "BotMindsChatRouting.h"
#include "BotMindsSpeech.h"

int main()
{
    using namespace BotMinds;
    assert((SplitChatSentences("这里真安静。听说这里有一段故事！要听吗？") ==
        std::vector<std::string>{"这里真安静。", "听说这里有一段故事！", "要听吗？"}));
    assert((SplitChatSentences("  他说：“慢一点！”  好吧……再走走。 ") ==
        std::vector<std::string>{"他说：“慢一点！”", "好吧……", "再走走。"}));
    assert((SplitChatSentences("Version 3.3.5 is familiar. Ready?!\nLet's go") ==
        std::vector<std::string>{"Version 3.3.5 is familiar.", "Ready?!", "Let's go"}));
    assert(SplitChatSentences(" \n\r ").empty());
    assert(SplitChatSentences("一句没有标点的话") == std::vector<std::string>{"一句没有标点的话"});
    std::array<std::pair<std::string_view, uint8_t>, 23> aliases = {
        {{"DK", CLASS_DEATH_KNIGHT}, {"死骑", CLASS_DEATH_KNIGHT}, {"死亡骑士", CLASS_DEATH_KNIGHT},
         {"XD", CLASS_DRUID},        {"德鲁伊", CLASS_DRUID},      {"小德", CLASS_DRUID},
         {"FS", CLASS_MAGE},         {"法师", CLASS_MAGE},         {"ZS", CLASS_WARRIOR},
         {"战士", CLASS_WARRIOR},    {"SM", CLASS_SHAMAN},         {"萨满祭司", CLASS_SHAMAN},
         {"DZ", CLASS_ROGUE},        {"盗贼", CLASS_ROGUE},        {"MS", CLASS_PRIEST},
         {"牧师", CLASS_PRIEST},     {"LR", CLASS_HUNTER},         {"猎人", CLASS_HUNTER},
         {"QS", CLASS_PALADIN},      {"圣骑士", CLASS_PALADIN},    {"SS", CLASS_WARLOCK},
         {"术士", CLASS_WARLOCK},    {"潜行者", CLASS_ROGUE}}};
    for (auto const& [alias, playerClass] : aliases)
    {
        assert(AddressedClassMask(std::string(alias) + "在哪？") == (1u << playerClass));
        std::string lower(alias);
        for (char& character : lower)
            character = static_cast<char>(FoldChatAscii(static_cast<unsigned char>(character)));
        assert(AddressedClassMask("请问" + lower + "，你在哪？") == (1u << playerClass));
    }
    assert(!AddressedClassMask("boss items small filesystem"));
    assert(!AddressedClassMask("DK123 prefixDK DK_suffix"));
    assert(AddressedClassMask("Dk 在哪") == (1u << CLASS_DEATH_KNIGHT));

    std::vector<ChatMember> party = {{1, "Aeurelon", CLASS_DEATH_KNIGHT, true},
                                     {2, "Fadren", CLASS_DRUID, true},
                                     {3, "Merlin", CLASS_MAGE, true},
                                     {4, "Player", CLASS_MAGE, false}};
    auto deathKnight = RouteChatRecipients("DK在哪", party);
    assert(deathKnight.Kind == AddressKind::Class);
    assert(deathKnight.Guids == std::vector<uint64_t>{1});
    assert(RouteChatRecipients("死骑，你在哪", party).Guids == std::vector<uint64_t>{1});
    assert(RouteChatRecipients("xd，你好", party).Guids == std::vector<uint64_t>{2});
    assert(RouteChatRecipients("FS在哪", party).Guids == std::vector<uint64_t>{3});
    assert(RouteChatRecipients("QS在哪", party).Guids.empty());
    assert(RouteChatRecipients("QS在哪", party).Kind == AddressKind::Class);

    party[0].Eligible = false;
    assert(RouteChatRecipients("DK在哪", party).Guids.empty());
    assert(RouteChatRecipients("Aeurelon在哪", party).Kind == AddressKind::Name);
    assert(RouteChatRecipients("Aeurelon在哪", party).Guids.empty());
    party[0].Eligible = true;

    auto named = RouteChatRecipients("Fadren，你知道DK在哪吗", party);
    assert(named.Kind == AddressKind::Name && named.Guids == std::vector<uint64_t>{2});
    assert(RouteChatRecipients("aeurelon，你好", party).Guids == std::vector<uint64_t>{1});
    assert(RouteChatRecipients("Player，你好", party).Guids.empty());
    assert(RouteChatRecipients("Player，你好", party).Kind == AddressKind::Name);

    party.push_back({5, "OtherKnight", CLASS_DEATH_KNIGHT, true});
    assert((RouteChatRecipients("DK在哪", party).Guids == std::vector<uint64_t>{1, 5}));
    auto ordinary = RouteChatRecipients("你好", party);
    assert(ordinary.Kind == AddressKind::Undirected);
    assert((ordinary.Guids == std::vector<uint64_t>{1, 2, 3, 5}));
    assert(RouteChatRecipients("DK在哪", {}).Kind == AddressKind::Class);
    assert(RouteChatRecipients("DK在哪", {}).Guids.empty());
}
