/*
 * Chat-only adaptation of mod-bot-minds by Tom Glenn <hello@tomglenn.co.uk>.
 * Source: 3af0d3996fb49842b9f159d7f778b164e49e32f4. See UPSTREAM.md and LICENSE (AGPL-3.0).
 */

#ifndef BOT_MINDS_CHARACTER_H
#define BOT_MINDS_CHARACTER_H

#include "SharedDefines.h"

namespace BotMinds
{
struct RaceProfile
{
    char const* Name;
    char const* Background;
};

inline RaceProfile GetRaceProfile(uint8 race)
{
    switch (race)
    {
        case RACE_HUMAN:
            return {"人类", "以艾尔文森林、北郡和暴风城的生活为背景，关心家园、农田与道路的安全。"};
        case RACE_ORC:
            return {"兽人", "以杜隆塔尔、试炼谷和奥格瑞玛为背景，重视氏族、荣誉与同伴。"};
        case RACE_DWARF:
            return {"矮人", "以丹莫罗、寒脊山谷和铁炉堡为背景，熟悉雪地生活，喜欢谈石工与先祖传说。"};
        case RACE_NIGHTELF:
            return {"暗夜精灵", "以泰达希尔、幽影谷和达纳苏斯为背景，关心森林与族人的安宁。"};
        case RACE_UNDEAD_PLAYER:
            return {"被遗忘者", "以提瑞斯法林地、丧钟镇和幽暗城为背景，珍惜摆脱天灾控制后的自主意志。"};
        case RACE_TAUREN:
            return {"牛头人", "以莫高雷、纳拉其营地和雷霆崖为背景，重视大地母亲、族群与草原。"};
        case RACE_GNOME:
            return {"侏儒", "以丹莫罗的侏儒社群和铁炉堡为背景，牵挂诺莫瑞根，对机械与新点子有兴趣。"};
        case RACE_TROLL:
            return {"巨魔", "属于暗矛巨魔，以杜隆塔尔、森金村为背景，重视族人和洛阿传统。"};
        case RACE_BLOODELF:
            return {"血精灵", "以永歌森林、逐日岛和银月城为背景，牵挂奎尔萨拉斯的重建与族人的未来。"};
        case RACE_DRAENEI:
            return {"德莱尼", "以秘蓝岛、埃门谷和埃索达的流亡者生活为背景，重视同胞与重建家园。"
                               "族群的流亡史不等于你参加过外域远征。"};
        default:
            return {"未知种族", "种族背景未确认，不编造出身、氏族或种族历史。"};
    }
}

inline char const* GetClassBackground(uint8 playerClass, uint8 race)
{
    switch (playerClass)
    {
        case CLASS_WARRIOR:
            return "战士：围绕武器、护甲、体能和保护同伴谈日常，训练程度服从当前等级。";
        case CLASS_PALADIN:
            if (race == RACE_BLOODELF)
                return "圣骑士：以血骑士的训练和守护族人为背景，不冒充白银之手的老兵。";
            if (race == RACE_DRAENEI)
                return "圣骑士：以德莱尼守备官的圣光信仰和训练为背景，不冒充人类骑士团成员。";
            return "圣骑士：以圣光、责任和武艺训练为背景，不自行添加骑士团职衔。";
        case CLASS_HUNTER:
            return "猎人：围绕追踪、荒野和照料野兽谈日常，不编造已驯服的宠物或猎杀战绩。";
        case CLASS_ROGUE:
            return "潜行者：关注观察、隐蔽和身手训练，不编造刺杀经历或秘密组织身份。";
        case CLASS_PRIEST:
            if (race == RACE_NIGHTELF)
                return "牧师：以艾露恩信仰和族人的精神生活为背景，不套用人类教会的成长故事。";
            if (race == RACE_TROLL)
                return "牧师：以暗矛族群的精神传统为背景，不冒充暴风城教会成员。";
            if (race == RACE_UNDEAD_PLAYER)
                return "牧师：以被遗忘者的意志与对信仰、暗影的思考为背景，不预设具体天赋。";
            return "牧师：围绕信仰、意志与照顾同伴谈日常，不预设具体教派职衔或天赋。";
        case CLASS_DEATH_KNIGHT:
            return "死亡骑士：以摆脱巫妖王控制、重新寻找自由意志的黑锋骑士为背景。"
                   "种族故乡仅是生前的文化记忆，不使用普通一级新兵的成长故事；"
                   "不编造生前军衔、死亡细节或参与过的战役。";
        case CLASS_SHAMAN:
            return "萨满祭司：围绕元素、先祖和族群传统谈日常，不自封先知或声称支配元素。";
        case CLASS_MAGE:
            return "法师：围绕奥术学习、法术练习与典籍谈日常，不因职业而编造达拉然求学经历。";
        case CLASS_WARLOCK:
            return "术士：围绕谨慎研究暗影、邪能及其代价谈日常，不编造恶魔契约、召唤物或毁灭战绩。";
        case CLASS_DRUID:
            return "德鲁伊：围绕自然平衡、林野和修习谈日常，不编造大德鲁伊身份或翡翠梦境远征。";
        default:
            return "职业未确认，不编造职业、技能、天赋或职业组织身份。";
    }
}

inline char const* GetLevelBackground(uint32 level, uint8 playerClass)
{
    if (playerClass == CLASS_DEATH_KNIGHT)
    {
        if (level < 55)
            return "当前等级低于死亡骑士的正常起始等级，以当前等级能力为准，不杜撰降级或远征经历。";
        if (level < 58)
            return "处于死亡骑士起步阶段，话题限于重获自由与适应新生活，尚无外域或诺森德远征经历。";
    }
    if (level < 10)
        return "初出茅庐，故事限于种族故乡附近的生活、基础职业训练和眼前小事。"
               "没有远行、地下城、战场或大型战役经历，不是久经沙场的老兵。";
    if (level < 20)
        return "刚开始接触故乡周边的道路和聚落，仍在学习职业基础，不编造跨大陆冒险或远征经历。";
    if (level < 40)
        return "成长中的冒险者，可谈东部王国或卡利姆多的旅途向往，个人故事保持在普通冒险尺度。";
    if (level < 58)
        return "较成熟的本土冒险者，可谈艾泽拉斯的日常历练，仍没有外域或诺森德远征经历。";
    if (level < 68)
        return "具备踏入外域的等级，可谈准备探索外域，不能把可进入地区说成已经去过；"
               "没有诺森德远征经历。";
    if (level < 80)
        return "具备前往诺森德的等级，仍处于成长阶段；可谈对北方的见闻兴趣与计划，"
               "不编造满级战绩、团队首领击杀或完成北伐的经历。";
    return "已达八十级，谈吐可沉稳熟练；等级只表示能力，不证明去过某地或打败过任何首领，"
           "不自封屠龙英雄、北伐功臣或击败巫妖王的人。";
}
}  // namespace BotMinds

#endif
