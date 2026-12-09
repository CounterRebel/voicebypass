# ✅ UT4 Voice Relay - Ready for Internet Play

**Your Configuration**: HOST with Public IP  
**Your Public IP**: 158.120.66.6  
**Port**: 52020  
**Network**: Internet (Different States)

---

## Quick Start for YOU (HOST)

### Step 1: Run the Installer
```
UT4VoiceRelay-Installer.exe
→ Choose: 1 (Host)
→ Done!
```

The installer will configure your relay to use your public IP: **158.120.66.6**

### Step 2: Port Forwarding (IMPORTANT!)
Your router needs to forward port 52020 to your computer for internet play:

1. Open browser → `192.168.0.1` or `192.168.1.1` (your router)
2. Login with router admin credentials
3. Find "Port Forwarding" or "Virtual Server" section
4. Create new rule:
   - **External Port**: 52020
   - **Internal IP**: 192.168.0.124 (your computer)
   - **Internal Port**: 52020
   - **Protocol**: TCP
5. Save and restart router

### Step 3: Start the Relay
```cmd
cd "C:\Program Files\UT4VoiceRelay"
relay_server.exe 52020 0.0.0.0
```

Or use desktop shortcut: `Unreal Tournament 4 with Voice`

Output should show:
```
[INFO] Relay listening on 0.0.0.0:52020
[INFO] Ready for connections
```

### Step 4: Share Your Details with Other Players

Tell them:
```
Voice Relay Information:
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
Host IP: 158.120.66.6
Port: 52020
Address: 158.120.66.6:52020
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━

Setup:
1. Download: UT4VoiceRelay-Installer.exe
2. Run installer
3. Choose: 2 (Client)
4. Enter: 158.120.66.6
5. Launch UT4 → Voice works!
```

### Step 5: Launch UT4
Once relay is running:
1. Launch Unreal Tournament 4
2. Join a game
3. Test voice communication

---

## For Other Players (CLIENTS)

They need to:

1. **Get the installer**
   - Download `UT4VoiceRelay-Installer.exe` from you
   - Or get the full `dist\UT4VoiceRelay` folder

2. **Run installer**
   ```
   UT4VoiceRelay-Installer.exe
   → Choose: 2 (Client)
   → Enter IP: 158.120.66.6
   → Done!
   ```

3. **Launch UT4**
   - Voice automatically connects to your relay
   - No relay server to manage on their end

---

## Network Diagram

```
┌─────────────────────────────────────────────┐
│          YOUR COMPUTER (HOST)               │
│          State: [Your Location]             │
│                                             │
│  ┌────────────────────────────────────────┐ │
│  │  Relay Server (52020)                  │ │
│  │  Listening on: 0.0.0.0:52020           │ │
│  │  Public IP: 158.120.66.6               │ │
│  └────────────────────────────────────────┘ │
│                    ↑                        │
│          ISP Public IP                     │
│       (158.120.66.6:52020)                 │
└─────────────────────────────────────────────┘
		 ↑         ↑         ↑
	INTERNET (Different States)
		 ↓         ↓         ↓
┌──────────┐ ┌──────────┐ ┌──────────┐
│ Player 1 │ │ Player 2 │ │ Player 3 │
│ CLIENT   │ │ CLIENT   │ │ CLIENT   │
│ State: A │ │ State: B │ │ State: C │
│          │ │          │ │          │
│ Connects │ │ Connects │ │ Connects │
│ to relay │ │ to relay │ │ to relay │
│158.120.  │ │158.120.  │ │158.120.  │
│66.6:52020│ │66.6:52020│ │66.6:52020│
└──────────┘ └──────────┘ └──────────┘
```

---

## Troubleshooting

### "Cannot connect to relay"

**Check 1: Relay is running**
```cmd
netstat -an | findstr 52020
# Should show: TCP    0.0.0.0:52020    0.0.0.0:0    LISTENING
```

**Check 2: Port forwarding is working**
1. Start relay: `relay_server.exe 52020 0.0.0.0`
2. From another computer, try:
   ```cmd
   Test-NetConnection -ComputerName 158.120.66.6 -Port 52020
   # Should show: TcpTestSucceeded : True
   ```

**Check 3: Firewall is allowing relay**
```cmd
netsh advfirewall firewall add rule name="UT4 Voice Relay" dir=in action=allow program="C:\Program Files\UT4VoiceRelay\relay_server.exe"
```

**Check 4: Port forwarding configured**
- Check router settings for port 52020 → 192.168.0.124
- Restart router if unsure
- Wait 30 seconds after enabling port forwarding

### "Clients can connect locally but not over internet"

**Likely cause**: Port forwarding not working

**Solutions**:
1. **Verify port forwarding**:
   - Login to router
   - Check port 52020 is forwarded to 192.168.0.124
   - Restart router
   - Wait 1 minute

2. **Check ISP blocking**:
   - Some ISPs block port 52020
   - Try different port (e.g., 25020):
	 ```cmd
	 relay_server.exe 25020 0.0.0.0
	 setx VIVOX_RELAY_PORT 25020
	 # Tell clients to enter IP as: 158.120.66.6:25020
	 ```

3. **Check firewall**:
   - Windows Firewall may block relay
   - Add rule (see above)

4. **Restart everything**:
   - Stop relay
   - Restart router
   - Restart computer
   - Start relay again

### "Voice disconnects frequently"

**Possible causes**:
- Network instability
- Router resetting connection
- Firewall timeout

**Solutions**:
1. Check internet stability: `ping 8.8.8.8`
2. Restart relay: Stop and start relay_server.exe
3. Check router logs for disconnections

---

## Important Information

### Your Details
```
PUBLIC IP: 158.120.66.6
PORT: 52020
ADDRESS: 158.120.66.6:52020
MODE: HOST (you run the relay)
```

### What You Need to Do
1. ✅ Port forward 52020 on your router
2. ✅ Run installer and choose HOST mode
3. ✅ Start relay: `relay_server.exe 52020 0.0.0.0`
4. ✅ Share IP with other players
5. ✅ Restart relay if it disconnects

### What Players Do
1. Download installer
2. Run and choose CLIENT mode
3. Enter your IP: 158.120.66.6
4. Launch UT4

---

## Verification Checklist

- [ ] Installer run → Chose 1 (Host)
- [ ] Port forwarding enabled on router
- [ ] Relay started: `relay_server.exe 52020 0.0.0.0`
- [ ] `netstat -an | findstr 52020` shows listening
- [ ] Internet test from another computer: `Test-NetConnection -ComputerName 158.120.66.6 -Port 52020` → Success
- [ ] Shared IP with other players
- [ ] Players installed as CLIENT mode with IP 158.120.66.6
- [ ] Players can launch UT4 and connect
- [ ] Voice works in-game

---

## Support

**Quick reference**: QUICKSTART.md  
**Detailed guide**: HOST_vs_CLIENT.md  
**Port forwarding help**: Check your router manual or https://portforward.com  
**ISP blocking check**: Contact ISP about port 52020 usage

---

**You're all set!** Your relay is configured for internet play across different states.

**Share this with other players**: The full `dist\UT4VoiceRelay` folder
