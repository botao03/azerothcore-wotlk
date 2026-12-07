-- A saved aura retains its original duration and effect amounts on login.
DELETE FROM `character_aura` WHERE `spell` = 20594 AND `maxDuration` = -1;
