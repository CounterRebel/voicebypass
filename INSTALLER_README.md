# UT4 Voice Relay Installer

A standalone executable installer that sets up the voice chat replacement system for Unreal Tournament 4.

## What It Does

The installer performs the following tasks:

1. **Installs the DLL**: Copies `vivoxsdk_x64.dll` to the UT4 Vivox plugin directory
   - Target: `C:\Program Files\UnrealTournament\Engine\Binaries\Win64\UE4-Vivox-Win64-Shipping.dll`

2. **Installs the Relay Server**: Extracts `relay_server.exe` to the program directory
   - Target: `C:\Program Files\UT4VoiceRelay\relay_server.exe`

3. **Generates Relay Key**: Creates a 256-bit encryption key for relay communication
   - Stored at: `%LOCALAPPDATA%\UT4VoiceRelay\relay-key.txt`

4. **Sets Environment Variables**: Configures the DLL to find the relay server
   - `VIVOX_RELAY_HOST=127.0.0.1`
   - `VIVOX_RELAY_PORT=52020`

## System Requirements

- **Windows 10/11 (x64)**
- **Unreal Tournament 4** installed on the system
- **Administrator privileges** (for installing to Program Files and setting environment variables)

## Installation

1. Download `UT4VoiceRelay-Installer.exe`
2. Run the installer with administrator privileges
3. Follow the prompts
4. The installer will verify all files are in place and test connectivity

## Usage After Installation

### Option 1: PowerShell Launcher (Recommended)

A desktop shortcut can be used to automatically start the relay and launch UT4:

```powershell
C:\Users\<YourUsername>\Desktop\Unreal Tournament 4 with Voice.lnk
```

This shortcut runs the PowerShell launcher script which:
- Starts the relay server on 127.0.0.1:52020
- Waits for the relay to be ready
- Launches UT4 with voice enabled
- Cleans up when you close UT4

### Option 2: Manual Relay Start

If you prefer to manage the relay manually:

```cmd
cd "C:\Program Files\UT4VoiceRelay"
relay_server.exe 52020 127.0.0.1
```

Then launch UT4 normally. The DLL will automatically connect to the relay on port 52020.

## File Locations

After installation:

```
C:\Program Files\
├── UnrealTournament\
│   └── Engine\Binaries\Win64\
│       └── UE4-Vivox-Win64-Shipping.dll (replaced)
└── UT4VoiceRelay\
	└── relay_server.exe

%LOCALAPPDATA%\UT4VoiceRelay\
└── relay-key.txt (256-bit shared key)
```

## Troubleshooting

### Installer fails: "UT4 not found"

Ensure Unreal Tournament 4 is installed at:
```
C:\Program Files\UnrealTournament
```

### Voice not working in-game

1. **Verify the relay is running**:
   - Open Command Prompt: `netstat -an | findstr 52020`
   - Should show: `TCP    127.0.0.1:52020    0.0.0.0:0    LISTENING`

2. **Check environment variables**:
   - Right-click "This PC" → Properties
   - Click "Advanced system settings"
   - Click "Environment Variables"
   - Under "User variables", verify:
	 - `VIVOX_RELAY_HOST = 127.0.0.1`
	 - `VIVOX_RELAY_PORT = 52020`

3. **Restart UT4**:
   - Environment variables are read when the game launches
   - Close and restart UT4 after installation

### Relay crashes or won't start

The relay requires:
- Local network connectivity on 127.0.0.1
- Port 52020 to be available (not in use by another application)

Check if another application is using port 52020:
```cmd
netstat -ano | findstr 52020
```

## Architecture

The system uses:

- **vivoxsdk_x64.dll**: A drop-in replacement for the Vivox SDK that routes voice through a local relay
- **relay_server.exe**: An encrypted relay that handles voice routing between clients
- **Encryption**: 256-bit AES encryption for all relay communication
- **Audio Codec**: Opus (BSD-licensed, free)

The relay is designed for local-only operation. For distributed testing or production deployment, it can be migrated to a server.

## Uninstallation

To remove the voice relay system:

1. Delete `C:\Program Files\UT4VoiceRelay\` folder
2. Restore the original Vivox DLL to UT4 (if you saved it)
3. Remove environment variables:
   - Open Environment Variables (as above)
   - Delete `VIVOX_RELAY_HOST` and `VIVOX_RELAY_PORT`

The original UT4 Vivox plugin should then work again (if the Vivox service is still available).

## Support

For issues or questions:
1. Check the troubleshooting section above
2. Verify the relay is running and accessible
3. Check Event Viewer for system errors
4. Review the installer log output for specific error messages

## License

The installer uses:
- **Opus**: BSD-licensed audio codec
- **Windows APIs**: Part of the Windows SDK

Voice relay is provided as-is for local testing purposes.
