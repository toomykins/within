using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using OpenDreamShared.Dream;
using OpenDreamShared.Network.Messages;

namespace OpenDreamBridge;

/// <summary>
/// The files a player picks for a verb or a question. vg's client names one, and sends it when asked. Upstream's cannot
/// pick files: it is told so, and the world gets null.
/// </summary>
public sealed partial class Player {
#if VGSTATION
    private const bool CanPick = true;
    private const int MostFiles = 4; // asked for at once, which is also what the client keeps
    private readonly Dictionary<int, (FileUpload File, Action<byte[]?> Done)> _picked = new();
#else
    private const bool CanPick = false;
#endif

    /// <summary>Whether a verb's argument or a question takes a file and nothing else.</summary>
    private static bool WantsFile(uint mask) => (mask & 0x610) != 0 && (mask & ~0x690u) == 0;

    private void ForgetFiles() {
        _filePrompts.Clear();
#if VGSTATION
        _picked.Clear();
#endif
    }

    private void AskFile(ByondEvent e) {
        if (!CanPick) {
            GiveNone(e);
            return;
        }
        var id = AddPrompt(false, e);
        _filePrompts[id] = (e, _timing.RealTime);
        _session.Channel.SendMessage(new MsgPrompt {
            PromptId = id, Types = ArgType(e.Types) | ((e.Types & 0x80) != 0 ? DreamValueType.Null : 0), Title = e.Title, Message = e.Text, DefaultValue = ""
        });
    }

    private void GiveNone(ByondEvent e) {
        CannotPick(e.Text == "" ? e.Title : e.Text);
        _client!.AnswerFile(e.Id, "", null);
    }

    private void AnswerFile(ByondEvent asked, TimeSpan at, object? answer) {
#if VGSTATION
        if (answer is FileUpload file) {
            Fetch(file, data => _client!.AnswerFile(asked.Id, FileUpload.GetSafeName(file.Name), data));
            return;
        }
#endif
        if (_client!.Answer(false, asked.Id, null))
            return;
        if (_timing.RealTime - at < TimeSpan.FromSeconds(0.3))
            GiveNone(asked);
        else
            AskFile(asked);
    }

    private void CannotPick(string what) => Output($"{System.Net.WebUtility.HtmlEncode(what)}: this OpenDream client cannot pick files.");

#if VGSTATION
    private void Fetch(FileUpload file, Action<byte[]?> done) {
        var allowed = file.Length is > 0 and <= FileUpload.MaxLength && file.Name.Length is > 0 and <= 255 && _picked.Count < MostFiles
            && _picked.TryAdd(file.Id, (file, done));
        _session.Channel.SendMessage(new MsgRequestUpload { UploadId = file.Id, Allowed = allowed });
        if (!allowed)
            done(null);
    }

    public void Uploaded(int id, byte[] data) => Input(() => {
        if (!CanSend || !_picked.Remove(id, out var p))
            return;
        _log.Debug($"{_session.Name} gives \"{p.File.Name}\", {data.Length} bytes");
        p.Done(data.Length == p.File.Length ? data : null);
    });
#endif
}
