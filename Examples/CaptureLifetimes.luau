local Runner = { Gravity = 4 }

function Runner:Run(Start, Speed, Steps)
    local Scaled = Speed * 20
    local Acceleration = -self.Gravity * 2
    local Elapsed = 0
    local Previous = Start
    local Difference
    local Done = false

    local function Step(Delta)
        if Done then
            return
        end
        Elapsed += Delta
        local Position = Start + Scaled * Elapsed + Acceleration * 0.5 * Elapsed ^ 2
        Difference = Position - Previous
        Previous = Position
        if Elapsed >= Steps then
            Done = true
        end
    end

    while not Done do
        Step(1)
    end
    return Previous, Difference, Elapsed
end

return Runner:Run(3, 2, 5)
