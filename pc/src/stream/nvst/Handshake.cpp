#include "stream/nvst/Handshake.h"


#include <QRegularExpression>
#include <QStringList>

namespace kumori::nvst {

using namespace Qt::StringLiterals;

// ---- What the rig describes ----

// The answer is up to three texts in one: the settings, then after ";;" a few that override them,
// then after "||" the media it offers.
static QByteArray setting(const QByteArray& text, const char* name)
{
    const auto end = text.indexOf("||");
    const QByteArray settings = end < 0 ? text : text.first(end);
    QByteArray found;
    for (QByteArray line : settings.split('\n')) {
        // The override can start on the line that ends the first text.
        if (const auto cut = line.indexOf(";;"); cut >= 0) line = line.sliced(cut + 2);
        line = line.trimmed();
        if (!line.startsWith("a=")) continue;
        line = line.sliced(2);
        if (line.startsWith("x-nv-")) line = line.sliced(5);
        const auto colon = line.indexOf(':');
        if (colon > 0 && line.first(colon) == name) if (const auto value = line.sliced(colon + 1).trimmed(); !value.isEmpty()) found = value;
    }
    return found;
}

static QList<AudioLayout> surroundIn(const QByteArray& text)
{
    // "64204123500;85306123457": channels, streams, pairs, then where each speaker's sound is.
    static constexpr QByteArrayView Name = "a=nv-audio-surround-opus-params:";
    QList<AudioLayout> out;
    const auto at = text.indexOf(Name);
    if (at < 0) return out;
    const auto end = text.indexOf('\n', at);
    for (const QByteArray& entry : text.sliced(at + Name.size(), (end < 0 ? text.size() : end) - at - Name.size()).split(';')) {
        const QByteArray d = entry.trimmed();
        if (d.size() < 3) continue;
        AudioLayout l{d[0] - '0', d[1] - '0', d[2] - '0', {}};
        if ((l.channels != 6 && l.channels != 8) || d.size() < 3 + l.channels || l.streams + l.coupled != l.channels || l.coupled > l.streams) continue;
        bool good = true;
        for (int i = 0; i < l.channels; ++i) {
            const int from = d[3 + i] - '0';
            good &= from >= 0 && from < l.channels;
            l.mapping[std::size_t(i)] = std::uint8_t(from);
        }
        if (good) out << inSpeakerOrder(l);
    }
    return out;
}

Described readDescription(const QByteArray& text)
{
    Described d;
    QByteArray media, crypto;
    for (const QByteArray& raw : text.split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.startsWith("m=")) media = line.sliced(2).split(' ').first();
        else if (media == "video" && line.startsWith("a=control:") && d.video.isEmpty() && line != "a=control:*") d.video = line.sliced(10).trimmed();
        const QByteArray lower = line.toLower();
        if (lower.startsWith("a=crypto:") || (lower.contains("srtp") && (lower.contains("profile") || lower.contains("suite")) && !lower.contains("support") && !lower.contains("capabilit")))
            if (crypto.isEmpty()) crypto = line.toUpper();
        if (line.startsWith("a=ice-ufrag:")) d.user = line.sliced(12).trimmed().toStdString();
        if (line.startsWith("a=ice-pwd:")) d.password = line.sliced(10).trimmed().toStdString();
    }
    const auto text1 = [&](const char* name) { return setting(text, name); };
    if (const auto v = text1("general.icePasswordV2"); !v.isEmpty() && d.password.empty()) d.password = v.toStdString();
    if (const auto v = text1("general.iceUsernamePwd"); !v.isEmpty()) d.password = v.toStdString();
    if (const auto v = text1("general.iceUserNameFragmentV2"); !v.isEmpty() && d.user.empty()) d.user = v.toStdString();
    if (const auto v = text1("general.iceUsernameFragment"); !v.isEmpty()) d.user = v.toStdString();
    d.fingerprint = text1("general.dtlsFingerprintV2").toStdString();
    if (d.fingerprint.empty()) d.fingerprint = text1("general.dtlsFingerprint").toStdString();
    d.pingVersion = text1("general.pingVersion");
    d.play = text1("general.disablePlay") != "1";
    d.shared = text1("general.enableUnifiedSocket") == "1";
    // Numbers only. The names and keys in this text never reach the log.
    static const QRegularExpression number(u"^[0-9]{1,6}$"_s);
    for (const char* name : {"general.enableUnifiedSocket", "general.rtcVideoOnNativeBundle", "general.nativeRtcOnBundlePort", "general.serverBundlePort", "general.pingVersion",
                             "general.disablePlay", "video[0].bitDepth", "video[0].chromaFormat", "video[0].dynamicRangeMode", "video[0].maxFPS", "video[0].videoSplitEncodeStripsPerFrame",
                             "vqos[0].bitStreamFormat", "runtime.mouseCursorCapture", "runtime.mimicRemoteCursor"}) {
        const auto v = text1(name);
        if (number.match(QString::fromUtf8(v)).hasMatch()) d.facts += QByteArray(d.facts.isEmpty() ? "" : ", ") + name + ' ' + v;
    }
    const auto capture = text1("runtime.mouseCursorCapture"), mimic = text1("runtime.mimicRemoteCursor");
    d.pointerChanged = (!capture.isEmpty() && capture != "3") || (!mimic.isEmpty() && mimic != "0");
    if (const auto v = text1("video[0].videoSplitEncodeStripsPerFrame"); number.match(QString::fromUtf8(v)).hasMatch()) d.strips = v;
    if (const QByteArray key = QByteArray::fromHex(text1("runtime.encryptionKey")); key.size() == 32) {
        d.key.assign(key.begin(), key.end());
        d.keyId = std::uint32_t(text1("runtime.encryptionKeyId").toLongLong());
    }
    if (crypto.contains("AEAD_AES_256_GCM")) d.tag = 16;
    else if (crypto.contains("AES_")) d.knownLock = false;
    d.surround = surroundIn(text);
    return d;
}

std::string countUp(std::string hex)
{
    static const QRegularExpression shape(u"^[0-9A-Fa-f]+$"_s);
    if (!shape.match(QString::fromStdString(hex)).hasMatch()) return hex; // an older rig says PING and means it
    for (char& c : hex) c = char(std::tolower(static_cast<unsigned char>(c)));
    for (auto i = hex.size(); i-- > 0;) {
        if (hex[i] != 'f') {
            hex[i] = hex[i] == '9' ? 'a' : char(hex[i] + 1);
            return hex;
        }
        hex[i] = '0';
    }
    return "1" + hex;
}

std::string countDown(std::string hex)
{
    static const QRegularExpression shape(u"^0*[1-9A-Fa-f][0-9A-Fa-f]*$"_s);
    if (!shape.match(QString::fromStdString(hex)).hasMatch()) return hex;
    for (auto i = hex.size(); i-- > 0;) {
        if (hex[i] != '0') {
            hex[i] = hex[i] == 'a' || hex[i] == 'A' ? '9' : char(hex[i] - 1);
            break;
        }
        hex[i] = 'f';
    }
    return hex;
}

Bytes saltOf(std::uint32_t keyId) { return Writer(12).zeros(8).be(keyId).take(); }

// ---- What Kumori announces ----

// The settings NVIDIA's own app sends whatever the stream. The rig answers yes to a list it cannot
// use and then sends nothing, so these are as that app has them.
static constexpr const char* Fixed =
    "general.enetControlChannel.channelCount:2 general.outputFolder:. general.useReliableUdp:10 general.customMessageOnCC:1 "
    "general.rtcDataChannelEnableEcnUplink:0 general.rtspScheme:3 general.serverTransport: general.videoStreamerCount:1 "
    "general.controlChannelStatsTransmitIntervalMs:60000 general.ipVersion:4 general.clientConnectionType:1 "
    "general.pingIntervalBeforeConnectionMs:20 general.pingIntervalAfterConnectionMs:100 general.readTosField:1 "
    "general.clientSupportsIntraRefresh:0 general.transitSelectionSettings.selectionEnforcementMethod:1 "
    "video[0].maxCodecLevel:61 video[0].maxH264Level:61 video[0].streamRecoveryType:2 video[0].scalingFeature1:0 "
    "video[0].encoderPreset:6 video[0].vbvMultiplier:109 "
    "video[0].packetSize:1280 video[0].mtuPacketSizeControl:1 video[0].timeoutLengthMs:8000 "
    "video[0].updateSplitEncodeStateDynamically:1 video[0].enableAv1RcPrecisionFactor:1 "
    "video[0].adaptiveQuantization.spatialAQSetting:7 video[0].adaptiveQuantization.qpThresholdAdjPercent:2 "
    "video[0].adaptiveQuantization.saqAdaptMinQpThresholdPercent:40 video[0].adaptiveQuantization.saqAdaptMaxQpThresholdPercent:100 "
    "video[0].adaptiveQuantization.saqAdaptDecayStrengthX100:250 video[0].adaptiveQuantization.perfAdjEnablement:1 "
    "video[0].framePacing.feedbackMode:1 video[0].framePacing.mode:1 "
    "video[0].dx9EnableNv12:1 video[0].enableRtpNack:1 video[0].l4sHandling.enableEcnFeedback:0 video[0].cloudGsync:0 "
    "vqos[0].bw.minThrottlingCoolingTime:60 vqos[0].bw.txRxLag.minFeedbackTxDeltaMs:200 vqos[0].bw.minimumBitrateKbps:1000 "
    "vqos[0].resControl.qp.qpg.featureSetting:7 vqos[0].resControl.perfHistory.ignoreOutOfFocusWindowState:1 "
    "vqos[0].resControl.bitrateIirFilterFactor:128 vqos[0].drc.enable:0 vqos[0].drc.iirFilterFactor:100 "
    "vqos[0].drc.minRequiredBitrateCheckEnabled:1 "
    "vqos[0].drc.bitrateIirFilterFactor:128 vqos[0].grc.supported:1 vqos[0].grc.enable:7 "
    "vqos[0].cpm.flags:1 vqos[0].cpm.ignoreOutOfFocusWindowState:1 vqos[0].perfHistory.featureMask:3 "
    "vqos[0].dfc.adjustResAndFps:0 "
    "vqos[0].bllFec.autoAdjustMinFecPercent:1 vqos[0].rl.enableWeightedBwe:0 vqos[0].rl.enableFeedback:0 "
    "vqos[0].enableEcn:0 vqos[0].adjustStreamingFpsDuringOutOfFocus:1 vqos[0].qec.framesWithInvalidRefThreshold:0 "
    "vqos[0].qec.consecutiveFrameLostThreshold:0 vqos[0].qec.packetLossConcealmentSetting:2 vqos[0].maxQosBolbStatsVersion:9 "
    "vqos[0].highOwdJumpDropThresholdMs:75 vqos[0].consFramesWithHighOwdThresholdMs:200 vqos[0].statsProcessorThread.flags:1023 "
    "vqos[0].sendEndOfSessionQosTelemetry:1 vqos[0].relaxMaxBitrate.supported:1 vqos[0].relaxMaxBitrate.overrideAvgBitrateThresholdPercent:4 "
    "vqos[0].relaxMaxBitrate.customAvgBitrateThresholdPercent:65 vqos[0].relaxMaxBitrate.avgQpThresholdPercent:51 "
    "vqos[0].relaxMaxBitrate.overrideAvgQpThresholdPercent:7 vqos[0].relaxMaxBitrate.customAvgQpThresholdPercent:51 "
    "vqos[0].relaxMaxBitrate.iirFilterFactor:120 vqos[0].qpDelta.qpDeltaMaxPercent:10 vqos[0].qpDelta.qpDeltaSurfaceAdjustmentStrengthPercent:70 "
    "vqos[0].qpDelta.qpDeltaMinPercent:60 vqos[0].qpDelta.qpDeltaIirFactor:60 vqos[0].qpDelta.qpDeltaThrottlePercent:100 "
    "vqos[0].encoderUtilizationBooster.featureSetting:3 vqos[0].encoderUtilizationBooster.iirFilterFactor:30 "
    "vqos[0].encoderUtilizationBooster.underUtilizationUpperLimitThresholdPercent:95 vqos[0].encoderUtilizationBooster.maxAllowedUtilizationPercent:100 "
    "vqos[0].encoderUtilizationBooster.bitrateMultiplierUpperLimitPercent:15 vqos[0].dynamicStreamingMode:0 aqos.enableEcn:0 "
    "runtime.serverTraceCapture:2 runtime.maxVerboseEtlSizeMb:45 runtime.audioSrtp:0 runtime.micSrtp:0 "
    // The rig draws its pointer into the picture only until it hears it need not.
    "runtime.mouseCursorCapture:3 runtime.mimicRemoteCursor:0 "
    "ri.hidDeviceMask:4 ri.partialReliableThresholdMs:300 audio.surround.version:2 audio.enableDynamicAudioConfig:1 "
    "mic.micSetupResultSuccess:1 mic.bitrate:16000 mic.enablePacketizer:1 mic.numOfPacketToRetransmit:3 "
    "bwe.lossyFrameHighThreshold:30 bwe.useOwdCongestionControl:1 packetPacing.numGroups:5 packetPacing.enableAccurateSleep:1";

QByteArray announcement(const Announced& a)
{
    QByteArrayList lines{"v=0", "o=unknown 0 14 IN IPv4 127.0.0.1", "s=NVIDIA Streaming Client"};
    const auto set = [&lines](const QByteArray& name, const auto& value) {
        QByteArray v;
        if constexpr (std::is_integral_v<std::decay_t<decltype(value)>>) v = QByteArray::number(value);
        else if constexpr (std::is_same_v<std::decay_t<decltype(value)>, std::string>) v = QByteArray::fromStdString(value);
        else v = value;
        lines << "a=x-nv-" + name + ':' + v;
    };
    for (const QByteArray& s : QByteArray(Fixed).split(' ')) {
        const auto colon = s.indexOf(':');
        set(s.first(colon), s.sliced(colon + 1));
    }
    for (int i = 0; i < 6; ++i) {
        const QByteArray video = "video[" + QByteArray::number(i) + "].";
        set(video + "prefilterParams.prefilterMode", 0);
        set(video + "prefilterParams.prefilterModel", 4);
        for (const char* k : {"middleGrey", "contrast", "saturation"}) set(video + "trueHdrParams." + k, 0);
        set("vqos[" + QByteArray::number(i) + "].bitStreamFormat", a.codec == Codec::H264 ? 0 : a.codec == Codec::Hevc ? 1 : 2);
    }
    set("video[0].clientViewportWd", a.mode.width);
    set("video[0].clientViewportHt", a.mode.height);
    set("video[0].maxFPS", a.mode.fps);
    set("vqos[0].dfc.enable", 0);
    if (a.mode.fps > 60) {
        set("vqos[0].dfc.minTargetFps", 100);
        set("vqos[0].gfc.minTargetFps", 100);
        set("vqos[0].dfc.dfcAlgoVersion", 2);
        set("vqos[0].dfc.decodeFpsAdjPercent", 85);
        set("vqos[0].dfc.targetDownCooldownMs", 250);
    }
    // A picture is of no use before its last packet, so the rig has a millisecond to send them all.
    set("packetPacing.maxDelayUs", 1000);
    // The same picture sent twice takes the place of a new one.
    set("vqos[0].avoidDuplicateGameFrames", 1);
    set("vqos[0].avoidDuplicateNonReflexGameFrames", 1);
    if (a.mode.fps > 60) set("video[0].fbcDynamicFpsGrabTimeoutMs", 6);
    // The rig marks what the game draws on top and encodes it finer. How much is said once it runs.
    if (a.finerHud) {
        set("video[0].captureSettings.captureStrategy", 13);
        set("vqos[0].qpDelta.enabled", 1);
    }
    // What the encoder may do. The limits on how coarse it gets are each codec's own.
    const bool hevc = a.codec == Codec::Hevc;
    if (a.mode.fps > 60) set("video[0].encoderFeatureSetting", 47);
    // The shortest time the rig may pace a game's pictures to: a twentieth faster than was asked for.
    set("video[0].framePacing.pid.minTargetFrameTimeUs", int(1e6 / (std::max(a.mode.fps, 120) * 1.05)));
    set("video[0].encoderLtrFeatureSetting", 0);
    set("video[0].encoderMultiRefFeatureSetting", 0);
    set("vqos[0].fec.repairMinPercent", 5);
    // KUMORI_REPAIR="10 4" asks for more repair data, to see in a real session whether pictures then wait
    // less often: percent, and packets at least. Both names and what they count are NVIDIA's own.
    if (const auto more = qgetenv("KUMORI_REPAIR").split(' '); more.size() == 2 && more[0].toInt() >= 5 && more[0].toInt() <= 50 && more[1].toInt() >= 1 && more[1].toInt() <= 12) {
        lines.removeLast();
        for (const char* k : {"fec", "bllFec"}) {
            set(QByteArray("vqos[0].") + k + ".repairMinPercent", more[0].toInt());
            set(QByteArray("vqos[0].") + k + ".minRequiredFecPackets", more[1].toInt());
        }
    }
    set("video[0].minQp", hevc && !a.deep ? 15 : 14);
    set("vqos[0].drc.minAdaptiveQpThreshold", hevc ? 36 : 39);
    set("vqos[0].drc.qpMaxResThresholdAdj", hevc ? 4 : 6);
    set("vqos[0].grc.minAdaptiveQpThreshold", hevc ? 36 : 39);
    set("vqos[0].grc.qpMaxResThresholdAdj", hevc ? 2 : 4);
    set("vqos[0].dfc.qpMinUpperLimit", hevc ? 34 : 39);
    set("vqos[0].dfc.qpMaxResThresholdAdj", hevc ? 4 : 6);
    // Without the number the rig itself gave, 4K stays under 100 fps.
    set("video[0].videoSplitEncodeStripsPerFrame", a.strips.isEmpty() ? QByteArray("64") : a.strips);
    set("video[0].bitDepth", a.deep ? 10 : 8);
    set("video[0].chromaFormat", a.chroma);
    set("video[0].dynamicRangeMode", 0);
    set("video[0].encoderCscMode", 3);
    set("video[0].encoderHdrCscMode", 4);
    set("video[0].dx9EnableHdr", 0);
    // The ceiling is well above where it starts, so that a moment of loss is made up for again.
    set("video[0].initialBitrateKbps", a.kbps);
    set("video[0].initialPeakBitrateKbps", a.kbps);
    set("vqos[0].bw.maximumBitrateKbps", std::max(100000, a.kbps * 2));
    if (a.audioChannels > 2) {
        set("audio.surround.enable", 1);
        set("audio.surround.numChannels", a.audioChannels);
        set("audio.surround.channelMask", a.audioChannels == 8 ? 0x63f : 0x3f);
    }

    set("runtime.videoSrtp", 1);
    set("runtime.encryptionKey", QByteArray(reinterpret_cast<const char*>(a.key.data()), qsizetype(a.key.size())).toHex().toUpper());
    set("runtime.encryptionKeyId", a.keyId);
    set("general.iceUserNameFragmentV2", a.user);
    set("general.icePasswordV2", a.password);
    set("general.clientPorts.localAddress", a.localAddress);
    for (const char* k : {"video", "audio", "mic", "control", "bundle", "session"}) set(QByteArray("general.clientPorts.") + k, 0);
    set("general.clientBundlePort", a.bundlePort);
    set("general.nativeRtcOnBundlePort", 1);
    set("general.rtcVideoOnNativeBundle", 0); // the pictures have a socket of their own
    set("general.rtcAudioOnNativeBundle", 1);
    set("general.rtcMicOnNativeBundle", 0);
    set("general.rtcDataChannelOnNativeBundle", 1);
    set("general.enableUnifiedSocket", a.shared ? 1 : 0);
    set("general.rtcpOnSctp", 1);
    set("general.dtlsFingerprintV2", a.fingerprint);
    const auto text = [](const std::string& s) { return QByteArray::fromStdString(s); };
    lines << "a=ice-options:trickle" << "a=ice-ufrag:" + text(a.user) << "a=ice-pwd:" + text(a.password)
          << "a=fingerprint:sha-256 " + text(a.fingerprint) << "a=setup:actpass"
          << "a=candidate:1 1 udp 2122260223 " + text(a.localAddress) + ' ' + QByteArray::number(a.bundlePort) + " typ host"
          << "t=0 0" << "m=video " + QByteArray::number(a.videoPort) << "c=IN IP4 0.0.0.0" << "i=DeviceString, DeviceName" << "";
    return lines.join("\r\n");
}

} // namespace kumori::nvst
