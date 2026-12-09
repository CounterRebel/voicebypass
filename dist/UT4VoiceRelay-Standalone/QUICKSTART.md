# Quick Start Guide: UT4 Voice Relay (Updated)

## For Players

### Step 1: Run the Installer
1. Download UT4VoiceRelay-Installer.exe
2. Right-click it → "Run as administrator"
3. Select your mode (see below)
4. Follow the on-screen instructions

### Step 2: Choose Your Role

**Are you hosting the relay?** (Other players connect to you)
`
Select installation mode:
  1. Host - Run the relay server on this machine
     (Choose this if you're hosting)

Enter your choice (1 or 2): 1
`

**Or are you joining someone's relay?** (Someone else is hosting)
`
Select installation mode:
  2. Client - Connect to a relay server on another machine
     (Choose this if someone else is hosting)

Enter your choice (1 or 2): 2
Enter relay server IP address: 192.168.1.100
`

### Step 3: Start Voice Chat

#### If you chose HOST mode:

**Easy Method (Recommended):**
- Use the desktop shortcut: **"Unreal Tournament 4 with Voice"**
- Relay automatically starts on 0.0.0.0:52020
- Share your IP address with other players:
  `
  Open Command Prompt: ipconfig
  Look for: IPv4 Address (e.g., 192.168.1.100)
  `

**Manual Method:**
1. Open Command Prompt as administrator
2. Run: C:\Program Files\UT4VoiceRelay\relay_server.exe 52020 0.0.0.0
3. Launch UT4 normally
4. Voice should work

#### If you chose CLIENT mode:

1. Wait for host to start their relay
2. Use desktop shortcut or launch UT4 normally
3. Voice should automatically connect to host's relay
4. No relay server to start on your machine

### Step 4: Test Voice
- Join a game with other players
- Press your voice key (default: V)
- Speak into your microphone
- Other players should hear you

---

## For System Administrators

### Installation Locations
- **DLL**: C:\Program Files\UnrealTournament\Engine\Binaries\Win64\UE4-Vivox-Win64-Shipping.dll
- **Relay**: C:\Program Files\UT4VoiceRelay\relay_server.exe
- **Key**: %LOCALAPPDATA%\UT4VoiceRelay\relay-key.txt

### Environment Variables Set by Installer

**HOST mode**:
`
VIVOX_RELAY_HOST=127.0.0.1
VIVOX_RELAY_PORT=52020
`

**CLIENT mode**:
`
VIVOX_RELAY_HOST=<player-entered-ip>
VIVOX_RELAY_PORT=52020
`

### Verification

**HOST side**:
`
netstat -an | findstr 52020
# Should show: TCP    0.0.0.0:52020    0.0.0.0:0    LISTENING
`

**CLIENT side**:
`
echo %VIVOX_RELAY_HOST%
echo %VIVOX_RELAY_PORT%
# Should show the host's IP and 52020
`

## Deployment Options

### Option 1: Local Testing (CLIENT mode on each machine)
- Each machine connects to relay on 127.0.0.1
- Simple, no network setup needed
- Best for: Initial testing, single-machine testing

### Option 2: LAN Play (HOST mode on one machine)
- One player runs relay in HOST mode
- Other players run installer in CLIENT mode
- All connect to same host relay
- Best for: Local tournaments, organized play

### Option 3: Internet/Cloud (PORT FORWARDING required)
- Host runs relay on 0.0.0.0:52020
- Host enables port forwarding on router
- Clients enter host's public IP
- Best for: Remote players, distributed testing

---

## Troubleshooting

### "Cannot connect to relay"
1. HOST must be running: elay_server.exe 52020 0.0.0.0
2. Use correct IP address (check with ipconfig)
3. Check firewall allows port 52020
4. Verify relay is accessible: Test-NetConnection -ComputerName <ip> -Port 52020

### Voice not working
1. Verify relay is running (see above)
2. Restart UT4 after installation
3. Ensure port 52020 is not in use by another application
4. Check UT4 audio settings (mic and speakers)

### Wrong IP entered
1. Run installer again
2. Choose CLIENT mode
3. Enter correct relay server IP

### Need to change relay IP (CLIENT mode)
`
# Update environment variable
setx VIVOX_RELAY_HOST <new-ip>

# Restart UT4
`

---

## Need More Help?

- **HOST vs CLIENT details**: See HOST_vs_CLIENT.md
- **Detailed setup**: See INSTALLER_README.md
- **Network troubleshooting**: See HOST_vs_CLIENT.md troubleshooting section
- **Step-by-step walkthrough**: See RUNNING_THE_INSTALLER.md

---

**Key Difference**:
- **HOST**: You run the relay, others connect to you
- **CLIENT**: You connect to someone else's relay

Choose based on your role in the voice group!
