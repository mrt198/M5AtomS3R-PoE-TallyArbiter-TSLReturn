import React, { useState } from 'react';
import { 
  Globe, 
  Save, 
  CheckCircle2, 
  Radio, 
  Network, 
  Search, 
  Link2, 
  ShieldCheck,
  Server,
  Sliders,
  Theater,
  Tv,
  Music,
  Volume2,
  MessageSquare,
  Zap,
  Wifi,
  WifiOff,
  Lock,
  Trash2,
  RefreshCw,
  Send
} from 'lucide-react';
import { SimulatorState } from './AtomSimulator';

interface WebPortalPreviewProps {
  state: SimulatorState;
  setState: React.Dispatch<React.SetStateAction<SimulatorState>>;
}

interface DiscoveredPeer {
  name: string;
  role: 'presenter' | 'tp' | 'cue' | 'nmos' | 'rtpmidi' | 'osc';
  ip: string;
  port: number;
  group: string;
  mode: string;
}

interface DiscoveredWifiAp {
  ssid: string;
  rssi: number;
  channel: number;
  secure: boolean;
}

interface DiscoveredMidiEndpoint {
  name: string;
  session?: string;
  host: string;
  ip: string;
  port: number;
}

interface DiscoveredDmxConsole {
  protocol: 'Art-Net' | 'sACN';
  name: string;
  ip: string;
  port: number;
  artnetPortAddr: number;
  universes: { universe: number; multicastIp: string }[];
}

export const WebPortalPreview: React.FC<WebPortalPreviewProps> = ({ state, setState }) => {
  const [portalPage, setPortalPage] = useState<'dashboard' | 'wifi' | 'rtpmidi'>('dashboard');
  const [formMode, setFormMode] = useState(state.operatingMode);
  const [formDHCP, setFormDHCP] = useState(state.useDHCP);
  const [formStaticIP, setFormStaticIP] = useState(state.staticIP);
  const [formStaticMask, setFormStaticMask] = useState(state.staticMask);
  const [formStaticGW, setFormStaticGW] = useState(state.staticGW);
  const [formStaticDNS, setFormStaticDNS] = useState(state.staticDNS);

  // Tally Arbiter & P2P
  const [formGroup, setFormGroup] = useState(state.pairingGroup);
  const [formPeerIp, setFormPeerIp] = useState(state.pairedTargetIP);
  const [formPeerName, setFormPeerName] = useState(state.pairedTargetName);
  const [formHost, setFormHost] = useState(state.taHost);
  const [formPort, setFormPort] = useState(state.taPort);
  const [formTslPort, setFormTslPort] = useState(state.tslPort);
  const [formDeviceName, setFormDeviceName] = useState(state.deviceName);

  // ETC CueSystem
  const [formCueHost, setFormCueHost] = useState(state.cueHost);
  const [formCuePort, setFormCuePort] = useState(state.cuePort);
  const [formCueChannel, setFormCueChannel] = useState(state.cueChannel);

  // NMOS IS-07
  const [formNmosAutoDisc, setFormNmosAutoDisc] = useState(state.nmosAutoDiscover);
  const [formNmosHost, setFormNmosHost] = useState(state.nmosHost);
  const [formNmosPort, setFormNmosPort] = useState(state.nmosPort);
  const [formNmosSource, setFormNmosSource] = useState(state.nmosSource);
  const [formNmosProgramTopic, setFormNmosProgramTopic] = useState(state.nmosProgramTopic);
  const [formNmosPreviewTopic, setFormNmosPreviewTopic] = useState(state.nmosPreviewTopic);
  const [formNmosAuxTopic, setFormNmosAuxTopic] = useState(state.nmosAuxTopic);

  // TSL 3.1 Listener (Item 2)
  const [formTsl31Port, setFormTsl31Port] = useState(state.tsl31Port);
  const [formTsl31Transport, setFormTsl31Transport] = useState(state.tsl31Transport);
  const [formTsl31Address, setFormTsl31Address] = useState(state.tsl31Address);

  // TSL 5.0 Listener (Item 5)
  const [formTsl50Port, setFormTsl50Port] = useState(state.tsl50Port);
  const [formTsl50Transport, setFormTsl50Transport] = useState(state.tsl50Transport);
  const [formTsl50Screen, setFormTsl50Screen] = useState(state.tsl50Screen);
  const [formTsl50Index, setFormTsl50Index] = useState(state.tsl50Index);

  // OSC Cue Light for iOS (Item 6: RSMCK Protocol)
  const [formOscCuePort, setFormOscCuePort] = useState(state.oscCuePort);
  const [formOscCueStation, setFormOscCueStation] = useState(state.oscCueStation);
  const [formOscCueBanner, setFormOscCueBanner] = useState(state.oscCueBanner);

  // rtpMIDI
  const [formRtpPort, setFormRtpPort] = useState(state.rtpMidiPort);
  const [formRtpChannel, setFormRtpChannel] = useState(state.rtpMidiChannel);
  const [formRtpTriggerType, setFormRtpTriggerType] = useState(state.rtpMidiTriggerType);
  const [formRtpNumRed, setFormRtpNumRed] = useState(state.rtpMidiNumRed);
  const [formRtpNumFlashRed, setFormRtpNumFlashRed] = useState(state.rtpMidiNumFlashRed);
  const [formRtpNumGreen, setFormRtpNumGreen] = useState(state.rtpMidiNumGreen);
  const [formRtpNumYellow, setFormRtpNumYellow] = useState(state.rtpMidiNumYellow);
  const [formRtpNumBlue, setFormRtpNumBlue] = useState(state.rtpMidiNumBlue);
  const [formRtpNumWhite, setFormRtpNumWhite] = useState(state.rtpMidiNumWhite);

  // OSC
  const [formOscPort, setFormOscPort] = useState(state.oscPort);
  const [formOscPrefix, setFormOscPrefix] = useState(state.oscPrefix);
  const [formOscMessage, setFormOscMessage] = useState(state.oscCustomMessage);

  // Timezone & POSIX TZ (Item 1)
  const [formTimezone, setFormTimezone] = useState(state.timezone);
  const [formCustomTZPosix, setFormCustomTZPosix] = useState(state.customTZPosix);

  // Power & Thermal Management (Item 10)
  const [formCpuFreq, setFormCpuFreq] = useState<80 | 160 | 240>(state.cpuFrequency || 80);
  const [formDimTimeout, setFormDimTimeout] = useState<number>(state.screenDimTimeout ?? 60);

  // Global Features (Items 4 & 9)
  const [formMtcReader, setFormMtcReader] = useState(state.mtcReaderEnabled);
  const [formEnvSensor, setFormEnvSensor] = useState(state.envSensorEnabled);

  // Promptside (Item 2)
  const [formPromptsidePort, setFormPromptsidePort] = useState(state.promptsidePort);
  const [formPromptsideChannel, setFormPromptsideChannel] = useState(state.promptsideChannel);
  const [formPromptsideWingLabel, setFormPromptsideWingLabel] = useState(state.promptsideWingLabel);

  // MSC rtpMIDI (Item 3)
  const [formMscPort, setFormMscPort] = useState(state.mscPort);
  const [formMscDeviceId, setFormMscDeviceId] = useState(state.mscDeviceId);
  const [formMscCmdFormat, setFormMscCmdFormat] = useState(state.mscCmdFormat);

  // MIDI Button Return Feedback Action (Item 6)
  const [formMidiBtnType, setFormMidiBtnType] = useState(state.midiBtnType);
  const [formMidiBtnChannel, setFormMidiBtnChannel] = useState(state.midiBtnChannel);
  const [formMidiBtnNumber, setFormMidiBtnNumber] = useState(state.midiBtnNumber);
  const [formMidiBtnPress, setFormMidiBtnPress] = useState(state.midiBtnPress);
  const [formMidiBtnRelease, setFormMidiBtnRelease] = useState(state.midiBtnRelease);

  // vMix Live Production Tally (TCP API 8099)
  const [formVmixHost, setFormVmixHost] = useState(state.vmixHost);
  const [formVmixPort, setFormVmixPort] = useState(state.vmixPort);
  const [formVmixInput, setFormVmixInput] = useState(state.vmixInput);
  const [formVmixLabel, setFormVmixLabel] = useState(state.vmixLabel);
  const [formVmixBtnAction, setFormVmixBtnAction] = useState(state.vmixBtnAction);

  // sACN (E1.31 DMX) Receiver
  const [formSacnUniverse, setFormSacnUniverse] = useState(state.sacnUniverse);
  const [formSacnThreshold, setFormSacnThreshold] = useState(state.sacnThreshold);
  const [formSacnLabel, setFormSacnLabel] = useState(state.sacnLabel);
  const [formSacnChRed, setFormSacnChRed] = useState(state.sacnChRed);
  const [formSacnChGreen, setFormSacnChGreen] = useState(state.sacnChGreen);
  const [formSacnChYellow, setFormSacnChYellow] = useState(state.sacnChYellow);
  const [formSacnChBlue, setFormSacnChBlue] = useState(state.sacnChBlue);
  const [formSacnChPurple, setFormSacnChPurple] = useState(state.sacnChPurple);
  const [formSacnChOrange, setFormSacnChOrange] = useState(state.sacnChOrange);

  const [savedSuccess, setSavedSuccess] = useState(false);
  const [isScanning, setIsScanning] = useState(false);
  const [discoveredPeers, setDiscoveredPeers] = useState<DiscoveredPeer[] | null>(null);
  const [isScanningConsoles, setIsScanningConsoles] = useState(false);
  const [discoveredConsoles, setDiscoveredConsoles] = useState<DiscoveredDmxConsole[] | null>(null);
  const [sacnSelectNotice, setSacnSelectNotice] = useState<string | null>(null);

  // /wifi page state
  const [formWifiSsid, setFormWifiSsid] = useState(state.wifiSsid);
  const [formWifiPass, setFormWifiPass] = useState(state.wifiPass);
  const [formWifiKeepOnWithPoE, setFormWifiKeepOnWithPoE] = useState(state.wifiKeepOnWithPoE);
  const [isScanningWifi, setIsScanningWifi] = useState(false);
  const [wifiScanNote, setWifiScanNote] = useState<string | null>(null);
  const [discoveredWifiAps, setDiscoveredWifiAps] = useState<DiscoveredWifiAp[] | null>(null);

  // /rtpmidi page state
  const [formRtpSessionName, setFormRtpSessionName] = useState(state.rtpMidiSessionName);
  const [formRtpMdnsEnabled, setFormRtpMdnsEnabled] = useState(state.rtpMidiMdnsEnabled);
  const [formRtpPeerHost, setFormRtpPeerHost] = useState(state.rtpMidiPeerHost);
  const [formRtpPeerPort, setFormRtpPeerPort] = useState(state.rtpMidiPeerPort);
  const [formMtcPort, setFormMtcPort] = useState(state.mtcPort);
  const [formMtcSessionName, setFormMtcSessionName] = useState(state.mtcSessionName);
  const [formMtcMdnsEnabled, setFormMtcMdnsEnabled] = useState(state.mtcMdnsEnabled);
  const [formMtcPeerHost, setFormMtcPeerHost] = useState(state.mtcPeerHost);
  const [formMtcPeerPort, setFormMtcPeerPort] = useState(state.mtcPeerPort);
  const [isScanningMidi, setIsScanningMidi] = useState(false);
  const [discoveredMidiPeers, setDiscoveredMidiPeers] = useState<DiscoveredMidiEndpoint[] | null>(null);
  const [midiInviteFeedback, setMidiInviteFeedback] = useState<string | null>(null);

  const handleSubmit = (e: React.FormEvent) => {
    e.preventDefault();
    setState(prev => ({
      ...prev,
      operatingMode: formMode,
      useDHCP: formDHCP,
      staticIP: formStaticIP,
      staticMask: formStaticMask,
      staticGW: formStaticGW,
      staticDNS: formStaticDNS,
      cpuFrequency: formCpuFreq,
      screenDimTimeout: formDimTimeout,
      timezone: formTimezone,
      customTZPosix: formCustomTZPosix,
      mtcReaderEnabled: formMtcReader,
      envSensorEnabled: formEnvSensor,
      pairingGroup: formGroup,
      pairedTargetIP: formPeerIp,
      pairedTargetName: formPeerName,
      taHost: formHost,
      taPort: formPort,
      tslPort: formTslPort,
      deviceName: formDeviceName,
      cueHost: formCueHost,
      cuePort: formCuePort,
      cueChannel: formCueChannel,
      nmosAutoDiscover: formNmosAutoDisc,
      nmosHost: formNmosHost,
      nmosPort: formNmosPort,
      nmosSource: formNmosSource,
      nmosProgramTopic: formNmosProgramTopic,
      nmosPreviewTopic: formNmosPreviewTopic,
      nmosAuxTopic: formNmosAuxTopic,
      tsl31Port: formTsl31Port,
      tsl31Transport: formTsl31Transport,
      tsl31Address: formTsl31Address,
      tsl50Port: formTsl50Port,
      tsl50Transport: formTsl50Transport,
      tsl50Screen: formTsl50Screen,
      tsl50Index: formTsl50Index,
      oscCuePort: formOscCuePort,
      oscCueStation: formOscCueStation,
      oscCueBanner: formOscCueBanner,
      promptsidePort: formPromptsidePort,
      promptsideChannel: formPromptsideChannel,
      promptsideWingLabel: formPromptsideWingLabel,
      mscPort: formMscPort,
      mscDeviceId: formMscDeviceId,
      mscCmdFormat: formMscCmdFormat,
      midiBtnType: formMidiBtnType,
      midiBtnChannel: formMidiBtnChannel,
      midiBtnNumber: formMidiBtnNumber,
      midiBtnPress: formMidiBtnPress,
      midiBtnRelease: formMidiBtnRelease,
      rtpMidiPort: formRtpPort,
      rtpMidiChannel: formRtpChannel,
      rtpMidiTriggerType: formRtpTriggerType,
      rtpMidiNumRed: formRtpNumRed,
      rtpMidiNumFlashRed: formRtpNumFlashRed,
      rtpMidiNumGreen: formRtpNumGreen,
      rtpMidiNumYellow: formRtpNumYellow,
      rtpMidiNumBlue: formRtpNumBlue,
      rtpMidiNumWhite: formRtpNumWhite,
      oscPort: formOscPort,
      oscPrefix: formOscPrefix,
      oscCustomMessage: formOscMessage,
      vmixHost: formVmixHost,
      vmixPort: formVmixPort,
      vmixInput: formVmixInput,
      vmixLabel: formVmixLabel,
      vmixBtnAction: formVmixBtnAction,
      sacnUniverse: formSacnUniverse,
      sacnThreshold: formSacnThreshold,
      sacnLabel: formSacnLabel,
      sacnChRed: formSacnChRed,
      sacnChGreen: formSacnChGreen,
      sacnChYellow: formSacnChYellow,
      sacnChBlue: formSacnChBlue,
      sacnChPurple: formSacnChPurple,
      sacnChOrange: formSacnChOrange
    }));
    setSavedSuccess(true);
    setTimeout(() => setSavedSuccess(false), 2500);
  };

  const handleScanPeers = () => {
    setIsScanning(true);
    setDiscoveredPeers(null);
    setTimeout(() => {
      setIsScanning(false);
      setDiscoveredPeers([
        {
          name: 'M5AtomS3R-Presenter-01',
          role: 'presenter',
          ip: '192.168.1.120',
          port: 8910,
          group: 'Studio-1',
          mode: 'p2p'
        },
        {
          name: 'M5AtomS3R-TP-Console',
          role: 'tp',
          ip: '192.168.1.105',
          port: 8910,
          group: 'Studio-1',
          mode: 'p2p'
        },
        {
          name: 'Stage-Presenter-Cam2',
          role: 'presenter',
          ip: '192.168.1.144',
          port: 8910,
          group: 'Studio-2',
          mode: 'p2p'
        }
      ]);
    }, 700);
  };

  const handlePairPeer = (peer: DiscoveredPeer) => {
    setFormPeerIp(peer.ip);
    setFormPeerName(peer.name);
    setFormGroup(peer.group);
    setState(prev => ({
      ...prev,
      pairedTargetIP: peer.ip,
      pairedTargetName: peer.name,
      pairingGroup: peer.group
    }));
    setSavedSuccess(true);
    setTimeout(() => setSavedSuccess(false), 2000);
  };

  const handleScanConsoles = () => {
    setIsScanningConsoles(true);
    setDiscoveredConsoles(null);
    setSacnSelectNotice(null);
    setTimeout(() => {
      setIsScanningConsoles(false);
      setDiscoveredConsoles([
        {
          protocol: 'sACN',
          name: 'ETC Eos Apex / Ion Xe (E1.31)',
          ip: '192.168.1.50',
          port: 5568,
          artnetPortAddr: -1,
          universes: [
            { universe: 1, multicastIp: '239.255.0.1' },
            { universe: 2, multicastIp: '239.255.0.2' },
            { universe: 10, multicastIp: '239.255.0.10' }
          ]
        },
        {
          protocol: 'Art-Net',
          name: 'MA Lighting grandMA3 FOH',
          ip: '192.168.1.60',
          port: 6454,
          artnetPortAddr: 0,
          universes: [
            { universe: 1, multicastIp: '239.255.0.1' },
            { universe: 4, multicastIp: '239.255.0.4' }
          ]
        },
        {
          protocol: 'Art-Net',
          name: 'ChamSys MagicQ MQ80',
          ip: '192.168.1.72',
          port: 6454,
          artnetPortAddr: 2,
          universes: [
            { universe: 3, multicastIp: '239.255.0.3' }
          ]
        }
      ]);
    }, 750);
  };

  const handleSelectConsoleUniverse = (uni: number, multicastIp: string, consoleName: string) => {
    setFormSacnUniverse(uni);
    setState(prev => ({
      ...prev,
      sacnUniverse: uni
    }));
    setSacnSelectNotice(`Subscribed to Universe ${uni} (${multicastIp}) from ${consoleName} and saved to NVS!`);
    setTimeout(() => setSacnSelectNotice(null), 3500);
  };

  const handleScanWifi = () => {
    setIsScanningWifi(true);
    setDiscoveredWifiAps(null);
    setWifiScanNote(
      state.ethernetCableConnected && !state.wifiKeepOnWithPoE
        ? 'Temporarily waking Wi-Fi STA for scan (PoE Ethernet traffic stays uninterrupted)...'
        : 'Scanning 2.4 GHz wireless channels...'
    );
    setTimeout(() => {
      setIsScanningWifi(false);
      setWifiScanNote(
        state.ethernetCableConnected && !state.wifiKeepOnWithPoE
          ? 'Scan complete — Wi-Fi radio returned cleanly to WIFI_OFF (PoE Precedence).'
          : 'Scan complete — select an access point below to pre-fill SSID.'
      );
      setDiscoveredWifiAps([
        { ssid: 'Backstage-ShowNet', rssi: -52, channel: 6, secure: true },
        { ssid: 'ROH-Production-WiFi', rssi: -61, channel: 1, secure: true },
        { ssid: 'StageLeft-Control', rssi: -74, channel: 11, secure: true },
        { ssid: 'Venue-Guest-Open', rssi: -83, channel: 11, secure: false }
      ]);
    }, 800);
  };

  const handleSaveWifi = (e: React.FormEvent) => {
    e.preventDefault();
    setState(prev => ({
      ...prev,
      wifiSsid: formWifiSsid,
      wifiPass: formWifiPass,
      wifiKeepOnWithPoE: formWifiKeepOnWithPoE
    }));
    setSavedSuccess(true);
    setTimeout(() => setSavedSuccess(false), 2500);
  };

  const handleForgetWifi = () => {
    setFormWifiSsid('');
    setFormWifiPass('');
    setState(prev => ({
      ...prev,
      wifiSsid: '',
      wifiPass: ''
    }));
    setWifiScanNote('Stored Wi-Fi credentials cleared from NVS.');
  };

  const handleDiscoverMidiPeers = () => {
    setIsScanningMidi(true);
    setDiscoveredMidiPeers(null);
    setTimeout(() => {
      setIsScanningMidi(false);
      setDiscoveredMidiPeers([
        { name: 'HAPI MTC Out [MTC]', session: 'HAPI MTC Out', host: 'HAPI_756.local', ip: '192.168.1.48', port: 5004 },
        { name: 'QLab Main Cue [Mode]', session: 'QLab Main Cue', host: 'qlab-foh.local', ip: '192.168.1.40', port: 5004 },
        { name: 'Reaper MTC Sync [MTC]', session: 'Reaper MTC Sync', host: 'show-studio.local', ip: '192.168.1.55', port: 5006 }
      ]);
    }, 700);
  };

  const handleAssignMidiPeer = (target: 'mode' | 'mtc', ep: DiscoveredMidiEndpoint) => {
    const channelLabel = ep.session || ep.name;
    if (target === 'mode') {
      setFormRtpPeerHost(ep.ip);
      setFormRtpPeerPort(ep.port);
      setMidiInviteFeedback(`Sent AppleMIDI INVITE (IN) from Mode RX (${formRtpSessionName}) -> ${channelLabel} (${ep.ip}:${ep.port})`);
    } else {
      setFormMtcReader(true);
      setFormMtcPeerHost(ep.ip);
      setFormMtcPeerPort(ep.port);
      setState(prev => ({ ...prev, mtcReaderEnabled: true, mtcPeerHost: ep.ip, mtcPeerPort: ep.port }));
      setMidiInviteFeedback(`Enabled Global MTC & sent AppleMIDI INVITE (IN) from MTC RX (${formMtcSessionName}) -> ${channelLabel} (${ep.ip}:${ep.port})`);
    }
    setTimeout(() => setMidiInviteFeedback(null), 3500);
  };

  const handleSaveMidiConfig = (e: React.FormEvent) => {
    e.preventDefault();
    setState(prev => ({
      ...prev,
      rtpMidiPort: formRtpPort,
      rtpMidiSessionName: formRtpSessionName,
      rtpMidiMdnsEnabled: formRtpMdnsEnabled,
      rtpMidiPeerHost: formRtpPeerHost,
      rtpMidiPeerPort: formRtpPeerPort,
      mtcReaderEnabled: formMtcReader,
      mtcPort: formMtcPort,
      mtcSessionName: formMtcSessionName,
      mtcMdnsEnabled: formMtcMdnsEnabled,
      mtcPeerHost: formMtcPeerHost,
      mtcPeerPort: formMtcPeerPort
    }));
    setSavedSuccess(true);
    setTimeout(() => setSavedSuccess(false), 2500);
  };

  const currentIP = state.useDHCP 
    ? (state.networkMode === 'ETH' ? '192.168.1.185' : '192.168.1.92') 
    : state.staticIP;

  const currentPath = portalPage === 'dashboard' ? '' : portalPage;

  return (
    <div className="space-y-6">
      <div className="bg-neutral-900 border border-neutral-800 rounded-2xl overflow-hidden shadow-2xl">
        {/* Browser Top Chrome Header */}
        <div className="bg-neutral-950 p-3 border-b border-neutral-800 flex items-center justify-between">
          <div className="flex items-center gap-2">
            <div className="flex items-center gap-1.5 ml-1">
              <span className="w-3 h-3 rounded-full bg-red-500/80 inline-block" />
              <span className="w-3 h-3 rounded-full bg-amber-500/80 inline-block" />
              <span className="w-3 h-3 rounded-full bg-emerald-500/80 inline-block" />
            </div>
            <div className="ml-4 flex items-center gap-2 px-3 py-1 bg-neutral-900 rounded-lg border border-neutral-800 text-xs font-mono text-neutral-300 w-64 sm:w-96">
              <Globe className="w-3.5 h-3.5 text-neutral-500" />
              <span className="truncate">http://{currentIP}/{currentPath} (or AtomS3R-CueLX.local)</span>
            </div>
          </div>

          <div className="text-xs font-mono text-neutral-400 flex items-center gap-2">
            <span className="w-2 h-2 rounded-full bg-emerald-400 animate-pulse" />
            <span>Port 80 (AsyncWebServer)</span>
          </div>
        </div>

        {/* Embedded Portal Webpage Mockup */}
        <div className="p-6 max-w-2xl mx-auto space-y-6">
          {/* Portal Top Navigation Bar matching firmware .nav */}
          <div className="flex flex-wrap items-center justify-between gap-2 pb-3 border-b border-neutral-800">
            <div className="flex flex-wrap gap-2 text-xs font-semibold">
              <button
                type="button"
                onClick={() => setPortalPage('dashboard')}
                className={`px-3 py-1.5 rounded-lg transition-colors cursor-pointer ${
                  portalPage === 'dashboard'
                    ? 'bg-sky-600 text-white'
                    : 'bg-neutral-800 text-neutral-300 hover:bg-neutral-700'
                }`}
              >
                Dashboard (/)
              </button>
              <button
                type="button"
                onClick={() => setPortalPage('wifi')}
                className={`px-3 py-1.5 rounded-lg flex items-center gap-1.5 transition-colors cursor-pointer ${
                  portalPage === 'wifi'
                    ? 'bg-sky-600 text-white'
                    : 'bg-neutral-800 text-neutral-300 hover:bg-neutral-700'
                }`}
              >
                <Wifi className="w-3.5 h-3.5" />
                <span>Wi-Fi Config (/wifi)</span>
              </button>
              <button
                type="button"
                onClick={() => setPortalPage('rtpmidi')}
                className={`px-3 py-1.5 rounded-lg flex items-center gap-1.5 transition-colors cursor-pointer ${
                  portalPage === 'rtpmidi'
                    ? 'bg-sky-600 text-white'
                    : 'bg-neutral-800 text-neutral-300 hover:bg-neutral-700'
                }`}
              >
                <Music className="w-3.5 h-3.5" />
                <span>rtpMIDI &amp; MTC (/rtpmidi)</span>
              </button>
            </div>
            <span className="text-[11px] font-mono text-neutral-400">
              Non-Resetting Save
            </span>
          </div>

          {portalPage === 'wifi' && (
            <div className="space-y-6">
              <div className="bg-neutral-800/80 border border-neutral-700/60 rounded-xl p-5 shadow-md space-y-4">
                <div className="flex items-start justify-between">
                  <div>
                    <h2 className="text-base font-bold text-sky-400 flex items-center gap-2">
                      <Wifi className="w-4 h-4" />
                      <span>Wi-Fi Station &amp; Access Point Scanner (/wifi)</span>
                    </h2>
                    <p className="text-xs text-neutral-400 mt-0.5">
                      Scan 2.4 GHz networks on demand or pre-configure backup Wi-Fi STA credentials without dropping PoE Ethernet.
                    </p>
                  </div>
                  <span className={`px-2 py-0.5 rounded text-[10px] font-mono font-bold border ${
                    state.ethernetCableConnected && !formWifiKeepOnWithPoE
                      ? 'bg-amber-950 text-amber-300 border-amber-800'
                      : 'bg-emerald-950 text-emerald-300 border-emerald-800'
                  }`}>
                    {state.ethernetCableConnected && !formWifiKeepOnWithPoE ? 'WIFI_OFF (PoE Active)' : 'STA Ready'}
                  </span>
                </div>

                <div className="flex flex-wrap items-center justify-between gap-2 p-3 bg-neutral-900 rounded-lg border border-neutral-800 text-xs font-mono">
                  <div>
                    <span className="text-neutral-500">Saved SSID: </span>
                    <strong className="text-white">{formWifiSsid || '(None — Captive Portal Fallback)'}</strong>
                  </div>
                  <button
                    type="button"
                    onClick={handleScanWifi}
                    disabled={isScanningWifi}
                    className="px-3 py-1.5 bg-sky-600 hover:bg-sky-500 disabled:opacity-50 text-white rounded-lg text-xs font-semibold flex items-center gap-1.5 cursor-pointer"
                  >
                    <RefreshCw className={`w-3.5 h-3.5 ${isScanningWifi ? 'animate-spin' : ''}`} />
                    <span>{isScanningWifi ? 'Scanning 2.4GHz...' : 'Scan Wi-Fi Networks'}</span>
                  </button>
                </div>

                {wifiScanNote && (
                  <div className="p-2.5 bg-sky-950/40 border border-sky-700/50 rounded-lg text-xs text-sky-200">
                    {wifiScanNote}
                  </div>
                )}

                {discoveredWifiAps && (
                  <div className="space-y-1.5">
                    {discoveredWifiAps.map((ap, i) => (
                      <button
                        key={i}
                        type="button"
                        onClick={() => setFormWifiSsid(ap.ssid)}
                        className="w-full p-2.5 bg-neutral-900 hover:bg-neutral-850 border border-neutral-700/80 hover:border-sky-500/60 rounded-lg flex items-center justify-between text-left transition-colors cursor-pointer"
                      >
                        <div className="flex items-center gap-2 text-xs font-mono">
                          {ap.secure ? <Lock className="w-3.5 h-3.5 text-amber-400" /> : <Wifi className="w-3.5 h-3.5 text-emerald-400" />}
                          <span className="font-bold text-white">{ap.ssid}</span>
                        </div>
                        <span className="text-[11px] font-mono text-neutral-400">
                          Ch {ap.channel} | {ap.rssi} dBm
                        </span>
                      </button>
                    ))}
                  </div>
                )}

                <form onSubmit={handleSaveWifi} className="space-y-3 pt-2 border-t border-neutral-700/60">
                  <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">Wi-Fi SSID</label>
                      <input
                        type="text"
                        value={formWifiSsid}
                        onChange={(e) => setFormWifiSsid(e.target.value)}
                        placeholder="Backstage-ShowNet"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">WPA2/WPA3 Passphrase</label>
                      <input
                        type="password"
                        value={formWifiPass}
                        onChange={(e) => setFormWifiPass(e.target.value)}
                        placeholder="••••••••"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                  </div>

                  <label className="flex items-center gap-2 text-xs text-neutral-200 p-2.5 bg-neutral-900 rounded-lg border border-neutral-800 cursor-pointer">
                    <input
                      type="checkbox"
                      checked={formWifiKeepOnWithPoE}
                      onChange={(e) => setFormWifiKeepOnWithPoE(e.target.checked)}
                      className="rounded border-neutral-600"
                    />
                    <span>Keep Wi-Fi Connected alongside PoE Ethernet (increases enclosure warmth; default off for PoE thermal Eco mode)</span>
                  </label>

                  <div className="flex flex-wrap gap-2">
                    <button
                      type="submit"
                      className="flex-1 py-2 px-4 bg-blue-600 hover:bg-blue-500 text-white font-semibold rounded-lg text-xs flex items-center justify-center gap-1.5 cursor-pointer"
                    >
                      <Save className="w-3.5 h-3.5" />
                      <span>Save Wi-Fi Credentials</span>
                    </button>
                    <button
                      type="button"
                      onClick={handleForgetWifi}
                      className="py-2 px-3 bg-rose-950/80 hover:bg-rose-900 text-rose-200 border border-rose-700/60 font-semibold rounded-lg text-xs flex items-center gap-1.5 cursor-pointer"
                    >
                      <Trash2 className="w-3.5 h-3.5" />
                      <span>Forget Network</span>
                    </button>
                  </div>
                </form>

                {savedSuccess && (
                  <div className="p-2.5 bg-emerald-950 border border-emerald-600/50 rounded-lg flex items-center gap-2 text-xs font-mono text-emerald-300">
                    <CheckCircle2 className="w-4 h-4 text-emerald-400" />
                    <span>Wi-Fi settings saved &amp; applied without dropping PoE Ethernet!</span>
                  </div>
                )}
              </div>
            </div>
          )}

          {portalPage === 'rtpmidi' && (
            <div className="space-y-6">
              <div className="bg-neutral-800/80 border border-neutral-700/60 rounded-xl p-5 shadow-md space-y-4">
                <div className="flex items-start justify-between">
                  <div>
                    <h2 className="text-base font-bold text-fuchsia-400 flex items-center gap-2">
                      <Music className="w-4 h-4" />
                      <span>AppleMIDI / rtpMIDI &amp; Dedicated MTC Receiver (/rtpmidi)</span>
                    </h2>
                    <p className="text-xs text-neutral-400 mt-0.5">
                      Separate AppleMIDI receivers prevent port collisions when reading MTC globally while running Tally Arbiter, OSC, or MSC modes.
                    </p>
                  </div>
                  <button
                    type="button"
                    onClick={handleDiscoverMidiPeers}
                    disabled={isScanningMidi}
                    className="px-3 py-1.5 bg-fuchsia-700 hover:bg-fuchsia-600 disabled:opacity-50 text-white rounded-lg text-xs font-semibold flex items-center gap-1.5 cursor-pointer shrink-0"
                  >
                    <Search className={`w-3.5 h-3.5 ${isScanningMidi ? 'animate-spin' : ''}`} />
                    <span>{isScanningMidi ? 'Querying mDNS...' : 'Discover _apple-midi._udp'}</span>
                  </button>
                </div>

                {midiInviteFeedback && (
                  <div className="p-2.5 bg-fuchsia-950/60 border border-fuchsia-600/50 rounded-lg text-xs font-mono text-fuchsia-200 flex items-center gap-2">
                    <Send className="w-3.5 h-3.5 text-fuchsia-400" />
                    <span>{midiInviteFeedback}</span>
                  </div>
                )}

                {discoveredMidiPeers && (
                  <div className="space-y-2 p-3 bg-neutral-900 rounded-lg border border-neutral-700/70">
                    <div className="text-[11px] font-mono text-neutral-400">Discovered rtpMIDI Channels / Sessions (_apple-midi._udp):</div>
                    {discoveredMidiPeers.map((ep, idx) => (
                      <div key={idx} className="p-2.5 bg-neutral-950 border border-neutral-800 rounded-lg flex flex-wrap items-center justify-between gap-2 text-xs font-mono">
                        <div>
                          <div className="font-bold text-white">{ep.session || ep.name}</div>
                          <div className="text-[11px] text-neutral-400">Host: {ep.host} • {ep.ip}:{ep.port}</div>
                        </div>
                        <div className="flex gap-1.5">
                          <button
                            type="button"
                            onClick={() => handleAssignMidiPeer('mode', ep)}
                            className="px-2.5 py-1 bg-sky-700 hover:bg-sky-600 text-white rounded text-[11px] font-semibold cursor-pointer"
                          >
                            Invite Mode RX
                          </button>
                          <button
                            type="button"
                            onClick={() => handleAssignMidiPeer('mtc', ep)}
                            className="px-2.5 py-1 bg-amber-700 hover:bg-amber-600 text-white rounded text-[11px] font-semibold cursor-pointer"
                          >
                            Invite MTC RX
                          </button>
                        </div>
                      </div>
                    ))}
                  </div>
                )}

                <form onSubmit={handleSaveMidiConfig} className="space-y-4">
                  <div className="p-4 bg-neutral-900/90 rounded-xl border border-neutral-700/80 space-y-3">
                    <h3 className="text-xs font-bold text-sky-300 uppercase tracking-wider">
                      1. Tally / MSC Mode AppleMIDI Receiver
                    </h3>
                    <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                      <div>
                        <label className="block text-[11px] font-medium text-neutral-400 mb-1">Bonjour Session Name</label>
                        <input
                          type="text"
                          value={formRtpSessionName}
                          onChange={(e) => setFormRtpSessionName(e.target.value)}
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                        />
                      </div>
                      <div>
                        <label className="block text-[11px] font-medium text-neutral-400 mb-1">Control / Data UDP Port (Default 5004)</label>
                        <input
                          type="number"
                          value={formRtpPort}
                          onChange={(e) => setFormRtpPort(parseInt(e.target.value) || 5004)}
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                        />
                      </div>
                      <div>
                        <label className="block text-[11px] font-medium text-neutral-400 mb-1">Peer Host / IP (Optional Invite)</label>
                        <input
                          type="text"
                          value={formRtpPeerHost}
                          onChange={(e) => setFormRtpPeerHost(e.target.value)}
                          placeholder="e.g. 192.168.1.40"
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                        />
                      </div>
                      <div>
                        <label className="block text-[11px] font-medium text-neutral-400 mb-1">Peer Control Port</label>
                        <input
                          type="number"
                          value={formRtpPeerPort}
                          onChange={(e) => setFormRtpPeerPort(parseInt(e.target.value) || 5004)}
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                        />
                      </div>
                    </div>
                    <label className="flex items-center gap-2 text-xs text-neutral-300 cursor-pointer">
                      <input
                        type="checkbox"
                        checked={formRtpMdnsEnabled}
                        onChange={(e) => setFormRtpMdnsEnabled(e.target.checked)}
                      />
                      <span>Advertise Mode Receiver via Bonjour / mDNS (<code>_apple-midi._udp</code>)</span>
                    </label>
                  </div>

                  <div className="p-4 bg-neutral-900/90 rounded-xl border border-amber-700/40 space-y-3">
                    <div className="flex flex-wrap items-center justify-between gap-2">
                      <div className="flex items-center gap-2 flex-wrap">
                        <h3 className="text-xs font-bold text-amber-300 uppercase tracking-wider">
                          2. Separate Global MTC Timecode AppleMIDI Receiver
                        </h3>
                        <span className={`px-2 py-0.5 rounded-full text-[10px] font-mono font-bold ${
                          state.mtcPeerHost
                            ? 'bg-emerald-600 text-white'
                            : 'bg-neutral-700 text-neutral-300'
                        }`}>
                          {state.mtcPeerHost ? `Ctrl+Data Locked: ${state.mtcPeerHost}` : 'Independent Port'}
                        </span>
                      </div>
                      <label className="flex items-center gap-1.5 text-xs text-amber-200 cursor-pointer">
                        <input
                          type="checkbox"
                          checked={formMtcReader}
                          onChange={(e) => setFormMtcReader(e.target.checked)}
                        />
                        <span>Enable Global MTC</span>
                      </label>
                    </div>
                    <div className="text-[11px] font-mono text-neutral-300 bg-neutral-950/80 border border-neutral-800 rounded-lg px-3 py-1.5 flex flex-wrap items-center justify-between gap-2">
                      <span>Live MTC: <strong className="text-amber-300">{state.mtcTimecode || '--:--:--:--'}</strong></span>
                      <span className="text-neutral-400">RX Pkts: {state.mtcReaderEnabled ? 128 : 0} (QF:{state.mtcReaderEnabled ? 126 : 0} SysEx:{state.mtcReaderEnabled ? 2 : 0})</span>
                    </div>
                    <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                      <div>
                        <label className="block text-[11px] font-medium text-neutral-400 mb-1">MTC Session Name</label>
                        <input
                          type="text"
                          value={formMtcSessionName}
                          onChange={(e) => setFormMtcSessionName(e.target.value)}
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                        />
                      </div>
                      <div>
                        <label className="block text-[11px] font-medium text-neutral-400 mb-1">MTC Control UDP Port (Default 5006)</label>
                        <input
                          type="number"
                          value={formMtcPort}
                          onChange={(e) => setFormMtcPort(parseInt(e.target.value) || 5006)}
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                        />
                      </div>
                      <div>
                        <label className="block text-[11px] font-medium text-neutral-400 mb-1">MTC Peer Host / IP (Optional Invite)</label>
                        <input
                          type="text"
                          value={formMtcPeerHost}
                          onChange={(e) => setFormMtcPeerHost(e.target.value)}
                          placeholder="e.g. 192.168.1.42"
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                        />
                      </div>
                      <div>
                        <label className="block text-[11px] font-medium text-neutral-400 mb-1">MTC Peer Control Port</label>
                        <input
                          type="number"
                          value={formMtcPeerPort}
                          onChange={(e) => setFormMtcPeerPort(parseInt(e.target.value) || 5004)}
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                        />
                      </div>
                    </div>
                    <label className="flex items-center gap-2 text-xs text-neutral-300 cursor-pointer">
                      <input
                        type="checkbox"
                        checked={formMtcMdnsEnabled}
                        onChange={(e) => setFormMtcMdnsEnabled(e.target.checked)}
                      />
                      <span>Advertise Separate MTC Session via Bonjour / mDNS (<code>_apple-midi._udp</code>)</span>
                    </label>
                  </div>

                  <button
                    type="submit"
                    className="w-full py-2.5 px-4 bg-fuchsia-600 hover:bg-fuchsia-500 text-white font-semibold rounded-lg text-sm flex items-center justify-center gap-2 cursor-pointer"
                  >
                    <Save className="w-4 h-4" />
                    <span>Save rtpMIDI &amp; MTC Receivers</span>
                  </button>

                  {savedSuccess && (
                    <div className="p-2.5 bg-emerald-950 border border-emerald-600/50 rounded-lg flex items-center gap-2 text-xs font-mono text-emerald-300">
                      <CheckCircle2 className="w-4 h-4 text-emerald-400" />
                      <span>AppleMIDI receivers &amp; mDNS sessions updated cleanly!</span>
                    </div>
                  )}
                </form>
              </div>
            </div>
          )}

          {portalPage === 'dashboard' && (
          <>
          {/* Status Card */}
          <div className="bg-neutral-800/80 border border-neutral-700/60 rounded-xl p-5 shadow-md">
            <div className="flex items-start justify-between">
              <div>
                <h1 className="text-lg font-bold text-sky-400">M5AtomS3R PoE Universal Cue &amp; Tally</h1>
                <p className="text-xs text-neutral-400">TSL 3.1 UDP, ETC CueSystem, NMOS IS-07, rtpMIDI, OSC &amp; P2P Controller</p>
              </div>
              <span className="px-2.5 py-1 rounded-full text-xs font-mono font-bold bg-blue-950 text-blue-300 border border-blue-800">
                Firmware v2.5-Universal
              </span>
            </div>

            <div className="mt-4 grid grid-cols-1 sm:grid-cols-3 gap-3 text-xs font-mono">
              <div className="p-2.5 bg-neutral-900 rounded-lg border border-neutral-800">
                <span className="text-neutral-500 block text-[10px]">CURRENT MODE:</span>
                <span className="text-amber-400 font-bold text-sm block">{state.operatingMode}</span>
                <span className="text-neutral-400 text-[10px] block">
                  {state.operatingMode === 'ETC_CueSystem' && 'Stage Outstation'}
                  {state.operatingMode === 'NMOS_IS07' && 'SMPTE ST 2110 Tally'}
                  {state.operatingMode === 'RTP_MIDI' && 'AppleMIDI 6-Color'}
                  {state.operatingMode === 'OSC' && 'OSC UDP + Ticker'}
                  {state.operatingMode === 'Presenter' && 'Preview Return (0x31)'}
                  {state.operatingMode === 'TP' && 'Program Return (0x32)'}
                  {state.operatingMode === 'Presenter_P2P' && 'P2P Preview Return'}
                  {state.operatingMode === 'TP_P2P' && 'P2P Program Return'}
                  {state.operatingMode === 'vMix' && 'vMix TCP Tally (8099)'}
                  {state.operatingMode === 'SACN' && 'sACN DMX (UDP 5568)'}
                </span>
              </div>

              <div className="p-2.5 bg-neutral-900 rounded-lg border border-neutral-800">
                <span className="text-neutral-500 block text-[10px]">NETWORK ADDRESSING:</span>
                <span className="text-white font-bold text-sm block">
                  {state.useDHCP ? 'DHCP (Auto)' : 'Static IP (Manual)'}
                </span>
                <span className="text-neutral-400 text-[10px] block truncate">IP: {currentIP}</span>
              </div>

              <div className="p-2.5 bg-neutral-900 rounded-lg border border-neutral-800">
                <span className="text-neutral-500 block text-[10px]">INTERFACE &amp; SENSORS:</span>
                <span className="text-emerald-400 font-bold text-sm flex items-center gap-1.5">
                  <Network className="w-3.5 h-3.5" />
                  {state.networkMode === 'ETH' ? 'PoE Ethernet' : 'Wi-Fi (STA)'}
                </span>
                <span className="text-neutral-400 text-[10px] block">6-Axis IMU: {state.imuRotation}°</span>
              </div>
            </div>

            <div className="mt-3 flex flex-wrap items-center justify-between text-xs text-neutral-400 pt-2 border-t border-neutral-700/50 gap-2">
              <span>PoE Thermal: <strong className={formCpuFreq === 80 ? 'text-emerald-400' : formCpuFreq === 160 ? 'text-amber-400' : 'text-red-400'}>{formCpuFreq} MHz ({formCpuFreq === 80 ? 'Eco ~35°C' : formCpuFreq === 160 ? 'Balanced ~45°C' : 'Max ~58°C'})</strong></span>
              <span>Radios: <strong className="text-cyan-400">{state.wifiDisabledForEth && !state.wifiKeepOnWithPoE ? 'OFF (PoE Precedence)' : state.wifiKeepOnWithPoE && state.ethernetCableConnected ? 'Dual-Active STA' : 'Active'}</strong></span>
              <span>Screen: <strong className="text-neutral-200">{state.isScreenDimmed ? 'Auto-Dimmed (10%)' : 'Active'}</strong></span>
            </div>

            {(state.operatingMode === 'TP' || state.operatingMode === 'Presenter') && (
              <div className="mt-2 pt-2 border-t border-neutral-700/50 flex items-center justify-between gap-2 text-xs">
                <span className="text-neutral-400 truncate">
                  Last TA Chat: <strong className="text-white">{state.taChatMessage || '(None)'}</strong>
                </span>
                <button
                  type="button"
                  onClick={() => setState(prev => ({ ...prev, taChatMessage: '' }))}
                  className="text-red-400 hover:text-red-300 font-mono text-[11px] cursor-pointer shrink-0"
                >
                  Clear
                </button>
              </div>
            )}
          </div>

          {/* Configuration Form */}
          <div className="bg-neutral-800/80 border border-neutral-700/60 rounded-xl p-5 shadow-md">
            <h2 className="text-sm font-bold text-white uppercase tracking-wider mb-4 flex items-center gap-2">
              <Sliders className="w-4 h-4 text-sky-400" />
              <span>Operating Mode &amp; Protocol Parameters</span>
            </h2>

            <form onSubmit={handleSubmit} className="space-y-4">
              {/* Device Mode Select */}
              <div>
                <label className="block text-xs font-semibold text-neutral-300 uppercase tracking-wider mb-1">
                  Device Operating Mode
                </label>
                <select
                  value={formMode}
                  onChange={(e) => setFormMode(e.target.value as any)}
                  className="w-full bg-neutral-900 border border-neutral-700 rounded-lg px-3 py-2 text-sm font-mono text-white focus:outline-none focus:border-sky-500 cursor-pointer"
                >
                  <option value="TP">TP (Technical Producer with Tally Arbiter)</option>
                  <option value="Presenter">Presenter (with Tally Arbiter)</option>
                  <option value="TP_P2P">TP no Tally Arbiter (P2P Master)</option>
                  <option value="Presenter_P2P">Presenter no Tally Arbiter (P2P Slave)</option>
                  <option value="TSL_31">TSL 3.1 Listener (UDP/TCP with centered name)</option>
                  <option value="TSL_50">TSL 5.0 Listener (UDP/TCP with centered name)</option>
                  <option value="OSC_CueLight">OSC Cue Light (RSMCK iOS Protocol - Port 53000)</option>
                  <option value="Promptside">Promptside (Theatrical Cue Light - UDP 8000)</option>
                  <option value="MSC_RTP_MIDI">MIDI Show Control (MSC over rtpMIDI - UDP 5004)</option>
                  <option value="ETC_CueSystem">ETC CueSystem (Stage Cue Light Outstation)</option>
                  <option value="NMOS_IS07">NMOS IS-07 Event &amp; Tally (SMPTE ST 2110)</option>
                  <option value="RTP_MIDI">rtpMIDI / AppleMIDI Outstation (6 Colors with Priority)</option>
                  <option value="OSC">OSC (Open Sound Control with Scrolling Text Ticker)</option>
                  <option value="vMix">vMix Tally (TCP API Port 8099)</option>
                  <option value="SACN">sACN (E1.31 DMX Receiver - UDP 5568)</option>
                </select>
                <p className="text-[11px] text-neutral-400 mt-1">
                  {formMode === 'Presenter' && 'Button click transmits Green TSL Preview cue (0x31) back to Tally Arbiter.'}
                  {formMode === 'TP' && 'Button click transmits Red TSL Program tally (0x32) back to Tally Arbiter.'}
                  {formMode === 'TP_P2P' && 'Direct P2P Master: Toggles Program to paired Presenter; 250ms heartbeat with disconnect alarm.'}
                  {formMode === 'Presenter_P2P' && 'Direct P2P Slave: Displays TP Program/Preview tally; 250ms heartbeat with disconnect alarm.'}
                  {formMode === 'TSL_31' && 'Standard TSL 3.1 UMD listener via UDP/TCP. Displays tally and centers name prominently on 128x128 LCD.'}
                  {formMode === 'TSL_50' && 'TSL 5.0 binary protocol via UDP/TCP. Filters by Screen & Index, displaying centered camera name.'}
                  {formMode === 'OSC_CueLight' && 'RSMCK OSC Cue Light for iOS on UDP 53000. Supports /standby_ack, /standby, /go, /off & /banner.'}
                  {formMode === 'Promptside' && 'Promptside theatrical cue system on UDP 8000: Flashing Red Standby, Screen ACK to Solid Red, Green GO, cue notes.'}
                  {formMode === 'MSC_RTP_MIDI' && 'RP-002 MIDI Show Control over AppleMIDI: GO (green), STOP (red), STANDBY+ (flash red), displays cue numbers.'}
                  {formMode === 'ETC_CueSystem' && 'Stage cue light outstation: Standby flashes Red; button press confirms ACK (solid Red); Go displays Green.'}
                  {formMode === 'NMOS_IS07' && 'AMWA NMOS IS-07: Emits state events for Program, Preview and Aux endpoints over ST 2110.'}
                  {formMode === 'RTP_MIDI' && 'AppleMIDI / rtpMIDI on UDP 5004. Priority: Red > Flashing Red > Green > Yellow > Blue > White.'}
                  {formMode === 'OSC' && 'Open Sound Control on UDP 8000. Supports 6 tally colors plus custom scrolling text ticker.'}
                  {formMode === 'vMix' && 'Connects via TCP to vMix on port 8099 (SUBSCRIBE TALLY). Shows Red (Program 1) and Green (Preview 2) for the selected Input.'}
                  {formMode === 'SACN' && 'ANSI E1.31 sACN DMX-over-IP receiver (UDP 5568, multicast 239.255.Hi.Lo). Priority: Red > Green > Yellow > Blue > Purple > Orange.'}
                </p>
              </div>

              {/* Network IP Configuration Section */}
              <div className="p-4 bg-neutral-900/90 rounded-xl border border-neutral-700/80 space-y-3">
                <div className="flex items-center justify-between">
                  <h3 className="text-xs font-bold text-neutral-200 uppercase tracking-wider flex items-center gap-1.5">
                    <Network className="w-3.5 h-3.5 text-emerald-400" />
                    <span>Network IP Configuration</span>
                  </h3>
                  <span className="text-[11px] font-mono text-neutral-400">
                    {formDHCP ? 'Dynamic DHCP' : 'Manual Static'}
                  </span>
                </div>

                <div>
                  <label className="block text-xs font-medium text-neutral-400 mb-1">
                    IP Assignment Mode
                  </label>
                  <select
                    value={formDHCP ? '1' : '0'}
                    onChange={(e) => setFormDHCP(e.target.value === '1')}
                    className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-2 text-xs font-mono text-white focus:outline-none focus:border-sky-500 cursor-pointer"
                  >
                    <option value="1">DHCP (Automatic Router Assignment)</option>
                    <option value="0">Static IP (Manual Fixed Studio Address)</option>
                  </select>
                </div>

                {!formDHCP && (
                  <div className="space-y-3 pt-2 border-t border-neutral-800">
                    <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                      <div>
                        <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                          Static IP Address
                        </label>
                        <input
                          type="text"
                          value={formStaticIP}
                          onChange={(e) => setFormStaticIP(e.target.value)}
                          placeholder="192.168.1.150"
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                        />
                      </div>
                      <div>
                        <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                          Subnet Mask
                        </label>
                        <input
                          type="text"
                          value={formStaticMask}
                          onChange={(e) => setFormStaticMask(e.target.value)}
                          placeholder="255.255.255.0"
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                        />
                      </div>
                    </div>

                    <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                      <div>
                        <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                          Default Gateway
                        </label>
                        <input
                          type="text"
                          value={formStaticGW}
                          onChange={(e) => setFormStaticGW(e.target.value)}
                          placeholder="192.168.1.1"
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                        />
                      </div>
                      <div>
                        <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                          Primary DNS Server
                        </label>
                        <input
                          type="text"
                          value={formStaticDNS}
                          onChange={(e) => setFormStaticDNS(e.target.value)}
                          placeholder="8.8.8.8"
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                        />
                      </div>
                    </div>
                  </div>
                )}
              </div>

              {/* Timezone & Clock Configuration Section (Item 1) */}
              <div className="p-4 bg-neutral-900/90 rounded-xl border border-neutral-700/80 space-y-3">
                <div className="flex items-center justify-between">
                  <h3 className="text-xs font-bold text-neutral-200 uppercase tracking-wider flex items-center gap-1.5">
                    <Globe className="w-3.5 h-3.5 text-blue-400" />
                    <span>Timezone &amp; SNTP Clock Configuration</span>
                  </h3>
                  <span className="text-[11px] font-mono text-neutral-400">
                    Auto-DST Rules
                  </span>
                </div>

                <div>
                  <label className="block text-xs font-medium text-neutral-400 mb-1">
                    System Timezone
                  </label>
                  <select
                    value={formTimezone}
                    onChange={(e) => setFormTimezone(e.target.value)}
                    className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-2 text-xs font-mono text-white focus:outline-none focus:border-sky-500 cursor-pointer"
                  >
                    <option value="Europe/London">Europe/London (GMT/BST - UK Royal Opera House)</option>
                    <option value="UTC">UTC (Coordinated Universal Time)</option>
                    <option value="America/New_York">America/New_York (US Eastern Time)</option>
                    <option value="America/Chicago">America/Chicago (US Central Time)</option>
                    <option value="America/Denver">America/Denver (US Mountain Time)</option>
                    <option value="America/Los_Angeles">America/Los_Angeles (US Pacific Time)</option>
                    <option value="Europe/Paris">Europe/Paris (CET/CEST - Paris, Berlin, Rome)</option>
                    <option value="Asia/Tokyo">Asia/Tokyo (JST - Japan)</option>
                    <option value="Australia/Sydney">Australia/Sydney (AEST/AEDT)</option>
                    <option value="Custom">Custom POSIX TZ String</option>
                  </select>
                </div>

                {formTimezone === 'Custom' && (
                  <div className="pt-2 border-t border-neutral-800">
                    <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                      POSIX TZ Rule String
                    </label>
                    <input
                      type="text"
                      value={formCustomTZPosix}
                      onChange={(e) => setFormCustomTZPosix(e.target.value)}
                      placeholder="GMT0BST,M3.5.0/1,M10.5.0"
                      className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                    />
                  </div>
                )}
              </div>

              {/* Global Hardware Extensions (Items 4 & 9) */}
              <div className="p-4 bg-neutral-900/90 rounded-xl border border-neutral-700/80 space-y-3">
                <div className="flex items-center justify-between">
                  <h3 className="text-xs font-bold text-neutral-200 uppercase tracking-wider flex items-center gap-1.5">
                    <Radio className="w-3.5 h-3.5 text-purple-400" />
                    <span>Global Hardware &amp; Diagnostic Options</span>
                  </h3>
                  <span className="text-[11px] font-mono text-neutral-400">
                    Add-ons &amp; Readers
                  </span>
                </div>

                <div className="space-y-3">
                  <div className="flex items-start gap-3 p-2.5 bg-neutral-950 rounded-lg border border-neutral-800">
                    <input
                      type="checkbox"
                      id="mtcReader"
                      checked={formMtcReader}
                      onChange={(e) => setFormMtcReader(e.target.checked)}
                      className="mt-0.5 rounded border-neutral-700 text-amber-500 focus:ring-amber-500"
                    />
                    <label htmlFor="mtcReader" className="text-xs font-medium text-neutral-200 cursor-pointer">
                      <div>MTC (MIDI Time Code) Reader over rtpMIDI</div>
                      <div className="text-[11px] text-neutral-400 font-normal">
                        Replaces the default SNTP clock display on Screen 0 with incoming SMPTE timecode (<code>HH:MM:SS:FF</code>) parsed from rtpMIDI quarter-frames (<code>0xF1</code>) and full-frame SysEx.
                      </div>
                    </label>
                  </div>

                  <div className="flex items-start gap-3 p-2.5 bg-neutral-950 rounded-lg border border-neutral-800">
                    <input
                      type="checkbox"
                      id="envSensor"
                      checked={formEnvSensor}
                      onChange={(e) => setFormEnvSensor(e.target.checked)}
                      className="mt-0.5 rounded border-neutral-700 text-emerald-500 focus:ring-emerald-500"
                    />
                    <label htmlFor="envSensor" className="text-xs font-medium text-neutral-200 cursor-pointer">
                      <div>Enable M5Stack AtomENV Grove Sensor (SHT30 + BMP280)</div>
                      <div className="text-[11px] text-neutral-400 font-normal">
                        Monitors rack/stage ambient Temperature, Relative Humidity, and Barometric Pressure on Grove I2C (SDA: GPIO 2, SCL: GPIO 1). Exposes live REST API at <code>GET /api/env</code>.
                      </div>
                    </label>
                  </div>
                </div>
              </div>

              {/* Power & Thermal Management Section (Item 10) */}
              <div className="p-4 bg-neutral-900/90 rounded-xl border border-neutral-700/80 space-y-3">
                <div className="flex items-center justify-between">
                  <h3 className="text-xs font-bold text-cyan-400 uppercase tracking-wider flex items-center gap-1.5">
                    <Zap className="w-3.5 h-3.5" />
                    <span>Power &amp; Thermal Management (PoE Optimization)</span>
                  </h3>
                  <span className={`text-[10.5px] font-mono px-2 py-0.5 rounded border font-bold ${
                    formCpuFreq === 80 ? 'bg-emerald-950 text-emerald-300 border-emerald-800' : 'bg-amber-950 text-amber-300 border-amber-800'
                  }`}>
                    {formCpuFreq === 80 ? 'Eco Mode (~35°C)' : formCpuFreq === 160 ? 'Balanced (~45°C)' : 'Max Clock (~58°C)'}
                  </span>
                </div>

                <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                  <div>
                    <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                      CPU Frequency Clock
                    </label>
                    <select
                      value={formCpuFreq}
                      onChange={(e) => setFormCpuFreq(parseInt(e.target.value) as 80 | 160 | 240)}
                      className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-cyan-500 cursor-pointer"
                    >
                      <option value={80}>80 MHz (Eco - 35°C, Coolest &amp; Recommended for PoE)</option>
                      <option value={160}>160 MHz (Balanced - ~45°C)</option>
                      <option value={240}>240 MHz (Max Performance - ~58°C Hot)</option>
                    </select>
                  </div>

                  <div>
                    <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                      Display Auto-Dimming Timeout
                    </label>
                    <select
                      value={formDimTimeout}
                      onChange={(e) => setFormDimTimeout(parseInt(e.target.value))}
                      className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-cyan-500 cursor-pointer"
                    >
                      <option value={0}>Disabled (Never Dim - Always set brightness)</option>
                      <option value={30}>After 30s Inactive (Dim to 10%)</option>
                      <option value={60}>After 60s Inactive (Recommended)</option>
                      <option value={180}>After 3 Minutes Inactive</option>
                    </select>
                  </div>
                </div>

                <div className="p-2.5 bg-neutral-950 rounded-lg border border-neutral-800/80 text-[11px] text-neutral-400 leading-relaxed">
                  <strong className="text-cyan-300">PoE Thermal Safety Notice: </strong>
                  The AtomPoE base steps down 48V PoE to 5V inside a compact 24×24×13mm sealed shell. 
                  Setting the CPU to <strong>80 MHz</strong> reduces core dynamic power by ~60% while maintaining the APB bus at 80 MHz, preserving 100% full W5500 SPI line-rate speed and &lt;1ms tally latency. 
                  Wi-Fi and Bluetooth radios are shut down when Ethernet is linked to eliminate redundant RF heating.
                </div>
              </div>

              {/* MODE AWARE SECTION: Tally Arbiter */}
              {(formMode === 'TP' || formMode === 'Presenter') && (
                <div className="p-4 bg-neutral-900/90 rounded-xl border border-neutral-700/80 space-y-3">
                  <h3 className="text-xs font-bold text-blue-400 uppercase tracking-wider flex items-center gap-1.5">
                    <Server className="w-3.5 h-3.5" />
                    <span>Tally Arbiter Server Settings</span>
                  </h3>
                  <div className="grid grid-cols-1 sm:grid-cols-3 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Tally Arbiter Host / IP
                      </label>
                      <input
                        type="text"
                        value={formHost}
                        onChange={(e) => setFormHost(e.target.value)}
                        placeholder="192.168.1.105"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Socket.IO Port
                      </label>
                      <input
                        type="text"
                        value={formPort}
                        onChange={(e) => setFormPort(e.target.value)}
                        placeholder="4455"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        TSL Return Port (Default: 8910)
                      </label>
                      <input
                        type="text"
                        value={formTslPort}
                        onChange={(e) => setFormTslPort(e.target.value)}
                        placeholder="8910"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                      />
                    </div>
                  </div>
                  <div>
                    <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                      Listener Device Name
                    </label>
                    <input
                      type="text"
                      value={formDeviceName}
                      onChange={(e) => setFormDeviceName(e.target.value)}
                      placeholder="AtomS3R-Tally-A4"
                      className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                    />
                  </div>
                </div>
              )}

              {/* MODE AWARE SECTION: Standalone P2P */}
              {(formMode === 'TP_P2P' || formMode === 'Presenter_P2P') && (
                <div className="p-4 bg-neutral-900/90 rounded-xl border border-neutral-700/80 space-y-3">
                  <h3 className="text-xs font-bold text-purple-400 uppercase tracking-wider flex items-center gap-1.5">
                    <Link2 className="w-3.5 h-3.5" />
                    <span>Standalone P2P Settings (No Tally Arbiter)</span>
                  </h3>
                  <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Pairing Group (Multi-Pair Studio Isolation)
                      </label>
                      <input
                        type="text"
                        value={formGroup}
                        onChange={(e) => setFormGroup(e.target.value)}
                        placeholder="Studio-1"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        TSL 3.1 UDP Port
                      </label>
                      <input
                        type="text"
                        value={formTslPort}
                        onChange={(e) => setFormTslPort(e.target.value)}
                        placeholder="8910"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                      />
                    </div>
                  </div>
                  <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Paired Peer IP
                      </label>
                      <input
                        type="text"
                        value={formPeerIp}
                        onChange={(e) => setFormPeerIp(e.target.value)}
                        placeholder="192.168.1.120"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Paired Peer Name
                      </label>
                      <input
                        type="text"
                        value={formPeerName}
                        onChange={(e) => setFormPeerName(e.target.value)}
                        placeholder="Presenter-Cam1"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                      />
                    </div>
                  </div>
                </div>
              )}

              {/* MODE AWARE SECTION: ETC CueSystem */}
              {formMode === 'ETC_CueSystem' && (
                <div className="p-4 bg-neutral-900/90 rounded-xl border border-red-900/50 space-y-3">
                  <h3 className="text-xs font-bold text-red-400 uppercase tracking-wider flex items-center gap-1.5">
                    <Theater className="w-3.5 h-3.5" />
                    <span>ETC CueSystem Configuration</span>
                  </h3>
                  <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        CueSystem Hub Host / IP
                      </label>
                      <input
                        type="text"
                        value={formCueHost}
                        onChange={(e) => setFormCueHost(e.target.value)}
                        placeholder="192.168.1.50"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        CueSystem UDP Port
                      </label>
                      <input
                        type="number"
                        value={formCuePort}
                        onChange={(e) => setFormCuePort(parseInt(e.target.value) || 4000)}
                        placeholder="4000"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                      />
                    </div>
                  </div>
                  <div>
                    <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                      Cue Channel Number (1 - 32)
                    </label>
                    <input
                      type="number"
                      min={1}
                      max={32}
                      value={formCueChannel}
                      onChange={(e) => setFormCueChannel(parseInt(e.target.value) || 1)}
                      className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                    />
                  </div>
                </div>
              )}

              {/* MODE AWARE SECTION: NMOS IS-07 */}
              {formMode === 'NMOS_IS07' && (
                <div className="p-4 bg-neutral-900/90 rounded-xl border border-cyan-900/50 space-y-3">
                  <div className="flex items-center justify-between">
                    <h3 className="text-xs font-bold text-cyan-400 uppercase tracking-wider flex items-center gap-1.5">
                      <Tv className="w-3.5 h-3.5" />
                      <span>AMWA NMOS IS-07 Event &amp; Tally Endpoints</span>
                    </h3>
                    <span className="text-[10px] font-mono text-neutral-400">
                      {formNmosAutoDisc ? 'DNS-SD Discovery' : 'Manual Registry Host'}
                    </span>
                  </div>

                  <div>
                    <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                      NMOS Registration Discovery Mode (Item 1)
                    </label>
                    <select
                      value={formNmosAutoDisc ? '1' : '0'}
                      onChange={(e) => setFormNmosAutoDisc(e.target.value === '1')}
                      className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500 cursor-pointer"
                    >
                      <option value="1">Automatic Discovery via DNS-SD (_nmos-registration._tcp)</option>
                      <option value="0">Manual IP &amp; Port Configuration</option>
                    </select>
                  </div>

                  {!formNmosAutoDisc && (
                    <div className="grid grid-cols-1 sm:grid-cols-2 gap-3 pt-1 border-t border-neutral-800">
                      <div>
                        <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                          NMOS Registration Server Host / IP
                        </label>
                        <input
                          type="text"
                          value={formNmosHost}
                          onChange={(e) => setFormNmosHost(e.target.value)}
                          placeholder="192.168.1.200"
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                        />
                      </div>
                      <div>
                        <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                          IS-04 Registry Port
                        </label>
                        <input
                          type="number"
                          value={formNmosPort}
                          onChange={(e) => setFormNmosPort(parseInt(e.target.value) || 8235)}
                          placeholder="8235"
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                        />
                      </div>
                    </div>
                  )}

                  <div>
                    <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                      Source / Device UUID
                    </label>
                    <input
                      type="text"
                      value={formNmosSource}
                      onChange={(e) => setFormNmosSource(e.target.value)}
                      placeholder="urn:uuid:7c9e6679-7425-4094-8f92-d6c1b35b62b1"
                      className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white focus:outline-none focus:border-sky-500"
                    />
                  </div>
                  <div className="grid grid-cols-1 sm:grid-cols-3 gap-3 pt-2 border-t border-neutral-800">
                    <div>
                      <label className="block text-[10px] font-medium text-red-400 mb-1">
                        Program Topic (Red)
                      </label>
                      <input
                        type="text"
                        value={formNmosProgramTopic}
                        onChange={(e) => setFormNmosProgramTopic(e.target.value)}
                        placeholder="tally/program"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded px-2.5 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[10px] font-medium text-emerald-400 mb-1">
                        Preview Topic (Green)
                      </label>
                      <input
                        type="text"
                        value={formNmosPreviewTopic}
                        onChange={(e) => setFormNmosPreviewTopic(e.target.value)}
                        placeholder="tally/preview"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded px-2.5 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[10px] font-medium text-amber-400 mb-1">
                        Aux Topic (Amber)
                      </label>
                      <input
                        type="text"
                        value={formNmosAuxTopic}
                        onChange={(e) => setFormNmosAuxTopic(e.target.value)}
                        placeholder="tally/aux"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded px-2.5 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                  </div>
                </div>
              )}

              {/* MODE AWARE SECTION: TSL 3.1 Listener (Item 2) */}
              {formMode === 'TSL_31' && (
                <div className="p-4 bg-neutral-900/90 rounded-xl border border-blue-900/50 space-y-3">
                  <h3 className="text-xs font-bold text-blue-400 uppercase tracking-wider flex items-center gap-1.5">
                    <Radio className="w-3.5 h-3.5" />
                    <span>TSL 3.1 UMD Listener Configuration (Item 2)</span>
                  </h3>
                  <div className="grid grid-cols-1 sm:grid-cols-3 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        TSL 3.1 Port
                      </label>
                      <input
                        type="number"
                        value={formTsl31Port}
                        onChange={(e) => setFormTsl31Port(parseInt(e.target.value) || 8910)}
                        placeholder="8910"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Transport Protocol
                      </label>
                      <select
                        value={formTsl31Transport}
                        onChange={(e) => setFormTsl31Transport(e.target.value as 'UDP' | 'TCP')}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white cursor-pointer"
                      >
                        <option value="UDP">UDP Datagram</option>
                        <option value="TCP">TCP Socket Stream</option>
                      </select>
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        TSL Address (0 = Omni / Any)
                      </label>
                      <input
                        type="number"
                        min={0}
                        max={127}
                        value={formTsl31Address}
                        onChange={(e) => setFormTsl31Address(parseInt(e.target.value) || 0)}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                  </div>
                  <div className="p-2.5 bg-neutral-950 rounded-lg border border-neutral-800 text-[11px] text-neutral-400">
                    Display: Received 16-character camera text is centered prominently on screen in large font (scrolling ticker if &gt; 9 characters).
                  </div>
                </div>
              )}

              {/* MODE AWARE SECTION: TSL 5.0 Listener (Item 5) */}
              {formMode === 'TSL_50' && (
                <div className="p-4 bg-neutral-900/90 rounded-xl border border-emerald-900/50 space-y-3">
                  <h3 className="text-xs font-bold text-emerald-400 uppercase tracking-wider flex items-center gap-1.5">
                    <Radio className="w-3.5 h-3.5" />
                    <span>TSL 5.0 Binary Listener Configuration (Item 5)</span>
                  </h3>
                  <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        TSL 5.0 Port
                      </label>
                      <input
                        type="number"
                        value={formTsl50Port}
                        onChange={(e) => setFormTsl50Port(parseInt(e.target.value) || 8900)}
                        placeholder="8900"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Transport Protocol
                      </label>
                      <select
                        value={formTsl50Transport}
                        onChange={(e) => setFormTsl50Transport(e.target.value as 'UDP' | 'TCP')}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white cursor-pointer"
                      >
                        <option value="UDP">UDP Datagram</option>
                        <option value="TCP">TCP Socket Stream</option>
                      </select>
                    </div>
                  </div>
                  <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Screen Filter Index (0 = Any Screen)
                      </label>
                      <input
                        type="number"
                        min={0}
                        max={65535}
                        value={formTsl50Screen}
                        onChange={(e) => setFormTsl50Screen(parseInt(e.target.value) || 0)}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Device Index Filter (0 = Any Index)
                      </label>
                      <input
                        type="number"
                        min={0}
                        max={65535}
                        value={formTsl50Index}
                        onChange={(e) => setFormTsl50Index(parseInt(e.target.value) || 0)}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                  </div>
                  <div className="p-2.5 bg-neutral-950 rounded-lg border border-neutral-800 text-[11px] text-neutral-400">
                    Supports Unicode strings, TSL 5.0 16-bit tally status flags (Tally 1 Red, Tally 2 Green, Tally 3 Amber, Tally 4 Blue), and centers device name on LCD.
                  </div>
                </div>
              )}

              {/* MODE AWARE SECTION: OSC Cue Light for iOS (Item 6: RSMCK Protocol) */}
              {formMode === 'OSC_CueLight' && (
                <div className="p-4 bg-neutral-900/90 rounded-xl border border-amber-900/50 space-y-3">
                  <h3 className="text-xs font-bold text-amber-400 uppercase tracking-wider flex items-center gap-1.5">
                    <MessageSquare className="w-3.5 h-3.5" />
                    <span>OSC Cue Light for iOS (RSMCK Protocol - Item 6)</span>
                  </h3>
                  <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        UDP Port (Standard iOS Default: 53000)
                      </label>
                      <input
                        type="number"
                        value={formOscCuePort}
                        onChange={(e) => setFormOscCuePort(parseInt(e.target.value) || 53000)}
                        placeholder="53000"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Station / Channel Identifier
                      </label>
                      <input
                        type="text"
                        value={formOscCueStation}
                        onChange={(e) => setFormOscCueStation(e.target.value)}
                        placeholder="1"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                  </div>
                  <div>
                    <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                      Persistent Top Banner Text
                    </label>
                    <input
                      type="text"
                      value={formOscCueBanner}
                      onChange={(e) => setFormOscCueBanner(e.target.value)}
                      placeholder="e.g. CUE LIGHT - STAGE LEFT"
                      className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                    />
                  </div>
                  <div className="p-2.5 bg-neutral-950 rounded-lg border border-neutral-800 text-[11px] text-neutral-400 space-y-1">
                    <div>• <code>/cuelight/{formOscCueStation}/standby_ack</code>: Flashes Red. User button press confirms ACK (solid Red) and replies with <code>/cuelight/state/{formOscCueStation}/ack</code>.</div>
                    <div>• <code>/cuelight/{formOscCueStation}/standby</code>: Solid Red.</div>
                    <div>• <code>/cuelight/{formOscCueStation}/go</code>: Solid Green.</div>
                    <div>• <code>/cuelight/{formOscCueStation}/off</code>: Cue Off (Black).</div>
                    <div>• <code>/cuelight/{formOscCueStation}/banner [text]</code>: Updates top banner dynamically.</div>
                  </div>
                </div>
              )}

              {/* MODE AWARE SECTION: rtpMIDI */}
              {formMode === 'RTP_MIDI' && (
                <div className="p-4 bg-neutral-900/90 rounded-xl border border-indigo-900/50 space-y-3">
                  <h3 className="text-xs font-bold text-indigo-400 uppercase tracking-wider flex items-center gap-1.5">
                    <Music className="w-3.5 h-3.5" />
                    <span>rtpMIDI / AppleMIDI Configuration</span>
                  </h3>
                  <div className="grid grid-cols-1 sm:grid-cols-3 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        RTP-MIDI UDP Port
                      </label>
                      <input
                        type="number"
                        value={formRtpPort}
                        onChange={(e) => setFormRtpPort(parseInt(e.target.value) || 5004)}
                        placeholder="5004"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        MIDI Channel (1-16, 0=Omni)
                      </label>
                      <input
                        type="number"
                        min={0}
                        max={16}
                        value={formRtpChannel}
                        onChange={(e) => setFormRtpChannel(parseInt(e.target.value) || 0)}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Trigger Type
                      </label>
                      <select
                        value={formRtpTriggerType}
                        onChange={(e) => setFormRtpTriggerType(parseInt(e.target.value) || 0)}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      >
                        <option value={0}>Note On / Off</option>
                        <option value={1}>Control Change (CC)</option>
                        <option value={2}>Program Change (PC)</option>
                      </select>
                    </div>
                  </div>

                  <div className="pt-2 border-t border-neutral-800">
                    <div className="text-[10px] text-neutral-400 font-mono mb-2">
                      Assign Note / Controller Numbers (Priority Order: Red &gt; Flash Red &gt; Green &gt; Yellow &gt; Blue &gt; White):
                    </div>
                    <div className="grid grid-cols-3 sm:grid-cols-6 gap-2 text-xs font-mono">
                      <div>
                        <label className="block text-[10px] text-red-400 mb-0.5">1: Red</label>
                        <input
                          type="number"
                          value={formRtpNumRed}
                          onChange={(e) => setFormRtpNumRed(parseInt(e.target.value) || 60)}
                          className="w-full bg-neutral-950 border border-neutral-700 rounded px-2 py-1 text-white"
                        />
                      </div>
                      <div>
                        <label className="block text-[10px] text-red-400 mb-0.5">2: Flash Red</label>
                        <input
                          type="number"
                          value={formRtpNumFlashRed}
                          onChange={(e) => setFormRtpNumFlashRed(parseInt(e.target.value) || 61)}
                          className="w-full bg-neutral-950 border border-neutral-700 rounded px-2 py-1 text-white"
                        />
                      </div>
                      <div>
                        <label className="block text-[10px] text-emerald-400 mb-0.5">3: Green</label>
                        <input
                          type="number"
                          value={formRtpNumGreen}
                          onChange={(e) => setFormRtpNumGreen(parseInt(e.target.value) || 62)}
                          className="w-full bg-neutral-950 border border-neutral-700 rounded px-2 py-1 text-white"
                        />
                      </div>
                      <div>
                        <label className="block text-[10px] text-yellow-400 mb-0.5">4: Yellow</label>
                        <input
                          type="number"
                          value={formRtpNumYellow}
                          onChange={(e) => setFormRtpNumYellow(parseInt(e.target.value) || 63)}
                          className="w-full bg-neutral-950 border border-neutral-700 rounded px-2 py-1 text-white"
                        />
                      </div>
                      <div>
                        <label className="block text-[10px] text-blue-400 mb-0.5">5: Blue</label>
                        <input
                          type="number"
                          value={formRtpNumBlue}
                          onChange={(e) => setFormRtpNumBlue(parseInt(e.target.value) || 64)}
                          className="w-full bg-neutral-950 border border-neutral-700 rounded px-2 py-1 text-white"
                        />
                      </div>
                      <div>
                        <label className="block text-[10px] text-neutral-300 mb-0.5">6: White</label>
                        <input
                          type="number"
                          value={formRtpNumWhite}
                          onChange={(e) => setFormRtpNumWhite(parseInt(e.target.value) || 65)}
                          className="w-full bg-neutral-950 border border-neutral-700 rounded px-2 py-1 text-white"
                        />
                      </div>
                    </div>
                  </div>
                </div>
              )}

              {/* MODE AWARE SECTION: OSC */}
              {formMode === 'OSC' && (
                <div className="p-4 bg-neutral-900/90 rounded-xl border border-teal-900/50 space-y-3">
                  <h3 className="text-xs font-bold text-teal-400 uppercase tracking-wider flex items-center gap-1.5">
                    <Volume2 className="w-3.5 h-3.5" />
                    <span>OSC (Open Sound Control) Settings</span>
                  </h3>
                  <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        OSC UDP Port
                      </label>
                      <input
                        type="number"
                        value={formOscPort}
                        onChange={(e) => setFormOscPort(parseInt(e.target.value) || 8000)}
                        placeholder="8000"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Address Prefix
                      </label>
                      <input
                        type="text"
                        value={formOscPrefix}
                        onChange={(e) => setFormOscPrefix(e.target.value)}
                        placeholder="/cuelight"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                  </div>
                  <div>
                    <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                      Custom Screen Message / Ticker Text
                    </label>
                    <input
                      type="text"
                      value={formOscMessage}
                      onChange={(e) => setFormOscMessage(e.target.value)}
                      placeholder="e.g. RECORDING - STUDIO 1 (Smooth horizontal scroll if > 9 characters)"
                      className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                    />
                    <p className="text-[10px] text-neutral-400 mt-1">
                      Received dynamically via OSC address <code>{formOscPrefix}/text &quot;message&quot;</code> or <code>/message &quot;text&quot;</code>.
                    </p>
                  </div>
                </div>
              )}

              {/* MODE AWARE SECTION: Promptside Theatrical Cue Light (Item 2) */}
              {formMode === 'Promptside' && (
                <div className="p-4 bg-neutral-900/90 rounded-xl border border-amber-900/50 space-y-3">
                  <h3 className="text-xs font-bold text-amber-400 uppercase tracking-wider flex items-center gap-1.5">
                    <Theater className="w-3.5 h-3.5" />
                    <span>Promptside Theatrical Cue System Parameters</span>
                  </h3>
                  <div className="grid grid-cols-1 sm:grid-cols-3 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Promptside Port (Default: 8000)
                      </label>
                      <input
                        type="number"
                        value={formPromptsidePort}
                        onChange={(e) => setFormPromptsidePort(parseInt(e.target.value) || 8000)}
                        placeholder="8000"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Channel Number
                      </label>
                      <input
                        type="number"
                        min="1"
                        max="64"
                        value={formPromptsideChannel}
                        onChange={(e) => setFormPromptsideChannel(parseInt(e.target.value) || 1)}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Wing / Outstation Label
                      </label>
                      <input
                        type="text"
                        value={formPromptsideWingLabel}
                        onChange={(e) => setFormPromptsideWingLabel(e.target.value)}
                        placeholder="Prompt Corner"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-cyan-400 font-bold"
                      />
                    </div>
                  </div>
                  <p className="text-[10px] text-neutral-400">
                    Listens on UDP for <code>/promptside/channel/{formPromptsideChannel}/standby</code> (Flashing Red), <code>/go</code> (Solid Green), <code>/off</code>, and <code>/text</code> notes. Button press returns <code>/promptside/channel/{formPromptsideChannel}/ack 1</code>.
                  </p>
                </div>
              )}

              {/* MODE AWARE SECTION: MIDI Show Control (MSC over rtpMIDI) (Item 3) */}
              {formMode === 'MSC_RTP_MIDI' && (
                <div className="p-4 bg-neutral-900/90 rounded-xl border border-fuchsia-900/50 space-y-3">
                  <h3 className="text-xs font-bold text-fuchsia-400 uppercase tracking-wider flex items-center gap-1.5">
                    <Music className="w-3.5 h-3.5" />
                    <span>MIDI Show Control (MSC over AppleMIDI) Parameters</span>
                  </h3>
                  <div className="grid grid-cols-1 sm:grid-cols-3 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        AppleMIDI Port (Default: 5004)
                      </label>
                      <input
                        type="number"
                        value={formMscPort}
                        onChange={(e) => setFormMscPort(parseInt(e.target.value) || 5004)}
                        placeholder="5004"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        MSC Device ID (0-127, 127 = All-call)
                      </label>
                      <input
                        type="number"
                        min="0"
                        max="127"
                        value={formMscDeviceId}
                        onChange={(e) => setFormMscDeviceId(parseInt(e.target.value) || 0)}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Command Format (0x01: Lighting, 0x7F: All)
                      </label>
                      <select
                        value={formMscCmdFormat}
                        onChange={(e) => setFormMscCmdFormat(parseInt(e.target.value) || 1)}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      >
                        <option value={1}>0x01 - Lighting / General Cues</option>
                        <option value={127}>0x7F - All Types (Broadcaster)</option>
                        <option value={16}>0x10 - Sound Cues</option>
                        <option value={32}>0x20 - Machinery / Rigging</option>
                      </select>
                    </div>
                  </div>
                  <p className="text-[10px] text-neutral-400">
                    RP-002 standard SysEx show control. Automatically interprets <code>0x01</code> GO (green), <code>0x02</code> STOP (solid red), <code>0x0B</code> STANDBY+ (flashing red), and <code>0x08</code> ALL_OFF.
                  </p>
                </div>
              )}

              {/* MIDI BUTTON RETURN FEEDBACK CONFIGURATION (Item 6) */}
              {(formMode === 'RTP_MIDI' || formMode === 'MSC_RTP_MIDI') && (
                <div className="p-4 bg-neutral-900/90 rounded-xl border border-indigo-900/50 space-y-3">
                  <h3 className="text-xs font-bold text-indigo-400 uppercase tracking-wider flex items-center gap-1.5">
                    <Radio className="w-3.5 h-3.5" />
                    <span>MIDI Button Return Feedback Action</span>
                  </h3>
                  <p className="text-[11px] text-neutral-400">
                    Configure what MIDI message is sent back over rtpMIDI / AppleMIDI when the performer or operator clicks the AtomS3R front screen:
                  </p>
                  <div className="grid grid-cols-1 sm:grid-cols-3 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Action Type
                      </label>
                      <select
                        value={formMidiBtnType}
                        onChange={(e) => setFormMidiBtnType(parseInt(e.target.value) || 0)}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      >
                        <option value={0}>Disabled / None</option>
                        <option value={1}>Note On / Off (Momentary)</option>
                        <option value={2}>Note Toggle (Alternate Press)</option>
                        <option value={3}>Control Change CC (Momentary)</option>
                        <option value={4}>Control Change CC (Toggle)</option>
                        <option value={5}>Program Change (PC)</option>
                      </select>
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        MIDI Channel (1-16)
                      </label>
                      <input
                        type="number"
                        min="1"
                        max="16"
                        value={formMidiBtnChannel}
                        onChange={(e) => setFormMidiBtnChannel(parseInt(e.target.value) || 1)}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Note / CC / PC Number (0-127)
                      </label>
                      <input
                        type="number"
                        min="0"
                        max="127"
                        value={formMidiBtnNumber}
                        onChange={(e) => setFormMidiBtnNumber(parseInt(e.target.value) || 0)}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                  </div>
                  {formMidiBtnType !== 0 && (
                    <div className="grid grid-cols-2 gap-3 pt-2 border-t border-neutral-800">
                      <div>
                        <label className="block text-[10.5px] font-medium text-neutral-400 mb-1">
                          Press Velocity / Value (0-127)
                        </label>
                        <input
                          type="number"
                          min="0"
                          max="127"
                          value={formMidiBtnPress}
                          onChange={(e) => setFormMidiBtnPress(parseInt(e.target.value) || 127)}
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1 text-xs font-mono text-white"
                        />
                      </div>
                      <div>
                        <label className="block text-[10.5px] font-medium text-neutral-400 mb-1">
                          Release Velocity / Value (0-127)
                        </label>
                        <input
                          type="number"
                          min="0"
                          max="127"
                          value={formMidiBtnRelease}
                          onChange={(e) => setFormMidiBtnRelease(parseInt(e.target.value) || 0)}
                          className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1 text-xs font-mono text-white"
                        />
                      </div>
                    </div>
                  )}
                </div>
              )}

              {/* MODE AWARE SECTION: vMix Live Production Tally */}
              {formMode === 'vMix' && (
                <div className="p-4 bg-neutral-900/90 rounded-xl border border-sky-900/50 space-y-3">
                  <h3 className="text-xs font-bold text-sky-400 uppercase tracking-wider flex items-center gap-1.5">
                    <Tv className="w-3.5 h-3.5" />
                    <span>vMix Live Production Tally (TCP API Port 8099)</span>
                  </h3>
                  <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        vMix Workstation Host / IP
                      </label>
                      <input
                        type="text"
                        value={formVmixHost}
                        onChange={(e) => setFormVmixHost(e.target.value)}
                        placeholder="192.168.1.100"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        vMix TCP API Port (Default: 8099)
                      </label>
                      <input
                        type="number"
                        value={formVmixPort}
                        onChange={(e) => setFormVmixPort(parseInt(e.target.value) || 8099)}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                  </div>
                  <div className="grid grid-cols-1 sm:grid-cols-2 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        vMix Input Number (1 - 999)
                      </label>
                      <input
                        type="number"
                        min={1}
                        max={999}
                        value={formVmixInput}
                        onChange={(e) => setFormVmixInput(Math.max(1, parseInt(e.target.value) || 1))}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Custom Display Label (Optional)
                      </label>
                      <input
                        type="text"
                        value={formVmixLabel}
                        onChange={(e) => setFormVmixLabel(e.target.value)}
                        placeholder="e.g. CAM 1"
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                  </div>
                  <div>
                    <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                      Screen Button Action
                    </label>
                    <select
                      value={formVmixBtnAction}
                      onChange={(e) => setFormVmixBtnAction(parseInt(e.target.value) || 0)}
                      className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                    >
                      <option value={0}>Switch Diagnostics Screen (Safe Default)</option>
                      <option value={1}>Send Input to Preview (FUNCTION PreviewInput)</option>
                      <option value={2}>Cut Input to Program (FUNCTION ActiveInput)</option>
                    </select>
                  </div>
                </div>
              )}

              {/* MODE AWARE SECTION: sACN (E1.31 DMX) Receiver */}
              {formMode === 'SACN' && (
                <div className="p-4 bg-neutral-900/90 rounded-xl border border-purple-900/50 space-y-3">
                  <h3 className="text-xs font-bold text-purple-400 uppercase tracking-wider flex items-center gap-1.5">
                    <Radio className="w-3.5 h-3.5" />
                    <span>sACN / E1.31 DMX Receiver (UDP 5568)</span>
                  </h3>
                  <div className="grid grid-cols-1 sm:grid-cols-3 gap-3">
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        sACN Universe (1-63999)
                      </label>
                      <input
                        type="number"
                        min={1}
                        max={63999}
                        value={formSacnUniverse}
                        onChange={(e) => setFormSacnUniverse(Math.max(1, Math.min(63999, parseInt(e.target.value) || 1)))}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Active Threshold (1-255)
                      </label>
                      <input
                        type="number"
                        min={1}
                        max={255}
                        value={formSacnThreshold}
                        onChange={(e) => setFormSacnThreshold(Math.max(1, Math.min(255, parseInt(e.target.value) || 128)))}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                    <div>
                      <label className="block text-[11px] font-medium text-neutral-400 mb-1">
                        Display Label (Optional)
                      </label>
                      <input
                        type="text"
                        value={formSacnLabel}
                        onChange={(e) => setFormSacnLabel(e.target.value)}
                        placeholder={`sACN U${formSacnUniverse}`}
                        className="w-full bg-neutral-950 border border-neutral-700 rounded-lg px-3 py-1.5 text-xs font-mono text-white"
                      />
                    </div>
                  </div>
                  <div className="p-2.5 bg-neutral-950 border border-purple-900/40 rounded-lg text-[11px] font-mono text-purple-300 flex flex-wrap items-center justify-between gap-2">
                    <span>
                      Computed Multicast IP: <strong className="text-white">239.255.{(formSacnUniverse >> 8) & 0xff}.{formSacnUniverse & 0xff}</strong> (UDP 5568)
                    </span>
                    <span className="text-[10px] text-neutral-400">E1.31 Root Vector 0x04 · DMX Start 0x00</span>
                  </div>
                  <div className="pt-2 border-t border-neutral-800">
                    <div className="text-[10px] text-neutral-400 font-mono mb-2">
                      DMX Channels 1–512 (0 = Disabled · Priority: Red &gt; Green &gt; Yellow &gt; Blue &gt; Purple &gt; Orange):
                    </div>
                    <div className="grid grid-cols-3 sm:grid-cols-6 gap-2 text-xs font-mono">
                      <div>
                        <label className="block text-[10px] text-red-400 mb-0.5">Red Ch</label>
                        <input type="number" min={0} max={512} value={formSacnChRed} onChange={(e) => setFormSacnChRed(Math.max(0, Math.min(512, parseInt(e.target.value) || 0)))} className="w-full bg-neutral-950 border border-neutral-700 rounded px-2 py-1 text-white" />
                      </div>
                      <div>
                        <label className="block text-[10px] text-emerald-400 mb-0.5">Green Ch</label>
                        <input type="number" min={0} max={512} value={formSacnChGreen} onChange={(e) => setFormSacnChGreen(Math.max(0, Math.min(512, parseInt(e.target.value) || 0)))} className="w-full bg-neutral-950 border border-neutral-700 rounded px-2 py-1 text-white" />
                      </div>
                      <div>
                        <label className="block text-[10px] text-yellow-400 mb-0.5">Yellow Ch</label>
                        <input type="number" min={0} max={512} value={formSacnChYellow} onChange={(e) => setFormSacnChYellow(Math.max(0, Math.min(512, parseInt(e.target.value) || 0)))} className="w-full bg-neutral-950 border border-neutral-700 rounded px-2 py-1 text-white" />
                      </div>
                      <div>
                        <label className="block text-[10px] text-blue-400 mb-0.5">Blue Ch</label>
                        <input type="number" min={0} max={512} value={formSacnChBlue} onChange={(e) => setFormSacnChBlue(Math.max(0, Math.min(512, parseInt(e.target.value) || 0)))} className="w-full bg-neutral-950 border border-neutral-700 rounded px-2 py-1 text-white" />
                      </div>
                      <div>
                        <label className="block text-[10px] text-purple-400 mb-0.5">Purple Ch</label>
                        <input type="number" min={0} max={512} value={formSacnChPurple} onChange={(e) => setFormSacnChPurple(Math.max(0, Math.min(512, parseInt(e.target.value) || 0)))} className="w-full bg-neutral-950 border border-neutral-700 rounded px-2 py-1 text-white" />
                      </div>
                      <div>
                        <label className="block text-[10px] text-orange-400 mb-0.5">Orange Ch</label>
                        <input type="number" min={0} max={512} value={formSacnChOrange} onChange={(e) => setFormSacnChOrange(Math.max(0, Math.min(512, parseInt(e.target.value) || 0)))} className="w-full bg-neutral-950 border border-neutral-700 rounded px-2 py-1 text-white" />
                      </div>
                    </div>
                  </div>
                </div>
              )}

              <button
                type="submit"
                className="w-full py-2.5 px-4 bg-blue-600 hover:bg-blue-500 text-white font-semibold rounded-lg text-sm flex items-center justify-center gap-2 transition-colors shadow-lg shadow-blue-900/40 cursor-pointer"
              >
                <Save className="w-4 h-4" />
                <span>Save Settings &amp; Apply to Firmware</span>
              </button>

              {savedSuccess && (
                <div className="p-3 bg-emerald-950 border border-emerald-600/50 rounded-lg flex items-center gap-2 text-xs font-mono text-emerald-300 animate-fadeIn">
                  <CheckCircle2 className="w-4 h-4 text-emerald-400" />
                  <span>Configuration saved to NVS and applied dynamically!</span>
                </div>
              )}
            </form>
          </div>

          {/* Zero-Conf P2P Discovery Scanner Card (Visible in P2P modes) */}
          {(formMode === 'TP_P2P' || formMode === 'Presenter_P2P') && (
            <div className="bg-neutral-800/80 border border-neutral-700/60 rounded-xl p-5 shadow-md">
              <div className="flex items-center justify-between mb-3">
                <div>
                  <h2 className="text-sm font-bold text-white uppercase tracking-wider flex items-center gap-2">
                    <Search className="w-4 h-4 text-purple-400" />
                    <span>Zero-Conf P2P Discovery (mDNS / DNS-SD)</span>
                  </h2>
                  <p className="text-xs text-neutral-400 mt-0.5">
                    Search local network for other active CueLX TSL units advertising on <code className="text-purple-300">_cuelx-tally._udp</code>
                  </p>
                </div>
                <button
                  type="button"
                  onClick={handleScanPeers}
                  disabled={isScanning}
                  className="px-3.5 py-1.5 bg-emerald-600 hover:bg-emerald-500 disabled:opacity-50 text-white rounded-lg text-xs font-semibold flex items-center gap-1.5 shadow-md cursor-pointer"
                >
                  <Search className={`w-3.5 h-3.5 ${isScanning ? 'animate-spin' : ''}`} />
                  <span>{isScanning ? 'Scanning...' : 'Scan Subnet'}</span>
                </button>
              </div>

              {discoveredPeers && (
                <div className="space-y-2 mt-4 pt-3 border-t border-neutral-700/60 font-mono text-xs">
                  {discoveredPeers.map((peer, idx) => (
                    <div 
                      key={idx}
                      className="p-3 bg-neutral-900 border border-neutral-700/80 rounded-lg flex items-center justify-between hover:border-neutral-600 transition-colors"
                    >
                      <div>
                        <div className="flex items-center gap-2">
                          <span className="font-bold text-white text-xs">{peer.name}</span>
                          <span className={`px-1.5 py-0.5 rounded text-[10px] font-bold uppercase ${
                            peer.role === 'presenter' ? 'bg-amber-950 text-amber-300 border border-amber-800' : 'bg-purple-950 text-purple-300 border border-purple-800'
                          }`}>
                            {peer.role}
                          </span>
                        </div>
                        <div className="text-[11px] text-neutral-400 mt-0.5">
                          IP: <span className="text-neutral-300">{peer.ip}</span> | Port: {peer.port} | Group: <span className="text-sky-300">{peer.group}</span>
                        </div>
                      </div>

                      <button
                        type="button"
                        onClick={() => handlePairPeer(peer)}
                        className="px-3 py-1.5 bg-purple-700 hover:bg-purple-600 text-white rounded text-xs font-bold flex items-center gap-1 cursor-pointer"
                      >
                        <Link2 className="w-3.5 h-3.5" />
                        <span>Pair Target</span>
                      </button>
                    </div>
                  ))}
                </div>
              )}
            </div>
          )}

          {/* Art-Net & E1.31 sACN Lighting Console Discovery Card (Visible in SACN mode) */}
          {formMode === 'SACN' && (
            <div className="bg-neutral-800/80 border border-purple-800/40 rounded-xl p-5 shadow-md space-y-3">
              <div className="flex flex-wrap items-center justify-between gap-3">
                <div>
                  <h2 className="text-sm font-bold text-white uppercase tracking-wider flex items-center gap-2">
                    <Search className="w-4 h-4 text-purple-400" />
                    <span>Lighting Console Discovery (Art-Net + E1.31 sACN)</span>
                  </h2>
                  <p className="text-xs text-neutral-400 mt-0.5">
                    Sends Art-Net <code className="text-amber-300">ArtPoll</code> (UDP 6454) to discover console IPs &amp; Port-Addresses (mapped PA+1 &rarr; sACN Universe) and joins ANSI E1.31 Universe Discovery (<code className="text-purple-300">239.255.250.214:5568</code>).
                  </p>
                </div>
                <button
                  type="button"
                  onClick={handleScanConsoles}
                  disabled={isScanningConsoles}
                  className="px-3.5 py-1.5 bg-purple-600 hover:bg-purple-500 disabled:opacity-50 text-white rounded-lg text-xs font-semibold flex items-center gap-1.5 shadow-md cursor-pointer shrink-0"
                >
                  <Search className={`w-3.5 h-3.5 ${isScanningConsoles ? 'animate-spin' : ''}`} />
                  <span>{isScanningConsoles ? 'Polling Consoles...' : 'Scan Consoles'}</span>
                </button>
              </div>

              {sacnSelectNotice && (
                <div className="p-2.5 bg-emerald-950 border border-emerald-600/50 rounded-lg flex items-center gap-2 text-xs font-mono text-emerald-300">
                  <CheckCircle2 className="w-4 h-4 text-emerald-400 shrink-0" />
                  <span>{sacnSelectNotice}</span>
                </div>
              )}

              {discoveredConsoles && (
                <div className="space-y-2.5 pt-2 border-t border-neutral-700/60 font-mono text-xs">
                  {discoveredConsoles.map((c, idx) => (
                    <div
                      key={idx}
                      className="p-3 bg-neutral-900 border border-neutral-700/80 rounded-lg space-y-2"
                    >
                      <div className="flex flex-wrap items-center justify-between gap-2">
                        <div className="flex items-center gap-2">
                          <span className="font-bold text-white text-xs">{c.name}</span>
                          <span
                            className={`px-1.5 py-0.5 rounded text-[10px] font-bold uppercase border ${
                              c.protocol === 'Art-Net'
                                ? 'bg-amber-950 text-amber-300 border-amber-700'
                                : 'bg-purple-950 text-purple-300 border-purple-700'
                            }`}
                          >
                            {c.protocol}
                          </span>
                        </div>
                        <span className="text-[11px] text-neutral-400">
                          IP: <span className="text-neutral-200">{c.ip}</span> | Port: {c.port}
                          {c.protocol === 'Art-Net' && c.artnetPortAddr >= 0 && ` | PA ${c.artnetPortAddr} (+1 sACN)`}
                        </span>
                      </div>

                      <div className="flex flex-wrap gap-1.5">
                        {c.universes.map((u) => (
                          <button
                            key={u.universe}
                            type="button"
                            onClick={() => handleSelectConsoleUniverse(u.universe, u.multicastIp, c.name)}
                            className={`px-2.5 py-1 rounded text-[11px] font-semibold border transition-colors cursor-pointer ${
                              formSacnUniverse === u.universe
                                ? 'bg-emerald-700 text-white border-emerald-500'
                                : 'bg-neutral-950 hover:bg-purple-900/50 text-purple-200 border-neutral-700 hover:border-purple-500'
                            }`}
                          >
                            Use Uni {u.universe} ({u.multicastIp})
                          </button>
                        ))}
                      </div>
                    </div>
                  ))}
                </div>
              )}
            </div>
          )}
          </>
          )}
        </div>
      </div>
    </div>
  );
};
