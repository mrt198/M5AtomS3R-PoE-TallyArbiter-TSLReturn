# M5Stack AtomS3R + AtomPoE Universal Tally & Stage Cue Controller

A multi-protocol broadcast tally light, theatrical stage cue outstation, and SMPTE timecode display firmware for the **M5Stack M5AtomS3R** paired with the **AtomPoE (W5500 SPI Ethernet)** base — bundled with an interactive React/Vite companion simulator, live web portal preview, user manual, and PlatformIO/Arduino IDE troubleshooting suite.

---

## Key Capabilities & Recent Improvements

- **15 Operating Modes:** Supports Tally Arbiter (`TP`, `Presenter`), standalone zero-server P2P (`TP_P2P`, `Presenter_P2P`), `vMix` (TCP API port `8099`), `SACN` (ANSI E1.31 DMX-over-IP UDP `5568`), `TSL_31` (UDP/TCP), `TSL_50` (UDP/TCP), `Promptside` (UDP `8000`), `OSC_CueLight` (RSMCK iOS protocol UDP `53000`), `OSC` (with scrolling text ticker), `MSC_RTP_MIDI` (RP-002), `RTP_MIDI` (AppleMIDI 6-color priority), `ETC_CueSystem` (UDP `4000`), and `NMOS_IS07` (SMPTE ST 2110).
- **sACN (E1.31 DMX) Receiver & Console Discovery (`SACN` Mode):** Joins universe multicast `239.255.<Hi>.<Lo>` on UDP `5568` (also accepts unicast), validates E1.31 headers & DMX Start Code `0x00`, and maps configurable DMX channels (`1–512`, adjustable threshold `1–255`) with priority **Red > Green > Yellow > Blue > Purple > Orange**. Built-in **Art-Net `ArtPoll` (UDP `6454`) + ANSI E1.31 Universe Discovery (`239.255.250.214:5568`)** scans the LAN via `/api/sacn/discover` to detect console IPs, names, Art-Net Port-Addresses (`PA+1` → sACN Universe), and sACN multicast groups for 1-click subscription (`/api/sacn/select`).
- **Tally Arbiter Web Client Chat (`TP` / `Presenter`):** Advertises `supportsChat: true`, parses Socket.IO `messaging` payloads cleanly (preserving commas/quotes), wakes the dimmed display on arrival, and renders the message directly below the channel name (horizontally scrolling when wider than the 128×128 screen), with a Clear option on the web dashboard.
- **Standalone P2P Preview & Priority (`TP_P2P` / `Presenter_P2P`):**
  - Pressing the screen button in **`Presenter_P2P` (Presenter No TA)** mode immediately turns the screen **Green (`PREVIEW`)** while transmitting TSL `0x31` to the paired **`TP_P2P`** unit (matching Tally Arbiter behavior). An incoming `REDTALLY` Program signal from the TP unit takes priority over local Preview and persists across 2-second TP heartbeats.
  - **`TP_P2P`** switches to Green (`PREVIEW`) and displays `>>> PRESENTER CUE! <<<` when cued by the Presenter, and toggles Red (`PROGRAM`) on click.
  - Built-in 250 ms heartbeat monitoring with automatic peer-loss warning (`>>> PEER LOST - SEARCHING <<<`) and mDNS/DNS-SD discovery on `_cuelx-tally._udp` (port `8910`) with Pairing Groups.
- **Dedicated Wi-Fi AP Scanner (`/wifi`) & PoE Precedence:**
  - Interactive 2.4 GHz network scanner (`GET /api/wifi/scan`), credential management (`/api/wifi/save`, `/api/wifi/forget`), and optional *Keep Wi-Fi Connected alongside PoE Ethernet* toggle.
  - On PoE Ethernet, Wi-Fi safely powers down via LwIP-safe `WiFi.mode(WIFI_OFF)` (never raw `esp_wifi_stop()`) to eliminate IP collisions and reduce heat; on-demand scans temporarily enter `WIFI_STA` and return cleanly to `WIFI_OFF` without interrupting W5500 Ethernet traffic.
- **Dual AppleMIDI Receivers & Bonjour Discovery (`/rtpmidi`):**
  - Independent RFC 6295 UDP control/data receivers prevent port collisions when reading SMPTE timecode globally alongside any other mode:
    - **Mode Receiver** (default UDP `5004`/`5005`): 6-color rtpMIDI tallies, MSC RP-002 cues, and RTP-MIDI button return packets.
    - **Separate Global MTC Receiver** (default UDP `5006`/`5007`): Always-on SMPTE MIDI Time Code (`HH:MM:SS:FF`) across all 15 modes (auto-enabled on MTC invite).
  - Uses non-blocking two-pass Core 1 `_apple-midi._udp` discovery (`mdns_query_ptr` + `MDNS.queryHost` A-record fallback for hosts omitting inline IPv4s such as Merging HAPI or Windows rtpMIDI) to display each peer's **rtpMIDI Channel / Session Name** (`instance_name`) alongside its workstation hostname, completes full 2-port Control+Data `IN`/`OK`/`BY`/`CK` handshakes with automatic Data `IN` retries and RFC 6295 `RS` Receiver Feedback, defers SPI canvas updates outside the UDP drain loop for lossless Quarter-Frame/SysEx decoding, and exposes live lock/RX diagnostics on `/rtpmidi` (`/api/rtpmidi/stats`).
- **vMix Live Production Tally (`vMix` Mode):** Direct TCP `SUBSCRIBE TALLY` connection to vMix on port `8099` with configurable Input number, optional Preview/Cut button action, and Core 0 isolation so offline timeouts never block Core 1 UI rendering.
- **Dual-Core FreeRTOS Stability & Non-Resetting Web `/save`:**
  - 7-second W5500 DHCP boot grace window + `ETH.setDefault()` + `espConnect.setAutoRestart(false)` + `ArduinoOTA.setMdnsEnabled(false)` eliminates busy-network IGMP/LwIP Core 0 crashes.
  - All `SocketIOclient` and vMix TCP loops run pinned on Core 0 under `taStateMutex`, while LCD rendering and Grove I2C reads run on Core 1.
  - `POST /save` flushes its HTTP `200` response first and defers IP/mDNS/AppleMIDI/socket reconfiguration by 150 ms onto Core 1 `loop()` (`needApplySavedConfig`), preventing network drops when saving settings.
- **PoE Thermal Reduction & Hardware Adaptation:**
  - Defaults to `80 MHz` Eco CPU frequency (preserving full `80 MHz` APB bus clock for W5500 SPI), powers off unused radios, uses dynamic 1–2 ms `vTaskDelay` FreeRTOS yields (`waiti`), and dims the LCD backlight to 10% after 60s idle in Standby (auto-waking immediately on live cues).
  - Double-buffered `128×128` `M5Canvas` sprite (32 KB RGB565), Grove `Wire.begin(2, 1)` **AtomENV** temperature/humidity/pressure telemetry + JSON API (`/api/env`), and 6-axis IMU auto-rotation calibrated for M5AtomS3R (`currentRotation = 2` upright / `0` inverted).

---

## Operating Modes Summary

| Mode Key | Protocol / Transport | Button Single Click | Display Behavior |
| :--- | :--- | :--- | :--- |
| `TP` | Tally Arbiter (Socket.IO) | Sends Red Program (`0x32`) | Program Red, Preview Green (`>>> PRESENTER CUE! <<<`), Aux Amber |
| `Presenter` | Tally Arbiter (Socket.IO) | Sends Green Preview (`0x31`) | Program Red, Preview Green, Aux Amber |
| `TP_P2P` | Standalone P2P (UDP `8910`) | Toggles Program (`0x32`) to Presenter | Red Program / Green Preview on Presenter cue |
| `Presenter_P2P` | Standalone P2P (UDP `8910`) | Toggles Green Preview (`0x31`) locally & to TP | Green Preview on click; Red Program overrides if TP is live |
| `vMix` | vMix TCP API (`8099`) | Screen toggle, `PreviewInput`, or `ActiveInput` | Red Program (`1`), Green Preview (`2`), Standby (`0`) |
| `TSL_31` | TSL 3.1 (UDP/TCP `8910`) | Screen toggle / return | Centered UMD camera/source name + tally color |
| `TSL_50` | TSL 5.0 Binary (UDP/TCP `8900`) | Screen toggle / return | Filtered by Screen & Index with centered name |
| `OSC_CueLight` | RSMCK iOS OSC (UDP `53000`) | Sends `/cuelight/state/[station]/ack` | Flashing Red Standby ACK, Solid Red, Green GO, Banner |
| `Promptside` | Promptside OSC (UDP `8000`) | Sends `/promptside/channel/[ch]/ack 1` | Flashing Red Standby ACK, Solid Red, Green GO, scrolling cue note |
| `MSC_RTP_MIDI` | MSC RP-002 over rtpMIDI (`5004`) | Configured MIDI return packet | GO (Green), STOP (Red), STANDBY+ (Flash Red), cue number |
| `RTP_MIDI` | AppleMIDI (`5004`) | Configured Note/CC/PC return | 6-color priority (`Red > Flash Red > Green > Yellow > Blue > White`) |
| `OSC` | Open Sound Control (`8000`) | Toggles configured return | 6 tally colors + scrolling custom message ticker |
| `ETC_CueSystem` | ETC CueSystem (UDP `4000`) | Sends `CS,<ch>,ACK\n` | Flashing Red Standby -> Solid Red ACK, Green GO |
| `NMOS_IS07` | AMWA NMOS IS-07 / ST 2110 (`8235`) | Toggles On-Air state | Red On-Air, Green Preview, Orange Aux |
| `SACN` | ANSI E1.31 DMX (UDP `5568`) | Toggles Diag screen | 6 DMX colors (`Red > Green > Yellow > Blue > Purple > Orange`) |

---

## Companion Web Application (React + Vite)

This repository includes an interactive browser-based companion suite alongside the C++ firmware (`src/firmware/m5atoms3r_atompoe_tally_tsl.cpp`):

- **Interactive AtomS3R Simulator:** Test all 15 operating modes, Screen 0/Screen 1 diagnostics, button gestures (single click, double click, hold), 6-axis IMU orientation, TSL packet inspector, Tally Arbiter scrolling chat, MTC timecode, and AtomENV telemetry.
- **Web Portal Preview:** Interactive simulation of the onboard `AsyncWebServer` UI (`Dashboard /`, `Wi-Fi Config /wifi`, and `rtpMIDI & MTC /rtpmidi`).
- **Firmware Source, User Manual & Arduino Troubleshooting:** Complete copy/download access to the firmware source, `platformio.ini`, protocol manual, and build/runtime fix notes.

### Running Locally

```bash
npm install
npm run dev       # Starts Vite dev server on http://localhost:3000
npm run lint      # Runs TypeScript type-checking (tsc --noEmit)
npm run build     # Builds production bundle to dist/
```

For full firmware pinouts, PlatformIO/Arduino IDE flashing instructions, and troubleshooting details, see [`src/firmware/README.md`](src/firmware/README.md).


