# M5Stack M5AtomS3R with AtomPoE (W5500) Universal Tally & Cue Firmware

Adapted and expanded from the M5StickC/StickC-Plus Tally Arbiter listener firmware to run natively on the **M5Stack M5AtomS3R** attached to the **AtomPoE Base (W5500)**.

---

## 🌟 Key Adaptations & Architecture

### 1. MycilaESPConnect Network & LwIP-Safe PoE Precedence
* **Wired Ethernet Priority:** Uses `MycilaESPConnect` (`-D ESPCONNECT_ETH_SUPPORT`) with explicit W5500 SPI initialization for IEEE 802.3af PoE Ethernet.
* **7-Second Boot Grace Window:** Waits up to 7 seconds on boot for W5500 DHCP before engaging Wi-Fi fallback, avoiding unnecessary STA/Portal `State 2 -> 3 -> 9` churn and busy-network Core 0 IGMP panics (`igmp_lookup_group`).
* **LwIP-Safe Precedence (`WIFI_OFF`):** Once Ethernet holds an IP, `ETH.setDefault()` keeps Socket.IO, vMix TCP, and HTTP routing on W5500 while `espConnect.end()` + `WiFi.mode(WIFI_OFF)` (never raw `esp_wifi_stop()`) power down Wi-Fi unless *Keep Wi-Fi Connected alongside PoE Ethernet* is enabled.
* **Dedicated Web Sub-Pages (`/wifi`, `/rtpmidi`, `/manual`):**
  * `/`: Main dashboard & non-resetting `/save` configuration (`AsyncWebServer` on port `80`).
  * `/wifi`: Interactive 2.4 GHz AP scanner (`/api/wifi/scan`), credential management, and dual-radio toggle. On PoE, scanning temporarily switches to `WIFI_STA` and restores `WIFI_OFF` automatically.
  * `/rtpmidi`: Bonjour (`_apple-midi._udp`) peer discovery (`/api/rtpmidi/discover`), AppleMIDI session invitations (`/api/rtpmidi/invite`), and separate Mode vs. MTC receiver ports.

### 2. Double-Buffered Display & IMU Orientation
* **Screen:** 0.85" 128×128 pixel Color LCD (GC9107 driver).
* **Buffer Memory Calculation:**
  $$\text{Memory} = 128 \times 128 \times 2\text{ bytes (RGB565)} = 32{,}768\text{ bytes } (\approx 32\text{ KB})$$
* **Zero-Flicker Sprite:** An `M5Canvas canvas(&M5.Display)` sprite renders each frame off-screen and flushes atomically over SPI DMA (`canvas.pushSprite(0, 0)`), falling back cleanly to direct drawing if allocation fails.
* **6-Axis IMU Auto-Rotation:** Calibrated specifically for M5AtomS3R (`currentRotation = 2` upright with Grove/PoE ports at the bottom; `0` inverted 180°), debounced at 200 ms.

### 3. Hardware Pinout (AtomS3R + AtomPoE W5500 & Grove I2C)

| Function | Signal | AtomS3R GPIO | Notes |
| :--- | :--- | :--- | :--- |
| **SPI CLK** | SCK | **GPIO 5** | W5500 SPI Clock |
| **Chip Select** | CS | **GPIO 6** | W5500 Active Low Chip Select |
| **SPI MISO** | MISO | **GPIO 7** | W5500 Master In Slave Out |
| **SPI MOSI** | MOSI | **GPIO 8** | W5500 Master Out Slave In |
| **Reset / IRQ** | RST / IRQ | `-1` / `-1` | Polling mode (`ETH_PHY_IRQ = -1`) |
| **Grove I2C SDA** | SDA | **GPIO 2** | AtomENV (SHT30/SHT40 + BMP280/QMP6988) |
| **Grove I2C SCL** | SCL | **GPIO 1** | Accessed exclusively from Core 1 `loop()` (`#include <Wire.h>`) |
| **Power** | 5V / 3.3V | VCC / GND | Powered via PoE 48V-to-5V stepdown |

### 4. Dual-Core Task Isolation & Non-Resetting `/save`
* **Core 0 (`socketTask`):** Owns all `SocketIOclient` (`socket.*`) and `vMix` TCP (`vmixClient`, port `8099`) operations, synchronizing shared tally state via `taStateMutex`.
* **Core 1 (`loop()`):** Handles `M5.BtnA`, IMU polling, Grove I2C `readAtomEnvSensor()`, UDP packet receivers (8-packet burst draining), AppleMIDI sessions, and LCD rendering.
* **Non-Resetting `/save`:** `POST /save` flushes the HTTP `200` response immediately and sets `needApplySavedConfig = true`, deferring IP/mDNS/AppleMIDI/socket reconfiguration by 150 ms onto Core 1 so the PoE link never drops mid-save.

### 5. PoE Thermal Optimization (Eco Profile)
* **80 MHz CPU Clock Tuning:** Defaults to `80 MHz` (`Eco`), cutting CPU dynamic power while keeping the `80 MHz` APB bus at full speed for W5500 SPI.
* **Dynamic FreeRTOS `waiti` Yield:** Yields 2 ms when idle (1 ms during animations/tickers) so the idle task halts the pipeline between packets.
* **Intelligent Auto-Dimming:** Dims the backlight to 10% (`brightness = 25`) after 60s idle in Standby/Off and wakes instantaneously on any live cue (`Program`, `Preview`, active `Presenter_P2P` green cue, `vMix`, `Promptside`/`ETC`/`MSC`/`OSC`) or button press.

### 6. Button & Interaction (`M5.BtnA`)
* **Single Click:** Mode-aware cue/toggle/ACK (or Diagnostics screen switch in vMix action `0`).
* **Double Click:** Toggle between **Screen 0 (Tally Screen)** and **Screen 1 (Diagnostics & Telemetry)**.
* **Hold (>1.5s):** Cycle display brightness (`15% -> 35% -> 65% -> 100%`).
* **Emergency Long Press (>7s):** Clear NVS preferences and reboot.

---

## 🚀 Building & Flashing

### Option A: PlatformIO (Recommended)
1. Install [PlatformIO IDE](https://platformio.org/) in VSCode.
2. Use the provided `platformio.ini` (pinning `m5stack/M5GFX @ 0.2.24` and `m5stack/M5Unified @ 0.2.2` to avoid upstream `M5GFX 0.2.36` `result.hpp` packaging issues).
3. Connect M5AtomS3R via USB-C and run `pio run -t upload` with Serial Monitor at `115200` baud.

### Option B: Arduino IDE (v2.x)
1. Install **esp32** board package by Espressif (**v3.0.0+** for native `ETH_PHY_W5500`).
2. Install required libraries:
   * `M5Unified` & `M5GFX` (`0.2.2` / `0.2.24`)
   * `MycilaESPConnect`
   * `ESPAsyncWebServer` & `AsyncTCP` (Mathieu Carbou / ESP32Async forks)
   * `WebSockets` (Markus Sattler)
   * `Arduino_JSON` (note: firmware includes `<Wire.h>` at the top for AtomENV / M5Unified compatibility)
3. Select **Tools**: Board `ESP32S3 Dev Module` or `M5Stack AtomS3R`, PSRAM `OPI PSRAM`, Flash Size `8MB (64Mb)`, Partition `8MB with spiffs`, USB CDC On Boot `Enabled`.

---

## 🛠️ Key Runtime Fixes Included
1. **Busy-Network Core 0 Crash (`igmp_lookup_group` / `0xbaad5678`):** Solved via 7s W5500 boot grace window, `espConnect.end()`, `ArduinoOTA.setMdnsEnabled(false)`, deferred mDNS startup, and `taStateMutex` Core 0/1 isolation.
2. **Tally Arbiter Socket.IO & Save Network Drops:** Avoids raw `esp_wifi_stop()`/`esp_wifi_start()`, preserves unchanged DHCP leases in `applyNetworkIPConfig()`, and defers `POST /save` reinitialization onto Core 1.
3. **vMix Non-Blocking TCP:** `vmixClient` runs inside Core 0 `socketTask` with 1500 ms connect timeout and `setNoDelay(true)`.

---

## 🎛️ 15 Operating Modes & Cue Routing

| Operating Mode | Network Protocol / Port | Screen Button Action | Display Behavior |
| :--- | :--- | :--- | :--- |
| **`TP`** | Tally Arbiter (Socket.IO) | Toggles Program return cue (`0x32`) | Program Red, Preview Green (`>>> PRESENTER CUE! <<<`), Aux Amber, scrolling TA chat |
| **`Presenter`** | Tally Arbiter (Socket.IO) | Toggles Preview return cue (`0x31`) | Program Red, Preview Green, Aux Amber, scrolling TA chat below channel name |
| **`TP_P2P`** | Standalone P2P (UDP `8910`) | Toggles Program (`0x32`) to Presenter | Red Program / Green Preview + `>>> PRESENTER CUE! <<<` when cued |
| **`Presenter_P2P`** | Standalone P2P (UDP `8910`) | Toggles Green Preview (`0x31`) locally & to TP | Immediately lights **GREEN (`PREVIEW`)** on click; Red (`PROGRAM`) overrides if TP is live |
| **`vMix`** | vMix TCP API (`8099`) | Screen switch, `PreviewInput`, or `ActiveInput` | `SUBSCRIBE TALLY` Program Red (`1`), Preview Green (`2`), Standby (`0`) |
| **`SACN`** | ANSI E1.31 DMX (UDP `5568`) + Art-Net Discovery | Toggles Screen 0 / Screen 1 Diagnostics | Universe multicast `239.255.Hi.Lo`; Art-Net `ArtPoll` + E1.31 discovery (`239.255.250.214`); 6 DMX colors (`Red > Green > Yellow > Blue > Purple > Orange`) |
| **`TSL_31`** | TSL 3.1 UMD (UDP/TCP `8910`) | Screen / return | Centered source name & tally state |
| **`TSL_50`** | TSL 5.0 Binary (UDP/TCP `8900`) | Screen / return | Filtered by Screen & Index with centered name |
| **`OSC_CueLight`** | RSMCK iOS OSC (UDP `53000`) | Sends `/cuelight/state/[station]/ack` | Flashing Red Standby ACK, Solid Red, Green GO, top banner |
| **`Promptside`** | Promptside OSC (UDP `8000`) | Sends `/promptside/channel/[ch]/ack 1` | Flashing Red Standby ACK, Solid Red, Green GO, scrolling cue note |
| **`MSC_RTP_MIDI`** | MSC RP-002 over rtpMIDI (`5004`) | Configured MIDI return over `rtpMidiDataUdp` | GO (Green), STOP (Red), STANDBY+ (Flash Red), cue number |
| **`RTP_MIDI`** | AppleMIDI / rtpMIDI (`5004`) | Configured Note/CC/PC return packet | 6-color priority (`Red > Flash Red > Green > Yellow > Blue > White`) |
| **`OSC`** | Open Sound Control (`8000`) | Toggles return trigger | 6 tally colors + scrolling custom message ticker |
| **`ETC_CueSystem`** | ETC CueSystem (UDP `4000`) | Sends `CS,<ch>,ACK\n` | Flashing Red Standby -> Solid Red `[ACK]`, Green GO! |
| **`NMOS_IS07`** | AMWA NMOS IS-07 / ST 2110 (`8235`) | Toggles Live On-Air state | Red (`ON-AIR`), Green (`PREVIEW`), Amber (`AUX`) |

---

## 🎵 Dual AppleMIDI Receivers & Global MTC (`/rtpmidi`)

The firmware runs two completely independent RFC 6295 AppleMIDI receivers so SMPTE MTC timecode never collides with Tally, OSC, Promptside, or MSC traffic:

1. **Mode Receiver (`rtpMidiCtrlUdp` / `rtpMidiDataUdp`, default UDP `5004` / `5005`):** Handles 6-color `RTP_MIDI` tallies, `MSC_RTP_MIDI` cues, and outgoing MIDI button return feedback wrapped in RFC 6295 RTP-MIDI packets.
2. **Separate Global MTC Receiver (`mtcCtrlUdp` / `mtcDataUdp`, default UDP `5006` / `5007`):** Decodes Quarter-Frame (`0xF1`) and Full-Frame SysEx (`0xF0 0x7F ... 0xF7`) SMPTE timecode at 24/25/29.97DF/30 fps across all 15 operating modes whenever **MTC Reader** is enabled (auto-enabled on MTC invite).
3. Both receivers register separate `_apple-midi._udp` Bonjour sessions, resolve both **rtpMIDI channel/session names (`instance_name`)** and missing IPv4 A-records via non-blocking two-pass Core 1 `mdns_query_ptr` + `MDNS.queryHost`, enforce true Control+Data lock with automatic Data `IN` retries, `RS` Receiver Feedback, deferred SPI rendering (keeping 100–120 Hz Quarter-Frame bursts drop-free), and live RX packet/Ctrl+Data lock telemetry via `/api/rtpmidi/stats`.

---

## 🌐 Network IP Configuration (DHCP vs. Static IP) & Zero-Conf P2P

* **DHCP & Static IP (`NVS Preferences`):** Supports manual Static IP, Subnet Mask, Default Gateway, and Primary DNS applied to both W5500 Ethernet (`ETH.config(...)`) and Wi-Fi STA. Unchanged DHCP leases are preserved across saves.
* **Zero-Conf P2P (`_cuelx-tally._udp` on UDP `8910`):** Advertises `role`, `mode`, `group`, and `name` TXT records for 1-click subnet pairing and isolated multi-pair Pairing Groups (e.g. `Studio-1`, `Studio-2`) with 250 ms heartbeat disconnect detection.



