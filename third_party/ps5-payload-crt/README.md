# The payloads' startup code

`crt/` of the PS5 payload SDK (https://github.com/ps5-payload-dev/sdk), commit
`dfcd88c` (17 December 2026), unchanged. GPL-3.0-or-later (each file's header).

Porpoise's payloads (the installer, the notification relay, the PS3 Eye helper
and the home launcher) start with this code. It looks up the console's firmware
in a table and gives up on one it doesn't know. The SDK Porpoise builds with
(0.45) ends at 13.60, so on 14.00 and later none of them started; this one goes
to 14.42. `tools/payload-crt.sh` builds it; a newer firmware needs only
`kernel.c` from the SDK's own repository.
