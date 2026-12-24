local SourceUrl = "https://raw.githubusercontent.com/taze292/astra/main/Roblox%20Scripts/Decompile.luau"

local Downloaded, Source = pcall(game.HttpGet, game, SourceUrl)
if not Downloaded or type(Source) ~= "string" then
    return nil
end

local Script = loadstring(Source)
if type(Script) ~= "function" then
    return nil
end

local Loaded, Bridge = pcall(Script)
return if Loaded then Bridge else nil
