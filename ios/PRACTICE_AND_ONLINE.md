# TH08 iOS practice and online play

The title screen's **PRAC** button opens a draggable in-game panel for an entire stage or
one of the regular spell cards. Select a team, stage, difficulty, and starting
resources. A spell sets its original difficulty and uses the original life and
bomb rules. Pause a custom run and tap **PRAC → Retry** to restart with the same
settings. Custom runs don't write progress or export replays. The original
stage and spell practice menus are unchanged.

The practice configuration follows the TH08 parameters in thprac (MIT,
copyright 2022 Ack) and the source-level design used by the TH06 port. This
implementation uses TH08's native stage setup, not the Windows injection
framework. It does not include Last Words, mid-stage or boss-phase warps, or
custom replay metadata.

**NET** opens the TH07-style settings. Use **LAN** to discover rooms,
**Direct** to type a host address (including on the same Wi-Fi), **Relay** with
a compatible relay endpoint and shared room code, or **Nearby** for nearby
devices. After the second player joins, the host taps **Start Online Game**.
Both players must run the same build. Player 2 has a cool blue tint on both screens.
During a short interruption, gameplay waits for the missing inputs instead of
running two divergent simulations. Return to the same running app within roughly
30 seconds to try to resume; choosing Leave, force-quitting or iOS terminating
the process ends the match. For **Nearby**, enable Wi-Fi and Bluetooth; an
Internet connection isn't required, but a Bluetooth-only link isn't guaranteed.
In a stalled match, save the
`Documents/startup.log` from each device and note which transport was used.
