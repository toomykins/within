using System;
using System.Collections.Generic;
using System.Linq;
using OpenDreamShared.Dream;
using Robust.Shared.GameObjects;
using Robust.Shared.Maths;
#if VGSTATION
using OpenDreamShared.Rendering;
#endif
using SharedAppearanceSystem = OpenDreamShared.Rendering.SharedAppearanceSystem;

namespace OpenDreamBridge;

// animate() and flick()
public sealed partial class Player {
    /// <summary>An animation the client is running, and how the atom looks once it ends, as <see cref="LookOf(EntityUid, uint)"/> has it.</summary>
    private sealed record Running(uint Key, Look End, TimeSpan? Until, ByondEffect Effect);

    private readonly Dictionary<EntityUid, Running> _running = new();
    private readonly List<EntityEventArgs> _shows = new(); // sent once the appearances they name have been

    private readonly List<(ByondEffect Effect, TimeSpan Since)> _early = new();

    private void SyncEffects() {
        var now = _timing.RealTime;
        while (_client!.NextEffect() is { } e) {
            switch (e.Kind) {
                case EffectKind.Sound: _sounds.Play(e, now, _client.Resource); break;
                case EffectKind.SoundStop: _sounds.Stop(e.Channel); break;
                case EffectKind.Flick: Flick(e); break;
                case EffectKind.Animate:
                    foreach (var entity in Shown(e.Key))
                        Animate(entity, e);
                    break;
                case EffectKind.AnimateImage: _early.Add((e, now)); break;
            }
        }
        // An image's animation may come before the image
        foreach (var early in _early.ToList()) {
            var copies = _copies.GetValueOrDefault(Holder.Image(early.Effect.Key));
            foreach (var entity in copies ?? [])
                Animate(entity, early.Effect);
            if (copies != null || now - early.Since > TimeSpan.FromSeconds(1))
                _early.Remove(early);
        }
        _sounds.Update(now, _client.Resource);
        foreach (var (entity, r) in _running.Where(r => r.Value.Until < now).ToList())
            Settle(entity);
    }

    private void Show(EntityUid entity, EntityEventArgs e) {
        if (!Unseen(entity))
            _shows.Add(e);
    }

    private IEnumerable<EntityUid> Shown(uint key) {
        if (_entities.TryGetValue(key, out var onMap))
            yield return onMap;
        if (_screen.TryGetValue(key, out var onScreen))
            yield return onScreen.Entity;
        foreach (var copy in _copies.GetValueOrDefault(Holder.Atom(key)) ?? [])
            yield return copy;
    }

    private void Flick(ByondEffect e) {
        _log.Debug($"flick {e.Key:x} {e.X},{e.Y} \"{e.IconState}\" of {e.Resource:x8}");
        var state = e.IconState == "" ? null : e.IconState;
        if (e.X > 0) {
            if (e.Z == _z && _tiles.ContainsKey((e.X, e.Y, e.Z)) && (!BlackOut || _seenTiles.Contains((e.X, e.Y, e.Z))))
                _shows.Add(new SharedAppearanceSystem.FlickEvent(new(new Vector2i(e.X, e.Y), (int)_map), unchecked((int)e.Resource), state));
            return;
        }
        foreach (var entity in Shown(e.Key))
            Show(entity, new SharedAppearanceSystem.FlickEvent(new(_ent.GetNetEntity(entity)), unchecked((int)e.Resource), state));
    }

#if VGSTATION
    private uint _animateCalls;

    private void Animate(EntityUid entity, ByondEffect e) {
        var before = _running.GetValueOrDefault(entity);
        var sprite = _ent.GetComponent<DMISpriteComponent>(entity);
        var now = _timing.CurTime;
        if (e.Steps.Length == 0) {
            if (before != null && sprite.Appearance is { } look)
                Send([new AnimateCall(++_animateCalls, now, look, look, TimeSpan.Zero, 0, 1, AnimationFlags.AnimationEndNow, TimeSpan.Zero, false, true)]);
            _running.Remove(entity);
            return;
        }
        _log.Debug($"animate {e.Key:x}: {e.Steps.Length} steps, {e.Steps.Sum(s => s.Ms)} ms, loop {e.Steps[0].Loop}, replaces {e.Replaces}");
        var fresh = e.Replaces || before == null;
        var loop = e.Steps[0].Loop < 1 ? -1 : e.Steps[0].Loop;
        var calls = new List<AnimateCall>();
        foreach (var s in e.Steps) {
            if (Resolve(LookOf(entity, s.From)) is not { } from || Resolve(LookOf(entity, s.To)) is not { } to)
                return;
            var first = fresh && calls.Count == 0;
            calls.Add(new AnimateCall(++_animateCalls, now, from, to, TimeSpan.FromMilliseconds(s.Ms), (AnimationEasing)s.Easing, loop,
                AnimationFlags.None, first ? TimeSpan.FromMilliseconds(s.DelayMs) : TimeSpan.Zero, !first, first));
        }
        var length = AnimateCall.GetPlayTime(TimeSpan.FromMilliseconds(e.Steps.Sum(s => (double)s.Ms)), loop);
        TimeSpan? until = length == TimeSpan.MaxValue || !fresh && before!.Until == null ? null
            : (fresh ? _timing.RealTime + TimeSpan.FromMilliseconds(e.Steps[0].DelayMs) : before!.Until!.Value) + length;
        _running[entity] = new Running(e.Key, LookOf(entity, e.Steps[^1].To), until, fresh ? e : before!.Effect);
        Send(fresh ? calls : (sprite.Animations ?? []).Concat(calls));

        void Send(IEnumerable<AnimateCall> all) {
            sprite.Animations = all.ToArray();
            _ent.Dirty(entity, sprite);
        }
    }

    private bool Expected(EntityUid entity, Look look) => false; // It goes on with an animation when the look changes
#else
    // The client starts from whatever it shows, ignores delays, and freezes on EASE_IN and EASE_OUT. So where the
    // animation starts and how long it waits are steps too, and the easing goes without those flags.
    private void Animate(EntityUid entity, ByondEffect e) {
        var before = _running.GetValueOrDefault(entity);
        if (e.Steps.Length == 0) {
            if (before != null)
                Settle(entity);
            return;
        }
        _log.Debug($"animate {e.Key:x}: {e.Steps.Length} steps, {e.Steps.Sum(s => s.Ms)} ms, loop {e.Steps[0].Loop}, replaces {e.Replaces}");
        var steps = new List<(uint Look, float Ms, int Easing)>();
        var fresh = e.Replaces || before == null;
        if (fresh) {
            if (Resolve(LookOf(entity, e.Steps[0].From)) is not { } from)
                return;
            steps.Add((from, 0, 0));
            if (e.Steps[0].DelayMs > 0)
                steps.Add((from, e.Steps[0].DelayMs, 0));
        }
        foreach (var s in e.Steps) {
            if (Resolve(LookOf(entity, s.To)) is not { } to)
                return;
            // Without its flags every curve is an EASE_OUT there; a straight line is nearer to an EASE_IN
            steps.Add((to, s.Ms, (s.Easing & 0xC0) == 0x40 && (s.Easing & 0x3F) != 8 ? 0 : s.Easing & 0x3F));
        }
        var loop = e.Steps[0].Loop < 1 ? -1 : e.Steps[0].Loop - 1;
        for (var i = 0; i < steps.Count; i++)
            Show(entity, new SharedAppearanceSystem.AnimationEvent(_ent.GetNetEntity(entity), steps[i].Look,
                TimeSpan.FromTicks(Math.Max(1, (long)(steps[i].Ms * TimeSpan.TicksPerMillisecond))), (AnimationEasing)steps[i].Easing, loop,
                AnimationFlags.None, 0, !fresh || i > 0, null));

        var length = TimeSpan.FromMilliseconds(steps.Sum(s => (double)s.Ms) * Math.Max(1, loop + 1));
        TimeSpan? until = loop < 0 || !fresh && before!.Until == null ? null : (fresh ? _timing.RealTime : before!.Until!.Value) + length;
        _running[entity] = new Running(e.Key, LookOf(entity, e.Steps[^1].To), until, fresh ? e : before!.Effect);
    }

    /// <summary>Whether an atom's new look is only where its animation is going, which must not cut it short.</summary>
    private bool Expected(EntityUid entity, Look look) {
        if (!_running.TryGetValue(entity, out var r))
            return false;
        if (LookOf(entity, look.Appid) == r.End)
            return true;
        _running.Remove(entity); // The client drops it for the new look
        // One without end is started again when the atom only turned or shifted
        if (r.Until == null && look.Appid == r.End.Appid)
            Animate(entity, r.Effect with { Replaces = true });
        return false;
    }
#endif

    // A step's appearance has the atom's own offsets in it already, but not its direction
    private Look LookOf(EntityUid entity, uint appid) {
        if (_childLooks.TryGetValue(entity, out var child))
            return child with { Appid = appid };
        if (!_keys.TryGetValue(entity, out var key))
            return new Look(appid);
        return _entities.TryGetValue(key, out var onMap) && onMap == entity
            ? RootLook(_atoms[key]) with { Appid = appid, X = 0, Y = 0, W = 0, Z = 0 } : ScreenLook(key, appid);
    }

    private static Look LookOf(Native.Atom a) => new(a.Appid, a.Dir, a.PixelX, a.PixelY, a.PixelW, a.PixelZ);

    // Has the client show the atom's own look again, whatever the animation left
    private void Settle(EntityUid entity) {
        _running.Remove(entity);
        if (!_ent.TryGetComponent<DMISpriteComponent>(entity, out var s))
            return;
#if VGSTATION
        s.Animations = null;
#endif
        _ent.Dirty(entity, s);
    }

    private void SendShows() {
        foreach (var e in _shows)
            _appearances.Show(e, _session);
        _shows.Clear();
    }
}
