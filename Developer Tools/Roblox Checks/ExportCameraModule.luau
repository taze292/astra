local CameraModule = game.Players.LocalPlayer.PlayerScripts.PlayerModule.CameraModule
local Bytecode = getscriptbytecode(CameraModule)

assert(type(Bytecode) == "string" and #Bytecode > 0, "The bytecode of CameraModule is not available")
assert(type(writefile) == "function", "The executor has no writefile function")

writefile("CameraModule.luac", Bytecode)
print("Saved CameraModule.luac:", #Bytecode, "bytes, version", string.byte(Bytecode, 1))
