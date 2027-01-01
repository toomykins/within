using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.RegularExpressions;
using System.Web;

namespace OpenDreamBridge;

public static partial class Skin {
    /// <summary>What a skin does when a browser is given a page, and when that is taken away.</summary>
    public sealed class BrowserCommands { public string? OnShow, OnHide; public bool Shown; }

    /// <param name="browsers">The browsers with an on-show or on-hide, each by its id and by its window's. OpenDream's client
    /// runs on-show at once for every browser, open or not, so the bridge runs these.</param>
    public static string Adapt(string dmf, Dictionary<string, BrowserCommands> browsers) {
        browsers.Clear();
        var window = "";
        var element = "";
        var browser = false;
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var lines = dmf.Split('\n');
        for (var i = 0; i < lines.Length; i++) {
            if (Block().Match(lines[i]) is { Success: true } block) {
                seen.Clear();
                window = block.Groups[1].Value;
            } else if (Element().Match(lines[i]) is { Success: true } m) {
                var id = m.Groups[2].Value;
                for (var n = 2; !seen.Add(id); n++)
                    id = $"{m.Groups[2].Value}_{n}";
                lines[i] = $"{m.Groups[1].Value}\"{id}\"{m.Groups[3].Value}";
                element = id;
                browser = false;
            } else if (BrowserType().IsMatch(lines[i])) {
                browser = true;
            } else if (Command().Match(lines[i]) is { Success: true } command) {
                var winset = Winset(Escape().Replace(command.Groups[3].Value, "$1"), false);
                var when = command.Groups[2].Value;
                if (!browser || when is not ("on-show" or "on-hide")) {
                    lines[i] = $"{command.Groups[1].Value}\".winset \\\"{winset.Replace("\\", "\\\\").Replace("\"", "\\\"")}\\\"\"";
                    continue;
                }
                if (!browsers.TryGetValue(element, out var commands))
                    browsers[element] = browsers[$"{window}.{element}"] = browsers[window] = commands = new();
                if (when == "on-show")
                    commands.OnShow = winset;
                else
                    commands.OnHide = winset;
                lines[i] = "";
            }
        }
        return Notes + string.Join('\n', lines); // First, as the client runs an on-show while it still makes the windows
    }

    // OpenDream's client has no "!=", does both sides of "this ? that : other", and does one thing of several with spaces
    // between them. What a condition came to is therefore noted in labels nobody sees, and each side asks one of them.
    private const string NotesWindow = "bridge_notes";
    private const int MostNotes = 4;
    private static readonly string Notes = $"window \"{NotesWindow}\"\n\telem \"{NotesWindow}\"\n\t\ttype = MAIN\n\t\tpos = 0,0\n\t\tsize = 9x9\n\t\tis-pane = true\n"
        + string.Concat(Enumerable.Range(0, MostNotes * 2).Select(i => $"\telem \"bridge_note{i}\"\n\t\ttype = LABEL\n\t\tpos = 0,{i}\n\t\tsize = 1x1\n\t\ttext = \"0\"\n"));

    /// <summary>A winset that names its elements, as that client does it right.</summary>
    /// <param name="encoded">Whether its values are URL-encoded, as from a server.</param>
    public static string Winset(string winset, bool encoded) {
        var made = new List<(string Key, string Value)>();
        void Set(string key, string value) { // That client does nothing for a key that is there twice
            made.RemoveAll(m => m.Key == key);
            made.Add((key, value));
        }
        var noted = new List<string>();
        foreach (var part in Parts(Apart().Replace(winset, m => m.Value == "\"\"" ? ";" : $"{m.Value};"), ";&")) {
            var at = Outside(part, "?");
            if (at < 0) {
                foreach (var (key, _, value) in Statements(part, encoded))
                    Set(key, value);
                continue;
            }
            if (Statements(part[..at], encoded).FirstOrDefault() is not { Key: { } asked } condition)
                continue;
            var sides = Sides(part[(at + 1)..]);
            string Side(string side) => string.Join(' ', Statements(side, encoded).Select(s => $"{s.Key}={s.Value}"));
            if (condition.Value == "false")
                condition = (asked, !condition.Not, "true");
            var (yes, no) = condition.Not ? (sides.No, sides.Yes) : sides;
            // The same question again has the same answer, and could not be put twice anyway
            var question = $"{asked}={condition.Value}";
            var note = noted.IndexOf(question);
            if (note < 0) {
                if ((note = noted.Count) == MostNotes)
                    continue;
                noted.Add(question);
                Set($"bridge_note{note * 2}.text", "0");
                Set($"bridge_note{note * 2 + 1}.text", "0");
                Set(asked, $"{condition.Value}?bridge_note{note * 2}.text=1 bridge_note{note * 2 + 1}.text=1");
            }
            foreach (var (label, answer, side) in new[] { (note * 2, 1, Side(yes)), (note * 2 + 1, 0, Side(no)) }) {
                if (side == "")
                    continue;
                var key = $"{NotesWindow}.bridge_note{label}.text";
                Set(key, made.Find(m => m.Key == key).Value is { } before ? $"{before} {side}" : $"{answer}?{side}");
            }
        }
        return string.Join(';', made.Select(m => $"{m.Key}={m.Value.Replace("%", "%25").Replace(";", "%3b").Replace("&", "%26").Replace("+", "%2b")}"));
    }

    private static IEnumerable<(string Key, bool Not, string Value)> Statements(string text, bool encoded) =>
        Statement().Matches(text).Select(m => {
            var value = m.Groups[3].Value is "\"" ? "\"\"" : m.Groups[3].Value; // not closed
            return (m.Groups[1].Value, m.Groups[2].Value == "!=", encoded ? HttpUtility.UrlDecode(value) : value);
        });

    // The colon between the two, not that of an element such as ":map"
    private static (string Yes, string No) Sides(string text) {
        for (var at = 0; (at = Outside(text, ":", at)) >= 0; at++)
            if (at > 0 && !char.IsWhiteSpace(text[at - 1]) || at + 1 == text.Length || char.IsWhiteSpace(text[at + 1]))
                return (text[..at], text[(at + 1)..]);
        return (text, "");
    }

    private static IEnumerable<string> Parts(string text, string separators) {
        for (int from = 0, at; ; from = at + 1) {
            at = Outside(text, separators, from);
            yield return at < 0 ? text[from..] : text[from..at];
            if (at < 0)
                yield break;
        }
    }

    // Where one of these is outside quotes, or -1
    private static int Outside(string text, string any, int from = 0) {
        for (var quoted = false; from < text.Length; from++) {
            if (quoted && text[from] == '\\')
                from++;
            else if (text[from] == '"')
                quoted = !quoted;
            else if (!quoted && any.Contains(text[from]))
                return from;
        }
        return -1;
    }

    /// <summary>A winset of one element.</summary>
    public static string ElementWinset(string parameters) => string.Join(';', Parts(parameters, ";&").Select(part => {
        var at = part.IndexOf('=');
        if (at < 0)
            return part;
        var key = part[..at].Trim();
        var value = HttpUtility.UrlDecode(part[(at + 1)..]);
        if (key == "type")
            value = value.ToUpperInvariant();
        else if (value.Length >= 2 && value[0] == '"' && value[^1] == '"')
            value = Escape().Replace(value[1..^1], "$1");
        else
            return part;
        return $"{key}={HttpUtility.UrlEncode(value)}";
    }));

    public static HashSet<string> Names(string dmf) => Named().Matches(dmf).Select(m => m.Groups[1].Value).ToHashSet();

    [GeneratedRegex("^\\s*(?:elem|window)\\s+\"([^\"]*)\"", RegexOptions.Multiline)] private static partial Regex Named();
    [GeneratedRegex("^(?:macro|menu|window)\\s+\"?([^\"\\s]*)", RegexOptions.IgnoreCase)] private static partial Regex Block();
    [GeneratedRegex("^(\\s+elem\\s+)\"([^\"]*)\"(.*)$")] private static partial Regex Element();
    [GeneratedRegex("^\\s+type\\s*=\\s*BROWSER\\s*$", RegexOptions.IgnoreCase)] private static partial Regex BrowserType();
    [GeneratedRegex("""^(\s+([\w-]+)\s*=\s*)"\.winset\s*\\"(.*)\\""\s*$""")] private static partial Regex Command();
    // Skins write "" between two winsets where one would expect a semicolon
    [GeneratedRegex("(=\\s*)?\"\"(?=[\\w:])")] private static partial Regex Apart();
    // A value goes on until the next "name=", as one may have spaces
    [GeneratedRegex("""([^\s=!?;&"]+)\s*(!?=)\s*("(?:[^"\\]|\\.)*"|(?:(?!\s+[^\s=!"]+\s*!?=|\s*$).)*)""", RegexOptions.Singleline)] private static partial Regex Statement();
    [GeneratedRegex("""\\(["\\])""")] private static partial Regex Escape();
}
