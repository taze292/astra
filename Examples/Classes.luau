local Signal = {}
Signal.__index = Signal

function Signal.new()
    return setmetatable({ Listeners = {} }, Signal)
end

function Signal:Connect(Listener)
    table.insert(self.Listeners, Listener)
end

function Signal:Fire(...)
    for _, Listener in self.Listeners do
        Listener(...)
    end
end

open class Character
    public Name
    public Damaged
    private _Health
    private _MaxHealth

    function __init(self, Name, MaxHealth)
        self.Name = Name
        self.Damaged = Signal.new()
        self._Health = MaxHealth
        self._MaxHealth = MaxHealth
    end

    function GetHealth(self)
        return self._Health
    end

    function IsAlive(self)
        return self._Health > 0
    end

    function TakeDamage(self, Amount)
        if not self:IsAlive() then
            return false
        end
        self:_SetHealth(self._Health - Amount)
        self.Damaged:Fire(self, Amount)
        return true
    end

    function Heal(self, Amount)
        self:_SetHealth(self._Health + Amount)
    end

    private function _SetHealth(self, Health)
        self._Health = math.clamp(Health, 0, self._MaxHealth)
    end

    function __tostring(self)
        return `{self.Name} ({self._Health}/{self._MaxHealth})`
    end

    function __eq(self, Other)
        return self.Name == Other.Name
    end
end

class Knight extends Character
    public Armor
    private _BlockedHits

    function __init(self, Name, Armor)
        Character.__init(self, Name, 100)
        self.Armor = Armor
        self._BlockedHits = 0
    end

    function TakeDamage(self, Amount)
        if Amount <= self.Armor then
            self._BlockedHits += 1
            return false
        end
        return Character.TakeDamage(self, Amount - self.Armor)
    end

    function GetBlockedHits(self)
        return self._BlockedHits
    end
end

class Point
    public X
    public Y

    function __add(self, Other)
        return Point({ X = self.X + Other.X, Y = self.Y + Other.Y })
    end

    function __len(self)
        return math.sqrt(self.X ^ 2 + self.Y ^ 2)
    end
end

local Log = {}
local Arthur = Knight("Arthur", 5)
Arthur.Damaged:Connect(function(Target, Amount)
    table.insert(Log, `{Target.Name} lost {Amount} health`)
end)

for _, Amount in { 3, 25, 5, 200, 10 } do
    Arthur:TakeDamage(Amount)
end
Arthur:Heal(40)

local Corner = Point({ X = 1, Y = 2 }) + Point({ X = 2, Y = 2 })
return tostring(Arthur), Arthur:GetBlockedHits(), table.concat(Log, ", "), #Corner, class.isinstance(Arthur, Character)
