using System;
using System.IO;
using System.Net.Sockets;
using System.Text;
using System.Threading;

namespace OpenDreamBridge;

/// <summary>The process that `within_d -ss14` leaves to look after this one, over a socket it handed down (keeper.h).</summary>
internal sealed class Keeper {
    private readonly StreamReader _lines;

    /// <summary>What the game and this program share, at first.</summary>
    public string Secret { get; }

    /// <summary>Asks for the secret. Program.Main has seen to it that no other program of the user can look into this one.</summary>
    public Keeper(int descriptor) {
        var stream = new NetworkStream(new Socket(new SafeSocketHandle(descriptor, true)), true);
        _lines = new StreamReader(stream, Encoding.UTF8);
        stream.WriteByte((byte)'?');
        if (_lines.ReadLine()?.Split(' ', 2) is not ["secret", var secret])
            throw new IOException("the server's keeper does not answer");
        Secret = secret;
    }

    /// <summary>Hears the rest on a thread of its own: the secret of another server that has come in the place of the last, where the game
    /// listens, each new world.name, and the end, with whether the keeper is still there.</summary>
    public void Listen(Action<string> secret, Action<string, ushort> game, Action<string> name, Action<bool> end) {
        new Thread(() => {
            try {
                while (_lines.ReadLine()?.Split(' ', 2) is { } line)
                    if (line is ["name", var text])
                        name(text);
                    else if (line is ["secret", var another])
                        secret(another);
                    else if (line is ["game", var at] && at.Split(' ') is [var host, var port])
                        game(host, ushort.Parse(port));
                    else if (line is ["stop"]) {
                        end(true);
                        return;
                    }
            } catch (IOException) { }
            end(false);
        }) { IsBackground = true, Name = "Keeper" }.Start();
    }
}
