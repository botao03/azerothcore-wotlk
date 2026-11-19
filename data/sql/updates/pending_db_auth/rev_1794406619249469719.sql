ALTER TABLE `account` ADD COLUMN `session_build` SMALLINT UNSIGNED NOT NULL DEFAULT 0 AFTER `session_key`;

DELETE FROM `build_info` WHERE `build` = 13507;
INSERT INTO `build_info` (`build`, `majorVersion`, `minorVersion`, `bugfixVersion`, `hotfixVersion`) VALUES
(13507, 3, 3, 5, '');
