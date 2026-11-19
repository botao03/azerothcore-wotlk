-- Remove the old active racials' triggered effects. Stoneform now handles its cleanse separately.
DELETE FROM `spell_linked_spell` WHERE `type` = 0 AND (`spell_trigger`, `spell_effect`) IN
  ((7744, 72757), (20594, 65116), (42292, 72752), (58984, 59646), (58984, 62196), (59752, 72752));

DELETE FROM `spell_script_names`
WHERE `spell_id` IN (72752, 72757) AND `ScriptName` = 'spell_pvp_trinket_wotf_shared_cd';
