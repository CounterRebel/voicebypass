# UT4 Voice Relay - Installation Guide

## ⚡ Quick Start (5 minutes)

### For Everyone (HOST and CLIENT)

1. **Extract the ZIP file** to any location on your computer
   - Right-click the ZIP → Extract All
   - Or use 7-Zip / WinRAR to extract

2. **Run the installer**
   - Double-click: `UT4VoiceRelay-Installer.exe`

3. **Choose your mode**
   - If you're running the relay server: Choose **1 (Host)**
   - If you're connecting to someone else's relay: Choose **2 (Client)**

4. **For CLIENT mode:** Enter the relay server IP when prompted
   - Example: `158.120.66.6`

5. **Done!** Launch Unreal Tournament 4

---

## 🎛️ HOST Mode (You run the relay server)

### Setup
1. Run installer → Choose **1 (Host)**
2. Port forward port 52020 on your router:
   - Router admin page: `192.168.0.1` or `192.168.1.1`
   - Find "Port Forwarding" section
   - Forward: Port 52020 → Your Computer IP (usually `192.168.0.xxx`)
   - Save and restart router
3. Done! Files are installed automatically

### Starting the Relay
```cmd
cd "C:\Program Files\UT4VoiceRelay"
relay_server.exe 52020 0.0.0.0
```

Or look for desktop shortcut: "Unreal Tournament 4 with Voice"

Output should show:
```
[INFO] Relay listening on 0.0.0.0:52020
[INFO] Ready for connections
```

### Sharing with Other Players
Give them:
1. This entire folder (UT4VoiceRelay-Standalone)
2. Your relay IP address

That's it! They run the installer and choose CLIENT mode.

---

## 👥 CLIENT Mode (Connecting to someone else's relay)

### Setup
1. Run installer → Choose **2 (Client)**
2. When prompted, enter the relay server IP
   - Ask the HOST for their IP address
   - Example: `158.120.66.6`
3. Done! You're configured

### Launch Game
- Just start Unreal Tournament 4 normally
- Voice chat will automatically connect to the relay
- No relay server to manage on your computer

---

## 📋 What's Included

| File | Purpose |
|------|---------|
| `UT4VoiceRelay-Installer.exe` | Main installer (run this!) |
| `relay_server.exe` | Relay server (HOST mode only) |
| `vivoxsdk_x64.dll` | Voice SDK replacement |
| `QUICKSTART.md` | Quick start guide |
| `HOST_vs_CLIENT.md` | Detailed network information |
| `INSTALLER_README.md` | Installation details |

---

## ✅ Verification Checklist

### After Installation
- [ ] Installer completed without errors
- [ ] No "File not found" or permission errors during installation

### For HOST Only
- [ ] Port forwarding configured on your router
- [ ] `relay_server.exe` is running
- [ ] Check it's listening: `netstat -an | findstr 52020`
- [ ] Should show: `TCP    0.0.0.0:52020    0.0.0.0:0    LISTENING`

### For Everyone
- [ ] Launch Unreal Tournament 4
- [ ] Join a game
- [ ] Test voice communication with other players

---

## 🔧 Troubleshooting

### "Cannot connect to relay"

**Check 1: Relay is running (HOST only)**
```cmd
netstat -an | findstr 52020
# Should show: TCP    0.0.0.0:52020    0.0.0.0:0    LISTENING
```

**Check 2: Firewall is allowing relay**
- Windows Firewall might block `relay_server.exe`
- Run as Administrator
- Or add exception in Windows Firewall

**Check 3: Correct IP address (CLIENT only)**
- Ask HOST for their IP address
- Make sure you entered it correctly when prompted
- If HOST's IP changes, re-run installer and choose CLIENT mode again

### "Works on my local network but not from internet"

**Likely cause:** Port forwarding not working

**Solutions:**
1. Verify port forwarding on your router
   - Check port 52020 is forwarded to your computer
   - Try restarting router
   - Wait 30 seconds after enabling

2. Check if ISP is blocking port
   - Some ISPs block certain ports
   - Try different port if needed
   - Contact ISP if many ports are blocked

3. Verify port is actually open
   - From another computer: `Test-NetConnection -ComputerName [YOUR_IP] -Port 52020`
   - Should show: `TcpTestSucceeded : True`

### "Voice disconnects frequently"

**Solutions:**
1. Restart relay server
   - Stop `relay_server.exe`
   - Wait 5 seconds
   - Start it again

2. Check internet stability
   - Run: `ping 8.8.8.8`
   - Should show 0% loss

3. Restart router if needed
   - Unplug for 30 seconds
   - Plug back in
   - Restart relay after router boots

### "Files installed to wrong location?"

The installer automatically installs to:
- **DLL:** `C:\Program Files\UnrealTournament\Engine\Binaries\Win64\`
- **Relay:** `C:\Program Files\UT4VoiceRelay\`
- **Config:** `%LOCALAPPDATA%\UT4VoiceRelay\`

If you don't have this location, reinstall with Administrator privileges.

---

## 📞 Getting Help

### For Detailed Information
- **Network Setup:** Read `HOST_vs_CLIENT.md`
- **Installation Issues:** Read `INSTALLER_README.md`
- **Quick Reference:** Read `QUICKSTART.md`

### Common Questions

**Q: Do I need to run the relay on my UT4 machine?**  
A: No, the relay can run on any computer. Only the HOST needs to run `relay_server.exe`.

**Q: Can multiple people run relays?**  
A: Yes, but then each game needs to pick which relay to use.

**Q: What if my IP address changes?**  
A: If you're the HOST and your public IP changes, tell everyone the new IP. If you're CLIENT and need a new relay IP, re-run the installer.

**Q: Does this work over VPN?**  
A: Yes, but VPN latency will affect voice quality.

**Q: Is this secure?**  
A: Voice traffic is encrypted with AES-256. The encryption key is generated during installation.

---

## 🎮 You're Ready!

**Everything is set up. Just:**
1. Extract this folder
2. Run the installer
3. Choose your mode
4. Launch UT4
5. Play!

Enjoy Unreal Tournament 4 with working voice chat! 🎉

---

**Need more help?** Check the markdown files included in this folder.
