export const FloatsPerGlyph = 8;
export const StarGlyph = 127;
export const GlowGlyph = 128;

const FirstGlyph = 32;
const GlyphCount = GlowGlyph - FirstGlyph + 1;
const AtlasColumns = 10;
const TextureSlots = { Atlas: 0, WordAtlas: 1, Mask: 2, HeatMap: 3 };

export const Heat = { Ignored: 0, HidesGlyphs: 1, ShowsGlyphs: 2 };

// Shaders

const GlyphVertexShader = `#version 300 es
layout(location = 0) in vec4 FromPlace;
layout(location = 1) in vec4 FromColor;
layout(location = 2) in vec4 ToPlace;
layout(location = 3) in vec4 ToColor;

uniform vec2 CanvasSize;
uniform float PixelRatio;
uniform float CellSize;
uniform float Progress;
uniform float Seconds;
uniform float Swirl;
uniform float Twinkle;
uniform float Opacity;
uniform float Pull;
uniform vec2 PullCenter;
uniform float WordScale;
uniform float WordCellSize;
uniform float MaskBefore;
uniform float MaskAfter;
uniform sampler2D HeatMap;
uniform vec4 HeatGrid;
uniform float HeatStrength;
uniform int HeatUse;

out vec4 Color;
flat out float FirstGlyph;
flat out float SecondGlyph;
flat out float WordFont;
out float GlyphBlend;
out float Contrast;
out float Masking;

float Random(float Seed)
{
    return fract(sin(Seed * 12.9898) * 43758.5453);
}

float RandomByteDigit(float Seed)
{
    float Digit = floor(Random(Seed) * 16.0);
    return Digit < 10.0 ? 48.0 + Digit : 87.0 + Digit;
}

float ReadHeat(vec2 Place)
{
    ivec2 Cell = ivec2(floor((Place - HeatGrid.xy) / HeatGrid.zw));
    ivec2 Size = textureSize(HeatMap, 0);
    if (Cell.x < 0 || Cell.y < 0 || Cell.x >= Size.x || Cell.y >= Size.y) return 0.0;
    return texelFetch(HeatMap, Cell, 0).r * HeatStrength;
}

void main()
{
    float Id = float(gl_VertexID);
    float Chance = Random(Id + 1.0);
    float Across = FromPlace.x / CanvasSize.x;
    float Delay = Chance * 0.3 + clamp(Across, 0.0, 1.0) * 0.2;
    float Local = clamp((Progress * 1.5 - Delay), 0.0, 1.0);
    float Eased = Local * Local * Local * (Local * (Local * 6.0 - 15.0) + 10.0);

    vec2 Place = mix(FromPlace.xy, ToPlace.xy, Eased);
    vec2 Path = ToPlace.xy - FromPlace.xy;
    float Arc = sin(Eased * 3.14159) * Swirl;
    Place += vec2(-Path.y, Path.x) * Arc * (Chance - 0.35) * 0.7;
    Place += vec2(cos(Chance * 90.0), sin(Chance * 90.0)) * Arc * 26.0;
    float Scale = mix(FromPlace.z, ToPlace.z, Eased);
    Color = mix(FromColor, ToColor, Eased);
    Color.a *= 1.0 - Twinkle * (0.5 + 0.5 * sin(Seconds * (0.6 + Chance * 2.0) + Chance * 60.0));

    Color.a *= Opacity;

    float Scrambled = RandomByteDigit(Id + floor(Seconds * 14.0 + Chance * 9.0));
    FirstGlyph = Local < 0.12 ? FromPlace.w : Scrambled;
    SecondGlyph = ToPlace.w;
    GlyphBlend = smoothstep(0.62, 0.95, Local);

    if (HeatUse == ${Heat.HidesGlyphs}) Color.a *= 1.0 - smoothstep(0.12, 0.34, ReadHeat(Place));
    if (HeatUse == ${Heat.ShowsGlyphs}) Color.a *= smoothstep(0.26, 0.56, ReadHeat(Place));
    Place = mix(Place, PullCenter, Pull * (0.25 + 0.5 * Chance));

    bool IsResting = Local <= 0.0 || Local >= 1.0;
    bool IsFullSize = abs(Scale - 1.0) < 0.001;
    bool IsWordSize = IsResting && abs(Scale - WordScale) < 0.001;
    WordFont = IsWordSize ? 1.0 : 0.0;
    Masking = max(MaskBefore * (1.0 - smoothstep(0.0, 0.05, Local)), MaskAfter * smoothstep(0.95, 1.0, Local));
    Contrast = IsFullSize || IsWordSize ? 1.0 : 0.7;
    float PointSize = IsWordSize ? WordCellSize : CellSize * Scale;
    vec2 Pixel = Place * PixelRatio;
    if (IsFullSize || IsWordSize) Pixel = floor(Pixel + 0.5);
    vec2 Clip = Pixel / (CanvasSize * PixelRatio) * 2.0 - 1.0;
    gl_Position = Color.a > 0.004 ? vec4(Clip.x, -Clip.y, 0.0, 1.0) : vec4(2.0, 2.0, 2.0, 1.0);
    gl_PointSize = PointSize;
}`;

const GlyphFragmentShader = `#version 300 es
precision highp float;

uniform sampler2D Atlas;
uniform sampler2D WordAtlas;
uniform sampler2D Mask;
uniform vec2 AtlasCells;

in vec4 Color;
flat in float FirstGlyph;
flat in float SecondGlyph;
flat in float WordFont;
in float GlyphBlend;
in float Contrast;
in float Masking;
out vec4 Output;

float ReadGlyph(float Glyph)
{
    float Index = Glyph - ${FirstGlyph}.0;
    vec2 Cell = vec2(mod(Index, AtlasCells.x), floor(Index / AtlasCells.x));
    vec2 Place = (Cell + gl_PointCoord) / AtlasCells;
    return mix(texture(Atlas, Place).a, texture(WordAtlas, Place).a, WordFont);
}

void main()
{
    float Coverage = pow(mix(ReadGlyph(FirstGlyph), ReadGlyph(SecondGlyph), GlyphBlend), Contrast) * Color.a;
    ivec2 Pixel = ivec2(gl_FragCoord.x, float(textureSize(Mask, 0).y) - gl_FragCoord.y);
    Coverage *= mix(1.0, texelFetch(Mask, Pixel, 0).a, Masking);
    Output = vec4(Color.rgb * Coverage, Coverage);
}`;

const LineVertexShader = `#version 300 es
layout(location = 0) in vec4 Ends;
layout(location = 1) in vec4 LineColor;

uniform vec2 CanvasSize;
uniform float Reveal;
uniform float Thickness;

out vec4 Color;

void main()
{
    float Along = gl_VertexID % 6 == 1 || gl_VertexID % 6 >= 4 ? 1.0 : 0.0;
    float Side = gl_VertexID % 6 == 2 || gl_VertexID % 6 == 3 || gl_VertexID % 6 == 5 ? 1.0 : -1.0;
    vec2 Direction = normalize(Ends.zw - Ends.xy + vec2(0.0001, 0.0));
    vec2 Place = mix(Ends.xy, Ends.zw, Along * Reveal) + vec2(-Direction.y, Direction.x) * Side * Thickness * 0.5;
    vec2 Clip = Place / CanvasSize * 2.0 - 1.0;
    gl_Position = vec4(Clip.x, -Clip.y, 0.0, 1.0);
    Color = vec4(LineColor.rgb, LineColor.a * Reveal);
}`;

const LineFragmentShader = `#version 300 es
precision highp float;

in vec4 Color;
out vec4 Output;

void main()
{
    Output = vec4(Color.rgb * Color.a, Color.a);
}`;

function CreateProgram(Gl, VertexShader, FragmentShader) {
    const Program = Gl.createProgram();
    for (const [Kind, Source] of [[Gl.VERTEX_SHADER, VertexShader], [Gl.FRAGMENT_SHADER, FragmentShader]]) {
        const Shader = Gl.createShader(Kind);
        Gl.shaderSource(Shader, Source);
        Gl.compileShader(Shader);
        Gl.attachShader(Program, Shader);
        if (!Gl.getShaderParameter(Shader, Gl.COMPILE_STATUS)) throw new Error(Gl.getShaderInfoLog(Shader));
    }
    Gl.linkProgram(Program);
    if (!Gl.getProgramParameter(Program, Gl.LINK_STATUS)) throw new Error(Gl.getProgramInfoLog(Program));
    const Uniforms = {};
    for (let Index = 0; Index < Gl.getProgramParameter(Program, Gl.ACTIVE_UNIFORMS); ++Index) {
        const { name: Name } = Gl.getActiveUniform(Program, Index);
        Uniforms[Name] = Gl.getUniformLocation(Program, Name);
    }
    return { Program, Uniforms };
}

// Drawing thousands of characters

export class GlyphField {
    constructor(Canvas) {
        this.Canvas = Canvas;
        this.Gl = Canvas.getContext("webgl2", { alpha: true, antialias: false, premultipliedAlpha: true });
        if (!this.Gl) throw new Error("WebGL2 is not available");
        this.Glyphs = CreateProgram(this.Gl, GlyphVertexShader, GlyphFragmentShader);
        this.Lines = CreateProgram(this.Gl, LineVertexShader, LineFragmentShader);
        this.Textures = Object.fromEntries(Object.keys(TextureSlots).map((Name) => [Name, this.Gl.createTexture()]));
        this.Buffers = new Map();
        this.LineBuffers = new Map();
        this.CellSize = 0;
        this.WordFont = { FontSize: 0, CellSize: 0 };
        this.HeatGrid = [0, 0, 1, 1];
        for (const Name of ["Mask", "HeatMap"]) {
            this.UseTexture(Name);
            this.SetFilter(this.Gl.NEAREST);
        }
    }

    UseTexture(Name) {
        this.Gl.activeTexture(this.Gl.TEXTURE0 + TextureSlots[Name]);
        this.Gl.bindTexture(this.Gl.TEXTURE_2D, this.Textures[Name]);
    }

    SetFilter(Smaller, Larger = Smaller) {
        const Gl = this.Gl;
        Gl.texParameteri(Gl.TEXTURE_2D, Gl.TEXTURE_MIN_FILTER, Smaller);
        Gl.texParameteri(Gl.TEXTURE_2D, Gl.TEXTURE_MAG_FILTER, Larger);
        Gl.texParameteri(Gl.TEXTURE_2D, Gl.TEXTURE_WRAP_S, Gl.CLAMP_TO_EDGE);
        Gl.texParameteri(Gl.TEXTURE_2D, Gl.TEXTURE_WRAP_T, Gl.CLAMP_TO_EDGE);
    }

    Resize() {
        const Bounds = this.Canvas.getBoundingClientRect();
        this.PixelRatio = Math.min(window.devicePixelRatio || 1, 3);
        this.Canvas.width = Math.round(Bounds.width * this.PixelRatio);
        this.Canvas.height = Math.round(Bounds.height * this.PixelRatio);
        this.Width = this.Canvas.width / this.PixelRatio;
        this.Height = this.Canvas.height / this.PixelRatio;
    }

    SetFont(FontSize) {
        this.CellSize = this.DrawAtlas("Atlas", FontSize, 400);
        this.FontSize = FontSize;
    }

    SetWordFont(FontSize) {
        this.WordFont = { FontSize, CellSize: this.DrawAtlas("WordAtlas", FontSize, 500) };
    }

    DrawAtlas(Name, FontSize, Weight) {
        const Gl = this.Gl;
        const Cell = Math.ceil(FontSize * 1.5 * this.PixelRatio / 2) * 2;
        const Rows = Math.ceil(GlyphCount / AtlasColumns);
        const Drawing = document.createElement("canvas");
        Drawing.width = Cell * AtlasColumns;
        Drawing.height = Cell * Rows;
        const Context = Drawing.getContext("2d");
        Context.font = `${Weight} ${FontSize * this.PixelRatio}px "JetBrains Mono", monospace`;
        Context.fillStyle = "#fff";
        const Metrics = Context.measureText("0");
        const Indent = Math.floor((Cell - Metrics.width) / 2 + 0.01);
        const Baseline = Math.round((Cell + Metrics.fontBoundingBoxAscent - Metrics.fontBoundingBoxDescent) / 2);
        for (let Glyph = FirstGlyph; Glyph < StarGlyph; ++Glyph) {
            const Index = Glyph - FirstGlyph;
            const Left = (Index % AtlasColumns) * Cell;
            const Top = Math.floor(Index / AtlasColumns) * Cell;
            Context.fillText(String.fromCharCode(Glyph), Left + Indent, Top + Baseline);
        }
        for (const Glyph of [StarGlyph, GlowGlyph]) {
            const Index = Glyph - FirstGlyph;
            const X = (Index % AtlasColumns + 0.5) * Cell;
            const Y = (Math.floor(Index / AtlasColumns) + 0.5) * Cell;
            const Fade = Context.createRadialGradient(X, Y, 0, X, Y, Cell / 2);
            const SolidPart = Glyph === StarGlyph ? 0.72 : 0;
            Fade.addColorStop(SolidPart, "rgb(255 255 255 / 1)");
            if (Glyph === GlowGlyph) Fade.addColorStop(0.35, "rgb(255 255 255 / .28)");
            Fade.addColorStop(0.9, "rgb(255 255 255 / 0)");
            Context.fillStyle = Fade;
            Context.fillRect(X - Cell / 2, Y - Cell / 2, Cell, Cell);
        }
        this.UseTexture(Name);
        Gl.texImage2D(Gl.TEXTURE_2D, 0, Gl.RGBA, Gl.RGBA, Gl.UNSIGNED_BYTE, Drawing);
        Gl.generateMipmap(Gl.TEXTURE_2D);
        this.SetFilter(Gl.LINEAR_MIPMAP_LINEAR, Gl.LINEAR);
        this.AtlasRows = Rows;
        return Cell;
    }

    SetMask(Drawing) {
        const Gl = this.Gl;
        this.UseTexture("Mask");
        Gl.texImage2D(Gl.TEXTURE_2D, 0, Gl.RGBA, Gl.RGBA, Gl.UNSIGNED_BYTE, Drawing);
    }

    SetHeat(Values, { Left, Top, CellWidth, CellHeight, Columns, Rows }) {
        const Gl = this.Gl;
        this.UseTexture("HeatMap");
        Gl.pixelStorei(Gl.UNPACK_ALIGNMENT, 1);
        Gl.texImage2D(Gl.TEXTURE_2D, 0, Gl.R8, Columns, Rows, 0, Gl.RED, Gl.UNSIGNED_BYTE, Values);
        Gl.pixelStorei(Gl.UNPACK_ALIGNMENT, 4);
        this.HeatGrid = [Left, Top, CellWidth, CellHeight];
    }

    SetFormation(Name, Data) {
        const Gl = this.Gl;
        if (!this.Buffers.has(Name)) this.Buffers.set(Name, { Buffer: Gl.createBuffer(), Count: 0 });
        const Formation = this.Buffers.get(Name);
        Formation.Count = Data.length / FloatsPerGlyph;
        Gl.bindBuffer(Gl.ARRAY_BUFFER, Formation.Buffer);
        Gl.bufferData(Gl.ARRAY_BUFFER, Data, Gl.STATIC_DRAW);
    }

    SetLines(Name, Data) {
        const Gl = this.Gl;
        if (!this.LineBuffers.has(Name)) this.LineBuffers.set(Name, { Buffer: Gl.createBuffer(), Count: 0 });
        const Lines = this.LineBuffers.get(Name);
        Lines.Count = Data.length / 8;
        Gl.bindBuffer(Gl.ARRAY_BUFFER, Lines.Buffer);
        Gl.bufferData(Gl.ARRAY_BUFFER, Data, Gl.DYNAMIC_DRAW);
    }

    Clear() {
        const Gl = this.Gl;
        Gl.viewport(0, 0, this.Canvas.width, this.Canvas.height);
        Gl.clearColor(0, 0, 0, 0);
        Gl.clear(Gl.COLOR_BUFFER_BIT);
        Gl.enable(Gl.BLEND);
        Gl.blendFunc(Gl.ONE, Gl.ONE_MINUS_SRC_ALPHA);
    }

    Draw(From, To, Settings) {
        const Gl = this.Gl;
        const { Program, Uniforms } = this.Glyphs;
        const PullCenter = Settings.PullCenter ?? { X: 0, Y: 0 };
        Gl.useProgram(Program);
        Gl.uniform2f(Uniforms.CanvasSize, this.Width, this.Height);
        Gl.uniform1f(Uniforms.PixelRatio, this.PixelRatio);
        Gl.uniform1f(Uniforms.CellSize, this.CellSize);
        Gl.uniform1f(Uniforms.Progress, Settings.Progress ?? 0);
        Gl.uniform1f(Uniforms.Seconds, Settings.Seconds ?? 0);
        Gl.uniform1f(Uniforms.Swirl, Settings.Swirl ?? 0);
        Gl.uniform1f(Uniforms.Twinkle, Settings.Twinkle ?? 0);
        Gl.uniform1f(Uniforms.Opacity, Settings.Opacity ?? 1);
        Gl.uniform1f(Uniforms.Pull, Settings.Pull ?? 0);
        Gl.uniform2f(Uniforms.PullCenter, PullCenter.X, PullCenter.Y);
        Gl.uniform1f(Uniforms.WordScale, this.WordFont.FontSize / this.FontSize);
        Gl.uniform1f(Uniforms.WordCellSize, this.WordFont.CellSize);
        Gl.uniform1f(Uniforms.MaskBefore, Settings.MaskBefore ?? 0);
        Gl.uniform1f(Uniforms.MaskAfter, Settings.MaskAfter ?? 0);
        Gl.uniform1i(Uniforms.HeatUse, Settings.HeatUse ?? Heat.Ignored);
        Gl.uniform1f(Uniforms.HeatStrength, Settings.HeatStrength ?? 0);
        Gl.uniform4fv(Uniforms.HeatGrid, this.HeatGrid);
        Gl.uniform2f(Uniforms.AtlasCells, AtlasColumns, this.AtlasRows);
        for (const [Name, Slot] of Object.entries(TextureSlots)) {
            this.UseTexture(Name);
            Gl.uniform1i(Uniforms[Name], Slot);
        }

        const Stride = FloatsPerGlyph * 4;
        [From, To].forEach((Name, Index) => {
            Gl.bindBuffer(Gl.ARRAY_BUFFER, this.Buffers.get(Name).Buffer);
            for (const Part of [0, 1]) {
                const Location = Index * 2 + Part;
                Gl.enableVertexAttribArray(Location);
                Gl.vertexAttribPointer(Location, 4, Gl.FLOAT, false, Stride, Part * 16);
                Gl.vertexAttribDivisor(Location, 0);
            }
        });
        const Count = Math.min(this.Buffers.get(From).Count, this.Buffers.get(To).Count);
        Gl.drawArrays(Gl.POINTS, 0, Count);
    }

    DrawLines(Name, Reveal, Thickness) {
        const Lines = this.LineBuffers.get(Name);
        if (Reveal <= 0 || !Lines) return;
        const Gl = this.Gl;
        const { Program, Uniforms } = this.Lines;
        Gl.useProgram(Program);
        Gl.uniform2f(Uniforms.CanvasSize, this.Width, this.Height);
        Gl.uniform1f(Uniforms.Reveal, Reveal);
        Gl.uniform1f(Uniforms.Thickness, Thickness);
        Gl.bindBuffer(Gl.ARRAY_BUFFER, Lines.Buffer);
        for (const Location of [0, 1]) {
            Gl.enableVertexAttribArray(Location);
            Gl.vertexAttribPointer(Location, 4, Gl.FLOAT, false, 32, Location * 16);
            Gl.vertexAttribDivisor(Location, 1);
        }
        Gl.disableVertexAttribArray(2);
        Gl.disableVertexAttribArray(3);
        Gl.drawArraysInstanced(Gl.TRIANGLES, 0, 6, Lines.Count);
    }
}
