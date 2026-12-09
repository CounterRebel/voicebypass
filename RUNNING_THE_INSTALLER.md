# How to Run the UT4 Voice Relay Installer

## For End Users

### Step 1: Get the Files
Download the entire `UT4VoiceRelay` folder containing:
- `UT4VoiceRelay-Installer.exe` (the main installer)
- `vivoxsdk_x64.dll` (voice-enabled DLL)
- `relay_server.exe` (relay server)
- `QUICKSTART.md` (quick reference)
- `INSTALLER_README.md` (detailed guide)

### Step 2: Ensure UT4 is Installed
The installer expects Unreal Tournament 4 at:
```
C:\Program Files\UnrealTournament
```

If UT4 is in a different location, the installer will fail with an error message telling you where it's looking.

### Step 3: Run the Installer

**Windows 10/11:**
1. Right-click `UT4VoiceRelay-Installer.exe`
2. Select "Run as administrator"
3. Click "Yes" on the User Account Control prompt
4. Follow the console output

**What the installer does:**
```
========================================
UT4 Voice Relay Installer
========================================

--- Installation Directories ---
UT4 Path: C:\Program Files\UnrealTournament
Relay Install: C:\Program Files\UT4VoiceRelay
Key Location: C:\Users\<YourUsername>\AppData\Local\UT4VoiceRelay

--- Creating Directories ---
[OK] Created directory: C:\Program Files\UT4VoiceRelay
[OK] Created directory: C:\Users\...\AppData\Local\UT4VoiceRelay

--- Installing Files ---
[OK] Copied C:\Program Files\UnrealTournament\Engine\Binaries\Win64\UE4-Vivox-Win64-Shipping.dll
[OK] Copied C:\Program Files\UT4VoiceRelay\relay_server.exe

--- Generating Relay Key ---
[OK] Generated relay key: C:\Users\...\AppData\Local\UT4VoiceRelay\relay-key.txt

--- Setting Environment Variables ---
[OK] Set environment variable: VIVOX_RELAY_HOST=127.0.0.1
[OK] Set environment variable: VIVOX_RELAY_PORT=52020

--- Installation Complete ---
[OK] Voice relay is ready to use
[INFO] Start the relay with: C:\Program Files\UT4VoiceRelay\relay_server.exe 52020 127.0.0.1
[INFO] Relay key stored at: C:\Users\...\AppData\Local\UT4VoiceRelay\relay-key.txt

--- Testing Relay ---
NOTE: Relay is not automatically started. To use voice:
  1. Start the relay: C:\Program Files\UT4VoiceRelay\relay_server.exe 52020 127.0.0.1
  2. Launch UT4 with the voice launcher shortcut

========================================
Installation successful!
Press Enter to continue...
========================================
```

### Step 4: Verify Installation

Open Command Prompt as administrator and run:
```cmd
# Check environment variables were set
echo %VIVOX_RELAY_HOST%
echo %VIVOX_RELAY_PORT%
# Should output: 127.0.0.1 and 52020
```

## Starting the Voice Relay

After installation, you have two options to start the relay:

### Option A: Use the PowerShell Shortcut (Easiest)

A desktop shortcut `Unreal Tournament 4 with Voice.lnk` is automatically created if it doesn't exist.

**To use it:**
1. Double-click the shortcut on your desktop
2. The relay will start automatically
3. UT4 will launch when the relay is ready
4. Voice chat will work in-game

**What happens behind the scenes:**
```powershell
# Start the relay server
C:\Program Files\UT4VoiceRelay\relay_server.exe 52020 127.0.0.1

# Wait for it to listen on port 52020
# (checks every 100ms, waits up to 5 seconds)

# When relay is ready, start UT4
# (DLL automatically connects to relay)
```

### Option B: Manual Command Line

If you prefer manual control:

1. **Open Command Prompt as Administrator**
   - Press `Win+X`, select "Windows Terminal (Admin)" or "Command Prompt (Admin)"

2. **Start the relay**
   ```cmd
   C:\Program Files\UT4VoiceRelay\relay_server.exe 52020 127.0.0.1
   ```

3. **You'll see**
   ```
   [INFO] Relay listening on 127.0.0.1:52020
   [INFO] Ready for connections
   ```

4. **In another window, launch UT4 normally**
   - From Steam or Epic Games Launcher
   - Or run: `C:\Program Files\UnrealTournament\Binaries\Win64\UE4-Cmd.exe`

5. **To stop the relay**
   - Press `Ctrl+C` in the relay window
   - Or close the command prompt window

## Troubleshooting Installation

### "UT4 not found at C:\Program Files\UnrealTournament"

**Cause**: UT4 is not installed in the default location.

**Solutions**:
1. Install UT4 to `C:\Program Files\UnrealTournament` (recommended)
2. Or manually copy `vivoxsdk_x64.dll` to: `C:\Program Files\UnrealTournament\Engine\Binaries\Win64\`

### "Failed to create directory"

**Cause**: Permission issues or disk full.

**Solutions**:
1. Run installer as administrator (see Step 3)
2. Check disk has at least 500 MB free
3. Ensure C: drive isn't full
4. Temporarily disable antivirus if it blocks file operations

### Environment variables not set

**Cause**: Registry access denied.

**Solutions**:
1. Run installer as administrator
2. Restart your computer after installation
3. Manually set variables:
   - Right-click "This PC" → Properties
   - → Advanced system settings
   - → Environment Variables
   - Add: `VIVOX_RELAY_HOST = 127.0.0.1`
   - Add: `VIVOX_RELAY_PORT = 52020`

## Troubleshooting Runtime

### Relay won't start

**Check 1: Is port 52020 in use?**
```cmd
netstat -ano | findstr 52020
```

If it shows a process listening on 52020:
- Close that application
- Try a different port: `relay_server.exe 52021 127.0.0.1`

**Check 2: Is relay_server.exe where expected?**
```cmd
dir "C:\Program Files\UT4VoiceRelay"
```

Should show `relay_server.exe`

### Voice doesn't work in-game

**Check 1: Is relay running?**
```cmd
netstat -an | findstr 52020
```

Should show:
```
TCP    127.0.0.1:52020    0.0.0.0:0    LISTENING
```

**Check 2: Restart UT4**
- Environment variables are read at game launch
- Close UT4 completely (check Task Manager)
- Restart UT4

**Check 3: Check environment variables in-game**
- Some games cache environment variables
- Full restart of Windows may be needed

### Relay crashes or disconnects

**Common causes**:
1. Another application is interfering
2. Firewall is blocking the relay
3. Network issue between DLL and relay

**Check firewall:**
```cmd
netsh advfirewall firewall add rule name="UT4 Voice Relay" dir=in action=allow program="C:\Program Files\UT4VoiceRelay\relay_server.exe" enable=yes
```

## Advanced Usage

### Using Different Port

If port 52020 is unavailable:

1. **Start relay on different port**
   ```cmd
   C:\Program Files\UT4VoiceRelay\relay_server.exe 52021 127.0.0.1
   ```

2. **Update environment variable**
   - Open Command Prompt as admin
   - Run: `setx VIVOX_RELAY_PORT 52021`
   - Restart UT4

### Connecting Multiple Machines (Local Network)

For LAN gaming:

1. **On relay server machine**
   ```cmd
   C:\Program Files\UT4VoiceRelay\relay_server.exe 52020 0.0.0.0
   # This listens on all network interfaces
   ```

2. **On client machines**
   - Run installer normally
   - Update VIVOX_RELAY_HOST to relay server IP:
	 ```cmd
	 setx VIVOX_RELAY_HOST <relay-server-ip>
	 ```
   - Copy relay-key.txt from relay server to same location on clients
   - Restart UT4

### Logging/Debugging

To see relay logs:
```cmd
# Relay writes to console - redirect to file for logs
C:\Program Files\UT4VoiceRelay\relay_server.exe 52020 127.0.0.1 > relay.log 2>&1
# Then view with:
type relay.log
```

## Uninstalling

**To completely remove the voice relay:**

1. **Delete the installation directory**
   ```cmd
   rmdir /S "C:\Program Files\UT4VoiceRelay"
   ```

2. **Delete the key file**
   ```cmd
   rmdir /S "%LOCALAPPDATA%\UT4VoiceRelay"
   ```

3. **Restore original Vivox DLL** (if you have it backed up)
   ```cmd
   # Copy original to:
   # C:\Program Files\UnrealTournament\Engine\Binaries\Win64\UE4-Vivox-Win64-Shipping.dll
   ```

4. **Remove environment variables**
   - Right-click "This PC" → Properties
   - → Advanced system settings
   - → Environment Variables
   - Delete `VIVOX_RELAY_HOST` and `VIVOX_RELAY_PORT`

5. **Restart computer**

---

**Having problems?** See the detailed guides:
- Quick Reference: `QUICKSTART.md`
- Full Documentation: `INSTALLER_README.md`
