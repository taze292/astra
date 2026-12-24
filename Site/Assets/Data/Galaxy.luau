local RunService = game:GetService("RunService")
local Template = script:WaitForChild("Star")
local Galaxy = {}

local function Place(Star, Ring, Turn)
    local Radius = Ring * 12
    local X = math.cos(Turn) * Radius
    local Z = math.sin(Turn) * Radius
    Star.Position = Vector3.new(X, 40, Z)
end

for Ring = 1, 5 do
    for Index = 1, Ring * 6 do
        local Star = Template:Clone()
        Star.Parent = workspace
        Galaxy[Star] = { Ring = Ring, Turn = Index }
    end
end

RunService.Heartbeat:Connect(function()
    local Time = os.clock()
    for Star, Orbit in Galaxy do
        if Star.Parent then
            local Turn = Orbit.Turn + Time / Orbit.Ring
            Place(Star, Orbit.Ring, Turn)
        else
            Galaxy[Star] = nil
        end
    end
end)
