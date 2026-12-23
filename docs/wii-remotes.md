# Real Wii Remotes

Porpoise plays Wii games with original Wii Remotes through a **Mayflash DolphinBar**. The DualSense still opens Porpoise's menu (Options + touch pad).

This has been tested on a few setups so far, not many. If it doesn't work on yours, send your logs (see the end of this page).

## What you need

- A Mayflash DolphinBar (W010)
- Wii Remotes or Wii Remote Plus, up to four
- Nunchuk, Classic Controller and MotionPlus work too

## Set it up

1. Set the DolphinBar to **mode 4** (press its mode button until the fourth light is on).
2. Plug it into a USB port on the PS5.
3. Pair each Wii Remote with the bar: press the bar's sync button, then press **1 + 2** on the Remote. Its light stops blinking when it's paired. Next time, any button on the Remote reconnects it.
4. In Porpoise, open **Settings → Controllers & Accessories**. You should see **Mayflash DolphinBar** and your Remotes. This option only shows up while the bar is plugged in.
5. Set **Wii Remotes in games** to **Real Wii Remotes (DolphinBar)**.
6. Start a Wii game.

You can also pick **Wii Remote** in the **Controller Hub** instead of step 5 (from 5.0.1). In 5.0 that tile says "available in a future update". That's a bug: use step 5.

From 5.1, the **Wii Remote** page in the Controller Hub walks you through all of this and shows each step going green: the bar found on mode 4, your Remotes connected, and the two sensor dots when a Remote points at the bar. If the bar is plugged in on another mode, it tells you.

Put the DolphinBar above or below your TV, like a Wii sensor bar, for the pointer.

## If it doesn't work

Open **Settings → Controllers & Accessories → Controller Test & Diagnostics** and select the DolphinBar. It says what's wrong:

| What it says | What to do |
|---|---|
| DolphinBar not found | Check it's on mode 4, try another USB port, plug it in again. |
| Access refused | The PS5 didn't let Porpoise open the bar. Restart the console, load your jailbreak again, then open Porpoise. Send your logs. |
| No Wii Remote connected | Press a button on the Remote, or pair it again (the bar's sync button, then 1 + 2). |
| The Remote doesn't answer | Change the Remote's batteries and pair it again. |
| Attachment not recognized | Plug the Nunchuk or Classic Controller in again, then press Triangle. |

The live test shows the Remote's buttons, motion and pointer without starting a game.

## Send your logs

Right after it goes wrong: **Settings → About → Report a Bug** saves Porpoise's logs. From 5.1, **Square** on the Wii Remote page does the same and adds every USB device the PS5 shows Porpoise. Send them on the [RIPALDA Discord](https://discord.gg/GgDE5Vynyu) with:

- your firmware and jailbreak (etaHEN, kstuff, Lapy, Y2JB…)
- what the DolphinBar's page in Controller Test & Diagnostics says
- the game you tried
