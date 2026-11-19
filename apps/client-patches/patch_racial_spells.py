#!/usr/bin/env python3
"""Apply the Playerbot racial changes to a 3.3.5a zhCN Spell.dbc."""

import argparse
from pathlib import Path
from struct import Struct

HEADER = Struct("<4s4I")
SPELL = Struct("<234I")
PASSIVES = (7744, 20572, 20593, 33697, 33702, 58984, 59752)
BLOOD_FURY = (20572, 33697, 33702)
ARCANE_TORRENT = {
    25046: ("能量值", "Energy"),
    28730: ("法力值", "Mana"),
    50613: ("符文能量值", "Runic Power"),
}
GIFT_OF_THE_NAARU = (28880, 59542, 59543, 59544, 59545, 59547, 59548)
FORSAKEN_TARGETS = {9484: 96, 9485: 96, 10955: 96, 10326: 100}
EFFECT_COLUMNS = tuple(range(71, 122, 3)) + (216, 229)
STONEFORM_IMMUNITY = 90000
SHADOWMELD_STEALTH = 90001
BLOOD_FURY_BONUS = 90002
EVERY_MAN_FOR_HIMSELF_BONUS = 90003


def set_fields(row, values):
    for field, value in values.items():
        row[field] = value & 0xFFFFFFFF


def clear_effects(row):
    for field in EFFECT_COLUMNS:
        row[field:field + 3] = [0, 0, 0]
    row[122:131] = [0] * 9


def read_dbc(path):
    data = path.read_bytes()
    signature, count, fields, width, string_size = HEADER.unpack_from(data)
    records_end = HEADER.size + count * width
    if (signature, fields, width, len(data)) != (b"WDBC", 234, SPELL.size, records_end + string_size):
        raise ValueError("Expected a 3.3.5a Spell.dbc with 234 fields")
    rows = {row[0]: list(row) for row in SPELL.iter_unpack(data[HEADER.size:records_end])}
    strings = bytearray(data[records_end:])
    if len(rows) != count or not strings or strings[0] != 0:
        raise ValueError("Invalid spell records or string block")
    return rows, strings


def patch(source, output):
    rows, strings = read_dbc(source)

    def get_text(row, field):
        offset = row[field]
        return strings[offset:strings.index(0, offset)].decode("utf-8")

    def set_text(row, field, value):
        if get_text(row, field) == value:
            return
        row[field] = len(strings)
        strings.extend(value.encode("utf-8") + b"\0")

    def describe(spell_id, chinese, english, chinese_aura="", english_aura=""):
        row = rows[spell_id]
        set_text(row, 174, chinese)
        set_text(row, 170, english)
        set_text(row, 191, chinese_aura)
        set_text(row, 187, english_aura)

    if get_text(rows[20555], 140) != "再生" or rows[20555][74:76] != [1, 1] or rows[20555][95:97] != [88, 116]:
        raise ValueError("Expected the zhCN Regeneration spell with its two health regeneration effects")

    for spell_id, expected in FORSAKEN_TARGETS.items():
        rows[spell_id][17] |= 0x40  # The client still sees player models as humanoids.
        if rows[spell_id][17] != expected:
            raise ValueError(f"Unexpected Forsaken compatibility mask for {spell_id}")

    if STONEFORM_IMMUNITY not in rows:
        immunity = rows[20594].copy()
        immunity[0] = STONEFORM_IMMUNITY
        rows[STONEFORM_IMMUNITY] = immunity
    rows[STONEFORM_IMMUNITY][29] = 0
    if SHADOWMELD_STEALTH not in rows:
        stealth = rows[58984].copy()
        clear_effects(stealth)
        set_fields(stealth, {
            0: SHADOWMELD_STEALTH, 2: 0, 4: 0x10000000, 5: 0x20, 6: 0, 7: 0x100,
            29: 0, 31: 0, 71: 6, 86: 1, 95: 16,
        })
        rows[SHADOWMELD_STEALTH] = stealth
    rows[SHADOWMELD_STEALTH][32] = 0x4A3006  # Movement starts a one-second countdown on the server.

    for spell_id, racial in ((BLOOD_FURY_BONUS, 33697), (EVERY_MAN_FOR_HIMSELF_BONUS, 59752)):
        original = rows[racial]
        bonus = [0] * 234
        bonus[133:135] = original[133:135]
        bonus[136:153] = original[136:153]
        set_fields(bonus, {
            0: spell_id, 4: 0x80000000, 7: 0x100, 8: 0x40, 40: 21, 46: 1, 49: 5, 68: -1,
            71: 6, 80: 3, 86: 1, 95: 4, 186: original[186], 203: original[186], 225: 1,
        })
        rows.setdefault(spell_id, bonus)

    for spell_id in PASSIVES:
        row = rows[spell_id]
        clear_effects(row)
        set_fields(row, {
            1: 0, 2: 0, 4: 0x40, 5: 0, 6: 0, 7: 0x100, 8: 0, 22: 0, 29: 0, 30: 0, 31: 0, 32: 0,
            40: 0, 71: 6, 86: 1, 95: 4, 131: 0, 132: 0, 205: 0, 206: 0,
        })

    describe(7744, "我是亡灵！", "I am undead!")
    set_fields(rows[20555], {80: 399, 81: 39})
    describe(20555, "脱离战斗时，自然生命回复速度为基础速度的500%。战斗中为基础速度的200%。",
             "Natural health regeneration is 500% of the base rate out of combat and 200% in combat.")
    set_fields(rows[20550], {80: 19, 95: 133})
    describe(20550, "生命值上限提高$s1%。", "Increases maximum health by $s1%.")

    health_zh = "生命值低于50%时获得1层增益，降至40%、30%、20%时各再叠加1层，10%及以下达到5层。"
    health_en = "Gain one stack below 50% health and another at 40%, 30%, and 20%, up to 5 stacks at 10% or less. "
    blood_fury_zh = "每层使攻击强度和法术强度提高3%，最多提高15%。"
    blood_fury_en = "Increases attack power and spell power by 3% per stack, up to 15%."
    for spell_id in BLOOD_FURY:
        describe(spell_id, health_zh + blood_fury_zh + "此效果不可驱散。",
                 health_en + blood_fury_en + " This effect cannot be dispelled.")
    describe(BLOOD_FURY_BONUS, blood_fury_zh, blood_fury_en, blood_fury_zh, blood_fury_en)
    reduction_zh = "每层使受到的伤害降低3%，最多降低15%。"
    reduction_en = "Reduces damage taken by 3% per stack, up to 15%."
    describe(59752, health_zh + reduction_zh + "此效果不可驱散。",
             health_en + reduction_en + " This effect cannot be dispelled.")
    set_fields(rows[EVERY_MAN_FOR_HIMSELF_BONUS], {80: -3, 95: 87, 110: 127})
    describe(EVERY_MAN_FOR_HIMSELF_BONUS, reduction_zh, reduction_en, reduction_zh, reduction_en)

    for spell_id, (chinese, english) in ARCANE_TORRENT.items():
        set_fields(rows[spell_id], {29: 300000, 72: 137, 81: 99})
        describe(spell_id,
                 f"使半径$a1码内的所有敌人沉默$d，恢复你全部的{chinese}。"
                 "还可中断非玩家敌人的施法，持续$32747d。冷却时间5分钟。",
                 f"Silences enemies within $a1 yards for $d and restores all of your {english}. "
                 "Also interrupts non-player spellcasting for $32747d. 5 minute cooldown.", "沉默。", "Silenced.")

    set_fields(rows[20594], {
        4: 0x01000000, 5: 0x20, 6: 0x00020000, 9: 0, 29: 60000, 40: 21, 80: 9, 81: -21, 82: -21,
        95: 101, 96: 193, 97: 4, 110: 1, 111: 0, 112: 0, 205: 133, 206: 1000,
    })
    describe(20594,
             "开启时移除流血、中毒和疾病效果，开启期间免疫这些效果。护甲提高10%，"
             "移动速度、攻击速度和施法速度降低20%。再次施放可关闭，冷却时间1分钟。受控时无法施放。",
             "Activation removes bleeds, poisons, and diseases and grants immunity to them while active. "
             "Armor increased by 10%. Movement, attack, and casting speeds reduced by 20%. "
             "Cast again to deactivate. 1 minute cooldown. Cannot be used while under loss of control effects.",
             "免疫流血、中毒和疾病。护甲提高10%。移动速度、攻击速度和施法速度降低20%。",
             "Immune to bleeds, poisons, and diseases. Armor increased by 10%. "
             "Movement, attack, and casting speeds reduced by 20%.")
    describe(STONEFORM_IMMUNITY, "移除并免疫流血、中毒和疾病效果。",
             "Removes bleeds, poisons, and diseases and grants immunity to them.")
    describe(20593, "工程学工具的使用冷却时间缩短50%。",
             "Reduces the use cooldown of engineering devices by 50%.")

    describe(58984,
             "夜晚（18:00至次日06:00）脱离战斗后，站立不动10秒即进入潜行。"
             "一旦移动，1秒后解除影遁，即使立即停下也会解除。施法或进入战斗会立即解除影遁。",
             "At night (18:00 to 06:00), remain standing still out of combat for 10 seconds to enter stealth. "
             "Any movement ends Shadowmeld after 1 second, even if you stop. Casting or entering combat ends it immediately.")
    describe(SHADOWMELD_STEALTH, "遁入阴影。", "Melded into the shadows.", "影遁。", "Shadowmelded.")
    quickness = rows[20582]
    clear_effects(quickness)
    set_fields(quickness, {71: 6, 72: 6, 73: 6, 86: 1, 87: 1, 88: 1, 95: 290, 96: 4, 97: 193})
    describe(20582,
             "白天（06:00至18:00）暴击率提高5%。夜晚移动速度、施法速度和攻击速度提高5%。",
             "Increases critical strike chance by 5% during the day (06:00 to 18:00). "
             "At night, movement, casting, and attack speeds are increased by 5%.")

    for spell_id in GIFT_OF_THE_NAARU:
        row = rows[spell_id]
        set_fields(row, {29: 300000, 89: 56, 92: 28})
        chinese = get_text(row, 174).replace(
            "治疗目标", "治疗同一地图、同一位面内的小队或团队成员（包括自己）")
        english = get_text(row, 170).replace(
            "Heals the target", "Heals you and your party or raid on the same map and phase")
        set_text(row, 174, chinese + "冷却时间5分钟。")
        if english:
            set_text(row, 170, english + " 5 minute cooldown.")

    output.write_bytes(HEADER.pack(b"WDBC", len(rows), 234, SPELL.size, len(strings))
                       + b"".join(SPELL.pack(*row) for row in rows.values()) + strings)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    patch(args.source, args.output)


if __name__ == "__main__":
    main()
