using System;
using System.Collections.Generic;
using System.Linq;
using OpenDreamShared.Dream;
using Robust.Shared.GameObjects;

namespace OpenDreamBridge;

/// <summary>
/// client.images and vis_contents. Both become entities off the map which their holder names in its appearance's
/// vis_contents: an image has to follow its holder, and to animate apart from it. The client does not put what a screen
/// object holds on the screen, so that gets a place on the screen of its own.
/// </summary>
public sealed partial class Player {
    /// <summary>Where a holder leaves its children, all worked out, as the client draws them without its holder's offsets.</summary>
    private readonly record struct Place(int X, int Y, float Layer, int Plane, int Dir, uint? Screen);

    /// <summary>What a child takes from its holder.</summary>
    private readonly record struct Hold(float Layer, int Plane, bool InheritId);

    private readonly record struct ChildKey(Holder Child, Place Place, Hold Hold);

    /// <summary>What a holder shows besides itself: a list of <see cref="_visLists"/>, and an image drawn in its stead.</summary>
    private readonly record struct Held(int Vis, uint? Override);

    // The client sorts equal layers by entity. A child comes just above its holder, by less than DM code tells apart.
    private const float LayerStep = 0.0002f;
    private const int MaxDepth = 8;
    // Whether the client draws map controls besides the main one, such as the picture of a camera console
#if VGSTATION
    private const bool SecondMaps = true;
#else
    private const bool SecondMaps = false;
#endif

    private readonly Dictionary<Holder, Holder[]> _contents = new();
    private readonly Dictionary<uint, Native.Image> _images = new();
    private Dictionary<(Holder Holder, bool Screen), Held> _holding = new();
    private readonly List<NetEntity[]> _visLists = [[]];
    private readonly Dictionary<string, int> _visIds = new() { [""] = 0 };

    private readonly Dictionary<ChildKey, EntityUid> _children = new();
    private readonly Dictionary<Holder, List<EntityUid>> _copies = new(); // The children that show an atom or image
    private readonly Dictionary<EntityUid, Look> _childLooks = new(); // Without the child's own offsets
    private readonly SortedDictionary<int, EntityUid> _spare = new(); // By age, so that the same ones come back
    private readonly HashSet<ChildKey> _used = new();

    private void SyncChildren(bool changed) {
        foreach (var (holder, members) in _news!.Vis) {
            changed = true;
            if (members.Length == 0)
                _contents.Remove(holder);
            else
                _contents[holder] = members;
        }
        foreach (var i in _news.Images) {
            changed = true;
            if (i.Removed != 0)
                _images.Remove(i.Id);
            else
                _images[i.Id] = i;
        }
        if (!changed || _contents.Count + _images.Count + _holding.Count == 0)
            return;

        var images = _images.Values.ToLookup(i => i.X > 0 ? Holder.Turf(i.X, i.Y, i.Z) : Holder.Atom(i.Key));
        ILookup<(int, int, int), Native.Atom>? standing = null;
        if (_contents.Values.Any(m => m.Any(h => h.Kind == HolderKind.Turf)))
            standing = _atoms.Values.Where(a => a.X > 0).ToLookup(a => (a.X, a.Y, a.Z));

        _used.Clear();
        var now = new Dictionary<(Holder, bool), Held>();
        var path = new List<Holder>();
        foreach (var holder in _contents.Keys.Concat(images.Select(g => g.Key)).Distinct()) {
            if (holder.Kind == HolderKind.Turf) {
                if (holder.Z == _z && _tiles.TryGetValue((holder.X, holder.Y, holder.Z), out var tile))
                    Root(holder, new Look(tile), false);
            } else if (holder.Kind == HolderKind.Atom) {
                if (_entities.ContainsKey(holder.Key))
                    Root(holder, LookOf(_atoms[holder.Key]), false);
                if (_screen.TryGetValue(holder.Key, out var s) && _onHud.Contains(s.Entity)
                    && (SecondMaps || _ent.GetComponent<DMISpriteComponent>(s.Entity).Loc.MapControl == null))
                    Root(holder, new Look(s.Appid), true);
            }
        }

        foreach (var (key, e) in _children.Where(c => !_used.Contains(c.Key)).ToList()) {
            _children.Remove(key);
            Release(key.Child, e);
        }
        var before = _holding;
        _holding = now;
        var tiles = new List<Holder>();
        foreach (var root in before.Keys.Union(now.Keys)) {
            if (before.GetValueOrDefault(root) == now.GetValueOrDefault(root))
                continue;
            var (holder, screen) = root;
            if (holder.Kind == HolderKind.Turf)
                tiles.Add(holder);
            else if (screen && _screen.TryGetValue(holder.Key, out var s))
                SetLook(s.Entity, ScreenLook(holder.Key, s.Appid));
            else if (!screen && _entities.TryGetValue(holder.Key, out var e))
                SetLook(e, RootLook(_atoms[holder.Key]));
        }
        SetTiles(tiles);
        return;

        void Root(Holder holder, Look look, bool screen) {
            if (!_client!.TryGetAppearance(look.Appid, out var a))
                return;
            path.Clear();
            var at = new Place(a.PixelX + a.PixelW + look.X + look.W, a.PixelY + a.PixelZ + look.Y + look.Z, a.Layer, Plane(a, 0, false),
                look.Dir != 0 ? look.Dir : a.Dir, screen ? holder.Key : null);
            uint? instead = null;
            var own = new List<Native.Image>();
            foreach (var i in images[holder].OrderBy(i => i.Id))
                if (_client.TryGetAppearance(i.Appid, out var shown) && shown.IsOverride != 0)
                    instead = i.Appid;
                else
                    own.Add(i);
            var vis = Walk(holder, at, own);
            if (vis != 0 || instead != null)
                now[(holder, screen)] = new Held(vis, instead);
        }

        int Walk(Holder holder, Place at, List<Native.Image> own) {
            var list = new List<EntityUid>();
            var above = 0;
            path.Add(holder);
            foreach (var i in own)
                Put(Holder.Image(i.Id), i.Appid, default, at);
            var members = _contents.GetValueOrDefault(holder) ?? [];
            var turfs = members.Where(m => m.Kind == HolderKind.Turf).ToList();
            var (left, bottom) = turfs.Count == 0 ? (0, 0) : (turfs.Min(t => t.X), turfs.Min(t => t.Y));
            foreach (var m in members) {
                if (m.Kind == HolderKind.Atom) {
                    if (_atoms.TryGetValue(m.Key, out var a))
                        Put(m, a.Appid, a, at);
                    continue;
                }
                // Turfs keep their places relative to each other, and bring what stands on them
                if (!_tiles.TryGetValue((m.X, m.Y, m.Z), out var tile))
                    continue;
                var there = at with { X = at.X + (m.X - left) * _world.IconW, Y = at.Y + (m.Y - bottom) * _world.IconH };
                Put(m, tile, default, there);
                foreach (var a in standing![(m.X, m.Y, m.Z)])
                    Put(Holder.Atom(a.Key), a.Appid, a, there);
            }
            path.RemoveAt(path.Count - 1);
            return at.Screen != null ? 0 : VisId(list);

            void Put(Holder child, uint appid, Native.Atom atom, Place p) {
                if (path.Count > MaxDepth || path.Contains(child) || !_client!.TryGetAppearance(appid, out var a))
                    return;
                var image = child.Kind == HolderKind.Image;
                var flags = image ? 0 : (VisFlags)a.VisFlags;
                if ((flags & VisFlags.Hide) != 0)
                    return;
                above++;
                var layer = (flags & VisFlags.InheritLayer) != 0 || a.Layer < 0 || a.Layer == p.Layer
                    ? p.Layer + ((flags & VisFlags.Underlay) != 0 ? -above : above) * LayerStep : a.Layer;
                var plane = (flags & VisFlags.InheritPlane) != 0 ? p.Plane : Plane(a, p.Plane, image);
                var dir = image ? a.OwnDir != 0 ? 0 : p.Dir : (flags & VisFlags.InheritDir) != 0 ? p.Dir : atom.Dir;
                var root = path[0];
                var inherit = (flags & VisFlags.InheritId) != 0 || child.Kind == HolderKind.Turf || image && root.Kind == HolderKind.Turf;

                var hold = new Hold(layer, plane, inherit);
                var key = new ChildKey(child, p with { Dir = (flags & VisFlags.InheritDir) != 0 ? p.Dir : 0, Layer = 0, Plane = 0 }, hold);
                var e = Child(key);
                list.Add(e);
                var look = new Look(appid, dir, p.X + atom.PixelX, p.Y + atom.PixelY, atom.PixelW, atom.PixelZ) { Hold = hold };
                if (child.Kind == HolderKind.Atom && !(inherit && p.Screen != null))
                    _keys[e] = child.Key;
                else if ((image || p.Screen != null) && root.Kind == HolderKind.Atom)
                    _keys[e] = root.Key;

                var inner = new Place(look.X + look.W + a.PixelX + a.PixelW, look.Y + look.Z + a.PixelY + a.PixelZ, layer, plane,
                    dir != 0 ? dir : a.Dir, p.Screen);
                look = look with { Vis = Walk(child, inner, []) };
                _childLooks[e] = look with { X = p.X, Y = p.Y, W = 0, Z = 0 };
                SetLook(e, look);
                if (p.Screen is { } holderKey)
                    PutOnScreen(e, _ent.GetComponent<DMISpriteComponent>(_screen[holderKey].Entity).Loc);
            }
        }
    }

    private static int Plane(in Native.Appearance a, int holder, bool image) {
        var plane = a.HasPlane != 0 || image ? a.Plane : 0;
        return plane < -10000 ? holder + plane + 32767 : plane;
    }

    private EntityUid Child(ChildKey key) {
        _used.Add(key);
        if (_children.TryGetValue(key, out var e))
            return e;
        if (_spare.Count > 0) {
            var (id, spare) = _spare.First();
            _spare.Remove(id);
            e = spare;
        } else {
            e = Spawn(false, default);
            _pvs.AddForceSend(e, _session);
        }
        _children[key] = e;
        if (!_copies.TryGetValue(key.Child, out var copies))
            _copies[key.Child] = copies = new();
        copies.Add(e);
        return e;
    }

    private void Release(Holder child, EntityUid e) {
        if (_copies.TryGetValue(child, out var copies) && copies.Remove(e) && copies.Count == 0)
            _copies.Remove(child);
        _keys.Remove(e);
        _childLooks.Remove(e);
        if (_running.ContainsKey(e))
            Settle(e);
        if (_onHud.Remove(e))
            _screenSystem.Hide(e, _session);
        _spare[_ent.GetNetEntity(e).Id] = e;
    }

    private int VisId(List<EntityUid> entities) {
        var ids = entities.Select(e => _ent.GetNetEntity(e)).ToArray();
        var name = string.Join(' ', ids.Select(i => i.Id));
        if (!_visIds.TryGetValue(name, out var id)) {
            _visIds[name] = id = _visLists.Count;
            _visLists.Add(ids);
        }
        return id;
    }

    private Look WithHeld(Look look, Holder holder, bool screen) =>
        _holding.TryGetValue((holder, screen), out var held) ? look with { Vis = held.Vis, Override = held.Override } : look;
    private Look RootLook(Native.Atom a) => WithHeld(LookOf(a), Holder.Atom(a.Key), false);
    private Look ScreenLook(uint key, uint appid) => WithHeld(new Look(appid) { OnScreen = true }, Holder.Atom(key), true);
    private Look TurfLook(int x, int y, int z, uint appid) => WithHeld(new Look(appid), Holder.Turf(x, y, z), false);

    private void ClearChildren() {
        foreach (var e in _children.Values.Concat(_spare.Values)) {
            _pvs.RemoveForceSend(e, _session);
            if (_onHud.Remove(e))
                _screenSystem.Hide(e, _session);
            _ent.DeleteEntity(e);
        }
        _children.Clear();
        _spare.Clear();
        _copies.Clear();
        _childLooks.Clear();
        _contents.Clear();
        _images.Clear();
        _holding.Clear();
        _early.Clear();
    }
}
