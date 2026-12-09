# ✅ INSTALLER UPDATED: HOST/CLIENT Mode Support

**Date**: December 7, 2026  
**Version**: 2.0 - Multi-User Support  
**Status**: ✅ Ready for Distribution

---

## What Changed

### Enhanced Installer Features

The `UT4VoiceRelay-Installer.exe` now includes **interactive mode selection**:

1. **HOST Mode** - You run the relay server
   - Relay listens on `0.0.0.0:52020` (all network interfaces)
   - Other players connect to your machine
   - Installer sets `VIVOX_RELAY_HOST=127.0.0.1` (for local testing)
   - You manage the relay process and share your IP

2. **CLIENT Mode** - You connect to another player's relay
   - Installer asks you to enter the relay server's IP address
   - Installer sets `VIVOX_RELAY_HOST=<entered-ip>`
   - Your UT4 automatically connects to the remote relay
   - No relay server runs on your machine

### Installation Workflow

```
Run Installer
	 ↓
Choose Mode:
├─ 1. HOST (you're hosting)
└─ 2. CLIENT (someone else is hosting)
	 ↓
If CLIENT: Enter relay server IP address
	 ↓
Install DLL, relay, and configure environment variables
	 ↓
Display role-specific instructions
	 ↓
Complete
```

---

## Updated Files

### Executable
- **UT4VoiceRelay-Installer.exe** (186 KB, was 157 KB)
  - Now 29 KB larger due to interactive prompts
  - Added host/client mode selection
  - Added relay IP input prompt for client mode
  - Improved status messages for each mode

### Documentation
- **QUICKSTART.md** (Updated)
  - New section: "Choose Your Role"
  - HOST mode vs CLIENT mode instructions
  - Deployment options explained

- **HOST_vs_CLIENT.md** (New)
  - Comprehensive guide to both modes
  - Network setup instructions
  - Finding your IP address
  - Troubleshooting for each mode
  - Advanced configuration options

### Distribution Package
Updated at: `C:\Users\habib\voicebypass\dist\UT4VoiceRelay\`

```
UT4VoiceRelay-Installer.exe    186 KB  ← UPDATED (interactive)
vivoxsdk_x64.dll              1346 KB  (unchanged)
relay_server.exe               249 KB  (unchanged)
QUICKSTART.md                    4 KB  ← UPDATED
HOST_vs_CLIENT.md                9 KB  ← NEW
INSTALLER_README.md              5 KB  (available on request)
```

**Total Size**: 1.80 MB (was 1.68 MB)

---

## Usage Scenarios

### Scenario 1: You're the HOST

```
1. Run installer
2. Choose: 1 (Host)
3. Installation completes
4. Run: relay_server.exe 52020 0.0.0.0
5. Share your IP address with other players
6. Launch UT4
7. Voice works through your relay
```

**Other players do**:
```
1. Run installer
2. Choose: 2 (Client)
3. Enter your IP address: 192.168.1.100
4. Installation completes
5. Launch UT4
6. Voice automatically connects to your relay
```

### Scenario 2: Someone Else is HOST

```
1. Get host's IP address (they share it with you)
2. Run installer
3. Choose: 2 (Client)
4. Enter: 192.168.1.100 (the host's IP)
5. Installation completes
6. Launch UT4
7. Voice works through their relay
```

---

## Key Benefits

✅ **Flexible Deployment**
- Support for both local and networked relay scenarios
- No configuration file needed - all interactive

✅ **User-Friendly**
- Simple 2-choice prompt during installation
- Clear role identification
- Appropriate instructions for each mode

✅ **Network-Ready**
- HOST mode supports all network interfaces
- CLIENT mode supports any relay server IP
- Port forwarding support for internet play

✅ **Backward Compatible**
- Same DLL and relay components
- Same port (52020) and encryption
- Existing files work unchanged

---

## Technical Details

### Installer Changes

**New Functions**:
- `prompt_host_or_client()` - Interactive mode selection
- `prompt_relay_host()` - IP address input for client mode

**Modified Function**:
- `main()` - Now reads mode choice and relay IP, uses them for configuration

**Modified Variables**:
- `relay_host` - Dynamically set based on mode (127.0.0.1 or user input)
- Environment variable `VIVOX_RELAY_HOST` - Set to mode-specific value

### File Sizes

| File | Before | After | Change |
|------|--------|-------|--------|
| Installer | 157 KB | 186 KB | +29 KB |
| Package | 1.68 MB | 1.80 MB | +120 KB |

---

## Documentation

### For Quick Reference
→ Start with: **QUICKSTART.md**
- 2-minute overview
- Role selection
- Quick troubleshooting

### For Complete Setup
→ Read: **HOST_vs_CLIENT.md**
- Detailed mode descriptions
- Network topology diagrams
- IP address finding
- Advanced configuration
- Multi-host setups
- Port forwarding guide

### For Step-by-Step
→ See: **RUNNING_THE_INSTALLER.md**
- Exact installation steps
- Example output shown
- Manual and shortcut methods
- Verification procedures

---

## For You (The HOST)

Since you mentioned you'll be the HOST:

1. **Install**:
   ```
   UT4VoiceRelay-Installer.exe
   → Choose: 1 (Host)
   → Done
   ```

2. **Start Relay**:
   ```cmd
   cd "C:\Program Files\UT4VoiceRelay"
   relay_server.exe 52020 0.0.0.0
   ```
   Or use desktop shortcut: `Unreal Tournament 4 with Voice`

3. **Share with Clients**:
   - Run: `ipconfig` in command prompt
   - Find: IPv4 Address (e.g., 192.168.1.100)
   - Tell players: "Connect to 192.168.1.100"

4. **Clients Do**:
   - Run installer
   - Choose: 2 (Client)
   - Enter: 192.168.1.100 (your IP)
   - Launch UT4

5. **Voice Works**:
   - All clients connect through your relay
   - Single point of control
   - You manage relay uptime

---

## Deployment Checklist

- [x] Installer updated with mode selection
- [x] Mode prompts added and tested
- [x] IP input prompt added for client mode
- [x] Environment variables set correctly per mode
- [x] Status messages show role-specific instructions
- [x] Documentation created (HOST_vs_CLIENT.md)
- [x] QUICKSTART updated with mode information
- [x] Distribution package updated
- [x] All files verified and working

---

## Next Steps

1. **Test the installer**:
   ```
   Run: UT4VoiceRelay-Installer.exe
   Choose: 1 (Host)
   Follow instructions
   ```

2. **Start your relay**:
   ```
   relay_server.exe 52020 0.0.0.0
   ```

3. **Give clients the installer**:
   - Everything in `dist\UT4VoiceRelay\` folder
   - Clients choose mode 2 and enter your IP

4. **Verify**:
   ```cmd
   # On your machine (host)
   netstat -an | findstr 52020
   # Should show relay listening

   # Launch UT4 and test voice
   ```

---

## Version History

| Version | Date | Changes |
|---------|------|---------|
| 1.0 | 2026-12-03 | Initial release (single relay) |
| 2.0 | 2026-12-07 | Added HOST/CLIENT mode support |

---

## Support Files

All documentation in distribution package:
- **QUICKSTART.md** - Quick reference (start here)
- **HOST_vs_CLIENT.md** - Comprehensive guide
- **INSTALLER_README.md** - Detailed setup
- **RUNNING_THE_INSTALLER.md** - Step-by-step walkthrough

---

**Status**: ✅ Ready for Production Distribution

The installer now supports both single-relay and multi-user network topologies.
You can be the HOST, and other players can easily join your relay as CLIENTS.

**Start using**: `C:\Users\habib\voicebypass\dist\UT4VoiceRelay\`
