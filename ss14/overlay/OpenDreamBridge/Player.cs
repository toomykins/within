using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Numerics;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using OpenDreamShared.Dream;
using OpenDreamShared.Network.Messages;
using OpenDreamShared.Rendering;
using Robust.Server.GameStates;
using Robust.Server.Player;
using Robust.Shared.Enums;
using Robust.Shared.GameObjects;
using Robust.Shared.IoC;
using Robust.Shared.Log;
using Robust.Shared.Map;
using Robust.Shared.Map.Components;
using Robust.Shared.Maths;
using Robust.Shared.Network;
using Robust.Shared.Player;
using Robust.Shared.Utility;
using SpaceWizards.Sodium;
using Robust.Shared.Timing;
using static OpenDreamShared.Dream.VerbSystem;
using static OpenDreamShared.Input.SharedMouseInputSystem;

namespace OpenDreamBridge;

public sealed partial class Player : IDisposable {
    private static readonly (string Name, int Dir)[] MoveVerbs = [
        (".center", 0), (".north", 1), (".south", 2), (".east", 4), (".west", 8), (".northeast", 5), (".southeast", 6),
        (".northwest", 9), (".southwest", 10)
    ];

    private readonly record struct Look(uint Appid, int Dir = 0, int X = 0, int Y = 0, int W = 0, int Z = 0) {
        public int Vis { get; init; } // of _visLists
        public uint? Override { get; init; } // the image drawn in its stead
        public bool OnScreen { get; init; } // drawn at its screen_loc, whatever its own offsets
        public bool OwnDir { get; init; }
        public Hold? Hold { get; init; } // for what is in vis_contents
    }

    private readonly record struct VerbKey(uint Id, string Name, string Category, bool Hidden, bool NoPopup, string Args, VerbAccessibility Where, int Range);

    [Dependency] private IEntityManager _ent = default!;
    [Dependency] private IPlayerManager _players = default!;
    [Dependency] private IGameTiming _timing = default!;

    private readonly ICommonSession _session;
    private readonly ISawmill _log;
    private readonly BridgeAppearances _appearances;
    private readonly BridgeScreen _screenSystem;
    private readonly BridgeVerbs _verbSystem;
    private readonly PvsOverrideSystem _pvs;
    private readonly SharedMapSystem _maps;
    private readonly SharedTransformSystem _transforms;

    private readonly Sounds _sounds;

    private Task<ByondClient> _login;
    private ByondClient? _client;
    private bool _ready, _inGame;
    private volatile bool _disposed;

    private MapId _map;
    private Entity<MapGridComponent> _grid;
    private EntityUid _eye;
    private int _z;
    private Native.World _world;

    private readonly Dictionary<(int X, int Y, int Z), uint> _tiles = new();
    private readonly Dictionary<uint, Native.Atom> _atoms = new();
    private readonly Dictionary<uint, EntityUid> _entities = new();
    private readonly Dictionary<uint, (uint Appid, EntityUid Entity)> _screen = new();
    private readonly HashSet<EntityUid> _onHud = new(); // the screen objects that have a screen_loc
    private readonly Dictionary<EntityUid, uint> _keys = new();

    private readonly Dictionary<Look, uint> _looks = new();
    private readonly Dictionary<uint, HashSet<Look>> _users = new(); // Which looks an appid is part of
    private readonly Dictionary<Look, HashSet<uint>> _parts = new(); // The appids each is made of
    private readonly HashSet<Look> _waiting = new(); // for an appearance the server has not described
    private readonly Dictionary<float, uint> _eyeLooks = new();
    private readonly List<ImmutableAppearance> _unsent = new();
    private readonly HashSet<ImmutableAppearance> _made = new(); // The client keeps all it is sent, so nothing goes twice

    private readonly Dictionary<VerbKey, int> _verbIds = new();
    private readonly List<ByondVerb?> _verbs = new(); // By the id the client knows; null for the movement verbs
    private List<int> _scope = new();
    private TimeSpan _nextVerbs, _nextStep;
    private readonly HashSet<int> _held = new();

    private const int MaxWantedResources = 4096;
    private readonly List<(int Id, TimeSpan Since)> _wantedResources = new();
    private static readonly TimeSpan Overdue = TimeSpan.FromSeconds(60);
    private readonly HashSet<int> _overdue = new(); // looked for once a second only
    private TimeSpan _nextOverdue;

    private readonly Func<ByondClient> _connect;
    private readonly Func<bool> _isUp; // whether the server takes connections
    private readonly Func<ByondServer> _game;
    private volatile ByondServer? _joined; // what the last login went to

    /// <summary>What the game knows the player as, when the bridge says it; null for a guest.</summary>
    public string? Key { get; }
    /// <summary>world.name of the game the player is in, null while they are in none.</summary>
    public string? WorldName => _ready ? _worldName : null;
    private string _worldName = "";

    public Player(ICommonSession session, Func<ByondServer> game, string stateDir, string cacheDir, Link? link) {
        IoCManager.InjectDependencies(this);
        _session = session;
        Key = link?.Key;
        _log = Logger.GetSawmill("bridge");
        _sounds = new Sounds(session.Channel, _log);
        _appearances = _ent.System<BridgeAppearances>();
        _screenSystem = _ent.System<BridgeScreen>();
        _verbSystem = _ent.System<BridgeVerbs>();
        _pvs = _ent.System<PvsOverrideSystem>();
        _maps = _ent.System<SharedMapSystem>();
        _transforms = _ent.System<SharedTransformSystem>();

        _game = game;
        _connect = () => {
            var c = new ByondClient(_joined = game(), stateDir, cacheDir, link);
            try {
                WaitForWorld(c);
                return c;
            } catch {
                c.Dispose();
                throw;
            }
        };
        _isUp = () => {
            using var s = new System.Net.Sockets.TcpClient();
            try {
                return s.ConnectAsync(game().Host, game().Port).Wait(2000);
            } catch (AggregateException) {
                return false;
            }
        };
        _login = Task.Run(_connect);
    }

    /// <summary>Runs until the server has said who and where the player is, and has sent any skin it has.</summary>
    private void WaitForWorld(ByondClient c) {
        var since = DateTime.UtcNow;
        for (;;) {
            var state = c.Run(50);
            if (state == RunState.Reboot && !_disposed) { // before the player was in
                if (!c.Relogin())
                    throw new InvalidOperationException($"could not rejoin after the reboot. {c.EndReason}");
                since = DateTime.UtcNow;
                continue;
            }
            if (state != RunState.Running)
                throw c.EndReason is var why && (why.StartsWith("Banned by host") || why.StartsWith("access denied"))
                    ? new UnauthorizedAccessException(why) : new InvalidOperationException(why);
            if (c.World is { Self: not 0, EyeX: > 0 } && c.Skin != null)
                break;
            // A player may be nowhere on the map. One of whom nothing is known at all has come before the world takes any
            var waited = DateTime.UtcNow - since;
            if (waited > TimeSpan.FromSeconds(30) && (c.World.Self != 0 || c.Skin != "")) // "": none is known
                break;
            if (_disposed || waited > Patience)
                throw new InvalidOperationException("the game does not answer");
        }
        c.Run(200);
        Native.fb_trim();
    }

    /// <summary>What reading the connection brought, apart from the main thread.</summary>
    private sealed record News(List<uint> Appearances, List<Native.Tile> Tiles, List<Native.Atom> Atoms, List<Native.Screen> Screen,
        List<Native.Image> Images, List<(Holder Holder, Holder[] Members)> Vis, List<Native.Seen> Sight);

    // While _reading runs, nothing else may use _client: input waits in _late
    private Task _reading = Task.CompletedTask;
    private volatile bool _serverDown; // and the player has yet to be told
    private bool _noticed;
    private const string NoticeWindow = "opendreambridge_notice";
    private TimeSpan _begun;  // when the client was in the game
    private bool _loadingTold, _loadingShown;
    private bool _shown = true; // what the last one brought
    private RunState _state;
    private News? _news;
    private readonly Dictionary<int, byte[]> _read = new();
    private readonly List<Action> _late = new();
    private const int MostRead = 4 << 20; // bytes of files in one tick

    /// <summary>Starts reading the connection, unless the last time is still going on.</summary>
    public Task Read() {
        if (!_ready || _disposed || !_reading.IsCompleted || !_shown)
            return _reading;
        _shown = false;
        var c = _client!;
        var drain = _inGame;
        var all = _timing.RealTime >= _nextOverdue;
        if (all)
            _nextOverdue = _timing.RealTime + TimeSpan.FromSeconds(1);
        var wanted = _wantedResources.Select(w => w.Id).Where(id => (all || !_overdue.Contains(id)) && _sounds.Offered(id) == null).ToArray();
        return _reading = Task.Run(() => {
            _state = c.Run(1);
            if (_state != RunState.Running)
                return;
            var bytes = 0;
            foreach (var id in wanted) {
                if (bytes >= MostRead)
                    break;
                if (c.Resource(unchecked((uint)id)) is not { } data)
                    continue;
                _read[id] = data;
                bytes += data.Length;
            }
            if (drain)
                _news = new News(c.DrainAppearances(), c.DrainTiles(), c.DrainAtoms(), c.DrainScreen(), c.DrainImages(), c.DrainVis(), c.DrainSight());
        });
    }

    private void Input(Action send) {
        if (_reading.IsCompleted && _late.Count == 0)
            send();
        else
            _late.Add(send);
    }

    public void Update() {
        var start = System.Diagnostics.Stopwatch.GetTimestamp();
        Step();
        var took = System.Diagnostics.Stopwatch.GetElapsedTime(start);
        _spent += took;
        _updates++;
        if (took > _slowest)
            _slowest = took;
    }

    private void Step() {
        if (_disposed || !_reading.IsCompleted)
            return;
        if (!_ready) {
            if (_serverDown) {
                _serverDown = false;
                _log.Info($"{_session.Name}: the server is down, waiting for it");
                const string Notice = "The server has stopped. You join again as soon as it is back.";
                Output(Notice);
                // A game with a chat page of its own does not show the line
                _session.Channel.SendMessage(new MsgBrowse { Window = NoticeWindow, HtmlSource = $"<html><body>{Notice}</body></html>", Size = (420, 90) });
                _noticed = true;
            }
            if (!_login.IsCompleted)
                return;
            if (!_login.IsCompletedSuccessfully) {
                _session.Channel.Disconnect($"BYOND server: {_login.Exception?.GetBaseException().Message}");
                Dispose();
                return;
            }
            _client = _login.GetAwaiter().GetResult();
            _worldName = _client.WorldName;
            _ready = true;
            _state = RunState.Running;
            if (_noticed)
                _session.Channel.SendMessage(new MsgBrowse { Window = NoticeWindow, HtmlSource = null });
            _noticed = false;
            if (!_inGame) {
                var skin = _client.Skin ?? "";
                _controls = Skin.Names(skin);
                _session.Channel.SendMessage(new MsgLoadInterface { InterfaceText = skin == "" ? null : Skin.Adapt(skin, _browsers) });
            }
        }

        _shown = true;
        _reading.GetAwaiter().GetResult();
        switch (_state) {
            case RunState.Closed:
                AwaitServer();
                return;
            case RunState.Reboot:
                Relogin();
                return;
        }
        ServeResources();
        TellOfLoading();
        foreach (var send in _late)
            send();
        _late.Clear();
        if (!_inGame || _news == null)
            return;

        _world = _client!.World;
        foreach (var s in _news.Sight)
            if (s.X > 0)
                _ = s.Now != 0 ? _seenTiles.Add((s.X, s.Y, s.Z)) : _seenTiles.Remove((s.X, s.Y, s.Z));
            else
                _ = s.Now != 0 ? _seenAtoms.Add(s.Key) : _seenAtoms.Remove(s.Key);
        SyncAppearances();
        var changed = SyncMap(out var allAtoms);
        changed |= SyncAtoms(allAtoms);
        changed |= SyncScreen();
        SyncChildren(changed || _stale.Count > 0);
        SyncEye();
        SyncVerbs();
        SyncEffects();
        if (_unsent.Count > 0) {
            _appearances.Send(_unsent, _session);
            _unsent.Clear();
        }
        SendShows();
        while (_client.NextChat() is { } line)
            Output(line);
        while (_client.NextEvent() is { } e)
            Show(e);
        SendLaterFiles(null);
        SyncStat();
        StepHeld();
        _news = null;
        Sweep();
    }

    /// <summary>The client has its interface and has joined.</summary>
    public void Begin() {
        _inGame = true;
        _appearances.SendBlank(_session);
        _maps.CreateMap(out _map);
        _grid = _maps.CreateGridEntity(_map);
        _eye = Spawn(true, Vector2.One);
        _ent.AddComponent<DreamMobSightComponent>(_eye);
        _players.SetAttachedEntity(_session, _eye);
        foreach (var (name, _) in MoveVerbs) {
            _verbSystem.Register(_verbs.Count, new VerbInfo {
                Name = name, Category = "", HiddenAttribute = true, Accessibility = VerbAccessibility.Usr, Arguments = []
            }, _session);
            _verbs.Add(null);
        }
        _scope = Enumerable.Range(0, MoveVerbs.Length).ToList();
        _verbSystem.SetScope(_scope, _session);
        _begun = _timing.RealTime;
        _log.Info($"{_session.Name} is in game");
    }

    private static readonly TimeSpan Patience = TimeSpan.FromMinutes(10);

    // The connection ended. A server that still takes others has sent the player away; one that does not is down, and may
    // come back: many games restart by stopping their server. If the keeper has told of another server, this one was not sent away.
    private void AwaitServer() {
        var c = _client!;
        var (why, stay) = (c.EndReason, _inGame);
        Leave();
        _login = Task.Run(() => {
            c.Dispose();
            return Return(why, stay);
        });
        ClearWorld();
    }

    private ByondClient Return(string why, bool stay) {
        for (var i = 0; stay && _game() == _joined && _isUp(); i++) {
            if (i == 8)
                stay = false;
            Thread.Sleep(250);
        }
        if (!stay)
            throw new InvalidOperationException(why);
        _serverDown = true;
        var limit = DateTime.UtcNow + Patience;
        while (!_disposed && DateTime.UtcNow < limit) {
            Thread.Sleep(Random.Shared.Next(1500, 2500)); // not all players at the same moment
            if (_disposed || !_isUp())
                continue;
            try {
                return _connect();
            } catch (Exception e) when (e is not UnauthorizedAccessException) { // it may still be starting
                why = e.Message;
                Thread.Sleep(5000);
            }
        }
        throw new InvalidOperationException(why);
    }

    private void Leave() {
        _ready = false;
        _client = null;
        _news = null;
        _late.Clear();
        _held.Clear();
    }

    private void Relogin() {
        _log.Info($"{_session.Name}: the world is rebooting");
        var c = _client!;
        var stay = _inGame;
        Leave();
        _login = Task.Run(() => {
            try {
                if (!c.Relogin())
                    throw new InvalidOperationException($"could not rejoin after the reboot. {c.EndReason}");
                WaitForWorld(c);
                return c;
            } catch (UnauthorizedAccessException) {
                c.Dispose();
                throw;
            } catch (Exception e) { // it may have stopped meanwhile
                c.Dispose();
                return Return(e.Message, stay);
            }
        });
        ClearWorld();
    }

    private void ClearWorld() {
        foreach (var e in _entities.Values)
            _ent.DeleteEntity(e);
        foreach (var s in _screen.Values)
            HideScreen(s.Entity);
        ClearChildren();
        if (_inGame)
            _maps.SetTiles(_grid, _tiles.Keys.Where(t => t.Z == _z).Select(t => (new Vector2i(t.X, t.Y), Tile.Empty)).ToList());
        _tiles.Clear();
        _atoms.Clear();
        _entities.Clear();
        _screen.Clear();
        _keys.Clear();
        _running.Clear();
        _shows.Clear();
        _sounds.Stop(0);
        _looks.Clear();
        _users.Clear();
        _parts.Clear();
        _waiting.Clear();
        _prompts.Clear();
        ForgetFiles();
        _wingets.Clear();
        foreach (var page in _popups.Where(p => !_controls.Contains(p)))
            _session.Channel.SendMessage(new MsgBrowse { Window = page, HtmlSource = null });
        _popups.IntersectWith(_controls);
        _seenTiles.Clear();
        _seenAtoms.Clear();
        _z = 0;
    }

    public void Dispose() {
        if (_disposed)
            return;
        _disposed = true;
        if (_client is { } client)
            _reading.ContinueWith(_ => client.Dispose());
        else
            _login.ContinueWith(t => { if (t.IsCompletedSuccessfully) t.GetAwaiter().GetResult().Dispose(); else _ = t.Exception; });
        foreach (var s in _screen.Values)
            _ent.DeleteEntity(s.Entity);
        foreach (var e in _children.Values.Concat(_spare.Values))
            _ent.DeleteEntity(e);
        if (_inGame)
            _maps.DeleteMap(_map);
        _appearances.Forget(_made.Select(a => a.MustGetId()));
    }

    // World to client

    private EntityUid Spawn(bool onMap, Vector2 pos) {
        var e = _ent.SpawnEntity(null, MapCoordinates.Nullspace);
        _ent.AddComponent<DMISpriteComponent>(e);
        if (onMap)
            _transforms.SetCoordinates(e, new EntityCoordinates(_grid, pos));
        return e;
    }

    private void SetLook(EntityUid e, Look of) {
        var s = _ent.GetComponent<DMISpriteComponent>(e);
        var unseen = Unseen(e);
        var expected = (unseen || s.Appearance == _hidden) && Expected(e, of);
        var look = unseen ? Hidden : Resolve(of);
        if (s.Appearance == look)
            return;
        var appears = _hidden != null && s.Appearance == _hidden;
        s.Appearance = look;
        if (unseen || appears) {
            _ent.Dirty(e, s);
            if (appears && expected && _running.TryGetValue(e, out var r) && r.Until == null)
                Animate(e, r.Effect with { Replaces = true });
        } else if (!Expected(e, of)) {
            _ent.Dirty(e, s);
        }
    }

#if VGSTATION
    private const bool BlackOut = false;
#else
    private const bool BlackOut = true;
#endif
    private const sbyte Invisible = 127;
    private readonly HashSet<uint> _seenAtoms = new();
    private readonly HashSet<(int X, int Y, int Z)> _seenTiles = new();
    private uint? _hidden;

    private bool Unseen(EntityUid e) =>
        BlackOut && _keys.TryGetValue(e, out var key) && _entities.TryGetValue(key, out var onMap) && onMap == e && !_seenAtoms.Contains(key);

    private uint Hidden {
        get {
            if (_hidden is { } id)
                return id;
            using var m = MutableAppearance.Get();
            m.Invisibility = Invisible;
            _hidden = id = Register(m).MustGetId();
            return id;
        }
    }

    private readonly HashSet<uint> _stale = new(); // the appids of the looks that have to be made again in this tick

    private void SyncAppearances() {
        _stale.Clear();
        foreach (var appid in _news!.Appearances) {
            if (!_users.TryGetValue(appid, out var looks))
                continue;
            foreach (var l in looks.ToList()) {
                Forget(l);
                _stale.Add(l.Appid);
            }
        }
    }

    private void Forget(Look look) {
        _looks.Remove(look);
        _waiting.Remove(look);
        if (!_parts.Remove(look, out var parts))
            return;
        foreach (var p in parts)
            if (_users.TryGetValue(p, out var set) && set.Remove(look) && set.Count == 0)
                _users.Remove(p);
    }

    /// <summary>The id the OpenDream client knows a look by, or null while the server has not described it.</summary>
    private unsafe uint? Resolve(Look look) {
        if (_looks.TryGetValue(look, out var id))
            return id;
        Forget(look); // It may have waited with other parts
        var parts = new HashSet<uint>();
        var made = Build(look, parts, 0);
        _parts[look] = parts;
        foreach (var p in parts) {
            if (!_users.TryGetValue(p, out var set))
                _users[p] = set = new();
            set.Add(look);
        }
        if (made == null) {
            _waiting.Add(look);
            return null;
        }
        return _looks[look] = made.MustGetId();
    }

    private static unsafe DreamFilter? Filter(in Native.Filter f) {
        var color = new Color((byte)f.Rgba, (byte)(f.Rgba >> 8), (byte)(f.Rgba >> 16), (byte)(f.Rgba >> 24));
        var source = ByondClient.Text(f.RenderSource);
        var icon = f.Icon == uint.MaxValue ? 0 : unchecked((int)f.Icon);
        DreamFilter? made = f.Type switch {
            1 => new DreamFilterBlur { Size = f.Size, FilterType = "blur" },
            2 => new DreamFilterOutline { Size = f.Size, Color = color, Flags = f.Flags, FilterType = "outline" },
            3 => new DreamFilterDropShadow { X = f.X, Y = f.Y, Size = f.Size, Offset = f.Offset, Color = color, FilterType = "drop_shadow" },
            4 => new DreamFilterMotionBlur { X = f.X, Y = f.Y, FilterType = "motion_blur" },
            5 => new DreamFilterWave { X = f.X, Y = f.Y, Size = f.Size, Offset = f.Offset, Flags = f.Flags, FilterType = "wave" },
            6 => new DreamFilterRipple { X = f.X, Y = f.Y, Size = f.Size, Repeat = f.Repeat, Radius = f.Offset, Falloff = f.Falloff, Flags = f.Flags, FilterType = "ripple" },
            7 => new DreamFilterAlpha { X = f.X, Y = f.Y, Icon = icon, RenderSource = source, Flags = (short)f.Flags, FilterType = "alpha" },
            8 => new DreamFilterDisplace { X = f.X, Y = f.Y, Size = f.Size, Icon = icon, RenderSource = source, FilterType = "displace" },
            9 => new DreamFilterColor { Space = f.Flags, FilterType = "color" },
            10 => new DreamFilterRadialBlur { X = f.X, Y = f.Y, Size = f.Size, FilterType = "radial_blur" },
            11 => new DreamFilterAngularBlur { X = f.X, Y = f.Y, Size = f.Size, FilterType = "angular_blur" },
            13 => new DreamFilterLayer { X = f.X, Y = f.Y, Icon = icon, RenderSource = source, Flags = f.Flags, BlendMode = f.Blend, FilterType = "layer" },
            14 => new DreamFilterBloom { Threshold = color.WithAlpha(1f), Size = f.Size, Offset = f.Offset, Alpha = color.AByte, FilterType = "bloom" },
            _ => null
        };
        if (made is DreamFilterColor c) {
            fixed (float* m = f.Matrix)
                c.Color = new ColorMatrix(m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13],
                    m[14], m[15], m[16], m[17], m[18], m[19]);
        }
        return made;
    }

    private unsafe ImmutableAppearance? Build(Look look, HashSet<uint> parts, int depth, uint holderIcon = uint.MaxValue) {
        parts.Add(look.Appid);
        if (depth > 32 || !_client!.TryGetAppearance(look.Appid, out var a))
            return null;

        using var m = MutableAppearance.Get();
        m.Name = Plain(a.Name);
        // An overlay made of a state alone, `overlays += "open"`, is drawn from the icon of what it is on
        var icon = a.Icon == uint.MaxValue && a.IconState[0] != 0 ? holderIcon : a.Icon;
        m.Icon = icon == uint.MaxValue ? null : unchecked((int)icon);
        m.IconState = ByondClient.Text(a.IconState);
        var dir = look.Dir != 0 ? look.Dir : a.Dir;
        m.Direction = dir == 0 ? AtomDirection.South : (AtomDirection)dir;
        m.InheritsDirection = a.FixedDir == 0 && !look.OwnDir;
        if (!look.OnScreen) {
            m.PixelOffset = new(a.PixelX + look.X, a.PixelY + look.Y);
            m.PixelOffset2 = new(a.PixelW + look.W, a.PixelZ + look.Z);
        }
        m.Color = new Color((byte)a.Rgba, (byte)(a.Rgba >> 8), (byte)(a.Rgba >> 16));
        m.Alpha = (byte)(a.Rgba >> 24);
        if (a.HasColorMatrix != 0) {
            var c = a.ColorMatrix;
            m.Color = Color.White;
            m.Alpha = 255;
            m.ColorMatrix = new ColorMatrix(c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10], c[11], c[12], c[13],
                c[14], c[15], c[16], c[17], c[18], c[19]);
        }
        m.GlideSize = Glide(a.GlideSize);
        m.Layer = a.Layer;
        m.Plane = depth == 0 && a.Plane < -10000 ? a.Plane + 32767 : a.Plane; // A plane floats only on an overlay
        m.BlendMode = (BlendMode)a.Blend;
        m.AppearanceFlags = (AppearanceFlags)a.Flags;
        m.VisFlags = (VisFlags)a.VisFlags;
        m.Invisibility = (sbyte)Math.Clamp(a.Invisibility, 0, 127);
        m.Opacity = a.Opaque != 0;
        m.MouseOpacity = (MouseOpacity)a.MouseOpacity;
        m.RenderSource = OrNull(ByondClient.Text(a.RenderSource));
        m.RenderTarget = OrNull(ByondClient.Text(a.RenderTarget));
        m.Maptext = OrNull(ByondClient.Text(a.Maptext));
        var high = a.MaptextH;
#if !VGSTATION
        if (m.Maptext != null)
            high = Math.Clamp(Native.fb_text_height(a.Maptext, a.MaptextW > 0 ? a.MaptextW : 32), Math.Min(high, MostText), MostText);
#endif
        m.MaptextSize = new(a.MaptextW, high);
        m.MaptextOffset = new(a.MaptextX, a.MaptextY);
        var t = a.Transform; // a b c d e f here, a d b e c f there
        m.Transform = [t[0], t[3], t[1], t[4], t[2], t[5]];
        m.VisContents.AddRange(_visLists[look.Vis]);
        if (depth == 0)
            m.Verbs.AddRange(VerbsOf(look.Appid));
        for (var i = 0; i < a.FilterCount; i++)
            if (Filter(a.Filters[i]) is { } filter)
                m.Filters.Add(filter);
        if (look.Hold is { } hold) {
            m.Layer = hold.Layer;
            m.Plane = hold.Plane;
            m.VisFlags &= ~(VisFlags.InheritLayer | VisFlags.InheritPlane | VisFlags.InheritDir);
            if (hold.InheritId)
                m.VisFlags |= VisFlags.InheritId;
        }
        if (look.Override is { } image) {
            m.Icon = null;
            m.Maptext = null;
            var ownDir = _client.TryGetAppearance(image, out var i) && i.OwnDir != 0;
            if (Build(new Look(image) { OwnDir = ownDir }, parts, depth + 1) is { } shown)
                m.Overlays.Add(shown);
            return Register(m);
        }
        for (var i = 0; i < a.OverlayCount; i++)
            if (Build(new Look(a.Overlays[i]), parts, depth + 1, icon) is { } o)
                m.Overlays.Add(o);
        for (var i = 0; i < a.UnderlayCount; i++)
            if (Build(new Look(a.Underlays[i]), parts, depth + 1, icon) is { } u)
                m.Underlays.Add(u);
        return Register(m);
    }

    // Overlays are registered before what they are on, which is also the order the client needs them in
    private ImmutableAppearance Register(MutableAppearance m) {
        var made = new ImmutableAppearance(m, _appearances);
        if (_made.TryGetValue(made, out var before))
            return before;
        _appearances.Add(made);
        _made.Add(made);
        _unsent.Add(made);
        return made;
    }

    private readonly HashSet<uint> _unused = new(); // what the last sweep found unused
    private TimeSpan _nextSweep;

    // Takes back the appearances nothing has worn for two sweeps, which the client and we would else keep for good
    private void Sweep() {
        if (_timing.RealTime < _nextSweep)
            return;
        _nextSweep = _timing.RealTime + TimeSpan.FromSeconds(30);
        foreach (var l in _users.Where(u => !_client!.TryGetAppearance(u.Key, out _)).SelectMany(u => u.Value).ToList())
            if (!_waiting.Contains(l))
                Forget(l);

        var used = new HashSet<uint>();
        void Use(ImmutableAppearance a) {
            if (!used.Add(a.MustGetId()))
                return;
            foreach (var part in a.Overlays.Concat(a.Underlays))
                Use(part);
        }
        var worn = _entities.Values.Concat(_screen.Values.Select(s => s.Entity)).Concat(_children.Values).Concat(_spare.Values)
            .Select(e => _ent.GetComponent<DMISpriteComponent>(e).Appearance).OfType<uint>()
            .Concat(_maps.GetAllTiles(_grid, _grid.Comp).Select(t => (uint)t.Tile.TypeId)).Concat(_looks.Values).Concat(_eyeLooks.Values)
            .Concat(_hidden is { } none ? [none] : []);
        foreach (var id in worn)
            if (_appearances.Find(id) is { } a)
                Use(a);
        var dead = _made.Where(a => !used.Contains(a.MustGetId()) && _unused.Contains(a.MustGetId())).ToList();
        _unused.Clear();
        _unused.UnionWith(_made.Select(a => a.MustGetId()).Where(id => !used.Contains(id)));
        if (dead.Count == 0)
            return;
        foreach (var a in dead)
            _made.Remove(a);
        var ids = dead.Select(a => a.MustGetId()).ToArray();
        _appearances.Remove(ids, _session);
        _log.Debug($"{_session.Name}: {ids.Length} appearances taken back, {_made.Count} left");
    }

#if VGSTATION
    private const byte Lit = DreamTileFlags.AreaLit;
#else
    private const byte Lit = 0;
#endif
    private Tile TileAt(int x, int y, int z, uint appid) {
        var seen = _seenTiles.Contains((x, y, z));
        return (seen || !BlackOut) && Resolve(TurfLook(x, y, z, appid)) is { } id ? new Tile((int)id, seen ? Lit : (byte)0) : Tile.Empty;
    }

    private void SetTiles(List<Holder> turfs) {
        var changed = turfs.Where(t => t.Z == _z && _tiles.ContainsKey((t.X, t.Y, t.Z)))
            .Select(t => (new Vector2i(t.X, t.Y), TileAt(t.X, t.Y, t.Z, _tiles[(t.X, t.Y, t.Z)]))).ToList();
        if (changed.Count > 0)
            _maps.SetTiles(_grid, changed);
    }

    private bool SyncMap(out bool moved) {
        var changed = new List<(Vector2i, Tile)>();
        moved = _world.Z != _z;
        if (moved) {
            changed.AddRange(_tiles.Keys.Where(t => t.Z == _z).Select(t => (new Vector2i(t.X, t.Y), Tile.Empty)));
            _z = _world.Z;
        }
        var drained = _news!.Tiles;
        foreach (var t in drained)
            if (t.Removed != 0)
                _tiles.Remove((t.X, t.Y, t.Z));
            else
                _tiles[(t.X, t.Y, t.Z)] = t.Appid;
        // The map holds all the player has seen, so it is gone through only when it has to be
        if (moved || _stale.Count > 0)
            foreach (var (at, appid) in _tiles)
                if (at.Z == _z && (moved || _stale.Contains(appid)))
                    changed.Add((new Vector2i(at.X, at.Y), TileAt(at.X, at.Y, at.Z, appid)));
        foreach (var t in drained)
            if (t.Z == _z)
                changed.Add((new Vector2i(t.X, t.Y), t.Removed != 0 ? Tile.Empty : TileAt(t.X, t.Y, t.Z, t.Appid)));
        foreach (var s in _news.Sight)
            if (s.X > 0 && s.Z == _z && _tiles.TryGetValue((s.X, s.Y, s.Z), out var appid))
                changed.Add((new Vector2i(s.X, s.Y), TileAt(s.X, s.Y, s.Z, appid)));
        if (changed.Count > 0)
            _maps.SetTiles(_grid, changed);
        return drained.Count > 0 || changed.Count > 0;
    }

    private bool SyncAtoms(bool all) {
        var changed = _news!.Atoms;
        foreach (var a in changed)
            if (a.Removed == 0) {
                _atoms[a.Key] = a;
            } else {
                _atoms.Remove(a.Key);
                _seenAtoms.Remove(a.Key);
            }
        var redrawn = all || _stale.Count > 0 ? _atoms.Values.Where(a => all || _stale.Contains(a.Appid)).ToList() : [];
        foreach (var a in changed.Concat(redrawn)) {
            var shown = _entities.TryGetValue(a.Key, out var e);
            if (a.Removed != 0 || a.X == 0 || a.Z != _z) {
                if (!shown)
                    continue;
                _entities.Remove(a.Key);
                _keys.Remove(e);
                _running.Remove(e);
                _ent.DeleteEntity(e);
                continue;
            }
            var pos = new Vector2(a.X, a.Y);
            if (!shown) {
                _entities[a.Key] = e = Spawn(true, pos);
                _keys[e] = a.Key;
            } else if (_ent.GetComponent<TransformComponent>(e).LocalPosition != pos) {
                _transforms.SetLocalPosition(e, pos);
            }
            SetLook(e, RootLook(a));
        }
        foreach (var s in _news.Sight)
            if (BlackOut && s.X == 0 && _entities.TryGetValue(s.Key, out var e))
                SetLook(e, RootLook(_atoms[s.Key]));
        return changed.Count > 0;
    }

    private bool SyncScreen() {
        var changed = _news!.Screen;
        foreach (var s in changed) {
            var shown = _screen.TryGetValue(s.Key, out var old);
            if (s.Removed != 0) {
                if (shown)
                    HideScreen(old.Entity);
                _screen.Remove(s.Key);
                continue;
            }
            var e = shown ? old.Entity : Spawn(false, default);
            _screen[s.Key] = (s.Appid, e);
            _keys[e] = s.Key;
            if (!shown)
                _pvs.AddForceSend(e, _session);
            ShowScreen(s.Key, s.Appid, e);
        }
        if (_stale.Count > 0)
            foreach (var (key, (appid, e)) in _screen)
                if (_stale.Contains(appid))
                    ShowScreen(key, appid, e);
        return changed.Count > 0;
    }

    private unsafe void ShowScreen(uint key, uint appid, EntityUid e) {
        SetLook(e, ScreenLook(key, appid));
        if (!_client!.TryGetAppearance(appid, out var a))
            return;
        var text = ByondClient.Text(a.ScreenLoc);
        if (text == "") { // It is in client.screen, but has no place on it
            if (_onHud.Remove(e))
                _screenSystem.Hide(e, _session);
            return;
        }
        ScreenLocation loc;
        try {
            loc = new ScreenLocation(text);
        } catch (Exception x) {
            _log.Warning($"screen_loc \"{text}\": {x.Message}");
            return;
        }
        PutOnScreen(e, loc);
    }

    private void PutOnScreen(EntityUid e, ScreenLocation loc) {
        if (_onHud.Add(e))
            _screenSystem.Show(e, _session);
        var sprite = _ent.GetComponent<DMISpriteComponent>(e);
        if (loc.ToString() == sprite.Loc.ToString())
            return;
        sprite.Loc = loc;
        _ent.Dirty(e, sprite);
    }

    private void HideScreen(EntityUid e) {
        _keys.Remove(e);
        _running.Remove(e);
        _pvs.RemoveForceSend(e, _session);
        if (_onHud.Remove(e))
            _screenSystem.Hide(e, _session);
        _ent.DeleteEntity(e);
    }

    private ViewRange? _view;
    private int _iconSize;
    private bool _placed;

    // Pixels per tick of the world, for a client that counts in other ticks
#if VGSTATION
    private float Glide(float size) => _world.TickNs > 0 ? size * (float)_timing.TickPeriod.TotalNanoseconds / _world.TickNs : size;
#else
    // It takes one to be a twentieth of a second, and knows no speed of its own for 0
    private float Glide(float size) => (size > 0 ? size : 4) * (_world.TickNs > 0 ? 50_000_000f / _world.TickNs : 1);
#endif

    private void SyncEye() {
        var view = new ViewRange(Math.Max(1, _world.ViewW), Math.Max(1, _world.ViewH));
        var icon = _world.IconW > 0 ? _world.IconW : 32;
        if (_view is not { } v || v.Width != view.Width || v.Height != view.Height || icon != _iconSize) {
            _view = view;
            _iconSize = icon;
            _session.Channel.SendMessage(new MsgUpdateClientInfo { IconSize = icon, View = view, ShowPopupMenus = true });
        }
        var sight = _ent.GetComponent<DreamMobSightComponent>(_eye);
        var see = (sbyte)Math.Clamp(_world.SeeInvisible, 0, BlackOut ? Invisible - 1 : 127);
        var may = BlackOut ? SightFlags.SeeTurfs | SightFlags.SeeObjs | SightFlags.SeeMobs : (SightFlags)_world.Sight;
        if (sight.SeeInvisibility != see || sight.Sight != may) {
            sight.SeeInvisibility = see;
            sight.Sight = may;
            _ent.Dirty(_eye, sight);
        }
        if (_world.EyeX == 0)
            return;

        // The eye glides like the mob it follows, or the mob would jitter on screen
        var glide = Glide(0);
        if (_atoms.TryGetValue(_world.Self, out var self) && _client!.TryGetAppearance(self.Appid, out var a))
            glide = Glide(a.GlideSize);
        if (!_eyeLooks.TryGetValue(glide, out var look)) {
            using var m = MutableAppearance.Get();
            m.GlideSize = glide;
            _eyeLooks[glide] = look = Register(m).MustGetId();
        }
        var eye = _ent.GetComponent<DMISpriteComponent>(_eye);
        if (eye.Appearance != look) {
            eye.Appearance = look;
            _ent.Dirty(_eye, eye);
        }
        var pos = new Vector2(_world.EyeX, _world.EyeY);
        if (!_placed || _ent.GetComponent<TransformComponent>(_eye).LocalPosition != pos)
            _transforms.SetLocalPosition(_eye, pos);
        _placed = true;
    }

    private const int MostText = 1024;

    private void SyncVerbs() {
        if (_timing.RealTime < _nextVerbs)
            return;
        _nextVerbs = _timing.RealTime + TimeSpan.FromSeconds(0.25);
        if (_client!.Verbs() is not { } verbs)
            return;
        var scope = Enumerable.Range(0, MoveVerbs.Length).ToList();
        scope.AddRange(verbs.Select(v => VerbId(v, VerbAccessibility.Usr)));
        foreach (var (key, (_, e)) in _screen)
            Carry(e, _client.Carried(key));
        if (scope.SequenceEqual(_scope))
            return;
        _scope = scope;
        _verbSystem.SetScope(scope, _session);
    }

    private int VerbId(ByondVerb v, VerbAccessibility where, int range = 0) {
        var key = new VerbKey(v.Id, v.Name, v.Category, v.Hidden, v.NoPopup, string.Join(',', v.ArgTypes), where, range);
        if (_verbIds.TryGetValue(key, out var id))
            return id;
        _verbIds[key] = id = _verbs.Count;
        _verbs.Add(v);
        _verbSystem.Register(id, new VerbInfo {
            Name = v.Name, Category = v.Category, HiddenAttribute = v.Hidden, ShowInPopupAttribute = !v.NoPopup,
            Accessibility = where, Range = range, Arguments = Asked(v)
        }, _session);
        return id;
    }

    // The verbs a thing itself has. The client works out from where the player may use them. OpenDream's own lists them
    // only with overlay-upstream.patch.
    private IEnumerable<int> VerbsOf(uint appid) {
        foreach (var v in _client!.AtomVerbs(appid)) {
            VerbAccessibility? where = v.Src switch {
                0 or 8 => VerbAccessibility.InUsr,
                1 => VerbAccessibility.InView,
                2 => VerbAccessibility.InOView,
                3 => VerbAccessibility.UsrLoc,
                5 => VerbAccessibility.InRange,
                6 => VerbAccessibility.InORange,
                16 => VerbAccessibility.InWorld,
                _ => null
            };
            if (where is { } w && !v.Hidden && !v.NoPopup)
                yield return VerbId(v, w, v.Range >= 0 ? v.Range : Math.Max(_world.ViewW, _world.ViewH) / 2);
        }
    }

    // What the mob holds is inside it, as on a server of OpenDream's
    private void Carry(EntityUid e, bool carried) {
        if (_ent.GetComponent<TransformComponent>(e).ParentUid == _eye == carried)
            return;
        if (carried)
            _transforms.SetCoordinates(e, new EntityCoordinates(_eye, Vector2.Zero));
        else
            _transforms.DetachEntity(e);
    }

    private void Show(ByondEvent e) {
        var to = _session.Channel;
        _log.Debug($"{_session.Name} event: {e.Kind} \"{e.Name}\" \"{e.Title}\" {e.Value} {e.Text.Length} chars, {e.Data.Length} bytes");
        switch (e.Kind) {
            case EventKind.Alert:
                to.SendMessage(new MsgAlert {
                    PromptId = AddPrompt(true, e), Title = e.Title, Message = e.Text, Button1 = e.Choices.ElementAtOrDefault(0) ?? "OK",
                    Button2 = e.Choices.ElementAtOrDefault(1) ?? "", Button3 = e.Choices.ElementAtOrDefault(2) ?? ""
                });
                break;
            case EventKind.Input when e.IsList:
                to.SendMessage(new MsgPromptList {
                    PromptId = AddPrompt(false, e), Title = e.Title, Message = e.Text, DefaultValue = e.Value,
                    CanCancel = (e.Types & 0x80) != 0, Values = e.Choices
                });
                break;
            case EventKind.Input when WantsFile(e.Types):
                AskFile(e);
                break;
            case EventKind.Input:
                var type = (e.Types & 0x20000) != 0 ? DreamValueType.Color : (e.Types & 0x800) != 0 ? DreamValueType.Message :
                    (e.Types & 0x4) == 0 && (e.Types & 0x8) != 0 ? DreamValueType.Num : DreamValueType.Text;
                if ((e.Types & 0x80) != 0)
                    type |= DreamValueType.Null;
                to.SendMessage(new MsgPrompt {
                    PromptId = AddPrompt(false, e), Types = type, Title = e.Title, Message = e.Text, DefaultValue = e.Value
                });
                break;
            case EventKind.Withdrawn: // OpenDream cannot close a dialog, so its answer is dropped when it comes
                foreach (var (id, p) in _prompts.Where(p => p.Value.Alert == (e.Value == "alert") && p.Value.Id == e.Id).ToList()) {
                    _prompts.Remove(id);
                    _filePrompts.Remove(id);
                }
                break;
            case EventKind.Browse:
                if (e.Name != "")
                    _popups.Add(e.Name);
                SendLaterFiles(e.Text);
                foreach (var file in _pageFiles.Keys.Where(f => e.Text.Contains(f, StringComparison.Ordinal)))
                    _pageLoads[file] = _timing.RealTime + PageLoad;
                to.SendMessage(new MsgBrowse {
                    Window = e.Name == "" ? null : e.Name, HtmlSource = e.Text, Size = e.W > 0 && e.H > 0 ? (e.W, e.H) : (480, 480)
                });
                ShowBrowser(e.Name, true);
                break;
            case EventKind.BrowseClose:
                to.SendMessage(new MsgBrowse { Window = e.Name == "" ? null : e.Name, HtmlSource = null });
                ShowBrowser(e.Name, false);
                break;
            case EventKind.BrowseFile:
                _laterFiles.Remove(e.Name);
                if (_pageLoads.TryGetValue(e.Name, out var until) && until > _timing.RealTime && !_pageFiles[e.Name].AsSpan().SequenceEqual(e.Data))
                    _laterFiles[e.Name] = e.Data;
                else
                    SendPageFile(e.Name, e.Data);
                break;
            case EventKind.SaveFile:
                // The client keeps a file as what it first got it for, and could not use this one as an icon any more
                var save = unchecked((int)(e.Id ^ 0x66747021));
                _saves[save] = e.Data;
                to.SendMessage(new MsgFtp { ResourceId = save, SuggestedName = e.Name });
                break;
            case EventKind.Output:
                SendLaterFiles(e.Value);
                to.SendMessage(new MsgOutput { Control = e.Name, Value = e.Value });
                break;
            case EventKind.Link:
                to.SendMessage(new MsgLink { Url = e.Value });
                break;
            case EventKind.Winget when e.Name == "":
                // Asked of the client as a whole, which OpenDream's does not answer
                _client!.AnswerWinget(e.Id, e.Value switch { "hwmode" => "true", "dpi" => "1", _ => "" });
                break;
            case EventKind.Winexists when _popups.Contains(e.Name):
                // The client says "" for a browser window, open or not, but it knows the size of an open one
                _wingets[++_nextPrompt] = (e.Id, true);
                to.SendMessage(new MsgWinGet { PromptId = _nextPrompt, ControlId = e.Name, QueryValue = "size" });
                break;
            case EventKind.Winget:
                _wingets[++_nextPrompt] = (e.Id, false);
                to.SendMessage(new MsgWinGet { PromptId = _nextPrompt, ControlId = e.Name, QueryValue = e.Value });
                break;
            case EventKind.Winexists:
                _wingets[++_nextPrompt] = (e.Id, false);
                to.SendMessage(new MsgWinExists { PromptId = _nextPrompt, ControlId = e.Name });
                break;
            case EventKind.Winset:
                to.SendMessage(new MsgWinSet { ControlId = e.Name, Params = string.IsNullOrEmpty(e.Name) ? Skin.Winset(e.Value, true) : Skin.ElementWinset(e.Value) });
                break;
        }
    }

    private readonly Dictionary<int, byte[]> _saves = new(); // offered to the player, until the client asks
    private readonly Dictionary<int, (bool Alert, uint Id, string[] Choices)> _prompts = new();
    private readonly Dictionary<int, (ByondEvent Asked, TimeSpan At)> _filePrompts = new(); // those of _prompts that want a file
    private readonly Dictionary<int, (uint Id, bool Exists)> _wingets = new();
    private readonly HashSet<string> _popups = new();
    private readonly Dictionary<string, Skin.BrowserCommands> _browsers = new();

    private void ShowBrowser(string name, bool shown) {
        if (!_browsers.TryGetValue(name, out var commands) || commands.Shown == shown)
            return;
        commands.Shown = shown;
        if ((shown ? commands.OnShow : commands.OnHide) is { } winset)
            _session.Channel.SendMessage(new MsgWinSet { ControlId = null, Params = winset });
    }

    private HashSet<string> _controls = new(); // the names in the skin
    private readonly Dictionary<string, byte[]> _pageFiles = new();

    // The client asks for a file once it hears of it, and knows it by name alone. Another file of that name waits while a page
    // that names the first one loads, or the page would get the wrong one.
    private static readonly TimeSpan PageLoad = TimeSpan.FromSeconds(10);
    private readonly Dictionary<string, TimeSpan> _pageLoads = new(); // until when, by file
    private readonly Dictionary<string, byte[]> _laterFiles = new();

    // Those whose wait is over, and those that what is sent next names
    private void SendLaterFiles(string? next) {
        if (_laterFiles.Count == 0)
            return;
        foreach (var (name, data) in _laterFiles.ToList()) {
            if (_pageLoads[name] > _timing.RealTime && next?.Contains(name, StringComparison.Ordinal) != true)
                continue;
            _laterFiles.Remove(name);
            SendPageFile(name, data);
        }
    }

    private void SendPageFile(string name, byte[] data) {
        _pageFiles[name] = data;
        _session.Channel.SendMessage(new MsgBrowseResource {
            Filename = name, DataHash = CryptoGenericHashBlake2B.Hash(32, data, ReadOnlySpan<byte>.Empty)
        });
    }

    private int _nextPrompt;

    private int AddPrompt(bool alert, ByondEvent e) {
        _prompts[++_nextPrompt] = (alert, e.Id, e.IsList ? e.Choices : []);
        return _nextPrompt;
    }

    public void Answer(MsgPromptResponse m) => Input(() => SendAnswer(m));
    private void SendAnswer(MsgPromptResponse m) {
        if (CanSend && _wingets.Remove(m.PromptId, out var winget)) {
            _log.Debug($"{_session.Name} winget answer: \"{m.Value}\"");
            var value = m.Value as string ?? "";
            _client!.AnswerWinget(winget.Id, winget.Exists && value != "" ? "MAIN" : value);
            return;
        }
        if (!CanSend || !_prompts.Remove(m.PromptId, out var p))
            return;
        if (_filePrompts.Remove(m.PromptId, out var asked)) {
            AnswerFile(asked.Asked, asked.At, m.Value);
            return;
        }
        var answer = m.Value switch {
            float f when p.Choices.Length > 0 => p.Choices.ElementAtOrDefault((int)f), // its place in the list
            float f => f.ToString("R", CultureInfo.InvariantCulture),
            Color c => c.ToHexNoAlpha(),
            string s => s,
            _ => null
        };
        if (!_client!.Answer(p.Alert, p.Id, answer))
            _log.Info($"{_session.Name}: the answer to prompt {p.Id} was not sent");
    }

    public void RequestPageFile(string name) {
        if (_pageFiles.TryGetValue(name, out var data))
            _session.Channel.SendMessage(new MsgBrowseResourceResponse { Filename = name, Data = data });
    }

    public void Topic(string query) => Input(() => SendTopic(query));
    private void SendTopic(string query) {
        _log.Debug($"{_session.Name} link: {query}");
        if (CanSend)
            _client!.Topic(query);
    }

    private ByondStat _stat = new([], 0, []);
    private uint[] _statIcons = [];

    // The look of an atom named in a row, 0 when it is not known. Only vg's client draws it.
    private uint Worn(uint? key) {
#if VGSTATION
        if (key is { } k && (_screen.TryGetValue(k, out var s) ? s.Appid : _atoms.TryGetValue(k, out var a) ? a.Appid : (uint?)null) is { } appid)
            return Resolve(new Look(appid)) ?? 0;
#endif
        return 0;
    }

    private void SyncStat() {
        var stat = _client!.Stat();
        var icons = stat.Lines.Select(l => Worn(l.Key)).ToArray();
        if (stat.Selected == _stat.Selected && stat.Tabs.SequenceEqual(_stat.Tabs) && stat.Lines.SequenceEqual(_stat.Lines) && icons.SequenceEqual(_statIcons))
            return;
        _statIcons = icons;
        _stat = stat;
#if VGSTATION
        (string, string, string?, uint) Line((string Name, string Value, uint? Key) l) => (l.Name, l.Value, l.Key?.ToString(), Worn(l.Key));
        var panels = new Dictionary<string, List<(string, string, string?, uint)>>();
#else
        (string, string, string?) Line((string Name, string Value, uint? Key) l) => (l.Name, l.Value, l.Key?.ToString());
        var panels = new Dictionary<string, List<(string, string, string?)>>();
#endif
        for (var i = 0; i < stat.Tabs.Length; i++)
            panels[stat.Tabs[i]] = i == stat.Selected ? stat.Lines.Select(Line).ToList() : [];
        _session.Channel.SendMessage(new MsgUpdateStatPanels(panels));
    }

    public void ClickStat(string row, ClickParams p) => Input(() => SendClickStat(row, p));
    private void SendClickStat(string row, ClickParams p) {
        if (CanSend && uint.TryParse(row, out var key) && !p.Right && _stat.Lines.Any(l => l.Key == key))
            _client!.ClickStat(key, new Native.Mouse {
                Button = p.Middle ? 2 : 0, Ctrl = p.Ctrl ? 1 : 0, Shift = p.Shift ? 1 : 0, Alt = p.Alt ? 1 : 0
            });
    }

    public void SelectStat(string name) => Input(() => SendSelectStat(name));
    private void SendSelectStat(string name) {
        var i = Array.IndexOf(_stat.Tabs, name);
        if (CanSend && i >= 0 && i != _stat.Selected)
            _client!.SelectStat(i);
    }

    private static DreamValueType ArgType(uint mask) {
        if ((mask & 0x4) != 0) return DreamValueType.Text;
        if ((mask & 0x800) != 0) return DreamValueType.Message;
        if ((mask & 0x8) != 0) return DreamValueType.Num;
        DreamValueType t = 0;
        if ((mask & 0x10) != 0) t |= DreamValueType.File;
        if ((mask & 0x200) != 0) t |= DreamValueType.Icon;
        if ((mask & 0x400) != 0) t |= DreamValueType.Sound;
        if ((mask & 0x1) != 0) t |= DreamValueType.Mob;
        if ((mask & 0x2) != 0) t |= DreamValueType.Obj;
        if ((mask & 0x20) != 0) t |= DreamValueType.Turf;
        if ((mask & 0x100) != 0) t |= DreamValueType.Area;
        return t;
    }

    // Client to world

    private bool CanSend => _ready && _inGame && !_disposed;

    private uint? KeyOf(ClientObjectReference o) =>
        _ent.TryGetEntity(o.Entity, out var e) && _keys.TryGetValue(e.Value, out var key) ? key : null;

    /// <summary>What the mouse is on, or null for what the world does not know.</summary>
    private Native.Spot? Spot(ClientObjectReference on) {
        if (on.Type == ClientObjectReference.RefType.Turf)
            return _tiles.ContainsKey((on.TurfX, on.TurfY, _z)) ? ByondClient.Turf(on.TurfX, on.TurfY) : null;
        if (on.Type != ClientObjectReference.RefType.Entity || KeyOf(on) is not { } key)
            return null;
        var hud = _screen.TryGetValue(key, out var s) && _ent.GetNetEntity(s.Entity) == on.Entity;
        var at = !hud && _atoms.TryGetValue(key, out var a) ? a : default;
        return ByondClient.Atom(key, at.X, at.Y);
    }

    private static Native.Mouse Pointer(ClickParams p) => new() {
        Button = p.Right ? 1 : p.Middle ? 2 : 0, Ctrl = p.Ctrl ? 1 : 0, Shift = p.Shift ? 1 : 0, Alt = p.Alt ? 1 : 0,
        IconX = p.IconX + 1, IconY = p.IconY + 1, ScreenX = p.ScreenLoc.X + 1, ScreenY = p.ScreenLoc.Y + 1,
        ScreenPx = p.ScreenLoc.PixelOffsetX + 1, ScreenPy = p.ScreenLoc.PixelOffsetY + 1
    };

    public void Mouse(MouseDo what, ClientObjectReference on, ClickParams p) => Input(() => {
        if (CanSend && Spot(on) is { } spot)
            _client!.Mouse(what, spot, Pointer(p));
    });

    public void Drag(ClientObjectReference src, ClientObjectReference? over, ClickParams p) => Input(() => SendDrag(false, src, over, p));
    public void Drop(ClientObjectReference src, ClientObjectReference? over, ClickParams p) => Input(() => SendDrag(true, src, over, p));
    private void SendDrag(bool drop, ClientObjectReference src, ClientObjectReference? over, ClickParams p) {
        if (!CanSend || Spot(src) is not { } from)
            return;
        var to = over is { } o && Spot(o) is { } spot ? spot : ByondClient.Nothing;
        var m = Pointer(p);
        _log.Debug($"{_session.Name} {(drop ? "drops" : "drags")} {from.Key:x} on {to.Over}:{to.Key:x} {to.X},{to.Y}");
        if (drop)
            _client!.Mouse(MouseDo.Release, to, m);
        _client!.Drag(drop, from, to, m);
    }

    public void RepeatVerb(int id, bool held) {
        if (id < 0 || id >= _verbs.Count)
            return;
        if (!held) {
            _held.Remove(id);
        } else if (_held.Add(id) && _held.Count == 1) {
            _nextStep = default;
        }
    }

    private void StepHeld() {
        if (_held.Count == 0 || _timing.RealTime < _nextStep)
            return;
        _nextStep = _timing.RealTime + TimeSpan.FromTicks(_world.TickNs / 100);
        foreach (var id in _held)
            SendVerb(id, []);
    }

    public void RunVerb(ClientObjectReference src, int id, object?[] args) => Input(() => SendVerb(id, args, src));
    private void SendVerb(int id, object?[] args, ClientObjectReference src = default) {
        if (!CanSend || id < 0 || id >= _verbs.Count)
            return;
        if (!_scope.Contains(id)) {
            if (_verbs[id] is { } own && src.Type == ClientObjectReference.RefType.Entity && KeyOf(src) is { } of)
                RunVerb(id, own, args, given => _client!.VerbOf(own.Id, of, given));
            return;
        }
        if (_verbs[id] is not { } verb) {
            _client!.Move(MoveVerbs[id].Dir);
            return;
        }
        _log.Debug($"{_session.Name} runs {verb.Name} with {args.Length}");
        if (args.Length == 0 || args[0] is not ClientObjectReference on)
            RunVerb(id, verb, args, given => _client!.RunVerb(verb.Name, given));
        else if (on.Type == ClientObjectReference.RefType.Turf)
            RunVerb(id, verb, args[1..], given => _client!.VerbOnTurf(verb.Id, on.TurfX, on.TurfY, given));
        else if (on.Type == ClientObjectReference.RefType.Entity && KeyOf(on) is { } key)
            RunVerb(id, verb, args[1..], given => _client!.VerbOnAtom(verb.Id, key, given));
    }

    // The client chooses the ids, and the list is walked in every update.
    public void RequestResource(int id) {
        if (_wantedResources.Count < MaxWantedResources && !_wantedResources.Exists(w => w.Id == id))
            _wantedResources.Add((id, _timing.RealTime));
    }

    // A client asks as soon as it sees an icon, which can be before the bridge has the file. It asks once only, so it is
    // answered however late the file comes: a first join fetches all of the game's.
    private void ServeResources() {
        for (var i = _wantedResources.Count - 1; i >= 0; i--) {
            var (id, since) = _wantedResources[i];
            var data = _sounds.Offered(id) ?? _read.GetValueOrDefault(id) ?? _saves.GetValueOrDefault(id);
            if (data == null) {
                if (_timing.RealTime - since >= Overdue && _overdue.Add(id))
                    _log.Warning($"{_session.Name}: resource {(uint)id:x8} has not arrived in {Overdue.TotalSeconds} s");
                continue;
            }
            _log.Debug($"{_session.Name}: resource {(uint)id:x8}, {data.Length} bytes, {Convert.ToHexString(data, 0, Math.Min(6, data.Length))}");
            _session.Channel.SendMessage(new MsgResource { ResourceId = id, ResourceData = data });
            _sounds.Delivered(id, _timing.RealTime);
            _saves.Remove(id);
            _overdue.Remove(id);
            _wantedResources.RemoveAt(i);
        }
        _read.Clear();
    }

    // At a first join the map is black until its icons are here
    private void TellOfLoading() {
        var now = _timing.RealTime;
        if (!_inGame || (_loadingTold && !_loadingShown))
            return;
        var early = now - _begun < Overdue;
        var waits = early && _wantedResources.Exists(w => now - w.Since >= TimeSpan.FromSeconds(_loadingShown ? 0 : 2));
        if (waits == _loadingShown)
            return;
        _loadingShown = waits;
        _loadingTold = true;
        const string Loading = "Loading the game's files. This can take a while the first time.";
        _session.Channel.SendMessage(new MsgBrowse {
            Window = NoticeWindow, HtmlSource = waits ? $"<html><body>{Loading}</body></html>" : null, Size = (420, 90)
        });
        _log.Info($"{_session.Name} {(waits ? "waits for the game's files" : "has the game's files")}, {(now - _begun).TotalSeconds:F0} s after joining");
    }

    private void Output(string line) {
        _log.Debug($"{_session.Name} chat: {line}");
        _session.Channel.SendMessage(new MsgOutput { Value = line });
    }

    public string TypeCommand(string line) => CanSend && _reading.Wait(1000) ? $"{_client!.Command(line, out var error)} {error}" : "not in game";

    public unsafe List<string> ScreenObjects() {
        var lines = new List<string>();
        foreach (var (key, (appid, _)) in _screen)
            Describe(lines, appid, $"{key}", 0);
        return lines;
    }

    public List<string> TileLooks(int dx, int dy) {
        var lines = new List<string>();
        var (x, y) = (_world.EyeX + dx, _world.EyeY + dy);
        if (_tiles.TryGetValue((x, y, _z), out var tile))
            Describe(lines, tile, $"tile {x},{y}", 0);
        foreach (var a in _atoms.Values.Where(a => (a.X, a.Y, a.Z) == (x, y, _z)))
            Describe(lines, a.Appid, $"{((a.Key & Native.Mob) != 0 ? "mob" : "obj")} {a.Key & ~Native.Mob} dir {a.Dir} pixel {a.PixelX},{a.PixelY} {a.PixelW},{a.PixelZ}", 0);
        return lines;
    }

    private unsafe void Describe(List<string> lines, uint appid, string what, int depth) {
        if (depth > 8 || !_reading.Wait(1000) || !_client!.TryGetAppearance(appid, out var a))
            return;
        var loc = ByondClient.Text(a.ScreenLoc);
        lines.Add($"{new string(' ', depth * 2)}{what} \"{ByondClient.Text(a.Name)}\"{(loc == "" ? "" : $" at \"{loc}\"")} icon {a.Icon:x8} \"{ByondClient.Text(a.IconState)}\" "
            + $"plane {a.Plane} layer {a.Layer} blend {a.Blend} flags {a.Flags} rgba {a.Rgba:x8}"
            + (a.HasColorMatrix == 0 ? "" : $" color {string.Join(',', new ReadOnlySpan<float>(a.ColorMatrix, 20).ToArray())}"));
        for (var i = 0; i < a.UnderlayCount; i++)
            Describe(lines, a.Underlays[i], "underlay", depth + 1);
        for (var i = 0; i < a.OverlayCount; i++)
            Describe(lines, a.Overlays[i], "overlay", depth + 1);
    }

    /// <summary>For the bridge_status command. The times are the longest and the average since it was last asked.</summary>
    public string Status {
        get {
            var text = !_ready ? "logging in" : $"{(_inGame ? "in game" : "in the lobby of the bridge")}, at {_world.EyeX},{_world.EyeY},{_world.Z} "
                + $"view {_world.ViewW}x{_world.ViewH}, {_tiles.Count} tiles, {_atoms.Count} atoms ({_entities.Count} shown), {_screen.Count} on screen, "
                + $"{_looks.Count} looks ({_made.Count} sent), {_verbs.Count} verbs, {_sounds.Playing} sounds ({_sounds.Started} so far), {_running.Count} animations, {_images.Count} images, {_contents.Count} with vis_contents, {_children.Count} drawn for those, {_wantedResources.Count} files waited for, "
                + $"update max {_slowest.TotalMilliseconds:f1} ms, mean {(_updates == 0 ? 0 : _spent.TotalMilliseconds / _updates):f1} ms";
            (_slowest, _spent, _updates) = (default, default, 0);
            return text;
        }
    }

    private TimeSpan _slowest, _spent;
    private int _updates;

    private static string? OrNull(string s) => s == "" ? null : s;
    // A text macro (\the, \improper) is the byte 0xFF and a selector
    private static unsafe string Plain(byte* s) => Macro().Replace(ByondClient.Text(s), "");
    [GeneratedRegex("\uFFFD.", RegexOptions.Singleline)] private static partial Regex Macro();
}
