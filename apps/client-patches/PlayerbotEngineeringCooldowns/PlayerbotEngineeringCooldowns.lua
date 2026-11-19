local items = {}
local shared = {}
local cooldownFrames = setmetatable({}, { __mode = "k" })
local endTimeTolerance = 0.25

local function ItemKey(itemId, enchantmentId)
  if enchantmentId > 0 then
    return "enchant:" .. enchantmentId
  end
  return itemId
end

local function ItemFromLink(link)
  if not link then
    return
  end
  local itemId, enchantmentId = link:match("item:(%d+):(%d*)")
  return tonumber(itemId), tonumber(enchantmentId) or 0
end

local function ItemFromAction(slot)
  local kind, id = GetActionInfo(slot)
  if kind == "item" then
    return id, 0
  end
  if kind ~= "macro" or not id then
    return
  end

  local name, link = GetMacroItem(id)
  local itemId, enchantmentId = ItemFromLink(link or name)
  if not itemId and name then
    link = select(2, GetItemInfo(name))
    itemId, enchantmentId = ItemFromLink(link)
  end
  return itemId, enchantmentId, link
end

local function ItemSpellKey(item)
  local name, rank = GetItemSpell(item)
  if name then
    return name .. ":" .. (rank or "")
  end
end

local function ActiveCooldown(cache, key, now)
  local cooldown = cache[key]
  if cooldown and cooldown.ends > now then
    return cooldown
  end
  if cooldown then
    cache[key] = nil
  end
end

local function UpdateCooldown(frame, source, button, bag)
  if not next(items) and not next(shared) then
    return
  end

  local itemId, enchantmentId, item, start, duration, enabled
  if source == "action" then
    itemId, enchantmentId, item = ItemFromAction(button.action)
    if itemId then
      start, duration, enabled = GetActionCooldown(button.action)
    end
  elseif source == "bag" then
    item = GetContainerItemLink(bag, button:GetID())
    itemId, enchantmentId = ItemFromLink(item)
    if itemId then
      start, duration, enabled = GetContainerItemCooldown(bag, button:GetID())
    end
  else
    item = GetInventoryItemLink("player", button:GetID())
    itemId, enchantmentId = ItemFromLink(item)
    if itemId then
      start, duration, enabled = GetInventoryItemCooldown("player", button:GetID())
    end
  end

  if not itemId then
    return
  end

  local now = GetTime()
  local cooldown = ActiveCooldown(items, ItemKey(itemId, enchantmentId), now)
  if enchantmentId > 0 and not cooldown then
    cooldown = ActiveCooldown(items, itemId, now)
  end
  local category = next(shared) and ActiveCooldown(shared, ItemSpellKey(item or itemId), now)
  if category and (not cooldown or category.ends > cooldown.ends) then
    cooldown = category
  end

  -- Keep a longer cooldown already reported by the client, such as a cooldown from equipping the item.
  if cooldown and start and duration and enabled == 1 and start + duration <= cooldown.ends + endTimeTolerance then
    CooldownFrame_SetTimer(frame, cooldown.start, cooldown.duration, 1)
  end
end

local function TrackCooldown(source, button, bag)
  local name = button:GetName()
  local frame = name and _G[name .. "Cooldown"]
  if frame then
    local args = cooldownFrames[frame]
    if args then
      args[3] = bag
    else
      cooldownFrames[frame] = { source, button, bag }
    end
    UpdateCooldown(frame, source, button, bag)
  end
end

hooksecurefunc("ActionButton_UpdateCooldown", function(button)
  TrackCooldown("action", button)
end)
hooksecurefunc("ContainerFrame_UpdateCooldown", function(bag, button)
  TrackCooldown("bag", button, bag)
end)
hooksecurefunc("PaperDollItemSlotButton_Update", function(button)
  TrackCooldown("equipment", button)
end)

local function RecordCooldown(cache, key, spellId, start, milliseconds)
  local duration = milliseconds / 1000
  cache[key] = { spellId = spellId, start = start, duration = duration, ends = start + duration }
end

local function RefreshCooldowns(self)
  self:SetScript("OnUpdate", nil)
  for frame, args in pairs(cooldownFrames) do
    if args[2]:IsVisible() then
      UpdateCooldown(frame, unpack(args))
    end
  end
end

local function ClearCooldown(spellId)
  for key, cooldown in pairs(items) do
    if cooldown.spellId == spellId then
      items[key] = nil
    end
  end
  for key, cooldown in pairs(shared) do
    if cooldown.spellId == spellId then
      shared[key] = nil
    end
  end
end

local listener = CreateFrame("Frame")
listener:RegisterEvent("CHAT_MSG_ADDON")
listener:RegisterEvent("PLAYER_LOGOUT")
listener:SetScript("OnEvent", function(_, event, prefix, message, channel, sender)
  if event == "PLAYER_LOGOUT" then
    wipe(items)
    wipe(shared)
    return
  end

  local _, race = UnitRace("player")
  if race ~= "Gnome" or prefix ~= "ACEngCooldown" or channel ~= "WHISPER" or sender ~= UnitName("player") then
    return
  end

  local now = GetTime()
  local itemId, enchantmentId, spellId, duration = message:match("^item (%d+) (%d+) (%d+) (%d+)$")
  if itemId then
    local key = ItemKey(tonumber(itemId), tonumber(enchantmentId))
    RecordCooldown(items, key, tonumber(spellId), now, tonumber(duration))
  else
    local sharedDuration, spells = message:match("^shared (%d+) ([%d ]+)$")
    if sharedDuration then
      for id in spells:gmatch("%d+") do
        local name, rank = GetSpellInfo(tonumber(id))
        if name then
          local key = name .. ":" .. (rank or "")
          RecordCooldown(shared, key, tonumber(id), now, tonumber(sharedDuration))
        end
      end
    else
      local cleared = tonumber(message:match("^clear (%d+)$"))
      if not cleared then
        return
      end
      ClearCooldown(cleared)
    end
  end

  -- Run after the client has processed its native item cooldown packets.
  listener:SetScript("OnUpdate", RefreshCooldowns)
end)
