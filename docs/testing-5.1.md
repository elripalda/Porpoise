# Porpoise 5.1 test build

A test build on top of 5.0.1. The Dolphin core is still 5.0's; only Porpoise itself changed. Everything from the 5.0.1 test build is in here too.

## What's new, and how to check it

### Wii Remote setup, step by step
**Now:** with real Wii Remotes picked, the Wii Remote page walks through three steps, each showing what Porpoise sees right now: the DolphinBar (found, on the wrong mode, or refused by the PS5), the four Remote slots with attachment and battery, and the Remote's camera with the two sensor dots. Square saves a report with every USB device the PS5 shows Porpoise.
**Check:** open the page with the DolphinBar unplugged, then plug it in on mode 1 or 2, then switch it to mode 4, then sync a Remote and point it at the bar. Each step should go green in turn.

### Crash catcher
**Now:** when Porpoise closed on a crash, the next start asks to save a report right away, before anything else is overwritten. Nothing is sent anywhere. Reports now include the controllers' log, and the one from the run before.
**Check:** after a crash, open Porpoise again: the dialog shows once. Save Report, then look in the report folder for controllers.log.

### USB Bluetooth adapter on by default again
**Now:** Porpoise uses a USB Bluetooth adapter for the Switch 2's controllers, but leaves one alone when another app (OmniPad, Ghostcontrol) had it before Porpoise started. That adapter shows "In use by another app" in Controllers & Accessories. Unplugging it and plugging it back in hands it to Porpoise.
**Check:** with OmniPad or Ghostcontrol running a controller on a dongle, open Porpoise: that controller stays connected. Without them, the Switch 2 GameCube controller pairs over Bluetooth like before.

### Switch Pro Controllers and Joy-Con 2
**Now:** these play as player 1's GameCube controller, beside the DualSense:
- Switch Pro Controller by USB cable
- 8BitDo USB Wireless Adapter 2 set to Switch, with whatever controller is paired to it
- Switch 2 Pro Controller by USB cable, or over the USB Bluetooth adapter
- Joy-Con 2 over the USB Bluetooth adapter: one held sideways, or a left and a right together as one controller (press SYNC on one, then the other)

ZL and ZR are the L and R triggers, L and R are Z, the rest are where they look like they'd be. HOME opens Porpoise's menu.
**Check:** plug one in, check Settings → Controllers & Accessories shows it by name, open its live test, then play a GameCube game. Rumble should work on the Switch Pro Controller.

### Phone as a Wii Remote
**Now:** Settings → Controls → Phone as Wii Remote. Turn it on and the code shows right there, on every theme. Scan it with a phone on the same Wi-Fi.
- The phone is a Wii Remote that fills its screen (white or black). No zooming on double tap.
- **Set Up** takes five taps: aim the phone at the middle and each edge of the TV, tapping the button on the phone each time. It learns the TV's size and which way is which, however the phone is held.
- **Tilt** points with the phone, smoothed. The red button re-centers. A shake shakes the Remote. **Touch** points with a finger instead.
- The buttons are the Remote's in Wii games (with Wii Remotes set to DualSense). In Porpoise's menus A selects, B goes back, the D-pad moves, and while Tilt is on the phone moves the menu pointer and A clicks.
- Up to four phones, players 1 to 4 in the order they connect. The Remote's lights show which player. A phone icon shows in the top-right corner of Porpoise for each one.
- **?** on the Remote opens the guide. **Trust Porpoise** in it installs Porpoise's certificate on the phone, so the "not private" warning stops for good.
**Check:** calibration on iPhone and Android, pointing up/down/left/right, buttons in the Revolution menu and in a Wii game, two phones at once, the trust steps.

### Speed
**Now:** Porpoise's frame pacing idles the processor in its last moment of waiting instead of spinning flat out, and Wii games no longer write a line to the log for every file and system call by default (that was on for everyone with Debug Logs). An empty file named `verbose-logs` in `/data/porpoise` turns those lines back on for a report.
**Check:** Wii games that ran close to full speed, and the Wii Menu.

## Not in this build

- **FSR 3:** it's built around games that hand over motion vectors, which GameCube and Wii games don't. Porpoise's frame generation stays on Lossless Scaling and its own.
- **Dolphin 2612:** not out yet.

## Sending results

Settings → About → Report a Bug (or Square on the Wii Remote page), then send the report with the game's name, your firmware and your jailbreak. Logs help more than anything.

## Phone as Wii Remote (5.1 Beta 1)

- Settings > Controls > Phone as Wii Remote, or Phone in the Controller Hub. Connect Your Phone shows the code and closes once a phone is on. Up to four phones.
- The phone's Remote: A, B, the D-pad, 1, 2, -, + and HOME; the red button re-centers the pointer. Along the bottom: pointing, touch pad, sideways, light or dark, settings, guide.
- Settings on the phone: Set Up Pointing (five taps), Sensitivity, Smoothing, TV Size and Distance.
- The phone's own motion goes to the game as the Remote's, so tilting steers and swinging swings.
- Sideways: turn the phone on its side (or tap the sideways button on a phone that doesn't turn its screen). A game set to the sideways Remote turns the phone's layout by itself.
