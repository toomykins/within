using System;
using System.Collections.Generic;
using OpenDreamShared.Dream;
using OpenDreamShared.Input;
using OpenDreamShared.Network.Messages;
using OpenDreamShared.Rendering;
using Robust.Shared.GameObjects;
using Robust.Shared.GameStates;
using Robust.Shared.IoC;
using Robust.Shared.Player;
using Robust.Shared.Serialization;

namespace OpenDreamBridge;

public interface IBridgePlayers {
    Player? Find(ICommonSession session);
}

[RegisterComponent]
public sealed partial class DMISpriteComponent : SharedDMISpriteComponent {
    public uint? Appearance;
    public ScreenLocation Loc = new(0, 0, 0, 0);
#if VGSTATION
    public AnimateCall[]? Animations;
#endif
}

/// <summary>Holds every appearance any player has been sent. Ids are shared, and each is sent only to its own player.</summary>
public sealed partial class BridgeAppearances : OpenDreamShared.Rendering.SharedAppearanceSystem {
    [Dependency] private IRobustSerializer _serializer = default!;
    private readonly Dictionary<uint, ImmutableAppearance> _all = new();
    private uint _next;

    public override void Initialize() {
        Add(new ImmutableAppearance(MutableAppearance.Default, this)); // The client expects id 0 to be the blank appearance
        SubscribeLocalEvent<DMISpriteComponent, ComponentGetState>((EntityUid _, DMISpriteComponent c, ref ComponentGetState a) =>
#if VGSTATION
            a.State = new SharedDMISpriteComponent.DMISpriteComponentState(c.Appearance, c.Loc, c.Animations));
#else
            a.State = new SharedDMISpriteComponent.DMISpriteComponentState(c.Appearance, c.Loc));
#endif
    }

    public void Add(ImmutableAppearance a) {
        a.MarkRegistered(_next);
        _all[_next++] = a;
    }

    public void SendBlank(ICommonSession s) => s.Channel.SendMessage(new MsgAllAppearances(new() { [0] = _all[0] }));

    public void Send(List<ImmutableAppearance> list, ICommonSession s) {
        using var data = MsgAllAppearances.CompressAppearances(list, list.Count, _serializer);
        RaiseNetworkEvent(new NewAppearancesEvent(data.ToArray()), s.Channel);
    }

    /// <summary>Sends a flick or a step of an animation.</summary>
    public void Show(EntityEventArgs e, ICommonSession s) => RaiseNetworkEvent(e, s.Channel);

    public void Forget(IEnumerable<uint> ids) {
        foreach (var id in ids)
            _all.Remove(id);
    }

    public ImmutableAppearance? Find(uint id) => _all.GetValueOrDefault(id);

    public void Remove(uint[] ids, ICommonSession s) {
        RaiseNetworkEvent(new RemoveAppearancesEvent(ids), s.Channel);
        Forget(ids);
    }

    public override ImmutableAppearance MustGetAppearanceById(uint id) => _all[id];
    public override void RemoveAppearance(ImmutableAppearance a) { }
}

public sealed partial class BridgeInput : SharedMouseInputSystem {
    [Dependency] private IBridgePlayers _players = default!;

    public override void Initialize() {
#if VGSTATION
        SubscribeNetworkEvent<AtomPressedEvent>((e, a) => _players.Find(a.SenderSession)?.Mouse(MouseDo.Press, e.Atom, e.Params));
        SubscribeNetworkEvent<AtomClickedEvent>((e, a) => _players.Find(a.SenderSession)?.Mouse(MouseDo.Release | MouseDo.Click, e.ClickedAtom, e.Params));
        SubscribeNetworkEvent<AtomDraggedEvent>((e, a) => {
            var player = _players.Find(a.SenderSession);
            if (e.Dropped)
                player?.Drop(e.SrcAtom, e.Over.Atom, e.Over.Params);
            else
                player?.Drag(e.SrcAtom, e.Over.Atom, e.Over.Params);
        });
#else
        // This client says nothing until the button is let go of, and calls it a drag when the mouse went 3 pixels
        const MouseDo All = MouseDo.Press | MouseDo.Release | MouseDo.Click;
        SubscribeNetworkEvent<AtomClickedEvent>((e, a) => _players.Find(a.SenderSession)?.Mouse(All, e.ClickedAtom, e.Params));
        SubscribeNetworkEvent<AtomDraggedEvent>((e, a) => {
            if (_players.Find(a.SenderSession) is not { } player)
                return;
            if (e.OverAtom is { } over && over.Equals(e.SrcAtom)) {
                player.Mouse(All, e.SrcAtom, e.Params);
                return;
            }
            player.Mouse(MouseDo.Press, e.SrcAtom, e.Params);
            player.Drag(e.SrcAtom, e.OverAtom, e.Params);
            player.Drop(e.SrcAtom, e.OverAtom, e.Params);
        });
#endif
        SubscribeNetworkEvent<StatClickedEvent>((e, a) => _players.Find(a.SenderSession)?.ClickStat(e.AtomRef, e.Params));
    }
}

public sealed partial class BridgeVerbs : VerbSystem {
    [Dependency] private IBridgePlayers _players = default!;

    public override void Initialize() {
        SubscribeNetworkEvent<ExecuteVerbEvent>((e, a) => _players.Find(a.SenderSession)?.RunVerb(e.Src, e.VerbId, e.Arguments));
        SubscribeNetworkEvent<RegisterRepeatVerbEvent>((e, a) => _players.Find(a.SenderSession)?.RepeatVerb(e.VerbId, true));
        SubscribeNetworkEvent<UnregisterRepeatVerbEvent>((e, a) => _players.Find(a.SenderSession)?.RepeatVerb(e.VerbId, false));
#if VGSTATION
        SubscribeNetworkEvent<RequestVerbChoicesEvent>((e, a) => {
            RaiseNetworkEvent(new VerbChoicesEvent(e.RequestId, null, false), a.SenderSession.Channel); // Then it asks nothing more
            _players.Find(a.SenderSession)?.RunVerb(e.Src, e.VerbId, e.Arguments);
        });
#endif
    }

    public void Register(int id, VerbInfo verb, ICommonSession s) => RaiseNetworkEvent(new RegisterVerbEvent(id, verb), s.Channel);
#if VGSTATION
    public void Invalid(int id, string argument, ICommonSession s) => RaiseNetworkEvent(new InvalidVerbArgumentEvent(id, argument), s.Channel);
#endif
    public void SetScope(List<int> ids, ICommonSession s) => RaiseNetworkEvent(new UpdateClientVerbsEvent(ids), s.Channel);
}

public sealed class BridgeScreen : SharedScreenOverlaySystem {
    public void Show(EntityUid e, ICommonSession s) => RaiseNetworkEvent(new AddScreenObjectEvent(GetNetEntity(e)), s.Channel);
    public void Hide(EntityUid e, ICommonSession s) => RaiseNetworkEvent(new RemoveScreenObjectEvent(GetNetEntity(e)), s.Channel);
}
