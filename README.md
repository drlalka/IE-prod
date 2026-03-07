# P2P Encrypted Messenger

End-to-end encrypted peer-to-peer messenger with Qt6 GUI.

## Features

- **Ed25519** identity keys + **X25519** ephemeral key exchange (Perfect Forward Secrecy)
- **XChaCha20-Poly1305** symmetric encryption via libsodium
- **WiFi** (UDP port 50051) and **Bluetooth** (RFCOMM) transport
- **Bluetooth mesh relay** — messages hop through up to 3 intermediaries (configurable TTL)
- **File transfer** with BLAKE2b integrity verification, pause/resume
- **Voice and video calls** via Qt6 Multimedia
- **SQLite** message/peer/file history
- Cross-platform: macOS, Linux, Windows, Android

## Architecture

```
┌─────────────────────────────────────────────────┐
│                   GUI Layer                     │
│  MainWindow  ·  ChatWidget  ·  SettingsDialog   │
│              (Qt6 Widgets, dark theme)          │
└───────────────────────┬─────────────────────────┘
                        │ signals / slots
┌───────────────────────▼─────────────────────────┐
│               AppController                     │
│   Orchestrates all subsystems, routes packets   │
└────┬──────────┬────────────┬────────────────────┘
     │          │            │
┌────▼───┐ ┌───▼────┐ ┌─────▼──────┐
│Protocol│ │Storage │ │  Transport │
│        │ │SQLite  │ │UDP / BT    │
│Handshake│ │msgs,   │ │RFCOMM      │
│Encrypt │ │peers,  │ └─────┬──────┘
│Decrypt │ │files   │       │
└────┬───┘ └────────┘ ┌─────▼──────────┐
     │                │ BluetoothRelay │
     │                │ Mesh, TTL,     │
     │                │ deduplication  │
     │                └────────────────┘
┌────▼───────────────────────────────┐
│              Crypto                │
│  XChaCha20-Poly1305 · BLAKE2b      │
│  Ed25519 · X25519 (libsodium)      │
└────────────────────────────────────┘
     │
┌────▼──────────┐  ┌──────────────┐  ┌─────────────┐
│ FileTransfer  │  │ CallManager  │  │VideoManager │
│ Chunking      │  │ Audio I/O    │  │Camera + JPEG│
│ BLAKE2b verify│  │ Qt6Multimedia│  │ UDP frames  │
│ pause/resume  │  └──────────────┘  └─────────────┘
└───────────────┘
```

### Packet types (Protocol layer)

| Direction | Packets |
|-----------|---------|
| Session setup | `HANDSHAKE_INIT` → `HANDSHAKE_RESPONSE` |
| Messaging | `MESSAGE` → `MESSAGE_ACK` |
| File transfer | `FILE_OFFER / ACCEPT / REJECT / CHUNK / DONE` |
| Voice call | `CALL_OFFER / ANSWER / HANGUP / AUDIO_FRAME` |
| Video call | `VIDEO_OFFER / ANSWER / FRAME` |
| Discovery | `DISCOVERY_REQ / RESP` |

### Bluetooth relay frame (36-byte header)

```
[0]       packet type  (0x01 direct | 0x02 relay)
[1]       TTL          (hops remaining, max 3)
[2..33]   destination public key (32 bytes)
[34..35]  payload length (uint16 LE)
[36..]    encrypted payload
```

## Quick Start

```bash
# macOS — install dependencies
./scripts/install-deps.sh

# Build
./scripts/build-macos.sh Release arm64

# Run
open build/macos-arm64-release/P2PMessenger.app
```

## Build

### macOS
```bash
./scripts/build-macos.sh Release arm64   # Apple Silicon
./scripts/build-macos.sh Release x86_64  # Intel
```

### Linux (Docker recommended)
```bash
./scripts/build-linux-docker.sh Release
# binary: build/linux-docker-release/p2p-messenger
```

### Windows (MinGW, CLI only)
```bash
./scripts/build-windows.sh Release
# binary: build/windows-x86_64-release/p2p-node.exe
```

### Android
```bash
export ANDROID_NDK_ROOT=$HOME/Library/Android/sdk/ndk/27.0.12077973
export QT_ANDROID_DIR=$HOME/Qt/6.7.0/android_arm64_v8a
./scripts/build-android.sh Release arm64-v8a 24
```

### All targets
```bash
./scripts/build-all.sh Release
```

## Usage

**First launch** — settings dialog asks for:
- Display name (shown to peers)
- Transport mode: WiFi (UDP) or Bluetooth (RFCOMM)
- Bluetooth relay hops (1–3)

| Action | How |
|--------|-----|
| Connect to peer | `File → Connect` or `Ctrl+N` |
| Send file | `File → Send File`, `Ctrl+O`, or drag & drop |
| Scan WiFi peers | `Network → Scan WiFi Network` |
| Scan Bluetooth | `Network → Scan Bluetooth` |
| Voice call | 📞 button |
| Settings | `Tools → Settings` |

## Logs & Diagnostics

The application writes structured logs to **`<dataDir>/app.log`** on every run (appended).

**Log location by platform:**

| Platform | Path |
|----------|------|
| Linux | `~/.local/share/p2p/p2p/app.log` |
| macOS | `~/Library/Application Support/p2p/p2p/app.log` |
| Windows | `%AppData%\p2p\p2p\app.log` |

**Log format:**
```
[2025-05-01 12:34:56.789] [INFO ] === P2P Messenger starting === Thu May 1 12:34:56 2025
[2025-05-01 12:34:56.812] [INFO ] [AppController] Identity loaded, fingerprint: ab:cd:ef:01:23:45:67:89
[2025-05-01 12:34:56.815] [INFO ] [AppController] Storage opened: /home/user/.local/share/p2p/p2p/messenger.db
[2025-05-01 12:34:56.816] [INFO ] [AppController] Transport mode: wifi
[2025-05-01 12:34:56.817] [INFO ] [AppController] UDP bind port 50051 OK
[2025-05-01 12:34:56.818] [INFO ] [AppController] Bluetooth relay started, max hops: 2
[2025-05-01 12:34:59.001] [INFO ] [AppController] Connecting to peer (WiFi) 192.168.1.42
[2025-05-01 12:35:00.120] [INFO ] [AppController] Handshake completed with 192.168.1.42 : 50051
[2025-05-01 12:35:05.440] [DEBUG] [AppController] Message sent, len= 12
[2025-05-01 12:35:06.112] [DEBUG] [AppController] Message received from 192.168.1.42 len= 7
[2025-05-01 12:35:10.300] [INFO ] [AppController] Sending file: /home/user/photo.jpg
[2025-05-01 12:36:00.001] [INFO ] === P2P Messenger exiting, code 0 ===
```

Logged events: startup, identity load, DB open, transport bind, peer connect/disconnect, handshake, message send/receive, file transfer start.

Warnings (e.g., DB errors) use `[WARN ]` level; critical failures use `[ERROR]`.

The SQLite database (`messenger.db`) in the same directory stores full message, peer, and file history and can be queried directly with any SQLite client for offline diagnostics.

## Tech Stack

| Component | Technology |
|-----------|------------|
| Language | C++20 |
| GUI | Qt6 Widgets |
| Crypto | libsodium (Ed25519, X25519, XChaCha20-Poly1305, BLAKE2b) |
| Database | SQLite3 |
| Bluetooth | Qt6 Bluetooth (RFCOMM) |
| Audio/Video | Qt6 Multimedia |
| Transport | UDP / Bluetooth RFCOMM |
| Build | CMake 3.25+ |

## Source Layout

```
src/main.cpp                Entry point, logging setup
src/AppController.h/.cpp    Central orchestrator
src/Identity.h/.cpp         Ed25519 + X25519 key management
src/Crypto.h/.cpp           Encryption, hashing helpers
src/Transport.h/.cpp        UDP socket + Bluetooth RFCOMM
src/Protocol.h/.cpp         Handshake + packet encryption
src/Storage.h/.cpp          SQLite database
src/BluetoothRelay.h/.cpp   BT mesh routing (TTL, dedup)
src/FileTransfer.h/.cpp     Chunked file transfer
src/CallManager.h/.cpp      Voice calls
src/VideoManager.h/.cpp     Video calls
src/MainWindow.h/.cpp       Main GUI window
src/ChatWidget.h/.cpp       Chat panel
src/SettingsDialog.h/.cpp   Settings dialog
scripts/                    Build scripts (macOS/Linux/Windows/Android)
```

## License

MIT
##