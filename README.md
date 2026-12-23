> [!NOTE]
> This repository contains code that was generated with ChatGPT.
> Read the [blog post about this](https://timg.ws/2026/12/21/i-can-finally-ditch-xorg-thanks-to-chatgpt/) 

This is just the client for KDE. [timgws/kvm-switch](https://github.com/timgws/kvm-switch) has the server, and an additional cross-platform client. 

# Fence for Plasma Wayland

The **Fence** desktop effect observes pointer movement inside KWin. It sends a
direction to **fence-tray** over the session bus. The tray app handles the
authenticated WebSocket, reconnects, and tray menu. Run both on the Wayland
desktop. The Fence server needs no desktop packages or protocol changes.

## Build on the Plasma desktop

Target KWin Wayland 6.4 or newer, using the development files for your
installed KWin version. Install a C++20 compiler, CMake 3.22+, Extra CMake
Modules, KF6 CoreAddons, GlobalAccel and Wallet, KWin development files,
and Qt 6.5+ development files for Core, Widgets, D-Bus, Network, and
WebSockets. Tests also use Qt Test, the Qt offscreen platform plugin and dbus-run-session.

From the repository root on the desktop, run

```sh
cmake -S wayland -B build/wayland -DBUILD_TESTING=ON -DFENCE_BUILD_TRAY=ON -DFENCE_BUILD_EFFECT=ON -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build/wayland --parallel
ctest --test-dir build/wayland --output-on-failure --no-tests=error
sudo cmake --install build/wayland
```

Use your distribution's KDE installation prefix if it differs. KWin's native
effect API is version-specific. Rebuild the plugin after upgrading KWin.
The tray test uses a private session bus and a loopback WebSocket server.
It does not talk to your running KWin or Fence server.

## Run

1. Stop the Go client on this desktop to avoid duplicate switches.
2. In System Settings, search for **Desktop Effects**, enable **Fence** and
   click **Apply**. If it is absent, check the Qt 6 plugin directory under
   `kwin/effects/plugins`, then sign out and back in.
3. Start `fence-tray` in Plasma. After the login prompt, **Set up Fence**
   opens if your connection settings are missing or invalid. Enter the
   server URL (for example, `wss://example.com/ws`), the server's
   `auth_token` and the computer name from your Fence layout.
4. Select **Remember token in KWallet** to reuse the token after a restart.
   Choose **Save** to connect. If you cancel, choose **Open settings** in
   the tray menu to finish setup later. Once configured, use **Settings…**
   to edit the connection. Later computer name changes require a restart.

### Login and keyboard shortcut

On first launch Fence asks whether to start at login. Choose **Start Fence
at login** in the tray menu to change your answer later. This controls
`$XDG_CONFIG_HOME/autostart/io.github.timgws.Fence.desktop` (normally under
`~/.config`). The entry launches the current executable by absolute path.
If you move it, turn startup off and back on from the new location.

Press **Meta+Shift+P** anywhere in Plasma to pause or resume edge switching.
Change the binding in **System Settings → Shortcuts** under **Fence**.
Pausing drops edge requests and keeps the connection open. Connection
alerts still work. The tray menu shows whether switching is paused.

### Settings and launch overrides

At launch each set environment variable overrides its saved field. Changes
in Settings can take effect during this run even with an override. Remove
the override before restarting to use the saved value.

| Field | Launch variable | Default |
|---|---|---|
| Server address | `FENCE_URL` | `ws://127.0.0.1:8787/ws` |
| Computer name | `FENCE_DEVICE` | `home-computer` |
| Session token | `FENCE_AUTH_TOKEN` | Required |
| Reconnect automatically | None | On |

Fence saves the address, name and reconnect preference in per-user Qt
settings. By default the token lasts for the current session. If you opt in,
Fence saves it in the **Fence** folder of the KDE network wallet. The key
matches the scheme, host, effective port and computer name. A launch token
takes precedence over the wallet. If access fails, unlock KWallet and restart
or enter the token again. Clear **Remember token in KWallet** and press
**OK** to delete the entry and keep using the current session token.

A blank token field keeps the current token if one exists. Changing scheme, host
or effective port requires a different token. Set `FENCE_URL` explicitly
alongside `FENCE_AUTH_TOKEN` for any server outside the default origin.
A saved address alone cannot direct a launch token to a different origin.

Use a `ws://` or `wss://` address without credentials, query or fragment.
Plain WebSocket sends the token unencrypted. Use a trusted `wss://`
endpoint or encrypted tunnel across an untrusted network. Applying an
address or token change reconnects unless you disconnected manually.
**Cancel** in Settings leaves the session unchanged.

For example, launch from Bash in a subshell to limit the lifetime of the
environment variables. Substitute your address and computer name.

```bash
(
  export FENCE_URL=ws://127.0.0.1:8787/ws
  export FENCE_DEVICE=home-computer
  read -rs -p 'Fence token: ' FENCE_AUTH_TOKEN
  echo
  export FENCE_AUTH_TOKEN
  exec fence-tray
)
```

## Can I switch?

```text
Fence · Ready                Fence · Connection lost
home-computer                Trying again in 12 s
────────────────────         ────────────────────────
Pause switching              Reconnect now
Connection ▸                 Connection ▸
Details…                     Details…
Settings…                    Settings…
Quit                         Quit
```

**Ready** means the WebSocket is connected, edge detection is available
and switching is enabled. Fence has no hardware or switch acknowledgement.
**Pause switching** leaves the socket open. Pause survives reconnection.
Choose **Resume switching**, move inside the desktop and enter an edge
again. The tray discards entries received during pause, sleep or outages.

A red monitor with a white X means the network or server is unreachable.
It stays red during retries and clears when the socket reconnects. Manual
disconnects, settings errors and pauses have separate icons.

| Tray status | What to do |
|---|---|
| Connecting… | Wait up to five seconds or choose **Cancel** to disconnect. |
| Cannot reach server / Connection lost | Check the server and **Details… → Last error**. **Reconnect now** skips the countdown. |
| Waiting for network | Restore the network. Local access is enough. |
| Disconnected | Choose **Connect**. A manual disconnect survives sleep and network changes. |
| Check settings | Choose **Open settings**. Fix the address, name, token or certificate problem. Use **Connection → Reconnect** after an external fix. |
| Edge detection unavailable | Choose **Enable Fence effect…** for instructions. |
| Checking edge detection… / Edge detection unverified | Open **Details…** and check the effect installation. An unanswered probe leaves detection unverified. |

**Connection → Reconnect automatically** controls retries. Turning it off
cancels the countdown and leaves a live session open. An interrupted live
session still gets one attempt after wake or network return. **Details…**
shows the server origin, connection and effect states, round trips, missed
replies, uptime, retries and last error.

The tray pings every five seconds and times out after 15 seconds without a
matching pong. A stable session lasts at least 30 seconds with a pong.
After a stable connection drops, the tray tries again immediately. Failed
attempts and short sessions double the base delay from 250 ms up to 30 s,
with ±20% variation and a 30 s cap. Invalid settings, confirmed authentication
rejection or certificate errors stop automatic retries.

Where desktop notifications are available, expect one warning after ten
seconds of continuous loss, or immediately for an error requiring attention.
A warned outage gets one recovery notice after stability. Manual disconnect,
sleep and quit are silent.

## Edge behaviour

- Entering the outermost logical pixel sends one switch. Staying on that
  edge, sliding along it, or moving around a corner sends no more requests
  until the pointer returns to the interior. A direct corner hit selects
  left or right first.
- Coordinates use the bounding rectangle of the combined desktop. Internal
  monitor seams and recessed borders of irregular layouts do not trigger.
- Loading the effect with the pointer already on an edge does not switch.
  Locked sessions suppress activation. There is no dwell timer, pointer
  grab, or reservation of KWin hot corners. Other edge actions can still
  run, so check for conflicting desktop shortcuts.
- The effect sends a targeted `Activated(s)` signal from `org.kde.KWin`
  on `io.github.timgws.Fence.Edges`. Only the direction is sent. The
  tray sends a compact JSON text frame such as
  `{"device":"home-computer","direction":"left"}` to Fence.

## Session D-Bus

The tray owns `io.github.timgws.Fence` at `/io/github/timgws/Fence`.
The public interface is `io.github.timgws.Fence.Status`. Properties are
read-only. Signatures use `s` for string, `b` for boolean and `i` for int32.

| Properties | Meaning |
|---|---|
| `State s` | Connecting, Connected or Disconnected. Connected means the WebSocket handshake succeeded. |
| `Device s`, `Server s`, `LastError s` | Current name, server origin and safe error text |
| `LastConnected s`, `ConnectedSince s` | Last and current connection start in UTC ISO 8601, empty when unavailable |
| `Paused b`, `AutoReconnect b` | Switching paused and automatic retries enabled |
| `EffectState s`, `EffectRunning b` | Checking, Available, Missing or Unknown. Only Available gives true. |
| `ReconnectAttempts i` | Attempts since reset |
| `NextRetryMs i`, `LatencyMs i` | Remaining delay and latest round trip in milliseconds, −1 when unavailable |

Methods return no values. Use `Connect()`, `Disconnect()`, `Reconnect()`,
`Pause()`, `Resume()`, `TogglePause()`, `ResetBackoff()` or
`SetAutoReconnect(b)`. ResetBackoff keeps the existing deadline.
Reconnect bypasses it when the network is available.

Signals are `StateChanged(s)`, `PausedChanged(b)`, `ConnectionLost(s)`,
`ConnectionRestored()`, `ReconnectScheduled(i)`, `LatencyChanged(i)` and
`ErrorOccurred(s)`. The two integer signals report milliseconds.
ConnectionRestored reports reconnection before the stability check for
desktop notices.

```sh
busctl --user introspect io.github.timgws.Fence /io/github/timgws/Fence
busctl --user get-property io.github.timgws.Fence /io/github/timgws/Fence io.github.timgws.Fence.Status State
```

The tray also calls `Ping() → b` on `org.kde.KWin` at
`/io/github/timgws/Fence/Effect` on `io.github.timgws.Fence.Edges`.
A valid activation from the current KWin owner also confirms availability.

## Portable tests without KDE or Qt

Run only these checks on a headless server.

```sh
cmake -S wayland -B build/edge -DBUILD_TESTING=ON -DFENCE_BUILD_EFFECT=OFF -DFENCE_BUILD_TRAY=OFF
cmake --build build/edge
ctest --test-dir build/edge --output-on-failure --no-tests=error
```

## Desktop release checks

Run the full desktop build above. Confirm all ten tests pass with
`ctest --test-dir build/wayland -N` listing `edge-latch`, `backoff-test`,
`connection`, `availability`, `settings`, `effect-monitor`, `menu`,
`notifications`, `tray-protocol` and `desktop-smoke`. Qt tests use private
session buses and simulated peers. The smoke test uses a simulated KWin
sender. Test the installed effect separately on Plasma Wayland.

Use a recording WebSocket peer that answers pings and has no connection
to real KVM hardware. Enable automatic retries and desktop notices.

1. Load the matching effect with the pointer on an edge. Expect zero frames.
   Move inside, enter and slide along the edge. Expect one frame. Pause,
   leave and re-enter, then resume while held. Expect no more frames until
   the next fresh entry.
2. Stop the peer for over ten seconds. Check for one warning and a decreasing
   countdown. Choose **Reconnect now** and verify an immediate attempt.
   Restart the peer. Expect no queued switch, one notice after stability and
   one frame on the next fresh entry.
3. Disable the effect while connected. Ready should disappear within one
   15-second probe interval plus the two-second timeout. Re-enable it and
   verify recovery without restarting the tray.
4. Disconnect manually, suspend and resume. Verify no dial until **Connect**.
   In a test session without login1, then without a Qt reachability backend,
   stop and restart the peer. Check that ordinary timed retries still work
   and the tray reconnects without a service event.
5. Ask a first-time tester to pause, resume, find the last error and recover
   from a stopped server without a terminal. Record confusing labels and
   update the corresponding menu tests before release.
6. Accept the first-launch prompt and save a test token in KWallet. Log out
   and in without launch overrides. Check that one tray starts and connects.
   With another window focused, press **Meta+Shift+P** and check that edge
   entries send no frames. Press again and verify a fresh entry switches.
   Disable startup and wallet storage. Confirm the wallet entry is removed
   and the next login does not start Fence.

