local Animal = {}
Animal.__index = Animal

function Animal.new(Name, Sound)
    local self = setmetatable({}, Animal)
    self.Name = Name
    self.Sound = Sound
    self.Energy = 10
    return self
end

function Animal:Speak()
    self.Energy -= 1
    return `{self.Name} says {self.Sound}`
end

function Animal:IsTired()
    return self.Energy <= 5
end

function Animal.__lt(Left, Right)
    return Left.Energy < Right.Energy
end

function Animal.__tostring(self)
    return `{self.Name} with {self.Energy} energy`
end

local Dog = setmetatable({}, { __index = Animal })
Dog.__index = Dog
Dog.__lt = Animal.__lt
Dog.__tostring = Animal.__tostring

function Dog.new(Name)
    local self = setmetatable(Animal.new(Name, "Woof"), Dog)
    self.Tricks = {}
    return self
end

function Dog:Learn(Trick, Cost)
    if self:IsTired() then
        return false, `{self.Name} is too tired`
    end
    self.Tricks[Trick] = Cost or 1
    self.Energy -= self.Tricks[Trick]
    return true
end

function Dog:Speak()
    return Animal.Speak(self):upper()
end

local Counter = setmetatable({}, {
    __call = function(self, Start)
        local Count = Start
        return setmetatable({}, {
            __index = function(_, Key)
                return if Key == "Count" then Count else nil
            end,
            __call = function(_, Step)
                Count += Step or 1
                return Count
            end,
        })
    end,
})

local Rex = Dog.new("Rex")
local Bella = Dog.new("Bella")
Rex:Learn("Sit")
Rex:Learn("Roll", 4)
local Learned, Problem = Rex:Learn("Jump")

local Steps = Counter(5)
Steps()
Steps(10)
return Rex:Speak(), Learned, Problem, Rex < Bella, tostring(Rex), Steps.Count
