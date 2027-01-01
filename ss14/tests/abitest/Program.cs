// abitest <host> <port> <state dir> [secret file]: plays ../world/abi.dm through the C interface and checks what
// arrives, against the world's source and against Fugue's own snapshot. Exit code 0 = every check passed.
using System.Text.Json;
using OpenDreamBridge;

int failed = 0;
void Check(bool ok, string what) { Console.WriteLine($"{(ok ? "ok  " : "FAIL")} {what}"); if (!ok) failed++; }

var game = new ByondServer(args[0], ushort.Parse(args[1]), args.Length > 3 ? File.ReadAllText(args[3]).TrimEnd() : null);
using var c = new ByondClient(game, args[2], args[2] + "/rsc");
var tiles = new Dictionary<(int, int, int), uint>();
var atoms = new Dictionary<uint, Native.Atom>();
var screen = new Dictionary<uint, uint>();
var images = new Dictionary<uint, Native.Image>();
var held = new Dictionary<Holder, Holder[]>();
var chat = new List<string>();
var events = new List<ByondEvent>();
var effects = new List<ByondEffect>();
RunState state = RunState.Running;
void Pump() {
    state = c.Run(20);
    foreach (var t in c.DrainTiles()) tiles[(t.X, t.Y, t.Z)] = t.Appid;
    foreach (var a in c.DrainAtoms()) if (a.Removed != 0) atoms.Remove(a.Key); else atoms[a.Key] = a;
    foreach (var s in c.DrainScreen()) if (s.Removed != 0) screen.Remove(s.Key); else screen[s.Key] = s.Appid;
    foreach (var i in c.DrainImages()) if (i.Removed != 0) images.Remove(i.Id); else images[i.Id] = i;
    foreach (var (h, m) in c.DrainVis()) if (m.Length == 0) held.Remove(h); else held[h] = m;
    while (c.NextChat() is { } line) chat.Add(line);
    while (c.NextEvent() is { } e) events.Add(e);
    while (c.NextEffect() is { } f) effects.Add(f);
}
bool Until(Func<bool> done, int seconds = 5) {
    var end = DateTime.UtcNow.AddSeconds(seconds);
    while (!done() && state == RunState.Running && DateTime.UtcNow < end) Pump();
    return done();
}
bool Said(string text) => chat.Any(l => l.Contains(text));
unsafe string Name(uint appid) => c.TryGetAppearance(appid, out var a) ? ByondClient.Text(a.Name) : "?";
bool Has(string name) => atoms.Values.Any(a => Name(a.Appid) == name);

Check(Until(() => Has("crate") && screen.Count == 1 && chat.Count > 0 && tiles.Count >= 49), "world arrived");
var w = c.World;
Check((w.MaxX, w.MaxY, w.IconW, w.ViewW) == (15, 11, 32, 7), $"world {w.MaxX}x{w.MaxY} icon {w.IconW} view {w.ViewW}x{w.ViewH}");
Check((w.EyeX, w.EyeY, w.Z) == (8, 6, 1), $"eye at {w.EyeX},{w.EyeY},{w.Z}");
Check(tiles.Count(t => Name(t.Value) == "wall") == 1 && Name(tiles.GetValueOrDefault((7, 7, 1))) == "wall", $"{tiles.Count} tiles, wall at 7,7");
var me = atoms.GetValueOrDefault(w.Self);
Check((me.X, me.Y, me.Z) == (8, 6, 1) && (w.Self & Native.Mob) != 0, $"own mob at {me.X},{me.Y},{me.Z}");
var crate = atoms.First(a => Name(a.Value.Appid) == "crate");
Check((crate.Value.X, crate.Value.Y) == (10, 6), $"crate at {crate.Value.X},{crate.Value.Y}");
uint icon = 0;
unsafe {
    c.TryGetAppearance(crate.Value.Appid, out var a);
    icon = a.Icon;
    var at = crate.Value;
    var (px, py, dir) = (a.PixelX + at.PixelX, a.PixelY + at.PixelY, at.Dir != 0 ? at.Dir : a.Dir);
    Check(a is { Layer: 3.5f, Rgba: 0x800080ff } && (px, py, dir) == (5, -3, 4), $"crate layer {a.Layer} rgba {a.Rgba:x8} offset {px},{py} dir {dir}");
    Check(ByondClient.Text(a.IconState) == "player" && a.OverlayCount == 1, $"crate state {ByondClient.Text(a.IconState)}, {a.OverlayCount} overlay");
    Check(a.OverlayCount == 1 && c.TryGetAppearance(a.Overlays[0], out var o) && ByondClient.Text(o.IconState) == "hat", "overlay is hat");
    Check(c.TryGetAppearance(tiles[(7, 7, 1)], out var wall) && wall.Opaque == 1 && c.TryGetAppearance(tiles[(8, 6, 1)], out var fl) && fl.Opaque == 0, "wall is opaque, floor is not");
    Check(c.TryGetAppearance(screen.Values.First(), out var h) && ByondClient.Text(h.ScreenLoc).Length > 0 && Name(h.Appid) == "hud", $"hud at {ByondClient.Text(h.ScreenLoc)}");
}
Check(Until(() => c.Resource(icon) != null) && c.Resource(icon)!.AsSpan(1, 3).SequenceEqual("PNG"u8), $"icon {icon:x8} downloaded");
Check(chat[0].Contains("hello") && chat[0].Contains("<b>"), $"chat: {chat[0].Trim()}");

unsafe {
    Native.Appearance Look(string name) { c.TryGetAppearance(atoms.Values.FirstOrDefault(a => Name(a.Appid) == name).Appid, out var a); return a; }
    Check(Look("low").Plane == -98 - 32767, $"plane {Look("low").Plane} under FLOAT_PLANE");
    var f = Look("filtered");
    Check(f.FilterCount is 4 or 5, $"{f.FilterCount} filters"); // within leaves out the one with an icon
    if (f.FilterCount >= 4) {
        Check(f.Filters[0] is { Type: 2, Size: 2, Rgba: 0x800000ff }, "outline");
        Check(f.Filters[1] is { Type: 7, X: 3, Flags: 1, Icon: uint.MaxValue } && ByondClient.Text(f.Filters[1].RenderSource) == "*mask", "alpha mask by name");
        Check(f.Filters[2] is { Type: 6, X: 1, Y: -2, Size: 3, Repeat: 4, Offset: 5, Falloff: .5f }, "ripple");
        if (f.FilterCount == 5)
            Check(f.Filters[4].Type == 7 && f.Filters[4].Icon == icon, $"alpha mask by icon {f.Filters[4].Icon:x8}, {icon:x8}");
        Check(f.Filters[3].Type == 9 && f.Filters[3].Matrix[1] == 1 && f.Filters[3].Matrix[4] == 1 && f.Filters[3].Matrix[0] == 0, "color");
    }
    var made = Look("made").Icon;
    Check(made != icon && Until(() => c.Resource(made) != null) && c.Resource(made)!.AsSpan(1, 3).SequenceEqual("PNG"u8)
        && c.Resource(made)!.AsSpan().IndexOf("Description"u8) > 0, $"icon {made:x8}, made at run time, is a DMI");
}

// The same facts in Fugue's snapshot, which does not pass through the structs.
using (var doc = JsonDocument.Parse(c.Snapshot)) {
    string text = doc.RootElement.GetRawText();
    Check(text.Contains("crate") && text.Contains("wall"), $"snapshot parses, {doc.RootElement.EnumerateObject().Count()} sections");
    if (doc.RootElement.TryGetProperty("atoms", out var ja)) {
        int n = ja.ValueKind == JsonValueKind.Array ? ja.GetArrayLength() : ja.EnumerateObject().Count();
        Check(n == atoms.Count, $"snapshot atoms {n} = drained {atoms.Count}");
    } else Check(false, "snapshot has atoms");
}

var mouse = new Native.Mouse { IconX = 9, IconY = 12, ScreenX = 6, ScreenY = 4, ScreenPx = 9, ScreenPy = 12 };
Check(c.Mouse(MouseDo.Press | MouseDo.Release | MouseDo.Click, ByondClient.Atom(crate.Key, 10, 6), mouse) && Until(() => Said("CLICK /obj/crate icon 9")), "click reached the crate");
Check(c.Move(4) && Until(() => Said("MOVE 9,6") && atoms.GetValueOrDefault(w.Self).X == 9 && c.World.EyeX == 9), "step east seen by both sides");
Check(c.Verbs() is { } verbs && verbs.Any(v => v.Name == "poke" && (v.ArgTypes.FirstOrDefault() & 2) != 0) && verbs.Any(v => v.Name == "say it"), "verb list");
uint poke = c.Verbs()!.First(v => v.Name == "poke").Id;
Check(c.VerbOnAtom(poke, crate.Key) == CommandState.Sent && Until(() => Said("POKE /obj/crate")), "verb on an atom");
uint far = atoms.First(a => Name(a.Value.Appid) == "far").Key;
c.VerbOnAtom(poke, far);
Until(() => Said("POKE /obj/far"), 1);
Check(!Said("POKE /obj/far"), "the server refuses an `in view()` argument out of view");
Check(Until(() => events.Any(e => e is { Kind: EventKind.SaveFile, Name: "kept.dmi", Data: [_, (byte)'P', ..] })), "a file to keep");
int file = events.FindIndex(e => e is { Kind: EventKind.BrowseFile, Name: "pic.png" }), page = events.FindIndex(e => e is { Kind: EventKind.Browse, Name: "page" });
Check(file >= 0 && page > file && events[file].Data.AsSpan(1, 3).SequenceEqual("PNG"u8), "a page's file comes before the page");
Check(file >= 0 && events[file].Data.AsSpan(16, 8).SequenceEqual((ReadOnlySpan<byte>)[0, 0, 0, 32, 0, 0, 0, 32]), "an icon in a page is one picture, not the sheet");
int built = events.FindIndex(e => e is { Kind: EventKind.BrowseFile, Name: "built.png" });
Check(built >= 0 && page > built && events[built].Data.AsSpan(1, 3).SequenceEqual("PNG"u8), "an icon built at run time, in a page");
Check(page >= 0 && events[page] is { Name: "page", W: 320, H: 240 } && events[page].Text.Contains("<h2>Page</h2>"), "browser page");
var link = page < 0 ? "" : System.Text.RegularExpressions.Regex.Match(events[page].Text, "byond://([^']*)").Groups[1].Value;
Check(c.Topic(link) && Until(() => Said("TOPIC 1")), $"link {link}");

Check(Until(() => c.Stat() is { Tabs.Length: 2, Lines.Length: 2 }), "stat panel");
var stat = c.Stat();
Check(stat.Tabs.SequenceEqual(["Status", "Other"]) && stat.Lines[0] is ("Health", "100%", null) && stat.Lines[1].Key == crate.Key, $"stat rows: {string.Join(" / ", stat.Lines)}");
chat.Clear();
Check(c.ClickStat(crate.Key, default) && Until(() => Said("CLICK /obj/crate")), "click on a stat row");
Check(c.SelectStat(1) && Until(() => c.Stat().Lines is [("Second", "tab", null)]), "other stat tab");

ByondEvent? Query(EventKind k, string name) { Until(() => events.Any(e => e.Kind == k && e.Name == name)); return events.Find(e => e.Kind == k && e.Name == name); }
Check(c.Command("query", out _) == CommandState.Sent && Query(EventKind.Winexists, "chat") is { } x1 && c.AnswerWinget(x1.Id, "BROWSER")
    && Query(EventKind.Winexists, "absent") is { } x2 && c.AnswerWinget(x2.Id, "") && Until(() => Said("EXISTS BROWSER  end")), "winexists");
Check(Query(EventKind.Winget, "chat") is { Value: "size" } x3 && c.AnswerWinget(x3.Id, "3x4") && Until(() => Said("GET 3x4")), "winget");
Check(Query(EventKind.Output, "chat:output") is { Value: "a&b" } && !Said("a&b"), "output to a page's function is not chat");

ByondEvent? Asked(EventKind k, string title) { Until(() => events.Any(e => e.Kind == k && e.Title.StartsWith(title, StringComparison.OrdinalIgnoreCase))); return events.Find(e => e.Kind == k && e.Title.StartsWith(title, StringComparison.OrdinalIgnoreCase)); }
Check(c.Command("ask", out _) == CommandState.Sent && Asked(EventKind.Alert, "Question") is { Text: "Which one?" } q1 && q1.Choices.SequenceEqual(["Red", "Blue"])
    && c.Answer(true, q1.Id, "Blue") && Until(() => Said("ALERT Blue")), "alert");
Check(Asked(EventKind.Input, "Name") is { Value: "nobody" } q2 && c.Answer(false, q2.Id, "J\u00f6 \"X\"") && Until(() => Said("TEXT J\u00f6 \"X\"")), "text input");
Check(Asked(EventKind.Input, "Count") is { } q3 && c.Answer(false, q3.Id, "41") && Until(() => Said("NUM 42")), "number input");
Check(Asked(EventKind.Input, "Pick") is { IsList: true } q4 && q4.Choices.Any(x => x.Contains("crate")) && c.Answer(false, q4.Id, q4.Choices.First(x => x.Contains("crate")))
    && Until(() => Said("PICK /obj/crate")), "pick an object from a list");
Check(Asked(EventKind.Input, "Cancel") is { } q5 && c.Answer(false, q5.Id, null) && Until(() => Said("NONE 1")), "cancelled input");
byte[] note1 = "from the player"u8.ToArray(), big = new byte[1_300_000];
Random.Shared.NextBytes(big);
Check(c.RunVerb("attach", new("big"), new("big.bin", big), default) == CommandState.Sent && Until(() => Said("ATTACH big big.bin 1300000 1")), "a file among a verb's arguments, in three packets");
Check(c.RunVerb("attach icon", new Argument("face.png", c.Resource(icon)!)) == CommandState.Sent && Until(() => Said("ICON test.dmi 1")), "an icon the world has already, under its own name");
Check(c.RunVerb("attach", new("x"), new("deny.txt", note1), default) == CommandState.Sent, "a file the world refuses");
Check(c.RunVerb("shout", new Argument("a.txt", note1)) == CommandState.Refused, "a file is no text");
Check(c.Command("ask-file", out _) == CommandState.Sent && Asked(EventKind.Input, "File") is { Types: 0x10 } q6 && c.AnswerFile(q6.Id, "note.txt", note1) && Until(() => Said("FILE note.txt from the player")), "a file for a question");
events.Clear();
Check(c.Command("ask-file", out _) == CommandState.Sent && Asked(EventKind.Input, "File") is { } q7 && c.AnswerFile(q7.Id, "deny.txt", "refused"u8.ToArray()) && Until(() => Said("FILE  none")), "a refused file for a question");
events.Clear(); chat.Clear();
Check(c.Command("ask-file", out _) == CommandState.Sent && Asked(EventKind.Input, "File") is { } q8 && !c.Answer(false, q8.Id, null) && c.AnswerFile(q8.Id, "", null) && Until(() => Said("FILE  none")), "no file, where the world asks for one");
Check(c.Command("ask-no-file", out _) == CommandState.Sent && Asked(EventKind.Input, "Icon") is { } q9 && c.Answer(false, q9.Id, null) && Until(() => Said("NOFILE 1")), "a cancelled question for a file");
events.Clear();
Check(c.RunVerb("poke") == CommandState.Sent && Asked(EventKind.Input, "Poke obj") is { IsList: true } v1 && v1.Choices.Contains("crate") && !v1.Choices.Contains("far") && !Said("POKE") && c.Answer(false, v1.Id, "crate") && Until(() => Said("POKE /obj/crate")), $"an object picked from those in view: {string.Join(", ", events.LastOrDefault(e => e.Kind == EventKind.Input)?.Choices ?? [])}");
events.Clear(); chat.Clear();
Check(c.VerbOnAtom(c.Verbs()!.First(v => v.Name == "label").Id, crate.Key) == CommandState.Sent && Asked(EventKind.Input, "Label") is { IsList: false } v2 && c.Answer(false, v2.Id, "mine") && Until(() => Said("LABEL /obj/crate mine")), "a right-click verb asks for its second argument");
events.Clear();
Check(c.RunVerb("choose") == CommandState.Sent && Asked(EventKind.Input, "Choose") is { IsList: true, Choices: ["two words", "it's", "third", "7", "'quoted", "Sol Common", "/datum/plain", "/obj/crate", "/list"] } v3 && c.Answer(false, v3.Id, "'quoted") && Until(() => events.Any(e => e.Title.EndsWith("number"))) && c.Answer(false, events.Last(e => e.Kind == EventKind.Input).Id, "4") && Until(() => Said("CHOSE 'quoted 5")), $"a choice from the world's own list, then a number: {string.Join(" / ", events.Select(e => $"{e.Title} [{string.Join(", ", e.Choices)}]"))}");
events.Clear();
Check(c.RunVerb("choose") == CommandState.Sent && Asked(EventKind.Input, "Choose") is { } v5 && c.Answer(false, v5.Id, "Sol Common") && Until(() => events.Any(e => e.Title.EndsWith("number"))) && c.Answer(false, events.Last(e => e.Kind == EventKind.Input).Id, "1") && Until(() => Said("TONGUE 12")), "a datum from it");
events.Clear(); chat.Clear();
Check(c.RunVerb("poke") == CommandState.Sent && Asked(EventKind.Input, "Poke obj") is { } v4 && c.Answer(false, v4.Id, null) && !c.Answer(false, v4.Id, "crate"), "a closed question drops the verb");
Check(!Said("ATTACH x") && !Said("POKE"), "the refused file's verb did not run");
Check(c.Command("nonsense", out var e) == CommandState.Refused && e.Length > 0, $"bad command refused: {e.Split('\n')[0]}");
Check(c.Command("shout", out _) == CommandState.NeedsDialog, "missing argument wants a dialog");
Check(c.Command("shout \"h\u00e9llo\"", out _) == CommandState.Sent && Until(() => Said("SHOUT h\u00e9llo")), "verb with text argument");
Check(c.Command("noise", out _) == CommandState.Sent && Until(() => effects.Any(f => f is { Kind: EffectKind.SoundStop, Channel: 6 })
    && effects.Count(f => f.Kind == EffectKind.Sound) == 4), "sounds arrived");
ByondEffect? On(int channel) => effects.Find(f => f.Kind == EffectKind.Sound && f.Channel == channel);
Check(On(5) is { Repeat: 1, Pan: 0, Frequency: 0, Update: false } s5 && Math.Abs(s5.Volume - 0.5) < 0.01, $"sound {On(5)}");
Check(On(7) is { Frequency: 16000, Pan: -1 } s7 && Math.Abs(s7.Volume - 0.5) < 0.01, "a sound 4 tiles to the left, falling off from 2");
Check(effects.Any(f => f is { Update: true, Channel: 5 } && Math.Abs(f.Volume - 0.2) < 0.01), "a sound turned down");
var beep = On(5) is { } b5 ? c.Resource(b5.Resource) : null;
Check(beep != null && ByondClient.MakeSound(beep, 0, 0) is { Wav: true, Seconds: 0.5 }, "sound file, half a second");
if (beep != null && ByondClient.MakeSound(beep, 16000, -1) is { } bent) {
    short Peak(int side) { short p = 0; for (int i = 44 + side * 2; i + 1 < bent.Data.Length; i += 4) p = Math.Max(p, BitConverter.ToInt16(bent.Data, i)); return p; }
    Check(bent.Seconds == 0.25 && BitConverter.ToInt32(bent.Data, 24) == 16000 && Peak(0) > 20000 && Peak(1) == 0, $"twice as fast, on the left only ({Peak(0)}, {Peak(1)})");
} else Check(false, "sound with pitch and pan");
Check(ByondClient.MakeSound([1, 2, 3], 0, 0) == null, "what is no sound is refused");
uint dancer = atoms.First(a => Name(a.Value.Appid) == "dancer").Key;
Check(c.Command("dance", out _) == CommandState.Sent && Until(() => effects.Any(f => f.Kind == EffectKind.Animate)), "animation arrived");
Check(effects.Find(f => f.Kind == EffectKind.Flick) is { IconState: "floor" } fl1 && fl1.Key == dancer && fl1.Resource == icon, "flick");
unsafe {
    int X(uint appid) => c.TryGetAppearance(appid, out var a) ? a.PixelX : -1;
    var an = effects.FirstOrDefault(f => f.Kind == EffectKind.Animate);
    Check(an is { Replaces: true, Steps: [{ Ms: 10000, Loop: < 1, Easing: 65 } s1, { Ms: 500, Easing: 0 } s2] } && an.Key == dancer
        && (X(s1.From), X(s1.To), X(s2.To)) == (10, 110, 10) && atoms[dancer].PixelX == 10,
        $"two steps, with the own offset of {atoms[dancer].PixelX} in them: {string.Join(" / ", (an?.Steps ?? []).Select(s => $"{X(s.From)}->{X(s.To)} {s.Ms} ms loop {s.Loop} easing {s.Easing}"))}");
}
uint Key(string name) => atoms.Values.FirstOrDefault(a => Name(a.Appid) == name).Key;
Native.Image Image(string name) => images.Values.FirstOrDefault(i => Name(i.Appid) == name);
string Members(Holder h) => string.Join(' ', (held.GetValueOrDefault(h) ?? []).Select(m => Name(atoms.GetValueOrDefault(m.Key).Appid)));
Check(images.Count == 3 && Image("note").Key == Key("board") && Image("disguise").Key == Key("mask") && Image("mark") is { X: 6, Y: 8, Z: 1 }, $"{images.Count} images");
unsafe {
    Check(c.TryGetAppearance(Image("disguise").Appid, out var ov) && ov.IsOverride == 1 && c.TryGetAppearance(Image("note").Appid, out var no) && no.IsOverride == 0, "one replaces its target");
}
Check(Members(Holder.Atom(Key("board"))) == "badge" && Members(Holder.Atom(Key("hud"))) == "button", $"vis_contents of {string.Join(", ", held.Keys.Select(h => $"{(h.Kind == HolderKind.Turf ? "a turf" : Name(atoms.GetValueOrDefault(h.Key).Appid))}: {Members(h)}"))}");
Check(Members(Holder.Atom(Key("badge"))) == "button", "the server sends what an object in vis_contents holds");
Check(Members(Holder.Turf(6, 9, 1)) == "badge", "the server sends the vis_contents a turf had before the player came");
uint pressed = atoms.FirstOrDefault(a => Name(a.Value.Appid) == "button" && held.GetValueOrDefault(Holder.Atom(Key("hud")))?.Contains(Holder.Atom(a.Key)) == true).Key;
c.Mouse(MouseDo.Press | MouseDo.Release | MouseDo.Click, ByondClient.Atom(pressed, 0, 0), mouse);
Check(Until(() => Said("PRESSED"), 2), "the server takes a click on what a HUD object holds");
uint note = Image("note").Id;
Check(c.Command("wave", out _) == CommandState.Sent && Until(() => images.Count == 1 && !held.ContainsKey(Holder.Turf(6, 9, 1)) && effects.Any(f => f.Kind == EffectKind.AnimateImage)), $"{images.Count} image and {held.Count} holders left");
Check(effects.Find(f => f.Kind == EffectKind.AnimateImage) is { Steps: [{ Ms: 10000 }] } wave && wave.Key == note, "an image animates");
const string awkward = "say \"hi\" back\\slash";
Check(c.RunVerb("say it", new Argument(awkward)) == CommandState.Sent && Until(() => Said("SAID ")), "verb with an entered argument");
Check(Said($"SAID {awkward}"), "quotes and backslashes in a verb's text arrive as typed");
Check(Until(() => !atoms.TryGetValue(crate.Key, out var gone) || gone.X == 0), $"deleted crate off the map (now: {(atoms.TryGetValue(crate.Key, out var g) ? $"at {g.X},{g.Y} appid {g.Appid}" : "gone")})");
Check(c.DrainTiles().Count == 0 && c.DrainAtoms().Count == 0 && c.DrainScreen().Count == 0 && c.DrainImages().Count == 0 && c.DrainVis().Count == 0, "nothing changed, nothing drained");
Check(state == RunState.Running, "still connected");
if (args.Length > 3) {  // a within that shares the secret believes who a player is
    static bool Arrives(ByondClient j) {
        for (int i = 0; i < 100 && j.World.Self == 0; i++)
            if (j.Run(50) != RunState.Running) return false;
        return true;
    }
    ByondClient? Join(Link link, string dir, out string why, string? secret = null) {
        try {
            why = "";
            var j = new ByondClient(secret == null ? game : game with { Secret = secret }, $"{args[2]}-{dir}", args[2] + "/rsc", link);
            if (Arrives(j)) return j;
            why = j.EndReason; j.Dispose(); return null;
        } catch (InvalidOperationException e) { why = e.Message; return null; }
    }
    string Me(ByondClient? j) {
        if (j == null) return "nobody";
        while (j.NextChat() != null) { }
        j.Command("whoami", out _);
        for (int i = 0; i < 100; i++) {
            if (j.Run(20) != RunState.Running) return $"gone: {j.EndReason}";
            while (j.NextChat() is { } line) if (line.StartsWith("ME ")) return line.Trim();
        }
        return "no answer";
    }
    var bob = Join(new("Bob_x-2@ss14", "203.0.113.7", 12345), "bob", out _);
    Check(Me(bob) == "ME Bob_x-2@ss14 bobx2@ss14 203.0.113.7 12345 seeker 516", $"a player by name: {Me(bob)}");
    var six = Join(new("Six@ss14", "2001:DB8:0::7", 4294967295), "six", out _);
    Check(Me(six) == "ME Six@ss14 six@ss14 2001:db8::7 4294967295 seeker 516", $"over IPv6: {Me(six)}");
    var none = Join(new("None@ss14", "::ffff:198.51.100.4", 0), "none", out _);
    Check(Me(none) == "ME None@ss14 none@ss14 198.51.100.4  seeker 516", $"without a computer id: {Me(none)}");
    var guest = Join(new(null, "198.51.100.9", 77), "guest", out _);
    Check(System.Text.RegularExpressions.Regex.IsMatch(Me(guest), @"^ME Guest-(\d+) guest\1 198\.51\.100\.9 \d+ seeker 516$"), $"a guest: {Me(guest)}");
    Check(Me(c).StartsWith("ME ") || c.Command("whoami", out _) == CommandState.Sent && Until(() => Said("ME Guest-")), "a guest without the link is still one");
    var again = Join(new("Bob_x-2@ss14", "203.0.113.8", 12345), "bob2", out _);
    Check(Me(again).StartsWith("ME Bob_x-2@ss14 bobx2@ss14 203.0.113.8") && Me(bob) is var end && end.StartsWith("gone: another connection"), $"the same player again; the first: {Me(bob)}");
    foreach (var (key, address) in new[] { ("Bob", "203.0.113.7"), ("Guest-5", "203.0.113.7"), ("@ss14", "203.0.113.7"), ("a@b@c", "203.0.113.7"), ("a b@ss14", "203.0.113.7"), ("<b>@ss14", "203.0.113.7"), ("Bob@ss14", "nowhere") })
        Check(Join(new(key, address, 1), "odd", out var no) == null && no != "", $"{key} from {address} is refused: {no}");
    Check(Join(new("Bob@ss14", "203.0.113.7", 1), "wrong", out var bad, new string('x', 40)) == null && bad.Contains("does not accept"), $"another secret: {bad}");
    six!.Command("afresh", out _);
    for (int i = 0; i < 200 && six.Run(20) == RunState.Running; i++) { }
    Check(six.Relogin() && Arrives(six) && Me(six) == "ME Six@ss14 six@ss14 2001:db8::7 4294967295 seeker 516", $"after a reboot: {Me(six)}");
}
Console.WriteLine(failed == 0 ? "PASS" : $"{failed} FAILED");
return failed == 0 ? 0 : 1;
