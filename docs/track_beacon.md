# Track beacon

Companion radio firmware that also records your route and posts your position to a private channel at regular intervals,
as ordinary channel messages. Only the device being tracked needs it: anyone with the channel can follow on stock
firmware. Build target: `MeshTracker_X1_track_beacon_ble`.

> Not a safety device. Coverage depends on repeaters and terrain, so carry a PLB.

## Set up
1. Flash, and choose your radio preset in the app (this build defaults to New Zealand Narrow).
2. Change the Bluetooth PIN: `set pin <6 digits>`, then `reboot`. The default is 123456, and anyone paired can read your route.
3. In the app, add a private channel with a random key on both devices, and mute its notifications.
4. On the tracker: `trk channel <channel name>`.

Commands go in the local CLI screen of an app that has one (MeshTrax and MeshCore Open do), or use the page in
`tools/track_beacon/`. They are refused over the mesh.

## Use
**Press the button four times** to start or stop. Rising tune: started. Falling tune: stopped. Rising, then two low notes:
recording, but there is no usable channel so nothing is sent. The LED blinks magenta while recording with no app connected.

| Command | |
|---|---|
| `trk` | status |
| `trk start` / `trk start quiet` / `trk stop` | `quiet` records without sending |
| `trk send` / `trk send <minutes>` | send up to 20 earlier positions, spread over this recording or its last minutes. Does not turn on live sending |
| `trk channel <name>` | where positions go |
| `trk every <60-3600>` | seconds between positions (300) |
| `trk dist <5-500>` | metres between recorded points (15) |
| `trk clear yes` | erase the recorded route |

## Messages
```
m:-41.11700,175.23765|track|
```
The message timestamp is the time of the GPS fix, also for positions sent later. MeshCore Open shows one pin per sender
with a trail behind it. MeshTrax shows each as a location. Other apps show at least the text. Stopping posts
`Tracking stopped`.

## Privacy
* Nothing is sent unless the chosen channel exists and is private. Public and `#hashtag` channels are refused, and this is
  checked again for every message.
* Channels are chosen by name, so you can change the key in the app before a trip and carry on.
* Starting turns off location in your adverts, which are public.
* Anyone with the channel key can read every position sent with it. People nearby can tell that a radio is transmitting.

## Recording
A point every 15m, or every 5 minutes when still. The log holds 24,576 points (about 370km), oldest dropped first. It
resumes after a crash or flat battery, losing at most 12 points or 2 minutes. The page in `tools/track_beacon/` shows the
route and exports GPX. Serve that folder over https and open it in Chrome or Edge, or in Bluefy on an iPhone.

## Development
`test/test_track_beacon/run.sh` simulates hikes on a PC. `tools/track_beacon/build.sh` runs that and builds the firmware.

This branch is a small patch on top of a MeshCore `companion-v*` release, and keeps itself up to date:

* Every day, `track-beacon-update.yml` looks for a new release. It rebases on it, tests, builds, then pushes the branch and
  a `track-beacon-v*` tag. If any step fails, the branch stays as it was and an issue is opened.
* `track-beacon-build.yml` publishes the firmware for each such tag as a pre-release. It has not run on a device at that point.
* To publish your own changes, push a tag like `track-beacon-v1.19.0-2`.

Because the branch is rebased, update a clone with `git pull --rebase`. Always base it on a release tag, not on `main`.
