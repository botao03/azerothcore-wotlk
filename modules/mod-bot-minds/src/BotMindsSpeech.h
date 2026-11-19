/*
 * Chat-only adaptation of mod-bot-minds by Tom Glenn <hello@tomglenn.co.uk>.
 * Source: 3af0d3996fb49842b9f159d7f778b164e49e32f4. See UPSTREAM.md and LICENSE (AGPL-3.0).
 */

#ifndef BOT_MINDS_SPEECH_H
#define BOT_MINDS_SPEECH_H

#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace BotMinds
{
inline std::size_t ChatSentenceBreakWidth(std::string_view text, std::size_t offset)
{
    std::string_view rest = text.substr(offset);
    for (std::string_view punctuation : {"。", "！", "？", "…"})
        if (rest.starts_with(punctuation))
            return punctuation.size();
    char character = text[offset];
    if (character == '!' || character == '?' || character == '\n' || character == '\r')
        return 1;
    if (character == '.' && (offset + 1 == text.size() ||
        std::isspace(static_cast<unsigned char>(text[offset + 1]))))
        return 1;
    return 0;
}

inline std::vector<std::string> SplitChatSentences(std::string_view text)
{
    std::vector<std::string> sentences;
    std::size_t begin = 0;
    auto append = [&](std::size_t end)
    {
        while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])))
            ++begin;
        while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])))
            --end;
        if (end > begin)
            sentences.emplace_back(text.substr(begin, end - begin));
    };
    for (std::size_t offset = 0; offset < text.size();)
    {
        std::size_t width = ChatSentenceBreakWidth(text, offset);
        if (!width)
        {
            ++offset;
            continue;
        }
        offset += width;
        while (offset < text.size())
        {
            width = ChatSentenceBreakWidth(text, offset);
            if (!width)
                for (std::string_view closer : {"”", "’", "」", "』", "\"", "'", ")", "）"})
                    if (text.substr(offset).starts_with(closer))
                    {
                        width = closer.size();
                        break;
                    }
            if (!width)
                break;
            offset += width;
        }
        append(offset);
        begin = offset;
    }
    append(text.size());
    return sentences;
}
}  // namespace BotMinds

#endif
