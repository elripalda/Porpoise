<p align="center"><img src="https://github.com/elripalda/Porpoise-Dolphin-Emulator-for-PS5/raw/Main/docs/images/banner.png" alt="Porpoise" width="100%"></p>

**Porpoise 5.5**

A brand-new Dolphin core, smoother menus, achievements you can see before you play, and an installer that sets everything up in one step.

### The new Dolphin core
Porpoise now runs on **Dolphin 2612**, the newest Dolphin there is, released on December 25. All of Porpoise's own PS5 work came with it.

- **Shorter stutters** when a game loads something new. In Dolphin's own tests the worst ones take about a third less time
- **Games start faster**, and much faster from the second time on. Shaders are ready before the game starts, and kept for next time
- **Dolphin's latest game fixes:** updated settings for dozens of games, better surround sound, and a more accurate Wii Remote speaker
- **Ten new screen filters**, with the CRT Pi and CRT Lottes looks that came with this Dolphin

### Menus
- **Smoother everywhere**, at 4K and 120 Hz most of all, with pages and pop-ups that fade into each other
- **One look for every pop-up**, in all your themes
- **A new Controller Hub:** pick what you're holding, then what the game sees, for all four players
- **A code for each player's phone.** Your phone comes back as the same player every time

### Achievements
- **See a game's achievements before you play it**, on its own page or all together in My Achievements
- **Pop-ups like the PS5's own trophies.** Press the PS button on one to go straight to that achievement
- **Sign in with your phone** by scanning a code, or with the controller
- **Pick the sound:** the PS5's, RetroAchievements', Porpoise's or your own

### Your home screen
- **A new icon and backdrop** for Porpoise
- **Better tiles for your games**, with art and logos from SteamGridDB and LaunchBox, and a list of every tile you've made

### In a game
- **Frame Generation up to 4x:** a 30 fps game can show 120 on a 120 Hz TV
- **Mods** made for Riivolution, with a page of their own in each game's settings. Your game's file isn't changed
- **Ten new side panels** for 4:3 games, from walnut to cassette deck
- Safer save states and Quick Resume, and settings that suit hacked games

### PS5 and PS5 Pro
- **Installs and updates in moments:** only what changed is written
- **Firmware 14.00 to 14.42:** everything Porpoise needs is ready for the new jailbreaks
- **On a PS5 Pro**, a new install starts at a higher resolution
- Fixes for bugs reported on GitHub and the Discord, and every new screen in all 16 languages

> [!NOTE]
> Found a bug? **Settings → About → Report a Bug** saves Porpoise's logs. Send them with the game's name on the **[RIPALDA Discord](https://discord.gg/GgDE5Vynyu)**.

Thanks to the Dolphin team for a great release, and to everyone who tried the test builds and sent their logs.

Porpoise is free. If you'd like to support it: **[ko-fi.com/ripalda](https://ko-fi.com/ripalda)**

Keep sending your logs. They're how every build gets better.

## Install or update

**From 2.0 or later:** **Settings → About → Updates**.

**In one step:** send **`Porpoise-5.5-Installer.elf`** to the PS5 with your payload sender (port 9021). It installs Porpoise, or updates the one you have, and adds it to the home screen. If your sender only passes on part of the file, put the same `.elf` on a USB drive, plug it in and send it again.

**By hand:** download **`Porpoise-5.5.zip`**, delete `/data/homebrew/PPSA99764/` on the PS5, and copy the **`PPSA99764`** folder into **`/data/homebrew/`**. With FTP, use binary transfers (FileZilla: Transfer → Transfer type → Binary), or some text files won't copy.

Your games, saves and settings in `/data/porpoise/` are kept each way.

**Use ShadowMountPlus 1.7 beta 4 or newer.** With older versions, Porpoise can close the moment it opens on some setups.

Porpoise contains no games, BIOS or firmware. Play only games you own. Not affiliated with Nintendo, Sony or RetroAchievements. Licenses are in `licenses/README.txt` inside the zip.

`Porpoise-5.5.zip` SHA-256: `ba99c6efeb410862c98984754df67a21326637354476d418dff96a72d5cf9a0b`  
`Porpoise-5.5-Installer.elf` SHA-256: `c549051b8eb8a253f4ad97008ae792c0ddd54cda74bad4524d5cfa9c74d783ed`
