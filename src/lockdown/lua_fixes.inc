{"ue4ss/Mods/ConsoleEnablerMod/Scripts/main.lua", R"LUA(--########################
-- DEFINITIONS
--########################
-- state
local UEHelpers = require("UEHelpers")
local Pre, Post = -1, -1
local WasConsoleCreated = false
-- CONFIGURATION
-- you can edit the key names to your liking, make sure they match UE names
local IsDynamicViewport = false
local KeysToAdd = {
    UEHelpers.FindFName("Tilde"),
    UEHelpers.FindFName("F10")
}

-- sabyOS Hotfix 37: the stock script called UnregisterHook() inside its own
-- ClientRestart callback. UE4SS then frees that callback, and the next
-- ClientRestart (server join, map travel) can crash or freeze the game in
-- UE4SS.dll. This copy keeps the hook registered and does nothing after the
-- console exists. The engine calls are pcall-guarded so a missing object or
-- a Lua error only prints a line and never stops ClientRestart.

--########################
-- OWN LOGIC
--########################
local function RemapConsoleKeys()
    local ok, err = pcall(function()
        -- Change console key
        local InputSettings = StaticFindObject("/Script/Engine.Default__InputSettings") ---@cast InputSettings UInputSettings
        if not InputSettings or not InputSettings:IsValid() then print("[ConsoleEnabler] InputSettings not found, could not change console key\n") return end

        local ConsoleKeys = InputSettings.ConsoleKeys
        for _, KeyName in ipairs(KeysToAdd) do
            if KeyName ~= NAME_None then
                local KeyIsAlreadySet = false
                for i = 1, #ConsoleKeys do
                    if ConsoleKeys[i].KeyName == KeyName then
                        KeyIsAlreadySet = true
                        break
                    end
                end
                if not KeyIsAlreadySet then
                    ConsoleKeys[#ConsoleKeys + 1].KeyName = KeyName
                end
            end
        end

        for i = 1, #ConsoleKeys do
            print(string.format("[ConsoleEnabler] ConsoleKey[%d]: %s\n", i, ConsoleKeys[i].KeyName:ToString()))
        end
    end)
    if not ok then
        print("[ConsoleEnabler] RemapConsoleKeys failed: " .. tostring(err) .. "\n")
    end
end

local function CreateConsole()
    local ok, err = pcall(function()
        local Engine = UEHelpers.GetEngine()
        if not Engine or not Engine:IsValid() then print("[ConsoleEnabler] Was unable to find an instance of UEngine\n") return end

        local ConsoleClass = StaticFindObject("/Script/Engine.Console") ---@type UClass
        local GameViewport = Engine.GameViewport
        if not GameViewport or not GameViewport:IsValid() then
            print("[ConsoleEnabler] GameViewport is invalid\n")
            return
        end
        local ViewportConsole = GameViewport.ViewportConsole
        if (ViewportConsole and ViewportConsole:IsValid()) then
            -- Console already exists, let's just remap the keys
            WasConsoleCreated = true
            RemapConsoleKeys()
        elseif (ConsoleClass and ConsoleClass:IsValid()) then
            local CreatedConsole = StaticConstructObject(ConsoleClass, GameViewport) ---@cast CreatedConsole UConsole
            if not CreatedConsole or not CreatedConsole:IsValid() then print("[CreateConsole] Was unable to construct an UConsole object\n") return end

            GameViewport.ViewportConsole = CreatedConsole
            WasConsoleCreated = true
            RemapConsoleKeys()
        else
            print("ConsoleClass, GameViewport, or ViewportConsole is invalid\n")
        end
    end)
    if not ok then
        print("[ConsoleEnabler] CreateConsole failed: " .. tostring(err) .. "\n")
    end
end


--########################
-- ENTRY POINT
--########################

--- In cases where ClientRestart runs earlier than ExecuteInGameThread
if (not WasConsoleCreated or IsDynamicViewport) then
    ExecuteInGameThread(CreateConsole)
end

--- We only need to create console once since it is a VP singleton.
--- sabyOS: keep this hook registered. Do NOT call UnregisterHook here.
Pre, Post = RegisterHook("/Script/Engine.PlayerController:ClientRestart",
---@param Context RemoteUnrealParam<APlayerController>
function(Context)
    if (not WasConsoleCreated or IsDynamicViewport) then
        CreateConsole()
    end
end)
)LUA"},
{"ue4ss/Mods/CheatManagerEnablerMod/Scripts/main.lua", R"LUA(-- sabyOS Hotfix 37: the stock script indexed PlayerController.CheatManager
-- and called StaticConstructObject() directly inside the ClientRestart hook,
-- and fell back to StaticFindObject() inside the hook. A Lua error or a
-- missing object in this hook can stop the join handshake. This copy wraps
-- the whole hook body in pcall and has no StaticFindObject fallback.
---@param self RemoteUnrealParam<APlayerController>
---@param NewPawn RemoteUnrealParam<APawn>
RegisterHook("/Script/Engine.PlayerController:ClientRestart", function(self, NewPawn)
    local ok, err = pcall(function()
        local PlayerController = self:get()
        if not PlayerController or not PlayerController:IsValid() then
            return
        end

        local okExisting, ExistingCheatManager = pcall(function()
            return PlayerController.CheatManager
        end)
        if okExisting and ExistingCheatManager and ExistingCheatManager:IsValid() then
            print("[CheatManagerEnabler] CheatManager already exist, skipping restoration\n")
            return
        end

        local CheatManagerClass = PlayerController.CheatClass
        if not CheatManagerClass or not CheatManagerClass:IsValid() then
            print("[CheatManagerEnabler] Controller:CheatClass is nullptr, could not enable Cheat Manager\n")
            return
        end

        local CreatedCheatManager = StaticConstructObject(CheatManagerClass, PlayerController)
        if CreatedCheatManager and CreatedCheatManager:IsValid() then
            print(string.format("[CheatManagerEnabler] Constructed CheatManager [0x%X]\n", CreatedCheatManager:GetAddress()))

            PlayerController.CheatManager = CreatedCheatManager
            print("[CheatManagerEnabler] Enabled CheatManager\n")
        else
            print("[CheatManagerEnabler] Was unable to construct CheatManager, therefore, could not enable Cheat Manager\n")
        end
    end)
    if not ok then
        print("[CheatManagerEnabler] ClientRestart hook failed: " .. tostring(err) .. "\n")
    end
end)
)LUA"},
