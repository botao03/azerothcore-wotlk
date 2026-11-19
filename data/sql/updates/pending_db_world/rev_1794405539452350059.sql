-- Omit passive racial spells from the action bars of newly created characters.
DELETE FROM `playercreateinfo_action`
WHERE `type` = 0 AND (`race`, `action`) IN
  ((1, 59752), (2, 20572), (2, 33697), (2, 33702), (4, 58984));
