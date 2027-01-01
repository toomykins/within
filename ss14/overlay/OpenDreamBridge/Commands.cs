using System;
using System.Linq;
using Robust.Server.Player;
using Robust.Shared.Console;
using Robust.Shared.IoC;

namespace OpenDreamBridge;

/// <summary>bridge_status: one line per player.</summary>
public sealed partial class BridgeStatusCommand : IConsoleCommand {
    [Dependency] private IBridgePlayers _players = default!;
    [Dependency] private IPlayerManager _sessions = default!;
    public string Command => "bridge_status";
    public string Description => "Shows what each player's BYOND connection holds, and what it costs.";
    public string Help => Command;

    public void Execute(IConsoleShell shell, string argStr, string[] args) {
        foreach (var s in _sessions.Sessions)
            shell.WriteLine($"{s.Name}{(_players.Find(s)?.Key is { } key ? $" as {key}" : "")}: {_players.Find(s)?.Status ?? "no connection"}");
        Native.fb_memory(out var used, out var held);
        var gc = GC.GetGCMemoryInfo();
        shell.WriteLine($"memory: {Environment.WorkingSet >> 20} MB in all. C++ {used >> 20} of {held >> 20} MB, .NET {GC.GetTotalMemory(false) >> 20} of {gc.TotalCommittedBytes >> 20} MB");
    }
}

/// <summary>bridge_screen: what is on a player's HUD, or on a tile near them.</summary>
public sealed partial class BridgeScreenCommand : IConsoleCommand {
    [Dependency] private IBridgePlayers _players = default!;
    [Dependency] private IPlayerManager _sessions = default!;
    public string Command => "bridge_screen";
    public string Description => "Lists the screen objects of a player, or the looks of a tile, counted from their eye.";
    public string Help => $"{Command} <player> [<dx> <dy>]";

    public void Execute(IConsoleShell shell, string argStr, string[] args) {
        var s = args.Length is 1 or 3 ? _sessions.Sessions.FirstOrDefault(s => s.Name.EndsWith(args[0])) : null;
        if (s == null || _players.Find(s) is not { } p)
            shell.WriteError(Help);
        else if (args.Length == 1)
            foreach (var line in p.ScreenObjects())
                shell.WriteLine(line);
        else if (int.TryParse(args[1], out var dx) && int.TryParse(args[2], out var dy))
            foreach (var line in p.TileLooks(dx, dy))
                shell.WriteLine(line);
    }
}

/// <summary>bridge_send: input on a player's behalf, for testing without a window.</summary>
public sealed partial class BridgeSendCommand : IConsoleCommand {
    [Dependency] private IBridgePlayers _players = default!;
    [Dependency] private IPlayerManager _sessions = default!;
    public string Command => "bridge_send";
    public string Description => "Sends a link (?...) or a typed command as a player.";
    public string Help => $"{Command} <player> <?href | command line>";

    public void Execute(IConsoleShell shell, string argStr, string[] args) {
        var parts = argStr.Split(' ', 3);
        var s = parts.Length == 3 ? _sessions.Sessions.FirstOrDefault(s => s.Name.EndsWith(parts[1])) : null;
        if (s == null || _players.Find(s) is not { } p)
            shell.WriteError(Help);
        else if (parts[2].StartsWith('?'))
            p.Topic(parts[2]);
        else
            shell.WriteLine(p.TypeCommand(parts[2]));
    }
}
