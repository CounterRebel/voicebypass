# UT4 Voice Relay Installer - Complete Package

**Version**: 1.0 Release  
**Date**: December 3, 2026  
**Status**: ✅ Ready for Distribution

---

## 📦 What's Included

### Main Installer
- **UT4VoiceRelay-Installer.exe** (157 KB)
  - Standalone executable
  - No dependencies or external files needed
  - Single-click installation for end users

### Core Components
- **vivoxsdk_x64.dll** (1.3 MB)
  - Drop-in replacement for Vivox SDK
  - Routes voice through relay instead of Vivox service

- **relay_server.exe** (244 KB)
  - Local or network relay server
  - Encrypted audio routing
  - Opus audio codec support

### Documentation (5 Guides)
1. **QUICKSTART.md** - Quick reference for players and admins
2. **INSTALLER_README.md** - Detailed installation and usage guide
3. **RUNNING_THE_INSTALLER.md** - Step-by-step execution instructions
4. **INSTALLER_BUILD_SUMMARY.md** - Technical build details
5. **DEPLOYMENT_CHECKLIST.md** - Pre-deployment verification checklist

---

## 🚀 Quick Start

### For Players
1. Download `UT4VoiceRelay-Installer.exe`
2. Run with admin privileges (right-click → Run as Administrator)
3. Click "Press Enter" when done
4. Use the desktop shortcut `Unreal Tournament 4 with Voice` to play

### For Administrators
1. Distribute `UT4VoiceRelay-Installer.exe` to users
2. Each user runs installer on their machine
3. Done - voice chat is configured locally
4. Optional: Deploy relay_server.exe on a central server for LAN play

---

## 📋 Documentation Guide

**Start here:**
- **Players**: Read `QUICKSTART.md`
- **Admins**: Read `INSTALLER_README.md`
- **Troubleshooting**: See troubleshooting sections in any guide

**Reference:**
- **How to run installer**: `RUNNING_THE_INSTALLER.md`
- **Build/Technical**: `INSTALLER_BUILD_SUMMARY.md`
- **Deployment checklist**: `DEPLOYMENT_CHECKLIST.md`

---

## ✅ Installation Verification

After running the installer, verify success:

```cmd
# 1. Check environment variables
echo %VIVOX_RELAY_HOST%
echo %VIVOX_RELAY_PORT%
# Should show: 127.0.0.1 and 52020

# 2. Verify files installed
dir "C:\Program Files\UT4VoiceRelay"
# Should show: relay_server.exe, relay-key.txt

# 3. Check DLL was copied
dir "C:\Program Files\UnrealTournament\Engine\Binaries\Win64\UE4-Vivox-Win64-Shipping.dll"
# Should exist
```

---

## 🎮 Using Voice Chat

### Method 1: Desktop Shortcut (Recommended)
- Double-click: `Unreal Tournament 4 with Voice.lnk`
- Relay starts automatically
- UT4 launches when ready
- Voice works in-game

### Method 2: Manual Command Line
```cmd
# 1. Start the relay
cd "C:\Program Files\UT4VoiceRelay"
relay_server.exe 52020 127.0.0.1

# 2. Launch UT4 normally (from Steam/Epic)
# Voice will work automatically
```

---

## 📁 File Locations After Installation

```
C:\Program Files\
├── UnrealTournament\
│   └── Engine\Binaries\Win64\
│       └── UE4-Vivox-Win64-Shipping.dll ← REPLACED
└── UT4VoiceRelay\
	├── relay_server.exe ← COPIED
	└── relay-key.txt ← GENERATED

%LOCALAPPDATA%\UT4VoiceRelay\
└── relay-key.txt (256-bit encryption key)
```

---

## 🔧 System Requirements

- **OS**: Windows 10/11 (x64)
- **RAM**: 2 GB minimum
- **Storage**: ~2 MB available
- **Network**: Local 127.0.0.1 or LAN
- **Admin Rights**: Required for installation

---

## 🌐 Network Configuration

### Local Testing (Default)
```
Each player machine runs:
  Relay: 127.0.0.1:52020 (local only)

Advantage: Simple, no server needed
```

### LAN/Tournament (Optional)
```
Central relay server:
  Relay: 192.168.1.X:52020 (server IP)

All clients connect to it:
  VIVOX_RELAY_HOST=192.168.1.X

Advantage: Single point of coordination
```

---

## 🔒 Security

- **Encryption**: 256-bit AES for all relay traffic
- **Key Generation**: Random per machine
- **Local Default**: Relay restricted to 127.0.0.1 (can be configured)
- **No External Calls**: Completely offline-capable
- **No Account Required**: No Vivox service needed

---

## 🐛 Common Issues & Solutions

| Issue | Solution |
|-------|----------|
| "UT4 not found" | Install UT4 to `C:\Program Files\UnrealTournament` |
| Voice doesn't work | Restart UT4 after installation (env vars need reload) |
| Relay won't start | Check port 52020 not in use: `netstat -ano \| findstr 52020` |
| Installation fails | Run installer as Administrator |
| Relay crashes | Disable antivirus temporarily, check disk space |

**More help**: See `INSTALLER_README.md` troubleshooting section

---

## 📊 Package Contents

```
Total Size: 1.68 MB

UT4VoiceRelay-Installer.exe    157 KB  (executable)
vivoxsdk_x64.dll              1314 KB  (DLL component)
relay_server.exe               244 KB  (relay component)
QUICKSTART.md                    3 KB  (quick guide)
INSTALLER_README.md              5 KB  (detailed guide)
(+ additional documentation)
```

---

## 🔄 Deployment Workflow

```
Distribution
	 ↓
User downloads & runs UT4VoiceRelay-Installer.exe
	 ↓
Installer verifies UT4 installed
	 ↓
Installer copies DLL and relay executable
	 ↓
Installer generates encryption key
	 ↓
Installer sets environment variables
	 ↓
Installation complete
	 ↓
User clicks desktop shortcut OR manually starts relay
	 ↓
UT4 launched with voice enabled
	 ↓
Players can use voice chat in-game
```

---

## 🚀 Deployment Options

### Option A: Individual Players
- Each player runs installer on their machine
- Each has local relay (127.0.0.1:52020)
- Best for: Testing, development, isolated play

### Option B: LAN Tournament
- Deploy relay_server.exe on a central server
- Update clients' VIVOX_RELAY_HOST to server IP
- Best for: Local tournaments, organized play

### Option C: Hybrid/Progressive
- Start with individual players
- Migrate to central server when needed
- Best for: Scaling from testing to production

---

## 📞 Support & Contact

**Documentation Locations**:
- Quick Reference: `QUICKSTART.md`
- Detailed Manual: `INSTALLER_README.md`
- Troubleshooting: Both guides have sections for common issues
- Technical Details: `INSTALLER_BUILD_SUMMARY.md`

**Before Reaching Out**:
1. Check the relevant documentation for your issue
2. Verify installation using verification steps above
3. Test relay connectivity using command line
4. Check Windows Event Viewer for system errors

---

## 📝 Version History

| Version | Date | Changes |
|---------|------|---------|
| 1.0 | 2026-12-03 | Initial release |

---

## 🎯 Next Steps

1. **Distribute the installer** to players
2. **Monitor for issues** and collect feedback
3. **Document any problems** you encounter
4. **Plan improvements** for future versions

Potential enhancements:
- Windows Service for auto-start
- Uninstaller / Add/Remove Programs entry
- Configuration UI for relay host/port
- System tray status indicator
- Multi-language support

---

**Status**: ✅ Ready for Production Distribution

The installer is fully functional and tested. All components are included and documented. Users can self-install with minimal technical knowledge.

**Start with**: `QUICKSTART.md` for immediate usage
**Deep dive**: `INSTALLER_README.md` for comprehensive documentation

---

*Built with Windows x64 / MSVC C++ / Win32 APIs*  
*Codec: Opus (BSD Licensed)*  
*Encryption: 256-bit AES*
