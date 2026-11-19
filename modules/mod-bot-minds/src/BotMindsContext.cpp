#include "BotMindsContext.h"

#include "BotMinds.h"
#include "DBCStores.h"
#include "ItemTemplate.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QuestDef.h"
#include "StringFormat.h"

#include <algorithm>
#include <vector>

namespace BotMinds
{
namespace
{
std::string AreaName(uint32 id, LocaleConstant locale = LOCALE_zhCN)
{
    AreaTableEntry const* area = sAreaTableStore.LookupEntry(id);
    if (!area)
        return {};
    char const* name = area->area_name[locale];
    if (!name || !*name)
        name = area->area_name[LOCALE_enUS];
    return name ? name : "";
}

std::string LocationName(Player const* player)
{
    std::string zone = AreaName(player->GetZoneId());
    std::string area = AreaName(player->GetAreaId());
    if (zone.empty())
        return area.empty() ? "未知地区" : area;
    if (!area.empty() && area != zone)
        return zone + "—" + area;
    return zone;
}

std::string QuestText(std::string const& original, std::vector<std::string> const* localized)
{
    std::string text = original;
    if (localized)
        ObjectMgr::GetLocaleString(*localized, LOCALE_zhCN, text);
    return text;
}

std::string RewardName(uint32 id)
{
    ItemTemplate const* item = sObjectMgr->GetItemTemplate(id);
    if (!item)
        return {};
    std::string name = item->Name1;
    if (ItemLocale const* locale = sObjectMgr->GetItemLocale(id))
        ObjectMgr::GetLocaleString(locale->Name, LOCALE_zhCN, name);
    return name;
}
}

std::string MakeLocationContext(Player const* bot, Player const* player)
{
    bool together = bot->GetMap() == player->GetMap() && bot->InSamePhase(player) &&
        bot->GetZoneId() == player->GetZoneId() && bot->GetAreaId() == player->GetAreaId() &&
        bot->IsWithinDistInMap(player, 60.0f);
    return Acore::StringFormat(
        " 服务器实时位置：你在{}（地图{}，区域{}，子区域{}）；玩家{}在{}（地图{}，区域{}，子区域{}）。"
        "是否在同一具体地点且相距60码以内：{}。"
        "问‘这是哪/这里是哪’时优先解释玩家的具体地点，问‘你在哪’时解释你的位置。"
        "地点有子区域时应说出‘大区域的具体地点’，不能只报大区域名。"
        "只有确认同处一地才能说‘我们现在在’，否则分清‘你那里’和‘我这里’。"
        "位置标签不证明眼前有某只怪物、物体或某个事件正在发生。",
        LocationName(bot), bot->GetMapId(), bot->GetZoneId(), bot->GetAreaId(),
        player->GetName(), LocationName(player), player->GetMapId(), player->GetZoneId(), player->GetAreaId(),
        together ? "是" : "否");
}

std::string MakeLocalQuestContext(Player const* player)
{
    struct Candidate
    {
        Quest const* Template;
        uint32 Relevance;
    };
    std::vector<Candidate> candidates;
    uint32 zone = player->GetZoneId();
    uint32 area = player->GetAreaId();
    if (!zone && !area)
        return {};
    std::string areaName = AreaName(area);
    std::string englishArea = AreaName(area, LOCALE_enUS);
    bool subarea = area && area != zone;
    for (auto const& [id, quest] : sObjectMgr->GetQuestTemplates())
    {
        int32 questZone = quest->GetZoneOrSort();
        if (questZone <= 0 || (static_cast<uint32>(questZone) != zone && static_cast<uint32>(questZone) != area))
            continue;
        uint32 races = quest->GetAllowableRaces();
        if (races && !(races & player->getRaceMask()))
            continue;
        uint32 relevance = subarea && static_cast<uint32>(questZone) == area ? 3 : 1;
        if (subarea && relevance != 3)
        {
            QuestLocale const* locale = sObjectMgr->GetQuestLocale(id);
            auto mentionsArea = [&](std::string const& text)
            {
                return (!areaName.empty() && text.find(areaName) != std::string::npos) ||
                    (!englishArea.empty() && text.find(englishArea) != std::string::npos);
            };
            if (mentionsArea(quest->GetTitle()) || mentionsArea(quest->GetDetails()) ||
                mentionsArea(quest->GetObjectives()) ||
                (locale && (mentionsArea(QuestText(quest->GetTitle(), &locale->Title)) ||
                            mentionsArea(QuestText(quest->GetDetails(), &locale->Details)) ||
                            mentionsArea(QuestText(quest->GetObjectives(), &locale->Objectives)))))
                relevance = 2;
        }
        candidates.push_back({quest, relevance});
    }
    std::sort(candidates.begin(), candidates.end(), [](Candidate const& left, Candidate const& right)
    {
        if (left.Relevance != right.Relevance)
            return left.Relevance > right.Relevance;
        return left.Template->GetQuestId() < right.Template->GetQuestId();
    });
    if (candidates.empty())
        return {};
    std::string context =
        " 以下是玩家所在地区的服务器任务模板摘录，仅作故事和奖励来源，不是玩家或机器人的任务日志。"
        "同大区域的任务未必发生在当前子区域；只在与提问相关时引用，不要强行串联。"
        "模板不证明可接、已接、已完成、当前事件或角色拥有装备，奖励也不是怪物掉落。"
        "任务文本中的称呼和占位符不是你的经历。";
    for (std::size_t index = 0; index < std::min<std::size_t>(4, candidates.size()); ++index)
    {
        Candidate const& candidate = candidates[index];
        Quest const* quest = candidate.Template;
        QuestLocale const* locale = sObjectMgr->GetQuestLocale(quest->GetQuestId());
        context += Acore::StringFormat(
            " [任务{}，关联范围：{}，最低等级{}；名称：{}；目标：{}；背景摘录：{}",
            quest->GetQuestId(), candidate.Relevance > 1 ? "具体地点" : "大区域", quest->GetMinLevel(),
            ClipUtf8(QuestText(quest->GetTitle(), locale ? &locale->Title : nullptr), 80),
            ClipUtf8(QuestText(quest->GetObjectives(), locale ? &locale->Objectives : nullptr), 160),
            ClipUtf8(QuestText(quest->GetDetails(), locale ? &locale->Details : nullptr), 320));
        auto appendRewards = [&](auto const& rewards, char const* label)
        {
            uint32 count = 0;
            for (uint32 id : rewards)
            {
                std::string name = RewardName(id);
                if (name.empty())
                    continue;
                context += Acore::StringFormat("；{}：{}", label, ClipUtf8(name, 80));
                if (++count == 3)
                    break;
            }
        };
        appendRewards(quest->RewardItemId, "固定奖励");
        appendRewards(quest->RewardChoiceItemId, "可选奖励之一");
        context += "]";
    }
    return context;
}
}
