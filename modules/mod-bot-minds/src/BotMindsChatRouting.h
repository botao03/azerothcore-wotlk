/*
 * Chat-only adaptation of mod-bot-minds by Tom Glenn <hello@tomglenn.co.uk>.
 * Source: 3af0d3996fb49842b9f159d7f778b164e49e32f4. See UPSTREAM.md and LICENSE (AGPL-3.0).
 */

#ifndef BOT_MINDS_CHAT_ROUTING_H
#define BOT_MINDS_CHAT_ROUTING_H

#include <cstdint>
#include <string_view>
#include <vector>

#include "SharedDefines.h"

namespace BotMinds
{
enum class AddressKind
{
    Undirected,
    Name,
    Class
};

struct ChatMember
{
    uint64_t Guid;
    std::string_view Name;
    uint8_t ClassId;
    bool Eligible;
};

struct ChatRecipients
{
    AddressKind Kind = AddressKind::Undirected;
    std::vector<uint64_t> Guids;
};

inline unsigned char FoldChatAscii(unsigned char character)
{
    return character >= 'A' && character <= 'Z' ? character + ('a' - 'A') : character;
}

inline bool IsChatWordByte(unsigned char character)
{
    character = FoldChatAscii(character);
    return (character >= 'a' && character <= 'z') || (character >= '0' && character <= '9') || character == '_';
}

inline bool ContainsChatAddress(std::string_view message, std::string_view address)
{
    if (address.empty() || address.size() > message.size())
        return false;
    for (std::size_t offset = 0; offset <= message.size() - address.size(); ++offset)
    {
        if ((IsChatWordByte(address.front()) && offset && IsChatWordByte(message[offset - 1])) ||
            (IsChatWordByte(address.back()) && offset + address.size() < message.size() &&
             IsChatWordByte(message[offset + address.size()])))
            continue;
        std::size_t index = 0;
        while (index < address.size() && FoldChatAscii(message[offset + index]) == FoldChatAscii(address[index]))
            ++index;
        if (index == address.size())
            return true;
    }
    return false;
}

inline uint32_t AddressedClassMask(std::string_view message)
{
    struct Alias
    {
        std::string_view Text;
        uint8_t ClassId;
    };
    static constexpr Alias aliases[] = {
        {"DK", CLASS_DEATH_KNIGHT}, {"死骑", CLASS_DEATH_KNIGHT}, {"死亡骑士", CLASS_DEATH_KNIGHT},
        {"XD", CLASS_DRUID},        {"德鲁伊", CLASS_DRUID},      {"小德", CLASS_DRUID},
        {"FS", CLASS_MAGE},         {"法师", CLASS_MAGE},         {"ZS", CLASS_WARRIOR},
        {"战士", CLASS_WARRIOR},    {"SM", CLASS_SHAMAN},         {"萨满", CLASS_SHAMAN},
        {"DZ", CLASS_ROGUE},        {"盗贼", CLASS_ROGUE},        {"潜行者", CLASS_ROGUE},
        {"MS", CLASS_PRIEST},       {"牧师", CLASS_PRIEST},       {"LR", CLASS_HUNTER},
        {"猎人", CLASS_HUNTER},     {"QS", CLASS_PALADIN},        {"圣骑士", CLASS_PALADIN},
        {"SS", CLASS_WARLOCK},      {"术士", CLASS_WARLOCK}};
    uint32_t mask = 0;
    for (Alias const& alias : aliases)
        if (ContainsChatAddress(message, alias.Text))
            mask |= 1u << alias.ClassId;
    return mask;
}

inline ChatRecipients RouteChatRecipients(std::string_view message, std::vector<ChatMember> const& members)
{
    ChatRecipients result;
    for (ChatMember const& member : members)
        if (ContainsChatAddress(message, member.Name))
        {
            result.Kind = AddressKind::Name;
            if (member.Eligible)
                result.Guids.push_back(member.Guid);
        }
    if (result.Kind == AddressKind::Name)
        return result;

    uint32_t mask = AddressedClassMask(message);
    if (mask)
        result.Kind = AddressKind::Class;
    for (ChatMember const& member : members)
        if (member.Eligible && (!mask || (member.ClassId < 32 && (mask & (1u << member.ClassId)))))
            result.Guids.push_back(member.Guid);
    return result;
}
}  // namespace BotMinds

#endif
