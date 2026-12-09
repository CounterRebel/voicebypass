# UT4 Voice Relay - HOST vs CLIENT Configuration

## Overview

The UT4 Voice Relay Installer now supports two deployment modes:

### **HOST Mode**
You run the relay server on your machine and other players connect to you.
- **Use this if**: You want to host voice for a group of players
- **Relay listens on**: 0.0.0.0:52020 (all network interfaces)
- **Players need**: Your IP address (e.g., 192.168.1.100)
- **Port forwarding**: May be needed if players are on different networks

### **CLIENT Mode**
You connect to a relay server running on another player's machine.
- **Use this if**: Someone else is hosting the relay
- **Relay connects to**: Remote host IP address (e.g., 192.168.1.100)
- **Port needed**: 52020 on the relay server
- **Requirements**: Host must be running and accessible

---

## Installation Process

### For the HOST (You)

1. **Run the installer**:
   ```
   Right-click UT4VoiceRelay-Installer.exe
   → Run as administrator
   ```

2. **Choose mode**:
   ```
   Select installation mode:

	 1. Host - Run the relay server on this machine
	 2. Client - Connect to a relay server on another machine

   Enter your choice (1 or 2): 1
   ```

3. **Installation completes**:
   - DLL copied to UT4
   - Relay server installed
   - Environment variables set for local relay (127.0.0.1:52020)
   - Ready to start relay

4. **Share relay details with players**:
   - **Your IP address**: Find it with `ipconfig` command
	 ```
	 IPv4 Address: 192.168.1.100
	 ```
   - **Port**: 52020 (always the same)
   - **Example**: "Connect to 192.168.1.100:52020"

### For CLIENTS (Other Players)

1. **Run the installer**:
   ```
   Right-click UT4VoiceRelay-Installer.exe
   → Run as administrator
   ```

2. **Choose mode**:
   ```
   Select installation mode:

	 1. Host - Run the relay server on this machine
	 2. Client - Connect to a relay server on another machine

   Enter your choice (1 or 2): 2
   ```

3. **Enter host IP**:
   ```
   Enter relay server IP address (e.g., 192.168.1.100): 192.168.1.100
   ```

4. **Installation completes**:
   - DLL copied to UT4
   - Relay server copied (not needed as client, but kept for compatibility)
   - Environment variables set to connect to remote relay
   - Ready to play

---

## Running the Voice Relay

### For HOST

**Option 1: Use desktop shortcut (easiest)**
- Click: `Unreal Tournament 4 with Voice`
- Relay automatically starts on 0.0.0.0:52020
- UT4 launches

**Option 2: Manual start**
```cmd
cd "C:\Program Files\UT4VoiceRelay"
relay_server.exe 52020 0.0.0.0
```
Then launch UT4 normally.

**Option 3: Specific network interface (advanced)**
```cmd
relay_server.exe 52020 192.168.1.100
```

### For CLIENT

Clients use the same methods as host, but:
- The relay server is not running on their machine
- They automatically connect to the host's relay via `VIVOX_RELAY_HOST`
- The relay must already be running on the host before they launch UT4

---

## Network Setup

### Local Network (LAN)

**Network**: All computers on same network (e.g., home/office WiFi)

```
Your Machine (HOST)
├── Relay: 192.168.1.100:52020
└── UT4 (using local relay)

Player 1 (CLIENT)
├── UT4 (connects to 192.168.1.100:52020)
└── Voice data goes through relay

Player 2 (CLIENT)
├── UT4 (connects to 192.168.1.100:52020)
└── Voice data goes through relay
```

**Setup**:
1. Host runs: `relay_server.exe 52020 0.0.0.0`
2. Host IP: Check with `ipconfig` → "IPv4 Address"
3. Clients enter host IP during installation
4. All players connect to same relay

### Internet (Different Networks)

**Network**: Players on different internet connections

```
Your Machine (HOST)
├── ISP gives you public IP (e.g., 203.0.113.42)
├── Home router at 192.168.1.1
├── Relay listening on: 0.0.0.0:52020 (home network)
└── Need to port-forward 52020 to reach from outside

Player 1 (CLIENT, Different Home)
├── Enters your public IP: 203.0.113.42
└── Connects to relay through port 52020
```

**Setup** (requires port forwarding):
1. Host: Get your public IP from https://whatismyipaddress.com
2. Host: Enable port forwarding on home router
   - Forward port 52020 to your computer's IP (192.168.1.100)
3. Host: Run relay: `relay_server.exe 52020 0.0.0.0`
4. Clients: Enter your public IP during installation
5. Clients: Enter: `203.0.113.42` (your public IP)

**Important**: Your ISP may block this. Check:
- Port forwarding settings in router
- Firewall on Windows (allow relay_server.exe)
- ISP may not allow game server hosting

---

## Finding Your IP Address

### For HOST - Share this with players

**Method 1: Command Prompt**
```cmd
ipconfig
```
Look for "IPv4 Address" under your network adapter
Example output:
```
Ethernet adapter Ethernet:
   IPv4 Address. . . . . . . . . : 192.168.1.100
   Subnet Mask . . . . . . . . . : 255.255.255.0
   Default Gateway . . . . . . . : 192.168.1.1
```

**Method 2: Windows Settings**
1. Settings → Network & Internet → WiFi (or Ethernet)
2. Click your network name
3. Look for "IP address"

**For Internet players** (not local network):
- Use https://whatismyipaddress.com
- Note: Requires port forwarding setup

---

## Verification

### HOST Side

```cmd
# Check relay is running
netstat -an | findstr 52020
# Should show: TCP    0.0.0.0:52020    0.0.0.0:0    LISTENING

# Check relay listening on all interfaces
ipconfig
# Note your IPv4 address
```

### CLIENT Side

```cmd
# Check environment variables
echo %VIVOX_RELAY_HOST%
# Should show: host IP address (e.g., 192.168.1.100)

echo %VIVOX_RELAY_PORT%
# Should show: 52020
```

### Both Sides

Launch UT4 and test voice in a game server.

---

## Troubleshooting

### "Cannot connect to relay"

**Check 1: Relay is running**
- Host must run: `relay_server.exe 52020 0.0.0.0`
- Use: `netstat -an | findstr 52020` to verify

**Check 2: Firewall is blocking relay**
```cmd
netsh advfirewall firewall add rule name="UT4 Voice Relay" dir=in action=allow program="C:\Program Files\UT4VoiceRelay\relay_server.exe"
```

**Check 3: IP address is correct**
```cmd
# On host
ipconfig
# Note IPv4 Address

# On client
ping 192.168.1.100
# Should respond (network connectivity works)
```

**Check 4: Port 52020 is not in use**
```cmd
netstat -ano | findstr 52020
# If another process uses it, stop it or use different port
```

### "Host IP not resolving"

**Network issues**:
1. Both machines on same WiFi/network?
2. Host's firewall blocking port 52020?
3. Host running the relay?

**Test connectivity**:
```cmd
# From client, ping host
ping 192.168.1.100

# Try to access relay port
Test-NetConnection -ComputerName 192.168.1.100 -Port 52020
```

### "Voice still not working"

1. **Restart UT4** - Environment variables are read on launch
2. **Check relay key** - Both host and client need same key
   - Relay key stored at: `%LOCALAPPDATA%\UT4VoiceRelay\relay-key.txt`
   - Share same key across machines if needed
3. **Check Audio Devices** - Mic and speakers working in UT4?
4. **Look at logs** - Run relay with output redirection:
   ```cmd
   relay_server.exe 52020 0.0.0.0 > relay.log 2>&1
   type relay.log
   ```

---

## Advanced Configuration

### Using Different Port

If port 52020 is in use:

1. **Host**: `relay_server.exe 52021 0.0.0.0` (use port 52021)
2. **Host & Clients**: Update environment variable
   ```cmd
   setx VIVOX_RELAY_PORT 52021
   ```
3. **Restart UT4**

### Multiple Relay Servers

For large groups, run multiple relays:

```cmd
# Host Machine 1
relay_server.exe 52020 192.168.1.100

# Host Machine 2
relay_server.exe 52020 192.168.1.101

# Clients point to their nearest host
```

### Relay Key Sharing (Multi-Machine)

If clients connect from different machines, they need the same encryption key:

1. **On host**: Copy key from `%LOCALAPPDATA%\UT4VoiceRelay\relay-key.txt`
2. **On each client**: 
   - Create folder: `%LOCALAPPDATA%\UT4VoiceRelay\`
   - Create file: `relay-key.txt`
   - Paste the key content (256-character hex string)
3. **Restart UT4** on clients

---

## Summary

| Aspect | Host | Client |
|--------|------|--------|
| Runs relay server | ✅ Yes | ❌ No |
| Needs relay running | ✅ Must start it | ✅ Host must run it |
| Relay listens on | 0.0.0.0:52020 | Connects to remote IP |
| Other players see | Your IP address | Host IP address |
| Port forwarding needed | ✅ For internet | ✅ For internet |
| Shared encryption key | ✅ All must match | ✅ All must match |

**Next Step**: Run the installer and choose your mode!
