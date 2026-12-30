import { CreateRandom } from "./Formations.js?v=19df94ee";

const RiseSeconds = 0.04;
const FadeSeconds = 1.1;
const SecondsUntilSweep = 3.5;
const SweepSeconds = 2.2;

const Mix = (First, Second, Amount) => First + (Second - First) * Amount;

export class CodeTrail {
    constructor(Area) {
        this.Sheet = null;
        this.Values = null;
        this.IsVisible = false;
        this.Area = Area;
        this.NewPoints = [];
        this.Pointer = null;
        this.Sweep = null;
        this.SweepHead = null;
        this.Time = 0;
        this.LastUse = 0;
        this.Random = CreateRandom(9);
        Area.addEventListener("pointermove", (Event) => this.FollowPointer(Event));
        Area.addEventListener("pointerleave", () => { this.Pointer = null; });
        Area.addEventListener("pointercancel", () => { this.Pointer = null; });
    }

    SetSheet(Sheet) {
        if (this.Sheet === Sheet) return;
        this.Sheet = Sheet;
        this.IsVisible = false;
        this.Sweep = null;
        if (!Sheet) return;
        this.Values = new Uint8Array(Sheet.Columns * Sheet.Rows);
        this.Lines = Array.from({ length: Sheet.Rows }, () => []);
        for (const Word of Sheet.Words) {
            Word.Goal = 0;
            Word.Heat = 0;
            Word.Fade = FadeSeconds * Mix(0.7, 1.4, this.Random());
            this.Lines[Word.Row].push(Word);
        }
    }

    // Following the mouse

    FollowPointer(Event) {
        const Events = Event.getCoalescedEvents?.() ?? [];
        for (const { clientX: X, clientY: Y } of Events.length ? Events : [Event]) this.NewPoints.push({ X, Y });
    }

    ReadPointer() {
        const Bounds = this.Area.getBoundingClientRect();
        for (const Point of this.NewPoints) {
            const Next = { X: Point.X - Bounds.left, Y: Point.Y - Bounds.top };
            this.WarmPath(this.Pointer ?? Next, Next);
            this.Pointer = Next;
            this.LastUse = this.Time;
            this.Sweep = null;
        }
        this.NewPoints.length = 0;
        if (this.Pointer) this.WarmPoint(this.Pointer.X, this.Pointer.Y);
    }

    // Moving across the word when nobody uses the mouse

    MoveSweep() {
        const { Focus, Reach } = this.Sheet;
        if (!this.Sweep) {
            this.Sweep = { Start: this.Time, IsReversed: this.Random() < 0.4, Turn: this.Random() * Math.PI * 2 };
            this.SweepHead = null;
        }
        const Progress = Math.min(1, (this.Time - this.Sweep.Start) / SweepSeconds);
        const Across = this.Sweep.IsReversed ? 1 - Progress : Progress;
        const Next = {
            X: Mix(Focus.Left - Reach, Focus.Left + Focus.Width + Reach, Across),
            Y: Focus.Top + Focus.Height * (0.5 + 0.32 * Math.sin(this.Sweep.Turn + Progress * Math.PI * 2.4)),
        };
        this.WarmPath(this.SweepHead ?? Next, Next);
        this.SweepHead = Next;
        this.LastUse = this.Time;
        if (Progress === 1) this.Sweep = null;
    }

    // Lighting up words and letting them fade

    WarmPath(From, To) {
        const Steps = Math.ceil(Math.hypot(To.X - From.X, To.Y - From.Y) / (this.Sheet.Reach / 3)) || 1;
        for (let Step = 1; Step <= Steps; ++Step) {
            this.WarmPoint(Mix(From.X, To.X, Step / Steps), Mix(From.Y, To.Y, Step / Steps));
        }
    }

    WarmPoint(X, Y) {
        const { Left, Top, CellWidth, CellHeight, Rows, Reach } = this.Sheet;
        const FirstRow = Math.max(0, Math.floor((Y - Reach - Top) / CellHeight));
        const LastRow = Math.min(Rows - 1, Math.floor((Y + Reach - Top) / CellHeight));
        for (let Row = FirstRow; Row <= LastRow; ++Row) {
            const DistanceY = Y - Top - (Row + 0.5) * CellHeight;
            for (const Word of this.Lines[Row]) {
                const DistanceX = Math.max(Left + Word.Start * CellWidth - X, 0, X - Left - Word.End * CellWidth);
                const Nearness = 1 - Math.hypot(DistanceX, DistanceY) / Reach;
                if (Nearness > 0) Word.Goal = Math.max(Word.Goal, Math.min(1, Nearness * 2));
            }
        }
    }

    UpdateWords(Step) {
        const Rise = 1 - Math.exp(-Step / RiseSeconds);
        if (this.IsVisible) this.Values.fill(0);
        this.IsVisible = false;
        for (const Word of this.Sheet.Words) {
            if (Word.Goal === 0 && Word.Heat === 0) continue;
            Word.Heat += (Word.Goal - Word.Heat) * Rise;
            Word.Goal = Math.max(0, Word.Goal - Step / Word.Fade);
            if (Word.Goal === 0 && Word.Heat < 0.01) Word.Heat = 0;
            const Start = Word.Row * this.Sheet.Columns;
            this.Values.fill(Math.round(Word.Heat * 255), Start + Word.Start, Start + Word.End);
            this.IsVisible = true;
        }
    }

    Move(Time, CanSweep) {
        const Step = Math.min(0.1, Time - this.Time);
        this.Time = Time;
        if (!this.Sheet) {
            this.NewPoints.length = 0;
            return;
        }
        this.ReadPointer();
        if (!CanSweep || !this.Sheet.Focus) this.Sweep = null;
        else if (this.Sweep || Time - this.LastUse > SecondsUntilSweep) this.MoveSweep();
        this.UpdateWords(Step);
    }
}
