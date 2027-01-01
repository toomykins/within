using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

namespace OpenDreamBridge;

/// <summary>Binding of within/ss14/native/fugue_bridge.h. The layouts and rules are documented there.</summary>
public static unsafe partial class Native {
    public const int AbiVersion = 13;
    public const uint Mob = 0x80000000;
    private const string Lib = "fugue_bridge";

    [StructLayout(LayoutKind.Sequential)]
    public struct World {
        public int MaxX, MaxY, IconW, IconH, ViewW, ViewH, EyeX, EyeY, Z;
        public uint Self, Sight, SeeInvisible;
        public long TickNs;
    }
    [StructLayout(LayoutKind.Sequential)]
    public struct Tile { public int X, Y, Z; public uint Appid; public int Removed; }
    [StructLayout(LayoutKind.Sequential)]
    public struct Atom { public uint Key, Appid; public int X, Y, Z, Dir, PixelX, PixelY, PixelW, PixelZ, Removed; }
    [StructLayout(LayoutKind.Sequential)]
    public struct Screen { public uint Key, Appid; public int Removed; }
    [StructLayout(LayoutKind.Sequential)]
    public struct Seen { public uint Key; public int X, Y, Z, Now; }
    [StructLayout(LayoutKind.Sequential)]
    public struct Filter {
        public int Type;
        public uint Icon;
        public byte* RenderSource;
        public float Size, X, Y, Offset, Repeat, Falloff;
        public uint Flags, Rgba;
        public fixed float Matrix[20];
        public int Blend;
    }
    [StructLayout(LayoutKind.Sequential)]
    public struct Appearance {
        public uint Appid, Icon;
        public byte* Name, IconState, Maptext, ScreenLoc, RenderSource, RenderTarget;
        public uint* Overlays, Underlays;
        public int OverlayCount, UnderlayCount;
        public int Dir, PixelX, PixelY, PixelW, PixelZ, Plane, Blend, Invisibility, Opaque, MouseOpacity;
        public int MaptextW, MaptextH, MaptextX, MaptextY;
        public uint Flags, Rgba;
        public int VisFlags, FixedDir;
        public float Layer, GlideSize;
        public fixed float Transform[6];
        public int HasColorMatrix;
        public fixed float ColorMatrix[20];
        public int HasPlane, OwnDir, IsOverride;
        public Filter* Filters;
        public int FilterCount;
    }
    [StructLayout(LayoutKind.Sequential)]
    public struct Image { public uint Id, Appid, Key; public int X, Y, Z, Removed; }
    [StructLayout(LayoutKind.Sequential)]
    public struct VisMember { public uint Key; public int X, Y, Z; }
    [StructLayout(LayoutKind.Sequential)]
    public struct Vis { public int Holder; public uint Key; public int X, Y, Z, Count; public VisMember* Members; }
    [StructLayout(LayoutKind.Sequential)]
    public struct Verb {
        public uint Id;
        public byte* Name, Desc, Category;
        public int Hidden, NoPopup, ArgCount;
        public uint* ArgTypes;
        public int Src, Range;
    }
    [StructLayout(LayoutKind.Sequential)]
    public struct Mouse { public int Button, Ctrl, Shift, Alt, IconX, IconY, ScreenX, ScreenY, ScreenPx, ScreenPy; }
    /// <summary>What the mouse is on: a turf, an atom and its place, or nothing.</summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct Spot { public int Over; public uint Key; public int X, Y; }

    [LibraryImport(Lib)] public static partial int fb_abi_version();
    [StructLayout(LayoutKind.Sequential)] public struct Link { public byte* Secret, Name, Address; public uint ComputerId, CreatedDay; }
    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    public static partial nint fb_connect(string host, ushort port, string stateDir, string cacheDir, Link* link, byte* err, int errCap);
    [LibraryImport(Lib)] public static partial void fb_close(nint c);
    [LibraryImport(Lib)] public static partial int fb_run(nint c, int ms);
    [LibraryImport(Lib)] public static partial void fb_trim();
    [LibraryImport(Lib)] public static partial void fb_memory(out long used, out long held);
    [LibraryImport(Lib)] public static partial int fb_relogin(nint c);
    [LibraryImport(Lib)] public static partial byte* fb_end_reason(nint c);
    [LibraryImport(Lib)] public static partial byte* fb_world_name(nint c);
    [LibraryImport(Lib)] public static partial void fb_get_world(nint c, World* o);
    [LibraryImport(Lib)] public static partial int fb_drain_appearances(nint c, uint* o, int cap);
    [LibraryImport(Lib)] public static partial int fb_drain_tiles(nint c, Tile* o, int cap);
    [LibraryImport(Lib)] public static partial int fb_drain_atoms(nint c, Atom* o, int cap);
    [LibraryImport(Lib)] public static partial int fb_drain_screen(nint c, Screen* o, int cap);
    [LibraryImport(Lib)] public static partial int fb_drain_images(nint c, Image* o, int cap);
    [LibraryImport(Lib)] public static partial int fb_drain_vis(nint c, Vis* o, int cap);
    [LibraryImport(Lib)] public static partial int fb_drain_sight(nint c, Seen* o, int cap);
    [LibraryImport(Lib)] public static partial int fb_get_appearance(nint c, uint appid, Appearance* o);
    [LibraryImport(Lib)] public static partial byte* fb_next_chat(nint c);
    [LibraryImport(Lib)] public static partial byte* fb_skin(nint c);
    [LibraryImport(Lib)] public static partial int fb_resource(nint c, uint id, byte** data);
    [LibraryImport(Lib)] public static partial byte* fb_snapshot(nint c);
    [LibraryImport(Lib)] public static partial int fb_move(nint c, int dir);
    [LibraryImport(Lib)] public static partial int fb_click(nint c, int what, int over, uint key, int x, int y, Mouse* m);
    [LibraryImport(Lib)] public static partial int fb_drag(nint c, int drop, Spot* src, Spot* over, Mouse* m);
    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    public static partial int fb_command(nint c, string line, byte* err, int errCap);
    [StructLayout(LayoutKind.Sequential)]
    public struct Event {
        public int Kind;
        public uint Id;
        public byte* Title, Text, Value, Name;
        public uint Types;
        public int W, H, ChoiceCount, IsList;
        public byte** Choices;
        public byte* Data;
        public int DataLength;
    }
    [StructLayout(LayoutKind.Sequential)]
    public struct StatLine { public byte* Name, Value; public uint Key; public int IsAtom; }
    [StructLayout(LayoutKind.Sequential)]
    public struct Stat { public int TabCount, Selected, LineCount; public byte** Tabs; public StatLine* Lines; }

    [StructLayout(LayoutKind.Sequential)]
    public struct Step { public uint From, To; public float Ms, DelayMs; public int Loop, Easing; }
    [StructLayout(LayoutKind.Sequential)]
    public struct Effect {
        public int Kind;
        public uint Key, Resource;
        public int X, Y, Z;
        public byte* IconState;
        public int Channel, Repeat, Wait, Priority, Update, Paused;
        public float Volume, Pan, Frequency;
        public int Replaces, StepCount;
        public Step* Steps;
    }
    [StructLayout(LayoutKind.Sequential)]
    public struct Sound { public byte* Data; public int Length, Wav; public double Seconds; public nint Handle; }

    [LibraryImport(Lib)] public static partial int fb_next_effect(nint c, Effect* o);
    [LibraryImport(Lib)] public static partial int fb_text_height(byte* html, int width);
    [LibraryImport(Lib)] public static partial int fb_make_sound(byte* file, int length, float frequency, float pan, Sound* o);
    [LibraryImport(Lib)] public static partial void fb_free_sound(Sound* s);
    [LibraryImport(Lib)] public static partial int fb_next_event(nint c, Event* o);
    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    public static partial int fb_answer(nint c, int alert, uint id, string? value);
    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    public static partial int fb_answer_file(nint c, uint id, string name, byte* data, int length);
    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    public static partial int fb_answer_winget(nint c, uint id, string value);
    [LibraryImport(Lib)] public static partial void fb_get_stat(nint c, Stat* o);
    [LibraryImport(Lib)] public static partial int fb_select_stat(nint c, int tab);
    [LibraryImport(Lib)] public static partial int fb_click_stat(nint c, uint key, Mouse* m);
    [LibraryImport(Lib)] public static partial int fb_verbs(nint c, Verb** o);
    [LibraryImport(Lib)] public static partial int fb_atom_verbs(nint c, uint appid, Verb** o);
    [LibraryImport(Lib)] public static partial int fb_carried(nint c, uint key);
    [LibraryImport(Lib)] public static partial int fb_verb_of(nint c, uint verb, uint key, Arg* args, int count);
    [StructLayout(LayoutKind.Sequential)]
    public struct Arg { public byte* Text; public byte* Data; public int Length; }
    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    public static partial int fb_run_verb(nint c, string name, Arg* args, int count);
    [LibraryImport(Lib)] public static partial int fb_verb_on(nint c, uint verb, int over, uint key, int x, int y, Arg* args, int count);
    [LibraryImport(Lib, StringMarshalling = StringMarshalling.Utf8)]
    public static partial int fb_topic(nint c, string href);
}

[Flags] public enum MouseDo { Press = 1, Release = 2, Click = 4 }
public enum RunState { Running, Closed, Reboot }
public enum EventKind { Alert = 1, Input, Withdrawn, Browse, BrowseClose, BrowseFile, Output, Link, Winset, Winget, Winexists, SaveFile }
public sealed record ByondEvent(EventKind Kind, uint Id, string Title, string Text, string Value, string Name, uint Types, int W, int H,
    bool IsList, string[] Choices, byte[] Data);
public enum EffectKind { Sound = 1, SoundStop, Flick, Animate, AnimateImage }
/// <summary>A sound, flick or animation; fb_effect says which fields go with which.</summary>
public sealed record ByondEffect(EffectKind Kind, uint Key, uint Resource, int X, int Y, int Z, string IconState, int Channel, int Repeat,
    bool Wait, int Priority, bool Update, bool Paused, float Volume, float Pan, float Frequency, bool Replaces, Native.Step[] Steps);
/// <summary>What can hold vis_contents or images, or be in them: an atom's key, an image's id, or a turf's place.</summary>
public readonly record struct Holder(HolderKind Kind, uint Key, int X, int Y, int Z) {
    public static Holder Atom(uint key) => new(HolderKind.Atom, key, 0, 0, 0);
    public static Holder Turf(int x, int y, int z) => new(HolderKind.Turf, 0, x, y, z);
    public static Holder Image(uint id) => new(HolderKind.Image, id, 0, 0, 0);
}
public enum HolderKind { Atom, Turf, Image }
public sealed record MadeSound(byte[] Data, bool Wav, double Seconds);
public sealed record ByondStat(string[] Tabs, int Selected, (string Name, string Value, uint? Key)[] Lines);
public enum CommandState { Sent, Refused, NeedsDialog }

public sealed record ByondVerb(uint Id, string Name, string Desc, string Category, bool Hidden, bool NoPopup, uint[] ArgTypes, int Src, int Range);

/// <summary>A verb's argument: text as a player would enter it, a file and its name, or None.</summary>
public readonly record struct Argument(string? Text, byte[]? File = null);

/// <summary>Where the game is, and the secret that a `within` shares. A server that comes in the place of another is another one of these.</summary>
public sealed record ByondServer(string Host, ushort Port, string? Secret);

/// <summary>Who a player is to a game that shares the secret. Without a key they are a guest.</summary>
public sealed record Link(string? Key, string Address, uint ComputerId, uint CreatedDay = 0);

public sealed unsafe class ByondClient : IDisposable {
    private nint _c;

    public ByondClient(ByondServer game, string stateDir, string cacheDir, Link? link = null) {
        if (Native.fb_abi_version() != Native.AbiVersion)
            throw new InvalidOperationException("libfugue_bridge does not match this build");
        var err = stackalloc byte[512];
        if (link == null || game.Secret == null) {
            _c = Native.fb_connect(game.Host, game.Port, stateDir, cacheDir, null, err, 512);
        } else {
            static byte[] Z(string s) => System.Text.Encoding.UTF8.GetBytes(s + "\0");
            fixed (byte* secret = Z(game.Secret), name = link.Key == null ? null : Z(link.Key), address = Z(link.Address)) {
                var l = new Native.Link { Secret = secret, Name = name, Address = address, ComputerId = link.ComputerId, CreatedDay = link.CreatedDay };
                _c = Native.fb_connect(game.Host, game.Port, stateDir, cacheDir, &l, err, 512);
            }
        }
        if (_c == 0)
            throw new InvalidOperationException($"BYOND login failed: {Text(err)}");
    }

    public void Dispose() {
        if (_c != 0)
            Native.fb_close(_c);
        _c = 0;
    }

    private nint C => _c != 0 ? _c : throw new ObjectDisposedException(nameof(ByondClient));
    public static string Text(byte* s) => Marshal.PtrToStringUTF8((nint)s) ?? "";

    public RunState Run(int ms) => (RunState)Native.fb_run(C, ms);
    public bool Relogin() => Native.fb_relogin(C) == 0;
    public string EndReason => Text(Native.fb_end_reason(C));
    public string WorldName => Text(Native.fb_world_name(C));
    public Native.World World { get { Native.World w; Native.fb_get_world(C, &w); return w; } }
    /// <summary>The world's DMF, empty when it has none, or null while one is on its way.</summary>
    public string? Skin { get { var s = Native.fb_skin(C); return s == null ? null : Text(s); } }
    public string Snapshot => Text(Native.fb_snapshot(C));

    private delegate int Fill<T>(nint c, T* o, int cap) where T : unmanaged;
    private List<T> Drain<T>(Fill<T> fill) where T : unmanaged {
        const int cap = 256;
        var all = new List<T>();
        var buf = stackalloc T[cap];
        int n;
        do {
            n = fill(C, buf, cap);
            all.AddRange(new ReadOnlySpan<T>(buf, n));
        } while (n == cap);
        return all;
    }
    public List<uint> DrainAppearances() => Drain<uint>(Native.fb_drain_appearances);
    public List<Native.Tile> DrainTiles() => Drain<Native.Tile>(Native.fb_drain_tiles);
    public List<Native.Atom> DrainAtoms() => Drain<Native.Atom>(Native.fb_drain_atoms);
    public List<Native.Seen> DrainSight() => Drain<Native.Seen>(Native.fb_drain_sight);
    public List<Native.Screen> DrainScreen() => Drain<Native.Screen>(Native.fb_drain_screen);
    public List<Native.Image> DrainImages() => Drain<Native.Image>(Native.fb_drain_images);
    /// <summary>The holders whose vis_contents changed, each with all it holds now.</summary>
    public List<(Holder Holder, Holder[] Members)> DrainVis() =>
        Drain<Native.Vis>(Native.fb_drain_vis).ConvertAll(v => {
            var members = new Holder[v.Count];
            for (var i = 0; i < members.Length; i++)
                members[i] = v.Members[i].X > 0 ? Holder.Turf(v.Members[i].X, v.Members[i].Y, v.Members[i].Z) : Holder.Atom(v.Members[i].Key);
            return (new Holder((HolderKind)v.Holder, v.Key, v.X, v.Y, v.Z), members);
        });
    /// <summary>The pointers in the result last until the next Run, Relogin or Dispose.</summary>
    public bool TryGetAppearance(uint appid, out Native.Appearance a) {
        fixed (Native.Appearance* p = &a)
            return Native.fb_get_appearance(C, appid, p) == 1;
    }
    public string? NextChat() { var s = Native.fb_next_chat(C); return s == null ? null : Text(s); }
    public byte[]? Resource(uint id) {
        byte* data;
        var n = Native.fb_resource(C, id, &data);
        return n < 0 ? null : new ReadOnlySpan<byte>(data, n).ToArray();
    }

    public bool Move(int dir) => Native.fb_move(C, dir) == 0;
    public static Native.Spot Turf(int x, int y) => new() { Over = 0, X = x, Y = y };
    public static Native.Spot Atom(uint key, int x, int y) => new() { Over = 1, Key = key, X = x, Y = y };
    public static Native.Spot Nothing => new() { Over = 2 };
    public bool Mouse(MouseDo what, Native.Spot on, Native.Mouse m) => Native.fb_click(C, (int)what, on.Over, on.Key, on.X, on.Y, &m) == 0;
    public bool Drag(bool drop, Native.Spot src, Native.Spot over, Native.Mouse m) => Native.fb_drag(C, drop ? 1 : 0, &src, &over, &m) == 0;
    public CommandState Command(string line, out string error) {
        var err = stackalloc byte[1024];
        err[0] = 0;
        var r = (CommandState)Native.fb_command(C, line, err, 1024);
        error = Text(err);
        return r;
    }
    /// <summary>The verbs the player can run, or null when that is not known yet.</summary>
    public List<ByondVerb>? Verbs() {
        Native.Verb* v;
        var n = Native.fb_verbs(C, &v);
        return n < 0 ? null : Read(v, n);
    }
    /// <summary>The verbs of the thing that looks like this, whether the player can run them or not.</summary>
    public List<ByondVerb> AtomVerbs(uint appid) {
        Native.Verb* v;
        var n = Native.fb_atom_verbs(C, appid, &v);
        return Read(v, n);
    }
    public bool Carried(uint key) => Native.fb_carried(C, key) != 0;
    private static List<ByondVerb> Read(Native.Verb* v, int n) {
        var all = new List<ByondVerb>(n);
        for (var i = 0; i < n; i++)
            all.Add(new(v[i].Id, Text(v[i].Name), Text(v[i].Desc), Text(v[i].Category), v[i].Hidden != 0, v[i].NoPopup != 0,
                new ReadOnlySpan<uint>(v[i].ArgTypes, v[i].ArgCount).ToArray(), v[i].Src, v[i].Range));
        return all;
    }
    /// <summary>Runs a verb with these arguments. Files are sent first, which later calls of <see cref="Run"/> do.</summary>
    public CommandState RunVerb(string name, params Argument[] values) =>
        With(values, args => Native.fb_run_verb(C, name.Replace(' ', '-'), args, values.Length));
    public CommandState VerbOnAtom(uint verb, uint key, params Argument[] values) => With(values, args => Native.fb_verb_on(C, verb, 1, key, 0, 0, args, values.Length));
    public CommandState VerbOf(uint verb, uint key, params Argument[] values) => With(values, args => Native.fb_verb_of(C, verb, key, args, values.Length));
    public CommandState VerbOnTurf(uint verb, int x, int y, params Argument[] values) => With(values, args => Native.fb_verb_on(C, verb, 0, 0, x, y, args, values.Length));

    private delegate int WithArgs(Native.Arg* args);
    private static CommandState With(Argument[] values, WithArgs run) {
        var args = stackalloc Native.Arg[values.Length];
        var pins = new List<GCHandle>();
        byte* Pin(byte[] bytes) {
            pins.Add(GCHandle.Alloc(bytes, GCHandleType.Pinned));
            return (byte*)pins[^1].AddrOfPinnedObject();
        }
        try {
            for (var i = 0; i < values.Length; i++)
                args[i] = new Native.Arg {
                    Text = values[i].Text is { } text ? Pin(Encoding.UTF8.GetBytes(text + '\0')) : null,
                    Data = values[i].File is { Length: > 0 } file ? Pin(file) : null, Length = values[i].File?.Length ?? 0
                };
            return (CommandState)run(args);
        } finally {
            foreach (var p in pins)
                p.Free();
        }
    }
    public ByondEvent? NextEvent() {
        Native.Event e;
        if (Native.fb_next_event(C, &e) == 0)
            return null;
        var choices = new string[e.ChoiceCount];
        for (var i = 0; i < choices.Length; i++)
            choices[i] = Text(e.Choices[i]);
        return new((EventKind)e.Kind, e.Id, Text(e.Title), Text(e.Text), Text(e.Value), Text(e.Name), e.Types, e.W, e.H, e.IsList != 0,
            choices, new ReadOnlySpan<byte>(e.Data, Math.Max(0, e.DataLength)).ToArray());
    }
    public ByondEffect? NextEffect() {
        Native.Effect e;
        if (Native.fb_next_effect(C, &e) == 0)
            return null;
        return new((EffectKind)e.Kind, e.Key, e.Resource, e.X, e.Y, e.Z, Text(e.IconState), e.Channel, e.Repeat, e.Wait != 0, e.Priority,
            e.Update != 0, e.Paused != 0, e.Volume, e.Pan, e.Frequency, e.Replaces != 0, new ReadOnlySpan<Native.Step>(e.Steps, e.StepCount).ToArray());
    }
    /// <summary>The file with this frequency and pan worked in, or null when it cannot be read. For any thread.</summary>
    public static MadeSound? MakeSound(byte[] file, float frequency, float pan) {
        Native.Sound s;
        fixed (byte* p = file)
            if (Native.fb_make_sound(p, file.Length, frequency, pan, &s) == 0)
                return null;
        var made = new MadeSound(new ReadOnlySpan<byte>(s.Data, s.Length).ToArray(), s.Wav != 0, s.Seconds);
        Native.fb_free_sound(&s);
        return made;
    }
    public bool Answer(bool alert, uint id, string? value) => Native.fb_answer(C, alert ? 1 : 0, id, value) == 0;
    /// <summary>Answers a question for a file, or with null for no file, whether or not the world allows that.</summary>
    public bool AnswerFile(uint id, string name, byte[]? file) {
        fixed (byte* p = file)
            return Native.fb_answer_file(C, id, name, p, file?.Length ?? 0) == 0;
    }
    public bool AnswerWinget(uint id, string value) => Native.fb_answer_winget(C, id, value) == 0;
    public ByondStat Stat() {
        Native.Stat s;
        Native.fb_get_stat(C, &s);
        var tabs = new string[s.TabCount];
        for (var i = 0; i < tabs.Length; i++)
            tabs[i] = Text(s.Tabs[i]);
        var lines = new (string, string, uint?)[s.LineCount];
        for (var i = 0; i < lines.Length; i++)
            lines[i] = (Text(s.Lines[i].Name), Text(s.Lines[i].Value), s.Lines[i].IsAtom != 0 ? s.Lines[i].Key : null);
        return new(tabs, s.Selected, lines);
    }
    public bool ClickStat(uint key, Native.Mouse m) => Native.fb_click_stat(C, key, &m) == 0;
    public bool SelectStat(int tab) => Native.fb_select_stat(C, tab) == 0;
    public bool Topic(string href) => Native.fb_topic(C, href) == 0;
}
