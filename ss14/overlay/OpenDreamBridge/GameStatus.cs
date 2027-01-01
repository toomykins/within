using System;
using System.Buffers.Binary;
using System.Globalization;
using System.IO;
using System.Net.Sockets;
using System.Text;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;

namespace OpenDreamBridge;

/// <summary>What the launcher and the hub are told of the game, asked of the game itself when they want to know.</summary>
public sealed class GameStatus(Func<ByondServer> game) {
    private static readonly TimeSpan Age = TimeSpan.FromSeconds(5), Patience = TimeSpan.FromSeconds(2);
    private readonly Lock _asking = new();
    private sealed record Answer(bool Up, int? Players, string? Map, int? Round, int? Level, DateTime? Began);
    private volatile Answer _last = new(false, null, null, null, null, null);
    private long _at = long.MinValue;

    /// <summary>The players the bridge has in the game now.</summary>
    public volatile int Playing;

    /// <summary>world.name, or what goes for it until it is known.</summary>
    public volatile string Name = "Space Station 13";

    /// <summary>Fills in the answer to /status. Not on the game thread: the game may take a while.</summary>
    public void Fill(JsonNode status, int most) {
        if (_asking.TryEnter()) // the others take the last answer
            try {
                if (Environment.TickCount64 - Age.TotalMilliseconds > _at) {
                    _last = Ask();
                    _at = Environment.TickCount64;
                }
            } finally {
                _asking.Exit();
            }
        if (status["name"]?.GetValue<string>() is null or "" or "MyServer") // game.hostname, as Robust's own settings file has it
            status["name"] = Name;
        var last = _last;
        status["players"] = last.Up ? last.Players ?? Playing : 0;
        status["soft_max_players"] = most;
        if (last.Map != null)
            status["map"] = last.Map;
        if (last.Round != null)
            status["round_id"] = last.Round;
        if (last.Level != null)
            status["run_level"] = last.Level;
        if (last.Began is { } began)
            status["round_start_time"] = began.ToString("o", CultureInfo.InvariantCulture);
    }

    private Answer Ask() {
        string? text;
        try {
            using var limit = new CancellationTokenSource(Patience);
            text = Topic("?status", limit.Token).GetAwaiter().GetResult();
        } catch (OperationCanceledException) { // it is busy: what it said last goes on
            return _last;
        } catch (Exception e) when (e is SocketException or IOException) {
            return new Answer(false, null, null, null, null, null);
        }
        // SS13 games answer with players=3&map_name=...; others with anything
        int? players = null, round = null, level = null, seconds = null;
        string? map = null;
        foreach (var part in (text ?? "").Split('&')) {
            var (name, value) = part.IndexOf('=') is >= 0 and var at ? (part[..at], Uri.UnescapeDataString(part[(at + 1)..].Replace('+', ' '))) : ("", "");
            int? number = int.TryParse(value, NumberStyles.None, CultureInfo.InvariantCulture, out var n) ? n : null;
            switch (name) {
                case "players": players = number ?? players; break;
                case "round_id": round = number; break;
                case "map_name": map = Plain(value) is { Length: > 0 } m ? m : null; break;
                case "round_duration": seconds = number; break;
                // The ticker's: starting, lobby, setting up, playing, finished. The launcher's: lobby, in a round, after it
                case "gamestate": level = number switch { <= 2 => 0, 3 => 1, 4 => 2, _ => null }; break;
            }
        }
        return new Answer(true, players, map, round, level, level == 1 && seconds != null ? DateTime.UtcNow.AddSeconds(-seconds.Value) : null);
    }

    // world.Topic(): a frame of type 0x83 on a connection of its own, and one back
    private async Task<string?> Topic(string query, CancellationToken limit) {
        using var c = new TcpClient();
        var at = game();
        await c.ConnectAsync(at.Host, at.Port, limit);
        var s = c.GetStream();
        var body = Encoding.UTF8.GetBytes($"\0\0\0\0\0{query}\0");
        await s.WriteAsync((byte[])[0, 0x83, 0, (byte)body.Length, .. body], limit);
        var head = new byte[4];
        await s.ReadExactlyAsync(head, limit);
        if (BinaryPrimitives.ReadUInt16BigEndian(head) != 0x83)
            throw new IOException("not an answer");
        var reply = new byte[BinaryPrimitives.ReadUInt16BigEndian(head.AsSpan(2))];
        await s.ReadExactlyAsync(reply, limit);
        return reply is [6, .., 0] ? Encoding.UTF8.GetString(reply.AsSpan(1..^1)) : null;
    }

    /// <summary>A line without markup, control characters or more length than a list has room for.</summary>
    public static string Plain(string text) {
        text = Regex.Replace(Regex.Replace(text, "<[^>]*>", ""), @"[\p{C}\s]+", " ").Trim();
        return text.Length <= 100 ? text : text[..100].TrimEnd();
    }
}
