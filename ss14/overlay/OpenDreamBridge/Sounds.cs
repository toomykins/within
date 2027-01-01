using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using OpenDreamShared.Network.Messages;
using Robust.Shared.Log;
using Robust.Shared.Network;

namespace OpenDreamBridge;

public sealed class Sounds(INetChannel to, ISawmill log) {
    private const int Channels = 1024;
    private static readonly TimeSpan RestartEvery = TimeSpan.FromSeconds(0.25);

    private sealed record File(int Id, MadeSound Sound);
    private readonly record struct FileKey(uint Resource, float Frequency, float Pan);

    private sealed class Voice {
        public required ByondEffect Play;
        public required Task<File?> File;
        public float Volume, Pan, Frequency;
        public bool Paused;
        public int Sent = -1; // the volume the client plays it at, 0 = it is stopped there, -1 = not started
        public double At; // seconds into the file at Since
        public TimeSpan Since;
        public bool Changed, Held; // Held: the client is not playing it because it is paused
        public readonly Queue<ByondEffect> Waiting = new();
    }

    // Made files are the same for every player
    private static readonly Dictionary<FileKey, Task<File?>> Made = new();
    private static readonly Queue<FileKey> Order = new();
    private const int KeepFiles = 256;

    private readonly Dictionary<int, Voice> _voices = new();
    private readonly Dictionary<int, (byte[] Data, HashSet<int> Channels)> _offered = new(); // what the client is still to ask for
    private readonly HashSet<int> _has = new();
    private int _next = Channels;

    public int Started { get; private set; }
    public int Playing => _voices.Count;

#if VGSTATION
    private static ushort Loudness(int volume) => (ushort)volume;
#else
    private static ushort Loudness(int volume) => (ushort)MathF.Round(MathF.Sqrt(volume * 100)); // Upstream's client plays the square of this
#endif

    /// <summary>A file the client was told to play and does not have yet.</summary>
    public byte[]? Offered(int id) => _offered.TryGetValue(id, out var o) ? o.Data : null;

    /// <summary>
    /// The client has been sent that file. It now starts it wherever it was told to, even where that was stopped or
    /// replaced since, so those channels are put right.
    /// </summary>
    public void Delivered(int id, TimeSpan now) {
        if (!_offered.Remove(id, out var offer))
            return;
        _has.Add(id);
        foreach (var channel in offer.Channels) {
            if (_playing.TryGetValue(channel, out var other) && other == id)
                continue;
            if (_voices.TryGetValue(channel, out var v) && v.Sent > 0)
                (v.At, v.Since, v.Sent) = (Position(v, now), now, -1);
            else
                Silence(channel);
        }
    }

    public void Play(ByondEffect e, TimeSpan now, Func<uint, byte[]?> read) {
        if (e.Update && e.Channel > 0) {
            if (!_voices.TryGetValue(e.Channel, out var v))
                return;
            (v.Volume, v.Pan, v.Paused, v.Changed) = (e.Volume, Rounded(e.Pan), e.Paused, true);
            if (e.Frequency != 0 && Pitch(e.Frequency) is var f && f != v.Frequency) {
                v.At = Position(v, now) * Speed(v.Frequency, v) / Speed(f, v);
                v.Since = now;
                v.Frequency = f;
                Fetch(v, read);
            }
            return;
        }
        var channel = e.Channel > 0 ? e.Channel : Free();
        if (channel is 0 or > Channels)
            return;
        if (_voices.TryGetValue(channel, out var old)) {
            if (e.Wait) {
                old.Waiting.Enqueue(e);
                return;
            }
            if (old.Play.Priority > e.Priority)
                return;
        }
        Start(channel, e, read);
    }

    private void Start(int channel, ByondEffect e, Func<uint, byte[]?> read) {
        _voices.Remove(channel, out var old);
        var v = new Voice {
            Play = e, File = Task.FromResult<File?>(null), Volume = e.Volume, Pan = Rounded(e.Pan), Frequency = Pitch(e.Frequency),
            Paused = e.Paused, Sent = old is { Sent: > 0 } ? 0 : -1
        };
        if (old is { Sent: > 0 })
            Silence(channel);
        if (old != null)
            while (old.Waiting.TryDequeue(out var w))
                v.Waiting.Enqueue(w);
        Fetch(v, read);
        _voices[channel] = v;
    }

    public void Stop(int channel) {
        foreach (var c in channel > 0 ? [channel] : _voices.Keys.ToArray())
            if (_voices.Remove(c, out var v) && v.Sent > 0)
                Silence(c);
    }

    public void Update(TimeSpan now, Func<uint, byte[]?> read) {
        foreach (var (channel, v) in _voices.ToArray()) {
            if (!v.File.IsCompleted)
                continue;
            if (v.File.IsCompletedSuccessfully && v.File.GetAwaiter().GetResult() is { } file && (v.Play.Repeat != 0 || Position(v, now) < file.Sound.Seconds)) {
                if (v.Sent < 0 || v.Changed && now - v.Since > RestartEvery)
                    Send(channel, v, file, now);
                continue;
            }
            if (v.Waiting.TryDequeue(out var next))
                Start(channel, next, read);
            else
                _voices.Remove(channel);
        }
    }

    private void Send(int channel, Voice v, File file, TimeSpan now) {
        var volume = v.Paused ? 0 : (int)MathF.Round(v.Volume * 100);
        var again = v.Sent >= 0;
        var at = again || v.At > 0 ? Position(v, now) : 0;
        if (v.Play.Repeat != 0)
            at %= Math.Max(file.Sound.Seconds, 0.01);
        v.Changed = false;
        // A restart can be heard, so a small step in volume is let go
        if (again && _playing.TryGetValue(channel, out var id) && id == file.Id && v.Sent > 0 && volume > 0 && Math.Abs(volume - v.Sent) < 4)
            return;
        (v.At, v.Since, v.Held) = (at, now, v.Paused);
        if (volume == 0) {
            if (v.Sent > 0)
                Silence(channel);
            v.Sent = 0;
            return;
        }
        if (!_has.Contains(file.Id)) {
            _offered.TryAdd(file.Id, (file.Sound.Data, []));
            _offered[file.Id].Channels.Add(channel);
        }
        if (!again)
            Started++;
        v.Sent = volume;
        _playing[channel] = file.Id;
        log.Debug($"sound {v.Play.Resource:x8} on {channel}: volume {volume} pan {v.Pan} frequency {v.Frequency} at {at:f2} of {file.Sound.Seconds:f2} s");
        to.SendMessage(new MsgSound {
            SoundData = new SoundData {
                Channel = (ushort)channel, Volume = Loudness(volume), Offset = (float)at, Length = (float)file.Sound.Seconds,
                Repeat = v.Play.Repeat != 0 ? (byte)1 : (byte)0, File = ""
            },
            ResourceId = file.Id, Format = file.Sound.Wav ? MsgSound.FormatType.Wav : MsgSound.FormatType.Ogg
        });
    }

    private readonly Dictionary<int, int> _playing = new(); // the file on each of the client's channels

    private void Silence(int channel) {
        _playing.Remove(channel);
        to.SendMessage(new MsgSound { SoundData = new SoundData { Channel = (ushort)channel, File = "" } });
    }

    private static double Position(Voice v, TimeSpan now) => v.Sent < 0 || v.Held ? v.At : v.At + (now - v.Since).TotalSeconds;

    // How fast a frequency plays, against another of the same file
    private static double Speed(float frequency, Voice v) {
        var f = Math.Abs(frequency);
        return f == 0 ? 1 : f <= 100 ? f : f / 44100.0;
    }

    // From the top down, away from the low numbers worlds like to name
    private int Free() {
        for (var i = 0; i < Channels; i++) {
            _next = _next <= 1 ? Channels : _next - 1;
            if (!_voices.ContainsKey(_next))
                return _next;
        }
        return 0;
    }

    // Worlds vary pitch and place at random, and each pair is a file to download: to the semitone, and to the quarter
    private static float Rounded(float pan) => MathF.Round(pan * 4) / 4;
    private static float Pitch(float f) {
        if (f is 0 or 1 || !float.IsFinite(f))
            return 0;
        var unit = Math.Abs(f) <= 100 ? 1f : 44100f;
        return MathF.CopySign(unit * MathF.Pow(2, MathF.Round(12 * MathF.Log2(Math.Abs(f) / unit)) / 12), f);
    }

    private void Fetch(Voice v, Func<uint, byte[]?> read) {
        var key = new FileKey(v.Play.Resource, v.Frequency, v.Pan);
        if (!Made.TryGetValue(key, out var file)) {
            if (read(key.Resource) is not { } data) { // Not kept: it may be there the next time
                log.Warning($"sound {key.Resource:x8} could not be read");
                v.File = Task.FromResult<File?>(null);
                return;
            }
            file = Task.Run(() => Make(key, data, log));
            Made[key] = file;
            Order.Enqueue(key);
            if (Order.Count > KeepFiles)
                Made.Remove(Order.Dequeue());
        }
        v.File = file;
    }

    private static File? Make(FileKey key, byte[] data, ISawmill log) {
        if (ByondClient.MakeSound(data, key.Frequency, key.Pan) is not { } made) {
            log.Warning($"sound {key.Resource:x8} is not of a kind that can be played: {Convert.ToHexString(data, 0, Math.Min(8, data.Length))}");
            return null;
        }
        // The client may keep files by their number, so the same number must always be the same sound
        var id = key.Resource;
        if (made.Wav)
            foreach (var part in new[] { BitConverter.SingleToUInt32Bits(key.Frequency), BitConverter.SingleToUInt32Bits(key.Pan), 0x534e4457u })
                id = (id ^ part) * 0x9e3779b1u ^ id >> 15;
        return new File(unchecked((int)id), made);
    }
}
