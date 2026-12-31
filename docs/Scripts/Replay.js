import { CreateBreather, CreateRandom, ReadColors } from "./Formations.js?v=66cc8ecd";

const SlowFactor = 20;
const GoldenAngle = Math.PI * (3 - Math.sqrt(5));

const Find = (Id) => document.getElementById(Id);
const Canvas = Find("replay-dots");
const Context = Canvas.getContext("2d");
const Tip = Find("replay-tip");
const WantsLessMotion = matchMedia("(prefers-reduced-motion: reduce)");

let Dots = [];
let Reach = 1;
let Duration = 0;
let Colors = null;
let Clock = 0;
let Speed = 0;
let PreviousTime = 0;

// Packing the dots into a disc

function StartDots(Recording) {
    const Random = CreateRandom(2);
    const Started = Recording
        .map(([Instructions, Finished]) => ({ Instructions, Finished, Radius: Math.max(2.6, Math.sqrt(Instructions)) }))
        .sort((First, Second) => Second.Radius - First.Radius);
    const TotalArea = Started.reduce((Total, Dot) => Total + (Dot.Radius + 0.8) ** 2, 0);
    const DiscRadius = Math.sqrt(TotalArea * 1.12);
    let Area = 0;
    Started.forEach((Dot, Index) => {
        Area += Dot.Radius ** 2;
        const IsBig = Dot.Radius > 40;
        const Turn = IsBig ? Index * GoldenAngle : Random() * Math.PI * 2;
        const Distance = IsBig ? Math.sqrt(Area * 1.3) - Dot.Radius * 0.6 : Math.sqrt(Random()) * DiscRadius;
        Dot.X = Math.cos(Turn) * Distance;
        Dot.Y = Math.sin(Turn) * Distance;
    });
    return Started;
}

function PushPairApart(First, Second) {
    const Needed = First.Radius + Second.Radius + 1.6;
    const X = Second.X - First.X;
    const Y = Second.Y - First.Y;
    if (Y > Needed || Y < -Needed) return;
    const Distance = Math.hypot(X, Y) || 0.01;
    if (Distance >= Needed) return;
    const Share = Second.Radius ** 2 / (Second.Radius ** 2 + First.Radius ** 2);
    const Push = (Needed - Distance) / Distance;
    First.X -= X * Push * Share;
    First.Y -= Y * Push * Share;
    Second.X += X * Push * (1 - Share);
    Second.Y += Y * Push * (1 - Share);
}

function PushApart(Packed, Squeeze) {
    for (const Dot of Packed) {
        Dot.X *= Squeeze;
        Dot.Y *= Squeeze;
        Dot.Left = Dot.X - Dot.Radius;
    }
    Packed.sort((First, Second) => First.Left - Second.Left);
    for (let First = 0; First < Packed.length; ++First) {
        const Right = Packed[First].X + Packed[First].Radius + 1.6;
        for (let Second = First + 1; Second < Packed.length && Packed[Second].Left < Right; ++Second) {
            PushPairApart(Packed[First], Packed[Second]);
        }
    }
}

async function PackDots(Recording) {
    const Packed = StartDots(Recording);
    const Rounds = 110;
    const Breathe = CreateBreather();
    for (let Round = 0; Round < Rounds; ++Round) {
        PushApart(Packed, Round < Rounds - 30 ? 0.996 : 1);
        await Breathe();
    }
    return Packed;
}

// Drawing

const ToColor = (Color, Alpha) => `rgb(${Color.map((Value) => Math.round(Value * 255)).join(" ")} / ${Alpha})`;

function Resize() {
    const Ratio = Math.min(devicePixelRatio || 1, 2);
    Canvas.width = Math.round(Canvas.clientWidth * Ratio);
    Canvas.height = Math.round(Canvas.clientHeight * Ratio);
    Colors = ReadColors();
    Draw();
}

function Draw() {
    const Scale = Canvas.width / 2 / Reach;
    const Afterglow = Speed < 1 ? 14 : 70;
    Context.setTransform(1, 0, 0, 1, 0, 0);
    Context.clearRect(0, 0, Canvas.width, Canvas.height);
    Context.setTransform(Scale, 0, 0, Scale, Canvas.width / 2, Canvas.height / 2);
    const Waiting = ToColor(Colors.accent, 0.13);
    const Done = Colors.accent;
    let Finished = 0;
    for (const Dot of Dots) {
        const Age = Clock - Dot.Finished;
        Context.beginPath();
        Context.arc(Dot.X, Dot.Y, Dot.Radius, 0, Math.PI * 2);
        if (Age < 0) {
            Context.fillStyle = Waiting;
        } else {
            ++Finished;
            const Heat = Math.max(0, 1 - Age / Afterglow);
            Context.fillStyle = Heat > 0
                ? ToColor(Done.map((Value, Index) => Value + (Colors.text[Index] - Value) * Heat), 1)
                : ToColor(Done, 0.5 + 0.5 * Dot.Shine);
        }
        Context.fill();
    }
    Find("replay-scripts").textContent = Finished.toLocaleString("en-US");
    Find("replay-time").textContent = (Math.min(Clock, Duration) / 1000).toFixed(2);
}

function Tick(Now) {
    Clock += Math.min(50, Now - PreviousTime) * Speed;
    PreviousTime = Now;
    Draw();
    if (Clock < Duration + 80) requestAnimationFrame(Tick);
    else Speed = 0;
}

function Play(WantedSpeed) {
    if (WantsLessMotion.matches) return;
    const WasRunning = Speed > 0;
    Clock = 0;
    Speed = WantedSpeed;
    PreviousTime = performance.now();
    if (!WasRunning) requestAnimationFrame(Tick);
}

// Pointing at a dot

function ShowTip(Event) {
    const Bounds = Canvas.getBoundingClientRect();
    const Scale = Bounds.width / 2 / Reach;
    const X = (Event.clientX - Bounds.left - Bounds.width / 2) / Scale;
    const Y = (Event.clientY - Bounds.top - Bounds.height / 2) / Scale;
    const Dot = Dots.find((Item) => Math.hypot(Item.X - X, Item.Y - Y) < Item.Radius + 1);
    Tip.hidden = !Dot;
    if (!Dot) return;
    Tip.textContent = `${Dot.Instructions.toLocaleString("en-US")} instructions, done after ${Dot.Finished.toFixed(0)} ms`;
    Tip.style.translate = `${Event.clientX - Bounds.left}px ${Event.clientY - Bounds.top}px`;
}

// Starting

export async function StartReplay() {
    const Recording = await fetch("Assets/Data/Benchmark.json?v=66cc8ecd").then((Response) => Response.json());
    const Random = CreateRandom(4);
    Dots = await PackDots(Recording);
    for (const Dot of Dots) Dot.Shine = Random();
    Reach = Math.max(...Dots.map((Dot) => Math.hypot(Dot.X, Dot.Y) + Dot.Radius)) + 2;
    Duration = Math.max(...Dots.map((Dot) => Dot.Finished));
    Clock = WantsLessMotion.matches ? Duration + 100 : 0;
    Resize();

    new ResizeObserver(Resize).observe(Canvas);
    matchMedia("(prefers-color-scheme: dark)").addEventListener("change", Resize);
    Canvas.addEventListener("pointermove", ShowTip);
    Canvas.addEventListener("pointerleave", () => { Tip.hidden = true; });
    Find("replay-again").addEventListener("click", () => Play(1));
    Find("replay-slow").addEventListener("click", () => Play(1 / SlowFactor));
    const Watcher = new IntersectionObserver(([Entry]) => {
        if (!Entry.isIntersecting) return;
        Watcher.disconnect();
        setTimeout(() => Play(1), 500);
    }, { threshold: 0.7 });
    Watcher.observe(Canvas);
}
