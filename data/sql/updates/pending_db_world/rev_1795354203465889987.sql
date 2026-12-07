START TRANSACTION;

DELETE FROM `spell_linked_spell` WHERE `type` = 0 AND (`spell_trigger`, `spell_effect`) IN
  ((7744, 72757), (20594, 65116), (42292, 72752), (59752, 72752));
DELETE FROM `spell_linked_spell` WHERE `type` = 0 AND `spell_trigger` = 58984 AND `spell_effect` IN (59646, 62196);
INSERT INTO `spell_linked_spell` (`spell_trigger`, `spell_effect`, `type`, `comment`) VALUES
(7744, 72757, 0, 'Will of the Forsaken Cooldown Trigger (WOTF)'),
(20594, 65116, 0, 'Stoneform'),
(42292, 72752, 0, 'Will of the Forsaken Cooldown Trigger'),
(58984, 59646, 0, 'Shadowmeld: Sanctuary'),
(58984, 62196, 0, 'Shadowmeld: Force deselect'),
(59752, 72752, 0, 'Will of the Forsaken Cooldown Trigger');

DELETE FROM `spell_script_names` WHERE `spell_id` IN (72752, 72757) AND `ScriptName`='spell_pvp_trinket_wotf_shared_cd';
INSERT INTO `spell_script_names` (`spell_id`, `ScriptName`) VALUES
(72752, 'spell_pvp_trinket_wotf_shared_cd'),
(72757, 'spell_pvp_trinket_wotf_shared_cd');

DELETE FROM `playercreateinfo_action` WHERE (`race`, `class`, `button`) IN
  ((1, 1, 82), (1, 2, 9), (1, 4, 10), (1, 5, 9), (1, 6, 11), (1, 8, 9), (1, 9, 9),
   (2, 1, 74), (2, 3, 3), (2, 4, 4), (2, 6, 10), (2, 7, 3), (2, 9, 2),
   (4, 1, 74), (4, 3, 3), (4, 4, 4), (4, 5, 2), (4, 6, 10));
DELETE FROM `playercreateinfo_action` WHERE `race` = 4 AND `class` = 11 AND `button` IN (2, 74);
INSERT INTO `playercreateinfo_action` (`race`, `class`, `button`, `action`, `type`) VALUES
(1, 1, 82, 59752, 0),
(1, 2, 9, 59752, 0),
(1, 4, 10, 59752, 0),
(1, 5, 9, 59752, 0),
(1, 6, 11, 59752, 0),
(1, 8, 9, 59752, 0),
(1, 9, 9, 59752, 0),
(2, 1, 74, 20572, 0),
(2, 3, 3, 20572, 0),
(2, 4, 4, 20572, 0),
(2, 6, 10, 20572, 0),
(2, 7, 3, 33697, 0),
(2, 9, 2, 33702, 0),
(4, 1, 74, 58984, 0),
(4, 3, 3, 58984, 0),
(4, 4, 4, 58984, 0),
(4, 5, 2, 58984, 0),
(4, 6, 10, 58984, 0),
(4, 11, 2, 58984, 0),
(4, 11, 74, 58984, 0);

COMMIT;
