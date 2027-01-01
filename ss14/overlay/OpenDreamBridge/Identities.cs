using System;
using System.Collections.Generic;
using System.Collections.Immutable;
using System.IO;
using System.Linq;
using System.Net;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using Robust.Shared.Network;
using Robust.Shared.Player;

namespace OpenDreamBridge;

/// <summary>
/// The key each SS14 account has in the game: its name when it first came, or that and a number when another account has
/// a key that ckey() makes the same. An account keeps its key when it is renamed, and nobody else gets it, so the list
/// has to be kept as long as the game's own saves and bans.
/// </summary>
public sealed partial class Identities : IDisposable {
    private const string Realm = "@ss14";
    private const int Longest = 32; // what the tables of SS13 games hold
    private const int WouldBlock = 11; // what a locked file gives on Linux
    private readonly byte[] _salt;
    private readonly FileStream _file; // open and locked as long as this lives, so that no second bridge writes it
    private readonly Dictionary<Guid, string> _keys = new();
    private readonly HashSet<string> _taken = new();

    public Identities(string directory) {
        Directory.CreateDirectory(directory);
        var path = Path.Combine(directory, "accounts.txt");
        try {
            _file = new FileStream(path, OwnerOnly(FileMode.OpenOrCreate, FileAccess.ReadWrite));
        } catch (IOException e) when (e.HResult == WouldBlock) {
            throw new IOException($"another bridge is using {directory}. Each needs a folder of its own, which bridge.state_dir names", e);
        }
        try {
            _salt = Salt(Path.Combine(directory, "computer-id.key"));
            using var reader = new StreamReader(_file, Encoding.UTF8, leaveOpen: true);
            var ended = true;
            var lines = new Dictionary<string, int>(); // where each account and each key is
            for (var n = 1; reader.ReadLine() is { } line; n++) {
                if (string.IsNullOrWhiteSpace(line))
                    continue;
                var parts = line.Split(' ', StringSplitOptions.RemoveEmptyEntries);
                if (parts.Length != 2 || !Guid.TryParse(parts[0], out var id) || !parts[1].EndsWith(Realm))
                    throw new InvalidDataException($"{path}, line {n}: expected the id of an account and its key, which ends in {Realm}");
                if (!lines.TryAdd(id.ToString(), n))
                    throw new InvalidDataException($"{path}, line {n}: line {lines[id.ToString()]} is for the same account. Delete one of the two");
                if (!lines.TryAdd(Canonical(parts[1]), n))
                    throw new InvalidDataException($"{path}, line {n}: line {lines[Canonical(parts[1])]} gives another account the same key, {parts[1]}. "
                        + "Delete the line of the one who is not to have it; that player gets a new key when they next join");
                Add(id, parts[1]);
            }
            if (_file.Length > 0) {
                _file.Seek(-1, SeekOrigin.End);
                ended = _file.ReadByte() == '\n';
            }
            if (!ended)
                _file.WriteByte((byte)'\n');
        } catch {
            _file.Dispose();
            throw;
        }
    }

    public void Dispose() => _file.Dispose();

    private void Add(Guid id, string key) {
        _keys.Add(id, key);
        _taken.Add(Canonical(key));
    }

    // As ckey() does it
    private static string Canonical(string key) =>
        new(key.Where(c => char.IsAsciiLetterOrDigit(c) || c == '@').Select(char.ToLowerInvariant).ToArray());

    /// <summary>The account's key. It is on disk before anyone hears of it.</summary>
    public string KeyOf(Guid id, string name) {
        if (_keys.TryGetValue(id, out var known))
            return known;
        var plain = new string(name.Where(c => char.IsAsciiLetterOrDigit(c) || c == '_').ToArray()).TrimStart('_');
        if (plain == "")
            plain = "player";
        string With(string tail) => plain[..Math.Min(plain.Length, Longest - tail.Length)] + tail;
        var key = With(Realm);
        for (var n = 2; _taken.Contains(Canonical(key)); n++)
            key = With($"_{n}{Realm}"); // no -, which ends a key in admins.txt
        var end = _file.Seek(0, SeekOrigin.End);
        try {
            _file.Write(Encoding.UTF8.GetBytes($"{id} {key}\n"));
            _file.Flush(true);
        } catch (IOException) {
            _file.SetLength(end); // half a line would spoil the next start
            throw;
        }
        Add(id, key);
        return key;
    }

    public Link LinkOf(ICommonSession session) {
        var address = AddressOf(session.Channel.RemoteEndPoint.Address);
        if (session.AuthType != LoginType.LoggedIn)
            return new Link(null, address, 0);
        var data = session.Channel.UserData;
        return new Link(KeyOf(session.UserId.UserId, session.Name), address, ComputerId(data, session.UserId.UserId), DayOf(data.CreatedTime));
    }

    public static string AddressOf(IPAddress a) =>
        a.IsIPv4MappedToIPv6 ? a.MapToIPv4().ToString() : new IPAddress(a.GetAddressBytes()).ToString(); // without a scope

    // When the account was made, for games that look at its age
    private static uint DayOf(DateTime? made) =>
        made is { } t && t.ToUniversalTime() is var u && u > DateTime.UnixEpoch ? (uint)(u - DateTime.UnixEpoch).Days : 0;

    private uint ComputerId(NetUserData data, Guid account) {
        var machine = !data.ModernHWIds.IsDefaultOrEmpty ? data.ModernHWIds[0] : data.HWId;
        var source = machine.IsDefaultOrEmpty ? [.. "account "u8, .. account.ToByteArray()] : machine.ToArray();
        for (var hash = HMACSHA256.HashData(_salt, source);; hash = SHA256.HashData(hash))
            if (BitConverter.ToUInt32(hash) is not (0 or int.MaxValue) and var id) // what games take for none
                return id;
    }

    private static byte[] Salt(string path) {
        if (!File.Exists(path)) {
            using var f = new FileStream(path, OwnerOnly(FileMode.CreateNew, FileAccess.Write));
            f.Write(RandomNumberGenerator.GetBytes(32));
            f.Flush(true);
        }
        var salt = File.ReadAllBytes(path);
        return salt.Length == 32 ? salt : throw new InvalidDataException($"{path} is damaged");
    }

    private static FileStreamOptions OwnerOnly(FileMode mode, FileAccess access) {
        var o = new FileStreamOptions { Mode = mode, Access = access, Share = FileShare.None, BufferSize = 0 };
        if (!OperatingSystem.IsWindows())
            o.UnixCreateMode = UnixFileMode.UserRead | UnixFileMode.UserWrite;
        return o;
    }

    [LibraryImport("libc", StringMarshalling = StringMarshalling.Utf8)] private static partial nint getenv(string name);

    // The runtime works on a copy of the environment. The text itself stays readable in /proc/<pid>/environ until it is wiped.
    private static unsafe string? TakeVariable(string name) {
        var value = Environment.GetEnvironmentVariable(name);
        Environment.SetEnvironmentVariable(name, null);
        if (value != null && !OperatingSystem.IsWindows())
            for (var at = (byte*)getenv(name); at != null && *at != 0; at++)
                *at = 0;
        return value;
    }

    /// <summary>The secret, from the variable or else the file; null when neither is given.</summary>
    public static string? ReadSecret(string file) {
        var secret = TakeVariable("WITHIN_BRIDGE_SECRET");
        if (file != "") {
            const UnixFileMode Others = (UnixFileMode)0b111111;
            if (!OperatingSystem.IsWindows() && (File.GetUnixFileMode(file) & Others) != 0)
                throw new InvalidDataException($"others can read {file}; run chmod 600 on it");
            secret = File.ReadAllText(file);
        }
        if (string.IsNullOrEmpty(secret))
            return file == "" ? null : throw new InvalidDataException($"{file} is empty");
        secret = secret.TrimEnd();
        return secret.Length >= 32 ? secret : throw new InvalidDataException("the secret is shorter than 32 characters");
    }
}
