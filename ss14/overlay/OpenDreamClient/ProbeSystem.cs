using System.Linq;
using OpenDreamClient.Input.ContextMenu;
using OpenDreamClient.Interface;
using OpenDreamClient.Rendering;
using OpenDreamClient.Resources;
using OpenDreamShared.Dream;
using Robust.Client.Player;
using Robust.Shared.Audio.Components;
using Robust.Shared.Map.Components;
using static OpenDreamShared.Input.SharedMouseInputSystem;

namespace OpenDreamClient;

/// <summary>For tests/probe.sh: plays a fixed script in tests/world/abi.dm and logs what the client holds.</summary>
internal sealed partial class ProbeSystem : EntitySystem {
    [Dependency] private ClientAppearanceSystem _app = default!;
    [Dependency] private ClientScreenOverlaySystem _screen = default!;
    [Dependency] private ClientVerbSystem _verbs = default!;
    [Dependency] private IDreamInterfaceManager _interface = default!;
    [Dependency] private IDreamResourceManager _resources = default!;
    [Dependency] private IPlayerManager _players = default!;
    [Dependency] private SharedMapSystem _maps = default!;
    [Dependency] private SharedTransformSystem _x = default!;

    private readonly ISawmill _log = Logger.GetSawmill("probe");
    private float _t;
    private int _step;
    private bool _flicked;
    private readonly Dictionary<string, string> _pageFiles = new();
    private readonly System.Diagnostics.Stopwatch _dance = new();

    public override void Initialize() => UpdatesOutsidePrediction = true;

    public override void FrameUpdate(float dt) {
        if (_players.LocalEntity == null || _players.LocalSession?.Name != "localhost@probe")
            return;
        _t += dt;
        foreach (var name in new[] { "sign.txt", "notice.txt" }) {
            using var file = _resources.OpenCacheFile(name);
            if (file == null || new System.IO.StreamReader(file).ReadToEnd().Trim() is var text && _pageFiles.GetValueOrDefault(name) == text)
                continue;
            _pageFiles[name] = text;
            _log.Info($"PAGE FILE {name} {text}");
        }
        if (_step == 4 && !_dance.IsRunning && Find("dancer") is { } moved && Comp<DMISpriteComponent>(moved).Icon.Appearance!.PixelOffset.X > 0)
            _dance.Start();
        if (_step == 4 && !_flicked && Find("dancer") is { } d && _app.GetMovableFlick(d) is { } flick) {
            _flicked = true;
            _log.Info($"FLICKED {flick.IconState}");
        }
        if (_t < 1.5f)
            return;
        _t = 0;
        GiveFiles(_step);
        switch (_step++) {
            case 0:
                Report();
                if (Find("crate") is { } crate)
                    Click(new(GetNetEntity(crate)), new(new(5, 3, 0, 0), false, false, false, false, false, 9, 9));
                Click(new(new Vector2i(6, 6), 1), new(new(1, 3, 0, 0), false, false, true, false, false, 0, 0));
                if (_verbs.FindVerbWithCommandName("poke") is { } poke && Find("crate") is { } target)
                    _verbs.ExecuteVerb(poke.Src, poke.Id, [new ClientObjectReference(GetNetEntity(target))]);
                if (Find("crate") is { } dragged && Find("dancer") is { } onto) {
                    var box = new ClientObjectReference(GetNetEntity(dragged));
                    Drag(box, new ClientObjectReference(new Vector2i(6, 6), 1), new(new(5, 3, 0, 0), false, false, false, false, false, 9, 9));
                    Drag(box, new ClientObjectReference(GetNetEntity(onto)), new(new(5, 3, 0, 0), false, false, false, false, false, 9, 9));
                    Drag(box, null, new(new(5, 3, 0, 0), false, false, false, false, false, 9, 9));
                }
                if (Find("crate") is { } clicked) {
                    var menu = _verbs.GetExecutableVerbs(new ClientObjectReference(GetNetEntity(clicked))).ToList();
                    _log.Info($"MENU of the crate: {string.Join(' ', VerbMenuPopup.MenuOrder(menu).Select(v => v.VerbInfo.GetCommandName()))}");
                    foreach (var kick in menu.Where(v => v.VerbInfo.GetCommandName() == "kick"))
                        _verbs.ExecuteVerb(kick.Src, kick.Id, []);
                }
                _interface.RunCommand(".south", true);
                break;
            case 1:
                _interface.StopRepeatingCommand(".south");
                _log.Info($"WALKED {(Find("Guest") is { } p ? _x.GetWorldPosition(p) : null)} eye {_x.GetWorldPosition(_players.LocalEntity.Value)}");
                break;
            case 2:
                _interface.RunCommand("shout \"héllo there\"");
                break;
            case 3:
                Report();
                _interface.RunCommand("noise");
                _interface.RunCommand("dance");
                _interface.RunCommand("wave");
                _interface.RunCommand("lights");
                _interface.RunCommand("popup");
                var buttons = EntityQueryEnumerator<DMISpriteComponent>();
                while (buttons.MoveNext(out var e, out var s))
                    if (s.Icon.Appearance?.Name == "button" && _screen.ScreenObjects.Contains(e))
                        Click(new(GetNetEntity(e)), new(new(5, 3, 0, 0), false, false, false, false, false, 9, 9));
                break;
            case 5:
                // Not asked of the client's sound engine, whose answer throws for a file it was sent
                _log.Info($"SOUNDS {string.Join(' ', EntityQuery<AudioComponent>().Where(a => a.Looping).Select(a => MathF.Round(100 * MathF.Pow(10, a.Params.Volume / 10))).Order())}");
                // 100 pixels in 10 seconds, from 10
                var at = Find("dancer") is { } dancer ? Comp<DMISpriteComponent>(dancer).Icon.Appearance!.PixelOffset.X : 0;
                _log.Info($"DANCING {(Math.Abs(at - 10 - 100 * Eased(_dance.Elapsed.TotalSeconds / 10)) < 4 ? "in step" : "out of step")} at {at} after {_dance.Elapsed.TotalSeconds:f2} s");
                Report();
                break;
            case 8:
                _log.Info("DONE");
                break;
            case > 8:
                var tiles = 0;
                var grids = EntityQueryEnumerator<MapGridComponent>();
                while (grids.MoveNext(out var g, out var gc))
                    tiles += _maps.GetAllTiles(g, gc).Count();
                _log.Info($"LATER {tiles} tiles, {(Find("crate") == null ? "no" : "a")} crate");
                break;
        }
    }

    private EntityUid? Find(string name) {
        var es = EntityQueryEnumerator<DMISpriteComponent>();
        while (es.MoveNext(out var e, out var s))
            if (s.Icon.Appearance?.Name.StartsWith(name) == true)
                return e;
        return null;
    }

    private string Held(ImmutableAppearance a) => string.Concat(a.VisContents.Select(v =>
        TryComp<DMISpriteComponent>(GetEntity(v), out var s) ? $" holds {s.Icon.Appearance?.Name} {s.Icon.Appearance?.PixelOffset}" : " holds ?"));

    private void Report() {
        var grids = EntityQueryEnumerator<MapGridComponent>();
        while (grids.MoveNext(out var g, out var gc))
            foreach (var k in _maps.GetAllTiles(g, gc).GroupBy(t => t.Tile.TypeId)) {
                var name = "?";
                _app.LoadAppearance((uint)k.Key, a => name = a.Name);
                _app.LoadAppearance((uint)k.Key, a => name += Held(a));
                _log.Info($"TILES {name} x{k.Count()} first={k.First().GridIndices} flags={k.First().Tile.Flags}");
            }
        var es = EntityQueryEnumerator<DMISpriteComponent>();
        while (es.MoveNext(out var e, out var s)) {
            if (s.Icon.Appearance is not { } a || a.Name == "")
                continue;
            _log.Info($"ATOM {a.Name} dmi={s.Icon.DMI != null} pos={_x.GetWorldPosition(e)} offset={a.PixelOffset} dir={a.Direction} color={a.Color.ToHex()} overlays={a.Overlays.Length}{Held(a)} bare={a.Overlays.Count(o => o.Icon == null)} plane={a.Plane} layer={a.Layer} screen={_screen.ScreenObjects.Contains(e)}");
        }
        _log.Info($"VERBS {string.Join(' ', _verbs.GetExecutableVerbs(true).Select(v => v.VerbInfo.GetCommandName()))}");
    }
}
