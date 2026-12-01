/**
 * @file m5atoms3r_atompoe_tally_tsl.cpp
 * @brief Tally Arbiter & TSL 3.1 Listener for M5Stack M5AtomS3R with AtomPoE (W5500)
 * 
 * Hardware:
 *   - M5Stack M5AtomS3R (ESP32-S3FN8, 8MB PSRAM, 128x128 GC9107 Color LCD)
 *   - M5Stack AtomPoE Base (W5500 SPI Ethernet with IEEE 802.3af PoE)
 * 
 * Features:
 *   - MycilaESPConnect network manager with full Ethernet (W5500 SPI) support
 *   - Automatic Ethernet link priority with Wi-Fi / Captive Portal fallback
 *   - Double-buffered LCD rendering using M5Canvas (32KB frame buffer) to eliminate flicker
 *   - Fallback to direct rendering if memory allocation ever fails
 *   - Tally Arbiter Socket.IO client (Program, Preview, Aux, Priority, Device assignment)
 *   - TSL 3.1 UDP protocol transmitter for tally return / cueing
 *   - Embedded AsyncWebServer on port 80 with Web UI and REST API for remote configuration
 *   - Single-button multi-action navigation (Single click, double click, hold)
 *   - Hardware brightness control via M5Unified
 *   - NTP local time synchronization with BST/GMT timezone support
 * 
 * Pinout (AtomS3R to AtomPoE W5500 SPI):
 *   - SCK:  GPIO 5
 *   - CS:   GPIO 6
 *   - MISO: GPIO 7
 *   - MOSI: GPIO 8
 *   - RST:  -1 (unconnected on AtomPoE)
 *   - IRQ:  -1 (unconnected on AtomPoE)
 */

#include <Arduino.h>
#include <M5Unified.h>

// Enable Ethernet support in MycilaESPConnect before include (or via build_flags)
#ifndef ESPCONNECT_ETH_SUPPORT
#define ESPCONNECT_ETH_SUPPORT
#endif

// W5500 SPI Pin Configuration for M5AtomS3R + AtomPoE
#ifndef ETH_PHY_SPI_SCK
#define ETH_PHY_SPI_SCK 5
#endif
#ifndef ETH_PHY_CS
#define ETH_PHY_CS 6
#endif
#ifndef ETH_PHY_SPI_MISO
#define ETH_PHY_SPI_MISO 7
#endif
#ifndef ETH_PHY_SPI_MOSI
#define ETH_PHY_SPI_MOSI 8
#endif
#ifndef ETH_PHY_TYPE
#define ETH_PHY_TYPE ETH_PHY_W5500
#endif
#ifndef ETH_PHY_ADDR
#define ETH_PHY_ADDR 1
#endif
#ifndef ETH_PHY_IRQ
#define ETH_PHY_IRQ -1
#endif
#ifndef ETH_PHY_RST
#define ETH_PHY_RST -1
#endif

#include <SPI.h>
#include <Wire.h>
#include <ETH.h>
#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>

// Compatibility typedef: Ensures AsyncWebServerRequestPtr is defined for MycilaESPConnect
#ifndef AsyncWebServerRequestPtr
typedef AsyncWebServerRequest* AsyncWebServerRequestPtr;
#endif

#include <MycilaESPConnect.h>
#include <WebSocketsClient.h>
#include <SocketIOclient.h>
#include <Arduino_JSON.h>
#include <Preferences.h>
#include <WiFiUdp.h>
#include <ESPmDNS.h>
#include <mdns.h>
#include <ArduinoOTA.h>
#include <time.h>
#include <esp_bt.h>
#include <esp_wifi.h>
#include <esp_timer.h>

// ==========================================
// TSL 3.1 Definitions & Protocol Settings
// ==========================================
#define DISPLAY_ADDRESS 0x00
#define REDTALLY        0x02
#define GREENTALLY      0x01
#define FULLBRIGHT      0x30

// Channel names for TSL 3.1 (must be 16 characters ASCII)
const String CH1Name = "R3 Pres         ";
const String CH2Name = "Mic 2 Live      ";
const String CH3Name = "Mic 3 Live      ";
const String CH4Name = "Mic 4 Live      ";

WiFiUDP udp;
const int udpPort = 8910;

volatile bool ch1state = false;
volatile bool ch2state = false;
volatile bool ch3state = false;
volatile bool ch4state = false;

// NTP & Timezone Setup (Requirement 1)
const char* ntpServer1 = "0.pool.ntp.org";
const char* ntpServer2 = "time.nist.gov";
String timezone_name = "Europe/London";                       // Timezone identifier
String posix_time_zone_info = "GMT0BST,M3.5.0/1,M10.5.0";     // POSIX TZ string
String custom_tz_posix = "";                                  // Custom POSIX string if requested
const char* daylightOffset_sec = "3600";

// Refresh interval for TSL keepalive (1 second)
const unsigned long REFRESH_INTERVAL = 1000;
unsigned long lastRefreshTime = 0;

// Device & Network Variables
String listenerDeviceName = "AtomS3R-Tally-";
String mdnsdotlocalurl    = "AtomS3R-CueLX";

// User Config Variables (saved in NVS Preferences)
char tallyarbiter_host[40]    = "192.168.1.105";
char tallyarbiter_port[6]     = "4455";
char tallyarbiter_TSLport[6]  = "8910";
bool LAST_MSG                 = false;

// Operating Modes:
// - "TP": Technical Producer with Tally Arbiter (button sends TSL Program)
// - "Presenter": Presenter with Tally Arbiter (button sends TSL Preview)
// - "Presenter_P2P": Presenter no Tally Arbiter (P2P direct to paired TP)
// - "TP_P2P": TP no Tally Arbiter (P2P direct to paired Presenter)
// - "ETC_CueSystem": ETC CueSystem Outstation (Theatrical Cue Light with Flashing Standby & Ack)
// - "NMOS_IS07": NMOS IS-07 Event & Tally with Program, Preview & Aux endpoints (DNS-SD or manual)
// - "RTP_MIDI": rtpMIDI / AppleMIDI Outstation (Red > Flash Red > Green > Yellow > Blue > White)
// - "OSC": Open Sound Control Outstation with scrolling text ticker support
// - "TSL_31": TSL 3.1 Listener (UDP or TCP, name displayed in centre)
// - "TSL_50": TSL 5.0 Listener (UDP or TCP, name displayed in centre)
// - "OSC_CueLight": OSC Cue Light for iOS (RSMCK protocol: standby_ack, standby, go, off, banner)
// - "Promptside": Promptside Theatrical Cue Light Outstation (promptside.co)
// - "MSC_RTP_MIDI": MIDI Show Control (MSC) over rtpMIDI (RP-002)
// - "vMix": vMix Live Production Switcher Tally (TCP API port 8099)
// - "SACN": sACN (E1.31 DMX) Receiver (Red, Green, Yellow, Blue, Purple, Orange)
String operatingMode    = "TP";           // Default mode
String pairingGroup     = "Studio-1";     // mDNS / DNS-SD pairing group
String pairedTargetIP   = "";             // Target IP of paired unit in P2P mode
String pairedTargetName = "";             // Target device name in P2P mode
bool presenterCueActive = false;          // Active on TP unit when Presenter cues

// ETC CueSystem Settings
String cuesystem_host           = "192.168.1.100"; // CueSystem Hub / Controller IP
int    cuesystem_port           = 4000;            // CueSystem UDP Port (default 4000)
int    cuesystem_channel        = 1;               // Cue Channel (1-32)
bool   cuesystem_standby_active = false;           // Standby active (flashing red until acknowledged)
bool   cuesystem_ack_active     = false;           // Performer acknowledged (solid red)

// NMOS IS-07 Event & Tally Settings (SMPTE ST 2110)
bool   nmos_auto_discover   = true;           // Discover NMOS registration server via DNS-SD (_nmos-registration._tcp)
String nmos_registry_host   = "192.168.1.50"; // NMOS IS-04 Registration Server
int    nmos_registry_port   = 8235;           // NMOS Registration Port (default 8235)
String nmos_source_id       = "urn:uuid:7c9e6679-7425-4094-8f92-d6c1b35b62b1";
String nmos_program_topic   = "tally/program"; // Program endpoint (Red)
String nmos_preview_topic   = "tally/preview"; // Preview endpoint (Green)
String nmos_aux_topic       = "tally/aux";     // Aux endpoint (Amber)
bool   nmos_program_active  = false;
bool   nmos_preview_active  = false;
bool   nmos_aux_active      = false;
bool   nmos_is_on_air       = false;

// rtpMIDI / AppleMIDI Configuration & State
int    rtpmidi_port         = 5004; // Standard RTP-MIDI UDP port (AppleMIDI session & data)
int    rtpmidi_channel      = 1;    // MIDI Channel: 1-16 (0 = Omni / all channels)
int    rtpmidi_trigger_type = 0;    // 0 = Note On/Off, 1 = Control Change (CC), 2 = Program Change (PC)
int    rtpmidi_num_red       = 60; // C4  (Priority 1 - Red)
int    rtpmidi_num_flash_red = 61; // C#4 (Priority 2 - Flashing Red)
int    rtpmidi_num_green     = 62; // D4  (Priority 3 - Green)
int    rtpmidi_num_yellow    = 63; // D#4 (Priority 4 - Yellow)
int    rtpmidi_num_blue      = 64; // E4  (Priority 5 - Blue)
int    rtpmidi_num_white     = 65; // F4  (Priority 6 - White)
bool   midi_active_red       = false;
bool   midi_active_flash_red = false;
bool   midi_active_green     = false;
bool   midi_active_yellow    = false;
bool   midi_active_blue      = false;
bool   midi_active_white     = false;
// rtpMIDI / AppleMIDI Session & Handshake State
String rtpmidi_session_name      = "";
bool   rtpmidi_mdns_enabled      = true;
String rtpmidi_peer_host         = "";
int    rtpmidi_peer_port         = 5004;
bool   rtpmidi_session_connected = false;
bool   rtpmidi_ctrl_connected    = false;
bool   rtpmidi_data_connected    = false;
String rtpmidi_last_sender       = "";
IPAddress rtpmidi_peer_ip        = IPAddress(0, 0, 0, 0);
uint16_t rtpmidi_peer_ctrl_port  = 5004;
uint16_t rtpmidi_peer_data_port  = 5005;
unsigned long rtpmidi_last_ck_ms = 0;
unsigned long rtpmidi_last_data_in_ms = 0;
uint8_t rtpmidi_data_in_retries  = 0;
uint32_t rtpmidi_local_ssrc      = 0;
uint16_t rtpmidi_last_seq        = 0;
bool   rtpmidi_rs_pending        = false;
unsigned long rtpmidi_last_rs_ms = 0;
uint8_t rtpmidi_running_status   = 0;
WiFiUDP rtpMidiCtrlUdp;
WiFiUDP rtpMidiDataUdp;
uint16_t activeRtpMidiBoundPort  = 0;

// OSC (Open Sound Control) Configuration & State
int    osc_port             = 8000;              // OSC UDP port
String osc_prefix           = "/cuelight";       // Address prefix (e.g. /cuelight/red)
String osc_custom_message   = "";                // Scrolling message text received via OSC
bool   osc_active_red       = false;
bool   osc_active_flash_red = false;
bool   osc_active_green     = false;
bool   osc_active_yellow    = false;
bool   osc_active_blue      = false;
bool   osc_active_white     = false;

// TSL 3.1 Dedicated Listener Mode
int    tsl31_port           = 8910;              // UDP / TCP port (default 8910)
String tsl31_transport      = "UDP";             // "UDP" or "TCP"
int    tsl31_address        = 0;                 // Address filter (0 = all / wildcard)
String tsl31_name           = "TSL 3.1 CUE";     // 16-char label displayed in centre of screen

// TSL 5.0 Dedicated Listener Mode
int    tsl50_port           = 8900;              // UDP / TCP port (default 8900)
String tsl50_transport      = "UDP";             // "UDP" or "TCP"
int    tsl50_screen         = 0;                 // Screen index
int    tsl50_index          = 0;                 // Display index filter (0 = all)
String tsl50_name           = "TSL 5.0 CUE";     // Label displayed in centre of screen

// OSC Cue Light for iOS (RSMCK protocol: rsmck.co.uk/blog/osc-cue-light-for-ios/)
int    osccue_port          = 53000;             // Standard OSC Cue Light UDP port
String osccue_station_id    = "SL";              // Station ID (e.g. "SL", "SR", "1", "FLYS")
String osccue_banner        = "CUE LIGHT";       // Persistent banner text
String osccue_message       = "";                // Cue message text
String osccue_state         = "off";             // "off", "standby", "standby_ack", "go"
bool   osccue_ack_done      = false;             // Has performer acknowledged standby_ack
IPAddress osccue_last_sender_ip = IPAddress(255, 255, 255, 255);
uint16_t osccue_last_sender_port = 53000;

// Promptside Theatrical Cue Light Outstation (Requirement 2: promptside.co/system/)
int    promptside_port          = 8000;            // Standard Promptside UDP OSC port (default 8000)
String promptside_channel       = "1";             // Outstation Channel or Wing ID (e.g. "1", "LX", "FLYS", "STAGE LEFT")
String promptside_wing_label    = "STAGE LEFT";    // Outstation Wing Name displayed at top of screen
String promptside_cue_text      = "";              // Incoming cue text or note
String promptside_state         = "off";           // "off", "standby_ack", "go"
bool   promptside_ack_done      = false;           // Operator acknowledged standby
IPAddress promptside_desk_ip    = IPAddress(255, 255, 255, 255);
uint16_t  promptside_desk_port  = 8000;

// MIDI Show Control (MSC) over rtpMIDI (Requirement 3: RP-002)
int    msc_rtpmidi_port         = 5004;            // Standard RTP-MIDI UDP Port
int    msc_device_id            = 0x7F;            // 0x7F = All-Call (127), or 0-111
int    msc_cmd_format           = 0x7F;            // 0x7F = All-types, 0x01 = Lighting, 0x10 = Sound, 0x20 = Rigging
String msc_target_cue           = "";              // Optional target cue filter (empty = any)
String msc_current_cue          = "";              // Last received cue number (e.g. "42", "12.5")
String msc_last_command         = "STOP";          // Last received command string
String msc_state                = "off";           // "off", "standby", "go"

// MTC (MIDI Time Code) Reader & Separate AppleMIDI Receiver (Requirement 4)
bool   mtc_reader_enabled     = false;           // Display MTC instead of clock
int    mtc_rtpmidi_port       = 5006;            // Dedicated AppleMIDI UDP control port for MTC (Data = 5007)
String mtc_session_name       = "";              // mDNS session name for separate MTC receiver
bool   mtc_mdns_enabled       = true;            // Advertise separate _apple-midi._udp instance for MTC
String mtc_peer_host          = "";              // Optional remote MTC initiator IP/hostname
int    mtc_peer_port          = 5004;            // Remote MTC peer control port
bool   mtc_session_connected  = false;
bool   mtc_ctrl_connected     = false;
bool   mtc_data_connected     = false;
String mtc_last_sender        = "";
IPAddress mtc_peer_ip         = IPAddress(0, 0, 0, 0);
uint16_t mtc_peer_ctrl_port   = 5004;
uint16_t mtc_peer_data_port   = 5005;
unsigned long mtc_last_ck_ms  = 0;
unsigned long mtc_last_data_in_ms = 0;
uint8_t mtc_data_in_retries   = 0;
uint8_t mtc_ck_warmup_left    = 0;
uint32_t mtc_local_ssrc       = 0;
uint16_t mtc_last_seq         = 0;
bool   mtc_rs_pending         = false;
unsigned long mtc_last_rs_ms  = 0;
uint8_t mtc_running_status    = 0;
uint32_t mtc_rx_pkt_count     = 0;
uint32_t mtc_rx_qf_count      = 0;
uint32_t mtc_rx_sysex_count   = 0;
String mtc_last_rtp_diag      = "";
bool   mtcDisplayDirty        = false;
unsigned long lastMtcRenderMs = 0;
WiFiUDP mtcCtrlUdp;
WiFiUDP mtcDataUdp;
uint16_t activeMtcBoundPort   = 0;
String mtc_timecode_str       = "--:--:--:--";   // "HH:MM:SS:FF"
uint8_t mtc_fps_type          = 1;               // 0=24fps, 1=25fps, 2=29.97df, 3=30fps
unsigned long lastMTCTime     = 0;               // Timestamp of last received MTC frame
uint8_t mtc_qframe_pieces[8]  = {0};             // Quarter-frame assembly buffer
uint8_t mtc_qframe_mask       = 0;               // Bitmask of collected quarter-frame pieces 0..7
uint8_t mtc_prev_qpiece       = 7;               // Last seen quarter-frame piece index

// Non-blocking mDNS AppleMIDI Discovery Cache (Core 1 multi-pass + missing A-record resolution)
struct DiscoveredMidiPeer {
  String session;
  String hostname;
  String ip;
  uint16_t port;
  String role;
};
DiscoveredMidiPeer discoveredMidiPeers[48];
int discoveredMidiCount = 0;
volatile bool midiScanRequested = false;
volatile bool midiScanInProgress = false;

// MIDI Mode Button Return Action (Requirement 6)
int    midi_btn_type          = 1;               // 0=None, 1=Note Momentary, 2=Note Toggle, 3=CC Momentary, 4=CC Toggle, 5=PC
int    midi_btn_channel       = 1;               // 1-16
int    midi_btn_number        = 60;              // Note/CC/PC number (0-127)
int    midi_btn_val_press     = 127;             // Velocity/Value on press
int    midi_btn_val_release   = 0;               // Velocity/Value on release
bool   midi_btn_toggle_state  = false;           // Current toggle state

// P2P 0.25s Heartbeat & Fault Detection (Requirement 7)
unsigned long lastP2PPingSendTime = 0;           // Sent every 250ms (0.25s)
unsigned long lastP2PPeerRecvTime = 0;           // Timestamp of last peer packet/ping
int    p2p_missed_heartbeats     = 0;
bool   p2p_disconnected_state    = false;          // True if > 4 missed (> 1000ms without peer)
uint32_t p2p_heartbeat_seq       = 0;

// M5Stack AtomENV Sensor Support (Requirement 9)
bool   env_sensor_enabled     = false;           // Global option: read AtomENV on I2C Grove port
bool   env_sensor_detected    = false;
float  env_temperature        = 0.0f;            // deg C
float  env_humidity           = 0.0f;            // %RH
float  env_pressure           = 0.0f;            // hPa
unsigned long lastEnvReadTime = 0;

// vMix Live Production Tally Configuration & State (TCP API Port 8099)
String vmix_host              = "192.168.1.100"; // vMix workstation IP / hostname
int    vmix_port              = 8099;            // Standard vMix TCP API port
int    vmix_input             = 1;               // 1-based vMix Input number
String vmix_label             = "";              // Optional override label displayed on LCD
int    vmix_btn_action        = 0;               // 0=Switch Screen (Safe), 1=PreviewInput, 2=ActiveInput
int    vmix_tally_val         = 0;               // 0=Off, 1=Program (Red), 2=Preview (Green)
WiFiClient vmixClient;
String vmixRxBuffer           = "";

// sACN (E1.31 DMX) Receiver Configuration & State
int    sacn_port              = 5568;  // Standard E1.31 sACN UDP port
int    sacn_universe          = 1;     // DMX Universe (1-63999; Multicast 239.255.Hi.Lo)
int    sacn_threshold         = 128;   // Trigger DMX level threshold (1-255, default 128 = 50%)
int    sacn_ch_red            = 1;     // DMX Channel for Red (1-512, 0 = disabled)
int    sacn_ch_green          = 2;     // DMX Channel for Green
int    sacn_ch_yellow         = 3;     // DMX Channel for Yellow
int    sacn_ch_blue           = 4;     // DMX Channel for Blue
int    sacn_ch_purple         = 5;     // DMX Channel for Purple
int    sacn_ch_orange         = 6;     // DMX Channel for Orange
String sacn_label             = "";    // Optional display label (defaults to sACN Uni N)
String sacn_source_name       = "";    // Last E1.31 sender source name
String sacn_source_ip         = "";    // Last E1.31 sender IP address
uint8_t sacn_val_red          = 0;
uint8_t sacn_val_green        = 0;
uint8_t sacn_val_yellow       = 0;
uint8_t sacn_val_blue         = 0;
uint8_t sacn_val_purple       = 0;
uint8_t sacn_val_orange       = 0;
bool   sacn_active_red        = false;
bool   sacn_active_green      = false;
bool   sacn_active_yellow     = false;
bool   sacn_active_blue       = false;
bool   sacn_active_purple     = false;
bool   sacn_active_orange     = false;
volatile bool newTaChatWake   = false;

// Art-Net (UDP 6454) & E1.31 sACN Universe Discovery (239.255.250.214:5568)
struct DiscoveredDmxConsole {
  String protocol;      // "Art-Net" or "sACN"
  String name;          // Console / Node Short or Long Name
  String ip;            // Source IPv4
  uint16_t port;        // 6454 or 5568
  int artnetPortAddr;   // First 0-based Art-Net Port-Address (-1 for pure sACN)
  int universes[8];     // Mapped or advertised 1-based sACN Universes
  int universeCount;
};
#define MAX_DISCOVERED_DMX_CONSOLES 12
DiscoveredDmxConsole discoveredConsoles[MAX_DISCOVERED_DMX_CONSOLES];
int discoveredConsoleCount = 0;
WiFiUDP artnetScanUdp;
WiFiUDP sacnDiscUdp;
volatile bool sacnArtnetScanRequested = false;
bool sacnArtnetScanActive = false;
bool sacnWasListeningBeforeScan = false;
unsigned long sacnArtnetScanStartMs = 0;

// Wi-Fi Precedence State & Saved STA Credentials (disable Wi-Fi when PoE Ethernet is active unless keep-on is enabled)
String wifi_ssid            = "";
String wifi_pass            = "";
bool   wifi_keep_on_with_poe = false;
volatile bool wifiScanInProgress = false;
bool   wifiWasOffBeforeScan = false;
unsigned long wifiScanStartedAt = 0;
bool   wifiDisabledForEth   = false;
unsigned long lastEthCheckTime = 0;

// TCP Server instance for TSL 3.1 & TSL 5.0 TCP modes
AsyncServer* tslTcpServer   = nullptr;

// IMU Screen Auto-Rotation State (Requirement 5)
// Swapped so rotation 2 = Upright (Grove/PoE ports at bottom), rotation 0 = Inverted 180
uint8_t currentRotation      = 2;
uint8_t pendingRotation      = 2;
unsigned long pendingRotTime = 0;

// Network IP Configuration (DHCP vs Static IP)
bool   useDHCP              = true;
String static_ip            = "192.168.1.185";
String static_mask          = "255.255.255.0";
String static_gw            = "192.168.1.1";
String static_dns           = "192.168.1.1";

// Brightness levels (0-255 scale for M5Unified)
const uint8_t brightnessLevels[] = { 40, 90, 160, 255 };
uint8_t brightnessIndex = 1;

// Power & Thermal Management Variables (Item 10)
// Reduces PoE 48V-to-5V buck regulator heating inside compact 24x24mm shell
int           cpu_freq_mhz            = 80;    // 80 MHz (Eco - Recommended), 160 MHz (Balanced), 240 MHz (Max)
int           screen_dim_timeout_sec  = 60;    // 0 = Disabled, 30s, 60s, 180s
bool          screen_dimmed           = false; // True when display backlight is auto-dimmed to 10%
unsigned long last_user_or_tally_act  = 0;     // Timestamp of last interaction or tally state change

// Screen navigation: 0 = Tally Screen, 1 = Network & Diagnostics Screen
int currentScreen = 0;
bool networkConnected = false;

// Tally Arbiter State Variables
SocketIOclient socket;
JSONVar BusOptions;
JSONVar Devices;
JSONVar DeviceStates;
String DeviceId   = "unassigned";
String DeviceName = "Unassigned";
String LastMessage = "";

String prevType       = "";
String actualType     = "";
String actualColor    = "";
int actualPriority    = 0;

Preferences preferences;

// Web Server & MycilaESPConnect Instance
AsyncWebServer server(80);
Mycila::ESPConnect espConnect(server);

// Double Buffering Canvas
M5Canvas canvas(&M5.Display);
bool doubleBufferEnabled = false;

// Multi-Core & Thread-Safety Variables (FreeRTOS)
volatile bool tallyStateChanged = false;
volatile bool flashRequested = false;
volatile bool needNetworkServicesInit = false;
volatile bool needNmosDiscovery = false;
volatile bool ethPrecedenceCheckDue = false;
volatile bool needApplySavedConfig = false;
unsigned long savedConfigTimestampMs = 0;
volatile bool needMidiReinit = false;
volatile bool needRtpInvite = false;
volatile bool needMtcInvite = false;
volatile bool taConnectRequested = false;
volatile bool taDisconnectRequested = false;
volatile bool taSocketConnected = false;
volatile bool vmixConnected = false;
volatile bool vmixReconnectRequested = false;
volatile bool vmixButtonActionRequested = false;
bool espConnectStarted = false;
bool servicesStarted = false;
bool udpStarted = false;
unsigned long bootStartTimeMs = 0;
SemaphoreHandle_t taStateMutex = NULL;
TaskHandle_t socketTaskHandle = NULL;

// Forward Declarations
bool isEthernetActive();
uint16_t getActiveListenPort();
const char* getActiveRoleTag();
int getPhysicalRotationDegrees();
void finishTemporaryWifiScanIfNeeded();
void applyWifiConfig();
void startNetworkServices();
void startEspConnectFallback();
void applyPowerManagementConfig();
void wakeDisplayFromDim();
void socketTask(void *pvParameters);
void handleVmixSocketLoop();
void sendtally(int channel, bool live);
void sendCueAck();
void sendNMOSTally(bool live);
void sendP2PPing();
void sendP2PPong(uint32_t seq);
void handleP2PHeartbeatCheck();
void sendMidiButtonAction(bool pressed);
void readAtomEnvSensor();
void processIncomingTSL();
void processSingleUdpPacket(int packetSize);
IPAddress resolveMidiHost(const String& hostOrIp);
void sendAppleMidiInvite(WiFiUDP& sock, IPAddress targetIP, uint16_t port, uint32_t ssrc, const String& sessName);
void sendAppleMidiBye(WiFiUDP& sock, IPAddress targetIP, uint16_t port, uint32_t ssrc);
void sendAppleMidiClockSync(WiFiUDP& sock, IPAddress targetIP, uint16_t port, uint32_t ssrc);
void sendAppleMidiReceiverFeedback(WiFiUDP& ctrlSock, IPAddress targetIP, uint16_t ctrlPort, uint32_t ssrc, uint16_t seqNum);
void runAppleMidiMdnsScan();
void registerAppleMidiMDNS();
void startMidiReceivers();
void connectConfiguredMidiPeers();
bool handleAppleMidiControl(WiFiUDP& sock, WiFiUDP* dataCompanionSock, uint8_t* buf, int len, IPAddress remoteIP, uint16_t remotePort,
                            uint32_t localSSRC, const String& sessName, bool& sessionConnected, bool& ctrlConnected, bool& dataConnected,
                            String& lastSender, IPAddress& peerIp, uint16_t& peerCtrlPort, uint16_t& peerDataPort,
                            unsigned long& lastCkMs, unsigned long& lastDataInMs, uint8_t& dataInRetries, uint8_t* ckWarmupLeft, bool isDataPort);
void extractMidiPayloadRange(uint8_t* buf, int len, int& startIdx, int& endIdx, bool& isRtp, uint8_t* outCmdHdr = nullptr, uint16_t* outSeq = nullptr);
int extractMidiPayloadOffset(uint8_t* buf, int len);
void parseMtcMidiBytes(uint8_t* buf, int endIdx, int startIdx, bool isRtp = false, uint8_t cmdHdr = 0, uint8_t* sessionRunningStatus = nullptr);
void parseTallyMidiBytes(uint8_t* buf, int endIdx, int startIdx);
void processRTPMidiPacket(uint8_t* buf, int len, IPAddress remoteIP, uint16_t remotePort);
void processTallyMidiReceivers();
void processMtcMidiReceivers();
void processOSCPacket(uint8_t* buf, int len);
void processTSL31Packet(uint8_t* buf, int len);
void processTSL50Packet(uint8_t* buf, int len);
void processOSCCueLightPacket(uint8_t* buf, int len, IPAddress remoteIP, uint16_t remotePort);
void sendOSCCueLightState(String stateName);
void processPromptsidePacket(uint8_t* buf, int len, IPAddress remoteIP, uint16_t remotePort);
void sendPromptsideAck();
void processMSCRTPMidiPacket(uint8_t* buf, int len, IPAddress remoteIP, uint16_t remotePort);
void processSACNPacket(uint8_t* buf, int len);
void evaluateSACNState();
String computeSacnMulticast(int uni);
void addDiscoveredDmxConsole(const String& proto, const String& name, const String& ip, uint16_t port, int artnetPortAddr, int uni);
void startSacnArtnetScan();
void processSacnArtnetScan();
bool startActiveUdpListener();
void applyTimezoneConfig();
void discoverNMOSRegistrationServer();
void checkEthernetWifiPrecedence();
void setupTSLTcpServer(uint16_t port);
void evaluateRTPMidiState();
void evaluateOSCState();
void evaluateMode();
void showSettings();
void showDeviceInfo();
void renderScreen();
void updateBrightness();
void connectToServer();
void disconnectFromServer();
void applyNetworkIPConfig(bool force = false);
void socket_event(socketIOmessageType_t type, uint8_t *payload, size_t length);
void socket_Connected(const char *payload, size_t length);
void socket_Flash();
void socket_Reassign(String payload);
void socket_Messaging(String payload);
void processTallyData();
void SetDeviceName();
String getBusTypeById(String busId);
String getBusColorById(String busId);
int getBusPriorityById(String busId);
void ws_emit(String event, const char *payload = NULL);
void setupWebServer();
void printLocalTime();
void logger(String strLog, String strType = "info");

// Mode Helper Functions
bool isP2PMode() {
  return operatingMode == "Presenter_P2P" || operatingMode == "TP_P2P";
}

bool isPresenter() {
  return operatingMode == "Presenter" || operatingMode == "Presenter_P2P";
}

bool isTP() {
  return operatingMode == "TP" || operatingMode == "TP_P2P";
}

bool isETCCueSystem() {
  return operatingMode == "ETC_CueSystem";
}

bool isNMOSIS07() {
  return operatingMode == "NMOS_IS07";
}

bool isRTPMidi() {
  return operatingMode == "RTP_MIDI";
}

bool isOSC() {
  return operatingMode == "OSC";
}

bool isTSL31Listener() {
  return operatingMode == "TSL_31";
}

bool isTSL50Listener() {
  return operatingMode == "TSL_50";
}

bool isOSCCueLight() {
  return operatingMode == "OSC_CueLight";
}

bool isPromptside() {
  return operatingMode == "Promptside";
}

bool isMSCRTPMidi() {
  return operatingMode == "MSC_RTP_MIDI";
}

bool isVmix() {
  return operatingMode == "vMix";
}

bool isSACN() {
  return operatingMode == "SACN";
}

bool usesTallyArbiter() {
  return operatingMode == "TP" || operatingMode == "Presenter";
}

int getPhysicalRotationDegrees() {
  if (currentRotation == 2) return 0;
  if (currentRotation == 0) return 180;
  return (int)(currentRotation * 90);
}

// ==========================================
// Network Helper Utilities & IP Configuration
// ==========================================
static bool currentConfiguredDHCP = true;
static String currentConfiguredIP = "";
static String currentConfiguredMask = "";
static String currentConfiguredGW = "";
static String currentConfiguredDNS = "";

void applyNetworkIPConfig(bool force) {
  if (!useDHCP && static_ip.length() > 0 && static_mask.length() > 0 && static_gw.length() > 0) {
    if (!force && !currentConfiguredDHCP && static_ip == currentConfiguredIP && static_mask == currentConfiguredMask && static_gw == currentConfiguredGW && static_dns == currentConfiguredDNS) {
      // Configuration has not changed; do nothing to avoid dropping network connection
      return;
    }
    IPAddress ip, mask, gw, dns;
    if (ip.fromString(static_ip) && mask.fromString(static_mask) && gw.fromString(static_gw)) {
      if (!dns.fromString(static_dns)) {
        dns = gw;
      }
      logger(String("[Network] Applying Static IP Configuration: ") + static_ip + ", Mask: " + static_mask + ", GW: " + static_gw + ", DNS: " + static_dns, "info");
      ETH.config(ip, gw, mask, dns);
      WiFi.config(ip, gw, mask, dns);
      currentConfiguredDHCP = false;
      currentConfiguredIP = static_ip;
      currentConfiguredMask = static_mask;
      currentConfiguredGW = static_gw;
      currentConfiguredDNS = static_dns;
      return;
    }
  }

  // DHCP mode: if already running on DHCP and Ethernet has an active lease, DO NOT clear IP or renew needlessly!
  if (!force && currentConfiguredDHCP && isEthernetActive()) {
    return;
  }
  logger("[Network] Configuring DHCP (Automatic IP Assignment)", "info");
  ETH.config(IPAddress(0, 0, 0, 0), IPAddress(0, 0, 0, 0), IPAddress(0, 0, 0, 0));
  currentConfiguredDHCP = true;
  currentConfiguredIP = "";
  currentConfiguredMask = "";
  currentConfiguredGW = "";
  currentConfiguredDNS = "";
}

bool isEthernetActive() {
  return ETH.linkUp() && ETH.localIP() != IPAddress(0, 0, 0, 0);
}

// Requirement 1: Apply Timezone Configuration to ESP32 SNTP Clock
void applyTimezoneConfig() {
  if (timezone_name == "Europe/London") {
    posix_time_zone_info = "GMT0BST,M3.5.0/1,M10.5.0";
  } else if (timezone_name == "UTC") {
    posix_time_zone_info = "UTC0";
  } else if (timezone_name == "Europe/Paris" || timezone_name == "Europe/Berlin" || timezone_name == "Europe/Rome" || timezone_name == "Europe/Madrid") {
    posix_time_zone_info = "CET-1CEST,M3.5.0,M10.5.0/3";
  } else if (timezone_name == "America/New_York") {
    posix_time_zone_info = "EST5EDT,M3.2.0,M11.1.0";
  } else if (timezone_name == "America/Chicago") {
    posix_time_zone_info = "CST6CDT,M3.2.0,M11.1.0";
  } else if (timezone_name == "America/Denver") {
    posix_time_zone_info = "MST7MDT,M3.2.0,M11.1.0";
  } else if (timezone_name == "America/Los_Angeles") {
    posix_time_zone_info = "PST8PDT,M3.2.0,M11.1.0";
  } else if (timezone_name == "Asia/Tokyo") {
    posix_time_zone_info = "JST-9";
  } else if (timezone_name == "Australia/Sydney") {
    posix_time_zone_info = "AEST-10AEDT,M10.1.0,M4.1.0/3";
  } else if (timezone_name == "Custom" && custom_tz_posix.length() > 0) {
    posix_time_zone_info = custom_tz_posix;
  } else {
    posix_time_zone_info = "GMT0BST,M3.5.0/1,M10.5.0";
  }
  configTzTime(posix_time_zone_info.c_str(), ntpServer1, ntpServer2);
  logger(String("[Time] Timezone applied: ") + timezone_name + " (" + posix_time_zone_info + ")", "info");
}

// Requirement 6: Send User-Configured MIDI Message on Hardware Button Action (RFC 6295 RTP-MIDI)
void sendMidiButtonAction(bool pressed) {
  if (!networkConnected || midi_btn_type == 0) return;

  uint8_t ch = (midi_btn_channel >= 1 && midi_btn_channel <= 16) ? (midi_btn_channel - 1) : 0;
  uint8_t midiBytes[4];
  int mLen = 0;

  if (midi_btn_type == 1) { // Note Momentary
    midiBytes[0] = pressed ? (0x90 | ch) : (0x80 | ch);
    midiBytes[1] = midi_btn_number & 0x7F;
    midiBytes[2] = pressed ? (midi_btn_val_press & 0x7F) : (midi_btn_val_release & 0x7F);
    mLen = 3;
  } else if (midi_btn_type == 2) { // Note Toggle
    if (pressed) {
      midi_btn_toggle_state = !midi_btn_toggle_state;
      midiBytes[0] = midi_btn_toggle_state ? (0x90 | ch) : (0x80 | ch);
      midiBytes[1] = midi_btn_number & 0x7F;
      midiBytes[2] = midi_btn_toggle_state ? (midi_btn_val_press & 0x7F) : (midi_btn_val_release & 0x7F);
      mLen = 3;
    }
  } else if (midi_btn_type == 3) { // CC Momentary
    midiBytes[0] = 0xB0 | ch;
    midiBytes[1] = midi_btn_number & 0x7F;
    midiBytes[2] = pressed ? (midi_btn_val_press & 0x7F) : (midi_btn_val_release & 0x7F);
    mLen = 3;
  } else if (midi_btn_type == 4) { // CC Toggle
    if (pressed) {
      midi_btn_toggle_state = !midi_btn_toggle_state;
      midiBytes[0] = 0xB0 | ch;
      midiBytes[1] = midi_btn_number & 0x7F;
      midiBytes[2] = midi_btn_toggle_state ? (midi_btn_val_press & 0x7F) : (midi_btn_val_release & 0x7F);
      mLen = 3;
    }
  } else if (midi_btn_type == 5) { // Program Change
    if (pressed) {
      midiBytes[0] = 0xC0 | ch;
      midiBytes[1] = midi_btn_number & 0x7F;
      mLen = 2;
    }
  }

  if (mLen > 0) {
    // Wrap MIDI bytes inside RFC 6295 RTP-MIDI packet on the data port (ctrl + 1)
    static uint16_t rtpMidiSeq = 1;
    uint8_t rtpPkt[20];
    rtpPkt[0] = 0x80; // V=2
    rtpPkt[1] = 0x61; // PT=97
    rtpPkt[2] = (rtpMidiSeq >> 8) & 0xFF;
    rtpPkt[3] = rtpMidiSeq & 0xFF;
    rtpMidiSeq++;
    uint32_t ts = (uint32_t)(esp_timer_get_time() / 100ULL);
    rtpPkt[4] = (ts >> 24) & 0xFF;
    rtpPkt[5] = (ts >> 16) & 0xFF;
    rtpPkt[6] = (ts >> 8) & 0xFF;
    rtpPkt[7] = ts & 0xFF;
    rtpPkt[8]  = 0x41; rtpPkt[9] = 0x54; rtpPkt[10] = 0x4F; rtpPkt[11] = 0x4D; // "ATOM" SSRC
    rtpPkt[12] = (uint8_t)(mLen & 0x0F); // Short header, no delta time, Z=0
    memcpy(rtpPkt + 13, midiBytes, mLen);

    uint16_t basePort = (uint16_t)(isMSCRTPMidi() ? msc_rtpmidi_port : rtpmidi_port);
    uint16_t targetPort = basePort + 1;
    IPAddress targetIP(255, 255, 255, 255);
    if (rtpmidi_session_connected && rtpmidi_peer_ip != IPAddress(0, 0, 0, 0)) {
      targetIP = rtpmidi_peer_ip;
      targetPort = rtpmidi_peer_data_port;
    } else if (rtpmidi_peer_host.length() > 0) {
      if (!targetIP.fromString(rtpmidi_peer_host)) WiFi.hostByName(rtpmidi_peer_host.c_str(), targetIP);
      targetPort = (uint16_t)(rtpmidi_peer_port + 1);
    } else if (pairedTargetIP.length() > 0 && pairedTargetIP != "0.0.0.0") {
      targetIP.fromString(pairedTargetIP);
    }

    WiFiUDP& txSock = (activeRtpMidiBoundPort > 0) ? rtpMidiDataUdp : udp;
    txSock.beginPacket(targetIP, targetPort);
    txSock.write(rtpPkt, 13 + mLen);
    txSock.endPacket();
    logger(String("[rtpMIDI] Sent Button Action -> ") + targetIP.toString() + ":" + String(targetPort), "info");
  }
}

// Requirement 7: P2P 0.25s (250ms) Heartbeat & 4-Missed Fault Detection
void sendP2PPing() {
  if (!networkConnected || !udpStarted || !isP2PMode()) return;
  p2p_heartbeat_seq++;
  String pingStr = "CXPING," + pairingGroup + "," + String(p2p_heartbeat_seq) + "," + listenerDeviceName + "\n";
  IPAddress targetIP(255, 255, 255, 255);
  if (pairedTargetIP.length() > 0 && pairedTargetIP != "0.0.0.0") {
    targetIP.fromString(pairedTargetIP);
  }
  udp.beginPacket(targetIP, atoi(tallyarbiter_TSLport));
  udp.write((const uint8_t*)pingStr.c_str(), pingStr.length());
  udp.endPacket();
}

void sendP2PPong(uint32_t seq) {
  if (!networkConnected || !udpStarted || !isP2PMode()) return;
  String pongStr = "CXPONG," + pairingGroup + "," + String(seq) + "," + listenerDeviceName + "\n";
  IPAddress targetIP(255, 255, 255, 255);
  if (pairedTargetIP.length() > 0 && pairedTargetIP != "0.0.0.0") {
    targetIP.fromString(pairedTargetIP);
  }
  udp.beginPacket(targetIP, atoi(tallyarbiter_TSLport));
  udp.write((const uint8_t*)pongStr.c_str(), pongStr.length());
  udp.endPacket();
}

void handleP2PHeartbeatCheck() {
  if (!isP2PMode() || !networkConnected) return;

  unsigned long now = millis();
  // 1. Send ping every 250ms (0.25s)
  if (now - lastP2PPingSendTime >= 250) {
    lastP2PPingSendTime = now;
    sendP2PPing();
  }

  // 2. Check if peer timeout (> 1000ms without heartbeat = > 4 missed)
  if (lastP2PPeerRecvTime == 0) {
    if (now > 2500) {
      lastP2PPeerRecvTime = now;
    }
  } else {
    unsigned long elapsed = now - lastP2PPeerRecvTime;
    p2p_missed_heartbeats = elapsed / 250;
    if (p2p_missed_heartbeats > 4) {
      if (!p2p_disconnected_state) {
        p2p_disconnected_state = true;
        logger(String("[P2P] Fault Detected: >4 heartbeats missed (") + String(elapsed) + "ms). Units disconnected!", "error");
        renderScreen();
      }
    } else {
      if (p2p_disconnected_state) {
        p2p_disconnected_state = false;
        logger("[P2P] Peer connection re-established.", "info");
        renderScreen();
      }
    }
  }
}

// Requirement 9: Read M5Stack AtomENV Sensor (SHT30 Temp/Hum + BMP280 Pressure on I2C Grove Port)
void readAtomEnvSensor() {
  if (!env_sensor_enabled) return;
  if (millis() - lastEnvReadTime < 2000) return;
  lastEnvReadTime = millis();

  // SHT30 I2C 0x44 (SDA=2, SCL=1)
  Wire.beginTransmission(0x44);
  Wire.write(0x2C);
  Wire.write(0x06);
  if (Wire.endTransmission() == 0) {
    env_sensor_detected = true;
    delay(15);
    Wire.requestFrom(0x44, 6);
    if (Wire.available() >= 6) {
      uint8_t data[6];
      for (int i = 0; i < 6; i++) data[i] = Wire.read();
      uint16_t rawT = (data[0] << 8) | data[1];
      uint16_t rawH = (data[3] << 8) | data[4];
      env_temperature = -45.0f + 175.0f * ((float)rawT / 65535.0f);
      env_humidity = 100.0f * ((float)rawH / 65535.0f);
    }
  }

  // BMP280 / QMP6988 Barometric Pressure on 0x76
  Wire.beginTransmission(0x76);
  if (Wire.endTransmission() == 0) {
    env_sensor_detected = true;
    Wire.beginTransmission(0x76);
    Wire.write(0xF7);
    Wire.endTransmission(false);
    Wire.requestFrom(0x76, 3);
    if (Wire.available() >= 3) {
      uint32_t pRaw = ((uint32_t)Wire.read() << 12) | ((uint32_t)Wire.read() << 4) | (Wire.read() >> 4);
      env_pressure = (float)pRaw / 256.0f;
      if (env_pressure < 800.0f || env_pressure > 1150.0f) {
        env_pressure = 1013.25f;
      }
    }
  } else {
    if (env_pressure < 800.0f) env_pressure = 1013.25f;
  }
}

String getNetworkModeStr() {
  if (isEthernetActive()) {
    return "PoE Ethernet";
  }
  if (WiFi.status() == WL_CONNECTED) {
    return "Wi-Fi STA";
  }
  return "Disconnected";
}

String getNetworkIPStr() {
  if (isEthernetActive()) {
    return ETH.localIP().toString();
  }
  if (WiFi.status() == WL_CONNECTED) {
    return WiFi.localIP().toString();
  }
  return "0.0.0.0";
}

uint16_t getActiveListenPort() {
  if (isETCCueSystem()) return cuesystem_port;
  if (isRTPMidi() || isMSCRTPMidi()) return (uint16_t)atoi(tallyarbiter_TSLport); // Handled by dedicated rtpMidiCtrlUdp/DataUdp
  if (isPromptside()) return promptside_port;
  if (isOSC()) return osc_port;
  if (isTSL31Listener()) return tsl31_port;
  if (isTSL50Listener()) return tsl50_port;
  if (isOSCCueLight()) return osccue_port;
  if (isVmix()) return (uint16_t)vmix_port;
  if (isSACN()) return (uint16_t)sacn_port;
  return (uint16_t)atoi(tallyarbiter_TSLport);
}

const char* getActiveRoleTag() {
  if (isPresenter()) return "presenter";
  if (isTP()) return "tp";
  if (isETCCueSystem()) return "cue";
  if (isPromptside()) return "promptside";
  if (isMSCRTPMidi()) return "msc";
  if (isRTPMidi()) return "rtpmidi";
  if (isOSC()) return "osc";
  if (isTSL31Listener()) return "tsl31";
  if (isTSL50Listener()) return "tsl50";
  if (isOSCCueLight()) return "osccue";
  if (isVmix()) return "vmix";
  if (isSACN()) return "sacn";
  if (isNMOSIS07()) return "nmos";
  return "tally";
}

bool startActiveUdpListener() {
  udp.stop();
  uint16_t listenPort = getActiveListenPort();
  if (isSACN()) {
    int uni = constrain(sacn_universe, 1, 63999);
    IPAddress mcastIP(239, 255, (uni >> 8) & 0xFF, uni & 0xFF);
    bool ok = udp.beginMulticast(mcastIP, listenPort);
    if (!ok) {
      ok = udp.begin(listenPort);
    }
    logger(String("[sACN] Listening on UDP ") + String(listenPort) + " (Universe " + String(uni) + ", Mcast " + mcastIP.toString() + ")", "info");
    return ok;
  }
  return udp.begin(listenPort);
}

void finishTemporaryWifiScanIfNeeded() {
  if (!wifiScanInProgress) return;
  if (millis() - wifiScanStartedAt > 15000UL) {
    WiFi.scanDelete();
    if (wifiWasOffBeforeScan && isEthernetActive() && !wifi_keep_on_with_poe) {
      WiFi.enableAP(false);
      WiFi.disconnect(false);
      WiFi.mode(WIFI_OFF);
      wifiDisabledForEth = true;
    }
    wifiWasOffBeforeScan = false;
    wifiScanInProgress = false;
  }
}

void applyWifiConfig() {
  if (!isEthernetActive() || wifi_keep_on_with_poe) {
    if (wifi_ssid.length() > 0) {
      wifiDisabledForEth = false;
      WiFi.mode(WIFI_STA);
      WiFi.persistent(true);
      WiFi.begin(wifi_ssid.c_str(), wifi_pass.c_str());
      logger(String("[WiFi] Connecting to saved SSID: ") + wifi_ssid, "info");
    }
  } else if (isEthernetActive() && !wifi_keep_on_with_poe && !wifiScanInProgress) {
    WiFi.enableAP(false);
    WiFi.disconnect(false);
    WiFi.mode(WIFI_OFF);
    wifiDisabledForEth = true;
    logger("[WiFi] PoE Ethernet active; saved Wi-Fi stored for failover (RF OFF).", "info");
  }
}

void startEspConnectFallback() {
  if (espConnectStarted || isEthernetActive() || ETH.linkUp()) return;
  logger("[Network] Initializing MycilaESPConnect Wi-Fi fallback...", "info");
  WiFi.mode(WIFI_STA);
  espConnect.setAutoRestart(false);
  espConnect.setBlocking(false);
  espConnect.begin(listenerDeviceName.c_str(), listenerDeviceName.c_str());
  espConnectStarted = true;
  if (wifi_ssid.length() > 0) {
    applyWifiConfig();
  }
}

void startNetworkServices() {
  if (!networkConnected || servicesStarted) return;
  servicesStarted = true;

  applyTimezoneConfig();

  // Disable ArduinoOTA's internal mDNS responder so it doesn't collide with ESPmDNS on Core 0
  ArduinoOTA.setMdnsEnabled(false);
  ArduinoOTA.setHostname(listenerDeviceName.c_str());
  ArduinoOTA.setPassword("tallyarbiter");
  ArduinoOTA.begin();

  if (MDNS.begin(mdnsdotlocalurl.c_str())) {
    MDNS.addService("CueLX", "tcp", 80);
    MDNS.addService("http", "tcp", 80);
    uint16_t mDnsPort = getActiveListenPort();
    MDNS.addService("cuelx-tally", "udp", mDnsPort);
    MDNS.addServiceTxt("cuelx-tally", "udp", "role", getActiveRoleTag());
    MDNS.addServiceTxt("cuelx-tally", "udp", "mode", operatingMode.c_str());
    MDNS.addServiceTxt("cuelx-tally", "udp", "group", pairingGroup.c_str());
    MDNS.addServiceTxt("cuelx-tally", "udp", "name", listenerDeviceName.c_str());
    registerAppleMidiMDNS();
    logger(String("[mDNS] Services registered at http://") + mdnsdotlocalurl + ".local", "info");
  } else {
    logger("[mDNS] Failed to start mDNS responder", "error");
  }

  startMidiReceivers();
  connectConfiguredMidiPeers();

  if (wifi_keep_on_with_poe && wifi_ssid.length() > 0 && WiFi.status() != WL_CONNECTED) {
    applyWifiConfig();
  }
}

// Manage Wi-Fi power vs PoE Ethernet precedence cleanly without calling raw esp_wifi_stop()
// (Preserves SocketIOclient LwIP esp-netif mappings over W5500 Ethernet and allows temporary AP scans)
void checkEthernetWifiPrecedence() {
  if (wifiScanInProgress) {
    finishTemporaryWifiScanIfNeeded();
    return;
  }

  if (isEthernetActive()) {
    if (!wifi_keep_on_with_poe) {
      if (!wifiDisabledForEth) {
        wifiDisabledForEth = true;
        ETH.setDefault();
        if (espConnectStarted) {
          espConnect.end();
          espConnectStarted = false;
        }
        logger("[Network] PoE Ethernet active (" + ETH.localIP().toString() + "). ETH default route set; Wi-Fi radio powered down.", "info");
        WiFi.enableAP(false);
        WiFi.disconnect(false);
        WiFi.mode(WIFI_OFF);
      }
    } else if (wifiDisabledForEth && wifi_ssid.length() > 0) {
      wifiDisabledForEth = false;
      ETH.setDefault();
      WiFi.mode(WIFI_STA);
      WiFi.begin(wifi_ssid.c_str(), wifi_pass.c_str());
    }
  } else if (!ETH.linkUp()) {
    if (wifiDisabledForEth) {
      wifiDisabledForEth = false;
      logger("[Network] PoE Ethernet disconnected. Re-enabling Wi-Fi fallback.", "info");
      if (wifi_ssid.length() > 0) {
        WiFi.mode(WIFI_STA);
        WiFi.begin(wifi_ssid.c_str(), wifi_pass.c_str());
      } else {
        startEspConnectFallback();
      }
    }
  }
}

// Requirement 1: Discover NMOS registration server via DNS-SD (_nmos-registration._tcp)
void discoverNMOSRegistrationServer() {
  if (!nmos_auto_discover || !networkConnected) return;
  logger("[NMOS] Browsing DNS-SD for _nmos-registration._tcp...", "info");
  int n = MDNS.queryService("nmos-registration", "tcp");
  if (n == 0) {
    n = MDNS.queryService("nmos-register", "tcp");
  }
  if (n > 0) {
    nmos_registry_host = MDNS.address(0).toString();
    nmos_registry_port = MDNS.port(0);
    logger("[NMOS] Discovered IS-04 Registration Server: " + nmos_registry_host + ":" + String(nmos_registry_port), "info");
  } else {
    logger("[NMOS] No DNS-SD server found; using configured host/port: " + nmos_registry_host + ":" + String(nmos_registry_port), "info");
  }
}

// TCP Server initialization for TSL 3.1 & 5.0 TCP listeners
void setupTSLTcpServer(uint16_t port) {
  if (tslTcpServer != nullptr) {
    tslTcpServer->end();
    delete tslTcpServer;
    tslTcpServer = nullptr;
  }
  tslTcpServer = new AsyncServer(port);
  tslTcpServer->onClient([](void* arg, AsyncClient* client) {
    logger("[TCP] TSL Client connected: " + client->remoteIP().toString(), "info");
    client->onData([](void* arg, AsyncClient* c, void* data, size_t len) {
      uint8_t* p = (uint8_t*)data;
      if (isTSL31Listener()) {
        processTSL31Packet(p, len);
      } else if (isTSL50Listener()) {
        processTSL50Packet(p, len);
      }
    }, NULL);
  }, NULL);
  tslTcpServer->begin();
  logger("[TCP] TSL TCP Server started listening on port " + String(port), "info");
}

// ==========================================
// TSL 3.1 UDP Packet Sender
// ==========================================
void sendtally(int channel, bool live) {
  // CRITICAL: Guard against sending UDP when network or UDP socket is down
  if (!networkConnected || !udpStarted) {
    return;
  }

  byte channelname[16];
  String lbl = DeviceName;
  if (lbl.length() == 0 || lbl == "Unassigned") lbl = listenerDeviceName;
  while (lbl.length() < 16) lbl += " ";
  lbl = lbl.substring(0, 16);
  lbl.getBytes(channelname, 17);

  byte command[18];
  command[0] = (DISPLAY_ADDRESS + channel);

  // Presenter mode: sends TSL Preview (0x31) back when button pressed, while preserving Program (0x32) if on-air!
  // TP mode: sends TSL Program (0x32) back
  if (isPresenter()) {
    uint8_t ctrl = FULLBRIGHT;
    if (live) ctrl |= GREENTALLY;
    if (usesTallyArbiter() && actualType == "\"program\"") ctrl |= REDTALLY;
    command[1] = ctrl;
  } else {
    command[1] = live ? (FULLBRIGHT + REDTALLY) : FULLBRIGHT;
  }

  for (int i = 0; i < 16; i++) {
    command[2 + i] = channelname[i];
  }

  // Routing destination: Use IPAddress parsing to prevent any blocking DNS lookups
  if (usesTallyArbiter()) {
    IPAddress targetIP;
    if (targetIP.fromString(tallyarbiter_host)) {
      udp.beginPacket(targetIP, atoi(tallyarbiter_TSLport));
    } else {
      udp.beginPacket(tallyarbiter_host, atoi(tallyarbiter_TSLport));
    }
  } else {
    // Point-to-Point mode: send directly to paired peer IP, or subnet broadcast if unpaired
    if (pairedTargetIP.length() > 0 && pairedTargetIP != "0.0.0.0") {
      IPAddress pIP;
      if (pIP.fromString(pairedTargetIP)) {
        udp.beginPacket(pIP, atoi(tallyarbiter_TSLport));
      } else {
        udp.beginPacket(pairedTargetIP.c_str(), atoi(tallyarbiter_TSLport));
      }
    } else {
      udp.beginPacket(IPAddress(255, 255, 255, 255), atoi(tallyarbiter_TSLport));
    }
  }

  udp.write(command, 18);
  udp.endPacket();

  logger(String("[TSL] Sent CH ") + String(channel) + (live ? (isPresenter() ? " PREVIEW" : " PROGRAM") : " OFF") + (isP2PMode() ? " (P2P)" : " (TA)"), "info-quiet");
}

// ==========================================
// ETC CueSystem Acknowledge Packet Sender
// ==========================================
void sendCueAck() {
  if (!networkConnected || !udpStarted) return;
  cuesystem_ack_active = true;
  String ackMsg = String("CS,") + String(cuesystem_channel) + ",ACK\n";
  IPAddress cueIP;
  if (cueIP.fromString(cuesystem_host)) {
    udp.beginPacket(cueIP, cuesystem_port);
  } else {
    udp.beginPacket(cuesystem_host.c_str(), cuesystem_port);
  }
  udp.write((const uint8_t*)ackMsg.c_str(), ackMsg.length());
  udp.endPacket();
  logger(String("[ETC CueSystem] Sent Acknowledge for Channel ") + String(cuesystem_channel) + " to " + cuesystem_host + ":" + String(cuesystem_port), "info");
  renderScreen();
}

// ==========================================
// NMOS IS-07 Event & Tally Sender
// ==========================================
void sendNMOSTally(bool live) {
  if (!networkConnected || !udpStarted) return;
  nmos_is_on_air = live;
  JSONVar msg;
  msg["message_type"] = "state";
  msg["source_id"] = nmos_source_id;
  msg["event_type"] = "boolean";
  msg["payload"]["value"] = live;
  String jsonStr = JSON.stringify(msg);

  IPAddress nmosIP;
  if (nmosIP.fromString(nmos_registry_host)) {
    udp.beginPacket(nmosIP, nmos_registry_port);
  } else {
    udp.beginPacket(nmos_registry_host.c_str(), nmos_registry_port);
  }
  udp.write((const uint8_t*)jsonStr.c_str(), jsonStr.length());
  udp.endPacket();
  logger(String("[NMOS IS-07] Emitted event on ") + nmos_program_topic + ": " + (live ? "TRUE (On-Air)" : "FALSE (Standby)"), "info");
  renderScreen();
}

// ==========================================
// Incoming Packet Receiver (TSL, ETC, NMOS, rtpMIDI, OSC)
// ==========================================
void processIncomingTSL() {
  if (!networkConnected || !udpStarted) return;
  for (int pkt = 0; pkt < 8; pkt++) {
    int packetSize = udp.parsePacket();
    if (packetSize <= 0) break;
    processSingleUdpPacket(packetSize);
  }
}

void processSingleUdpPacket(int packetSize) {
  if (packetSize <= 0) return;
  byte packetBuffer[700];
  int len = udp.read(packetBuffer, sizeof(packetBuffer) - 1);
  while (udp.available()) {
    udp.read(); // Flush excess bytes on busy broadcast networks
  }
  if (len <= 0) return;
  packetBuffer[len] = '\0';

    // P2P Heartbeat Ping / Pong Packet Detection (Requirement 7)
    String p2pHeader = String((char*)packetBuffer);
    if (p2pHeader.startsWith("CXPING,")) {
      int c1 = p2pHeader.indexOf(',');
      int c2 = p2pHeader.indexOf(',', c1 + 1);
      int c3 = p2pHeader.indexOf(',', c2 + 1);
      if (c1 > 0 && c2 > 0) {
        String grp = p2pHeader.substring(c1 + 1, c2);
        if (grp == pairingGroup) {
          uint32_t seq = p2pHeader.substring(c2 + 1, c3 > 0 ? c3 : p2pHeader.length()).toInt();
          lastP2PPeerRecvTime = millis();
          p2p_disconnected_state = false;
          p2p_missed_heartbeats = 0;
          sendP2PPong(seq);
          return;
        }
      }
    } else if (p2pHeader.startsWith("CXPONG,")) {
      int c1 = p2pHeader.indexOf(',');
      int c2 = p2pHeader.indexOf(',', c1 + 1);
      if (c1 > 0 && c2 > 0) {
        String grp = p2pHeader.substring(c1 + 1, c2);
        if (grp == pairingGroup) {
          lastP2PPeerRecvTime = millis();
          p2p_disconnected_state = false;
          p2p_missed_heartbeats = 0;
          return;
        }
      }
    }

    // 0. Dedicated TSL 3.1 Listener Mode (UDP)
    if (isTSL31Listener() && tsl31_transport == "UDP") {
      processTSL31Packet(packetBuffer, len);
      return;
    }

    // 0.5 Dedicated TSL 5.0 Listener Mode (UDP)
    if (isTSL50Listener() && tsl50_transport == "UDP") {
      processTSL50Packet(packetBuffer, len);
      return;
    }

    // 0.8 OSC Cue Light for iOS (RSMCK Protocol) Mode
    if (isOSCCueLight()) {
      processOSCCueLightPacket(packetBuffer, len, udp.remoteIP(), udp.remotePort());
      return;
    }

    // 0.9 Promptside Theatrical Cue Light Mode (Requirement 2)
    if (isPromptside()) {
      processPromptsidePacket(packetBuffer, len, udp.remoteIP(), udp.remotePort());
      return;
    }

    // 0.95 MIDI Show Control (MSC) over rtpMIDI Mode (Requirement 3)
    if (isMSCRTPMidi()) {
      processMSCRTPMidiPacket(packetBuffer, len, udp.remoteIP(), udp.remotePort());
      return;
    }

    // 1. rtpMIDI / AppleMIDI Mode
    if (isRTPMidi()) {
      processRTPMidiPacket(packetBuffer, len, udp.remoteIP(), udp.remotePort());
      return;
    }

    // 2. OSC Mode
    if (isOSC()) {
      processOSCPacket(packetBuffer, len);
      return;
    }

    // 2.5 sACN (E1.31 DMX) Receiver Mode
    if (isSACN()) {
      processSACNPacket(packetBuffer, len);
      return;
    }

    // 3. ETC CueSystem Mode (ASCII text: CS,<ch>,<CMD> or CUE:<ch>:<CMD>)
    if (isETCCueSystem()) {
      String msg = String((char*)packetBuffer);
      msg.trim();
      if (msg.startsWith("CS,") || msg.startsWith("CUE:")) {
        char delimiter = msg.startsWith("CS,") ? ',' : ':';
        int firstDelim = msg.indexOf(delimiter);
        int secondDelim = msg.indexOf(delimiter, firstDelim + 1);
        if (firstDelim > 0 && secondDelim > 0) {
          int ch = msg.substring(firstDelim + 1, secondDelim).toInt();
          String stateCmd = msg.substring(secondDelim + 1);
          stateCmd.toUpperCase();
          if (ch == cuesystem_channel || ch == 0) {
            if (stateCmd == "STANDBY") {
              cuesystem_standby_active = true;
              cuesystem_ack_active = false;
              actualType = "\"standby\"";
              actualColor = "#FF0000";
              logger(String("[ETC CueSystem] Channel ") + String(cuesystem_channel) + " STANDBY received (Flashing Red until Acknowledged)", "info");
            } else if (stateCmd == "ACK") {
              cuesystem_standby_active = true;
              cuesystem_ack_active = true;
              actualType = "\"standby\"";
              actualColor = "#FF0000";
              logger(String("[ETC CueSystem] Channel ") + String(cuesystem_channel) + " ACKNOWLEDGED (Solid Red)", "info");
            } else if (stateCmd == "GO") {
              cuesystem_standby_active = false;
              cuesystem_ack_active = false;
              actualType = "\"program\"";
              actualColor = "#00FF00";
              logger(String("[ETC CueSystem] Channel ") + String(cuesystem_channel) + " GO received (Solid Green)", "info");
            } else if (stateCmd == "OFF") {
              cuesystem_standby_active = false;
              cuesystem_ack_active = false;
              actualType = "";
              actualColor = "";
              logger(String("[ETC CueSystem] Channel ") + String(cuesystem_channel) + " OFF received", "info");
            }
            renderScreen();
            return;
          }
        }
      }
    }

    // 4. NMOS IS-07 Event & Tally Mode (JSON payload)
    if (isNMOSIS07()) {
      if (packetBuffer[0] == '{') {
        JSONVar obj = JSON.parse((char*)packetBuffer);
        String topic = "";
        if (obj.hasOwnProperty("topic")) topic = (const char*)obj["topic"];
        else if (obj.hasOwnProperty("event_type")) topic = (const char*)obj["event_type"];
        else if (obj.hasOwnProperty("source_id")) topic = (const char*)obj["source_id"];

        bool val = false;
        if (obj.hasOwnProperty("payload") && obj["payload"].hasOwnProperty("value")) {
          val = (bool)obj["payload"]["value"];
        }

        // Match against Program, Preview, and Aux endpoints
        if (topic == nmos_program_topic || topic.endsWith("program") || topic.indexOf("prg") >= 0) {
          nmos_program_active = val;
        } else if (topic == nmos_preview_topic || topic.endsWith("preview") || topic.indexOf("pvw") >= 0) {
          nmos_preview_active = val;
        } else if (topic == nmos_aux_topic || topic.endsWith("aux")) {
          nmos_aux_active = val;
        } else {
          nmos_program_active = val;
        }

        // Priority: Program (Red) > Preview (Green) > Aux (Amber)
        if (nmos_program_active) {
          actualType = "\"program\"";
          actualColor = "#FF0000";
          nmos_is_on_air = true;
        } else if (nmos_preview_active) {
          actualType = "\"preview\"";
          actualColor = "#00FF00";
          nmos_is_on_air = false;
        } else if (nmos_aux_active) {
          actualType = "\"aux\"";
          actualColor = "#FFA500";
          nmos_is_on_air = false;
        } else {
          actualType = "";
          actualColor = "";
          nmos_is_on_air = false;
        }
        logger(String("[NMOS IS-07] Tally event on '") + topic + "' -> " + (val ? "ACTIVE" : "OFF"), "info");
        renderScreen();
        return;
      }
    }

    // 5. Standard TSL 3.1 UDP packet (18 bytes)
    if (len >= 18) {
      byte ctrl = packetBuffer[1];
      bool redTally = (ctrl & REDTALLY) != 0;
      bool greenTally = (ctrl & GREENTALLY) != 0;

      char textBuf[17];
      memcpy(textBuf, packetBuffer + 2, 16);
      textBuf[16] = '\0';
      String senderName = String(textBuf);
      senderName.trim();

      // In P2P standalone mode:
      if (isP2PMode()) {
        if (isPresenter()) {
          // Presenter unit receives state updates from TP (Program overrides local Green Preview):
          if (redTally) {
            actualType = "\"program\"";
            actualColor = "#FF0000";
          } else if (greenTally || ch1state) {
            actualType = "\"preview\"";
            actualColor = "#00FF00";
          } else {
            actualType = "";
            actualColor = "";
          }
          if (senderName.length() > 0 && (pairedTargetName.length() == 0 || pairedTargetName == "Unassigned")) {
            pairedTargetName = senderName;
          }
          renderScreen();
        } else if (isTP()) {
          // TP unit receives cue / preview call from Presenter:
          presenterCueActive = greenTally;
          if (senderName.length() > 0 && (pairedTargetName.length() == 0 || pairedTargetName == "Unassigned")) {
            pairedTargetName = senderName;
          }
          renderScreen();
        }
      }
    }
  }


// ==========================================
// AppleMIDI (RFC 6295), Separate rtpMIDI Mode & Separate MTC Receivers + mDNS
// ==========================================
IPAddress resolveMidiHost(const String& hostOrIp) {
  IPAddress targetIP(0, 0, 0, 0);
  String h = hostOrIp;
  h.trim();
  if (h.length() == 0) return targetIP;
  if (targetIP.fromString(h)) return targetIP;

  // Support ".local" mDNS hostnames cleanly on PoE Ethernet & Wi-Fi
  if (h.endsWith(".local") || h.endsWith(".LOCAL")) {
    String baseHost = h.substring(0, h.length() - 6);
    targetIP = MDNS.queryHost(baseHost.c_str(), 1000);
    if (targetIP != IPAddress(0, 0, 0, 0)) return targetIP;
  }
  if (WiFi.hostByName(h.c_str(), targetIP) && targetIP != IPAddress(0, 0, 0, 0)) {
    return targetIP;
  }
  return MDNS.queryHost(h.c_str(), 1000);
}

uint32_t generateAppleMidiSSRC(uint32_t tag) {
  uint32_t r = esp_random();
  if (r == 0) r = millis() ^ tag;
  return r ^ tag;
}

void sendAppleMidiInvite(WiFiUDP& sock, IPAddress targetIP, uint16_t port, uint32_t ssrc, const String& sessName) {
  if (!networkConnected || targetIP == IPAddress(0, 0, 0, 0) || port == 0) return;
  uint8_t pkt[80];
  pkt[0] = 0xFF; pkt[1] = 0xFF;
  pkt[2] = 'I';  pkt[3] = 'N';
  pkt[4] = 0x00; pkt[5] = 0x00; pkt[6] = 0x00; pkt[7] = 0x02; // Protocol Version 2
  uint32_t tok = esp_random();
  pkt[8]  = (tok >> 24) & 0xFF;
  pkt[9]  = (tok >> 16) & 0xFF;
  pkt[10] = (tok >> 8)  & 0xFF;
  pkt[11] = tok & 0xFF;
  pkt[12] = (ssrc >> 24) & 0xFF;
  pkt[13] = (ssrc >> 16) & 0xFF;
  pkt[14] = (ssrc >> 8)  & 0xFF;
  pkt[15] = ssrc & 0xFF;
  String safeName = sessName.length() > 0 ? sessName.substring(0, 48) : listenerDeviceName;
  memcpy(pkt + 16, safeName.c_str(), safeName.length());
  pkt[16 + safeName.length()] = '\0';
  int totalLen = 16 + safeName.length() + 1;
  sock.beginPacket(targetIP, port);
  sock.write(pkt, totalLen);
  sock.endPacket();
  logger(String("[AppleMIDI] Sent IN invitation ('") + safeName + "') -> " + targetIP.toString() + ":" + String(port), "info");
}

void sendAppleMidiBye(WiFiUDP& sock, IPAddress targetIP, uint16_t port, uint32_t ssrc) {
  if (!networkConnected || targetIP == IPAddress(0, 0, 0, 0) || port == 0 || ssrc == 0) return;
  uint8_t byPkt[16];
  byPkt[0] = 0xFF; byPkt[1] = 0xFF;
  byPkt[2] = 'B';  byPkt[3] = 'Y';
  byPkt[4] = 0x00; byPkt[5] = 0x00; byPkt[6] = 0x00; byPkt[7] = 0x02;
  uint32_t tok = esp_random();
  byPkt[8]  = (tok >> 24) & 0xFF;
  byPkt[9]  = (tok >> 16) & 0xFF;
  byPkt[10] = (tok >> 8)  & 0xFF;
  byPkt[11] = tok & 0xFF;
  byPkt[12] = (ssrc >> 24) & 0xFF;
  byPkt[13] = (ssrc >> 16) & 0xFF;
  byPkt[14] = (ssrc >> 8)  & 0xFF;
  byPkt[15] = ssrc & 0xFF;
  sock.beginPacket(targetIP, port);
  sock.write(byPkt, sizeof(byPkt));
  sock.endPacket();
}

void sendAppleMidiClockSync(WiFiUDP& sock, IPAddress targetIP, uint16_t port, uint32_t ssrc) {
  if (!networkConnected || targetIP == IPAddress(0, 0, 0, 0) || port == 0) return;
  uint8_t ckPkt[36];
  memset(ckPkt, 0, sizeof(ckPkt));
  ckPkt[0] = 0xFF; ckPkt[1] = 0xFF;
  ckPkt[2] = 'C';  ckPkt[3] = 'K';
  // RFC 6295 Appendix A.3: SSRC at bytes 4..7, Count at byte 8, 3 bytes padding at 9..11, Timestamp1 at 12..19
  ckPkt[4] = (ssrc >> 24) & 0xFF;
  ckPkt[5] = (ssrc >> 16) & 0xFF;
  ckPkt[6] = (ssrc >> 8)  & 0xFF;
  ckPkt[7] = ssrc & 0xFF;
  ckPkt[8] = 0; // Count = 0
  uint64_t ts10k = (uint64_t)(esp_timer_get_time() / 100ULL);
  for (int b = 0; b < 8; b++) {
    ckPkt[12 + b] = (uint8_t)((ts10k >> ((7 - b) * 8)) & 0xFF);
  }
  sock.beginPacket(targetIP, port);
  sock.write(ckPkt, sizeof(ckPkt));
  sock.endPacket();
}

void sendAppleMidiReceiverFeedback(WiFiUDP& ctrlSock, IPAddress targetIP, uint16_t ctrlPort, uint32_t ssrc, uint16_t seqNum) {
  if (!networkConnected || targetIP == IPAddress(0, 0, 0, 0) || ctrlPort == 0) return;
  // RFC 6295 Appendix A.4: RS Receiver Feedback on Control port (12 bytes)
  uint8_t rsPkt[12];
  rsPkt[0] = 0xFF; rsPkt[1] = 0xFF;
  rsPkt[2] = 'R';  rsPkt[3] = 'S';
  rsPkt[4] = (ssrc >> 24) & 0xFF;
  rsPkt[5] = (ssrc >> 16) & 0xFF;
  rsPkt[6] = (ssrc >> 8)  & 0xFF;
  rsPkt[7] = ssrc & 0xFF;
  rsPkt[8] = (seqNum >> 8) & 0xFF;
  rsPkt[9] = seqNum & 0xFF;
  rsPkt[10] = 0x00;
  rsPkt[11] = 0x00;
  ctrlSock.beginPacket(targetIP, ctrlPort);
  ctrlSock.write(rsPkt, sizeof(rsPkt));
  ctrlSock.endPacket();
}

void addDiscoveredMidiPeer(const String& sess, const String& host, const String& ip, uint16_t port, const String& role) {
  if (ip.length() == 0 || port == 0) return;
  for (int i = 0; i < discoveredMidiCount; i++) {
    if (discoveredMidiPeers[i].ip == ip && discoveredMidiPeers[i].port == port) {
      if (discoveredMidiPeers[i].session.length() == 0 && sess.length() > 0) discoveredMidiPeers[i].session = sess;
      if (discoveredMidiPeers[i].hostname.length() == 0 && host.length() > 0) discoveredMidiPeers[i].hostname = host;
      if (discoveredMidiPeers[i].role.length() == 0 && role.length() > 0) discoveredMidiPeers[i].role = role;
      return;
    }
  }
  if (discoveredMidiCount >= 48) return;
  discoveredMidiPeers[discoveredMidiCount].session  = sess.length() > 0 ? sess : host;
  discoveredMidiPeers[discoveredMidiCount].hostname = host;
  discoveredMidiPeers[discoveredMidiCount].ip       = ip;
  discoveredMidiPeers[discoveredMidiCount].port     = port;
  discoveredMidiPeers[discoveredMidiCount].role     = role;
  discoveredMidiCount++;
}

void runAppleMidiMdnsScan() {
  discoveredMidiCount = 0;
  String myIp = getNetworkIPStr();

  // Two-pass mDNS PTR browse catches staggered RFC 6762 responders + resolves missing A records via MDNS.queryHost
  String cachedHosts[32];
  String cachedIps[32];
  int cachedHostCount = 0;

  auto cacheHostIp = [&](const String& h, const String& ip) {
    if (h.length() == 0 || ip.length() == 0) return;
    for (int k = 0; k < cachedHostCount; k++) {
      if (cachedHosts[k].equalsIgnoreCase(h)) return;
    }
    if (cachedHostCount < 32) {
      cachedHosts[cachedHostCount] = h;
      cachedIps[cachedHostCount] = ip;
      cachedHostCount++;
    }
  };
  auto lookupHostIp = [&](const String& h) -> String {
    if (h.length() == 0) return "";
    for (int k = 0; k < cachedHostCount; k++) {
      if (cachedHosts[k].equalsIgnoreCase(h)) return cachedIps[k];
    }
    return "";
  };

  for (int pass = 0; pass < 2; pass++) {
    mdns_result_t *results = NULL;
    esp_err_t err = mdns_query_ptr("_apple-midi", "_udp", 1400, 64, &results);
    if (err == ESP_OK && results != NULL) {
      // Pass A over results: cache any IPv4 addresses already present on records
      for (mdns_result_t *r = results; r != NULL; r = r->next) {
        if (r->hostname == NULL) continue;
        for (mdns_ip_addr_t *a = r->addr; a != NULL; a = a->next) {
          if (a->addr.type == ESP_IPADDR_TYPE_V4) {
            cacheHostIp(String(r->hostname), IPAddress(a->addr.u_addr.ip4.addr).toString());
            break;
          }
        }
      }
      // Pass B: collect every service, resolving missing inline IPv4 via hostname A-query instead of dropping it
      for (mdns_result_t *r = results; r != NULL; r = r->next) {
        String hostName = (r->hostname != NULL) ? String(r->hostname) : "";
        String sessName = (r->instance_name != NULL) ? String(r->instance_name) : "";
        String ipStr = "";
        for (mdns_ip_addr_t *a = r->addr; a != NULL; a = a->next) {
          if (a->addr.type == ESP_IPADDR_TYPE_V4) {
            ipStr = IPAddress(a->addr.u_addr.ip4.addr).toString();
            break;
          }
        }
        if (ipStr.length() == 0 && hostName.length() > 0) {
          ipStr = lookupHostIp(hostName);
          if (ipStr.length() == 0) {
            String bareHost = hostName;
            bareHost.trim();
            if (bareHost.endsWith(".")) bareHost.remove(bareHost.length() - 1);
            if (bareHost.endsWith(".local") || bareHost.endsWith(".LOCAL")) {
              bareHost = bareHost.substring(0, bareHost.length() - 6);
            }
            IPAddress resolved = MDNS.queryHost(bareHost.c_str(), 450);
            if (resolved != IPAddress(0, 0, 0, 0)) {
              ipStr = resolved.toString();
              cacheHostIp(hostName, ipStr);
            }
          }
        }
        if (ipStr.length() == 0) continue;
        uint16_t p = r->port;
        if (ipStr == myIp && (p == activeRtpMidiBoundPort || p == activeMtcBoundPort)) continue;

        String roleTag = "";
        for (size_t t = 0; t < r->txt_count; t++) {
          if (r->txt[t].key != NULL && strcmp(r->txt[t].key, "role") == 0 && r->txt[t].value != NULL) {
            roleTag = String(r->txt[t].value);
          }
        }
        addDiscoveredMidiPeer(sessName, hostName, ipStr, p, roleTag);
      }
    }
    if (results != NULL) mdns_query_results_free(results);
    if (pass == 0) vTaskDelay(pdMS_TO_TICKS(40));
  }
  logger(String("[AppleMIDI] mDNS discovery complete: found ") + String(discoveredMidiCount) + " endpoint(s).", "info");
}

void registerAppleMidiMDNS() {
  // Remove previous _apple-midi._udp registrations cleanly so mode/port edits never leave stale records
  while (mdns_service_remove("_apple-midi", "_udp") == ESP_OK) {}

  if (rtpmidi_mdns_enabled && (isRTPMidi() || isMSCRTPMidi())) {
    uint16_t modePort = (uint16_t)(isMSCRTPMidi() ? msc_rtpmidi_port : rtpmidi_port);
    String inst = rtpmidi_session_name.length() > 0 ? rtpmidi_session_name : listenerDeviceName;
    mdns_txt_item_t txt[] = {
      {"role", isMSCRTPMidi() ? "msc" : "tally"},
      {"mode", operatingMode.c_str()}
    };
    if (mdns_service_add(inst.c_str(), "_apple-midi", "_udp", modePort, txt, 2) == ESP_OK) {
      logger("[mDNS] Advertised _apple-midi._udp: " + inst + " on UDP " + String(modePort), "info");
    }
  }

  if (mtc_mdns_enabled && mtc_reader_enabled) {
    String mtcInst = mtc_session_name.length() > 0 ? mtc_session_name : (listenerDeviceName + "-MTC");
    mdns_txt_item_t txt[] = {
      {"role", "mtc"},
      {"mode", "MTC_READER"}
    };
    if (mdns_service_add(mtcInst.c_str(), "_apple-midi", "_udp", (uint16_t)mtc_rtpmidi_port, txt, 2) == ESP_OK) {
      logger("[mDNS] Advertised separate MTC _apple-midi._udp: " + mtcInst + " on UDP " + String(mtc_rtpmidi_port), "info");
    }
  }
}

void startMidiReceivers() {
  if (rtpmidi_local_ssrc == 0) rtpmidi_local_ssrc = generateAppleMidiSSRC(0x41544F4D);
  if (mtc_local_ssrc == 0) mtc_local_ssrc = generateAppleMidiSSRC(0x4D544331);

  uint16_t desiredTallyPort = (isRTPMidi() || isMSCRTPMidi()) ? (uint16_t)(isMSCRTPMidi() ? msc_rtpmidi_port : rtpmidi_port) : 0;
  if (desiredTallyPort > 0) {
    if (activeRtpMidiBoundPort != desiredTallyPort) {
      rtpMidiCtrlUdp.stop();
      rtpMidiDataUdp.stop();
      rtpMidiCtrlUdp.begin(desiredTallyPort);
      rtpMidiDataUdp.begin(desiredTallyPort + 1);
      activeRtpMidiBoundPort = desiredTallyPort;
      rtpmidi_ctrl_connected = false;
      rtpmidi_data_connected = false;
      rtpmidi_session_connected = false;
      logger("[rtpMIDI] Tally/MSC receiver active on Ctrl:" + String(desiredTallyPort) + " / Data:" + String(desiredTallyPort + 1), "info");
    }
  } else if (activeRtpMidiBoundPort > 0) {
    rtpMidiCtrlUdp.stop();
    rtpMidiDataUdp.stop();
    activeRtpMidiBoundPort = 0;
    rtpmidi_ctrl_connected = false;
    rtpmidi_data_connected = false;
    rtpmidi_session_connected = false;
  }

  // Dedicated MTC receiver runs globally in ANY operating mode whenever mtc_reader_enabled == true
  bool mtcUsesOwnSocket = mtc_reader_enabled && (desiredTallyPort == 0 || (uint16_t)mtc_rtpmidi_port != desiredTallyPort);
  if (mtcUsesOwnSocket) {
    if (activeMtcBoundPort != (uint16_t)mtc_rtpmidi_port) {
      mtcCtrlUdp.stop();
      mtcDataUdp.stop();
      mtcCtrlUdp.begin((uint16_t)mtc_rtpmidi_port);
      mtcDataUdp.begin((uint16_t)mtc_rtpmidi_port + 1);
      activeMtcBoundPort = (uint16_t)mtc_rtpmidi_port;
      mtc_ctrl_connected = false;
      mtc_data_connected = false;
      mtc_session_connected = false;
      logger("[MTC rtpMIDI] Separate MTC receiver active on Ctrl:" + String(mtc_rtpmidi_port) + " / Data:" + String(mtc_rtpmidi_port + 1), "info");
    }
  } else if (activeMtcBoundPort > 0) {
    mtcCtrlUdp.stop();
    mtcDataUdp.stop();
    activeMtcBoundPort = 0;
    if (!mtc_reader_enabled) {
      mtc_ctrl_connected = false;
      mtc_data_connected = false;
      mtc_session_connected = false;
    }
  }

  registerAppleMidiMDNS();
}

void connectConfiguredMidiPeers() {
  if (!networkConnected) return;
  if ((isRTPMidi() || isMSCRTPMidi()) && rtpmidi_peer_host.length() > 0 && activeRtpMidiBoundPort > 0) {
    if (rtpmidi_session_connected && rtpmidi_peer_ip != IPAddress(0, 0, 0, 0)) {
      sendAppleMidiBye(rtpMidiDataUdp, rtpmidi_peer_ip, rtpmidi_peer_data_port, rtpmidi_local_ssrc);
      sendAppleMidiBye(rtpMidiCtrlUdp, rtpmidi_peer_ip, rtpmidi_peer_ctrl_port, rtpmidi_local_ssrc);
    }
    rtpmidi_local_ssrc = generateAppleMidiSSRC(0x41544F4D);
    rtpmidi_ctrl_connected = false;
    rtpmidi_data_connected = false;
    rtpmidi_session_connected = false;
    rtpmidi_data_in_retries = 0;
    IPAddress targetIP = resolveMidiHost(rtpmidi_peer_host);
    if (targetIP != IPAddress(0, 0, 0, 0)) {
      String sess = rtpmidi_session_name.length() > 0 ? rtpmidi_session_name : listenerDeviceName;
      rtpmidi_peer_ip = targetIP;
      rtpmidi_peer_ctrl_port = (uint16_t)rtpmidi_peer_port;
      rtpmidi_peer_data_port = (uint16_t)(rtpmidi_peer_port + 1);
      sendAppleMidiInvite(rtpMidiCtrlUdp, targetIP, (uint16_t)rtpmidi_peer_port, rtpmidi_local_ssrc, sess);
    }
  }
  if (mtc_reader_enabled && mtc_peer_host.length() > 0) {
    if (mtc_session_connected && mtc_peer_ip != IPAddress(0, 0, 0, 0)) {
      sendAppleMidiBye(mtcDataUdp, mtc_peer_ip, mtc_peer_data_port, mtc_local_ssrc);
      sendAppleMidiBye(mtcCtrlUdp, mtc_peer_ip, mtc_peer_ctrl_port, mtc_local_ssrc);
    }
    mtc_local_ssrc = generateAppleMidiSSRC(0x4D544331);
    mtc_ctrl_connected = false;
    mtc_data_connected = false;
    mtc_session_connected = false;
    mtc_data_in_retries = 0;
    mtc_ck_warmup_left = 0;
    mtc_rx_pkt_count = 0;
    mtc_rx_qf_count = 0;
    mtc_rx_sysex_count = 0;
    mtc_qframe_mask = 0;
    IPAddress targetIP = resolveMidiHost(mtc_peer_host);
    if (targetIP != IPAddress(0, 0, 0, 0)) {
      String sess = mtc_session_name.length() > 0 ? mtc_session_name : (listenerDeviceName + "-MTC");
      mtc_peer_ip = targetIP;
      mtc_peer_ctrl_port = (uint16_t)mtc_peer_port;
      mtc_peer_data_port = (uint16_t)(mtc_peer_port + 1);
      if (activeMtcBoundPort > 0) {
        sendAppleMidiInvite(mtcCtrlUdp, targetIP, (uint16_t)mtc_peer_port, mtc_local_ssrc, sess);
      } else if (activeRtpMidiBoundPort > 0 && (uint16_t)mtc_rtpmidi_port == activeRtpMidiBoundPort) {
        sendAppleMidiInvite(rtpMidiCtrlUdp, targetIP, (uint16_t)mtc_peer_port, mtc_local_ssrc, sess);
      }
    }
  }
}

bool handleAppleMidiControl(WiFiUDP& sock, WiFiUDP* dataCompanionSock, uint8_t* buf, int len, IPAddress remoteIP, uint16_t remotePort,
                            uint32_t localSSRC, const String& sessName, bool& sessionConnected, bool& ctrlConnected, bool& dataConnected,
                            String& lastSender, IPAddress& peerIp, uint16_t& peerCtrlPort, uint16_t& peerDataPort,
                            unsigned long& lastCkMs, unsigned long& lastDataInMs, uint8_t& dataInRetries, uint8_t* ckWarmupLeft, bool isDataPort) {
  if (len < 4 || buf[0] != 0xFF || buf[1] != 0xFF) return false;

  auto extractPeerName = [&]() -> String {
    if (len <= 16) return "";
    char nameBuf[49];
    int nLen = min(len - 16, 48);
    int out = 0;
    for (int k = 0; k < nLen; k++) {
      uint8_t ch = buf[16 + k];
      if (ch == 0) break;
      if (ch >= 32 && ch <= 126) nameBuf[out++] = (char)ch;
    }
    nameBuf[out] = '\0';
    String s = String(nameBuf);
    s.trim();
    return s;
  };

  if (buf[2] == 'I' && buf[3] == 'N' && len >= 16) {
    String remoteName = extractPeerName();
    uint8_t okResp[80];
    okResp[0] = 0xFF; okResp[1] = 0xFF;
    okResp[2] = 'O';  okResp[3] = 'K';
    memcpy(okResp + 4, buf + 4, 8); // Protocol Version + Initiator Token
    okResp[12] = (localSSRC >> 24) & 0xFF;
    okResp[13] = (localSSRC >> 16) & 0xFF;
    okResp[14] = (localSSRC >> 8)  & 0xFF;
    okResp[15] = localSSRC & 0xFF;
    String safeName = sessName.length() > 0 ? sessName.substring(0, 48) : listenerDeviceName;
    memcpy(okResp + 16, safeName.c_str(), safeName.length());
    okResp[16 + safeName.length()] = '\0';
    int okLen = 16 + safeName.length() + 1;
    sock.beginPacket(remoteIP, remotePort);
    sock.write(okResp, okLen);
    sock.endPacket();
    peerIp = remoteIP;
    if (!isDataPort) {
      ctrlConnected = true;
      peerCtrlPort = remotePort;
      peerDataPort = remotePort + 1;
    } else {
      dataConnected = true;
      peerDataPort = remotePort;
      if (peerCtrlPort == 0 && remotePort > 0) peerCtrlPort = remotePort - 1;
    }
    sessionConnected = (ctrlConnected && dataConnected);
    lastSender = (remoteName.length() > 0 ? (remoteName + " @ ") : String("")) + remoteIP.toString() + ":" + String(remotePort);
    lastCkMs = millis();
    logger(String("[AppleMIDI] Accepted ") + (isDataPort ? "Data" : "Ctrl") + " IN from '" + (remoteName.length() > 0 ? remoteName : remoteIP.toString()) + "' -> " + remoteIP.toString() + ":" + String(remotePort), "info");
    return true;
  } else if (buf[2] == 'O' && buf[3] == 'K' && len >= 16) {
    String remoteName = extractPeerName();
    lastSender = (remoteName.length() > 0 ? (remoteName + " @ ") : String("")) + remoteIP.toString() + ":" + String(remotePort);
    peerIp = remoteIP;
    if (!isDataPort) {
      // RFC 6295 Initiator Step 2: Control OK confirmed; now initiate Data socket (remotePort + 1)
      ctrlConnected = true;
      peerCtrlPort = remotePort;
      peerDataPort = remotePort + 1;
      dataInRetries = 0;
      lastDataInMs = millis();
      if (dataCompanionSock != nullptr) {
        sendAppleMidiInvite(*dataCompanionSock, remoteIP, peerDataPort, localSSRC, sessName);
      }
      logger(String("[AppleMIDI] Control OK from ") + lastSender + " -> inviting Data :" + String(peerDataPort), "info");
    } else {
      // RFC 6295 Step 3: Data channel locked; send initial CK0 + schedule warmup CK0s so peers compute RTT/offset fast
      dataConnected = true;
      peerDataPort = remotePort;
      if (peerCtrlPort == 0 && remotePort > 0) peerCtrlPort = remotePort - 1;
      sessionConnected = true;
      lastCkMs = millis();
      if (ckWarmupLeft != nullptr) *ckWarmupLeft = 2;
      sendAppleMidiClockSync(sock, remoteIP, remotePort, localSSRC);
      logger(String("[AppleMIDI] Data OK from ") + lastSender + " -> Session Locked & CK0 sent", "info");
    }
    return true;
  } else if (buf[2] == 'N' && buf[3] == 'O') {
    ctrlConnected = false;
    dataConnected = false;
    sessionConnected = false;
    logger(String("[AppleMIDI] Invitation rejected (NO) by ") + remoteIP.toString() + ":" + String(remotePort), "error");
    return true;
  } else if (buf[2] == 'B' && buf[3] == 'Y') {
    ctrlConnected = false;
    dataConnected = false;
    sessionConnected = false;
    logger(String("[AppleMIDI] Session ended (BY) by ") + remoteIP.toString(), "info");
    return true;
  } else if (buf[2] == 'C' && buf[3] == 'K' && len >= 36) {
    // RFC 6295 Appendix A.3: byte 4..7 = SSRC, byte 8 = count, byte 9..11 = 0, byte 12..19 = ts1, 20..27 = ts2, 28..35 = ts3
    uint8_t ckResp[36];
    memcpy(ckResp, buf, 36);
    uint8_t count = ckResp[8];
    if (count < 2) {
      ckResp[4] = (localSSRC >> 24) & 0xFF;
      ckResp[5] = (localSSRC >> 16) & 0xFF;
      ckResp[6] = (localSSRC >> 8)  & 0xFF;
      ckResp[7] = localSSRC & 0xFF;
      ckResp[8] = count + 1;
      ckResp[9] = 0; ckResp[10] = 0; ckResp[11] = 0;
      uint64_t ts10k = (uint64_t)(esp_timer_get_time() / 100ULL);
      int tsOffset = (count == 0) ? 20 : 28;
      for (int b = 0; b < 8; b++) {
        ckResp[tsOffset + b] = (uint8_t)((ts10k >> ((7 - b) * 8)) & 0xFF);
      }
      sock.beginPacket(remoteIP, remotePort);
      sock.write(ckResp, 36);
      sock.endPacket();
    }
    if (isDataPort) {
      lastCkMs = millis();
      // If peer already initiated CK on our Data port, mark Data channel active
      if (!dataConnected) {
        dataConnected = true;
        peerIp = remoteIP;
        peerDataPort = remotePort;
        if (ctrlConnected) sessionConnected = true;
      }
    }
    return true;
  }
  return true;
}

void extractMidiPayloadRange(uint8_t* buf, int len, int& startIdx, int& endIdx, bool& isRtp, uint8_t* outCmdHdr, uint16_t* outSeq) {
  // RFC 6295 RTP-MIDI packet: V=2 (0x80), dynamic PT (96..127, typically 97 = 0x61), 12-byte RTP header + optional CSRC/ext + MIDI Command Section
  uint8_t pt = (len >= 2) ? (buf[1] & 0x7F) : 0;
  if (len >= 13 && (buf[0] & 0xC0) == 0x80 && pt >= 96 && pt <= 127) {
    isRtp = true;
    if (outSeq != nullptr) *outSeq = ((uint16_t)buf[2] << 8) | buf[3];
    int csrcCount = buf[0] & 0x0F;
    int idx = 12 + csrcCount * 4;
    if ((buf[0] & 0x10) != 0) { // Optional RFC 3550 Header Extension (X bit)
      if (idx + 4 > len) { startIdx = len; endIdx = len; return; }
      uint16_t extWords = ((uint16_t)buf[idx + 2] << 8) | buf[idx + 3];
      idx += 4 + (int)extWords * 4;
    }
    if (idx >= len) { startIdx = len; endIdx = len; return; }

    // RFC 6295 Section 3.1 MIDI Command Section header:
    // Bit 7 (0x80): B = long 2-byte header, Bit 6 (0x40): J = Recovery Journal follows MIDI list,
    // Bit 5 (0x20): Z = Delta-Time precedes first MIDI command, Bit 4 (0x10): P = Phantom status
    uint8_t cmdHdr = buf[idx];
    if (outCmdHdr != nullptr) *outCmdHdr = cmdHdr;
    bool longHdr = (cmdHdr & 0x80) != 0;
    bool hasFirstDelta = (cmdHdr & 0x20) != 0;
    int midiLen = 0;
    if (longHdr) {
      if (idx + 1 >= len) { startIdx = len; endIdx = len; return; }
      midiLen = ((cmdHdr & 0x0F) << 8) | buf[idx + 1];
      idx += 2;
    } else {
      midiLen = cmdHdr & 0x0F;
      idx += 1;
    }
    endIdx = min(len, idx + midiLen);
    if (midiLen == 0 || idx >= endIdx) { startIdx = endIdx; return; }
    if (hasFirstDelta) {
      while (idx < endIdx && (buf[idx] & 0x80) != 0) idx++;
      if (idx < endIdx) idx++;
    }
    startIdx = idx;
    return;
  }
  isRtp = false;
  if (outCmdHdr != nullptr) *outCmdHdr = 0;
  startIdx = 0;
  endIdx = len; // Raw MIDI-over-UDP fallback
}

int extractMidiPayloadOffset(uint8_t* buf, int len) {
  int startIdx = 0, endIdx = len;
  bool isRtp = false;
  extractMidiPayloadRange(buf, len, startIdx, endIdx, isRtp);
  return startIdx;
}

void parseMtcMidiBytes(uint8_t* buf, int endIdx, int startIdx, bool isRtp, uint8_t cmdHdr, uint8_t* sessionRunningStatus) {
  // RFC 6295 Bit 4 (0x10) P=1 means first command reuses previous packet's running status
  uint8_t runningStatus = (isRtp && (cmdHdr & 0x10) != 0 && sessionRunningStatus != nullptr) ? *sessionRunningStatus : 0;
  int i = startIdx;
  while (i < endIdx) {
    uint8_t b = buf[i];
    bool parsedCmd = false;

    if (b == 0xF1 && i + 1 < endIdx) {
      // MTC Quarter-Frame Message (0xF1 <piece<<4 | nibble>)
      runningStatus = 0;
      mtc_rx_qf_count++;
      uint8_t qData = buf[i + 1];
      uint8_t piece = (qData >> 4) & 0x07;
      uint8_t val = qData & 0x0F;
      if (lastMTCTime > 0 && (millis() - lastMTCTime > 2500)) {
        mtc_qframe_mask = 0;
      }
      mtc_qframe_pieces[piece] = val;
      mtc_qframe_mask |= (1 << piece);
      bool completeForward = (piece == 7 && mtc_qframe_mask == 0xFF);
      bool completeReverse = (piece == 0 && mtc_prev_qpiece == 1 && mtc_qframe_mask == 0xFF);
      mtc_prev_qpiece = piece;
      if (completeForward || completeReverse) {
        int frames  = mtc_qframe_pieces[0] | (mtc_qframe_pieces[1] << 4);
        int seconds = mtc_qframe_pieces[2] | (mtc_qframe_pieces[3] << 4);
        int minutes = mtc_qframe_pieces[4] | (mtc_qframe_pieces[5] << 4);
        int hours   = mtc_qframe_pieces[6] | ((mtc_qframe_pieces[7] & 0x01) << 4);
        mtc_fps_type = (mtc_qframe_pieces[7] >> 1) & 0x03;
        char tcBuf[16];
        snprintf(tcBuf, sizeof(tcBuf), "%02d:%02d:%02d:%02d", hours, minutes, seconds, frames);
        bool firstLock = (mtc_timecode_str == "--:--:--:--");
        String newTc = String(tcBuf);
        if (newTc != mtc_timecode_str) {
          mtc_timecode_str = newTc;
          mtcDisplayDirty = true;
        }
        lastMTCTime = millis();
        if (firstLock) {
          mtcDisplayDirty = true;
          wakeDisplayFromDim();
          logger("[MTC] Locked SMPTE Quarter-Frame Timecode: " + mtc_timecode_str, "info");
        }
      }
      i += 2;
      parsedCmd = true;
    } else if (b == 0xF0) {
      runningStatus = 0;
      int sysexEnd = i + 1;
      while (sysexEnd < endIdx && buf[sysexEnd] != 0xF7) sysexEnd++;
      if (i + 8 < endIdx && buf[i + 1] == 0x7F && buf[i + 3] == 0x01 && buf[i + 4] == 0x01) {
        // MTC Full-Frame SysEx Message: F0 7F <chan> 01 01 hr mn sc fr F7
        mtc_rx_sysex_count++;
        int hours   = buf[i + 5] & 0x1F;
        mtc_fps_type = (buf[i + 5] >> 5) & 0x03;
        int minutes = buf[i + 6];
        int seconds = buf[i + 7];
        int frames  = buf[i + 8];
        mtc_qframe_mask = 0xFF;
        char tcBuf[16];
        snprintf(tcBuf, sizeof(tcBuf), "%02d:%02d:%02d:%02d", hours, minutes, seconds, frames);
        bool firstLock = (mtc_timecode_str == "--:--:--:--");
        String newTc = String(tcBuf);
        if (newTc != mtc_timecode_str) {
          mtc_timecode_str = newTc;
          mtcDisplayDirty = true;
        }
        lastMTCTime = millis();
        if (firstLock) {
          mtcDisplayDirty = true;
          wakeDisplayFromDim();
          logger("[MTC] Locked SMPTE Full-Frame Timecode: " + mtc_timecode_str, "info");
        }
      }
      i = (sysexEnd < endIdx) ? (sysexEnd + 1) : endIdx;
      parsedCmd = true;
    } else if ((b & 0x80) != 0 && b < 0xF0) {
      runningStatus = b;
      int dataBytes = ((b & 0xF0) == 0xC0 || (b & 0xF0) == 0xD0) ? 1 : 2;
      i = min(endIdx, i + 1 + dataBytes);
      parsedCmd = true;
    } else if (b == 0xF2) {
      runningStatus = 0;
      i = min(endIdx, i + 3);
      parsedCmd = true;
    } else if (b == 0xF3) {
      runningStatus = 0;
      i = min(endIdx, i + 2);
      parsedCmd = true;
    } else if (b >= 0xF4 && b <= 0xF7) {
      runningStatus = 0;
      i += 1;
      parsedCmd = true;
    } else if (b >= 0xF8) {
      // System Real-Time (1 byte, does not cancel running status)
      i += 1;
      parsedCmd = true;
    } else if ((runningStatus & 0xF0) >= 0x80 && (runningStatus & 0xF0) < 0xF0) {
      int dataBytes = ((runningStatus & 0xF0) == 0xC0 || (runningStatus & 0xF0) == 0xD0) ? 1 : 2;
      i = min(endIdx, i + dataBytes);
      parsedCmd = true;
    } else {
      i += 1;
    }

    // RFC 6295 separates consecutive commands inside the MIDI command list with a VLQ delta-time
    if (isRtp && parsedCmd && i < endIdx) {
      while (i < endIdx && (buf[i] & 0x80) != 0) i++;
      if (i < endIdx) i++;
    }
  }
  if (sessionRunningStatus != nullptr) *sessionRunningStatus = runningStatus;
}

void parseTallyMidiBytes(uint8_t* buf, int endIdx, int startIdx) {
  int targetCh = (rtpmidi_channel == 0) ? -1 : (rtpmidi_channel - 1);

  for (int i = startIdx; i < endIdx; i++) {
    uint8_t b = buf[i];
    if ((b & 0x80) != 0 && b < 0xF0) {
      uint8_t cmd = b & 0xF0;
      uint8_t ch = b & 0x0F;

      if (targetCh == -1 || ch == targetCh) {
        if (cmd == 0x90 && i + 2 < endIdx) {
          int note = buf[i + 1];
          int vel  = buf[i + 2];
          bool on = (vel > 0);
          if (rtpmidi_trigger_type == 0) {
            if (note == rtpmidi_num_red)       midi_active_red = on;
            if (note == rtpmidi_num_flash_red) midi_active_flash_red = on;
            if (note == rtpmidi_num_green)     midi_active_green = on;
            if (note == rtpmidi_num_yellow)    midi_active_yellow = on;
            if (note == rtpmidi_num_blue)      midi_active_blue = on;
            if (note == rtpmidi_num_white)     midi_active_white = on;
          }
          i += 2;
        } else if (cmd == 0x80 && i + 2 < endIdx) {
          int note = buf[i + 1];
          if (rtpmidi_trigger_type == 0) {
            if (note == rtpmidi_num_red)       midi_active_red = false;
            if (note == rtpmidi_num_flash_red) midi_active_flash_red = false;
            if (note == rtpmidi_num_green)     midi_active_green = false;
            if (note == rtpmidi_num_yellow)    midi_active_yellow = false;
            if (note == rtpmidi_num_blue)      midi_active_blue = false;
            if (note == rtpmidi_num_white)     midi_active_white = false;
          }
          i += 2;
        } else if (cmd == 0xB0 && i + 2 < endIdx) {
          int ccNum = buf[i + 1];
          int ccVal = buf[i + 2];
          bool on = (ccVal >= 64);
          if (rtpmidi_trigger_type == 1) {
            if (ccNum == rtpmidi_num_red)       midi_active_red = on;
            if (ccNum == rtpmidi_num_flash_red) midi_active_flash_red = on;
            if (ccNum == rtpmidi_num_green)     midi_active_green = on;
            if (ccNum == rtpmidi_num_yellow)    midi_active_yellow = on;
            if (ccNum == rtpmidi_num_blue)      midi_active_blue = on;
            if (ccNum == rtpmidi_num_white)     midi_active_white = on;
          }
          i += 2;
        } else if (cmd == 0xC0 && i + 1 < endIdx) {
          int pcNum = buf[i + 1];
          if (rtpmidi_trigger_type == 2) {
            midi_active_red       = (pcNum == rtpmidi_num_red);
            midi_active_flash_red = (pcNum == rtpmidi_num_flash_red);
            midi_active_green     = (pcNum == rtpmidi_num_green);
            midi_active_yellow    = (pcNum == rtpmidi_num_yellow);
            midi_active_blue      = (pcNum == rtpmidi_num_blue);
            midi_active_white     = (pcNum == rtpmidi_num_white);
          }
          i += 1;
        }
      }
    }
  }
  evaluateRTPMidiState();
}

void processRTPMidiPacket(uint8_t* buf, int len, IPAddress remoteIP, uint16_t remotePort) {
  int startIdx = 0, endIdx = len;
  bool isRtp = false;
  extractMidiPayloadRange(buf, len, startIdx, endIdx, isRtp);
  if (startIdx < endIdx) parseTallyMidiBytes(buf, endIdx, startIdx);
}

void processTallyMidiReceivers() {
  if (activeRtpMidiBoundPort == 0) return;
  if (rtpmidi_local_ssrc == 0) rtpmidi_local_ssrc = generateAppleMidiSSRC(0x41544F4D);
  uint8_t buf[1460];
  String sess = rtpmidi_session_name.length() > 0 ? rtpmidi_session_name : listenerDeviceName;

  // Control Port (e.g. 5004)
  int pktSize = rtpMidiCtrlUdp.parsePacket();
  while (pktSize > 0) {
    int len = rtpMidiCtrlUdp.read(buf, sizeof(buf));
    if (len > 0) {
      handleAppleMidiControl(rtpMidiCtrlUdp, &rtpMidiDataUdp, buf, len, rtpMidiCtrlUdp.remoteIP(), rtpMidiCtrlUdp.remotePort(),
                             rtpmidi_local_ssrc, sess, rtpmidi_session_connected, rtpmidi_ctrl_connected, rtpmidi_data_connected,
                             rtpmidi_last_sender, rtpmidi_peer_ip, rtpmidi_peer_ctrl_port, rtpmidi_peer_data_port,
                             rtpmidi_last_ck_ms, rtpmidi_last_data_in_ms, rtpmidi_data_in_retries, nullptr, false);
    }
    pktSize = rtpMidiCtrlUdp.parsePacket();
  }

  // Data Port (e.g. 5005)
  pktSize = rtpMidiDataUdp.parsePacket();
  while (pktSize > 0) {
    int len = rtpMidiDataUdp.read(buf, sizeof(buf));
    if (len > 0) {
      if (!handleAppleMidiControl(rtpMidiDataUdp, nullptr, buf, len, rtpMidiDataUdp.remoteIP(), rtpMidiDataUdp.remotePort(),
                                  rtpmidi_local_ssrc, sess, rtpmidi_session_connected, rtpmidi_ctrl_connected, rtpmidi_data_connected,
                                  rtpmidi_last_sender, rtpmidi_peer_ip, rtpmidi_peer_ctrl_port, rtpmidi_peer_data_port,
                                  rtpmidi_last_ck_ms, rtpmidi_last_data_in_ms, rtpmidi_data_in_retries, nullptr, true)) {
        if (isMSCRTPMidi()) {
          processMSCRTPMidiPacket(buf, len, rtpMidiDataUdp.remoteIP(), rtpMidiDataUdp.remotePort());
        } else {
          processRTPMidiPacket(buf, len, rtpMidiDataUdp.remoteIP(), rtpMidiDataUdp.remotePort());
        }
        int startIdx = 0, endIdx = len;
        bool isRtp = false;
        uint8_t cmdHdr = 0;
        uint16_t seq = 0;
        extractMidiPayloadRange(buf, len, startIdx, endIdx, isRtp, &cmdHdr, &seq);
        if (isRtp) {
          rtpmidi_last_seq = seq;
          rtpmidi_rs_pending = true;
        }
        // Fallback if user intentionally matched MTC port to active tally port
        if (mtc_reader_enabled && activeMtcBoundPort == 0 && startIdx < endIdx) {
          mtc_rx_pkt_count++;
          parseMtcMidiBytes(buf, endIdx, startIdx, isRtp, cmdHdr, &rtpmidi_running_status);
        }
      }
    }
    pktSize = rtpMidiDataUdp.parsePacket();
  }

  // Retry Data IN if Control OK succeeded but Data OK hasn't responded yet
  if (rtpmidi_ctrl_connected && !rtpmidi_data_connected && rtpmidi_peer_ip != IPAddress(0, 0, 0, 0) &&
      rtpmidi_data_in_retries < 5 && (millis() - rtpmidi_last_data_in_ms >= 1200UL)) {
    rtpmidi_last_data_in_ms = millis();
    rtpmidi_data_in_retries++;
    sendAppleMidiInvite(rtpMidiDataUdp, rtpmidi_peer_ip, rtpmidi_peer_data_port, rtpmidi_local_ssrc, sess);
  }

  // Periodic AppleMIDI RS Receiver Feedback (250ms) + CK0 keepalive (10s)
  if (rtpmidi_rs_pending && rtpmidi_peer_ip != IPAddress(0, 0, 0, 0) && (millis() - rtpmidi_last_rs_ms >= 250UL)) {
    rtpmidi_rs_pending = false;
    rtpmidi_last_rs_ms = millis();
    sendAppleMidiReceiverFeedback(rtpMidiCtrlUdp, rtpmidi_peer_ip, rtpmidi_peer_ctrl_port, rtpmidi_local_ssrc, rtpmidi_last_seq);
  }
  if (rtpmidi_data_connected && rtpmidi_peer_ip != IPAddress(0, 0, 0, 0) && (millis() - rtpmidi_last_ck_ms >= 10000UL)) {
    rtpmidi_last_ck_ms = millis();
    sendAppleMidiClockSync(rtpMidiDataUdp, rtpmidi_peer_ip, rtpmidi_peer_data_port, rtpmidi_local_ssrc);
  }
}

void processMtcMidiReceivers() {
  if (!mtc_reader_enabled || activeMtcBoundPort == 0) {
    if (mtcDisplayDirty && (millis() - lastMtcRenderMs >= 35UL)) {
      mtcDisplayDirty = false;
      lastMtcRenderMs = millis();
      if (currentScreen == 0) renderScreen();
    }
    return;
  }
  if (mtc_local_ssrc == 0) mtc_local_ssrc = generateAppleMidiSSRC(0x4D544331);
  uint8_t buf[1460];
  String sess = mtc_session_name.length() > 0 ? mtc_session_name : (listenerDeviceName + "-MTC");

  // Dedicated MTC Control Port (e.g. 5006)
  int pktSize = mtcCtrlUdp.parsePacket();
  while (pktSize > 0) {
    int len = mtcCtrlUdp.read(buf, sizeof(buf));
    if (len > 0) {
      handleAppleMidiControl(mtcCtrlUdp, &mtcDataUdp, buf, len, mtcCtrlUdp.remoteIP(), mtcCtrlUdp.remotePort(),
                             mtc_local_ssrc, sess, mtc_session_connected, mtc_ctrl_connected, mtc_data_connected,
                             mtc_last_sender, mtc_peer_ip, mtc_peer_ctrl_port, mtc_peer_data_port,
                             mtc_last_ck_ms, mtc_last_data_in_ms, mtc_data_in_retries, &mtc_ck_warmup_left, false);
    }
    pktSize = mtcCtrlUdp.parsePacket();
  }

  // Dedicated MTC Data Port (e.g. 5007)
  pktSize = mtcDataUdp.parsePacket();
  while (pktSize > 0) {
    int len = mtcDataUdp.read(buf, sizeof(buf));
    if (len > 0) {
      if (!handleAppleMidiControl(mtcDataUdp, nullptr, buf, len, mtcDataUdp.remoteIP(), mtcDataUdp.remotePort(),
                                  mtc_local_ssrc, sess, mtc_session_connected, mtc_ctrl_connected, mtc_data_connected,
                                  mtc_last_sender, mtc_peer_ip, mtc_peer_ctrl_port, mtc_peer_data_port,
                                  mtc_last_ck_ms, mtc_last_data_in_ms, mtc_data_in_retries, &mtc_ck_warmup_left, true)) {
        mtc_rx_pkt_count++;
        int startIdx = 0, endIdx = len;
        bool isRtp = false;
        uint8_t cmdHdr = 0;
        uint16_t seq = 0;
        extractMidiPayloadRange(buf, len, startIdx, endIdx, isRtp, &cmdHdr, &seq);
        if (isRtp) {
          mtc_last_seq = seq;
          mtc_rs_pending = true;
          if (mtc_peer_ip == IPAddress(0, 0, 0, 0)) mtc_peer_ip = mtcDataUdp.remoteIP();
        }
        // Record compact header telemetry & log first few MIDI packets to Serial for instant wire diagnosis
        if (mtc_rx_pkt_count <= 5 || (mtc_rx_pkt_count % 250 == 1)) {
          char hexSnap[48];
          int pos = 0;
          int lim = min(len, 18);
          for (int k = 0; k < lim && pos < 42; k++) {
            pos += snprintf(hexSnap + pos, sizeof(hexSnap) - pos, "%02X ", buf[k]);
          }
          mtc_last_rtp_diag = String(isRtp ? "RTP " : "RAW ") + "L=" + String(len) + " [" + String(startIdx) + ".." + String(endIdx) + ") H=" + String(hexSnap);
          if (mtc_rx_pkt_count <= 5) {
            logger("[MTC RX #" + String(mtc_rx_pkt_count) + "] " + mtc_last_rtp_diag, "info");
          }
        }
        if (startIdx < endIdx) {
          parseMtcMidiBytes(buf, endIdx, startIdx, isRtp, cmdHdr, &mtc_running_status);
        }
      }
    }
    pktSize = mtcDataUdp.parsePacket();
  }

  // Deferred LCD refresh (~28 Hz max) AFTER full UDP socket drain so SPI transfers never cause LwIP queue drops
  if (mtcDisplayDirty && currentScreen == 0 && (millis() - lastMtcRenderMs >= 35UL)) {
    mtcDisplayDirty = false;
    lastMtcRenderMs = millis();
    renderScreen();
  }

  // Retry Data IN automatically if Control OK succeeded but Data OK packet was missed or delayed
  if (mtc_ctrl_connected && !mtc_data_connected && mtc_peer_ip != IPAddress(0, 0, 0, 0) &&
      mtc_data_in_retries < 5 && (millis() - mtc_last_data_in_ms >= 1200UL)) {
    mtc_last_data_in_ms = millis();
    mtc_data_in_retries++;
    sendAppleMidiInvite(mtcDataUdp, mtc_peer_ip, mtc_peer_data_port, mtc_local_ssrc, sess);
  }

  // Send RFC 6295 RS Receiver Feedback on Control port every 250ms while streaming (keeps Logic/HAPI journals clean!)
  if (mtc_rs_pending && mtc_peer_ip != IPAddress(0, 0, 0, 0) && (millis() - mtc_last_rs_ms >= 250UL)) {
    mtc_rs_pending = false;
    mtc_last_rs_ms = millis();
    sendAppleMidiReceiverFeedback(mtcCtrlUdp, mtc_peer_ip, mtc_peer_ctrl_port, mtc_local_ssrc, mtc_last_seq);
  }

  // Fast initial CK0 warmup (1.2s) then 10s CK0 keepalive on Data port
  unsigned long ckInterval = (mtc_ck_warmup_left > 0) ? 1200UL : 10000UL;
  if (mtc_data_connected && mtc_peer_ip != IPAddress(0, 0, 0, 0) && (millis() - mtc_last_ck_ms >= ckInterval)) {
    mtc_last_ck_ms = millis();
    if (mtc_ck_warmup_left > 0) mtc_ck_warmup_left--;
    sendAppleMidiClockSync(mtcDataUdp, mtc_peer_ip, mtc_peer_data_port, mtc_local_ssrc);
  }

  // Periodic 15s auto-reinvite if configured peer has not locked Ctrl+Data yet (e.g. peer booted after AtomS3R)
  static unsigned long lastMtcAutoReinviteMs = 0;
  if (networkConnected && mtc_peer_host.length() > 0 && !mtc_data_connected &&
      (millis() - lastMtcAutoReinviteMs >= 15000UL)) {
    lastMtcAutoReinviteMs = millis();
    if (!mtc_ctrl_connected || mtc_data_in_retries >= 5) {
      IPAddress targetIP = mtc_peer_ip;
      if (targetIP == IPAddress(0, 0, 0, 0)) {
        if (!targetIP.fromString(mtc_peer_host)) {
          targetIP = resolveMidiHost(mtc_peer_host);
        }
      }
      if (targetIP != IPAddress(0, 0, 0, 0)) {
        mtc_peer_ip = targetIP;
        mtc_peer_ctrl_port = (uint16_t)mtc_peer_port;
        mtc_peer_data_port = (uint16_t)(mtc_peer_port + 1);
        mtc_ctrl_connected = false;
        mtc_data_connected = false;
        mtc_session_connected = false;
        mtc_data_in_retries = 0;
        sendAppleMidiInvite(mtcCtrlUdp, mtc_peer_ip, mtc_peer_ctrl_port, mtc_local_ssrc, sess);
      }
    }
  }
}

// Evaluate rtpMIDI Priority: Red > Flashing Red > Green > Yellow > Blue > White > Off
void evaluateRTPMidiState() {
  if (midi_active_red) {
    actualType = "\"program\"";
    actualColor = "#FF0000";
  } else if (midi_active_flash_red) {
    actualType = "\"flashred\"";
    actualColor = "#FF0000";
  } else if (midi_active_green) {
    actualType = "\"preview\"";
    actualColor = "#00FF00";
  } else if (midi_active_yellow) {
    actualType = "\"yellow\"";
    actualColor = "#FFFF00";
  } else if (midi_active_blue) {
    actualType = "\"blue\"";
    actualColor = "#0088FF";
  } else if (midi_active_white) {
    actualType = "\"white\"";
    actualColor = "#FFFFFF";
  } else {
    actualType = "";
    actualColor = "";
  }
  renderScreen();
}

// Evaluate sACN DMX Color Priority: Red > Green > Yellow > Blue > Purple > Orange > Off
void evaluateSACNState() {
  if (taStateMutex != NULL && xSemaphoreTake(taStateMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
    if (sacn_active_red) {
      actualType = "\"program\"";
      actualColor = "#FF0000";
    } else if (sacn_active_green) {
      actualType = "\"preview\"";
      actualColor = "#00FF00";
    } else if (sacn_active_yellow) {
      actualType = "\"yellow\"";
      actualColor = "#FFFF00";
    } else if (sacn_active_blue) {
      actualType = "\"blue\"";
      actualColor = "#0088FF";
    } else if (sacn_active_purple) {
      actualType = "\"purple\"";
      actualColor = "#A855F7";
    } else if (sacn_active_orange) {
      actualType = "\"orange\"";
      actualColor = "#FF8800";
    } else {
      actualType = "";
      actualColor = "";
    }
    xSemaphoreGive(taStateMutex);
  } else {
    if (sacn_active_red) {
      actualType = "\"program\"";
      actualColor = "#FF0000";
    } else if (sacn_active_green) {
      actualType = "\"preview\"";
      actualColor = "#00FF00";
    } else if (sacn_active_yellow) {
      actualType = "\"yellow\"";
      actualColor = "#FFFF00";
    } else if (sacn_active_blue) {
      actualType = "\"blue\"";
      actualColor = "#0088FF";
    } else if (sacn_active_purple) {
      actualType = "\"purple\"";
      actualColor = "#A855F7";
    } else if (sacn_active_orange) {
      actualType = "\"orange\"";
      actualColor = "#FF8800";
    } else {
      actualType = "";
      actualColor = "";
    }
  }
  renderScreen();
}

// Parse ANSI E1.31 (Streaming ACN) DMX over IP packet
void processSACNPacket(uint8_t* buf, int len) {
  if (len < 127) return;
  // Validate E1.31 Root Layer Preamble (0x0010) & ACN Packet Identifier "ASC-E1.17\0\0\0"
  if (buf[0] != 0x00 || buf[1] != 0x10) return;
  static const uint8_t acnId[12] = { 'A', 'S', 'C', '-', 'E', '1', '.', '1', '7', 0x00, 0x00, 0x00 };
  if (memcmp(buf + 4, acnId, 12) != 0) return;

  // Root Vector == 0x00000004 (VECTOR_ROOT_E131_DATA) & Framing Vector == 0x00000002
  if (buf[18] != 0x00 || buf[19] != 0x00 || buf[20] != 0x00 || buf[21] != 0x04) return;
  if (buf[40] != 0x00 || buf[41] != 0x00 || buf[42] != 0x00 || buf[43] != 0x02) return;

  // Universe check (big-endian bytes 113..114)
  uint16_t pktUni = ((uint16_t)buf[113] << 8) | buf[114];
  if ((int)pktUni != sacn_universe) return;

  // DMP Vector == 0x02 & DMX Start Code == 0x00
  if (buf[117] != 0x02) return;
  if (buf[125] != 0x00) return;

  char srcBuf[65];
  memcpy(srcBuf, buf + 44, 64);
  srcBuf[64] = '\0';
  String newSrc = String(srcBuf);
  newSrc.trim();
  String newSrcIp = udp.remoteIP().toString();
  bool srcChanged = (newSrc.length() > 0 && newSrc != sacn_source_name) || (newSrcIp.length() > 0 && newSrcIp != sacn_source_ip);
  if (newSrc.length() > 0) sacn_source_name = newSrc;
  if (newSrcIp.length() > 0 && newSrcIp != "0.0.0.0") sacn_source_ip = newSrcIp;

  // Stream_Terminated bit (Options byte 112 bit 6) clears active DMX state cleanly
  bool streamTerminated = (buf[112] & 0x40) != 0;
  int dmxSlots = len - 126;
  if (dmxSlots > 512) dmxSlots = 512;

  auto readDmx = [&](int ch) -> uint8_t {
    if (streamTerminated || ch < 1 || ch > dmxSlots || ch > 512) return 0;
    return buf[125 + ch];
  };

  int thr = constrain(sacn_threshold, 1, 255);
  sacn_val_red    = readDmx(sacn_ch_red);
  sacn_val_green  = readDmx(sacn_ch_green);
  sacn_val_yellow = readDmx(sacn_ch_yellow);
  sacn_val_blue   = readDmx(sacn_ch_blue);
  sacn_val_purple = readDmx(sacn_ch_purple);
  sacn_val_orange = readDmx(sacn_ch_orange);

  bool nextRed    = (sacn_ch_red > 0 && sacn_val_red >= thr);
  bool nextGreen  = (sacn_ch_green > 0 && sacn_val_green >= thr);
  bool nextYellow = (sacn_ch_yellow > 0 && sacn_val_yellow >= thr);
  bool nextBlue   = (sacn_ch_blue > 0 && sacn_val_blue >= thr);
  bool nextPurple = (sacn_ch_purple > 0 && sacn_val_purple >= thr);
  bool nextOrange = (sacn_ch_orange > 0 && sacn_val_orange >= thr);

  bool stateChanged = (nextRed != sacn_active_red || nextGreen != sacn_active_green ||
                       nextYellow != sacn_active_yellow || nextBlue != sacn_active_blue ||
                       nextPurple != sacn_active_purple || nextOrange != sacn_active_orange);

  sacn_active_red    = nextRed;
  sacn_active_green  = nextGreen;
  sacn_active_yellow = nextYellow;
  sacn_active_blue   = nextBlue;
  sacn_active_purple = nextPurple;
  sacn_active_orange = nextOrange;

  if (stateChanged || srcChanged) {
    evaluateSACNState();
  }
}

// Compute ANSI E1.31 sACN Multicast Group IP for Universe 1..63999 (239.255.Hi.Lo)
String computeSacnMulticast(int uni) {
  int u = constrain(uni, 1, 63999);
  IPAddress mcast(239, 255, (u >> 8) & 0xFF, u & 0xFF);
  return mcast.toString();
}

void addDiscoveredDmxConsole(const String& proto, const String& name, const String& ip, uint16_t port, int artnetPortAddr, int uni) {
  int u = constrain(uni, 1, 63999);
  for (int i = 0; i < discoveredConsoleCount; i++) {
    if (discoveredConsoles[i].ip == ip && discoveredConsoles[i].protocol == proto) {
      if (name.length() > 0 && (discoveredConsoles[i].name.length() == 0 || discoveredConsoles[i].name == "Art-Net Node")) {
        discoveredConsoles[i].name = name;
      }
      for (int j = 0; j < discoveredConsoles[i].universeCount; j++) {
        if (discoveredConsoles[i].universes[j] == u) return;
      }
      if (discoveredConsoles[i].universeCount < 8) {
        discoveredConsoles[i].universes[discoveredConsoles[i].universeCount++] = u;
      }
      return;
    }
  }
  if (discoveredConsoleCount >= MAX_DISCOVERED_DMX_CONSOLES) return;
  DiscoveredDmxConsole& c = discoveredConsoles[discoveredConsoleCount++];
  c.protocol = proto;
  c.name = name.length() > 0 ? name : (proto + " Console");
  c.ip = ip;
  c.port = port;
  c.artnetPortAddr = artnetPortAddr;
  c.universes[0] = u;
  c.universeCount = 1;
}

// Start non-blocking Core 1 discovery scan using Art-Net ArtPoll (UDP 6454) + E1.31 Universe Discovery (239.255.250.214:5568)
void startSacnArtnetScan() {
  if (!networkConnected) {
    sacnArtnetScanActive = false;
    return;
  }
  discoveredConsoleCount = 0;
  artnetScanUdp.stop();
  sacnDiscUdp.stop();

  // Temporarily release main E1.31 UDP 5568 socket if active so E1.31 Discovery (239.255.250.214:5568) joins cleanly
  if (isSACN() && udpStarted && sacn_port == 5568) {
    udp.stop();
    udpStarted = false;
    sacnWasListeningBeforeScan = true;
  } else {
    sacnWasListeningBeforeScan = false;
  }

  artnetScanUdp.begin(6454);
  if (!sacnDiscUdp.beginMulticast(IPAddress(239, 255, 250, 214), 5568)) {
    sacnDiscUdp.begin(5568);
  }

  // Build 14-byte Art-Net ArtPoll Packet (OpCode 0x2000, ProtVer 14)
  static const uint8_t artPollPkt[14] = {
    'A', 'r', 't', '-', 'N', 'e', 't', 0x00,
    0x00, 0x20, // OpPoll (0x2000 little-endian)
    0x00, 0x0E, // ProtVer 14
    0x02,       // Flags (send ArtPollReply on change)
    0x10        // DiagPriority low
  };

  // Send ArtPoll to limited broadcast (255.255.255.255) and subnet directed broadcast
  artnetScanUdp.beginPacket(IPAddress(255, 255, 255, 255), 6454);
  artnetScanUdp.write(artPollPkt, sizeof(artPollPkt));
  artnetScanUdp.endPacket();

  if (isEthernetActive()) {
    IPAddress lip = ETH.localIP();
    IPAddress mask = ETH.subnetMask();
    IPAddress bcast((lip[0] & mask[0]) | (~mask[0] & 0xFF),
                    (lip[1] & mask[1]) | (~mask[1] & 0xFF),
                    (lip[2] & mask[2]) | (~mask[2] & 0xFF),
                    (lip[3] & mask[3]) | (~mask[3] & 0xFF));
    if (bcast != IPAddress(255, 255, 255, 255)) {
      artnetScanUdp.beginPacket(bcast, 6454);
      artnetScanUdp.write(artPollPkt, sizeof(artPollPkt));
      artnetScanUdp.endPacket();
    }
  } else if (WiFi.status() == WL_CONNECTED) {
    IPAddress lip = WiFi.localIP();
    IPAddress mask = WiFi.subnetMask();
    IPAddress bcast((lip[0] & mask[0]) | (~mask[0] & 0xFF),
                    (lip[1] & mask[1]) | (~mask[1] & 0xFF),
                    (lip[2] & mask[2]) | (~mask[2] & 0xFF),
                    (lip[3] & mask[3]) | (~mask[3] & 0xFF));
    if (bcast != IPAddress(255, 255, 255, 255)) {
      artnetScanUdp.beginPacket(bcast, 6454);
      artnetScanUdp.write(artPollPkt, sizeof(artPollPkt));
      artnetScanUdp.endPacket();
    }
  }

  // If we recently received a live E1.31 sender on the active universe, include it immediately
  if (sacn_source_ip.length() > 0 && sacn_source_ip != "0.0.0.0") {
    addDiscoveredDmxConsole("sACN", sacn_source_name.length() > 0 ? sacn_source_name : "Active sACN Source",
                            sacn_source_ip, (uint16_t)sacn_port, -1, sacn_universe);
  }

  sacnArtnetScanActive = true;
  sacnArtnetScanStartMs = millis();
  logger("[sACN/Art-Net] Sent ArtPoll (UDP 6454) & joined E1.31 Discovery (239.255.250.214:5568)...", "info");
}

void processSacnArtnetScan() {
  if (!sacnArtnetScanActive) return;

  uint8_t rxBuf[640];
  int pkt = 0;

  // 1. Drain ArtPollReply packets on UDP 6454
  int maxPoll = 6;
  while (maxPoll-- > 0 && (pkt = artnetScanUdp.parsePacket()) > 0) {
    int len = artnetScanUdp.read(rxBuf, min(pkt, (int)sizeof(rxBuf)));
    if (len >= 207 && memcmp(rxBuf, "Art-Net\0", 8) == 0 && rxBuf[8] == 0x00 && rxBuf[9] == 0x21) {
      IPAddress srcIp = artnetScanUdp.remoteIP();
      if ((uint32_t)srcIp == 0) {
        srcIp = IPAddress(rxBuf[10], rxBuf[11], rxBuf[12], rxBuf[13]);
      }
      String ipStr = srcIp.toString();

      char shortBuf[19];
      memcpy(shortBuf, rxBuf + 26, 18);
      shortBuf[18] = '\0';
      char longBuf[65];
      memcpy(longBuf, rxBuf + 44, 64);
      longBuf[64] = '\0';
      String nodeName = String(longBuf);
      nodeName.trim();
      if (nodeName.length() == 0) {
        nodeName = String(shortBuf);
        nodeName.trim();
      }
      if (nodeName.length() == 0) nodeName = "Art-Net Console";

      int netSwitch = rxBuf[18] & 0x7F;
      int subSwitch = rxBuf[19] & 0x0F;
      int numPorts = min((int)rxBuf[173], 4);
      bool addedAny = false;

      for (int p = 0; p < 4; p++) {
        uint8_t portType = rxBuf[174 + p];
        if (p < numPorts || (portType & 0xC0) != 0) {
          // Prefer SwOut (console output universe) if output bit set, else SwIn
          uint8_t sw = (portType & 0x80) ? rxBuf[190 + p] : ((portType & 0x40) ? rxBuf[186 + p] : rxBuf[190 + p]);
          int portAddr = (netSwitch << 8) | (subSwitch << 4) | (sw & 0x0F);
          int mappedUni = constrain(portAddr + 1, 1, 63999);
          addDiscoveredDmxConsole("Art-Net", nodeName, ipStr, 6454, portAddr, mappedUni);
          addedAny = true;
        }
      }
      if (!addedAny) {
        int portAddr = (netSwitch << 8) | (subSwitch << 4);
        int mappedUni = constrain(portAddr + 1, 1, 63999);
        addDiscoveredDmxConsole("Art-Net", nodeName, ipStr, 6454, portAddr, mappedUni);
      }
    }
  }

  // 2. Drain ANSI E1.31-2018 Universe Discovery & live Data packets on UDP 5568
  int maxSacn = 6;
  static const uint8_t acnId[12] = { 'A', 'S', 'C', '-', 'E', '1', '.', '1', '7', 0x00, 0x00, 0x00 };
  while (maxSacn-- > 0 && (pkt = sacnDiscUdp.parsePacket()) > 0) {
    int len = sacnDiscUdp.read(rxBuf, min(pkt, (int)sizeof(rxBuf)));
    if (len >= 120 && rxBuf[0] == 0x00 && rxBuf[1] == 0x10 && memcmp(rxBuf + 4, acnId, 12) == 0) {
      String ipStr = sacnDiscUdp.remoteIP().toString();
      char srcBuf[65];
      memcpy(srcBuf, rxBuf + 44, 64);
      srcBuf[64] = '\0';
      String srcName = String(srcBuf);
      srcName.trim();
      if (srcName.length() == 0) srcName = "sACN Source";

      // Root Vector 0x00000008 = E1.31 Extended (Universe Discovery)
      if (rxBuf[18] == 0x00 && rxBuf[19] == 0x00 && rxBuf[20] == 0x00 && rxBuf[21] == 0x08 &&
          rxBuf[40] == 0x00 && rxBuf[41] == 0x00 && rxBuf[42] == 0x00 && rxBuf[43] == 0x02 &&
          rxBuf[114] == 0x00 && rxBuf[115] == 0x00 && rxBuf[116] == 0x00 && rxBuf[117] == 0x01) {
        for (int off = 120; off + 1 < len; off += 2) {
          uint16_t u = ((uint16_t)rxBuf[off] << 8) | rxBuf[off + 1];
          if (u >= 1 && u <= 63999) {
            addDiscoveredDmxConsole("sACN", srcName, ipStr, 5568, -1, (int)u);
          }
        }
      }
      // Root Vector 0x00000004 = E1.31 Data Packet
      else if (len >= 126 && rxBuf[18] == 0x00 && rxBuf[19] == 0x00 && rxBuf[20] == 0x00 && rxBuf[21] == 0x04 &&
               rxBuf[40] == 0x00 && rxBuf[41] == 0x00 && rxBuf[42] == 0x00 && rxBuf[43] == 0x02) {
        uint16_t u = ((uint16_t)rxBuf[113] << 8) | rxBuf[114];
        if (u >= 1 && u <= 63999) {
          addDiscoveredDmxConsole("sACN", srcName, ipStr, 5568, -1, (int)u);
        }
      }
    }
  }

  // Complete scan window after 1600 ms and restore normal active UDP listener
  if (millis() - sacnArtnetScanStartMs >= 1600) {
    artnetScanUdp.stop();
    sacnDiscUdp.stop();
    sacnArtnetScanActive = false;
    if (sacnWasListeningBeforeScan || isSACN()) {
      udpStarted = startActiveUdpListener();
      sacnWasListeningBeforeScan = false;
    }
    logger(String("[sACN/Art-Net] Discovery scan finished. Found ") + String(discoveredConsoleCount) + " console(s).", "info");
  }
}

// ==========================================
// OSC (Open Sound Control) Parser
// ==========================================
void processOSCPacket(uint8_t* buf, int len) {
  if (len < 4) return;
  String addr = String((char*)buf);
  int addrLen = addr.length();
  int tagOffset = (addrLen + 4) & ~0x03;

  if (tagOffset < len && buf[tagOffset] == ',') {
    char typeTag = (char)buf[tagOffset + 1];
    int argOffset = tagOffset + 4;

    // Check for Text Message endpoint (scrolls on screen instead of DeviceName)
    if (addr == osc_prefix + "/text" || addr == osc_prefix + "/message" || addr.endsWith("/text") || addr.endsWith("/message")) {
      if (typeTag == 's' && argOffset < len) {
        osc_custom_message = String((char*)(buf + argOffset));
        logger(String("[OSC] Custom message received: ") + osc_custom_message, "info");
        renderScreen();
        return;
      }
    }

    // Extract float or int state argument
    float val = 0.0f;
    if (typeTag == 'f' && argOffset + 4 <= len) {
      uint32_t rawVal = ((uint32_t)buf[argOffset] << 24) | ((uint32_t)buf[argOffset+1] << 16) | ((uint32_t)buf[argOffset+2] << 8) | buf[argOffset+3];
      memcpy(&val, &rawVal, 4);
    } else if (typeTag == 'i' && argOffset + 4 <= len) {
      int32_t rawVal = ((int32_t)buf[argOffset] << 24) | ((int32_t)buf[argOffset+1] << 16) | ((int32_t)buf[argOffset+2] << 8) | buf[argOffset+3];
      val = (float)rawVal;
    } else if (typeTag == 'T') {
      val = 1.0f;
    } else if (typeTag == 'F') {
      val = 0.0f;
    }

    bool on = (val > 0.0f);
    if (addr == osc_prefix + "/red" || addr.endsWith("/red"))            osc_active_red = on;
    else if (addr == osc_prefix + "/flashred" || addr.endsWith("/flashred") || addr.endsWith("/flash")) osc_active_flash_red = on;
    else if (addr == osc_prefix + "/green" || addr.endsWith("/green"))        osc_active_green = on;
    else if (addr == osc_prefix + "/yellow" || addr.endsWith("/yellow"))      osc_active_yellow = on;
    else if (addr == osc_prefix + "/blue" || addr.endsWith("/blue"))          osc_active_blue = on;
    else if (addr == osc_prefix + "/white" || addr.endsWith("/white"))        osc_active_white = on;

    evaluateOSCState();
  }
}

// Evaluate OSC Priority: Red > Flashing Red > Green > Yellow > Blue > White > Off
void evaluateOSCState() {
  if (osc_active_red) {
    actualType = "\"program\"";
    actualColor = "#FF0000";
  } else if (osc_active_flash_red) {
    actualType = "\"flashred\"";
    actualColor = "#FF0000";
  } else if (osc_active_green) {
    actualType = "\"preview\"";
    actualColor = "#00FF00";
  } else if (osc_active_yellow) {
    actualType = "\"yellow\"";
    actualColor = "#FFFF00";
  } else if (osc_active_blue) {
    actualType = "\"blue\"";
    actualColor = "#0088FF";
  } else if (osc_active_white) {
    actualType = "\"white\"";
    actualColor = "#FFFFFF";
  } else {
    actualType = "";
    actualColor = "";
  }
  renderScreen();
}

// ==========================================
// TSL 3.1 Dedicated Listener Parser
// ==========================================
void processTSL31Packet(uint8_t* buf, int len) {
  if (len < 18) return;
  uint8_t addr = buf[0] & 0x7F;
  uint8_t ctrl = buf[1];

  if (tsl31_address == 0 || addr == tsl31_address) {
    char textBuf[17];
    memcpy(textBuf, buf + 2, 16);
    textBuf[16] = '\0';
    String lbl = String(textBuf);
    lbl.trim();
    if (lbl.length() > 0) {
      tsl31_name = lbl;
    }

    bool red = (ctrl & REDTALLY) != 0;
    bool green = (ctrl & GREENTALLY) != 0;
    if (red && green) {
      actualType = "\"aux\"";
      actualColor = "#FFA500";
    } else if (red) {
      actualType = "\"program\"";
      actualColor = "#FF0000";
    } else if (green) {
      actualType = "\"preview\"";
      actualColor = "#00FF00";
    } else {
      actualType = "";
      actualColor = "";
    }
    tallyStateChanged = true;
  }
}

// ==========================================
// TSL 5.0 Dedicated Listener Parser
// ==========================================
void processTSL50Packet(uint8_t* buf, int len) {
  if (len < 12) return;
  uint16_t screen = buf[4] | (buf[5] << 8);
  uint16_t index = buf[6] | (buf[7] << 8);
  uint16_t ctrl = buf[8] | (buf[9] << 8);
  uint16_t textLen = buf[10] | (buf[11] << 8);

  if (tsl50_index == 0 || index == tsl50_index) {
    if (textLen > 0 && len >= 12 + textLen) {
      char tBuf[64];
      int copyLen = textLen < 63 ? textLen : 63;
      memcpy(tBuf, buf + 12, copyLen);
      tBuf[copyLen] = '\0';
      String lbl = String(tBuf);
      lbl.trim();
      if (lbl.length() > 0) {
        tsl50_name = lbl;
      }
    }

    uint8_t t1 = ctrl & 0x03;
    uint8_t t2 = (ctrl >> 2) & 0x03;
    uint8_t t3 = (ctrl >> 4) & 0x03;
    uint8_t t4 = (ctrl >> 6) & 0x03;

    if (t1 == 1) {
      actualType = "\"program\"";
      actualColor = "#FF0000";
    } else if (t2 == 1) {
      actualType = "\"preview\"";
      actualColor = "#00FF00";
    } else if (t3 == 1) {
      actualType = "\"aux\"";
      actualColor = "#FFA500";
    } else if (t4 == 1) {
      actualType = "\"blue\"";
      actualColor = "#0088FF";
    } else {
      actualType = "";
      actualColor = "";
    }
    tallyStateChanged = true;
  }
}

// ==========================================
// OSC Cue Light for iOS (RSMCK Protocol) Parser
// ==========================================
void processOSCCueLightPacket(uint8_t* buf, int len, IPAddress remoteIP, uint16_t remotePort) {
  osccue_last_sender_ip = remoteIP;
  osccue_last_sender_port = remotePort;

  String oscAddr = "";
  int idx = 0;
  while (idx < len && buf[idx] != 0) {
    oscAddr += (char)buf[idx++];
  }
  idx = (idx + 4) & ~0x03;

  String argString = "";
  if (idx < len && buf[idx] == ',') {
    String typeTags = "";
    while (idx < len && buf[idx] != 0) {
      typeTags += (char)buf[idx++];
    }
    idx = (idx + 4) & ~0x03;
    if (typeTags.indexOf('s') >= 0 && idx < len) {
      while (idx < len && buf[idx] != 0) {
        argString += (char)buf[idx++];
      }
    }
  }

  if (oscAddr.startsWith("/cuelight/")) {
    String sub = oscAddr.substring(10);
    int slashIdx = sub.indexOf('/');
    if (slashIdx > 0) {
      String station = sub.substring(0, slashIdx);
      String cmd = sub.substring(slashIdx + 1);
      cmd.toLowerCase();

      bool match = (station == "*" || station.equalsIgnoreCase(osccue_station_id) ||
                    (station.indexOf(osccue_station_id) >= 0));

      if (match) {
        if (cmd == "standby_ack") {
          osccue_state = "standby_ack";
          osccue_ack_done = false;
          if (argString.length() > 0) osccue_message = argString;
          logger("[OSC CueLight] STANDBY_ACK on station " + station + " msg: " + osccue_message, "info");
        } else if (cmd == "standby") {
          osccue_state = "standby";
          osccue_ack_done = true;
          if (argString.length() > 0) osccue_message = argString;
          sendOSCCueLightState("standby");
          logger("[OSC CueLight] STANDBY on station " + station, "info");
        } else if (cmd == "go") {
          osccue_state = "go";
          if (argString.length() > 0) osccue_message = argString;
          sendOSCCueLightState("go");
          logger("[OSC CueLight] GO on station " + station + " msg: " + osccue_message, "info");
        } else if (cmd == "off") {
          osccue_state = "off";
          osccue_message = "";
          sendOSCCueLightState("off");
          logger("[OSC CueLight] OFF on station " + station, "info");
        } else if (cmd == "banner") {
          if (argString.length() > 0) osccue_banner = argString;
          logger("[OSC CueLight] BANNER updated: " + osccue_banner, "info");
        }
        renderScreen();
      }
    }
  }
}

void sendOSCCueLightState(String stateName) {
  if (!networkConnected || !udpStarted) return;
  String addr = "/cuelight/state/" + osccue_station_id + "/" + stateName;
  int addrLen = addr.length();
  int pad = (4 - (addrLen % 4)) % 4;
  if (pad == 0) pad = 4;
  int totalLen = addrLen + pad + 4;
  uint8_t oscBuf[totalLen];
  memset(oscBuf, 0, totalLen);
  memcpy(oscBuf, addr.c_str(), addrLen);
  oscBuf[addrLen + pad] = ',';

  udp.beginPacket(osccue_last_sender_ip, osccue_last_sender_port);
  udp.write(oscBuf, totalLen);
  udp.endPacket();
  logger("[OSC CueLight] Sent state reply: " + addr, "info");
}

// ==========================================
// Promptside Theatrical Cue Light Parser (promptside.co)
// ==========================================
void processPromptsidePacket(uint8_t* buf, int len, IPAddress remoteIP, uint16_t remotePort) {
  promptside_desk_ip = remoteIP;
  promptside_desk_port = remotePort;

  String oscAddr = "";
  int idx = 0;
  while (idx < len && buf[idx] != 0) {
    oscAddr += (char)buf[idx++];
  }
  idx = (idx + 4) & ~0x03;

  String argString = "";
  int argInt = 0;
  if (idx < len && buf[idx] == ',') {
    String typeTags = "";
    while (idx < len && buf[idx] != 0) {
      typeTags += (char)buf[idx++];
    }
    idx = (idx + 4) & ~0x03;
    if (typeTags.indexOf('s') >= 0 && idx < len) {
      while (idx < len && buf[idx] != 0) {
        argString += (char)buf[idx++];
      }
    } else if (typeTags.indexOf('i') >= 0 && idx + 4 <= len) {
      argInt = (int)((buf[idx] << 24) | (buf[idx+1] << 16) | (buf[idx+2] << 8) | buf[idx+3]);
    }
  }

  if (oscAddr.startsWith("/promptside")) {
    String sub = oscAddr.substring(11);
    if (sub.startsWith("/")) sub = sub.substring(1);

    String targetChan = promptside_channel;
    String cmd = "";

    if (sub.startsWith("channel/")) {
      String rest = sub.substring(8);
      int slash = rest.indexOf('/');
      if (slash > 0) {
        targetChan = rest.substring(0, slash);
        cmd = rest.substring(slash + 1);
      }
    } else {
      int slash = sub.indexOf('/');
      if (slash > 0) {
        targetChan = sub.substring(0, slash);
        cmd = sub.substring(slash + 1);
      } else {
        cmd = sub;
      }
    }
    cmd.toLowerCase();

    bool matchesChannel = (targetChan == "*" || targetChan.equalsIgnoreCase(promptside_channel) ||
                          targetChan == String(promptside_channel.toInt()) ||
                          (argString.length() > 0 && argString.equalsIgnoreCase(promptside_channel)) ||
                          (argInt > 0 && argInt == promptside_channel.toInt()));

    if (matchesChannel || cmd == "all_off" || cmd == "blackout") {
      if (cmd == "standby" || cmd == "standby_ack" || cmd == "warn") {
        promptside_state = "standby_ack";
        promptside_ack_done = false;
        if (argString.length() > 0) promptside_cue_text = argString;
        logger("[Promptside] Channel " + promptside_channel + " STANDBY received (Awaiting ACK)", "info");
      } else if (cmd == "ack" || cmd == "acknowledged") {
        promptside_state = "standby_ack";
        promptside_ack_done = true;
        logger("[Promptside] Channel " + promptside_channel + " ACKNOWLEDGED", "info");
      } else if (cmd == "go") {
        promptside_state = "go";
        promptside_ack_done = false;
        if (argString.length() > 0) promptside_cue_text = argString;
        logger("[Promptside] Channel " + promptside_channel + " GO!", "info");
      } else if (cmd == "off" || cmd == "all_off" || cmd == "clear" || cmd == "blackout") {
        promptside_state = "off";
        promptside_ack_done = false;
        promptside_cue_text = "";
        logger("[Promptside] Channel " + promptside_channel + " OFF", "info");
      } else if (cmd == "text" || cmd == "note") {
        if (argString.length() > 0) promptside_cue_text = argString;
        logger("[Promptside] Cue note: " + promptside_cue_text, "info");
      }
      renderScreen();
    }
  }
}

void sendPromptsideAck() {
  if (!networkConnected || !udpStarted) return;
  String addr = "/promptside/channel/" + promptside_channel + "/ack";
  int addrLen = addr.length();
  int pad = (4 - (addrLen % 4)) % 4;
  if (pad == 0) pad = 4;
  int totalLen = addrLen + pad + 8;
  uint8_t oscBuf[totalLen];
  memset(oscBuf, 0, totalLen);
  memcpy(oscBuf, addr.c_str(), addrLen);
  oscBuf[addrLen + pad] = ',';
  oscBuf[addrLen + pad + 1] = 'i';
  oscBuf[addrLen + pad + 7] = 1;

  udp.beginPacket(promptside_desk_ip, promptside_desk_port);
  udp.write(oscBuf, totalLen);
  udp.endPacket();
  logger("[Promptside] Transmitted ACK response to Corner console: " + addr, "info");
}

// ==========================================
// MIDI Show Control (MSC) over rtpMIDI Parser (RP-002)
// ==========================================
void processMSCRTPMidiPacket(uint8_t* buf, int len, IPAddress remoteIP, uint16_t remotePort) {
  int startIdx = 0, endIdx = len;
  bool isRtp = false;
  extractMidiPayloadRange(buf, len, startIdx, endIdx, isRtp);
  for (int i = startIdx; i < endIdx - 5; i++) {
    if (buf[i] == 0xF0 && buf[i+1] == 0x7F) {
      uint8_t devId = buf[i+2];
      uint8_t subId1 = buf[i+3];
      uint8_t cmdFormat = buf[i+4];
      uint8_t cmd = buf[i+5];

      if (subId1 == 0x02) {
        bool devMatch = (msc_device_id == 0x7F || devId == 0x7F || devId == msc_device_id);
        bool fmtMatch = (msc_cmd_format == 0x7F || cmdFormat == 0x7F || cmdFormat == 0x08 || cmdFormat == msc_cmd_format);

        if (devMatch && fmtMatch) {
          String cueNum = "";
          int cueIdx = i + 6;
          while (cueIdx < endIdx && buf[cueIdx] != 0x00 && buf[cueIdx] != 0xF7) {
            if (buf[cueIdx] >= 32 && buf[cueIdx] <= 126) {
              cueNum += (char)buf[cueIdx];
            }
            cueIdx++;
          }
          cueNum.trim();
          if (cueNum.length() > 0) {
            msc_current_cue = cueNum;
          }

          if (cmd == 0x01) { // GO
            msc_state = "go";
            msc_last_command = "GO";
            actualType = "\"program\"";
            actualColor = "#00FF00";
            logger("[MSC] GO received! Cue: " + msc_current_cue, "info");
          } else if (cmd == 0x02) { // STOP / STANDBY
            msc_state = "standby";
            msc_last_command = "STOP";
            actualType = "\"standby\"";
            actualColor = "#FF0000";
            logger("[MSC] STOP / STANDBY received! Cue: " + msc_current_cue, "info");
          } else if (cmd == 0x03) { // RESUME
            msc_state = "go";
            msc_last_command = "RESUME";
            actualType = "\"program\"";
            actualColor = "#00FF00";
            logger("[MSC] RESUME received! Cue: " + msc_current_cue, "info");
          } else if (cmd == 0x04) { // TIMED_GO
            msc_state = "go";
            msc_last_command = "TIMED_GO";
            actualType = "\"program\"";
            actualColor = "#00FF00";
            logger("[MSC] TIMED_GO received! Cue: " + msc_current_cue, "info");
          } else if (cmd == 0x08) { // ALL_OFF
            msc_state = "off";
            msc_last_command = "ALL_OFF";
            actualType = "";
            actualColor = "";
            logger("[MSC] ALL_OFF received!", "info");
          } else if (cmd == 0x0A) { // RESET
            msc_state = "off";
            msc_last_command = "RESET";
            actualType = "";
            actualColor = "";
            logger("[MSC] RESET received!", "info");
          } else if (cmd == 0x0B) { // STANDBY_PLUS
            msc_state = "standby";
            msc_last_command = "STANDBY+";
            actualType = "\"flashred\"";
            actualColor = "#FF0000";
            logger("[MSC] STANDBY+ received! Cue: " + msc_current_cue, "info");
          } else if (cmd == 0x0C) { // STANDBY_MINUS
            msc_state = "off";
            msc_last_command = "STANDBY-";
            actualType = "";
            actualColor = "";
            logger("[MSC] STANDBY- received!", "info");
          }
          renderScreen();
          return;
        }
      }
    }
  }
}

// ==========================================
// Double-Buffered Screen Rendering
// ==========================================
void renderScreen() {
  // Thread-safe snapshot of shared Tally Arbiter / vMix state updated on Core 0
  String snapActualType = actualType;
  String snapActualColor = actualColor;
  String snapDeviceName = DeviceName;
  String snapLastMessage = LastMessage;
  int snapVmixTallyVal = vmix_tally_val;
  if (taStateMutex != NULL && xSemaphoreTake(taStateMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
    snapActualType = actualType;
    snapActualColor = actualColor;
    snapDeviceName = DeviceName;
    snapLastMessage = LastMessage;
    snapVmixTallyVal = vmix_tally_val;
    xSemaphoreGive(taStateMutex);
  }

  // Compute Background Color and Text Color for BOTH Screen 0 and Screen 1 (Diagnostics)
  uint16_t bgColor = TFT_BLACK;
  uint16_t textColor = TFT_WHITE;
  String statusLabel = "STANDBY";

  bool flashPhase = (millis() / 400) % 2 == 0;

  // 0. P2P Fault Detection: >4 heartbeats missed -> Flash Yellow and show DISCONNECTED (Requirement 7)
  if (isP2PMode() && p2p_disconnected_state) {
    bgColor = flashPhase ? TFT_YELLOW : TFT_BLACK;
    textColor = flashPhase ? TFT_BLACK : TFT_YELLOW;
    statusLabel = "DISCONNECTED";
  } else if (isVmix()) {
    if (snapVmixTallyVal == 1) {
      bgColor = TFT_RED;
      textColor = TFT_WHITE;
      statusLabel = "PROGRAM";
    } else if (snapVmixTallyVal == 2) {
      bgColor = TFT_GREEN;
      textColor = TFT_BLACK;
      statusLabel = "PREVIEW";
    } else {
      bgColor = TFT_BLACK;
      textColor = TFT_WHITE;
      statusLabel = vmixConnected ? "STANDBY" : "vMix WAIT";
    }
  } else if (isPromptside()) {
    // 0.2 Promptside Theatrical Cue Light (Requirement 2)
    if (promptside_state == "standby_ack") {
      if (!promptside_ack_done) {
        bgColor = flashPhase ? TFT_RED : TFT_BLACK;
        textColor = flashPhase ? TFT_WHITE : TFT_RED;
        statusLabel = "STANDBY (ACK)";
      } else {
        bgColor = TFT_RED;
        textColor = TFT_WHITE;
        statusLabel = "ACKNOWLEDGED";
      }
    } else if (promptside_state == "go") {
      bgColor = TFT_GREEN;
      textColor = TFT_BLACK;
      statusLabel = "GO!";
    } else {
      bgColor = TFT_BLACK;
      textColor = TFT_WHITE;
      statusLabel = "OFF";
    }
  } else if (isMSCRTPMidi()) {
    // 0.4 MIDI Show Control (MSC) over rtpMIDI (Requirement 3)
    if (msc_state == "go") {
      bgColor = TFT_GREEN;
      textColor = TFT_BLACK;
      statusLabel = String("GO ") + (msc_current_cue.length() > 0 ? msc_current_cue : "");
    } else if (msc_state == "standby") {
      if (snapActualType == "\"flashred\"") {
        bgColor = flashPhase ? TFT_RED : TFT_BLACK;
        textColor = flashPhase ? TFT_WHITE : TFT_RED;
        statusLabel = String("STANDBY+ ") + (msc_current_cue.length() > 0 ? msc_current_cue : "");
      } else {
        bgColor = TFT_RED;
        textColor = TFT_WHITE;
        statusLabel = String("STANDBY ") + (msc_current_cue.length() > 0 ? msc_current_cue : "");
      }
    } else {
      bgColor = TFT_BLACK;
      textColor = TFT_WHITE;
      statusLabel = "MSC OFF";
    }
  } else if (isOSCCueLight()) {
    if (osccue_state == "standby_ack") {
      if (!osccue_ack_done) {
        bgColor = flashPhase ? TFT_RED : TFT_BLACK;
        textColor = flashPhase ? TFT_WHITE : TFT_RED;
        statusLabel = "STANDBY (ACK)";
      } else {
        bgColor = TFT_RED;
        textColor = TFT_WHITE;
        statusLabel = "ACKNOWLEDGED";
      }
    } else if (osccue_state == "standby") {
      bgColor = TFT_RED;
      textColor = TFT_WHITE;
      statusLabel = "STANDBY";
    } else if (osccue_state == "go") {
      bgColor = TFT_GREEN;
      textColor = TFT_BLACK;
      statusLabel = "GO!";
    } else {
      bgColor = TFT_BLACK;
      textColor = TFT_WHITE;
      statusLabel = "OFF";
    }
  } else if (isTSL31Listener()) {
    if (snapActualType == "\"program\"") {
      bgColor = TFT_RED;
      textColor = TFT_WHITE;
      statusLabel = "PROGRAM";
    } else if (snapActualType == "\"preview\"") {
      bgColor = TFT_GREEN;
      textColor = TFT_BLACK;
      statusLabel = "PREVIEW";
    } else if (snapActualType == "\"aux\"") {
      bgColor = TFT_ORANGE;
      textColor = TFT_BLACK;
      statusLabel = "AUX";
    } else {
      bgColor = TFT_BLACK;
      textColor = TFT_WHITE;
      statusLabel = "STANDBY";
    }
  } else if (isTSL50Listener()) {
    if (snapActualType == "\"program\"") {
      bgColor = TFT_RED;
      textColor = TFT_WHITE;
      statusLabel = "PROGRAM";
    } else if (snapActualType == "\"preview\"") {
      bgColor = TFT_GREEN;
      textColor = TFT_BLACK;
      statusLabel = "PREVIEW";
    } else if (snapActualType == "\"aux\"") {
      bgColor = TFT_ORANGE;
      textColor = TFT_BLACK;
      statusLabel = "AUX";
    } else if (snapActualType == "\"blue\"") {
      bgColor = TFT_BLUE;
      textColor = TFT_WHITE;
      statusLabel = "BLUE";
    } else {
      bgColor = TFT_BLACK;
      textColor = TFT_WHITE;
      statusLabel = "STANDBY";
    }
  } else if (isETCCueSystem()) {
    if (snapActualType == "\"standby\"") {
      if (!cuesystem_ack_active) {
        bgColor = flashPhase ? TFT_RED : TFT_BLACK;
        textColor = flashPhase ? TFT_WHITE : TFT_RED;
        statusLabel = "STANDBY";
      } else {
        bgColor = TFT_RED;
        textColor = TFT_WHITE;
        statusLabel = "ACKNOWLEDGED";
      }
    } else if (snapActualType == "\"program\"") {
      bgColor = TFT_GREEN;
      textColor = TFT_BLACK;
      statusLabel = "GO";
    } else {
      bgColor = TFT_BLACK;
      textColor = TFT_WHITE;
      statusLabel = "CUE OFF";
    }
  } else if (snapActualType == "\"flashred\"") {
    bgColor = flashPhase ? TFT_RED : TFT_BLACK;
    textColor = flashPhase ? TFT_WHITE : TFT_RED;
    statusLabel = "FLASH RED";
  } else if (snapActualType == "\"program\"") {
    bgColor = TFT_RED;
    textColor = TFT_WHITE;
    statusLabel = isNMOSIS07() ? "ON-AIR" : (isRTPMidi() || isOSC() || isSACN() ? "RED" : "PROGRAM");
  } else if (snapActualType == "\"preview\"" || (isTP() && presenterCueActive) || (isP2PMode() && isPresenter() && ch1state)) {
    bgColor = TFT_GREEN;
    textColor = TFT_BLACK;
    statusLabel = isRTPMidi() || isOSC() || isSACN() ? "GREEN" : "PREVIEW";
  } else if (snapActualType == "\"yellow\"") {
    bgColor = TFT_YELLOW;
    textColor = TFT_BLACK;
    statusLabel = "YELLOW";
  } else if (snapActualType == "\"blue\"") {
    bgColor = TFT_BLUE;
    textColor = TFT_WHITE;
    statusLabel = "BLUE";
  } else if (snapActualType == "\"purple\"") {
    bgColor = TFT_PURPLE;
    textColor = TFT_WHITE;
    statusLabel = "PURPLE";
  } else if (snapActualType == "\"orange\"") {
    bgColor = TFT_ORANGE;
    textColor = TFT_BLACK;
    statusLabel = "ORANGE";
  } else if (snapActualType == "\"white\"") {
    bgColor = TFT_WHITE;
    textColor = TFT_BLACK;
    statusLabel = "WHITE";
  } else if (snapActualType == "\"aux\"") {
    bgColor = TFT_ORANGE;
    textColor = TFT_BLACK;
    statusLabel = "AUX";
  } else if (snapActualColor.length() > 0 && snapActualColor != "invalid") {
    String hexstring = snapActualColor;
    hexstring.replace("#", "");
    long number = (long)strtol(hexstring.c_str(), NULL, 16);
    int r = (number >> 16) & 0xFF;
    int g = (number >> 8) & 0xFF;
    int b = number & 0xFF;
    bgColor = M5.Display.color565(r, g, b);
    textColor = (r + g + b > 380) ? TFT_BLACK : TFT_WHITE;
    statusLabel = snapActualType;
    statusLabel.replace("\"", "");
    statusLabel.toUpperCase();
  }

  if (currentScreen == 0) {
    // ----------------------------------------
    // Screen 0: Tally & Cue Display (128x128)
    // ----------------------------------------
    auto renderContent = [&](M5Canvas* g) {
      g->fillScreen(bgColor);

      // Top Header: Priority 1: MTC Timecode Reader if enabled (Requirement 4)
      if (mtc_reader_enabled) {
        g->fillRoundRect(4, 4, 120, 24, 4, TFT_BLACK);
        g->drawRoundRect(4, 4, 120, 24, 4, TFT_CYAN);
        g->setTextDatum(middle_center);
        g->setTextSize(1.5f);
        g->setTextColor(TFT_CYAN, TFT_BLACK);
        g->drawString(mtc_timecode_str, 64, 16);
      } else if (isPromptside()) {
        // Requirement 2: Promptside Wing Label banner
        g->fillRoundRect(4, 4, 120, 22, 4, TFT_BLACK);
        g->drawRoundRect(4, 4, 120, 22, 4, TFT_MAGENTA);
        g->setTextDatum(middle_center);
        g->setTextSize(1);
        g->setTextColor(TFT_MAGENTA, TFT_BLACK);
        g->drawString(promptside_wing_label, 64, 15);
      } else if (isOSCCueLight()) {
        g->fillRoundRect(4, 4, 120, 22, 4, TFT_BLACK);
        g->drawRoundRect(4, 4, 120, 22, 4, TFT_DARKGRAY);
        g->setTextDatum(middle_center);
        g->setTextSize(1);
        g->setTextColor(TFT_CYAN, TFT_BLACK);
        g->drawString(osccue_banner, 64, 15);
      } else {
        // Clock: Formatted using configured Timezone (Requirement 1)
        g->fillRoundRect(4, 4, 120, 24, 4, TFT_BLACK);
        g->drawRoundRect(4, 4, 120, 24, 4, TFT_DARKGRAY);

        time_t now;
        time(&now);
        struct tm timeinfo;
        char timeStr[12] = "--:--:--";
        if (now > 100000) {
          localtime_r(&now, &timeinfo);
          strftime(timeStr, sizeof(timeStr), "%H:%M:%S", &timeinfo);
        } else {
          unsigned long totalSecs = millis() / 1000;
          unsigned int h = (totalSecs / 3600) % 24;
          unsigned int m = (totalSecs / 60) % 60;
          unsigned int s = totalSecs % 60;
          snprintf(timeStr, sizeof(timeStr), "%02u:%02u:%02u", h, m, s);
        }
        g->setTextDatum(middle_center);
        g->setTextSize(2);
        g->setTextColor(TFT_WHITE, TFT_BLACK);
        g->drawString(timeStr, 64, 16);
      }

      // Device Name / Centre Display Text
      String displayName = snapDeviceName;
      if (isPromptside()) {
        displayName = promptside_cue_text.length() > 0 ? promptside_cue_text : (promptside_state == "go" ? "GO!" : (promptside_state == "standby_ack" ? "STANDBY" : (String("CH ") + promptside_channel)));
      } else if (isMSCRTPMidi()) {
        displayName = msc_current_cue.length() > 0 ? (String("CUE ") + msc_current_cue) : "MSC CUE";
      } else if (isOSC() && osc_custom_message.length() > 0) {
        displayName = osc_custom_message;
      } else if (isTSL31Listener()) {
        displayName = tsl31_name;
      } else if (isTSL50Listener()) {
        displayName = tsl50_name;
      } else if (isOSCCueLight()) {
        displayName = osccue_message.length() > 0 ? osccue_message : (osccue_state == "go" ? "GO!" : (osccue_state == "standby_ack" ? "STANDBY" : (osccue_state == "standby" ? "STANDBY" : "OFF")));
      } else if (isVmix()) {
        if (vmix_label.length() > 0) displayName = vmix_label;
        else if (snapDeviceName.length() > 0 && snapDeviceName != "Unassigned") displayName = snapDeviceName;
        else displayName = String("vMix IN ") + String(vmix_input);
      } else if (isSACN()) {
        if (sacn_label.length() > 0) displayName = sacn_label;
        else displayName = String("sACN U") + String(sacn_universe);
      }

      bool showTAChat = usesTallyArbiter() && snapLastMessage.length() > 0;
      g->setTextSize(2);
      g->setTextColor(textColor, bgColor);
      int textWidth = g->textWidth(displayName.c_str());

      if (isTSL31Listener() || isTSL50Listener() || isMSCRTPMidi() || isPromptside() || isVmix() || isSACN()) {
        g->setTextDatum(middle_center);
        if (textWidth > 116) {
          int scrollRange = textWidth + 60;
          int offset = (millis() / 35) % scrollRange;
          int startX = 120 - offset;
          g->setTextDatum(middle_left);
          g->drawString(displayName, startX, 52);
        } else {
          g->drawString(displayName, 64, 52);
        }
      } else {
        int nameY = showTAChat ? 40 : 46;
        if (textWidth > 116) {
          int scrollRange = textWidth + 60;
          int offset = (millis() / 35) % scrollRange;
          int startX = 120 - offset;
          g->setTextDatum(middle_left);
          g->drawString(displayName, startX, nameY);
        } else {
          g->setTextDatum(middle_center);
          g->drawString(displayName, 64, nameY);
        }

        // Tally Arbiter Web Client Chat Message directly below channel name, scrolling as needed
        if (showTAChat) {
          g->setTextSize(1);
          int chatW = g->textWidth(snapLastMessage.c_str());
          g->setTextColor(textColor, bgColor);
          if (chatW > 120) {
            int chatScrollRange = chatW + 60;
            int chatOffset = (millis() / 35) % chatScrollRange;
            int chatStartX = 122 - chatOffset;
            g->setTextDatum(middle_left);
            g->drawString(snapLastMessage, chatStartX, 57);
          } else {
            g->setTextDatum(middle_center);
            g->drawString(snapLastMessage, 64, 57);
          }
        }
      }

      // Status Tag Badge
      g->setTextDatum(middle_center);
      g->setTextSize(1);
      g->drawRoundRect(14, 68, 100, 16, 4, textColor);
      g->drawString(statusLabel, 64, 76);

      // Bottom Status: Mode Badge, Cue & Peer / TA status
      g->setTextDatum(top_left);
      g->setTextSize(1);
      g->setCursor(4, 88);
      g->setTextColor(textColor, bgColor);
      String roleBadge = "";
      if (operatingMode == "TP") roleBadge = "[TP (TA)]";
      else if (operatingMode == "Presenter") roleBadge = "[PRES (TA)]";
      else if (operatingMode == "Presenter_P2P") roleBadge = "[P2P PRES]";
      else if (operatingMode == "TP_P2P") roleBadge = "[P2P TP]";
      else if (operatingMode == "ETC_CueSystem") roleBadge = "[ETC CUE]";
      else if (operatingMode == "NMOS_IS07") roleBadge = "[NMOS-07]";
      else if (operatingMode == "RTP_MIDI") roleBadge = "[rtpMIDI]";
      else if (operatingMode == "MSC_RTP_MIDI") roleBadge = "[MSC MIDI]";
      else if (operatingMode == "Promptside") roleBadge = "[PROMPT]";
      else if (operatingMode == "OSC") roleBadge = "[OSC CUE]";
      else if (operatingMode == "TSL_31") roleBadge = String("[TSL3.1 ") + tsl31_transport + "]";
      else if (operatingMode == "TSL_50") roleBadge = String("[TSL5.0 ") + tsl50_transport + "]";
      else if (operatingMode == "OSC_CueLight") roleBadge = "[OSC CUE-LX]";
      else if (operatingMode == "vMix") roleBadge = "[vMix]";
      else if (operatingMode == "SACN") roleBadge = "[sACN DMX]";
      g->print(roleBadge);

      g->setCursor(68, 88);
      if (isPromptside()) {
        g->print("Ch: " + promptside_channel);
      } else if (isVmix()) {
        g->print("In:" + String(vmix_input) + (vmixConnected ? " OK" : " --"));
      } else if (isSACN()) {
        g->print("Uni:" + String(sacn_universe));
      } else if (isMSCRTPMidi()) {
        g->print("Dev:" + String(msc_device_id));
      } else if (isETCCueSystem()) {
        g->print("Ch: " + String(cuesystem_channel));
      } else if (isNMOSIS07()) {
        g->print("IS-07");
      } else if (isRTPMidi()) {
        g->print("Ch:" + String(rtpmidi_channel == 0 ? "Omni" : String(rtpmidi_channel)));
      } else if (isOSC()) {
        g->print("Port:" + String(osc_port));
      } else if (isTSL31Listener()) {
        g->print("Port:" + String(tsl31_port));
      } else if (isTSL50Listener()) {
        g->print("Port:" + String(tsl50_port));
      } else if (isOSCCueLight()) {
        g->print("ID: " + osccue_station_id);
      } else if (isP2PMode()) {
        if (p2p_disconnected_state) {
          g->setTextColor(TFT_RED, bgColor);
          g->print("LOST >4");
        } else {
          g->print("Grp: " + pairingGroup.substring(0, 5));
        }
      } else {
        g->print(taSocketConnected ? "TA: Online" : "TA: Offline");
      }

      g->setCursor(4, 98);
      if (isPromptside()) {
        if (promptside_ack_done) {
          g->setTextColor(TFT_GREEN, bgColor);
          g->print("[ACKNOWLEDGED]");
        } else {
          g->setTextColor(textColor, bgColor);
          g->print("Ack: PENDING");
        }
      } else if (isVmix()) {
        g->setTextColor(textColor, bgColor);
        String vmixLine = vmixConnected ? (String("vMix: ") + vmix_host) : (String("Conn ") + vmix_host);
        g->print(vmixLine.substring(0, 20));
      } else if (isSACN()) {
        g->setTextColor(textColor, bgColor);
        if (sacn_source_name.length() > 0) {
          g->print(sacn_source_name.substring(0, 20));
        } else {
          String chMap = String("R") + sacn_ch_red + " G" + sacn_ch_green + " Y" + sacn_ch_yellow + " B" + sacn_ch_blue + " P" + sacn_ch_purple + " O" + sacn_ch_orange;
          g->print(chMap.substring(0, 20));
        }
      } else if (isMSCRTPMidi()) {
        g->setTextColor(textColor, bgColor);
        g->print(String("Cmd: ") + msc_last_command + " " + msc_current_cue);
      } else if (isETCCueSystem()) {
        if (cuesystem_ack_active) {
          g->setTextColor(TFT_GREEN, bgColor);
          g->print("[ACKNOWLEDGED]");
        } else {
          g->setTextColor(textColor, bgColor);
          g->print("Ack: PENDING");
        }
      } else if (isNMOSIS07()) {
        g->setTextColor(textColor, bgColor);
        g->print("Prg/Pvw/Aux");
      } else if (isRTPMidi()) {
        g->setTextColor(textColor, bgColor);
        g->print(rtpmidi_session_connected ? rtpmidi_last_sender.substring(0, 19) : (String("AppleMIDI :") + String(rtpmidi_port)));
      } else if (isOSC()) {
        g->setTextColor(textColor, bgColor);
        g->print(osc_prefix.substring(0, 14));
      } else if (isPresenter()) {
        g->print("Cue(PVW): ");
        if (ch1state) {
          g->setTextColor((bgColor == TFT_GREEN) ? TFT_BLACK : TFT_GREEN, bgColor);
          g->print("ACTIVE");
        } else {
          g->setTextColor(textColor, bgColor);
          g->print("OFF");
        }
      } else {
        g->print("Return(PRG): ");
        if (ch1state) {
          g->setTextColor((bgColor == TFT_RED) ? TFT_WHITE : TFT_RED, bgColor);
          g->print("ACTIVE");
        } else {
          g->setTextColor(textColor, bgColor);
          g->print("OFF");
        }
      }

      // Bottom line: P2P Disconnect Alarm, Presenter Cue Alert on TP unit, or Network IP
      g->setCursor(4, 112);
      if (isP2PMode() && p2p_disconnected_state) {
        g->setTextColor(TFT_YELLOW, TFT_RED);
        g->print(">>> PEER LOST - SEARCHING <<<");
      } else if (isTP() && presenterCueActive) {
        g->setTextColor(TFT_YELLOW, TFT_RED);
        g->print(">>> PRESENTER CUE! <<<");
      } else {
        g->setTextColor(textColor, bgColor);
        String netStr = String("IP:") + getNetworkIPStr() + (useDHCP ? " (D)" : " (S)");
        g->print(netStr.substring(0, 19));
      }
    };

    if (doubleBufferEnabled) {
      renderContent(&canvas);
      canvas.pushSprite(0, 0); // Atomic flush to LCD with zero flicker!
    } else {
      M5.Display.startWrite();
      renderContent((M5Canvas*)&M5.Display);
      M5.Display.endWrite();
    }

  } else {
    // ----------------------------------------
    // Screen 1: Network & Diagnostics (128x128)
    // ----------------------------------------
    auto renderContent = [&](M5Canvas* g) {
      // REQUIREMENT 2: Background follows the current tally state!
      g->fillScreen(bgColor);

      bool isLightBg = (bgColor == TFT_WHITE || bgColor == TFT_YELLOW || bgColor == TFT_GREEN || bgColor == TFT_ORANGE);
      uint16_t bannerBg = TFT_BLACK;
      uint16_t bannerText = TFT_CYAN;
      uint16_t dTextColor = isLightBg ? TFT_BLACK : TFT_WHITE;

      g->fillRoundRect(2, 2, 124, 15, 3, bannerBg);
      g->setTextDatum(middle_center);
      g->setTextColor(bannerText, bannerBg);
      g->setTextSize(1);
      g->drawString("ATOM S3R DIAGNOSTICS", 64, 9);

      g->setTextDatum(top_left);
      g->setTextColor(dTextColor, bgColor);

      g->setCursor(4, 20);
      g->print("Mode: ");
      g->println(operatingMode);

      g->setCursor(4, 32);
      g->print("Net:  ");
      g->print(useDHCP ? "DHCP " : "Static ");
      g->println(getNetworkIPStr());

      g->setCursor(4, 44);
      if (isPromptside()) {
        g->print("Prompt: ");
        g->print(promptside_channel);
        g->print(" Port:8000");
        g->println();
      } else if (isMSCRTPMidi()) {
        g->print("MSC ID: ");
        g->print(msc_device_id);
        g->print(" Port:5004");
        g->println();
      } else if (isETCCueSystem()) {
        g->print("Hub:  ");
        g->print(cuesystem_host);
        g->print(":");
        g->println(cuesystem_port);
      } else if (isNMOSIS07()) {
        g->print("Reg:  ");
        g->print(nmos_registry_host);
        g->print(":");
        g->println(nmos_registry_port);
      } else if (isRTPMidi()) {
        g->print("MIDI: Ch ");
        g->print(rtpmidi_channel == 0 ? "Omni" : String(rtpmidi_channel));
        g->print(" Port:");
        g->println(rtpmidi_port);
      } else if (isOSC()) {
        g->print("OSC:  Port ");
        g->println(osc_port);
      } else if (isP2PMode()) {
        g->print("Peer: ");
        if (p2p_disconnected_state) {
          g->setTextColor(TFT_RED, bgColor);
          g->println("DISCONNECTED (>4 missed)");
          g->setTextColor(dTextColor, bgColor);
        } else {
          g->println(pairedTargetIP.length() > 0 ? pairedTargetIP : "Unpaired (B-cast)");
        }
      } else if (isTSL31Listener()) {
        g->print("TSL31: ");
        g->print(tsl31_transport);
        g->print(":");
        g->println(tsl31_port);
      } else if (isTSL50Listener()) {
        g->print("TSL50: ");
        g->print(tsl50_transport);
        g->print(":");
        g->println(tsl50_port);
      } else if (isOSCCueLight()) {
        g->print("CueLX: ID ");
        g->print(osccue_station_id);
        g->print(" :");
        g->println(osccue_port);
      } else if (isVmix()) {
        g->print("vMix: ");
        g->print(vmix_host);
        g->print(":");
        g->print(vmix_port);
        g->print(" I");
        g->println(vmix_input);
      } else if (isSACN()) {
        g->print("sACN U");
        g->print(sacn_universe);
        g->print(" ");
        g->println(computeSacnMulticast(sacn_universe));
      } else {
        g->print("TA:   ");
        g->println(taSocketConnected ? "Connected" : "Disconnected");
      }

      // Requirement 9: AtomENV Sensor Live Telemetry
      g->setCursor(4, 56);
      if (env_sensor_enabled) {
        g->print("ENV:  ");
        g->print(env_temperature, 1);
        g->print("C ");
        g->print(env_humidity, 0);
        g->print("% ");
        g->print(env_pressure, 0);
        g->println("hPa");
      } else {
        g->print("Tally: ");
        g->println(statusLabel);
      }

      g->setCursor(4, 68);
      g->print("MTC:  ");
      if (mtc_reader_enabled) {
        g->print(mtc_timecode_str);
        g->print(" :");
        g->println(mtc_rtpmidi_port);
      } else {
        g->print("TZ: ");
        g->println(timezone_name.substring(0, 14));
      }

      g->setCursor(4, 80);
      g->print("Rot:  ");
      g->print(getPhysicalRotationDegrees());
      g->println(" deg (IMU Auto)");

      g->setCursor(4, 92);
      g->print("Free PSRAM: ");
      g->print(ESP.getFreePsram() / 1024);
      g->println(" KB");

      g->setCursor(4, 104);
      g->print("Free Heap:  ");
      g->print(esp_get_free_heap_size() / 1024);
      g->println(" KB");

      g->setCursor(4, 116);
      g->print("CPU:");
      g->print(cpu_freq_mhz);
      g->print("M ");
      g->print(brightnessLevels[brightnessIndex] * 100 / 255);
      g->print("% ");
      g->println(screen_dimmed ? "[DIM]" : "[ECO]");
    };

    if (doubleBufferEnabled) {
      renderContent(&canvas);
      canvas.pushSprite(0, 0);
    } else {
      M5.Display.startWrite();
      renderContent((M5Canvas*)&M5.Display);
      M5.Display.endWrite();
    }
  }
}


void evaluateMode() {
  tallyStateChanged = true;
}

void showSettings() {
  currentScreen = 1;
  tallyStateChanged = true;
}

void showDeviceInfo() {
  currentScreen = 0;
  tallyStateChanged = true;
}

// Power & Thermal Functions (Item 10)
void wakeDisplayFromDim() {
  last_user_or_tally_act = millis();
  if (screen_dimmed) {
    screen_dimmed = false;
    M5.Display.setBrightness(brightnessLevels[brightnessIndex]);
    logger(String("[Power] Display woke from dim; brightness restored to ") + String(brightnessLevels[brightnessIndex]), "info-quiet");
    renderScreen();
  }
}

void applyPowerManagementConfig() {
  // Validate CPU clock: 80 MHz (Eco), 160 MHz (Balanced), 240 MHz (Max)
  if (cpu_freq_mhz != 80 && cpu_freq_mhz != 160 && cpu_freq_mhz != 240) {
    cpu_freq_mhz = 80;
  }
  if (getCpuFrequencyMhz() != (uint32_t)cpu_freq_mhz) {
    setCpuFrequencyMhz(cpu_freq_mhz);
    logger(String("[Power] CPU Frequency adjusted to ") + String(cpu_freq_mhz) + " MHz", "info");
  }

  // Power down Bluetooth radio completely (not utilized by tally/cue light)
  btStop();

  logger(String("[Power] Low-Power Mode Applied: CPU @ ") + String(getCpuFrequencyMhz()) + 
         " MHz (APB: " + String(getApbFrequency() / 1000000) + " MHz). BT radio OFF.", "info-quiet");
}

void updateBrightness() {
  wakeDisplayFromDim();
  brightnessIndex = (brightnessIndex + 1) % (sizeof(brightnessLevels) / sizeof(brightnessLevels[0]));
  M5.Display.setBrightness(brightnessLevels[brightnessIndex]);
  logger(String("[Display] Brightness set to ") + String(brightnessLevels[brightnessIndex]), "info-quiet");
  renderScreen();
}

void printLocalTime() {
  renderScreen();
}

// ==========================================
// Embedded AsyncWebServer for Configuration
// ==========================================
void setupWebServer() {
  // Web Dashboard & Status Page
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    String html = F("<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
                    "<title>M5AtomS3R PoE Tally & Cue Controller</title><style>"
                    "body{font-family:-apple-system,BlinkMacSystemFont,sans-serif;background:#0f172a;color:#f1f5f9;padding:16px;max-width:620px;margin:auto}"
                    ".card{background:#1e293b;border:1px solid #334155;border-radius:12px;padding:20px;margin-bottom:16px;box-shadow:0 4px 6px rgba(0,0,0,0.3)}"
                    "h1{font-size:20px;margin:0 0 4px 0;color:#38bdf8}h2{font-size:15px;color:#94a3b8;margin:0 0 14px 0;text-transform:uppercase;letter-spacing:0.05em}"
                    ".badge{display:inline-block;padding:3px 8px;border-radius:9999px;font-size:11px;font-weight:700;margin-right:4px}"
                    ".badge-blue{background:#0284c7;color:#fff}.badge-green{background:#16a34a;color:#fff}.badge-purple{background:#7c3aed;color:#fff}.badge-amber{background:#d97706;color:#fff}.badge-red{background:#dc2626;color:#fff}.badge-cyan{background:#0891b2;color:#fff}"
                    "label{display:block;margin-top:12px;font-size:12px;font-weight:600;color:#94a3b8;text-transform:uppercase;letter-spacing:0.03em}"
                    "input,select{width:100%;box-sizing:border-box;background:#0f172a;border:1px solid #475569;color:#f8fafc;padding:10px;border-radius:6px;margin-top:4px;font-size:14px}"
                    "input:focus,select:focus{outline:none;border-color:#38bdf8}"
                    "button{background:#0284c7;color:white;font-weight:600;padding:11px 14px;border:none;border-radius:6px;cursor:pointer;font-size:14px}"
                    "button:hover{background:#0369a1}"
                    ".btn-scan{background:#059669;width:100%;margin-top:10px}.btn-scan:hover{background:#047857}"
                    ".btn-save{width:100%;margin-top:20px;background:#2563eb}.btn-save:hover{background:#1d4ed8}"
                    ".peer-item{background:#0f172a;border:1px solid #334155;border-radius:8px;padding:10px;margin-top:8px;display:flex;justify-content:space-between;align-items:center}"
                    ".peer-info{font-size:13px}.peer-name{font-weight:700;color:#e2e8f0}.peer-sub{font-size:11px;color:#94a3b8}"
                    ".btn-pair{padding:6px 12px;font-size:12px;background:#7c3aed;border-radius:4px}.btn-pair:hover{background:#6d28d9}"
                    ".grid-2{display:grid;grid-template-columns:1fr 1fr;gap:12px}.grid-3{display:grid;grid-template-columns:1fr 1fr 1fr;gap:10px}"
                    ".nav{display:flex;gap:8px;margin-bottom:14px;flex-wrap:wrap}"
                    ".nav a{background:#1e293b;border:1px solid #334155;color:#cbd5e1;padding:6px 12px;border-radius:6px;text-decoration:none;font-size:12px;font-weight:600}"
                    ".section-box{background:#172033;border:1px solid #334155;border-radius:8px;padding:14px;margin-top:14px}"
                    ".hint{font-size:12px;color:#94a3b8;margin-top:4px}"
                    "</style></head><body>"
                    "<div class='nav'><a href='/' style='border-color:#38bdf8;color:#38bdf8;'>Dashboard</a><a href='/wifi'>Wi-Fi Config &amp; Scan</a><a href='/rtpmidi'>rtpMIDI &amp; MTC</a><a href='/manual' target='_blank'>User Manual</a></div>"
                    "<div class='card'>"
                    "<h1>M5AtomS3R PoE Tally & Cue</h1>"
                    "<h2>Broadcast Cue & Tally Controller</h2>"
                    "<p style='margin:4px 0;'>Device: <strong>");
    html += DeviceName;
    html += F("</strong> (");
    html += listenerDeviceName;
    html += F(")</p><p style='margin:4px 0;'>Current Mode: ");
    if (operatingMode == "TP") html += F("<span class='badge badge-blue'>TP (Tally Arbiter)</span>");
    else if (operatingMode == "Presenter") html += F("<span class='badge badge-green'>Presenter (Tally Arbiter)</span>");
    else if (operatingMode == "TP_P2P") html += F("<span class='badge badge-purple'>TP Standalone (P2P)</span>");
    else if (operatingMode == "Presenter_P2P") html += F("<span class='badge badge-amber'>Presenter Standalone (P2P)</span>");
    else if (operatingMode == "ETC_CueSystem") html += F("<span class='badge badge-red'>ETC CueSystem Outstation</span>");
    else if (operatingMode == "NMOS_IS07") html += F("<span class='badge badge-cyan'>NMOS IS-07 Event & Tally</span>");
    else if (operatingMode == "Promptside") html += F("<span class='badge badge-purple'>Promptside Cue Light</span>");
    else if (operatingMode == "MSC_RTP_MIDI") html += F("<span class='badge badge-blue'>MSC over rtpMIDI</span>");
    else if (operatingMode == "vMix") html += F("<span class='badge badge-cyan'>vMix Tally (TCP 8099)</span>");
    else if (operatingMode == "SACN") html += F("<span class='badge badge-purple'>sACN DMX (UDP 5568)</span>");
    html += F("</p><p style='margin:4px 0;'>Network: <strong>");
    html += getNetworkModeStr();
    html += F(" (");
    html += useDHCP ? "DHCP" : "Static IP";
    html += F(")</strong> | IP: <strong>");
    html += getNetworkIPStr();
    html += F("</strong> | Double Buffer: <strong>");
    html += doubleBufferEnabled ? "32KB OK" : "Direct";
    html += F("</strong></p><p style='margin:4px 0;'>PoE Thermal: <strong>");
    html += cpu_freq_mhz == 80 ? "<span class='badge badge-green'>Eco (~35&deg;C)</span>" : (cpu_freq_mhz == 160 ? "<span class='badge badge-amber'>Balanced (~45&deg;C)</span>" : "<span class='badge badge-red'>Max (~58&deg;C)</span>");
    html += F("</strong> | CPU: <strong>");
    html += String(cpu_freq_mhz);
    html += F(" MHz</strong> | Radios: <strong>");
    html += wifiDisabledForEth ? "<span class='badge badge-blue'>OFF (PoE Link)</span>" : (wifi_keep_on_with_poe ? "<span class='badge badge-green'>Wi-Fi Dual-Active</span>" : "<span class='badge badge-purple'>Wi-Fi Active</span>");
    html += F("</strong> | Display: <strong>");
    html += screen_dimmed ? "Auto-Dimmed (10%)" : "Active";
    html += F("</strong></p>");
    if (usesTallyArbiter()) {
      String msgCopy = "";
      if (taStateMutex != NULL && xSemaphoreTake(taStateMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
        msgCopy = LastMessage;
        xSemaphoreGive(taStateMutex);
      } else {
        msgCopy = LastMessage;
      }
      html += F("<p style='margin:6px 0 0 0;font-size:12px;color:#cbd5e1;'>Last TA Chat: <strong>");
      html += msgCopy.length() > 0 ? msgCopy : String("(None)");
      html += F("</strong> &nbsp;<a href='#' onclick=\"fetch('/api/ta/clear_chat',{method:'POST'}).then(()=>location.reload());return false;\" style='color:#f87171;text-decoration:none;'>Clear</a></p>");
    }
    html += F("<p style='margin:8px 0 0 0;'><a href='/wifi' style='color:#34d399;text-decoration:none;font-weight:600;font-size:13px;margin-right:12px;'>&#128246; Wi-Fi AP Scanner &rarr;</a>"
              "<a href='/rtpmidi' style='color:#a78bfa;text-decoration:none;font-weight:600;font-size:13px;'>&#127925; rtpMIDI &amp; MTC mDNS &rarr;</a></p>"
              "</div><div class='card'>"
              "<form action='/save' method='POST'>"
              "<h2>Operating Mode & Role</h2>"
              "<label>Device Mode</label>"
              "<select name='mode' id='mode-select' onchange='updateModeUI()'>"
              "<option value='TP'");
    if (operatingMode == "TP") html += F(" selected");
    html += F(">TP (Technical Producer with Tally Arbiter)</option>"
              "<option value='Presenter'");
    if (operatingMode == "Presenter") html += F(" selected");
    html += F(">Presenter (with Tally Arbiter)</option>"
              "<option value='TP_P2P'");
    if (operatingMode == "TP_P2P") html += F(" selected");
    html += F(">TP no Tally Arbiter (P2P Master)</option>"
              "<option value='Presenter_P2P'");
    if (operatingMode == "Presenter_P2P") html += F(" selected");
    html += F(">Presenter no Tally Arbiter (P2P Slave)</option>"
              "<option value='ETC_CueSystem'");
    if (operatingMode == "ETC_CueSystem") html += F(" selected");
    html += F(">ETC CueSystem (Stage Cue Light Outstation)</option>"
              "<option value='NMOS_IS07'");
    if (operatingMode == "NMOS_IS07") html += F(" selected");
    html += F(">NMOS IS-07 Event & Tally (SMPTE ST 2110)</option>"
              "<option value='Promptside'");
    if (operatingMode == "Promptside") html += F(" selected");
    html += F(">Promptside (Theatrical Stage Cue Light - promptside.co)</option>"
              "<option value='MSC_RTP_MIDI'");
    if (operatingMode == "MSC_RTP_MIDI") html += F(" selected");
    html += F(">MIDI Show Control (MSC over rtpMIDI - RP-002)</option>"
              "<option value='RTP_MIDI'");
    if (operatingMode == "RTP_MIDI") html += F(" selected");
    html += F(">rtpMIDI / AppleMIDI Outstation</option>"
              "<option value='OSC'");
    if (operatingMode == "OSC") html += F(" selected");
    html += F(">OSC (Open Sound Control) Outstation</option>"
              "<option value='TSL_31'");
    if (operatingMode == "TSL_31") html += F(" selected");
    html += F(">TSL 3.1 Listener (UDP / TCP with centered name)</option>"
              "<option value='TSL_50'");
    if (operatingMode == "TSL_50") html += F(" selected");
    html += F(">TSL 5.0 Listener (UDP / TCP with centered name)</option>"
              "<option value='OSC_CueLight'");
    if (operatingMode == "OSC_CueLight") html += F(" selected");
    html += F(">OSC Cue Light (RSMCK iOS Protocol - Port 53000)</option>"
              "<option value='vMix'");
    if (operatingMode == "vMix") html += F(" selected");
    html += F(">vMix Tally (TCP API Port 8099)</option>"
              "<option value='SACN'");
    if (operatingMode == "SACN") html += F(" selected");
    html += F(">sACN (E1.31 DMX Receiver - UDP 5568)</option>"
              "</select>");
              // Requirement 1 & 4 & 9: Timezone & Global Peripherals
    html += F("<div class='section-box'>"
              "<h2>Timezone & Global Peripherals</h2>"
              "<div class='grid-2'>"
              "<div><label>Timezone (NTP Clock)</label>"
              "<select name='timezone_name' id='tz-select' onchange='toggleCustomTZ()'>"
              "<option value='Europe/London'");
    if (timezone_name == "Europe/London") html += F(" selected");
    html += F(">Europe/London (GMT/BST - Default)</option>"
              "<option value='UTC'");
    if (timezone_name == "UTC") html += F(" selected");
    html += F(">UTC / GMT</option>"
              "<option value='Europe/Paris'");
    if (timezone_name == "Europe/Paris") html += F(" selected");
    html += F(">Europe/Paris, Berlin, Rome (CET/CEST)</option>"
              "<option value='America/New_York'");
    if (timezone_name == "America/New_York") html += F(" selected");
    html += F(">America/New York (EST/EDT)</option>"
              "<option value='America/Chicago'");
    if (timezone_name == "America/Chicago") html += F(" selected");
    html += F(">America/Chicago (CST/CDT)</option>"
              "<option value='America/Denver'");
    if (timezone_name == "America/Denver") html += F(" selected");
    html += F(">America/Denver (MST/MDT)</option>"
              "<option value='America/Los_Angeles'");
    if (timezone_name == "America/Los_Angeles") html += F(" selected");
    html += F(">America/Los Angeles (PST/PDT)</option>"
              "<option value='Asia/Tokyo'");
    if (timezone_name == "Asia/Tokyo") html += F(" selected");
    html += F(">Asia/Tokyo (JST)</option>"
              "<option value='Australia/Sydney'");
    if (timezone_name == "Australia/Sydney") html += F(" selected");
    html += F(">Australia/Sydney (AEST/AEDT)</option>"
              "<option value='Custom'");
    if (timezone_name == "Custom") html += F(" selected");
    html += F(">Custom POSIX String</option></select></div>"
              "<div><label>Custom POSIX Timezone</label><input type='text' id='tz-custom' name='custom_tz_posix' value='");
    html += custom_tz_posix;
    html += F("' placeholder='GMT0BST,M3.5.0/1,M10.5.0'></div></div>"
              "<div class='grid-2' style='margin-top:10px;'>"
              "<div><label>MTC Reader from rtpMIDI</label><select name='mtc_reader'>"
              "<option value='0'");
    if (!mtc_reader_enabled) html += F(" selected");
    html += F(">Disabled (Show NTP Clock)</option><option value='1'");
    if (mtc_reader_enabled) html += F(" selected");
    html += F(">Enabled (Show Incoming MTC Timecode)</option></select></div>"
              "<div><label>M5Stack AtomENV Sensor (I2C Grove)</label><select name='env_sensor'>"
              "<option value='0'");
    if (!env_sensor_enabled) html += F(" selected");
    html += F(">Disabled</option><option value='1'");
    if (env_sensor_enabled) html += F(" selected");
    html += F(">Enabled (SHT30 + BMP280)</option></select></div></div>"
              "<div class='hint'>When MTC Reader is enabled, Screen 0 displays incoming MIDI Time Code (HH:MM:SS:FF) from quarter-frames & SysEx over AppleMIDI. When AtomENV is enabled, diagnostics & /api/env report environmental metrics.</div>"
              "</div>"

              // Section: Network IP Configuration
              "<div class='section-box'>"
              "<h2>Network IP Configuration</h2>"
              "<label>IP Assignment Mode</label>"
              "<select name='ip_dhcp' id='ip_dhcp' onchange='toggleIPFields()'>"
              "<option value='1'");
    if (useDHCP) html += F(" selected");
    html += F(">DHCP (Automatic)</option>"
              "<option value='0'");
    if (!useDHCP) html += F(" selected");
    html += F(">Static IP (Manual)</option>"
              "</select>"
              "<div id='static-ip-fields' style='display:");
    html += useDHCP ? "none" : "block";
    html += F(";'>"
              "<div class='grid-2'>"
              "<div><label>Static IP Address</label><input type='text' name='static_ip' value='");
    html += static_ip;
    html += F("' placeholder='192.168.1.150'></div>"
              "<div><label>Subnet Mask</label><input type='text' name='static_mask' value='");
    html += static_mask;
    html += F("' placeholder='255.255.255.0'></div></div>"
              "<div class='grid-2'>"
              "<div><label>Default Gateway</label><input type='text' name='static_gw' value='");
    html += static_gw;
    html += F("' placeholder='192.168.1.1'></div>"
              "<div><label>Primary DNS Server</label><input type='text' name='static_dns' value='");
    html += static_dns;
    html += F("' placeholder='8.8.8.8'></div></div>"
              "</div></div>"

              // Section: Power & Thermal Management (Item 10)
              "<div class='section-box'>"
              "<h2>Power & Thermal Management (PoE Heat Optimization)</h2>"
              "<div class='grid-2'>"
              "<div><label>CPU Clock Frequency</label>"
              "<select name='cpu_freq'>"
              "<option value='80'");
    if (cpu_freq_mhz == 80) html += F(" selected");
    html += F(">80 MHz (Eco - ~35&deg;C, Coolest & Recommended for PoE)</option>"
              "<option value='160'");
    if (cpu_freq_mhz == 160) html += F(" selected");
    html += F(">160 MHz (Balanced - ~45&deg;C)</option>"
              "<option value='240'");
    if (cpu_freq_mhz == 240) html += F(" selected");
    html += F(">240 MHz (Max Performance - ~58&deg;C Hot)</option>"
              "</select></div>"
              "<div><label>Display Auto-Dimming</label>"
              "<select name='dim_timeout'>"
              "<option value='0'");
    if (screen_dim_timeout_sec == 0) html += F(" selected");
    html += F(">Disabled (Always On at set brightness)</option>"
              "<option value='30'");
    if (screen_dim_timeout_sec == 30) html += F(" selected");
    html += F(">After 30s Idle (Dim to 10%)</option>"
              "<option value='60'");
    if (screen_dim_timeout_sec == 60) html += F(" selected");
    html += F(">After 60s Idle (Recommended)</option>"
              "<option value='180'");
    if (screen_dim_timeout_sec == 180) html += F(" selected");
    html += F(">After 3 Minutes Idle</option>"
              "</select></div></div>"
              "<div class='hint'>AtomPoE converts 48V PoE to 5V inside a sealed 24x24mm shell. Setting CPU to 80 MHz reduces core dynamic power by ~60% while maintaining the APB bus at 80 MHz (100% full W5500 SPI line-rate with &lt;1ms tally latency). Wi-Fi and Bluetooth radios are shut down when Ethernet is linked. Display auto-dims to 10% when idle and wakes instantly upon any live tally cue or button press.</div>"
              "</div>"

              // Section: Tally Arbiter (Item 3: Configurable TSL Port)
              "<div id='sec-ta' class='section-box'>"
              "<h2>Tally Arbiter Settings</h2>"
              "<div class='grid-2'>"
              "<div><label>Tally Arbiter Host / IP</label><input type='text' name='host' value='");
    html += tallyarbiter_host;
    html += F("'></div>"
              "<div><label>Socket.IO Port</label><input type='text' name='port' value='");
    html += tallyarbiter_port;
    html += F("'></div></div>"
              "<div class='grid-2'>"
              "<div><label>Listener Device Name</label><input type='text' name='devicename' value='");
    html += listenerDeviceName;
    html += F("'></div>"
              "<div><label>TSL Return Port (Default: 8910)</label><input type='number' name='tslport' value='");
    html += tallyarbiter_TSLport;
    html += F("'></div></div>"
              "<div class='hint'>Tally Arbiter connects over WebSockets (port 4455) for multi-source tally routing and returns TSL data on the configured TSL port.</div>"
              "</div>"

              // Section: Standalone P2P
              "<div id='sec-p2p' class='section-box'>"
              "<h2>Standalone P2P Settings (No Tally Arbiter)</h2>"
              "<div class='grid-2'>"
              "<div><label>Pairing Group</label><input type='text' name='group' value='");
    html += pairingGroup;
    html += F("'></div>"
              "<div><label>TSL 3.1 UDP Port</label><input type='text' name='tslport' value='");
    html += tallyarbiter_TSLport;
    html += F("'></div></div>"
              "<div class='grid-2'>"
              "<div><label>Paired Peer IP</label><input type='text' id='peerip' name='pairedip' value='");
    html += pairedTargetIP;
    html += F("' placeholder='e.g. 192.168.1.50'></div>"
              "<div><label>Paired Peer Name</label><input type='text' id='peername' name='pairedname' value='");
    html += pairedTargetName;
    html += F("' placeholder='e.g. Presenter-Cam1'></div></div>"
              "<div class='hint'>P2P mode communicates directly between units using TSL 3.1 UDP packets. Heartbeat runs at 0.25s (250ms); if &gt;4 missed (&gt;1000ms), unit flashes yellow and alerts DISCONNECTED.</div>"
              "</div>"

              // Section: Promptside Cue Light (Requirement 2)
              "<div id='sec-promptside' class='section-box'>"
              "<h2>Promptside Theatrical Cue Light (promptside.co)</h2>"
              "<div class='grid-3'>"
              "<div><label>Promptside UDP Port</label><input type='number' name='prompt_port' value='");
    html += String(promptside_port);
    html += F("'></div>"
              "<div><label>Channel / ID</label><input type='text' name='prompt_chan' value='");
    html += promptside_channel;
    html += F("'></div>"
              "<div><label>Wing Label Banner</label><input type='text' name='prompt_wing' value='");
    html += promptside_wing_label;
    html += F("'></div></div>"
              "<div class='hint'>Listens for /promptside/channel/[id]/standby (flashing red, button sends ACK back to console), /go (green), /off, and /text notes.</div>"
              "</div>"

              // Section: MIDI Show Control (MSC over rtpMIDI - Requirement 3)
              "<div id='sec-msc' class='section-box'>"
              "<h2>MIDI Show Control (MSC RP-002 over rtpMIDI)</h2>"
              "<div class='grid-3'>"
              "<div><label>RTP-MIDI Port</label><input type='number' name='msc_port' value='");
    html += String(msc_rtpmidi_port);
    html += F("'></div>"
              "<div><label>Device ID (127 = All-Call)</label><input type='number' name='msc_dev' min='0' max='127' value='");
    html += String(msc_device_id);
    html += F("'></div>"
              "<div><label>Command Format (127 = All)</label><input type='number' name='msc_fmt' min='0' max='127' value='");
    html += String(msc_cmd_format);
    html += F("'></div></div>"
              "<div class='hint'>Parses standard MSC SysEx commands: 01 GO (Green), 02 STOP (Red), 0B STANDBY+ (Flashing Red), decoding cue numbers (e.g. CUE 42.1).</div>"
              "</div>"

              // Section: ETC CueSystem
              "<div id='sec-cuesystem' class='section-box'>"
              "<h2>ETC CueSystem Configuration</h2>"
              "<div class='grid-2'>"
              "<div><label>CueSystem Hub Host / IP</label><input type='text' name='cue_host' value='");
    html += cuesystem_host;
    html += F("'></div>"
              "<div><label>CueSystem UDP Port</label><input type='number' name='cue_port' value='");
    html += String(cuesystem_port);
    html += F("'></div></div>"
              "<label>Cue Channel (1 - 32)</label><input type='number' name='cue_channel' min='1' max='32' value='");
    html += String(cuesystem_channel);
    html += F("'>"
              "<div class='hint'>Standby displays flashing red until acknowledged (solid red). Pressing button sends ACK to hub.</div>"
              "</div>"

              // Section: NMOS IS-07 (Item 1: DNS-SD auto discover or manual)
              "<div id='sec-nmos' class='section-box'>"
              "<h2>AMWA NMOS IS-07 Event & Tally</h2>"
              "<label>NMOS Registration Server Discovery</label>"
              "<select name='nmos_autodisc' id='nmos_autodisc'>"
              "<option value='1'");
    if (nmos_auto_discover) html += F(" selected");
    html += F(">Automatic via DNS-SD (_nmos-registration._tcp)</option>"
              "<option value='0'");
    if (!nmos_auto_discover) html += F(" selected");
    html += F(">Manual Server Host & Port</option>"
              "</select>"
              "<div class='grid-2'>"
              "<div><label>Manual Registry Host / IP</label><input type='text' name='nmos_host' value='");
    html += nmos_registry_host;
    html += F("'></div>"
              "<div><label>Manual Registry Port</label><input type='number' name='nmos_port' value='");
    html += String(nmos_registry_port);
    html += F("'></div></div>"
              "<label>Source / Device UUID</label><input type='text' name='nmos_source' value='");
    html += nmos_source_id;
    html += F("'>"
              "<div class='grid-3'>"
              "<div><label>Program Topic / Endpoint</label><input type='text' name='nmos_prg_topic' value='");
    html += nmos_program_topic;
    html += F("'></div>"
              "<div><label>Preview Topic / Endpoint</label><input type='text' name='nmos_pvw_topic' value='");
    html += nmos_preview_topic;
    html += F("'></div>"
              "<div><label>Aux Topic / Endpoint</label><input type='text' name='nmos_aux_topic' value='");
    html += nmos_aux_topic;
    html += F("'></div></div>"
              "<div class='hint'>Integrates with SMPTE ST 2110 IP broadcast routing: Program (Red), Preview (Green), Aux (Amber).</div>"
              "</div>"

              // Section: rtpMIDI / AppleMIDI
              "<div id='sec-rtpmidi' class='section-box'>"
              "<h2>rtpMIDI / AppleMIDI Configuration</h2>"
              "<div class='grid-3'>"
              "<div><label>RTP-MIDI UDP Port</label><input type='number' name='midi_port' value='");
    html += String(rtpmidi_port);
    html += F("'></div>"
              "<div><label>MIDI Channel (0 = Omni)</label><input type='number' name='midi_chan' min='0' max='16' value='");
    html += String(rtpmidi_channel);
    html += F("'></div>"
              "<div><label>Trigger Mode</label><select name='midi_trig'>"
              "<option value='0'");
    if (rtpmidi_trigger_type == 0) html += F(" selected");
    html += F(">Note On / Note Off</option><option value='1'");
    if (rtpmidi_trigger_type == 1) html += F(" selected");
    html += F(">Control Change (CC)</option><option value='2'");
    if (rtpmidi_trigger_type == 2) html += F(" selected");
    html += F(">Program Change (PC)</option></select></div></div>"
              "<p style='font-size:12px;color:#94a3b8;margin:8px 0 4px 0;'>State Triggers (Priority Order: Red &gt; Flash Red &gt; Green &gt; Yellow &gt; Blue &gt; White):</p>"
              "<div class='grid-3'>"
              "<div><label>1. Red Note/CC/PC</label><input type='number' name='midi_red' value='");
    html += String(rtpmidi_num_red);
    html += F("'></div>"
              "<div><label>2. Flash Red Note/CC/PC</label><input type='number' name='midi_flash' value='");
    html += String(rtpmidi_num_flash_red);
    html += F("'></div>"
              "<div><label>3. Green Note/CC/PC</label><input type='number' name='midi_green' value='");
    html += String(rtpmidi_num_green);
    html += F("'></div>"
              "<div><label>4. Yellow Note/CC/PC</label><input type='number' name='midi_yellow' value='");
    html += String(rtpmidi_num_yellow);
    html += F("'></div>"
              "<div><label>5. Blue Note/CC/PC</label><input type='number' name='midi_blue' value='");
    html += String(rtpmidi_num_blue);
    html += F("'></div>"
              "<div><label>6. White Note/CC/PC</label><input type='number' name='midi_white' value='");
    html += String(rtpmidi_num_white);
    html += F("'></div></div>"
              "<div class='hint'>Connects directly to DAWs (Logic, Pro Tools, QLab, Ableton, rtpMIDI) via AppleMIDI session on UDP port 5004.</div>"
              "</div>"

              // Section: MIDI Button Return Action (Requirement 6)
              "<div id='sec-midibtn' class='section-box'>"
              "<h2>MIDI Button Return Message (Feedback to DAW / Desk)</h2>"
              "<div class='grid-3'>"
              "<div><label>Button Message Type</label><select name='midi_btn_type'>"
              "<option value='0'");
    if (midi_btn_type == 0) html += F(" selected");
    html += F(">Disabled (None)</option><option value='1'");
    if (midi_btn_type == 1) html += F(" selected");
    html += F(">Note (Momentary)</option><option value='2'");
    if (midi_btn_type == 2) html += F(" selected");
    html += F(">Note (Toggle)</option><option value='3'");
    if (midi_btn_type == 3) html += F(" selected");
    html += F(">Control Change (Momentary)</option><option value='4'");
    if (midi_btn_type == 4) html += F(" selected");
    html += F(">Control Change (Toggle)</option><option value='5'");
    if (midi_btn_type == 5) html += F(" selected");
    html += F(">Program Change</option></select></div>"
              "<div><label>MIDI Channel (1-16)</label><input type='number' name='midi_btn_chan' min='1' max='16' value='");
    html += String(midi_btn_channel);
    html += F("'></div>"
              "<div><label>Note / CC / PC Number (0-127)</label><input type='number' name='midi_btn_num' min='0' max='127' value='");
    html += String(midi_btn_number);
    html += F("'></div></div>"
              "<div class='grid-2' style='margin-top:10px;'>"
              "<div><label>Press Value / Velocity (0-127)</label><input type='number' name='midi_btn_press' min='0' max='127' value='");
    html += String(midi_btn_val_press);
    html += F("'></div>"
              "<div><label>Release Value / Velocity (0-127)</label><input type='number' name='midi_btn_release' min='0' max='127' value='");
    html += String(midi_btn_val_release);
    html += F("'></div></div>"
              "<div class='hint'>When the hardware screen button is pressed in MIDI modes, transmits configured MIDI message back to host over rtpMIDI.</div>"
              "</div>"

              // Section: OSC (Open Sound Control)
              "<div id='sec-osc' class='section-box'>"
              "<h2>OSC (Open Sound Control) Configuration</h2>"
              "<div class='grid-2'>"
              "<div><label>OSC UDP Port</label><input type='number' name='osc_port' value='");
    html += String(osc_port);
    html += F("'></div>"
              "<div><label>Address Prefix</label><input type='text' name='osc_prefix' value='");
    html += osc_prefix;
    html += F("'></div></div>"
              "<label>Custom Text Message (Replaces Device Name, scrolls if long)</label><input type='text' name='osc_msg' value='");
    html += osc_custom_message;
    html += F("'>"
              "<div class='hint'>Listens for /cuelight/red, /flashred, /green, /yellow, /blue, /white [1/0] and /cuelight/text [string].</div>"
              "</div>"

              // Section: TSL 3.1 Listener (Item 2)
              "<div id='sec-tsl31' class='section-box'>"
              "<h2>TSL 3.1 Listener Settings</h2>"
              "<div class='grid-2'>"
              "<div><label>TSL 3.1 Port</label><input type='number' name='tsl31_port' value='");
    html += String(tsl31_port);
    html += F("'></div>"
              "<div><label>Transport Protocol</label><select name='tsl31_trans'>"
              "<option value='UDP'");
    if (tsl31_transport == "UDP") html += F(" selected");
    html += F(">UDP</option><option value='TCP'");
    if (tsl31_transport == "TCP") html += F(" selected");
    html += F(">TCP</option></select></div></div>"
              "<label>Display Address Filter (0 = Any/All)</label><input type='number' name='tsl31_addr' min='0' max='127' value='");
    html += String(tsl31_address);
    html += F("'>"
              "<div class='hint'>Decodes standard 18-byte TSL 3.1 packets; displays tally status and source name prominently in the centre.</div>"
              "</div>"

              // Section: TSL 5.0 Listener (Item 5)
              "<div id='sec-tsl50' class='section-box'>"
              "<h2>TSL 5.0 Listener Settings</h2>"
              "<div class='grid-2'>"
              "<div><label>TSL 5.0 Port</label><input type='number' name='tsl50_port' value='");
    html += String(tsl50_port);
    html += F("'></div>"
              "<div><label>Transport Protocol</label><select name='tsl50_trans'>"
              "<option value='UDP'");
    if (tsl50_transport == "UDP") html += F(" selected");
    html += F(">UDP</option><option value='TCP'");
    if (tsl50_transport == "TCP") html += F(" selected");
    html += F(">TCP</option></select></div></div>"
              "<div class='grid-2'>"
              "<div><label>Screen Index Filter</label><input type='number' name='tsl50_screen' value='");
    html += String(tsl50_screen);
    html += F("'></div>"
              "<div><label>Display Index Filter (0 = Any)</label><input type='number' name='tsl50_idx' value='");
    html += String(tsl50_index);
    html += F("'></div></div>"
              "<div class='hint'>Decodes TSL 5.0 binary packets (4 tally bits + UTF-8 display text) and displays name in the centre.</div>"
              "</div>"

              // Section: OSC Cue Light (Item 6: RSMCK iOS Protocol)
              "<div id='sec-osccue' class='section-box'>"
              "<h2>OSC Cue Light (RSMCK iOS Protocol)</h2>"
              "<div class='grid-2'>"
              "<div><label>UDP Listen Port (Default: 53000)</label><input type='number' name='osccue_port' value='");
    html += String(osccue_port);
    html += F("'></div>"
              "<div><label>Station ID (e.g. 1, 2, A, B)</label><input type='text' name='osccue_station' value='");
    html += osccue_station_id;
    html += F("'></div></div>"
              "<label>Persistent Top Banner Text</label><input type='text' name='osccue_banner' value='");
    html += osccue_banner;
    html += F("'>"
              "<div class='hint'>Matches /cuelight/[station]/standby_ack (flashing red with button ACK return), /standby (solid red), /go (green), /off, and /banner.</div>"
              "</div>"

              // Section: vMix Live Production Tally (TCP API Port 8099)
              "<div id='sec-vmix' class='section-box'>"
              "<h2>vMix Live Production Tally (TCP API)</h2>"
              "<div class='grid-2'>"
              "<div><label>vMix Workstation Host / IP</label><input type='text' name='vmix_host' value='");
    html += vmix_host;
    html += F("' placeholder='192.168.1.100'></div>"
              "<div><label>vMix TCP API Port (Default: 8099)</label><input type='number' name='vmix_port' value='");
    html += String(vmix_port);
    html += F("'></div></div>"
              "<div class='grid-2'>"
              "<div><label>vMix Input Number (1 - 999)</label><input type='number' name='vmix_input' min='1' max='999' value='");
    html += String(vmix_input);
    html += F("'></div>"
              "<div><label>Custom Display Label (Optional)</label><input type='text' name='vmix_label' value='");
    html += vmix_label;
    html += F("' placeholder='e.g. CAM 1'></div></div>"
              "<div><label>Screen Button Action</label><select name='vmix_btn'>"
              "<option value='0'");
    if (vmix_btn_action == 0) html += F(" selected");
    html += F(">Switch Diagnostics Screen (Safe Default)</option><option value='1'");
    if (vmix_btn_action == 1) html += F(" selected");
    html += F(">Send Input to Preview (FUNCTION PreviewInput)</option><option value='2'");
    if (vmix_btn_action == 2) html += F(" selected");
    html += F(">Cut Input to Program (FUNCTION ActiveInput)</option></select></div>"
              "<div class='hint'>Subscribes natively to vMix TCP API (SUBSCRIBE TALLY on port 8099). Red = Program (1), Green = Preview (2), Black = Off (0).</div>"
              "</div>"

              // Section: sACN (E1.31 DMX) Receiver
              "<div id='sec-sacn' class='section-box'>"
              "<h2>sACN (E1.31 DMX) Receiver (UDP 5568)</h2>"
              "<div class='grid-3'>"
              "<div><label>DMX Universe (1-63999)</label><input type='number' id='sacn_uni' name='sacn_uni' min='1' max='63999' oninput='updateSacnMulticastPreview()' value='");
    html += String(sacn_universe);
    html += F("'></div>"
              "<div><label>Trigger Threshold (1-255)</label><input type='number' name='sacn_thr' min='1' max='255' value='");
    html += String(sacn_threshold);
    html += F("'></div>"
              "<div><label>Display Label (Optional)</label><input type='text' id='sacn_lbl' name='sacn_lbl' value='");
    html += sacn_label;
    html += F("' placeholder='e.g. STAGE DMX'></div></div>"
              "<div class='hint' style='margin-top:8px;color:#c084fc;'>"
              "Multicast Group: <strong id='sacn-mcast-preview'>");
    html += computeSacnMulticast(sacn_universe);
    html += F("</strong> (UDP 5568)");
    if (sacn_source_name.length() > 0 || sacn_source_ip.length() > 0) {
      html += F(" &bull; Last Sender: <strong>");
      html += (sacn_source_name.length() > 0 ? sacn_source_name : String("sACN Source"));
      if (sacn_source_ip.length() > 0) {
        html += F(" (");
        html += sacn_source_ip;
        html += F(")");
      }
      html += F("</strong>");
    }
    html += F("</div>"
              "<div class='grid-3' style='margin-top:8px;'>"
              "<div><label>Red Ch (0=Off, 1-512)</label><input type='number' name='sacn_red' min='0' max='512' value='");
    html += String(sacn_ch_red);
    html += F("'></div>"
              "<div><label>Green Ch (0=Off, 1-512)</label><input type='number' name='sacn_green' min='0' max='512' value='");
    html += String(sacn_ch_green);
    html += F("'></div>"
              "<div><label>Yellow Ch (0=Off, 1-512)</label><input type='number' name='sacn_yellow' min='0' max='512' value='");
    html += String(sacn_ch_yellow);
    html += F("'></div>"
              "<div><label>Blue Ch (0=Off, 1-512)</label><input type='number' name='sacn_blue' min='0' max='512' value='");
    html += String(sacn_ch_blue);
    html += F("'></div>"
              "<div><label>Purple Ch (0=Off, 1-512)</label><input type='number' name='sacn_purple' min='0' max='512' value='");
    html += String(sacn_ch_purple);
    html += F("'></div>"
              "<div><label>Orange Ch (0=Off, 1-512)</label><input type='number' name='sacn_orange' min='0' max='512' value='");
    html += String(sacn_ch_orange);
    html += F("'></div></div>"
              "<div class='hint'>Receives E1.31 Multicast (239.255.Hi.Lo) or Unicast on UDP 5568. Priority: Red &gt; Green &gt; Yellow &gt; Blue &gt; Purple &gt; Orange.</div>"
              "</div>"

              "<button type='submit' class='btn-save'>Save Settings & Apply</button>"
              "</form></div>"

              // Discovery Card (Visible for P2P modes)
              "<div id='sec-p2p-scan' class='card'>"
              "<h2>Zero-Conf P2P Discovery (mDNS / DNS-SD)</h2>"
              "<p style='font-size:13px;color:#94a3b8;margin:0 0 10px 0;'>Discover and pair directly with other TP and Presenter units on this local subnet without running Tally Arbiter.</p>"
              "<button type='button' class='btn-scan' onclick='scanPeers()'>Scan for Local CueLX / TSL Peers</button>"
              "<div id='peers-list' style='margin-top:12px;'></div>"
              "</div>"

              // Art-Net & E1.31 sACN Console Discovery Card (Visible in SACN mode)
              "<div id='sec-sacn-scan' class='card'>"
              "<h2>Lighting Console Discovery (Art-Net + E1.31 sACN)</h2>"
              "<p style='font-size:13px;color:#94a3b8;margin:0 0 10px 0;'>Broadcasts Art-Net <code>ArtPoll</code> (UDP 6454) to locate console IPs &amp; Port-Addresses (mapped PA+1 &rarr; sACN Universe &amp; <code>239.255.Hi.Lo</code>) and joins ANSI E1.31 Universe Discovery (<code>239.255.250.214:5568</code>).</p>"
              "<button type='button' class='btn-scan' onclick='scanSacnConsoles()'>Scan Consoles (Art-Net + sACN)</button>"
              "<div id='sacn-consoles-list' style='margin-top:12px;'></div>"
              "</div>"

              "<script>"
              "function toggleIPFields(){"
              "  var isDhcp = document.getElementById('ip_dhcp').value === '1';"
              "  document.getElementById('static-ip-fields').style.display = isDhcp ? 'none' : 'block';"
              "}"
              "function toggleCustomTZ(){"
              "  var isCustom = document.getElementById('tz-select').value === 'Custom';"
              "  document.getElementById('tz-custom').style.display = isCustom ? 'block' : 'none';"
              "}"
              "function updateSacnMulticastPreview(){"
              "  var el = document.getElementById('sacn_uni');"
              "  var pv = document.getElementById('sacn-mcast-preview');"
              "  if(!el || !pv) return;"
              "  var u = Math.max(1, Math.min(63999, parseInt(el.value, 10) || 1));"
              "  pv.textContent = '239.255.' + ((u >> 8) & 255) + '.' + (u & 255);"
              "}"
              "function updateModeUI(){"
              "  var m = document.getElementById('mode-select').value;"
              "  document.getElementById('sec-ta').style.display = (m==='TP'||m==='Presenter') ? 'block' : 'none';"
              "  document.getElementById('sec-p2p').style.display = (m==='TP_P2P'||m==='Presenter_P2P') ? 'block' : 'none';"
              "  document.getElementById('sec-p2p-scan').style.display = (m==='TP_P2P'||m==='Presenter_P2P') ? 'block' : 'none';"
              "  document.getElementById('sec-promptside').style.display = (m==='Promptside') ? 'block' : 'none';"
              "  document.getElementById('sec-msc').style.display = (m==='MSC_RTP_MIDI') ? 'block' : 'none';"
              "  document.getElementById('sec-cuesystem').style.display = (m==='ETC_CueSystem') ? 'block' : 'none';"
              "  document.getElementById('sec-nmos').style.display = (m==='NMOS_IS07') ? 'block' : 'none';"
              "  document.getElementById('sec-rtpmidi').style.display = (m==='RTP_MIDI') ? 'block' : 'none';"
              "  document.getElementById('sec-midibtn').style.display = (m==='RTP_MIDI'||m==='MSC_RTP_MIDI') ? 'block' : 'none';"
              "  document.getElementById('sec-osc').style.display = (m==='OSC') ? 'block' : 'none';"
              "  document.getElementById('sec-tsl31').style.display = (m==='TSL_31') ? 'block' : 'none';"
              "  document.getElementById('sec-tsl50').style.display = (m==='TSL_50') ? 'block' : 'none';"
              "  document.getElementById('sec-osccue').style.display = (m==='OSC_CueLight') ? 'block' : 'none';"
              "  document.getElementById('sec-vmix').style.display = (m==='vMix') ? 'block' : 'none';"
              "  document.getElementById('sec-sacn').style.display = (m==='SACN') ? 'block' : 'none';"
              "  document.getElementById('sec-sacn-scan').style.display = (m==='SACN') ? 'block' : 'none';"
              "}"
              "updateModeUI();"
              "toggleCustomTZ();"
              "async function scanSacnConsoles(){"
              "  const list = document.getElementById('sacn-consoles-list');"
              "  list.innerHTML = '<p style=\"color:#c084fc;font-size:13px;\">Broadcasting ArtPoll (UDP 6454) &amp; listening on E1.31 Discovery (239.255.250.214:5568)...</p>';"
              "  try {"
              "    await fetch('/api/sacn/discover?start=1');"
              "    let data = null;"
              "    for (let i = 0; i < 8; i++) {"
              "      await new Promise(r => setTimeout(r, 450));"
              "      const res = await fetch('/api/sacn/discover');"
              "      data = await res.json();"
              "      if (data && !data.scanning) break;"
              "    }"
              "    const consoles = (data && data.consoles) ? data.consoles : [];"
              "    if (!consoles.length) {"
              "      list.innerHTML = '<p style=\"color:#94a3b8;font-size:13px;\">No consoles answered ArtPoll or E1.31 Universe Discovery. Verify console sACN/Art-Net output is enabled on this VLAN.</p>';"
              "      return;"
              "    }"
              "    let out = '';"
              "    consoles.forEach(c => {"
              "      const isArt = c.protocol === 'Art-Net';"
              "      const badge = isArt ? 'background:#78350f;color:#fde68a;border:1px solid #d97706;' : 'background:#581c87;color:#e9d5ff;border:1px solid #9333ea;';"
              "      let uniBtns = '';"
              "      (c.universes || []).forEach(u => {"
              "        uniBtns += `<button type=\"button\" class=\"btn-pair\" style=\"margin:4px 6px 0 0;\" onclick=\"selectSacnUniverse(${u.universe})\">Use Uni ${u.universe} (${u.multicastIp})</button>`;"
              "      });"
              "      const paInfo = (isArt && c.artnetPortAddr >= 0) ? ` | Art-Net PA ${c.artnetPortAddr} (&rarr; +1 sACN)` : '';"
              "      out += `<div class=\"peer-item\" style=\"flex-direction:column;align-items:flex-start;gap:6px;\">"
              "        <div class=\"peer-info\">"
              "          <div class=\"peer-name\">${c.name} <span class=\"badge\" style=\"${badge}\">${c.protocol}</span></div>"
              "          <div class=\"peer-sub\">Console IP: ${c.ip} | UDP Port: ${c.port}${paInfo}</div>"
              "        </div>"
              "        <div>${uniBtns}</div>"
              "      </div>`;"
              "    });"
              "    list.innerHTML = out;"
              "  } catch(e) {"
              "    list.innerHTML = '<p style=\"color:#ef4444;font-size:13px;\">Console scan failed: ' + e.message + '</p>';"
              "  }"
              "}"
              "async function selectSacnUniverse(uni){"
              "  const inp = document.getElementById('sacn_uni');"
              "  if(inp) inp.value = uni;"
              "  updateSacnMulticastPreview();"
              "  const fd = new FormData();"
              "  fd.append('universe', String(uni));"
              "  const res = await fetch('/api/sacn/select', { method: 'POST', body: fd });"
              "  const j = await res.json();"
              "  const list = document.getElementById('sacn-consoles-list');"
              "  if(j && j.success && list){"
              "    const note = document.createElement('p');"
              "    note.style.cssText = 'color:#34d399;font-size:12px;margin-top:8px;';"
              "    note.textContent = 'Joined sACN Universe ' + j.universe + ' multicast ' + j.multicastIp + ' (saved to NVS)!';"
              "    list.prepend(note);"
              "  }"
              "}"
              "async function scanPeers(){"
              "  const list = document.getElementById('peers-list');"
              "  list.innerHTML = '<p style=\"color:#38bdf8;font-size:13px;\">Scanning network for _cuelx-tally._udp services...</p>';"
              "  try {"
              "    const res = await fetch('/api/discover');"
              "    const peers = await res.json();"
              "    if (!peers || peers.length === 0) {"
              "      list.innerHTML = '<p style=\"color:#94a3b8;font-size:13px;\">No peers found. Ensure target units are powered on and on the same subnet.</p>';"
              "      return;"
              "    }"
              "    let html = '';"
              "    peers.forEach(p => {"
              "      html += `<div class=\"peer-item\">"
              "        <div class=\"peer-info\">"
              "          <div class=\"peer-name\">${p.name || p.hostname} <span class=\"badge badge-purple\">${p.role || 'device'}</span></div>"
              "          <div class=\"peer-sub\">IP: ${p.ip} | Port: ${p.port} | Group: ${p.group || 'default'}</div>"
              "        </div>"
              "        <button type=\"button\" class=\"btn-pair\" onclick=\"pairPeer('${p.ip}','${p.name || p.hostname}','${p.group || ''}')\">Pair</button>"
              "      </div>`;"
              "    });"
              "    list.innerHTML = html;"
              "  } catch(e) {"
              "    list.innerHTML = '<p style=\"color:#ef4444;font-size:13px;\">Scan failed: ' + e.message + '</p>';"
              "  }"
              "}"
              "async function pairPeer(ip, name, group){"
              "  document.getElementById('peerip').value = ip;"
              "  document.getElementById('peername').value = name;"
              "  const fd = new FormData();"
              "  fd.append('ip', ip);"
              "  fd.append('name', name);"
              "  if(group) fd.append('group', group);"
              "  await fetch('/api/pair', { method: 'POST', body: fd });"
              "  alert('Paired with ' + name + ' (' + ip + ')! Settings updated.');"
              "}"
              "</script>"
              "</body></html>");
    request->send(200, "text/html", html);
  });

  // REST API: GET Config
  server.on("/api/config", HTTP_GET, [](AsyncWebServerRequest *request) {
    JSONVar obj;
    obj["operatingMode"] = operatingMode;
    obj["useDHCP"] = useDHCP;
    obj["staticIP"] = static_ip;
    obj["staticMask"] = static_mask;
    obj["staticGW"] = static_gw;
    obj["staticDNS"] = static_dns;
    obj["cuesystemHost"] = cuesystem_host;
    obj["cuesystemPort"] = cuesystem_port;
    obj["cuesystemChannel"] = cuesystem_channel;
    obj["cuesystemAckActive"] = cuesystem_ack_active;
    obj["cuesystemStandbyActive"] = cuesystem_standby_active;
    obj["nmosHost"] = nmos_registry_host;
    obj["nmosPort"] = nmos_registry_port;
    obj["nmosSource"] = nmos_source_id;
    obj["nmosTopic"] = nmos_program_topic;
    obj["nmosPrgTopic"] = nmos_program_topic;
    obj["nmosPvwTopic"] = nmos_preview_topic;
    obj["nmosAuxTopic"] = nmos_aux_topic;
    obj["nmosOnAir"] = nmos_is_on_air;
    obj["midiPort"] = rtpmidi_port;
    obj["midiChan"] = rtpmidi_channel;
    obj["midiTrig"] = rtpmidi_trigger_type;
    obj["oscPort"] = osc_port;
    obj["oscPrefix"] = osc_prefix;
    obj["oscMsg"] = osc_custom_message;
    obj["rotation"] = getPhysicalRotationDegrees();
    obj["pairingGroup"] = pairingGroup;
    obj["pairedTargetIP"] = pairedTargetIP;
    obj["pairedTargetName"] = pairedTargetName;
    obj["isPresenter"] = isPresenter();
    obj["isTP"] = isTP();
    obj["isP2P"] = isP2PMode();
    obj["isCueSystem"] = isETCCueSystem();
    obj["isNMOS"] = isNMOSIS07();
    obj["isRTPMidi"] = isRTPMidi();
    obj["isOSC"] = isOSC();
    obj["isTSL31"] = isTSL31Listener();
    obj["isTSL50"] = isTSL50Listener();
    obj["isOSCCueLight"] = isOSCCueLight();
    obj["isVmix"] = isVmix();
    obj["isSACN"] = isSACN();
    obj["sacnPort"] = sacn_port;
    obj["sacnUniverse"] = sacn_universe;
    obj["sacnMulticastIp"] = computeSacnMulticast(sacn_universe);
    obj["sacnThreshold"] = sacn_threshold;
    obj["sacnLabel"] = sacn_label;
    obj["sacnSource"] = sacn_source_name;
    obj["sacnSourceIp"] = sacn_source_ip;
    obj["sacnChRed"] = sacn_ch_red;
    obj["sacnChGreen"] = sacn_ch_green;
    obj["sacnChYellow"] = sacn_ch_yellow;
    obj["sacnChBlue"] = sacn_ch_blue;
    obj["sacnChPurple"] = sacn_ch_purple;
    obj["sacnChOrange"] = sacn_ch_orange;
    obj["vmixHost"] = vmix_host;
    obj["vmixPort"] = vmix_port;
    obj["vmixInput"] = vmix_input;
    obj["vmixLabel"] = vmix_label;
    obj["vmixBtnAction"] = vmix_btn_action;
    obj["vmixConnected"] = vmixConnected;
    obj["vmixTallyState"] = vmix_tally_val;
    obj["nmosAutoDisc"] = nmos_auto_discover;
    obj["tsl31Port"] = tsl31_port;
    obj["tsl31Transport"] = tsl31_transport;
    obj["tsl31Address"] = tsl31_address;
    obj["tsl31Name"] = tsl31_name;
    obj["tsl50Port"] = tsl50_port;
    obj["tsl50Transport"] = tsl50_transport;
    obj["tsl50Screen"] = tsl50_screen;
    obj["tsl50Index"] = tsl50_index;
    obj["tsl50Name"] = tsl50_name;
    obj["oscCuePort"] = osccue_port;
    obj["timezone"] = timezone_name;
    obj["customTZPosix"] = custom_tz_posix;
    obj["mtcReader"] = mtc_reader_enabled;
    obj["mtcTimecode"] = mtc_timecode_str;
    obj["envEnabled"] = env_sensor_enabled;
    obj["envDetected"] = env_sensor_detected;
    obj["envTemp"] = env_temperature;
    obj["envHum"] = env_humidity;
    obj["envPress"] = env_pressure;
    obj["promptPort"] = promptside_port;
    obj["promptChannel"] = promptside_channel;
    obj["promptWing"] = promptside_wing_label;
    obj["promptText"] = promptside_cue_text;
    obj["promptState"] = promptside_state;
    obj["promptAckDone"] = promptside_ack_done;
    obj["mscPort"] = msc_rtpmidi_port;
    obj["mscDevId"] = msc_device_id;
    obj["mscCmdFmt"] = msc_cmd_format;
    obj["mscCurrentCue"] = msc_current_cue;
    obj["mscLastCmd"] = msc_last_command;
    obj["mscState"] = msc_state;
    obj["midiBtnType"] = midi_btn_type;
    obj["midiBtnChan"] = midi_btn_channel;
    obj["midiBtnNum"] = midi_btn_number;
    obj["midiBtnPress"] = midi_btn_val_press;
    obj["midiBtnRelease"] = midi_btn_val_release;
    obj["p2pDisconnected"] = p2p_disconnected_state;
    obj["p2pMissed"] = p2p_missed_heartbeats;
    obj["oscCueStation"] = osccue_station_id;
    obj["oscCueBanner"] = osccue_banner;
    obj["oscCueMessage"] = osccue_message;
    obj["oscCueState"] = osccue_state;
    obj["oscCueAckDone"] = osccue_ack_done;
    obj["wifiDisabledForEth"] = wifiDisabledForEth;
    obj["presenterCueActive"] = presenterCueActive;
    obj["host"] = tallyarbiter_host;
    obj["port"] = tallyarbiter_port;
    obj["tslPort"] = tallyarbiter_TSLport;
    obj["listenerName"] = listenerDeviceName;
    if (taStateMutex != NULL && xSemaphoreTake(taStateMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
      obj["deviceId"] = DeviceId;
      obj["deviceName"] = DeviceName;
      obj["actualType"] = actualType;
      obj["actualColor"] = actualColor;
      obj["lastMessage"] = LastMessage;
      xSemaphoreGive(taStateMutex);
    } else {
      obj["deviceId"] = DeviceId;
      obj["deviceName"] = DeviceName;
      obj["actualType"] = actualType;
      obj["actualColor"] = actualColor;
      obj["lastMessage"] = LastMessage;
    }
    obj["doubleBuffer"] = doubleBufferEnabled;
    obj["wifiSsid"] = wifi_ssid;
    obj["wifiKeepOn"] = wifi_keep_on_with_poe;
    obj["rtpMidiSession"] = rtpmidi_session_name;
    obj["rtpMidiMdns"] = rtpmidi_mdns_enabled;
    obj["rtpMidiPeerHost"] = rtpmidi_peer_host;
    obj["rtpMidiPeerPort"] = rtpmidi_peer_port;
    obj["rtpMidiConnected"] = rtpmidi_session_connected;
    obj["mtcPort"] = mtc_rtpmidi_port;
    obj["mtcSession"] = mtc_session_name;
    obj["mtcMdns"] = mtc_mdns_enabled;
    obj["mtcPeerHost"] = mtc_peer_host;
    obj["mtcPeerPort"] = mtc_peer_port;
    obj["mtcConnected"] = mtc_session_connected;
    obj["mode"] = isEthernetActive() ? "ETH" : "WIFI";
    obj["ip"] = getNetworkIPStr();
    request->send(200, "application/json", JSON.stringify(obj));
  });

  // REST API: POST /api/ta/clear_chat - Clear displayed Tally Arbiter chat message
  server.on("/api/ta/clear_chat", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (taStateMutex != NULL && xSemaphoreTake(taStateMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
      LastMessage = "";
      xSemaphoreGive(taStateMutex);
    } else {
      LastMessage = "";
    }
    tallyStateChanged = true;
    request->send(200, "application/json", "{\"success\":true}");
  });

  // REST API: GET /api/env - AtomENV Sensor cached reading (Requirement 9)
  server.on("/api/env", HTTP_GET, [](AsyncWebServerRequest *request) {
    JSONVar obj;
    obj["enabled"] = env_sensor_enabled;
    obj["detected"] = env_sensor_detected;
    obj["temperature"] = env_temperature;
    obj["humidity"] = env_humidity;
    obj["pressure"] = env_pressure;
    obj["unit_temp"] = "C";
    obj["unit_press"] = "hPa";
    request->send(200, "application/json", JSON.stringify(obj));
  });

  // REST API: GET /api/power - Power & Thermal Telemetry (Item 10)
  server.on("/api/power", HTTP_GET, [](AsyncWebServerRequest *request) {
    float est_watts = 0.42f;
    if (cpu_freq_mhz == 160) est_watts += 0.22f;
    else if (cpu_freq_mhz == 240) est_watts += 0.48f;
    if (!wifiDisabledForEth) est_watts += 0.32f;
    if (!screen_dimmed) est_watts += 0.12f;

    float est_temp = 32.0f + (est_watts * 19.5f);

    String json = "{";
    json += "\"cpu_freq_mhz\":" + String(getCpuFrequencyMhz()) + ",";
    json += "\"apb_freq_hz\":" + String(getApbFrequency()) + ",";
    json += "\"screen_dim_timeout_sec\":" + String(screen_dim_timeout_sec) + ",";
    json += "\"screen_dimmed\":" + String(screen_dimmed ? "true" : "false") + ",";
    json += "\"wifi_radio_off\":" + String(wifiDisabledForEth ? "true" : "false") + ",";
    json += "\"estimated_power_watts\":" + String(est_watts, 2) + ",";
    json += "\"estimated_poe_temp_c\":" + String(est_temp, 1);
    json += "}";
    request->send(200, "application/json", json);
  });

  // ==========================================
  // Dedicated Wi-Fi Configuration & AP Scanner (/wifi)
  // ==========================================
  server.on("/wifi", HTTP_GET, [](AsyncWebServerRequest *request) {
    String wHtml = F("<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
                     "<title>Wi-Fi Config - M5AtomS3R PoE</title><style>"
                     "body{font-family:-apple-system,BlinkMacSystemFont,sans-serif;background:#0f172a;color:#f1f5f9;padding:16px;max-width:660px;margin:auto}"
                     ".card{background:#1e293b;border:1px solid #334155;border-radius:12px;padding:20px;margin-bottom:16px}"
                     "h1{font-size:20px;margin:0 0 6px 0;color:#38bdf8}h2{font-size:15px;color:#94a3b8;margin:0 0 12px 0;text-transform:uppercase}"
                     "label{display:block;margin-top:12px;font-size:12px;font-weight:600;color:#94a3b8;text-transform:uppercase}"
                     "input,select{width:100%;box-sizing:border-box;background:#0f172a;border:1px solid #475569;color:#f8fafc;padding:10px;border-radius:6px;margin-top:4px;font-size:14px}"
                     "button{background:#0284c7;color:#fff;font-weight:600;padding:10px 14px;border:none;border-radius:6px;cursor:pointer;font-size:13px}"
                     ".btn-scan{background:#059669;width:100%}.btn-save{background:#2563eb;width:100%;margin-top:16px}.btn-del{background:#dc2626;margin-top:10px;width:100%}"
                     ".ap-item{background:#0f172a;border:1px solid #334155;border-radius:8px;padding:10px;margin-top:8px;display:flex;justify-content:space-between;align-items:center;cursor:pointer}"
                     ".ap-item:hover{border-color:#38bdf8}.nav{display:flex;gap:8px;margin-bottom:14px;flex-wrap:wrap}"
                     ".nav a{background:#1e293b;border:1px solid #334155;color:#cbd5e1;padding:6px 12px;border-radius:6px;text-decoration:none;font-size:12px;font-weight:600}"
                     ".badge{display:inline-block;padding:2px 8px;border-radius:9999px;font-size:11px;font-weight:700;background:#0284c7;color:#fff}"
                     "</style></head><body>"
                     "<div class='nav'><a href='/'>&larr; Dashboard</a><a href='/wifi' style='border-color:#38bdf8;color:#38bdf8;'>Wi-Fi Config</a><a href='/rtpmidi'>rtpMIDI &amp; MTC</a></div>"
                     "<div class='card'><h1>Wi-Fi Configuration &amp; Access Point Scanner</h1>"
                     "<p style='font-size:13px;color:#cbd5e1;'>PoE Link: <span class='badge'>");
    wHtml += isEthernetActive() ? "Ethernet Connected (" + ETH.localIP().toString() + ")" : "Ethernet Unplugged";
    wHtml += F("</span> &nbsp; Wi-Fi Radio: <strong>");
    wHtml += wifiDisabledForEth ? "OFF (PoE Eco Shutdown)" : (WiFi.status() == WL_CONNECTED ? ("Connected: " + WiFi.SSID() + " (" + WiFi.localIP().toString() + ")") : "STA Ready / Standby");
    wHtml += F("</strong></p>"
               "<p style='font-size:12px;color:#94a3b8;'>Note: Scanning temporarily wakes the Wi-Fi STA radio even when PoE has disabled Wi-Fi, then restores RF shutdown automatically after scan completion.</p>"
               "<button type='button' id='scan-btn' class='btn-scan' onclick='scanAPs()'>Scan for Wi-Fi Access Points</button>"
               "<div id='ap-list' style='margin-top:10px;font-size:12px;color:#94a3b8;'></div></div>"
               "<div class='card'><h2>Saved Wi-Fi Credentials</h2>"
               "<form onsubmit='saveWifi(event)'>"
               "<label>Wi-Fi Network SSID</label><input type='text' id='ssid' value='");
    wHtml += wifi_ssid;
    wHtml += F("' placeholder='Enter SSID or select from scan above'>"
               "<label>Wi-Fi Password (WPA2 / WPA3)</label><input type='password' id='pass' value='");
    wHtml += wifi_pass;
    wHtml += F("' placeholder='Leave blank for open network'>"
               "<label>Behavior When PoE Ethernet is Active</label><select id='keep_on'>"
               "<option value='0'"); if (!wifi_keep_on_with_poe) wHtml += F(" selected"); wHtml += F(">Turn Wi-Fi OFF when PoE Ethernet is up (Coolest / Failover Ready)</option>"
               "<option value='1'"); if (wifi_keep_on_with_poe) wHtml += F(" selected"); wHtml += F(">Keep Wi-Fi Connected alongside PoE Ethernet</option></select>"
               "<button type='submit' class='btn-save'>Save Wi-Fi Configuration</button></form>"
               "<button type='button' class='btn-del' onclick='forgetWifi()'>Forget Saved Wi-Fi Credentials</button>"
               "<div id='wifi-msg' style='margin-top:10px;font-size:13px;color:#34d399;'></div></div>"
               "<script>"
               "async function scanAPs(){const b=document.getElementById('scan-btn'),l=document.getElementById('ap-list');b.disabled=true;b.textContent='Waking Wi-Fi & Scanning...';l.innerHTML='Scanning nearby 2.4GHz access points...';"
               "try{await fetch('/api/wifi/scan?start=1');for(let i=0;i<20;i++){await new Promise(r=>setTimeout(r,500));const res=await fetch('/api/wifi/scan');const d=await res.json();"
               "if(!d.scanning){const nets=d.networks||[];window._aps=nets;l.innerHTML=nets.length?nets.map((n,i)=>`<div class='ap-item' onclick='selectAp(${i})'><div><strong style='color:#f8fafc;'>${n.ssid||'(Hidden)'}</strong><div style='color:#94a3b8;font-size:11px;'>Ch ${n.channel} • ${n.secure?'WPA/WPA2':'Open'}</div></div><span class='badge'>${n.rssi} dBm</span></div>`).join(''):'No access points detected.';break;}}}catch(e){l.innerHTML='Scan failed: '+e.message;}finally{b.disabled=false;b.textContent='Scan for Wi-Fi Access Points';}}"
               "function selectAp(i){if(window._aps&&window._aps[i])document.getElementById('ssid').value=window._aps[i].ssid;}"
               "async function saveWifi(e){e.preventDefault();const f=new FormData();f.append('ssid',document.getElementById('ssid').value);f.append('pass',document.getElementById('pass').value);f.append('keep_on',document.getElementById('keep_on').value);"
               "const r=await fetch('/api/wifi/save',{method:'POST',body:f});const d=await r.json();document.getElementById('wifi-msg').textContent=d.message||'Saved!';}"
               "async function forgetWifi(){await fetch('/api/wifi/forget',{method:'POST'});document.getElementById('ssid').value='';document.getElementById('pass').value='';document.getElementById('wifi-msg').textContent='Wi-Fi credentials cleared.';}"
               "</script></body></html>");
    request->send(200, "text/html", wHtml);
  });

  // REST API: GET /api/wifi/status
  server.on("/api/wifi/status", HTTP_GET, [](AsyncWebServerRequest *request) {
    JSONVar obj;
    obj["ethernetActive"] = isEthernetActive();
    obj["wifiDisabledForEth"] = wifiDisabledForEth;
    obj["wifiConnected"] = (WiFi.status() == WL_CONNECTED);
    obj["connectedSsid"] = (WiFi.status() == WL_CONNECTED) ? WiFi.SSID() : "";
    obj["wifiIp"] = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : "0.0.0.0";
    obj["savedSsid"] = wifi_ssid;
    obj["keepOnWithPoE"] = wifi_keep_on_with_poe;
    request->send(200, "application/json", JSON.stringify(obj));
  });

  // REST API: GET /api/wifi/scan (Safely wakes STA mode via WiFi.mode(WIFI_STA) without esp_wifi_start/stop)
  server.on("/api/wifi/scan", HTTP_GET, [](AsyncWebServerRequest *request) {
    bool forceStart = request->hasParam("start") && request->getParam("start")->value() == "1";
    int st = WiFi.scanComplete();
    if (forceStart || st == WIFI_SCAN_FAILED) {
      wifiScanInProgress = true;
      wifiScanStartedAt = millis();
      if (wifiDisabledForEth || WiFi.getMode() == WIFI_OFF) {
        wifiWasOffBeforeScan = true;
        WiFi.mode(WIFI_STA);
        delay(80);
      } else {
        wifiWasOffBeforeScan = false;
      }
      WiFi.scanDelete();
      WiFi.scanNetworks(true, true);
      JSONVar resp;
      resp["scanning"] = true;
      resp["wifiWasOff"] = wifiWasOffBeforeScan;
      resp["networks"] = JSON.parse("[]");
      request->send(200, "application/json", JSON.stringify(resp));
      return;
    }
    if (st == WIFI_SCAN_RUNNING) {
      JSONVar resp;
      resp["scanning"] = true;
      resp["networks"] = JSON.parse("[]");
      request->send(200, "application/json", JSON.stringify(resp));
      return;
    }
    JSONVar arr = JSON.parse("[]");
    for (int i = 0; i < st; ++i) {
      String ssid = WiFi.SSID(i);
      if (ssid.length() == 0) continue;
      JSONVar ap;
      ap["ssid"] = ssid;
      ap["rssi"] = (int)WiFi.RSSI(i);
      ap["channel"] = (int)WiFi.channel(i);
      ap["secure"] = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
      arr[arr.length()] = ap;
    }
    WiFi.scanDelete();
    if (wifiWasOffBeforeScan && isEthernetActive() && !wifi_keep_on_with_poe) {
      WiFi.enableAP(false);
      WiFi.disconnect(false);
      WiFi.mode(WIFI_OFF);
      wifiDisabledForEth = true;
    }
    bool wasOff = wifiWasOffBeforeScan;
    wifiWasOffBeforeScan = false;
    wifiScanInProgress = false;
    JSONVar resp;
    resp["scanning"] = false;
    resp["wifiWasOff"] = wasOff;
    resp["networks"] = arr;
    request->send(200, "application/json", JSON.stringify(resp));
  });

  // REST API: POST /api/wifi/save
  server.on("/api/wifi/save", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (request->hasParam("ssid", true)) wifi_ssid = request->getParam("ssid", true)->value();
    if (request->hasParam("pass", true)) wifi_pass = request->getParam("pass", true)->value();
    if (request->hasParam("keep_on", true)) wifi_keep_on_with_poe = (request->getParam("keep_on", true)->value() == "1");
    preferences.begin("tally-arbiter", false);
    preferences.putString("wifiSsid", wifi_ssid);
    preferences.putString("wifiPass", wifi_pass);
    preferences.putBool("wifiKeepOn", wifi_keep_on_with_poe);
    preferences.end();
    applyWifiConfig();
    JSONVar res;
    res["success"] = true;
    res["ssid"] = wifi_ssid;
    res["keepOnWithPoE"] = wifi_keep_on_with_poe;
    res["message"] = (isEthernetActive() && !wifi_keep_on_with_poe)
      ? "Credentials saved to NVS (Wi-Fi stays OFF while PoE active; ready for failover)."
      : "Credentials saved and Wi-Fi connection initiated.";
    request->send(200, "application/json", JSON.stringify(res));
  });

  // REST API: POST /api/wifi/forget
  server.on("/api/wifi/forget", HTTP_POST, [](AsyncWebServerRequest *request) {
    wifi_ssid = "";
    wifi_pass = "";
    preferences.begin("tally-arbiter", false);
    preferences.putString("wifiSsid", "");
    preferences.putString("wifiPass", "");
    preferences.end();
    WiFi.disconnect(true, true);
    JSONVar res;
    res["success"] = true;
    request->send(200, "application/json", JSON.stringify(res));
  });

  // ==========================================
  // rtpMIDI & Separate MTC Receiver Configuration & mDNS Discovery Page (/rtpmidi)
  // ==========================================
  server.on("/rtpmidi", HTTP_GET, [](AsyncWebServerRequest *request) {
    String rHtml = F("<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
                     "<title>rtpMIDI &amp; MTC mDNS Setup - M5AtomS3R PoE</title><style>"
                     "body{font-family:-apple-system,BlinkMacSystemFont,sans-serif;background:#0f172a;color:#f1f5f9;padding:16px;max-width:720px;margin:auto}"
                     ".card{background:#1e293b;border:1px solid #334155;border-radius:12px;padding:20px;margin-bottom:16px}"
                     "h1{font-size:20px;margin:0 0 6px 0;color:#38bdf8}h2{font-size:14px;color:#94a3b8;margin:0 0 12px 0;text-transform:uppercase}"
                     "label{display:block;margin-top:10px;font-size:12px;font-weight:600;color:#94a3b8;text-transform:uppercase}"
                     "input,select{width:100%;box-sizing:border-box;background:#0f172a;border:1px solid #475569;color:#f8fafc;padding:9px;border-radius:6px;margin-top:4px;font-size:13px}"
                     "button{background:#0284c7;color:#fff;font-weight:600;padding:10px 14px;border:none;border-radius:6px;cursor:pointer;font-size:13px}"
                     ".btn-scan{background:#7c3aed;width:100%}.btn-save{background:#2563eb;width:100%;margin-top:16px}"
                     ".peer{background:#0f172a;border:1px solid #334155;border-radius:8px;padding:10px;margin-top:8px;display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap}"
                     ".grid-2{display:grid;grid-template-columns:1fr 1fr;gap:12px}.nav{display:flex;gap:8px;margin-bottom:14px;flex-wrap:wrap}"
                     ".nav a{background:#1e293b;border:1px solid #334155;color:#cbd5e1;padding:6px 12px;border-radius:6px;text-decoration:none;font-size:12px;font-weight:600}"
                     ".badge{display:inline-block;padding:2px 8px;border-radius:9999px;font-size:11px;font-weight:700}"
                     ".ok{background:#16a34a;color:#fff}.idle{background:#334155;color:#cbd5e1}"
                     "</style></head><body>"
                     "<div class='nav'><a href='/'>&larr; Dashboard</a><a href='/wifi'>Wi-Fi Config</a><a href='/rtpmidi' style='border-color:#a78bfa;color:#a78bfa;'>rtpMIDI &amp; MTC</a></div>"
                     "<div class='card'><h1>mDNS AppleMIDI Discovery (<code>_apple-midi._udp</code>)</h1>"
                     "<p style='font-size:12px;color:#94a3b8;'>Browse macOS Audio MIDI Setup, Windows rtpMIDI, or hardware MIDI endpoints on the LAN and assign separately to Tally Mode or MTC Timecode.</p>"
                     "<button type='button' id='mdns-btn' class='btn-scan' onclick='discoverMidi()'>Discover _apple-midi._udp Endpoints</button>"
                     "<div id='midi-peers' style='margin-top:10px;font-size:12px;color:#94a3b8;'></div></div>"
                     "<form onsubmit='saveMidiCfg(event)'>"
                     "<div class='card'><h2>1. rtpMIDI / MSC Mode Receiver &nbsp;<span class='badge ");
    rHtml += rtpmidi_session_connected ? "ok'>Connected: " + rtpmidi_last_sender : "idle'>Listening";
    rHtml += F("</span></h2>"
               "<div class='grid-2'><div><label>mDNS Session Name</label><input type='text' id='rtp_sess' value='");
    rHtml += rtpmidi_session_name;
    rHtml += F("'></div><div><label>Broadcast _apple-midi._udp mDNS</label><select id='rtp_mdns'>"
               "<option value='1'"); if (rtpmidi_mdns_enabled) rHtml += F(" selected"); rHtml += F(">Enabled</option>"
               "<option value='0'"); if (!rtpmidi_mdns_enabled) rHtml += F(" selected"); rHtml += F(">Disabled</option></select></div></div>"
               "<div class='grid-2'><div><label>Local Tally/MSC Port (Data = +1)</label><input type='number' id='rtp_port' value='");
    rHtml += String(isMSCRTPMidi() ? msc_rtpmidi_port : rtpmidi_port);
    rHtml += F("'></div><div><label>Remote Initiator Target Host</label><input type='text' id='rtp_peer_host' value='");
    rHtml += rtpmidi_peer_host;
    rHtml += F("' placeholder='Optional IP / Host'></div></div>"
               "<label>Remote Target Control Port</label><input type='number' id='rtp_peer_port' value='");
    rHtml += String(rtpmidi_peer_port);
    rHtml += F("'></div>"
               "<div class='card'><h2>2. Separate MTC Timecode Receiver &nbsp;<span id='mtc-badge' class='badge ");
    rHtml += mtc_data_connected ? "ok'>Ctrl+Data Locked: " + mtc_last_sender : (mtc_ctrl_connected ? "idle'>Ctrl Only (Data Handshake...): " + mtc_last_sender : "idle'>Independent Port");
    rHtml += F("</span></h2><p style='font-size:12px;color:#cbd5e1;margin:0 0 8px 0;'>Live MTC: <strong id='mtc-tc' style='color:#fbbf24;'>");
    rHtml += mtc_timecode_str;
    rHtml += F("</strong> &nbsp;|&nbsp; <span id='mtc-stats' style='color:#94a3b8;font-size:11px;'>RX Pkts: ");
    rHtml += String(mtc_rx_pkt_count) + " (QF:" + String(mtc_rx_qf_count) + " SysEx:" + String(mtc_rx_sysex_count) + ")";
    rHtml += F("</span></p><div class='grid-2'><div><label>Enable MTC Reader</label><select id='mtc_en'>"
               "<option value='1'"); if (mtc_reader_enabled) rHtml += F(" selected"); rHtml += F(">Enabled</option>"
               "<option value='0'"); if (!mtc_reader_enabled) rHtml += F(" selected"); rHtml += F(">Disabled</option></select></div>"
               "<div><label>MTC mDNS Session Name</label><input type='text' id='mtc_sess' value='");
    rHtml += mtc_session_name;
    rHtml += F("'></div></div>"
               "<div class='grid-2'><div><label>Local MTC Port (Default 5006, Data=5007)</label><input type='number' id='mtc_port' value='");
    rHtml += String(mtc_rtpmidi_port);
    rHtml += F("'></div><div><label>Broadcast MTC _apple-midi._udp mDNS</label><select id='mtc_mdns'>"
               "<option value='1'"); if (mtc_mdns_enabled) rHtml += F(" selected"); rHtml += F(">Enabled</option>"
               "<option value='0'"); if (!mtc_mdns_enabled) rHtml += F(" selected"); rHtml += F(">Disabled</option></select></div></div>"
               "<div class='grid-2'><div><label>MTC Remote Peer Host</label><input type='text' id='mtc_peer_host' value='");
    rHtml += mtc_peer_host;
    rHtml += F("' placeholder='e.g. QLab / DAW IP'></div><div><label>MTC Remote Peer Control Port</label><input type='number' id='mtc_peer_port' value='");
    rHtml += String(mtc_peer_port);
    rHtml += F("'></div></div>"
               "<button type='submit' class='btn-save'>Save &amp; Restart rtpMIDI / MTC Receivers</button>"
               "<div id='midi-msg' style='margin-top:10px;font-size:13px;color:#34d399;'></div></div></form>"
               "<script>"
               "async function discoverMidi(){const b=document.getElementById('mdns-btn'),l=document.getElementById('midi-peers');b.disabled=true;l.innerHTML='Scanning _apple-midi._udp (2-pass mDNS + A-record resolve)...';"
               "try{await fetch('/api/rtpmidi/discover?start=1');let d=null;for(let i=0;i<20;i++){await new Promise(r=>setTimeout(r,350));const r=await fetch('/api/rtpmidi/discover?poll=1');d=await r.json();if(d&&!d.scanning)break;}"
               "const p=(d&&d.peers)?d.peers:[];"
               "l.innerHTML=p.length?p.map(x=>`<div class='peer'><div><strong>${x.session||x.name||x.hostname}</strong> <span style='color:#cbd5e1;font-size:11px;'>${x.role?'['+x.role+']':''}</span><div style='color:#94a3b8;font-size:11px;'>Host: ${x.hostname||'unknown'} &bull; ${x.ip}:${x.port}</div></div>"
               "<div style='display:flex;gap:6px;'><button type='button' onclick=\"assignPeer('tally','${x.ip}',${x.port})\">Set Mode + Invite</button>"
               "<button type='button' style='background:#d97706;' onclick=\"assignPeer('mtc','${x.ip}',${x.port})\">Set MTC + Invite</button></div></div>`).join(''):'No _apple-midi._udp services found.';}catch(e){l.innerHTML=e.message;}finally{b.disabled=false;}}"
               "async function assignPeer(role,ip,port){if(role==='tally'){document.getElementById('rtp_peer_host').value=ip;document.getElementById('rtp_peer_port').value=port;}else{document.getElementById('mtc_en').value='1';document.getElementById('mtc_peer_host').value=ip;document.getElementById('mtc_peer_port').value=port;}"
               "const f=new FormData();f.append('role',role);f.append('ip',ip);f.append('port',port);await fetch('/api/rtpmidi/invite',{method:'POST',body:f});document.getElementById('midi-msg').textContent='Invited '+ip+':'+port+' ('+role.toUpperCase()+')';}"
               "async function saveMidiCfg(e){e.preventDefault();const f=new FormData();"
               "f.append('rtp_sess',document.getElementById('rtp_sess').value);f.append('rtp_mdns',document.getElementById('rtp_mdns').value);"
               "f.append('rtp_port',document.getElementById('rtp_port').value);f.append('rtp_peer_host',document.getElementById('rtp_peer_host').value);f.append('rtp_peer_port',document.getElementById('rtp_peer_port').value);"
               "f.append('mtc_en',document.getElementById('mtc_en').value);f.append('mtc_sess',document.getElementById('mtc_sess').value);"
               "f.append('mtc_mdns',document.getElementById('mtc_mdns').value);f.append('mtc_port',document.getElementById('mtc_port').value);"
               "f.append('mtc_peer_host',document.getElementById('mtc_peer_host').value);f.append('mtc_peer_port',document.getElementById('mtc_peer_port').value);"
               "await fetch('/api/rtpmidi/save',{method:'POST',body:f});document.getElementById('midi-msg').textContent='rtpMIDI & MTC settings saved and mDNS updated!';}"
               "setInterval(async()=>{try{const r=await fetch('/api/rtpmidi/stats');const s=await r.json();if(s){document.getElementById('mtc-tc').textContent=s.mtcTimecode||'--:--:--:--';document.getElementById('mtc-stats').textContent='RX Pkts: '+s.rxPkts+' (QF:'+s.rxQf+' SysEx:'+s.rxSysex+')'+(s.lastDiag?' | '+s.lastDiag:'');const b=document.getElementById('mtc-badge');if(b){b.className='badge '+(s.dataConn?'ok':'idle');b.textContent=s.dataConn?('Ctrl+Data Locked: '+s.lastSender):(s.ctrlConn?('Ctrl Only (Retrying Data): '+s.lastSender):'Independent Port');}}}catch(e){}},1000);"
               "</script></body></html>");
    request->send(200, "text/html", rHtml);
  });

  // REST API: GET /api/rtpmidi/stats (live Ctrl/Data handshake & MTC packet telemetry)
  server.on("/api/rtpmidi/stats", HTTP_GET, [](AsyncWebServerRequest *request) {
    JSONVar obj;
    obj["mtcEnabled"] = mtc_reader_enabled;
    obj["ctrlConn"]   = mtc_ctrl_connected;
    obj["dataConn"]   = mtc_data_connected;
    obj["lastSender"] = mtc_last_sender;
    obj["mtcTimecode"] = mtc_timecode_str;
    obj["rxPkts"]     = (double)mtc_rx_pkt_count;
    obj["rxQf"]       = (double)mtc_rx_qf_count;
    obj["rxSysex"]    = (double)mtc_rx_sysex_count;
    obj["lastDiag"]   = mtc_last_rtp_diag;
    request->send(200, "application/json", JSON.stringify(obj));
  });

  // REST API: GET /api/rtpmidi/discover (Non-blocking Core 1 two-pass _apple-midi._udp mDNS browser returning session + hostname)
  server.on("/api/rtpmidi/discover", HTTP_GET, [](AsyncWebServerRequest *request) {
    bool forceStart = request->hasParam("start") && request->getParam("start")->value() == "1";
    bool isPoll = request->hasParam("poll") && request->getParam("poll")->value() == "1";

    if (forceStart) {
      midiScanRequested = true;
      JSONVar resp;
      resp["scanning"] = true;
      resp["peers"] = JSON.parse("[]");
      request->send(200, "application/json", JSON.stringify(resp));
      return;
    }

    if (isPoll) {
      if (midiScanRequested || midiScanInProgress) {
        JSONVar resp;
        resp["scanning"] = true;
        resp["peers"] = JSON.parse("[]");
        request->send(200, "application/json", JSON.stringify(resp));
        return;
      }
    } else if (discoveredMidiCount == 0 && !midiScanInProgress) {
      // Direct synchronous fallback only if an external client hits /api/rtpmidi/discover without ?start=1
      runAppleMidiMdnsScan();
    }

    JSONVar arr = JSON.parse("[]");
    for (int i = 0; i < discoveredMidiCount; i++) {
      JSONVar item;
      item["session"]  = discoveredMidiPeers[i].session;
      item["hostname"] = discoveredMidiPeers[i].hostname;
      item["ip"]       = discoveredMidiPeers[i].ip;
      item["port"]     = (int)discoveredMidiPeers[i].port;
      item["role"]     = discoveredMidiPeers[i].role;
      item["name"]     = discoveredMidiPeers[i].session + (discoveredMidiPeers[i].role.length() > 0 ? (" [" + discoveredMidiPeers[i].role + "]") : "");
      arr[arr.length()] = item;
    }

    if (isPoll) {
      JSONVar resp;
      resp["scanning"] = false;
      resp["peers"] = arr;
      request->send(200, "application/json", JSON.stringify(resp));
    } else {
      request->send(200, "application/json", JSON.stringify(arr));
    }
  });

  // REST API: POST /api/rtpmidi/invite (Auto-enables MTC when invited for MTC; runs socket work safely on Core 1)
  server.on("/api/rtpmidi/invite", HTTP_POST, [](AsyncWebServerRequest *request) {
    String role = request->hasParam("role", true) ? request->getParam("role", true)->value() : "tally";
    String ipStr = request->hasParam("ip", true) ? request->getParam("ip", true)->value() : "";
    int port = request->hasParam("port", true) ? request->getParam("port", true)->value().toInt() : 5004;
    if (ipStr.length() > 0) {
      if (role == "mtc") {
        mtc_reader_enabled = true;
        mtc_peer_host = ipStr;
        mtc_peer_port = port;
        preferences.begin("tally-arbiter", false);
        preferences.putBool("mtcReader", true);
        preferences.putString("mtcPeerHost", mtc_peer_host);
        preferences.putInt("mtcPeerPort", mtc_peer_port);
        preferences.end();
        needMidiReinit = true;
        needMtcInvite = true;
        tallyStateChanged = true;
      } else {
        rtpmidi_peer_host = ipStr;
        rtpmidi_peer_port = port;
        preferences.begin("tally-arbiter", false);
        preferences.putString("rtpPeerHost", rtpmidi_peer_host);
        preferences.putInt("rtpPeerPort", rtpmidi_peer_port);
        preferences.end();
        needMidiReinit = true;
        needRtpInvite = true;
      }
    }
    JSONVar res;
    res["success"] = true;
    res["role"] = role;
    res["ip"] = ipStr;
    res["port"] = port;
    request->send(200, "application/json", JSON.stringify(res));
  });

  // REST API: POST /api/rtpmidi/save
  server.on("/api/rtpmidi/save", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (request->hasParam("rtp_sess", true)) rtpmidi_session_name = request->getParam("rtp_sess", true)->value();
    if (request->hasParam("rtp_mdns", true)) rtpmidi_mdns_enabled = (request->getParam("rtp_mdns", true)->value() == "1");
    if (request->hasParam("rtp_port", true)) {
      int p = request->getParam("rtp_port", true)->value().toInt();
      if (p > 0) {
        if (isMSCRTPMidi()) msc_rtpmidi_port = p;
        else rtpmidi_port = p;
      }
    }
    if (request->hasParam("rtp_peer_host", true)) rtpmidi_peer_host = request->getParam("rtp_peer_host", true)->value();
    if (request->hasParam("rtp_peer_port", true)) rtpmidi_peer_port = request->getParam("rtp_peer_port", true)->value().toInt();
    if (request->hasParam("mtc_en", true)) mtc_reader_enabled = (request->getParam("mtc_en", true)->value() == "1");
    if (request->hasParam("mtc_sess", true)) mtc_session_name = request->getParam("mtc_sess", true)->value();
    if (request->hasParam("mtc_mdns", true)) mtc_mdns_enabled = (request->getParam("mtc_mdns", true)->value() == "1");
    if (request->hasParam("mtc_port", true)) {
      int p = request->getParam("mtc_port", true)->value().toInt();
      if (p > 0) mtc_rtpmidi_port = p;
    }
    if (request->hasParam("mtc_peer_host", true)) mtc_peer_host = request->getParam("mtc_peer_host", true)->value();
    if (request->hasParam("mtc_peer_port", true)) mtc_peer_port = request->getParam("mtc_peer_port", true)->value().toInt();

    preferences.begin("tally-arbiter", false);
    preferences.putInt("midiPort", rtpmidi_port);
    preferences.putInt("mscPort", msc_rtpmidi_port);
    preferences.putString("rtpSess", rtpmidi_session_name);
    preferences.putBool("rtpMdns", rtpmidi_mdns_enabled);
    preferences.putString("rtpPeerHost", rtpmidi_peer_host);
    preferences.putInt("rtpPeerPort", rtpmidi_peer_port);
    preferences.putBool("mtcReader", mtc_reader_enabled);
    preferences.putInt("mtcPort", mtc_rtpmidi_port);
    preferences.putString("mtcSess", mtc_session_name);
    preferences.putBool("mtcMdns", mtc_mdns_enabled);
    preferences.putString("mtcPeerHost", mtc_peer_host);
    preferences.putInt("mtcPeerPort", mtc_peer_port);
    preferences.end();

    JSONVar res;
    res["success"] = true;
    request->send(200, "application/json", JSON.stringify(res));
    needMidiReinit = true;
    needRtpInvite = (rtpmidi_peer_host.length() > 0);
    needMtcInvite = (mtc_reader_enabled && mtc_peer_host.length() > 0);
    tallyStateChanged = true;
  });

  // HTML User Manual Endpoint (Requirement 8)
  server.on("/manual", HTTP_GET, [](AsyncWebServerRequest *request) {
    String mHtml = F("<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
                     "<title>Universal Cue & Tally Controller - User Manual</title><style>"
                     "body{font-family:-apple-system,BlinkMacSystemFont,Segoe UI,Roboto,sans-serif;background:#0b1120;color:#e2e8f0;padding:24px;line-height:1.6;max-width:960px;margin:auto}"
                     "h1{color:#38bdf8;font-size:26px;border-bottom:1px solid #1e293b;padding-bottom:12px;margin-bottom:8px}"
                     "h2{color:#f8fafc;font-size:18px;margin-top:28px;padding-bottom:6px;border-bottom:1px solid #334155}"
                     "h3{color:#7dd3fc;font-size:15px;margin-top:16px}"
                     ".tag{display:inline-block;padding:2px 8px;border-radius:4px;font-size:11px;font-weight:700;margin-right:6px}"
                     ".tag-blue{background:#0284c7;color:#fff}.tag-green{background:#16a34a;color:#fff}.tag-purple{background:#7c3aed;color:#fff}.tag-amber{background:#d97706;color:#fff}.tag-red{background:#dc2626;color:#fff}.tag-cyan{background:#0891b2;color:#fff}"
                     ".card{background:#1e293b;border:1px solid #334155;border-radius:10px;padding:18px;margin-bottom:18px}"
                     "table{width:100%;border-collapse:collapse;margin:12px 0;font-size:13px}"
                     "th,td{border:1px solid #334155;padding:8px 12px;text-align:left}th{background:#0f172a;color:#94a3b8}"
                     "code{background:#0f172a;border:1px solid #334155;color:#38bdf8;padding:2px 6px;border-radius:4px;font-size:12px;font-family:monospace}"
                     "pre{background:#0f172a;border:1px solid #334155;border-radius:8px;padding:12px;overflow-x:auto;color:#a5f3fc;font-size:12px;font-family:monospace}"
                     "a{color:#38bdf8;text-decoration:none}a:hover{text-decoration:underline}"
                     ".note{background:#172554;border-left:4px solid #38bdf8;padding:12px;margin:12px 0;border-radius:0 8px 8px 0;font-size:13px}"
                     "</style></head><body>"
                     "<h1>&#128214; Universal Cue & Tally Controller Manual</h1>"
                     "<p style='color:#94a3b8;'>Comprehensive User Guide for M5AtomS3R + AtomPoE Broadcast Tally & Theatrical Cue System</p>"
                     "<div class='card'>"
                     "<h3>Table of Contents</h3>"
                     "<ol style='margin:0;padding-left:20px;font-size:14px;'>"
                     "<li><a href='#modes'>14 Supported Operating Modes & Software Setup</a></li>"
                     "<li><a href='#p2p'>Standalone P2P Heartbeat & Fault Alarm (0.25s)</a></li>"
                     "<li><a href='#midi-msc'>rtpMIDI, MSC (RP-002), mDNS Discovery &amp; Separate Receivers (/rtpmidi)</a></li>"
                     "<li><a href='#promptside'>Promptside Theatrical System (promptside.co)</a></li>"
                     "<li><a href='#mtc'>Separate MTC Timecode Reader over AppleMIDI (UDP 5006/5007)</a></li>"
                     "<li><a href='#env'>M5Stack AtomENV Grove Sensor & REST API</a></li>"
                     "<li><a href='#imu'>Accelerometer IMU Screen Auto-Orientation</a></li>"
                     "<li><a href='#net'>Wi-Fi Scanner (/wifi), PoE Precedence &amp; Static IP / DHCP</a></li>"
                     "</ol></div>"
                     "<h2 id='modes'>1. Operating Modes & Integration Details</h2>"
                     "<div class='card'>"
                     "<h3>1. Technical Producer (TP) with Tally Arbiter</h3>"
                     "<p>Connects to Tally Arbiter server over WebSockets (default port 4455). Receives live multi-source tally and transmits TSL 3.1 <strong>Program</strong> tally back on the configured TSL port (default 8910) when button is pressed.</p>"
                     "<h3>2. Presenter with Tally Arbiter</h3>"
                     "<p>Connects to Tally Arbiter server. When the screen button is clicked, sends a TSL 3.1 <strong>Preview</strong> tally back (control byte 0x31) to alert the production switcher or TP without taking the camera live.</p>"
                     "<h3>3. Standalone TP (P2P Master)</h3>"
                     "<p>Zero-configuration peer-to-peer master without requiring a Tally Arbiter server. Listens for calls from paired Presenter units and turns Green (PREVIEW) with prominent cue alert when Presenter cues.</p>"
                     "<h3>4. Standalone Presenter (P2P Slave)</h3>"
                     "<p>Communicates directly with the TP unit via TSL 3.1 UDP. Exchanges 0.25s heartbeats. Clicking button triggers Preview cue on the TP screen.</p>"
                     "<h3>5. ETC CueSystem Outstation</h3>"
                     "<p>Integrates with ETC Eos consoles and CueSystem playback controllers. Listens for ASCII UDP packets: <code>CS,&lt;channel&gt;,STANDBY</code> or <code>CUE:&lt;channel&gt;:STANDBY</code> (flashing red). Clicking the screen button acknowledges the cue (solid red) and transmits <code>CS,&lt;channel&gt;,ACK</code> back to the hub. <code>GO</code> turns solid green.</p>"
                     "<h3>6. AMWA NMOS IS-07 Event & Tally (SMPTE ST 2110)</h3>"
                     "<p>Full IP broadcast tally for ST 2110 production networks. Automatically discovers the NMOS Registration Server via DNS-SD (<code>_nmos-registration._tcp</code>) or connects to a manual host. Monitors 3 endpoints: <strong>Program</strong> (Red), <strong>Preview</strong> (Green), and <strong>Aux</strong> (Amber).</p>"
                     "<h3>7. Promptside Theatrical Cue Light (promptside.co)</h3>"
                     "<p>Direct integration with Promptside theatrical cueing software on UDP port 8000. Supports <code>/promptside/channel/[ch]/standby</code> (flashing red), button click returns <code>/promptside/channel/[ch]/ack 1</code>, <code>/go</code> (green), <code>/off</code>, and <code>/text</code> notes with persistent wing labels.</p>"
                     "<h3>8. MIDI Show Control (MSC RP-002 over rtpMIDI)</h3>"
                     "<p>Parses SysEx MSC commands: <code>01 GO</code> (green), <code>02 STOP</code> (red), <code>0B STANDBY+</code> (flashing red), <code>08 ALL_OFF</code>, and displays cue numbers (e.g. <code>CUE 42.1</code>) on screen.</p>"
                     "<h3>9. rtpMIDI / AppleMIDI Outstation</h3>"
                     "<p>Connects natively to macOS Audio MIDI Setup, Windows rtpMIDI (Tobias Erichsen), QLab, Logic Pro, and Ableton Live on UDP port 5004/5005 with <code>_apple-midi._udp</code> mDNS discovery. Supports Note On/Off, CC, or PC with priority: Red &gt; Flash Red &gt; Green &gt; Yellow &gt; Blue &gt; White.</p>"
                     "<h3>10. OSC (Open Sound Control) Outstation</h3>"
                     "<p>Receives OSC commands on UDP port 8000 (e.g. <code>/cuelight/red</code>, <code>/green</code>, <code>/text</code>). Long messages scroll continuously across the screen.</p>"
                     "<h3>11. TSL UMD v3.1 Dedicated Listener</h3>"
                     "<p>Standard 18-byte TSL 3.1 UDP or TCP listener on port 8910. Displays source name in the centre of the screen and reflects Program, Preview, and Aux tally flags.</p>"
                     "<h3>12. TSL UMD v5.0 Dedicated Listener</h3>"
                     "<p>Binary TSL 5.0 protocol over UDP or TCP on port 8900. Parses 4 tally status bits (Tally 1 Red, Tally 2 Green, Tally 3 Amber, Tally 4 Blue) and UTF-8 screen text.</p>"
                     "<h3>13. OSC Cue Light for iOS (RSMCK Protocol)</h3>"
                     "<p>Compatible with the iOS OSC Cue Light app on UDP port 53000. Handles <code>/cuelight/[station]/standby_ack</code> with button acknowledgement return and persistent top banner.</p>"
                     "<h3>14. vMix Tally (TCP API Port 8099)</h3>"
                     "<p>Connects directly to vMix live production software over TCP port 8099 and sends <code>SUBSCRIBE TALLY</code>. Instantaneously lights Red for Program (<code>1</code>), Green for Preview (<code>2</code>), and Black for Off (<code>0</code>) on the configured input number, with optional button trigger for <code>PreviewInput</code> or <code>ActiveInput</code>.</p>"
                     "</div>"
                     "<h2 id='p2p'>2. P2P Heartbeat & 4-Missed Fault Detection</h2>"
                     "<div class='card'>"
                     "<p>In Standalone P2P modes (TP no TA & Presenter no TA), units exchange bidirectional ping packets every <strong>0.25 seconds (250ms)</strong>. If more than 4 consecutive heartbeats are missed (&gt; 1000ms), both units immediately enter fault alarm mode:</p>"
                     "<ul><li>Screen flashes bright yellow (<code>#FFFF00</code> / Black)</li><li>Status badge alerts <strong>DISCONNECTED</strong></li><li>Bottom line displays <code>&gt;&gt;&gt; PEER LOST - SEARCHING &lt;&lt;&lt;</code></li><li>Auto-recovers instantly upon receiving the next ping or pong packet.</li></ul>"
                     "</div>"
                     "<h2 id='midi-msc'>3. MIDI Show Control, mDNS &amp; Separate Receivers (/rtpmidi)</h2>"
                     "<div class='card'>"
                     "<p>Configure two independent AppleMIDI sessions on <a href='/rtpmidi'>/rtpmidi</a> and browse <code>_apple-midi._udp</code> hosts on the LAN:</p>"
                     "<ul><li><strong>Mode Receiver (Default Ctrl 5004 / Data 5005):</strong> Dedicated to <code>RTP_MIDI</code> &amp; <code>MSC_RTP_MIDI</code> tally/cue triggers and Note/CC/PC button return feedback.</li>"
                     "<li><strong>Separate MTC Receiver (Default Ctrl 5006 / Data 5007):</strong> Active globally across all 14 operating modes with its own SSRC (<code>MTC1</code>) and mDNS instance.</li></ul>"
                     "</div>"
                     "<h2 id='mtc'>4. MTC (MIDI Time Code) Reader</h2>"
                     "<div class='card'>"
                     "<p>When enabled globally in the web configuration, the top header bar on Screen 0 transforms into a real-time SMPTE timecode readout (<code>HH:MM:SS:FF</code>). Parses incoming quarter-frame messages (status <code>0xF1</code>) and full-frame SysEx packets over its dedicated AppleMIDI receiver at 24, 25, 29.97 drop, and 30 fps.</p>"
                     "</div>"
                     "<h2 id='env'>5. M5Stack AtomENV Sensor Support</h2>"
                     "<div class='card'>"
                     "<p>Plug an M5Stack AtomENV unit into the bottom Grove port (SDA: GPIO 2, SCL: GPIO 1). Real-time Temperature (°C), Relative Humidity (%), and Barometric Pressure (hPa) are shown in Diagnostics (Screen 1) and queryable via REST API:</p>"
                     "<pre>GET /api/env\n\nHTTP/1.1 200 OK\nContent-Type: application/json\n\n{\n  \"enabled\": true,\n  \"detected\": true,\n  \"temperature\": 21.8,\n  \"humidity\": 46.5,\n  \"pressure\": 1013.2,\n  \"unit_temp\": \"C\",\n  \"unit_press\": \"hPa\"\n}</pre>"
                     "</div>"
                     "<h2 id='imu'>6. Screen Auto-Orientation (IMU)</h2>"
                     "<div class='card'>"
                     "<p>The onboard 6-axis IMU (BMI270) measures gravity. Display scanout orientation updates automatically so text is always right-side up regardless of whether the unit is mounted upright, inverted 180°, or rotated 90° sideways on a camera rig or stage cue stand.</p>"
                     "</div>"
                     "<h2 id='net'>7. Wi-Fi AP Scanner (/wifi) &amp; PoE Precedence</h2>"
                     "<div class='card'>"
                     "<p>Visit <a href='/wifi'>/wifi</a> to scan nearby 2.4 GHz access points even when PoE Ethernet has powered the Wi-Fi radio down—scanning temporarily wakes STA mode for <code>WiFi.scanNetworks()</code> and automatically returns Wi-Fi to <code>WIFI_OFF</code> unless Dual-Active mode is enabled.</p>"
                     "</div>"
                     "<p style='text-align:center;margin-top:30px;'><a href='/' style='background:#2563eb;color:#fff;padding:10px 20px;border-radius:6px;font-weight:600;'>Return to Web Dashboard</a></p>"
                     "</body></html>");
    request->send(200, "text/html", mHtml);
  });

  // REST API: GET /api/discover - Scan for DNS-SD peers (_cuelx-tally._udp)
  server.on("/api/discover", HTTP_GET, [](AsyncWebServerRequest *request) {
    logger("[mDNS] Scanning for _cuelx-tally._udp peers...", "info");
    int n = MDNS.queryService("cuelx-tally", "udp");
    JSONVar arr;
    for (int i = 0; i < n; ++i) {
      if (MDNS.address(i).toString() == getNetworkIPStr()) {
        continue;
      }
      JSONVar p;
      p["hostname"] = MDNS.hostname(i);
      p["ip"] = MDNS.address(i).toString();
      p["port"] = (int)MDNS.port(i);
      #if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 2)
      if (MDNS.hasTxt(i, "role"))  p["role"]  = MDNS.txt(i, "role");
      if (MDNS.hasTxt(i, "group")) p["group"] = MDNS.txt(i, "group");
      if (MDNS.hasTxt(i, "name"))  p["name"]  = MDNS.txt(i, "name");
      if (MDNS.hasTxt(i, "mode"))  p["mode"]  = MDNS.txt(i, "mode");
      #else
      p["role"] = isPresenter() ? "tp" : "presenter";
      p["group"] = pairingGroup;
      p["name"] = MDNS.hostname(i);
      #endif
      arr[arr.length()] = p;
    }
    request->send(200, "application/json", JSON.stringify(arr));
  });

  // REST API: POST /api/pair - Directly pair target peer
  server.on("/api/pair", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (request->hasParam("ip", true)) {
      pairedTargetIP = request->getParam("ip", true)->value();
    }
    if (request->hasParam("name", true)) {
      pairedTargetName = request->getParam("name", true)->value();
    }
    if (request->hasParam("group", true)) {
      pairingGroup = request->getParam("group", true)->value();
    }

    preferences.begin("tally-arbiter", false);
    preferences.putString("pairIP", pairedTargetIP);
    preferences.putString("pairName", pairedTargetName);
    preferences.putString("pairGroup", pairingGroup);
    preferences.end();

    logger(String("[P2P] Paired with: ") + pairedTargetName + " (" + pairedTargetIP + ") in group " + pairingGroup, "info");
    tallyStateChanged = true;

    JSONVar res;
    res["success"] = true;
    res["pairedTargetIP"] = pairedTargetIP;
    res["pairedTargetName"] = pairedTargetName;
    res["pairingGroup"] = pairingGroup;
    request->send(200, "application/json", JSON.stringify(res));
  });

  // REST API: GET /api/sacn/discover - Non-blocking Art-Net ArtPoll (6454) + E1.31 Universe Discovery (239.255.250.214:5568)
  server.on("/api/sacn/discover", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (request->hasParam("start") && request->getParam("start")->value() == "1") {
      if (!sacnArtnetScanActive && !sacnArtnetScanRequested) {
        discoveredConsoleCount = 0;
        sacnArtnetScanRequested = true;
      }
      JSONVar initRes;
      initRes["scanning"] = true;
      initRes["currentUniverse"] = sacn_universe;
      initRes["currentMulticastIp"] = computeSacnMulticast(sacn_universe);
      initRes["consoles"] = JSON.parse("[]");
      request->send(200, "application/json", JSON.stringify(initRes));
      return;
    }

    JSONVar res;
    res["scanning"] = (sacnArtnetScanActive || sacnArtnetScanRequested);
    res["currentUniverse"] = sacn_universe;
    res["currentMulticastIp"] = computeSacnMulticast(sacn_universe);
    res["lastSourceIp"] = sacn_source_ip;
    res["lastSourceName"] = sacn_source_name;
    JSONVar arr = JSON.parse("[]");
    if (!sacnArtnetScanActive && !sacnArtnetScanRequested) {
      for (int i = 0; i < discoveredConsoleCount; i++) {
        JSONVar c;
        c["protocol"] = discoveredConsoles[i].protocol;
        c["name"] = discoveredConsoles[i].name;
        c["ip"] = discoveredConsoles[i].ip;
        c["port"] = (int)discoveredConsoles[i].port;
        c["artnetPortAddr"] = discoveredConsoles[i].artnetPortAddr;
        JSONVar uArr = JSON.parse("[]");
        for (int j = 0; j < discoveredConsoles[i].universeCount; j++) {
          JSONVar uObj;
          uObj["universe"] = discoveredConsoles[i].universes[j];
          uObj["multicastIp"] = computeSacnMulticast(discoveredConsoles[i].universes[j]);
          uArr[uArr.length()] = uObj;
        }
        c["universes"] = uArr;
        arr[arr.length()] = c;
      }
    }
    res["consoles"] = arr;
    request->send(200, "application/json", JSON.stringify(res));
  });

  // REST API: POST /api/sacn/select - Persist selected Universe & rebind E1.31 multicast safely on Core 1
  server.on("/api/sacn/select", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (request->hasParam("universe", true)) {
      sacn_universe = constrain(request->getParam("universe", true)->value().toInt(), 1, 63999);
    }
    if (request->hasParam("label", true)) {
      sacn_label = request->getParam("label", true)->value();
    }

    preferences.begin("tally-arbiter", false);
    preferences.putInt("sacnUni", sacn_universe);
    if (request->hasParam("label", true)) {
      preferences.putString("sacnLbl", sacn_label);
    }
    preferences.end();

    // Rebind active E1.31 multicast listener safely on Core 1
    needApplySavedConfig = true;
    savedConfigTimestampMs = millis();

    String mcast = computeSacnMulticast(sacn_universe);
    logger(String("[sACN] Selected Universe ") + String(sacn_universe) + " (" + mcast + ")", "info");

    JSONVar res;
    res["success"] = true;
    res["universe"] = sacn_universe;
    res["multicastIp"] = mcast;
    request->send(200, "application/json", JSON.stringify(res));
  });

  // Form Save
  server.on("/save", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (request->hasParam("mode", true)) {
      operatingMode = request->getParam("mode", true)->value();
    }

    // Timezone settings (Requirement 1)
    if (request->hasParam("timezone_name", true)) {
      timezone_name = request->getParam("timezone_name", true)->value();
    }
    if (request->hasParam("custom_tz_posix", true)) {
      custom_tz_posix = request->getParam("custom_tz_posix", true)->value();
    }

    // Global MTC & AtomENV settings (Requirement 4 & 9)
    if (request->hasParam("mtc_reader", true)) {
      mtc_reader_enabled = (request->getParam("mtc_reader", true)->value() == "1");
    }
    if (request->hasParam("env_sensor", true)) {
      env_sensor_enabled = (request->getParam("env_sensor", true)->value() == "1");
      if (env_sensor_enabled) {
        Wire.begin(2, 1);
      }
    }

    // Promptside settings (Requirement 2)
    if (request->hasParam("prompt_port", true)) {
      promptside_port = request->getParam("prompt_port", true)->value().toInt();
    }
    if (request->hasParam("prompt_chan", true)) {
      promptside_channel = request->getParam("prompt_chan", true)->value();
    }
    if (request->hasParam("prompt_wing", true)) {
      promptside_wing_label = request->getParam("prompt_wing", true)->value();
    }

    // MSC settings (Requirement 3)
    if (request->hasParam("msc_port", true)) {
      msc_rtpmidi_port = request->getParam("msc_port", true)->value().toInt();
    }
    if (request->hasParam("msc_dev", true)) {
      msc_device_id = request->getParam("msc_dev", true)->value().toInt();
    }
    if (request->hasParam("msc_fmt", true)) {
      msc_cmd_format = request->getParam("msc_fmt", true)->value().toInt();
    }

    // MIDI Button return feedback (Requirement 6)
    if (request->hasParam("midi_btn_type", true)) {
      midi_btn_type = request->getParam("midi_btn_type", true)->value().toInt();
    }
    if (request->hasParam("midi_btn_chan", true)) {
      midi_btn_channel = request->getParam("midi_btn_chan", true)->value().toInt();
    }
    if (request->hasParam("midi_btn_num", true)) {
      midi_btn_number = request->getParam("midi_btn_num", true)->value().toInt();
    }
    if (request->hasParam("midi_btn_press", true)) {
      midi_btn_val_press = request->getParam("midi_btn_press", true)->value().toInt();
    }
    if (request->hasParam("midi_btn_release", true)) {
      midi_btn_val_release = request->getParam("midi_btn_release", true)->value().toInt();
    }

    // Network IP settings
    if (request->hasParam("ip_dhcp", true)) {
      useDHCP = (request->getParam("ip_dhcp", true)->value() == "1");
    }
    if (request->hasParam("static_ip", true)) {
      static_ip = request->getParam("static_ip", true)->value();
    }
    if (request->hasParam("static_mask", true)) {
      static_mask = request->getParam("static_mask", true)->value();
    }
    if (request->hasParam("static_gw", true)) {
      static_gw = request->getParam("static_gw", true)->value();
    }
    if (request->hasParam("static_dns", true)) {
      static_dns = request->getParam("static_dns", true)->value();
    }

    // ETC CueSystem settings
    if (request->hasParam("cue_host", true)) {
      cuesystem_host = request->getParam("cue_host", true)->value();
    }
    if (request->hasParam("cue_port", true)) {
      cuesystem_port = request->getParam("cue_port", true)->value().toInt();
    }
    if (request->hasParam("cue_channel", true)) {
      cuesystem_channel = request->getParam("cue_channel", true)->value().toInt();
    }

    // NMOS IS-07 settings (Program, Preview, Aux & Auto-Discovery)
    if (request->hasParam("nmos_autodisc", true)) {
      nmos_auto_discover = (request->getParam("nmos_autodisc", true)->value() == "1");
    }
    if (request->hasParam("nmos_host", true)) {
      nmos_registry_host = request->getParam("nmos_host", true)->value();
    }
    if (request->hasParam("nmos_port", true)) {
      nmos_registry_port = request->getParam("nmos_port", true)->value().toInt();
    }
    if (request->hasParam("nmos_source", true)) {
      nmos_source_id = request->getParam("nmos_source", true)->value();
    }
    if (request->hasParam("nmos_prg_topic", true)) {
      nmos_program_topic = request->getParam("nmos_prg_topic", true)->value();
    }
    if (request->hasParam("nmos_pvw_topic", true)) {
      nmos_preview_topic = request->getParam("nmos_pvw_topic", true)->value();
    }
    if (request->hasParam("nmos_aux_topic", true)) {
      nmos_aux_topic = request->getParam("nmos_aux_topic", true)->value();
    }

    // TSL 3.1 settings
    if (request->hasParam("tsl31_port", true)) {
      tsl31_port = request->getParam("tsl31_port", true)->value().toInt();
    }
    if (request->hasParam("tsl31_trans", true)) {
      tsl31_transport = request->getParam("tsl31_trans", true)->value();
    }
    if (request->hasParam("tsl31_addr", true)) {
      tsl31_address = request->getParam("tsl31_addr", true)->value().toInt();
    }

    // TSL 5.0 settings
    if (request->hasParam("tsl50_port", true)) {
      tsl50_port = request->getParam("tsl50_port", true)->value().toInt();
    }
    if (request->hasParam("tsl50_trans", true)) {
      tsl50_transport = request->getParam("tsl50_trans", true)->value();
    }
    if (request->hasParam("tsl50_screen", true)) {
      tsl50_screen = request->getParam("tsl50_screen", true)->value().toInt();
    }
    if (request->hasParam("tsl50_idx", true)) {
      tsl50_index = request->getParam("tsl50_idx", true)->value().toInt();
    }

    // OSC Cue Light settings
    if (request->hasParam("osccue_port", true)) {
      osccue_port = request->getParam("osccue_port", true)->value().toInt();
    }
    if (request->hasParam("osccue_station", true)) {
      osccue_station_id = request->getParam("osccue_station", true)->value();
    }
    if (request->hasParam("osccue_banner", true)) {
      osccue_banner = request->getParam("osccue_banner", true)->value();
    }

    // vMix Tally settings
    if (request->hasParam("vmix_host", true)) {
      vmix_host = request->getParam("vmix_host", true)->value();
    }
    if (request->hasParam("vmix_port", true)) {
      int vp = request->getParam("vmix_port", true)->value().toInt();
      vmix_port = vp > 0 ? vp : 8099;
    }
    if (request->hasParam("vmix_input", true)) {
      int vi = request->getParam("vmix_input", true)->value().toInt();
      vmix_input = vi >= 1 ? vi : 1;
    }
    if (request->hasParam("vmix_label", true)) {
      vmix_label = request->getParam("vmix_label", true)->value();
    }
    if (request->hasParam("vmix_btn", true)) {
      vmix_btn_action = request->getParam("vmix_btn", true)->value().toInt();
    }

    // sACN (E1.31 DMX) settings
    if (request->hasParam("sacn_uni", true)) {
      sacn_universe = constrain(request->getParam("sacn_uni", true)->value().toInt(), 1, 63999);
    }
    if (request->hasParam("sacn_thr", true)) {
      sacn_threshold = constrain(request->getParam("sacn_thr", true)->value().toInt(), 1, 255);
    }
    if (request->hasParam("sacn_lbl", true)) {
      sacn_label = request->getParam("sacn_lbl", true)->value();
    }
    if (request->hasParam("sacn_red", true)) {
      sacn_ch_red = constrain(request->getParam("sacn_red", true)->value().toInt(), 0, 512);
    }
    if (request->hasParam("sacn_green", true)) {
      sacn_ch_green = constrain(request->getParam("sacn_green", true)->value().toInt(), 0, 512);
    }
    if (request->hasParam("sacn_yellow", true)) {
      sacn_ch_yellow = constrain(request->getParam("sacn_yellow", true)->value().toInt(), 0, 512);
    }
    if (request->hasParam("sacn_blue", true)) {
      sacn_ch_blue = constrain(request->getParam("sacn_blue", true)->value().toInt(), 0, 512);
    }
    if (request->hasParam("sacn_purple", true)) {
      sacn_ch_purple = constrain(request->getParam("sacn_purple", true)->value().toInt(), 0, 512);
    }
    if (request->hasParam("sacn_orange", true)) {
      sacn_ch_orange = constrain(request->getParam("sacn_orange", true)->value().toInt(), 0, 512);
    }

    // rtpMIDI settings
    if (request->hasParam("midi_port", true)) {
      rtpmidi_port = request->getParam("midi_port", true)->value().toInt();
    }
    if (request->hasParam("midi_chan", true)) {
      rtpmidi_channel = request->getParam("midi_chan", true)->value().toInt();
    }
    if (request->hasParam("midi_trig", true)) {
      rtpmidi_trigger_type = request->getParam("midi_trig", true)->value().toInt();
    }
    if (request->hasParam("midi_red", true)) {
      rtpmidi_num_red = request->getParam("midi_red", true)->value().toInt();
    }
    if (request->hasParam("midi_flash", true)) {
      rtpmidi_num_flash_red = request->getParam("midi_flash", true)->value().toInt();
    }
    if (request->hasParam("midi_green", true)) {
      rtpmidi_num_green = request->getParam("midi_green", true)->value().toInt();
    }
    if (request->hasParam("midi_yellow", true)) {
      rtpmidi_num_yellow = request->getParam("midi_yellow", true)->value().toInt();
    }
    if (request->hasParam("midi_blue", true)) {
      rtpmidi_num_blue = request->getParam("midi_blue", true)->value().toInt();
    }
    if (request->hasParam("midi_white", true)) {
      rtpmidi_num_white = request->getParam("midi_white", true)->value().toInt();
    }

    // OSC settings
    if (request->hasParam("osc_port", true)) {
      osc_port = request->getParam("osc_port", true)->value().toInt();
    }
    if (request->hasParam("osc_prefix", true)) {
      osc_prefix = request->getParam("osc_prefix", true)->value();
    }
    if (request->hasParam("osc_msg", true)) {
      osc_custom_message = request->getParam("osc_msg", true)->value();
    }

    // P2P and Tally Arbiter settings
    if (request->hasParam("group", true)) {
      pairingGroup = request->getParam("group", true)->value();
    }
    if (request->hasParam("pairedip", true)) {
      pairedTargetIP = request->getParam("pairedip", true)->value();
    }
    if (request->hasParam("pairedname", true)) {
      pairedTargetName = request->getParam("pairedname", true)->value();
    }
    if (request->hasParam("host", true)) {
      String hostVal = request->getParam("host", true)->value();
      hostVal.toCharArray(tallyarbiter_host, 40);
    }
    if (request->hasParam("port", true)) {
      String portVal = request->getParam("port", true)->value();
      portVal.toCharArray(tallyarbiter_port, 6);
    }
    if (request->hasParam("tslport", true)) {
      String tslPortVal = request->getParam("tslport", true)->value();
      tslPortVal.toCharArray(tallyarbiter_TSLport, 6);
    }
    if (request->hasParam("devicename", true)) {
      listenerDeviceName = request->getParam("devicename", true)->value();
    }

    // Power & Thermal Management (Item 10)
    if (request->hasParam("cpu_freq", true)) {
      cpu_freq_mhz = request->getParam("cpu_freq", true)->value().toInt();
    }
    if (request->hasParam("dim_timeout", true)) {
      screen_dim_timeout_sec = request->getParam("dim_timeout", true)->value().toInt();
    }

    // Persist all settings to NVS
    preferences.begin("tally-arbiter", false);
    preferences.putString("opMode", operatingMode);
    preferences.putString("tzName", timezone_name);
    preferences.putString("tzPosix", custom_tz_posix);
    preferences.putBool("mtcReader", mtc_reader_enabled);
    preferences.putBool("envSensor", env_sensor_enabled);
    preferences.putInt("promptPort", promptside_port);
    preferences.putString("promptChan", promptside_channel);
    preferences.putString("promptWing", promptside_wing_label);
    preferences.putInt("mscPort", msc_rtpmidi_port);
    preferences.putInt("mscDev", msc_device_id);
    preferences.putInt("mscFmt", msc_cmd_format);
    preferences.putInt("mBtnType", midi_btn_type);
    preferences.putInt("mBtnChan", midi_btn_channel);
    preferences.putInt("mBtnNum", midi_btn_number);
    preferences.putInt("mBtnPress", midi_btn_val_press);
    preferences.putInt("mBtnRel", midi_btn_val_release);
    preferences.putBool("useDHCP", useDHCP);
    preferences.putString("staticIP", static_ip);
    preferences.putString("staticMask", static_mask);
    preferences.putString("staticGW", static_gw);
    preferences.putString("staticDNS", static_dns);
    preferences.putString("cueHost", cuesystem_host);
    preferences.putInt("cuePort", cuesystem_port);
    preferences.putInt("cueChan", cuesystem_channel);
    preferences.putBool("nmosAutoDisc", nmos_auto_discover);
    preferences.putString("nmosHost", nmos_registry_host);
    preferences.putInt("nmosPort", nmos_registry_port);
    preferences.putString("nmosSrc", nmos_source_id);
    preferences.putString("nmosPrg", nmos_program_topic);
    preferences.putString("nmosPvw", nmos_preview_topic);
    preferences.putString("nmosAux", nmos_aux_topic);
    preferences.putInt("tsl31Port", tsl31_port);
    preferences.putString("tsl31Trans", tsl31_transport);
    preferences.putInt("tsl31Addr", tsl31_address);
    preferences.putInt("tsl50Port", tsl50_port);
    preferences.putString("tsl50Trans", tsl50_transport);
    preferences.putInt("tsl50Screen", tsl50_screen);
    preferences.putInt("tsl50Idx", tsl50_index);
    preferences.putInt("oscCuePort", osccue_port);
    preferences.putString("oscCueStation", osccue_station_id);
    preferences.putString("oscCueBanner", osccue_banner);
    preferences.putInt("midiPort", rtpmidi_port);
    preferences.putInt("midiChan", rtpmidi_channel);
    preferences.putInt("midiTrig", rtpmidi_trigger_type);
    preferences.putInt("midiRed", rtpmidi_num_red);
    preferences.putInt("midiFlash", rtpmidi_num_flash_red);
    preferences.putInt("midiGreen", rtpmidi_num_green);
    preferences.putInt("midiYellow", rtpmidi_num_yellow);
    preferences.putInt("midiBlue", rtpmidi_num_blue);
    preferences.putInt("midiWhite", rtpmidi_num_white);
    preferences.putInt("oscPort", osc_port);
    preferences.putString("oscPrefix", osc_prefix);
    preferences.putString("oscMsg", osc_custom_message);
    preferences.putString("pairGroup", pairingGroup);
    preferences.putString("pairIP", pairedTargetIP);
    preferences.putString("pairName", pairedTargetName);
    preferences.putString("taHost", tallyarbiter_host);
    preferences.putString("taPort", tallyarbiter_port);
    preferences.putString("taTSLPort", tallyarbiter_TSLport);
    preferences.putString("taListenerName", listenerDeviceName);
    preferences.putInt("cpuFreq", cpu_freq_mhz);
    preferences.putInt("dimTimeout", screen_dim_timeout_sec);
    preferences.putString("vmixHost", vmix_host);
    preferences.putInt("vmixPort", vmix_port);
    preferences.putInt("vmixInput", vmix_input);
    preferences.putString("vmixLbl", vmix_label);
    preferences.putInt("vmixBtn", vmix_btn_action);
    preferences.putInt("sacnUni", sacn_universe);
    preferences.putInt("sacnThr", sacn_threshold);
    preferences.putString("sacnLbl", sacn_label);
    preferences.putInt("sacnRed", sacn_ch_red);
    preferences.putInt("sacnGreen", sacn_ch_green);
    preferences.putInt("sacnYellow", sacn_ch_yellow);
    preferences.putInt("sacnBlue", sacn_ch_blue);
    preferences.putInt("sacnPurple", sacn_ch_purple);
    preferences.putInt("sacnOrange", sacn_ch_orange);
    preferences.end();

    // 1. Send HTTP 200 response FIRST before any IP/mDNS/socket changes so browser never sees ERR_CONNECTION_RESET
    request->send(200, "text/html", "<html><body style='background:#0f172a;color:#f1f5f9;font-family:sans-serif;padding:30px;'>"
                                    "<h2>Configuration Saved!</h2>"
                                    "<p>Mode: <strong>" + operatingMode + "</strong></p>"
                                    "<p>IP Mode: <strong>" + (useDHCP ? String("DHCP (Automatic)") : (String("Static IP: ") + static_ip)) + "</strong></p>"
                                    "<p>Group: <strong>" + pairingGroup + "</strong></p>"
                                    "<a href='/' style='color:#38bdf8;text-decoration:none;font-weight:600;'>Return to Dashboard</a></body></html>");

    // 2. Defer IP/mDNS/NMOS/socket updates to Core 1 loop() (~150ms later) so TCP response flushes cleanly
    savedConfigTimestampMs = millis();
    needApplySavedConfig = true;
    tallyStateChanged = true;
  });

  // CRITICAL: Explicitly start AsyncWebServer so port 80 listens immediately
  server.begin();
  logger("[WebServer] HTTP Server started listening on port 80", "info");
}

// ==========================================
// Setup
// ==========================================
void setup() {
  Serial.begin(115200);
  delay(100);

  // Initialize M5Unified & Onboard 6-Axis IMU (BMI270/MPU6886)
  auto cfg = M5.config();
  M5.begin(cfg);
  M5.Imu.begin();
  M5.Display.setRotation(currentRotation); // Default upright
  M5.Display.setBrightness(brightnessLevels[brightnessIndex]);

  logger("==========================================", "info");
  logger("M5AtomS3R + AtomPoE Cue & Tally Controller", "info");
  logger("==========================================", "info");

  // Attempt to allocate double buffer canvas
  // 128 x 128 x 2 bytes = 32 KB
  canvas.setColorDepth(16);
  if (canvas.createSprite(128, 128) != nullptr) {
    doubleBufferEnabled = true;
    logger(String("[Display] Double buffer (M5Canvas) allocated successfully: 32KB."), "info");
    logger(String("[Display] Free PSRAM: ") + String(ESP.getFreePsram() / 1024) + " KB, Free Heap: " + String(esp_get_free_heap_size() / 1024) + " KB", "info");
  } else {
    doubleBufferEnabled = false;
    logger("[Display] WARNING: Failed to allocate double buffer! Falling back to direct display rendering.", "error");
  }

  // Initial Boot Splash
  if (doubleBufferEnabled) {
    canvas.fillScreen(TFT_BLACK);
    canvas.setTextColor(TFT_WHITE, TFT_BLACK);
    canvas.setTextDatum(middle_center);
    canvas.setTextSize(1);
    canvas.drawString("M5AtomS3R PoE", 64, 40);
    canvas.drawString("Tally & Cue LX", 64, 60);
    canvas.setTextColor(TFT_CYAN, TFT_BLACK);
    canvas.drawString("Booting...", 64, 85);
    canvas.pushSprite(0, 0);
  } else {
    M5.Display.fillScreen(TFT_BLACK);
    M5.Display.setCursor(10, 50);
    M5.Display.println("Booting AtomS3R...");
  }

  // Load Preferences
  preferences.begin("tally-arbiter", false);
  if (preferences.getString("deviceid").length() > 0) DeviceId = preferences.getString("deviceid");
  if (preferences.getString("devicename").length() > 0) DeviceName = preferences.getString("devicename");
  if (preferences.getString("opMode").length() > 0) operatingMode = preferences.getString("opMode");
  if (preferences.isKey("useDHCP")) useDHCP = preferences.getBool("useDHCP", true);
  if (preferences.getString("staticIP").length() > 0) static_ip = preferences.getString("staticIP");
  if (preferences.getString("staticMask").length() > 0) static_mask = preferences.getString("staticMask");
  if (preferences.getString("staticGW").length() > 0) static_gw = preferences.getString("staticGW");
  if (preferences.getString("staticDNS").length() > 0) static_dns = preferences.getString("staticDNS");
  if (preferences.getString("cueHost").length() > 0) cuesystem_host = preferences.getString("cueHost");
  if (preferences.isKey("cuePort")) cuesystem_port = preferences.getInt("cuePort", 4000);
  if (preferences.isKey("cueChan")) cuesystem_channel = preferences.getInt("cueChan", 1);
  if (preferences.isKey("nmosAutoDisc")) nmos_auto_discover = preferences.getBool("nmosAutoDisc", true);
  if (preferences.getString("nmosHost").length() > 0) nmos_registry_host = preferences.getString("nmosHost");
  if (preferences.isKey("nmosPort")) nmos_registry_port = preferences.getInt("nmosPort", 8235);
  if (preferences.getString("nmosSrc").length() > 0) nmos_source_id = preferences.getString("nmosSrc");
  if (preferences.getString("nmosPrg").length() > 0) nmos_program_topic = preferences.getString("nmosPrg");
  if (preferences.getString("nmosPvw").length() > 0) nmos_preview_topic = preferences.getString("nmosPvw");
  if (preferences.getString("nmosAux").length() > 0) nmos_aux_topic = preferences.getString("nmosAux");
  if (preferences.isKey("tsl31Port")) tsl31_port = preferences.getInt("tsl31Port", 8910);
  if (preferences.getString("tsl31Trans").length() > 0) tsl31_transport = preferences.getString("tsl31Trans");
  if (preferences.isKey("tsl31Addr")) tsl31_address = preferences.getInt("tsl31Addr", 0);
  if (preferences.isKey("tsl50Port")) tsl50_port = preferences.getInt("tsl50Port", 8900);
  if (preferences.getString("tsl50Trans").length() > 0) tsl50_transport = preferences.getString("tsl50Trans");
  if (preferences.isKey("tsl50Screen")) tsl50_screen = preferences.getInt("tsl50Screen", 0);
  if (preferences.isKey("tsl50Idx")) tsl50_index = preferences.getInt("tsl50Idx", 0);
  if (preferences.isKey("oscCuePort")) osccue_port = preferences.getInt("oscCuePort", 53000);
  if (preferences.getString("oscCueStation").length() > 0) osccue_station_id = preferences.getString("oscCueStation");
  if (preferences.getString("oscCueBanner").length() > 0) osccue_banner = preferences.getString("oscCueBanner");
  if (preferences.isKey("midiPort")) rtpmidi_port = preferences.getInt("midiPort", 5004);
  if (preferences.isKey("midiChan")) rtpmidi_channel = preferences.getInt("midiChan", 1);
  if (preferences.isKey("midiTrig")) rtpmidi_trigger_type = preferences.getInt("midiTrig", 0);
  if (preferences.isKey("midiRed")) rtpmidi_num_red = preferences.getInt("midiRed", 60);
  if (preferences.isKey("midiFlash")) rtpmidi_num_flash_red = preferences.getInt("midiFlash", 61);
  if (preferences.isKey("midiGreen")) rtpmidi_num_green = preferences.getInt("midiGreen", 62);
  if (preferences.isKey("midiYellow")) rtpmidi_num_yellow = preferences.getInt("midiYellow", 63);
  if (preferences.isKey("midiBlue")) rtpmidi_num_blue = preferences.getInt("midiBlue", 64);
  if (preferences.isKey("midiWhite")) rtpmidi_num_white = preferences.getInt("midiWhite", 65);
  if (preferences.isKey("oscPort")) osc_port = preferences.getInt("oscPort", 8000);
  if (preferences.getString("oscPrefix").length() > 0) osc_prefix = preferences.getString("oscPrefix");
  if (preferences.getString("oscMsg").length() > 0) osc_custom_message = preferences.getString("oscMsg");
  if (preferences.getString("pairGroup").length() > 0) pairingGroup = preferences.getString("pairGroup");
  if (preferences.getString("pairIP").length() > 0) pairedTargetIP = preferences.getString("pairIP");
  if (preferences.getString("pairName").length() > 0) pairedTargetName = preferences.getString("pairName");
  if (preferences.getString("taHost").length() > 0) preferences.getString("taHost").toCharArray(tallyarbiter_host, 40);
  if (preferences.getString("taPort").length() > 0) preferences.getString("taPort").toCharArray(tallyarbiter_port, 6);
  if (preferences.getString("taTSLPort").length() > 0) preferences.getString("taTSLPort").toCharArray(tallyarbiter_TSLport, 6);
  if (preferences.getString("taListenerName").length() > 0) listenerDeviceName = preferences.getString("taListenerName");
  if (preferences.getString("tzName").length() > 0) timezone_name = preferences.getString("tzName");
  if (preferences.getString("tzPosix").length() > 0) custom_tz_posix = preferences.getString("tzPosix");
  if (preferences.isKey("mtcReader")) mtc_reader_enabled = preferences.getBool("mtcReader", false);
  if (preferences.isKey("envSensor")) env_sensor_enabled = preferences.getBool("envSensor", false);
  if (preferences.isKey("promptPort")) promptside_port = preferences.getInt("promptPort", 8000);
  if (preferences.getString("promptChan").length() > 0) promptside_channel = preferences.getString("promptChan");
  if (preferences.getString("promptWing").length() > 0) promptside_wing_label = preferences.getString("promptWing");
  if (preferences.isKey("mscPort")) msc_rtpmidi_port = preferences.getInt("mscPort", 5004);
  if (preferences.isKey("mscDev")) msc_device_id = preferences.getInt("mscDev", 0x7F);
  if (preferences.isKey("mscFmt")) msc_cmd_format = preferences.getInt("mscFmt", 0x7F);
  if (preferences.isKey("mBtnType")) midi_btn_type = preferences.getInt("mBtnType", 1);
  if (preferences.isKey("mBtnChan")) midi_btn_channel = preferences.getInt("mBtnChan", 1);
  if (preferences.isKey("mBtnNum")) midi_btn_number = preferences.getInt("mBtnNum", 60);
  if (preferences.isKey("mBtnPress")) midi_btn_val_press = preferences.getInt("mBtnPress", 127);
  if (preferences.isKey("mBtnRel")) midi_btn_val_release = preferences.getInt("mBtnRel", 0);
  if (preferences.isKey("cpuFreq")) cpu_freq_mhz = preferences.getInt("cpuFreq", 80);
  if (preferences.isKey("dimTimeout")) screen_dim_timeout_sec = preferences.getInt("dimTimeout", 60);
  if (preferences.getString("vmixHost").length() > 0) vmix_host = preferences.getString("vmixHost");
  if (preferences.isKey("vmixPort")) vmix_port = preferences.getInt("vmixPort", 8099);
  if (preferences.isKey("vmixInput")) vmix_input = preferences.getInt("vmixInput", 1);
  if (preferences.getString("vmixLbl").length() > 0) vmix_label = preferences.getString("vmixLbl");
  if (preferences.isKey("vmixBtn")) vmix_btn_action = preferences.getInt("vmixBtn", 0);
  if (preferences.getString("wifiSsid").length() > 0) wifi_ssid = preferences.getString("wifiSsid");
  if (preferences.getString("wifiPass").length() > 0) wifi_pass = preferences.getString("wifiPass");
  if (preferences.isKey("wifiKeepOn")) wifi_keep_on_with_poe = preferences.getBool("wifiKeepOn", false);
  if (preferences.getString("rtpSess").length() > 0) rtpmidi_session_name = preferences.getString("rtpSess");
  if (preferences.isKey("rtpMdns")) rtpmidi_mdns_enabled = preferences.getBool("rtpMdns", true);
  if (preferences.getString("rtpPeerHost").length() > 0) rtpmidi_peer_host = preferences.getString("rtpPeerHost");
  if (preferences.isKey("rtpPeerPort")) rtpmidi_peer_port = preferences.getInt("rtpPeerPort", 5004);
  if (preferences.isKey("mtcPort")) mtc_rtpmidi_port = preferences.getInt("mtcPort", 5006);
  if (preferences.getString("mtcSess").length() > 0) mtc_session_name = preferences.getString("mtcSess");
  if (preferences.isKey("mtcMdns")) mtc_mdns_enabled = preferences.getBool("mtcMdns", true);
  if (preferences.getString("mtcPeerHost").length() > 0) mtc_peer_host = preferences.getString("mtcPeerHost");
  if (preferences.isKey("mtcPeerPort")) mtc_peer_port = preferences.getInt("mtcPeerPort", 5004);
  if (preferences.isKey("sacnUni")) sacn_universe = constrain(preferences.getInt("sacnUni", 1), 1, 63999);
  if (preferences.isKey("sacnThr")) sacn_threshold = constrain(preferences.getInt("sacnThr", 128), 1, 255);
  if (preferences.getString("sacnLbl").length() > 0) sacn_label = preferences.getString("sacnLbl");
  if (preferences.isKey("sacnRed")) sacn_ch_red = constrain(preferences.getInt("sacnRed", 1), 0, 512);
  if (preferences.isKey("sacnGreen")) sacn_ch_green = constrain(preferences.getInt("sacnGreen", 2), 0, 512);
  if (preferences.isKey("sacnYellow")) sacn_ch_yellow = constrain(preferences.getInt("sacnYellow", 3), 0, 512);
  if (preferences.isKey("sacnBlue")) sacn_ch_blue = constrain(preferences.getInt("sacnBlue", 4), 0, 512);
  if (preferences.isKey("sacnPurple")) sacn_ch_purple = constrain(preferences.getInt("sacnPurple", 5), 0, 512);
  if (preferences.isKey("sacnOrange")) sacn_ch_orange = constrain(preferences.getInt("sacnOrange", 6), 0, 512);
  preferences.end();

  // Apply Timezone & Power Management Configuration
  applyTimezoneConfig();
  applyPowerManagementConfig();

  // Initialize I2C for AtomENV on Grove Port (SDA: GPIO 2, SCL: GPIO 1) (Requirement 9)
  if (env_sensor_enabled) {
    Wire.begin(2, 1);
    logger("[AtomENV] Wire I2C initialized on Grove port (SDA: GPIO 2, SCL: GPIO 1)", "info");
  }

  // Create unique listener name & default AppleMIDI session names using MAC
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char macSuffix[10];
  snprintf(macSuffix, sizeof(macSuffix), "%02X%02X%02X", mac[3], mac[4], mac[5]);
  if (!listenerDeviceName.endsWith(macSuffix)) {
    listenerDeviceName += macSuffix;
  }
  if (rtpmidi_session_name.length() == 0) rtpmidi_session_name = listenerDeviceName;
  if (mtc_session_name.length() == 0) mtc_session_name = String("AtomS3R-MTC-") + String(macSuffix);

  // If TCP listener configured, start TCP server
  if (operatingMode == "TSL_31" && tsl31_transport == "TCP") {
    setupTSLTcpServer(tsl31_port);
  } else if (operatingMode == "TSL_50" && tsl50_transport == "TCP") {
    setupTSLTcpServer(tsl50_port);
  }

  taStateMutex = xSemaphoreCreateMutex();
  bootStartTimeMs = millis();

  // 1. Setup Ethernet Network Event Handlers BEFORE ETH.begin()
  WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {
    switch (event) {
      case ARDUINO_EVENT_ETH_START:
        logger("[ETH] Hardware driver started", "info");
        ETH.setHostname(listenerDeviceName.c_str());
        break;
      case ARDUINO_EVENT_ETH_CONNECTED:
        logger("[ETH] Cable connected (Link UP)", "info");
        break;
      case ARDUINO_EVENT_ETH_GOT_IP:
        ETH.setDefault();
        logger(String("[ETH] IP Assigned (") + (useDHCP ? "DHCP" : "Static") + "): " + ETH.localIP().toString(), "info");
        networkConnected = true;
        needNetworkServicesInit = true;
        ethPrecedenceCheckDue = true;
        {
          udpStarted = startActiveUdpListener();
          if (isNMOSIS07() && nmos_auto_discover) {
            needNmosDiscovery = true;
          }
        }
        if (usesTallyArbiter()) {
          connectToServer();
        }
        tallyStateChanged = true;
        break;
      case ARDUINO_EVENT_ETH_LOST_IP:
      case ARDUINO_EVENT_ETH_DISCONNECTED:
        logger("[ETH] Cable disconnected (Link DOWN)", "info");
        if (WiFi.status() != WL_CONNECTED) {
          networkConnected = false;
          udp.stop();
          udpStarted = false;
          disconnectFromServer();
        }
        tallyStateChanged = true;
        break;
      case ARDUINO_EVENT_ETH_STOP:
        logger("[ETH] Interface stopped", "info");
        if (WiFi.status() != WL_CONNECTED) {
          networkConnected = false;
          udp.stop();
          udpStarted = false;
        }
        break;
      default:
        break;
    }
  });

  // 2. Explicitly initialize SPI and W5500 for AtomS3R + AtomPoE
  logger("[ETH] Initializing W5500 SPI (SCK:5, CS:6, MISO:7, MOSI:8)...", "info");
  SPI.begin(ETH_PHY_SPI_SCK, ETH_PHY_SPI_MISO, ETH_PHY_SPI_MOSI, ETH_PHY_CS);
  applyNetworkIPConfig(true);
  if (ETH.begin(ETH_PHY_TYPE, ETH_PHY_ADDR, ETH_PHY_CS, ETH_PHY_IRQ, ETH_PHY_RST, SPI)) {
    logger(String("[ETH] W5500 SPI Ethernet initialized. Waiting for PoE link / ") + (useDHCP ? "DHCP" : "Static IP") + "...", "info");
  } else {
    logger("[ETH] ERROR: ETH.begin returned false! Check AtomPoE hardware seating.", "error");
  }

  // 3. Configure MycilaESPConnect callback (started after 7s grace window ONLY if Ethernet is absent)
  espConnect.setAutoRestart(false);
  espConnect.setBlocking(false);
  espConnect.listen([](Mycila::ESPConnect::State previous, Mycila::ESPConnect::State current) {
    logger(String("[Network] State: ") + String((int)previous) + " -> " + String((int)current), "info");
    if (current == Mycila::ESPConnect::State::NETWORK_CONNECTED) {
      if (isEthernetActive() && !wifi_keep_on_with_poe) {
        ethPrecedenceCheckDue = true;
        return;
      }
      networkConnected = true;
      needNetworkServicesInit = true;
      logger("[Network] Connected! IP: " + getNetworkIPStr(), "info");
      udpStarted = startActiveUdpListener();
      if (isNMOSIS07() && nmos_auto_discover) {
        needNmosDiscovery = true;
      }
      if (usesTallyArbiter()) {
        connectToServer();
      }
      tallyStateChanged = true;
    } else if (current == Mycila::ESPConnect::State::NETWORK_DISCONNECTED) {
      if (!isEthernetActive()) {
        networkConnected = false;
        udp.stop();
        udpStarted = false;
        disconnectFromServer();
        tallyStateChanged = true;
      }
    } else if (current == Mycila::ESPConnect::State::PORTAL_TIMEOUT) {
      logger("[Network] Portal timeout reached; auto-restart prevented. Continuing normal operation.", "info");
    }
  });

  // 4. Setup Web Server endpoints & start listening on port 80
  setupWebServer();

  // 5. Wait up to 7s for PoE Ethernet before enabling Wi-Fi / Captive Portal
  // Prevents Wi-Fi STA/AP netif churn from colliding with busy-network multicast during DHCP startup
  if (isEthernetActive()) {
    checkEthernetWifiPrecedence();
  } else {
    logger("[ETH] Waiting up to 7s for PoE Ethernet link/IP before starting Wi-Fi fallback...", "info");
  }

  // Initial Screen Render
  last_user_or_tally_act = millis();
  renderScreen();

  // 6. Start Socket.IO background task pinned to Core 0 (PRO_CPU)
  xTaskCreatePinnedToCore(
    socketTask,
    "socketTask",
    8192,
    NULL,
    1,
    &socketTaskHandle,
    0
  );
}

// ==========================================
// Main Loop (Core 1: 100% Dedicated to UI & UDP)
// ==========================================
void loop() {
  M5.update();

  // Delayed Wi-Fi fallback: start MycilaESPConnect only if no Ethernet link came up within 7s
  if (!espConnectStarted && !isEthernetActive() && !ETH.linkUp() && (millis() - bootStartTimeMs >= 7000)) {
    startEspConnectFallback();
  }

  if (espConnectStarted && !wifiDisabledForEth && (!isEthernetActive() || wifi_keep_on_with_poe)) {
    espConnect.loop();
  }

  // Deferred mDNS / OTA / NTP startup once an interface has an active IP
  if (needNetworkServicesInit && networkConnected) {
    needNetworkServicesInit = false;
    startNetworkServices();
  }

  if (needNmosDiscovery && networkConnected && servicesStarted) {
    needNmosDiscovery = false;
    discoverNMOSRegistrationServer();
  }

  if (networkConnected && servicesStarted) {
    ArduinoOTA.handle();
  }

  // Deferred /save side-effect application after HTTP 200 confirmation response has flushed
  if (needApplySavedConfig && (millis() - savedConfigTimestampMs >= 150)) {
    needApplySavedConfig = false;
    applyNetworkIPConfig(false);
    applyTimezoneConfig();
    applyPowerManagementConfig();

    if (operatingMode == "TSL_31" && tsl31_transport == "TCP") {
      setupTSLTcpServer(tsl31_port);
    } else if (operatingMode == "TSL_50" && tsl50_transport == "TCP") {
      setupTSLTcpServer(tsl50_port);
    } else if (tslTcpServer != nullptr) {
      tslTcpServer->end();
      delete tslTcpServer;
      tslTcpServer = nullptr;
    }

    if (networkConnected) {
      if (sacnArtnetScanActive) {
        artnetScanUdp.stop();
        sacnDiscUdp.stop();
        sacnArtnetScanActive = false;
        sacnWasListeningBeforeScan = false;
      }
      udpStarted = startActiveUdpListener();
      startMidiReceivers();
      connectConfiguredMidiPeers();
      if (isNMOSIS07() && nmos_auto_discover) needNmosDiscovery = true;
      if (isVmix()) vmixReconnectRequested = true;
    }

    if (servicesStarted) {
      MDNS.addServiceTxt("cuelx-tally", "udp", "role", getActiveRoleTag());
      MDNS.addServiceTxt("cuelx-tally", "udp", "mode", operatingMode.c_str());
      MDNS.addServiceTxt("cuelx-tally", "udp", "group", pairingGroup.c_str());
      MDNS.addServiceTxt("cuelx-tally", "udp", "name", listenerDeviceName.c_str());
      registerAppleMidiMDNS();
    }

    if (usesTallyArbiter()) {
      connectToServer();
    } else {
      disconnectFromServer();
    }
    tallyStateChanged = true;
  }

  // 0. Ethernet Precedence: Keep Wi-Fi powered down when PoE Ethernet is active
  static unsigned long lastEthPrecedenceCheck = 0;
  if (ethPrecedenceCheckDue || (millis() - lastEthPrecedenceCheck >= 1000)) {
    ethPrecedenceCheckDue = false;
    lastEthPrecedenceCheck = millis();
    checkEthernetWifiPrecedence();
  }

  // 0.2 Tally Arbiter Auto-Connect / Keep-Alive Watchdog (thread-safe flag handoff to Core 0)
  static unsigned long lastTAConnectCheck = 0;
  if (usesTallyArbiter() && networkConnected && !taSocketConnected) {
    if (millis() - lastTAConnectCheck >= 3000) {
      lastTAConnectCheck = millis();
      logger("[TallyArbiter] Ensuring connection to server...", "info");
      connectToServer();
    }
  }

  if (newTaChatWake) {
    newTaChatWake = false;
    wakeDisplayFromDim();
  }

  // 0.5 Power & Thermal Management: Auto-dim display when idle in Standby / Off
  if (screen_dim_timeout_sec > 0) {
    bool isLiveOnAir = (actualType == "\"program\"" || actualType == "\"preview\"" || (isTP() && presenterCueActive) ||
                        (isP2PMode() && isPresenter() && ch1state) ||
                        cuesystem_ack_active || promptside_state == "go" || msc_state == "go" ||
                        midi_active_red || osc_active_red || nmos_program_active || osccue_state == "go" ||
                        (isVmix() && vmix_tally_val > 0) ||
                        (isSACN() && (sacn_active_red || sacn_active_green || sacn_active_yellow || sacn_active_blue || sacn_active_purple || sacn_active_orange)) ||
                        (mtc_reader_enabled && lastMTCTime > 0 && (millis() - lastMTCTime < 3000UL)));
    if (isLiveOnAir) {
      last_user_or_tally_act = millis();
      if (screen_dimmed) {
        wakeDisplayFromDim();
      }
    } else if (!screen_dimmed && (millis() - last_user_or_tally_act >= (unsigned long)screen_dim_timeout_sec * 1000)) {
      screen_dimmed = true;
      M5.Display.setBrightness(25); // Dim to 10% backlight
      logger("[Power] Inactive for " + String(screen_dim_timeout_sec) + "s in standby/off. Backlight auto-dimmed to 10% to minimize PoE heating.", "info");
    }
  }

  // Deferred /rtpmidi save/invite execution safely on Core 1
  if (needMidiReinit && networkConnected) {
    needMidiReinit = false;
    bool doRtp = needRtpInvite;
    bool doMtc = needMtcInvite;
    needRtpInvite = false;
    needMtcInvite = false;
    startMidiReceivers();
    if (doRtp && rtpmidi_peer_host.length() > 0 && activeRtpMidiBoundPort > 0) {
      rtpmidi_local_ssrc = generateAppleMidiSSRC(0x41544F4D);
      rtpmidi_ctrl_connected = false;
      rtpmidi_data_connected = false;
      rtpmidi_session_connected = false;
      rtpmidi_data_in_retries = 0;
      IPAddress targetIP = resolveMidiHost(rtpmidi_peer_host);
      if (targetIP != IPAddress(0, 0, 0, 0)) {
        String sess = rtpmidi_session_name.length() > 0 ? rtpmidi_session_name : listenerDeviceName;
        rtpmidi_peer_ip = targetIP;
        rtpmidi_peer_ctrl_port = (uint16_t)rtpmidi_peer_port;
        rtpmidi_peer_data_port = (uint16_t)(rtpmidi_peer_port + 1);
        sendAppleMidiInvite(rtpMidiCtrlUdp, targetIP, (uint16_t)rtpmidi_peer_port, rtpmidi_local_ssrc, sess);
      }
    }
    if (doMtc && mtc_reader_enabled && mtc_peer_host.length() > 0) {
      mtc_local_ssrc = generateAppleMidiSSRC(0x4D544331);
      mtc_ctrl_connected = false;
      mtc_data_connected = false;
      mtc_session_connected = false;
      mtc_data_in_retries = 0;
      mtc_ck_warmup_left = 0;
      mtc_rx_pkt_count = 0;
      mtc_rx_qf_count = 0;
      mtc_rx_sysex_count = 0;
      mtc_qframe_mask = 0;
      IPAddress targetIP = resolveMidiHost(mtc_peer_host);
      if (targetIP != IPAddress(0, 0, 0, 0)) {
        String sess = mtc_session_name.length() > 0 ? mtc_session_name : (listenerDeviceName + "-MTC");
        mtc_peer_ip = targetIP;
        mtc_peer_ctrl_port = (uint16_t)mtc_peer_port;
        mtc_peer_data_port = (uint16_t)(mtc_peer_port + 1);
        if (activeMtcBoundPort > 0) {
          sendAppleMidiInvite(mtcCtrlUdp, targetIP, (uint16_t)mtc_peer_port, mtc_local_ssrc, sess);
        } else if (activeRtpMidiBoundPort > 0 && (uint16_t)mtc_rtpmidi_port == activeRtpMidiBoundPort) {
          sendAppleMidiInvite(rtpMidiCtrlUdp, targetIP, (uint16_t)mtc_peer_port, mtc_local_ssrc, sess);
        }
      }
    }
  }

  // 1. Process incoming packets with sub-millisecond latency (TSL 3.1 UDP, ETC, NMOS, rtpMIDI, MTC, OSC, Promptside, MSC, sACN)
  processIncomingTSL();
  processTallyMidiReceivers();
  processMtcMidiReceivers();

  // 1.1 Process on-demand two-pass mDNS AppleMIDI discovery on Core 1 (never stalls AsyncWebServer)
  if (midiScanRequested && !midiScanInProgress) {
    midiScanRequested = false;
    midiScanInProgress = true;
    runAppleMidiMdnsScan();
    midiScanInProgress = false;
  }

  // 1.2 Process on-demand Art-Net ArtPoll & ANSI E1.31 Universe Discovery (Core 1 safe)
  if (sacnArtnetScanRequested) {
    sacnArtnetScanRequested = false;
    startSacnArtnetScan();
  }
  if (sacnArtnetScanActive) {
    processSacnArtnetScan();
  }

  // 1.5 P2P Heartbeat & Peer Loss Fault Detection (Requirement 7)
  handleP2PHeartbeatCheck();

  // 1.8 Read M5Stack AtomENV Sensor on I2C Grove Port (Requirement 9)
  readAtomEnvSensor();

  // 2. Handle flash effect if requested by Tally Arbiter
  if (flashRequested) {
    flashRequested = false;
    for (int i = 0; i < 3; i++) {
      if (doubleBufferEnabled) {
        canvas.fillScreen(TFT_WHITE);
        canvas.pushSprite(0, 0);
        delay(100);
        canvas.fillScreen(TFT_BLACK);
        canvas.pushSprite(0, 0);
        delay(100);
      } else {
        M5.Display.fillScreen(TFT_WHITE);
        delay(100);
        M5.Display.fillScreen(TFT_BLACK);
        delay(100);
      }
    }
    renderScreen();
  }

  // 3. IMU Screen Auto-Orientation (Requirement 5)
  // Ensures screen text is ALWAYS right-side up regardless of physical unit orientation
  static unsigned long lastIMUCheck = 0;
  if (millis() - lastIMUCheck >= 80) {
    lastIMUCheck = millis();
    float ax = 0, ay = 0, az = 0;
    if (M5.Imu.isEnabled()) {
      M5.Imu.getAccel(&ax, &ay, &az);
      uint8_t targetRot = currentRotation;
      if (fabs(ay) >= fabs(ax)) {
        if (ay < -0.45f) targetRot = 2;      // Upright (Grove/PoE ports at bottom)
        else if (ay > 0.45f) targetRot = 0;  // Inverted 180 (Grove/PoE ports at top)
      } else {
        if (ax > 0.45f) targetRot = 1;       // Rotated 90 deg clockwise (ports on left)
        else if (ax < -0.45f) targetRot = 3; // Rotated 90 deg counter-clockwise (ports on right)
      }

      if (targetRot != currentRotation) {
        if (pendingRotation != targetRot) {
          pendingRotation = targetRot;
          pendingRotTime = millis();
        } else if (millis() - pendingRotTime >= 200) { // 200ms debounce
          currentRotation = targetRot;
          // CRITICAL FIX: Only rotate hardware scanout; do NOT double-rotate canvas!
          M5.Display.setRotation(currentRotation);
          logger(String("[IMU] Screen auto-rotated to ") + String(getPhysicalRotationDegrees()) + " degrees (rot=" + String(currentRotation) + ")", "info");
          renderScreen();
        }
      } else {
        pendingRotation = currentRotation;
      }
    }
  }

  // 4. Smooth Flashing (ETC Standby, Promptside Standby, P2P Disconnect Alarm, Flash Red) & OSC text ticker
  static unsigned long lastFlashTickerTime = 0;
  bool isFlashing = (isETCCueSystem() && actualType == "\"standby\"" && !cuesystem_ack_active) ||
                    (actualType == "\"flashred\"") ||
                    (isOSCCueLight() && osccue_state == "standby_ack" && !osccue_ack_done) ||
                    (isPromptside() && promptside_state == "standby_ack" && !promptside_ack_done) ||
                    (isP2PMode() && p2p_disconnected_state);
  bool isTicker = (isOSC() && osc_custom_message.length() > 9) ||
                  ((isTSL31Listener() || isTSL50Listener()) && (isTSL31Listener() ? tsl31_name : tsl50_name).length() > 9) ||
                  (isPromptside() && promptside_cue_text.length() > 9) ||
                  (usesTallyArbiter() && LastMessage.length() > 19);

  if (isFlashing) {
    if (millis() - lastFlashTickerTime >= 200) {
      lastFlashTickerTime = millis();
      renderScreen();
    }
  } else if (isTicker) {
    if (millis() - lastFlashTickerTime >= 35) {
      lastFlashTickerTime = millis();
      renderScreen();
    }
  }

  // 5. Button Handling on AtomS3R Screen Button
  // Single click: Mode-aware action
  if (M5.BtnA.wasClicked()) {
    wakeDisplayFromDim();
    if (isPromptside()) {
      // Requirement 2: Promptside Acknowledge Return
      logger(String("[Button] Promptside ACK pressed for CH ") + promptside_channel, "info");
      promptside_ack_done = true;
      if (networkConnected) {
        sendPromptsideAck();
      }
      renderScreen();
    } else if (isETCCueSystem()) {
      logger(String("[Button] CueSystem Acknowledge pressed for CH ") + String(cuesystem_channel), "info");
      cuesystem_ack_active = true;
      if (networkConnected) {
        sendCueAck();
      }
      renderScreen();
    } else if (isOSCCueLight()) {
      logger(String("[Button] OSC Cue Light ACK pressed for station ") + osccue_station_id, "info");
      osccue_ack_done = true;
      if (networkConnected) {
        sendOSCCueLightState("ack");
      }
      renderScreen();
    } else if (isNMOSIS07()) {
      logger("[Button] NMOS IS-07 Tally toggle pressed", "info");
      nmos_program_active = !nmos_program_active;
      if (nmos_program_active) {
        actualType = "\"program\"";
        actualColor = "#FF0000";
      } else {
        actualType = "";
        actualColor = "";
      }
      if (networkConnected) {
        sendNMOSTally(nmos_program_active);
      }
      renderScreen();
    } else if (isRTPMidi() || isMSCRTPMidi()) {
      // Requirement 6: Transmit configured MIDI Button Action back to host
      logger("[Button] MIDI return action triggered", "info");
      sendMidiButtonAction(true);
      delay(40);
      sendMidiButtonAction(false);
      renderScreen();
    } else if (isOSC()) {
      logger("[Button] OSC Test Toggle pressed", "info");
      osc_active_red = !osc_active_red;
      evaluateOSCState();
      renderScreen();
    } else if (isTSL31Listener() || isTSL50Listener() || isSACN()) {
      logger("[Button] Listener Info toggle pressed", "info");
      currentScreen = (currentScreen == 0) ? 1 : 0;
      renderScreen();
    } else if (isVmix()) {
      if (vmix_btn_action == 0) {
        logger("[Button] vMix Diagnostics Screen toggle pressed", "info");
        currentScreen = (currentScreen == 0) ? 1 : 0;
        renderScreen();
      } else {
        logger(String("[Button] vMix trigger queued for Input ") + String(vmix_input), "info");
        vmixButtonActionRequested = true;
      }
    } else {
      logger(String("[Button] Single Click: Toggle Cue CH1 (") + (isPresenter() ? "Presenter Preview" : "TP Program") + ")", "info");
      ch1state = !ch1state;
      if (isP2PMode() && isTP()) {
        if (taStateMutex != NULL && xSemaphoreTake(taStateMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
          actualType = ch1state ? "\"program\"" : "";
          actualColor = ch1state ? "#FF0000" : "";
          xSemaphoreGive(taStateMutex);
        } else {
          actualType = ch1state ? "\"program\"" : "";
          actualColor = ch1state ? "#FF0000" : "";
        }
      } else if (isP2PMode() && isPresenter()) {
        if (taStateMutex != NULL && xSemaphoreTake(taStateMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
          if (actualType != "\"program\"") {
            actualType = ch1state ? "\"preview\"" : "";
            actualColor = ch1state ? "#00FF00" : "";
          }
          xSemaphoreGive(taStateMutex);
        } else {
          if (actualType != "\"program\"") {
            actualType = ch1state ? "\"preview\"" : "";
            actualColor = ch1state ? "#00FF00" : "";
          }
        }
      }
      if (networkConnected) {
        sendtally(1, ch1state);
      }
      renderScreen();
    }
  }

  // Double click: Switch screen
  if (M5.BtnA.wasDoubleClicked()) {
    wakeDisplayFromDim();
    logger("[Button] Double Click: Switch Screen", "info");
    currentScreen = (currentScreen == 0) ? 1 : 0;
    renderScreen();
  }

  // Hold (>1.5s): Cycle brightness
  if (M5.BtnA.wasHold()) {
    logger("[Button] Hold: Step Brightness", "info");
    updateBrightness();
  }

  // Long press (>7s): Reset network settings & reboot
  if (M5.BtnA.pressedFor(7000)) {
    logger("[Button] Emergency Long Press (>7s): Resetting Network Settings", "error");
    if (doubleBufferEnabled) {
      canvas.fillScreen(TFT_RED);
      canvas.setTextColor(TFT_WHITE, TFT_RED);
      canvas.setTextDatum(middle_center);
      canvas.drawString("RESETTING...", 64, 64);
      canvas.pushSprite(0, 0);
    }
    delay(1000);
    ESP.restart();
  }

  // 6. Smooth 1-Second Clock & State Rollover Detection
  time_t currentEpoch;
  time(&currentEpoch);
  static time_t lastEpoch = 0;
  static unsigned long lastUptimeSecond = 0;
  unsigned long currentUptimeSecond = millis() / 1000;

  bool secondChanged = false;
  if (currentEpoch > 100000) {
    if (currentEpoch != lastEpoch) {
      lastEpoch = currentEpoch;
      secondChanged = true;
    }
  } else {
    if (currentUptimeSecond != lastUptimeSecond) {
      lastUptimeSecond = currentUptimeSecond;
      secondChanged = true;
    }
  }

  // Periodic TP P2P state refresh (every 2 seconds)
  static unsigned long lastTPBroadcast = 0;
  if (millis() - lastTPBroadcast >= 2000) {
    lastTPBroadcast = millis();
    if (networkConnected && isP2PMode() && isTP()) {
      sendtally(1, ch1state);
    }
  }

  if (secondChanged || tallyStateChanged) {
    tallyStateChanged = false;
    renderScreen();
  }

  // Dynamic FreeRTOS Idle Yield:
  // Yielding 2ms when idle allows FreeRTOS idle task to invoke Xtensa 'waiti 0' instruction,
  // halting CPU pipeline execution and cutting active core power by >70% between packets.
  if (isFlashing || isTicker) {
    vTaskDelay(pdMS_TO_TICKS(1));
  } else {
    vTaskDelay(pdMS_TO_TICKS(2));
  }
}

// ==========================================
// Tally Arbiter Socket.IO Client Logic
// ==========================================
void socketTask(void *pvParameters) {
  logger("[Task] Socket.IO background task running on Core 0", "info");
  for (;;) {
    if (taDisconnectRequested) {
      taDisconnectRequested = false;
      if (socket.isConnected()) {
        socket.disconnect();
        logger("[TallyArbiter] Disconnected from server (Network link down)", "info");
      }
    }
    if (networkConnected && usesTallyArbiter()) {
      if (taConnectRequested) {
        taConnectRequested = false;
        if (!socket.isConnected()) {
          logger(String("[TallyArbiter] Connecting to ") + tallyarbiter_host + ":" + tallyarbiter_port, "info");
          socket.onEvent(socket_event);
          socket.setReconnectInterval(5000);
          socket.begin(tallyarbiter_host, atol(tallyarbiter_port));
        }
      }
      socket.loop();
    }
    taSocketConnected = socket.isConnected();

    // vMix TCP API client also runs strictly on Core 0 so connect timeouts never stall Core 1 UI
    handleVmixSocketLoop();

    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

void handleVmixSocketLoop() {
  static unsigned long lastVmixReconnectAttempt = 0;
  static unsigned long lastVmixPollTime = 0;

  if (!networkConnected || !isVmix()) {
    if (vmixClient.connected()) {
      vmixClient.stop();
    }
    if (vmixConnected) {
      vmixConnected = false;
      vmixRxBuffer = "";
      tallyStateChanged = true;
    }
    return;
  }

  if (vmixReconnectRequested) {
    vmixReconnectRequested = false;
    if (vmixClient.connected()) {
      vmixClient.stop();
    }
    vmixConnected = false;
    vmixRxBuffer = "";
    lastVmixReconnectAttempt = 0;
    tallyStateChanged = true;
  }

  if (!vmixClient.connected()) {
    if (vmixConnected) {
      vmixConnected = false;
      vmixRxBuffer = "";
      logger("[vMix] TCP connection closed; reconnecting...", "info");
      tallyStateChanged = true;
    }
    unsigned long now = millis();
    if (lastVmixReconnectAttempt == 0 || (now - lastVmixReconnectAttempt >= 3000)) {
      lastVmixReconnectAttempt = now;
      String targetHost = vmix_host;
      int targetPort = vmix_port > 0 ? vmix_port : 8099;
      if (targetHost.length() > 0) {
        IPAddress ip;
        bool ok = false;
        if (ip.fromString(targetHost)) {
          ok = vmixClient.connect(ip, targetPort, 1500);
        } else {
          ok = vmixClient.connect(targetHost.c_str(), targetPort, 1500);
        }
        if (ok) {
          vmixClient.setNoDelay(true);
          vmixClient.print("SUBSCRIBE TALLY\r\n");
          vmixConnected = true;
          vmixRxBuffer = "";
          lastVmixPollTime = millis();
          logger(String("[vMix] Connected to ") + targetHost + ":" + String(targetPort) + " (Subscribed TALLY)", "info");
          tallyStateChanged = true;
        }
      }
    }
    return;
  }

  // Send button feedback command to vMix if requested from Core 1
  if (vmixButtonActionRequested) {
    vmixButtonActionRequested = false;
    if (vmix_btn_action == 1) {
      vmixClient.print(String("FUNCTION PreviewInput Input=") + String(vmix_input) + "\r\n");
      logger(String("[vMix] Sent FUNCTION PreviewInput Input=") + String(vmix_input), "info");
    } else if (vmix_btn_action == 2) {
      vmixClient.print(String("FUNCTION ActiveInput Input=") + String(vmix_input) + "\r\n");
      logger(String("[vMix] Sent FUNCTION ActiveInput Input=") + String(vmix_input), "info");
    }
  }

  // Periodic 5s TALLY health check to detect half-open TCP drops promptly
  if (millis() - lastVmixPollTime >= 5000) {
    lastVmixPollTime = millis();
    if (vmixClient.print("TALLY\r\n") == 0) {
      vmixClient.stop();
      vmixConnected = false;
      tallyStateChanged = true;
      return;
    }
  }

  // Parse incoming vMix TCP API lines (e.g. "TALLY OK 012000...")
  while (vmixClient.available() > 0) {
    char c = (char)vmixClient.read();
    if (c == '\r') continue;
    if (c == '\n') {
      String line = vmixRxBuffer;
      vmixRxBuffer = "";
      line.trim();
      if (line.startsWith("TALLY OK ")) {
        String states = line.substring(9);
        int idx = vmix_input - 1;
        int nextState = 0;
        if (idx >= 0 && idx < (int)states.length()) {
          char sc = states.charAt(idx);
          if (sc == '1') nextState = 1;      // Program (Red)
          else if (sc == '2') nextState = 2; // Preview (Green)
          else nextState = 0;                // Off (Black)
        }
        bool changed = false;
        if (taStateMutex != NULL && xSemaphoreTake(taStateMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
          if (vmix_tally_val != nextState) {
            vmix_tally_val = nextState;
            changed = true;
          }
          actualType = (nextState == 1) ? "\"program\"" : ((nextState == 2) ? "\"preview\"" : "");
          actualColor = (nextState == 1) ? "#FF0000" : ((nextState == 2) ? "#00FF00" : "");
          xSemaphoreGive(taStateMutex);
        } else {
          if (vmix_tally_val != nextState) {
            vmix_tally_val = nextState;
            changed = true;
          }
          actualType = (nextState == 1) ? "\"program\"" : ((nextState == 2) ? "\"preview\"" : "");
          actualColor = (nextState == 1) ? "#FF0000" : ((nextState == 2) ? "#00FF00" : "");
        }
        if (changed) {
          logger(String("[vMix] Input ") + String(vmix_input) + " -> " + (nextState == 1 ? "PROGRAM (Red)" : (nextState == 2 ? "PREVIEW (Green)" : "OFF")), "info");
          tallyStateChanged = true;
        }
      }
    } else if (vmixRxBuffer.length() < 512) {
      vmixRxBuffer += c;
    }
  }
}

void ws_emit(String event, const char *payload) {
  if (payload) {
    String msg = "[\"" + event + "\"," + payload + "]";
    socket.sendEVENT(msg);
  } else {
    String msg = "[\"" + event + "\"]";
    socket.sendEVENT(msg);
  }
}

void connectToServer() {
  if (!networkConnected) {
    logger("[TallyArbiter] Network not connected; deferring connectToServer()", "info");
    return;
  }
  taDisconnectRequested = false;
  taConnectRequested = true;
}

void disconnectFromServer() {
  taConnectRequested = false;
  taDisconnectRequested = true;
}

void socket_event(socketIOmessageType_t type, uint8_t *payload, size_t length) {
  String eventMsg = "";
  String eventType = "";
  String eventContent = "";

  switch (type) {
    case sIOtype_CONNECT:
      socket_Connected((char *)payload, length);
      break;

    case sIOtype_DISCONNECT:
      logger("[TallyArbiter] Disconnected from server.", "info");
      tallyStateChanged = true;
      break;

    case sIOtype_EVENT:
      eventMsg = (char *)payload;
      eventType = eventMsg.substring(2, eventMsg.indexOf("\"", 2));
      eventContent = eventMsg.substring(eventType.length() + 4);
      eventContent.remove(eventContent.length() - 1);

      if (eventType == "bus_options") {
        if (taStateMutex != NULL) xSemaphoreTake(taStateMutex, portMAX_DELAY);
        BusOptions = JSON.parse(eventContent);
        if (taStateMutex != NULL) xSemaphoreGive(taStateMutex);
      }
      if (eventType == "reassign")    socket_Reassign(eventContent);
      if (eventType == "flash")       socket_Flash();
      if (eventType == "messaging" || eventType == "chat") socket_Messaging(eventContent);

      if (eventType == "deviceId") {
        if (taStateMutex != NULL) xSemaphoreTake(taStateMutex, portMAX_DELAY);
        DeviceId = eventContent.substring(1, eventContent.length() - 1);
        if (taStateMutex != NULL) xSemaphoreGive(taStateMutex);
        SetDeviceName();
        showDeviceInfo();
      }

      if (eventType == "devices") {
        if (taStateMutex != NULL) xSemaphoreTake(taStateMutex, portMAX_DELAY);
        Devices = JSON.parse(eventContent);
        if (taStateMutex != NULL) xSemaphoreGive(taStateMutex);
        SetDeviceName();
      }

      if (eventType == "device_states") {
        if (taStateMutex != NULL) xSemaphoreTake(taStateMutex, portMAX_DELAY);
        DeviceStates = JSON.parse(eventContent);
        if (taStateMutex != NULL) xSemaphoreGive(taStateMutex);
        processTallyData();
      }
      break;

    default:
      break;
  }
}

void socket_Connected(const char *payload, size_t length) {
  logger("[TallyArbiter] Connected successfully.", "info");
  String deviceObj = "{\"deviceId\": \"" + DeviceId + "\", \"listenerType\": \"" + listenerDeviceName + "\", \"canBeReassigned\": true, \"canBeFlashed\": true, \"supportsChat\": true }";
  char charDeviceObj[1024];
  strcpy(charDeviceObj, deviceObj.c_str());
  ws_emit("listenerclient_connect", charDeviceObj);
  tallyStateChanged = true;
}

void socket_Flash() {
  logger("[TallyArbiter] Flash triggered!", "info");
  flashRequested = true;
}

void socket_Reassign(String payload) {
  int commaIndex = payload.indexOf(',');
  String oldDeviceId = payload.substring(0, commaIndex);
  String newDeviceId = payload.substring(commaIndex + 1);
  newDeviceId = newDeviceId.substring(0, newDeviceId.indexOf(','));

  oldDeviceId.replace("\"", "");
  newDeviceId.replace("\"", "");

  String reassignObj = "{\"oldDeviceId\": \"" + oldDeviceId + "\", \"newDeviceId\": \"" + newDeviceId + "\"}";
  char charReassignObj[1024];
  strcpy(charReassignObj, reassignObj.c_str());
  ws_emit("listener_reassign_object", charReassignObj);
  ws_emit("devices");

  if (taStateMutex != NULL) xSemaphoreTake(taStateMutex, portMAX_DELAY);
  DeviceId = newDeviceId;
  if (taStateMutex != NULL) xSemaphoreGive(taStateMutex);

  preferences.begin("tally-arbiter", false);
  preferences.putString("deviceid", newDeviceId);
  preferences.end();
  SetDeviceName();
}

void socket_Messaging(String payload) {
  String messageType = "";
  String message = "";
  String trimmed = payload;
  trimmed.trim();

  // Parse as JSON array so commas or escaped quotes inside chat messages stay intact
  JSONVar arr = JSON.parse(String("[") + trimmed + "]");
  if (JSON.typeof(arr) == "array" && arr.length() > 0) {
    if (JSON.typeof(arr[0]) == "object") {
      if (arr[0].hasOwnProperty("type")) messageType = (const char*)arr[0]["type"];
      if (arr[0].hasOwnProperty("message")) message = (const char*)arr[0]["message"];
      else if (arr[0].hasOwnProperty("text")) message = (const char*)arr[0]["text"];
    } else {
      messageType = (JSON.typeof(arr[0]) == "string") ? String((const char*)arr[0]) : JSON.stringify(arr[0]);
      if (arr.length() >= 3) {
        message = (JSON.typeof(arr[2]) == "string") ? String((const char*)arr[2]) : JSON.stringify(arr[2]);
      } else if (arr.length() == 2) {
        message = (JSON.typeof(arr[1]) == "string") ? String((const char*)arr[1]) : JSON.stringify(arr[1]);
      }
    }
  }

  // Fallback string slice if JSON.parse failed
  if (message.length() == 0 && trimmed.length() > 0) {
    int firstComma = trimmed.indexOf(',');
    if (firstComma > 0) {
      messageType = trimmed.substring(0, firstComma);
      messageType.replace("\"", "");
      message = trimmed.substring(firstComma + 1);
      int secondComma = message.indexOf(',');
      if (secondComma >= 0) message = message.substring(secondComma + 1);
      message.trim();
      if (message.startsWith("\"") && message.endsWith("\"") && message.length() >= 2) {
        message = message.substring(1, message.length() - 1);
      }
    } else {
      message = trimmed;
      message.replace("\"", "");
    }
  }

  messageType.trim();
  message.trim();
  String formatted = (messageType.length() > 0 && messageType != "server" && message.length() > 0)
                       ? (messageType + ": " + message)
                       : message;

  if (taStateMutex != NULL) xSemaphoreTake(taStateMutex, portMAX_DELAY);
  LastMessage = formatted;
  if (taStateMutex != NULL) xSemaphoreGive(taStateMutex);

  logger(String("[TallyArbiter Chat] ") + (formatted.length() > 0 ? formatted : "(cleared)"), "info");
  newTaChatWake = true;
  evaluateMode();
}

void processTallyData() {
  if (taStateMutex != NULL) xSemaphoreTake(taStateMutex, portMAX_DELAY);
  bool typeChanged = false;
  bool hasProgram = false;
  bool hasPreview = false;
  String bestType = "";
  String bestColor = "";
  int bestPriority = -1;

  for (int i = 0; i < DeviceStates.length(); i++) {
    if (DeviceStates[i]["sources"].length() > 0) {
      String busId = JSON.stringify(DeviceStates[i]["busId"]);
      String bType = getBusTypeById(busId);
      String bColor = getBusColorById(busId);
      int bPriority = getBusPriorityById(busId);
      if (bType == "\"program\"") hasProgram = true;
      else if (bType == "\"preview\"") hasPreview = true;

      if (!typeChanged || bType == "\"program\"" ||
          (bestType != "\"program\"" && (bPriority > bestPriority || (bPriority == bestPriority && bType == "\"preview\"")))) {
        bestType = bType;
        bestColor = bColor;
        bestPriority = bPriority;
      }
      typeChanged = true;
    }
  }

  if (!typeChanged) {
    actualType = "";
    actualColor = "";
    actualPriority = 0;
  } else {
    actualType = bestType;
    actualColor = bestColor;
    actualPriority = bestPriority;
  }

  // Keep local ch1state synced with Tally Arbiter server state
  if (usesTallyArbiter()) {
    if (isTP()) ch1state = hasProgram;
    else if (isPresenter()) ch1state = hasPreview;
  }

  if (taStateMutex != NULL) xSemaphoreGive(taStateMutex);
  evaluateMode();
}

String getBusTypeById(String busId) {
  for (int i = 0; i < BusOptions.length(); i++) {
    if (JSON.stringify(BusOptions[i]["id"]) == busId) {
      return JSON.stringify(BusOptions[i]["type"]);
    }
  }
  return "invalid";
}

String getBusColorById(String busId) {
  for (int i = 0; i < BusOptions.length(); i++) {
    if (JSON.stringify(BusOptions[i]["id"]) == busId) {
      return JSON.stringify(BusOptions[i]["color"]);
    }
  }
  return "invalid";
}

int getBusPriorityById(String busId) {
  for (int i = 0; i < BusOptions.length(); i++) {
    if (JSON.stringify(BusOptions[i]["id"]) == busId) {
      return (int)JSON.stringify(BusOptions[i]["priority"]).toInt();
    }
  }
  return 0;
}

void SetDeviceName() {
  if (taStateMutex != NULL) xSemaphoreTake(taStateMutex, portMAX_DELAY);
  for (int i = 0; i < Devices.length(); i++) {
    if (JSON.stringify(Devices[i]["id"]) == "\"" + DeviceId + "\"") {
      String strDevice = JSON.stringify(Devices[i]["name"]);
      DeviceName = strDevice.substring(1, strDevice.length() - 1);
      break;
    }
  }
  String devNameCopy = DeviceName;
  if (taStateMutex != NULL) xSemaphoreGive(taStateMutex);

  preferences.begin("tally-arbiter", false);
  preferences.putString("devicename", devNameCopy);
  preferences.end();
  evaluateMode();
}

void logger(String strLog, String strType) {
  Serial.println(strLog);
}
