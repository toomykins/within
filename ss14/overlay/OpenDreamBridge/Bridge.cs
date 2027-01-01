using System.Threading.Tasks;
using System.Linq;
using System;
using System.Collections.Generic;
using System.IO;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Threading;
using OpenDreamShared.Network.Messages;
using Robust.Server;
using Robust.Server.Player;
using Robust.Server.ServerStatus;
using Robust.Shared;
using Robust.Shared.Asynchronous;
using Robust.Shared.Configuration;
using Robust.Shared.ContentPack;
using Robust.Shared.Enums;
using Robust.Shared.GameObjects;
using Robust.Shared.IoC;
using Robust.Shared.Log;
using Robust.Shared.Network;
using Robust.Shared.Player;
using Robust.Shared.Prototypes;
using Robust.Shared.Timing;
using Robust.Shared.Utility;

namespace OpenDreamBridge;

[CVarDefs]
public sealed class BridgeCVars {
    public static readonly CVarDef<string> Host = CVarDef.Create("bridge.host", "127.0.0.1", CVar.SERVERONLY);
    public static readonly CVarDef<int> Port = CVarDef.Create("bridge.port", 0, CVar.SERVERONLY);
    /// <summary>A file with the secret that `within -bridge-secret` has too, for the players' own names and addresses. Or it is
    /// in the variable WITHIN_BRIDGE_SECRET. Without one every player is a guest from this machine.</summary>
    public static readonly CVarDef<string> SecretFile = CVarDef.Create("bridge.secret_file", "", CVar.SERVERONLY);
    /// <summary>Set by `within_d -ss14`, which starts this program: the descriptor of a socket to its keeper, from whom the
    /// secret comes then.</summary>
    public static readonly CVarDef<int> Keeper = CVarDef.Create("bridge.keeper", -1, CVar.SERVERONLY);
    /// <summary>Whether anyone new is let in. While it is off the hub is not told of the server either. Those who are in stay.
    /// It may be changed at any time: `cvar bridge.open false`.</summary>
    public static readonly CVarDef<bool> Open = CVarDef.Create("bridge.open", true, CVar.SERVERONLY);
    public static readonly CVarDef<string> StateDir = CVarDef.Create("bridge.state_dir", "bridge-players", CVar.SERVERONLY);
}

public sealed partial class EntryPoint : GameServer, IBridgePlayers {
    [Dependency] private IServerNetManager _net = default!;
    [Dependency] private IPlayerManager _sessions = default!;
    [Dependency] private IConfigurationManager _cfg = default!;
    [Dependency] private IPrototypeManager _proto = default!;
    [Dependency] private IGameTiming _timing = default!;
    [Dependency] private IBaseServer _server = default!;
    [Dependency] private ITaskManager _tasks = default!;
    private readonly Dictionary<ICommonSession, Player> _players = new();
    private TimeSpan _nextTrim;
    private Identities? _identities;
    private volatile ByondServer _game = new("", 0, null);
    private GameStatus? _status;
    private string? _hubs; // hub.hub_urls, kept while bridge.open is off
    private bool _closed; // the settings are wrong, so nobody gets in
    private PosixSignalRegistration? _term;
    private bool _signalled;
    private Keeper? _keeper;

    public Player? Find(ICommonSession session) => _players.GetValueOrDefault(session);
    private Player? Find(INetChannel channel) => _sessions.TryGetSessionByChannel(channel, out var s) ? Find(s) : null;

    public override void Init() {
        var f = IoCManager.Resolve<IComponentFactory>();
        f.DoAutoRegistrations();
        IoCManager.RegisterInstance<IBridgePlayers>(this);
        IoCManager.BuildGraph();
        IoCManager.InjectDependencies(this);
        f.GenerateNetIds();
        _cfg.OverrideDefault(CVars.NetLogLateMsg, false);
        _cfg.OverrideDefault(CVars.GameAutoPauseEmpty, false);
        _cfg.OverrideDefault(CVars.LogRuntimeLog, false); // a file beside the program at each end; the console has the same
        _cfg.OverrideDefault(CVars.NetPVSEntityBudget, 1000);
        _cfg.OverrideDefault(CVars.NetPVSEntityEnterBudget, 2000);
        _cfg.SetCVar(CVars.GridSplitting, false);
        _cfg.SetCVar(CVars.GameDeleteEmptyGrids, false); // a player's is empty between two worlds
        _proto.LoadDirectory(new ResPath("/Resources/Prototypes"));

        // What the SS14 launcher downloads and starts. A Content.Client.zip next to the program goes before this.
        IoCManager.Resolve<IStatusHost>().SetMagicAczProvider(new DefaultMagicAczProvider(
            new DefaultMagicAczInfo("Content.Client", ["OpenDreamClient", "OpenDreamShared"]), IoCManager.Instance!));

        // The client checks that the server knows every message it does, so all are registered, used or not
        _net.RegisterNetMessage<MsgUpdateStatPanels>();
        _net.RegisterNetMessage<MsgSelectStatPanel>(m => Find(m.MsgChannel)?.SelectStat(m.StatPanel));
        _net.RegisterNetMessage<MsgOutput>();
        _net.RegisterNetMessage<MsgAlert>();
        _net.RegisterNetMessage<MsgPrompt>();
        _net.RegisterNetMessage<MsgPromptList>();
        _net.RegisterNetMessage<MsgPromptResponse>(m => Find(m.MsgChannel)?.Answer(m));
        _net.RegisterNetMessage<MsgSoundQuery>();
        _net.RegisterNetMessage<MsgSoundQueryResponse>(_ => { });
        _net.RegisterNetMessage<MsgBrowseResource>();
        _net.RegisterNetMessage<MsgBrowseResourceRequest>(m => Find(m.MsgChannel)?.RequestPageFile(m.Filename));
        _net.RegisterNetMessage<MsgBrowseResourceResponse>();
        _net.RegisterNetMessage<MsgBrowse>();
        _net.RegisterNetMessage<MsgLookupResource>(_ => { });
        _net.RegisterNetMessage<MsgLookupResourceResponse>();
        _net.RegisterNetMessage<MsgTopic>(m => Find(m.MsgChannel)?.Topic(m.Query));
        _net.RegisterNetMessage<MsgWinSet>();
        _net.RegisterNetMessage<MsgWinClone>();
        _net.RegisterNetMessage<MsgWinExists>();
        _net.RegisterNetMessage<MsgWinGet>();
        _net.RegisterNetMessage<MsgLink>();
        _net.RegisterNetMessage<MsgFtp>();
        _net.RegisterNetMessage<MsgSound>();
        _net.RegisterNetMessage<MsgUpdateClientInfo>();
        _net.RegisterNetMessage<MsgAllAppearances>();
        _net.RegisterNetMessage<MsgNotifyResourceUpdate>();
        _net.RegisterNetMessage<MsgResource>();
        _net.RegisterNetMessage<MsgRequestResource>(m => Find(m.MsgChannel)?.RequestResource(m.ResourceId));
#if VGSTATION
        _net.RegisterNetMessage<MsgRequestUpload>();
        _net.RegisterNetMessage<MsgUpload>(m => Find(m.MsgChannel)?.Uploaded(m.UploadId, m.Data));
        _net.RegisterNetMessage<MsgLookupIcon3D>(m => m.MsgChannel.SendMessage(new MsgLookupIcon3DResponse { ResourceId = m.ResourceId }));
        _net.RegisterNetMessage<MsgLookupIcon3DResponse>();
        _net.RegisterNetMessage<MsgMeasureText>();
        _net.RegisterNetMessage<MsgMeasureTextResponse>(_ => { });
        _net.RegisterNetMessage<MsgView3DRules>();
        _net.RegisterNetMessage<MsgReloadView3DRules>(_ => { });
        _net.RegisterNetMessage<MsgRequestSkin>(_ => { }); // It asks only for one of several, and no world has those
#endif
        _net.RegisterNetMessage<MsgLoadInterface>();
        _net.RegisterNetMessage<MsgAckLoadInterface>(m => {
            if (_sessions.TryGetSessionByChannel(m.MsgChannel, out var s) && s.Status == SessionStatus.Connected)
                _sessions.JoinGame(s);
        });
        _sessions.PlayerStatusChanged += OnStatus;
        _net.Connecting += e => {
            if (!_cfg.GetCVar(BridgeCVars.Open))
                e.Deny("This server takes no players from Space Station 14 at the moment.");
            return Task.CompletedTask;
        };
        _cfg.OnValueChanged(BridgeCVars.Open, OnOpen, true);
        _term = PosixSignalRegistration.Create(PosixSignal.SIGTERM, OnTerm);
    }

    // As `shutdown` in the console does it, so that the players are told. .NET 10 ends the process at once on this signal, and
    // so does the second one. The engine takes Ctrl-C itself.
    private void OnTerm(PosixSignalContext signal) {
        signal.Cancel = !_signalled;
        if (_signalled)
            return;
        _signalled = true;
        End("SIGTERM");
    }

    private void End(string why) => _tasks.RunOnMainThread(() => _server.Shutdown(why));

    // A keeper that is gone cannot see to it that this ends
    private void KeeperEnds(bool there) {
        End(there ? "The game's server has ended" : "The game's server and its keeper are gone");
        if (there)
            return;
        Thread.Sleep(5000);
        Environment.FailFast("It did not end in time");
    }

    private void OnOpen(bool open) {
        if (open == (_hubs == null))
            return;
        Logger.GetSawmill("bridge").Info(open ? "Players are let in again" : "bridge.open is off: nobody new is let in");
        var hubs = _hubs ?? "";
        _hubs = open ? null : _cfg.GetCVar(CVars.HubUrls);
        _cfg.SetCVar(CVars.HubUrls, hubs);
    }

    private string States => Path.GetFullPath(_cfg.GetCVar(BridgeCVars.StateDir));
    private string NameFile => Path.Combine(States, "world-name");

    public override void PostInit() {
        var log = Logger.GetSawmill("bridge");
        var (host, port) = (_cfg.GetCVar(BridgeCVars.Host), _cfg.GetCVar(BridgeCVars.Port));
        if (port is < 1 or > 65535) {
            log.Error("bridge.port is not set, so nobody can join");
            _closed = true;
            return;
        }
        try {
            if (_cfg.GetCVar(BridgeCVars.Keeper) is >= 0 and var descriptor)
                _keeper = new Keeper(descriptor);
            _game = new ByondServer(host, (ushort)port, _keeper?.Secret ?? Identities.ReadSecret(_cfg.GetCVar(BridgeCVars.SecretFile)));
            if (_game.Secret != null)
                _identities = new Identities(States);
        } catch (Exception e) when (e is IOException or SocketException or UnauthorizedAccessException or InvalidDataException) {
            var why = $"The link to the game cannot be used, so nobody can join: {e.Message}";
            if (_cfg.GetCVar(BridgeCVars.Keeper) >= 0) { // who tries again later
                log.Fatal(why);
                Environment.Exit(1);
            }
            log.Error(why);
            _closed = true;
        }
        if (_identities != null)
            log.Info("The game is told the players' names and addresses");
        else if (!_closed)
            log.Warning("bridge.secret_file is not set: to the game every player is a guest from this machine's own address. Nothing is "
                + "saved for them, a ban by address is one of all of them, and a game that trusts its own machine trusts them. For vg, "
                + "LOCALHOST_AUTOADMIN in config.txt must be off, or each of them is a host");

        _status = new GameStatus(() => _game);
        _cfg.OverrideDefault(CVars.GameDesc, "A BYOND game, played through a bridge.");
        if (File.Exists(NameFile) && GameStatus.Plain(File.ReadAllText(NameFile)) is { Length: > 0 } name)
            _status.Name = name;
        _keeper?.Listen(s => _game = _game with { Secret = s }, (h, p) => _game = _game with { Host = h, Port = p },
            n => _tasks.RunOnMainThread(() => Rename(n)), KeeperEnds);
        IoCManager.Resolve<IStatusHost>().OnStatusRequest += s => _status.Fill(s, _cfg.GetCVar(CVars.NetMaxConnections));
    }

    // The name in the launcher is the world's own, unless game.hostname gives one. It is kept for the next start, when nobody
    // has been in the game yet.
    private void Rename(string name) {
        name = GameStatus.Plain(name);
        if (name == "" || name == _status!.Name)
            return;
        _status.Name = name;
        Directory.CreateDirectory(States);
        File.WriteAllText(NameFile, name);
    }

    public override void Shutdown() {
        _identities?.Dispose();
        _term?.Dispose();
    }

    private void OnStatus(object? _, SessionStatusEventArgs e) {
        switch (e.NewStatus) {
            case SessionStatus.Connected:
                if (_closed) {
                    e.Session.Channel.Disconnect("This bridge is not set up. Its log says why.");
                    break;
                }
                var states = States;
                var state = Path.Combine(states, e.Session.UserId.ToString());
                Link? link;
                try {
                    link = _identities?.LinkOf(e.Session);
                } catch (IOException x) { // Without its line in the list the key could go to someone else later
                    Logger.GetSawmill("bridge").Error($"{e.Session.Name}: the list of accounts cannot be written: {x.Message}");
                    e.Session.Channel.Disconnect("The bridge cannot keep the list of its players. Its log says why.");
                    break;
                }
                if (link != null)
                    Logger.GetSawmill("bridge").Info($"{e.Session.Name} ({e.Session.UserId}) is {link.Key ?? "a guest"} to the game, from {link.Address}");
                Directory.CreateDirectory(state);
                _players[e.Session] = new Player(e.Session, () => _game, state, Path.Combine(states, "rsc"), link);
                break;
            case SessionStatus.InGame:
                Find(e.Session)?.Begin();
                break;
            case SessionStatus.Disconnected:
                if (_players.Remove(e.Session, out var p))
                    p.Dispose();
                break;
        }
    }

    public override void Update(ModUpdateLevel level, FrameEventArgs args) {
        if (level != ModUpdateLevel.PreEngine)
            return;
        var all = new List<Player>(_players.Values);
        var reading = all.Select(p => p.Read()).ToArray();
        Task.WaitAll(reading, 5); // One that needs longer is left out of this tick, and the others go on
        foreach (var p in all)
            p.Update();
        var playing = all.Where(p => p.WorldName != null).ToList();
        if (_status != null)
            _status.Playing = playing.Count;
        if (playing.Count > 0 && _keeper == null) // A player heard it when they joined; the keeper hears of each change
            Rename(playing[^1].WorldName!);
        if (_timing.RealTime < _nextTrim)
            return;
        _nextTrim = _timing.RealTime + TimeSpan.FromSeconds(20);
        Task.Run(Native.fb_trim);
    }
}
