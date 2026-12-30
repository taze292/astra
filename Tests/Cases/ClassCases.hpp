#pragma once

#include "TestCase.hpp"

#include <vector>

namespace Astra::Tests
{
inline const std::vector<SourceCase> ClassCases = {
    {"methods that keep a constant argument", R"(
local function Make(Kind, Sound)
    local class Animal
        public Name
        function GetKind(self) return Kind end
        function Speak(self) return self.Name .. Sound end
    end
    return Animal
end
local Dog = Make("dog", " barks")
local Cat = Make("cat", " meows")
local Rex, Tom = Dog({ Name = "Rex" }), Cat({ Name = "Tom" })
return Rex:Speak(), Tom:Speak(), Rex:GetKind(), Tom:GetKind()
)"},
    {"fields that are given twice", R"(
local function Call(Text) return Text .. "!" end
local class Box public Value end
local A = Box({ Value = Call("early"), Value = "late" })
local B = Box({ Value = "late", Value = Call("early") })
local C = Box({ Value = "first", Value = "second" })
return A.Value, B.Value, C.Value
)"},
    {"fields and methods", R"(
local class Point
    public X
    public Y
    function Length(self) return math.sqrt(self.X ^ 2 + self.Y ^ 2) end
    function Move(self, X, Y)
        self.X += X
        self.Y = self.Y + (Y or 0)
        return self
    end
end
local P = Point({ X = 1, Y = 2 })
local Q = Point { X = 3, Y = 4 }
return P:Length(), Q:Length(), P:Move(2):Move(1, 2):Length(), P.X, P.Y
)"},
    {"empty class", R"(
local class Nothing end
local class OnlyField public Value end
local class OnlyMethod function Get() return 7 end end
local Box = OnlyField({})
Box.Value = 5
return type(Nothing({})), Box.Value, OnlyMethod.Get()
)"},
    {"static functions", R"(
class Vector
    public X
    function Of(X) return Vector({ X = X }) end
    function Sum(...)
        local Total = 0
        for _, Item in { ... } do Total += Item.X end
        return Vector.Of(Total)
    end
    function Zero() return Vector.Of(0) end
end
local Of = Vector.Of
return Vector.Sum(Of(1), Of(2), Of(3)).X, Vector.Zero().X, Vector.Sum().X
)"},
    {"constructors", R"(
local Made = 0
class Account
    public Owner
    public Balance
    function __init(self, Owner, Balance)
        Made += 1
        if not Owner then error("no owner", 0) end
        self.Owner = Owner
        self.Balance = Balance or 0
    end
end
local First = Account("Ann")
local Second = Account("Bob", 10)
local Worked, Problem = pcall(function() return Account() end)
return First.Owner, First.Balance, Second.Balance, Made, Worked, Problem
)"},
    {"metamethods", R"(
class Number
    public N
    function __init(self, N) self.N = N end
    function __call(self, A, B) return self.N + A * B end
    function __add(A, B) return Number(A.N + B.N) end
    function __sub(A, B) return Number(A.N - B.N) end
    function __mul(A, B) return Number(A.N * (type(B) == "number" and B or B.N)) end
    function __div(A, B) return Number(A.N / B.N) end
    function __idiv(A, B) return Number(A.N // B.N) end
    function __mod(A, B) return Number(A.N % B.N) end
    function __pow(A, B) return Number(A.N ^ B.N) end
    function __unm(self) return Number(-self.N) end
    function __concat(A, B) return tostring(A) .. "|" .. tostring(B) end
    function __eq(A, B) return A.N == B.N end
    function __lt(A, B) return A.N < B.N end
    function __le(A, B) return A.N <= B.N end
    function __len(self) return self.N end
    function __tostring(self) return "N" .. self.N end
    function __iter(self)
        local Next = 0
        return function()
            Next += 1
            if Next <= self.N then return Next, Next * 2 end
            return nil
        end
    end
end
local A, B = Number(7), Number(3)
local Total = 0
for Key, Value in B do Total += Key * Value end
return A(2, 3), (A + B).N, (A - B).N, (A * B).N, (A * 2).N, (A // B).N, (A % B).N, (A ^ B).N, (-A).N, A .. B,
    A == B, A == Number(7), A < B, A <= B, A > B, #A, tostring(A), Total, (A / Number(2)).N
)"},
    {"inheritance", R"(
open class Animal
    public Name
    function __init(self, Name) self.Name = Name end
    function Speak(self) return self.Name .. " " .. self:Sound() end
    function Sound(self) return "..." end
    function Kind() return "animal" end
end
open class Dog extends Animal
    public Age
    function __init(self, Name, Age)
        Animal.__init(self, Name)
        self.Age = Age
    end
    function Sound(self) return "woof" end
end
class Puppy extends Dog
    function __init(self, ...) Dog.__init(self, ...) end
    function Sound(self) return Dog.Sound(self) .. "?" end
end
local Rex, Bit = Dog("Rex", 5), Puppy("Bit", 1)
return Rex:Speak(), Bit:Speak(), Bit.Age, Puppy.Kind(), Animal("Cat"):Speak(), class.isinstance(Bit, Animal),
    class.isinstance(Rex, Puppy), class.classof(Bit) == Puppy
)"},
    {"base from an expression", R"(
local Module = { Inner = { Deep = {} } }
local function MakeBase(Value)
    open class Made
        function Get() return Value end
    end
    return Made
end
Module.Base = MakeBase(1)
Module.Inner.Deep.Base = MakeBase(2)
local List = { MakeBase(3), ["two words"] = MakeBase(4) }
local Key = 1
local Deep = Module.Inner.Deep.Base
local Called = MakeBase(5)
local class A extends Module.Base end
local class B extends Deep end
local class C extends List[Key] end
local class D extends List["two words"] end
local class E extends Called end
return A.Get(), B.Get(), C.Get(), D.Get(), E.Get()
)"},
    {"extends its own name", R"(
local open class Shape
    function Sides() return 0 end
end
local Old = Shape
do
    local class Shape extends Shape
        function Sides() return 3 end
    end
    Old = Shape
end
return Shape.Sides(), Old.Sides()
)"},
    {"replaces itself", R"(
local open class Shape
    function Sides() return 1 end
end
local function Sides() return Shape.Sides() end
local Before = Sides()
open class Shape extends Shape
    function More() return Shape.Sides() + 1 end
end
return Before, Sides(), Shape.More()
)"},
    {"private fields", R"(
class Account
    public Owner
    private _balance
    private _limit
    private _log
    function __init(self, owner, limit)
        self.Owner = owner
        self._limit = limit
        self._balance = 0
        self._log = {}
    end
    function GetBalance(self) return self._balance end
    function Deposit(self, amount)
        self._balance += amount
        self._log[#self._log + 1] = amount
        return self:_check()
    end
    function Transfer(self, other, amount)
        self._balance -= amount
        other._balance += amount
        return self:_check(), other:_check("other"), #other._log
    end
    private function _check(self, name)
        return `{name or self.Owner}:{self._balance <= self._limit}`
    end
end
local A, B = Account("Ann", 10), Account("Bob", 1)
return A:Deposit(5), B:Deposit(1), A:Transfer(B, 3), A:GetBalance(), B:GetBalance()
)"},
    {"private statics", R"(
class Ids
    public Id
    private function _next(Last) return Last + 1 end
    private function _double(Value) return Ids._next(Value) * 2 end
    function Make(Last)
        local Next = Ids._next
        return Ids({ Id = Next(Last) + Ids._double(1) })
    end
end
return Ids.Make(5).Id, (pcall(function() return Ids["_next"] end))
)"},
    {"private members of a base", R"(
open class Base
    private _value
    function __init(self, Value) self._value = Value end
    function BaseValue(self) return self._value end
    private function _describe(self) return "base" end
    function Describe(self) return self:_describe() end
end
class Derived extends Base
    private _value
    function __init(self, Value)
        Base.__init(self, Value * 2)
        self._value = Value
    end
    function DerivedValue(self) return self._value end
    private function _describe(self) return "derived" end
    function DescribeBoth(self) return self:_describe() .. self:Describe() end
end
local D = Derived(4)
return D:BaseValue(), D:DerivedValue(), D:DescribeBoth()
)"},
    {"nested classes", R"(
class Outer
    public Count
    private _secret
    private _items
    function __init(self, secret)
        self._secret = secret
        self._items = {}
        self.Count = 0
    end
    function MakeInner(self)
        local class Inner
            public Name
            private _secret
            private _hidden
            function __init(this, Name)
                this.Name = Name
                this._secret = "inner"
                this._hidden = #self._items
            end
            function Add(this)
                table.insert(self._items, this.Name)
                self.Count += 1
                return this._hidden, this._secret
            end
        end
        return Inner
    end
    function Read(self) return self._secret .. table.concat(self._items, "+") end
end
local O = Outer("outer")
local Inner = O:MakeInner()
local One, Two = Inner("a"), Inner("b")
local H, Secret = One:Add()
Two:Add()
return H, Secret, O:Read(), O.Count, Inner("c"):Add()
)"},
    {"closures in methods", R"(
class Timer
    public Ticks
    private _callbacks
    function __init(self)
        self.Ticks = 0
        self._callbacks = {}
        self:OnTick(function(Step) self.Ticks += Step end)
    end
    function OnTick(self, Callback)
        table.insert(self._callbacks, Callback)
        return function()
            local Index = table.find(self._callbacks, Callback)
            if Index then table.remove(self._callbacks, Index) end
            return Index ~= nil, #self._callbacks
        end
    end
    function Tick(self, Step)
        for _, Callback in self._callbacks do Callback(Step or 1) end
    end
end
local T = Timer()
local Seen = {}
local Disconnect = T:OnTick(function(Step) Seen[#Seen + 1] = Step end)
T:Tick()
T:Tick(5)
local Was, Left = Disconnect()
T:Tick(10)
return T.Ticks, table.concat(Seen, ","), Was, Left, (Disconnect())
)"},
    {"declared before", R"(
local Node, List
local function Make(Value) return Node({ Value = Value }) end
class Node
    public Value
    public Next
end
class List
    public Head
    function Push(self, Value)
        local Added = Make(Value)
        Added.Next = self.Head
        self.Head = Added
        return self
    end
    function __len(self)
        local Count, Current = 0, self.Head
        while Current do Count += 1 Current = Current.Next end
        return Count
    end
end
local L = List({})
return #L, #L:Push(1):Push(2), L.Head.Value, L.Head.Next.Value
)"},
    {"set from a function", R"(
local Thing
local function Define(Value)
    class Thing
        function Get() return Value end
        function Same() return Thing.Get() end
    end
end
Define(1)
local First = Thing
Define(2)
return First.Get(), Thing.Get(), First.Same()
)"},
    {"classes in loops and branches", R"(
local Made = {}
for Index = 1, 3 do
    local class Part
        function Index() return Index end
        function Self() return Part end
    end
    Made[Index] = Part
end
local Chosen
if #Made > 2 then
    local class Big function Name() return "big" end end
    Chosen = Big
else
    local class Small function Name() return "small" end end
    Chosen = Small
end
return Made[1].Index(), Made[3].Index(), Made[1].Self() == Made[1], Made[1] == Made[2], Chosen.Name()
)"},
    {"fields that start with an underscore", R"(
local function ReadHidden(Item) return Item._hidden end
local function CallHidden(Item, Value) return Item:_call(Value) end
local function StoreHidden(Item, Value) Item._stored = Value end
local Plain = { _hidden = 3, _call = function(self, Value) return self._hidden + Value end }
class Reader
    private _hidden
    function __init(self) self._hidden = 0 end
    function Read(self, Item)
        self._hidden = Item["_hidden"]
        StoreHidden(Item, 9)
        return ReadHidden(Item), self._hidden, CallHidden(Item, 4), Item["_stored"], ({ _x = 1 })["_x"]
    end
    function Other(Item) return ReadHidden(Item) + CallHidden(Item, 1) end
end
return Reader():Read(Plain), Reader.Other(Plain)
)"},
    {"runtime errors", R"(
class Safe
    public Value
    private _key
    function __init(self) self.Value = 1 end
    function Fail(self) return self.Value.Missing.Field end
end
local S = Safe()
local function Fails(Action)
    local Worked = pcall(Action)
    return not Worked
end
return Fails(function() return S.Nope end), Fails(function() S.Nope = 1 end), Fails(function() return S["_key"] end),
    Fails(function() Safe.New = 1 end), Fails(S.Fail), Fails(function() return S:Fail() end), S.Value
)"},
    {"captured constants", R"(
local Limit = 100
local Name = "limit"
local Extra = nil
local Settings = { Step = 5 }
local class Counter
    public Value
    function Add(self)
        self.Value = math.min(self.Value + Settings.Step, Limit)
        return Name, self.Value, Extra
    end
    function Reset(self) self.Value = Limit - 1 end
end
local C = Counter({ Value = 97 })
local N, V = C:Add()
C:Reset()
return N, V, C.Value, (C:Add())
)"},
    {"calls with one table", R"(
local class Line
    public From
    public To
    public Tags
end
local class Point public X public Y end
local function Many() return 4, 5, 6 end
local function Count(List) return #List end
local function Read(Info) return Info.A, Info.B, Info["c d"], Info[1] end
local L = Line({ From = Point({ X = 1, Y = 2 }), To = Point { Y = 3, X = (Many()) }, Tags = { "a", "b" } })
return L.From.X, L.To.X, L.To.Y, #L.Tags, Count({ 1, 2, Many() }), Count({ Many(), Many() }), Count({}),
    Read({ A = 1, B = Many(), ["c d"] = true, 9 }), Read({ A = "x", B = "y" })
)"},
    {"calls with one table and a condition", R"(
local class Item public Name public Price end
local function Make(Name, Price, Free)
    return Item({ Name = Name or "none", Price = if Free then 0 else Price * 2 })
end
local A, B = Make("a", 2, false), Make(nil, 3, true)
return A.Name, A.Price, B.Name, B.Price
)"},
    {"variable arguments in methods", R"(
class Bag
    private _items
    function __init(self, ...) self._items = { ... } end
    function All(self) return table.unpack(self._items) end
    function With(self, ...) return Bag(select("#", ...), self:All()) end
    function Count(self) return #self._items end
end
local B = Bag(1, 2, 3)
return B:All(), B:With("a", "b"):Count(), (B:With():All())
)"},
    {"coroutines in methods", R"(
class Tree
    public Value
    public Left
    public Right
    function __iter(self) return coroutine.wrap(function() self:_walk() end) end
    private function _walk(self)
        if self.Left then self.Left:_walk() end
        coroutine.yield(self.Value)
        if self.Right then self.Right:_walk() end
    end
end
local function Leaf(Value) return Tree({ Value = Value }) end
local T = Tree({ Value = 4, Left = Tree({ Value = 2, Left = Leaf(1), Right = Leaf(3) }), Right = Leaf(5) })
local Text = ""
for Value in T do Text ..= Value end
return Text
)"},
    {"same names", R"(
local point = 3
class Point
    public X
    private _x
    private _X
    function __init(self, x, X)
        self._x = x
        self._X = X
        self.X = x + X
    end
    function Get(self) return self._x, self._X, self.X end
end
local point2 = Point(1, 2)
return point, point2:Get()
)"},
    {"private fields without hints", R"(
class Holder
    private _a
    private _b
    private _c
    function __init(self) self._a, self._b, self._c = 1, 2, 3 end
    function Sum(self) return self._a + self._b * 10 + self._c * 100 end
    function Swap(self) self._a, self._c = self._c, self._a return self:Sum() end
end
local H = Holder()
return H:Sum(), H:Swap()
)"},
    {"unusual names", R"(
local class _Hidden
    public type
    public class
    public open
    public public
    public extends
    function private(self, me) return self.type .. self.class .. me.open end
end
local class Two public x public X end
local open class math_ function floor(X) return math.floor(X) end end
local class self_ extends math_ function Get(a, self) return a, self end end
local H = _Hidden({ type = "t", class = "c", open = "o", public = 1, extends = 2 })
local T = Two({ x = 1, X = 2 })
return H:private(H), H.public + H.extends, T.x, T.X, self_.floor(2.5), self_.Get(1, 2)
)"},
    {"extending something that is not a class", R"(
local Nothing
local Results = {}
local function Try(Make) Results[#Results + 1] = (pcall(Make)) end
Try(function() local class A extends Nothing end return A end)
Try(function() local Base = true local class A extends Base end return A end)
Try(function() local Base = 5 local class A extends Base end return A end)
Try(function() local Base = "text" local class A extends Base end return A end)
return #Results, Results[1], Results[2], Results[3], Results[4]
)"},
    {"flattened control flow", R"(
local a, b, c, d = 1, {}, nil, nil
while true do
    if a == 1 then
        open class l1
            public v
            private _k
            function __init(s, v) s.v = v s._k = v * 3 end
            function f(s, n) return s._k + n + #b end
        end
        c = l1
        a = 4
    elseif a == 2 then
        b[#b + 1] = d:f(10)
        a = #b < 3 and 2 or 5
    elseif a == 4 then
        class l2 extends c
            private _k
            function __init(s, v) c.__init(s, v) s._k = -v end
            function g(s) return s._k end
        end
        d = l2(7)
        a = 2
    else
        break
    end
end
return b[1], b[2], b[3], d:g(), d.v
)"},
    {"classes as values", R"(
local Registry = {}
local function Register(Name, Class) Registry[Name] = Class return Class end
local function Mixin(Name, ...)
    local Parts = { ... }
    class Mixed
        public Value
        function Name() return Name .. #Parts end
        function Call(self, Method, ...) return Parts[1][Method](self, ...) end
    end
    return Register(Name, Mixed)
end
local First = Mixin("first", { Twice = function(self, By) return self.Value * 2 + By end })
local Second = Mixin("second", { Twice = function() return "two" end }, {})
local Pair = { Registry.first({ Value = 4 }), Registry["second"]({ Value = 5 }) }
return Pair[1]:Call("Twice", 1), First.Name(), Second.Name(), Pair[2].Value, First ~= Second,
    class.classof(Pair[1]) == First
)"},
    {"private access in conditions and loops", R"(
class Queue
    private _first
    private _last
    private _items
    function __init(self) self._first, self._last, self._items = 1, 0, {} end
    function Push(self, ...)
        for Index = 1, select("#", ...) do
            self._last += 1
            self._items[self._last] = (select(Index, ...))
        end
        return self
    end
    function Pop(self)
        if self._first > self._last then return nil end
        local Item = self._items[self._first]
        self._items[self._first] = nil
        self._first += 1
        return Item
    end
    function Drain(self, Limit)
        local Sum = 0
        while self:_size() > 0 and (not Limit or Sum < Limit) do Sum += self:Pop() end
        repeat self._first -= 1 until self._first <= 1 or self._items[self._first]
        return Sum, if self:_size() == 0 then "empty" else "left", self._last and self._first or 0
    end
    private function _size(self) return self._last - self._first + 1 end
end
local Q = Queue():Push(1, 2, 3, 4)
return Q:Pop(), Q:Drain(3), Q:Pop()
)"},
    {"private closures and shared variables", R"(
local Total = 0
class Button
    public Name
    private _handler
    function __init(self, Name, Handler)
        self.Name = Name
        self._handler = Handler or function(self, By)
            Total += By
            return self.Name .. Total
        end
    end
    function Press(self, By)
        local Before = Total
        local Result = self:_handler(By)
        return Result, Total - Before
    end
    function Wrap(self)
        local Old = self._handler
        self._handler = function(Me, By) return "<" .. Old(Me, By) .. ">" end
        return self
    end
end
local B = Button("b")
return B:Press(2), B:Wrap():Wrap():Press(3), Button("c", function() return "own" end):Press(1)
)"},
    {"old classes with metatables", R"(
local Base = {}
Base.__index = Base
function Base.new(Name) return setmetatable({ Name = Name, Calls = 0 }, Base) end
function Base:Greet(...) self.Calls += 1 return self.Name, select("#", ...) end
local Derived = setmetatable({}, { __index = Base, __call = function(Class, ...) return Class.new(...) end })
Derived.__index = Derived
Derived.__tostring = function(self) return "<" .. self.Name .. ">" end
function Derived.new(Name)
    local self = Base.new(Name)
    return setmetatable(self, Derived)
end
function Derived:Greet(...)
    local Name, Count = Base.Greet(self, ...)
    return Name .. "!", Count + 1
end
local D = Derived("Dee")
return D:Greet(1, nil), D.Calls, tostring(D), getmetatable(D) == Derived, rawget(D, "Greet") == nil
)"},
};
}
