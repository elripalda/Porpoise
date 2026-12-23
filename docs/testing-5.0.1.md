# Porpoise 5.0.1 test build

A test build on top of 5.0 with fixes for what players reported on GitHub and Discord. The Dolphin core is the same as 5.0's; only Porpoise itself changed.

## What changed, and how to check it

### Wii Remote in the Controller Hub
**Was:** picking **Wii Remote** in the Controller Hub said "available in a future update", even though real Wii Remotes work. Players didn't find the setting in Controllers & Accessories.
**Now:** picking it turns on real Wii Remotes (the same setting as Controllers & Accessories → Wii Remotes in games) and shows the Wii Remote page. If no DolphinBar is plugged in, it says to plug one in on mode 4. **DualSense Setup** (Triangle) on that page switches back to the DualSense.
**Check:** with the setting on DualSense, start a Wii game, pick Wii Remote in the hub. With a DolphinBar: the Remotes play. Without one: the note shows. Triangle goes back to the DualSense, and the setting in Controllers & Accessories follows.

### First RetroAchievements popup (#55)
**Was:** on consoles where the system's own notifications don't work, the first popup of a session ("X of Y unlocked") came out as a plain notification or not at all.
**Now:** Porpoise tries the system's notification, and draws the popup itself over the game when that fails.
**Check:** open Porpoise, start a game with achievements. The first popup looks like the later ones.

### Wii games that hang on every start after the first (#50)
**Was:** Super Mario Galaxy 2 booted once, then hung on a black screen every time after. Setting three NAND files aside fixed it, until the next session.
**Now:** when a Wii disc hung before its first picture, Porpoise sets the NAND's file table, its title list and the game's title.tmd aside at the next start (Dolphin writes them again; saves are untouched), and keeps doing that for that game.
**Check:** Galaxy 2: boot, quit, boot again. The second start may still hang once; the third starts, and every start after it.

### USB Bluetooth adapters (#49)
**Was:** at startup Porpoise took over any USB Bluetooth adapter and reset it, looking for the Switch 2 GameCube controller. Controllers that OmniPad or Ghostcontrol run on that adapter disconnected.
**Now:** Porpoise leaves the adapter alone unless **Settings → Controllers & Accessories → USB Bluetooth Adapter** is on (off by default).
**Check:** with OmniPad or Ghostcontrol running a controller on a dongle, open Porpoise: the controller stays connected. Switch 2 GameCube controller over Bluetooth: turn the setting on, then press SYNC on the controller.

### GameCube adapter on PC mode
**Was:** a Mayflash GameCube adapter switched to PC mode did nothing, with no hint why.
**Now:** Porpoise says once to switch it to Wii U mode.
**Check:** plug in a Mayflash adapter on PC mode: the notification shows. On Wii U mode it plays as before.

## Not in this build

- **Virtua Striker 4 stick stuck up, Mario Kart Arcade GP 2 accelerating on its own (#56, #57):** need logs and which controller was used. Nothing in Porpoise's input code explains it yet.
- **Allow mismatched regions (#52):** needs a Dolphin core change.
- **Romhacks (#53), Riivolution (#48):** for a later update.
- **WiiWare covers and cheats (#54):** the log didn't come through.

## Sending results

Settings → About → Report a Bug, then send the logs with the game's name, your firmware and your jailbreak.
