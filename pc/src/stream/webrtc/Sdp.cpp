#include "stream/webrtc/Sdp.h"

#include <QRegularExpression>

#include <algorithm>

namespace kumori::sdp {

using namespace Qt::StringLiterals;

static QStringList linesOf(const QString& sdp)
{
    auto l = QString(sdp).replace(u"\r\n"_s, u"\n"_s).split(u'\n');
    while (!l.isEmpty() && l.last().isEmpty()) l.removeLast();
    return l;
}

static QString joined(const QStringList& l) { return l.join(u"\r\n"_s) + u"\r\n"_s; }

static std::optional<Codec> codecOf(QStringView line)
{
    const auto name = line.mid(line.indexOf(u' ') + 1).split(u'/').first().toString().toUpper();
    if (name == u"H264") return Codec::H264;
    if (name == u"H265" || name == u"HEVC") return Codec::Hevc;
    if (name == u"AV1") return Codec::Av1;
    return std::nullopt;
}

static int payloadOf(QStringView line)
{
    const auto rest = line.mid(line.indexOf(u':') + 1);
    const auto end = rest.indexOf(u' ');
    bool ok = false;
    const int pt = (end < 0 ? rest : rest.first(end)).toInt(&ok);
    return ok ? pt : -1;
}

QString publicIp(const QString& host)
{
    static const QRegularExpression plain(u"^\\d{1,3}(\\.\\d{1,3}){3}$"_s), dashed(u"^\\d{1,3}(-\\d{1,3}){3}$"_s);
    if (plain.match(host).hasMatch()) return host;
    const QString first = host.section(u'.', 0, 0);
    return dashed.match(first).hasMatch() ? QString(first).replace(u'-', u'.') : QString();
}

QString value(const QString& sdp, const QString& prefix)
{
    for (const auto& l : linesOf(sdp)) if (l.startsWith(prefix)) return l.mid(prefix.size()).trimmed();
    return {};
}

QSet<int> offeredCodecs(const QString& offer)
{
    QSet<int> out;
    bool video = false;
    for (const auto& l : linesOf(offer)) {
        if (l.startsWith(u"m=")) video = l.startsWith(u"m=video");
        if (!video || !l.startsWith(u"a=rtpmap:")) continue;
        if (const auto c = codecOf(l)) out.insert(int(*c));
    }
    return out;
}

Offer prepare(const QString& raw, const QString& server, Codec codec)
{
    Offer o;
    o.codec = codec;
    QString text = raw;
    // The rig writes 0.0.0.0 where its address belongs.
    if (const QString ip = publicIp(server); !ip.isEmpty()) {
        static const QRegularExpression candidate(u"(a=candidate:\\S+\\s+\\d+\\s+\\w+\\s+\\d+\\s+)0\\.0\\.0\\.0(\\s+)"_s);
        text.replace(u"c=IN IP4 0.0.0.0"_s, u"c=IN IP4 "_s + ip);
        text.replace(candidate, u"\\1%1\\2"_s.arg(ip));
    }
    const auto all = linesOf(text);
    bool video = false, audio = false;
    QHash<int, int> resendFor;
    QSet<int> resends;
    static const QRegularExpression apt(u"apt=(\\d+)"_s);
    for (const auto& l : all) {
        if (l.startsWith(u"m=")) {
            video = l.startsWith(u"m=video");
            audio = l.startsWith(u"m=audio");
        }
        if (audio && l.startsWith(u"a=rtpmap:") && l.contains(u"opus"_s, Qt::CaseInsensitive) && o.audioPayload < 0) o.audioPayload = payloadOf(l);
        if (l.startsWith(u"a=ri.partialReliableThresholdMs:"_s, Qt::CaseInsensitive)) {
            if (const int ms = l.section(u':', 1).trimmed().toInt(); ms > 0) o.partialMs = ms;
        }
        if (l.startsWith(u"a=ice-ufrag:") && o.ufrag.isEmpty()) o.ufrag = l.mid(12).trimmed();
        if (!video) continue;
        if (l.startsWith(u"a=rtpmap:")) {
            if (codecOf(l) == codec && o.payload < 0) o.payload = payloadOf(l);
            if (l.contains(u" rtx/"_s, Qt::CaseInsensitive)) resends.insert(payloadOf(l));
        } else if (l.startsWith(u"a=fmtp:")) {
            if (const auto m = apt.match(l); m.hasMatch()) resendFor[m.captured(1).toInt()] = payloadOf(l);
        } else if (l.startsWith(u"a=extmap:") && l.contains(u"transport-wide-cc"_s)) {
            o.feedbackExtension = QStringView(l).mid(9).split(u' ').first().split(u'/').first().toInt();
        } else if (l.startsWith(u"a=rtcp-fb:") && l.contains(u"goog-remb"_s)) {
            o.wantsBitrate = true;
        }
    }
    if (const int r = resendFor.value(o.payload, -1); resends.contains(r)) o.resend = r;

    // Only one codec stays in the video section, so the answer cannot settle on another. Sound is
    // Opus alone for the same reason.
    QStringList out;
    video = audio = false;
    for (const auto& l : all) {
        if (l.startsWith(u"m=")) {
            video = l.startsWith(u"m=video");
            audio = l.startsWith(u"m=audio") && l.split(u' ').contains(QString::number(o.audioPayload));
        }
        if (audio && l.startsWith(u"m=audio")) {
            out << l.split(u' ').mid(0, 3).join(u' ') + u" %1"_s.arg(o.audioPayload);
            continue;
        }
        if (audio && (l.startsWith(u"a=rtpmap:") || l.startsWith(u"a=fmtp:") || l.startsWith(u"a=rtcp-fb:")) && !l.startsWith(u"a=rtcp-fb:* ") && payloadOf(l) != o.audioPayload) continue;
        if (video && o.payload >= 0) {
            if (l.startsWith(u"m=video")) {
                auto parts = l.split(u' ').mid(0, 3);
                parts << QString::number(o.payload);
                if (o.resend >= 0) parts << QString::number(o.resend);
                out << parts.join(u' ');
                continue;
            }
            const bool perCodec = l.startsWith(u"a=rtpmap:") || l.startsWith(u"a=fmtp:") || l.startsWith(u"a=rtcp-fb:");
            if (perCodec && !l.startsWith(u"a=rtcp-fb:* ")) {
                const int pt = payloadOf(l);
                if (pt != o.payload && pt != o.resend) continue;
            }
        }
        out << l;
    }
    o.text = joined(out);
    return o;
}

QString answer(const QString& sdp, int videoKbps)
{
    const auto all = linesOf(sdp);
    QStringList out;
    for (qsizetype i = 0; i < all.size(); ++i) {
        const auto& l = all[i];
        out << (l.startsWith(u"a=fmtp:") && l.contains(u"minptime="_s) && !l.contains(u"stereo=1"_s) ? l + u";stereo=1"_s : l);
        const bool video = l.startsWith(u"m=video");
        if ((video || l.startsWith(u"m=audio")) && !(i + 1 < all.size() && all[i + 1].startsWith(u"b="))) out << u"b=AS:%1"_s.arg(video ? videoKbps : 128);
    }
    return joined(out);
}

QString companion(const Mode& m, int kbps, Codec codec, int partialMs, const QString& answer)
{
    const bool av1 = codec == Codec::Av1;
    const int least = std::min(kbps, std::max(20000, kbps * 35 / 100)), first = std::max(least, kbps * 70 / 100);
    QString s = u"v=0\no=SdpTest test_id_13 14 IN IPv4 127.0.0.1\ns=-\nt=0 0\n"_s;
    const auto a = [&s](const char* key, const auto& v) { s += u"a=%1:%2\n"_s.arg(QLatin1String(key)).arg(v); };
    a("general.icePassword", value(answer, u"a=ice-pwd:"_s));
    a("general.iceUserNameFragment", value(answer, u"a=ice-ufrag:"_s));
    a("general.dtlsFingerprint", value(answer, u"a=fingerprint:sha-256 "_s));
    s += u"m=video 0 RTP/AVP\n"_s;
    a("msid", u"fbc-video-0"_s);
    // Repair packets: a little always, more while packets go missing.
    a("vqos.fec.rateDropWindow", 10);
    a("vqos.fec.minRequiredFecPackets", 2);
    a("vqos.fec.repairMinPercent", 5);
    a("vqos.fec.repairPercent", 5);
    a("vqos.fec.repairMaxPercent", 35);
    // The size stays what was asked for whatever the network does. The bitrate gives way instead.
    a("vqos.drc.enable", 0);
    a("vqos.dfc.enable", 0);
    a("vqos.resControl.cpmRtc.featureMask", 0);
    a("vqos.resControl.cpmRtc.enable", 0);
    a("vqos.resControl.cpmRtc.minResolutionPercent", 100);
    a("vqos.resControl.cpmRtc.resolutionChangeHoldonMs", 999999);
    a("video.dx9EnableNv12", 1);
    a("video.dx9EnableHdr", 1);
    // On, this seems to keep a still picture coarser than the bitrate allows.
    a("vqos.resControl.qp.qpg.featureSetting", 0);
    a("bwe.useOwdCongestionControl", 1);
    a("vqos.bw.txRxLag.minFeedbackTxDeltaMs", 200);
    a("vqos.drc.bitrateIirFilterFactor", 18);
    a("vqos.drc.iirFilterFactor", 100);
    a("vqos.drc.qpMaxResThresholdAdj", av1 ? 20 : 4);
    a("vqos.grc.qpMaxResThresholdAdj", av1 ? 20 : 4);
    // The game keeps its full rate when the window is not in front.
    a("vqos.adjustStreamingFpsDuringOutOfFocus", 1);
    a("vqos.resControl.cpmRtc.ignoreOutOfFocusWindowState", 1);
    a("vqos.resControl.perfHistory.rtcIgnoreOutOfFocusWindowState", 1);
    a("video.packetSize", 1140);
    a("video.enableRtpNack", 1);
    a("video.rtpNackQueueLength", 1024);
    a("video.rtpNackQueueMaxPackets", 512);
    a("video.rtpNackMaxPacketCount", 25);
    a("packetPacing.minNumPacketsPerGroup", 15);
    a("packetPacing.numGroups", m.fps >= 120 ? 3 : 5);
    a("packetPacing.maxDelayUs", 1000);
    a("packetPacing.minNumPacketsFrame", 10);
    if (m.fps >= 90) {
        a("bwe.iirFilterFactor", 8);
        a("video.encoderFeatureSetting", 47);
        a("video.encoderPreset", 6);
        a("vqos.resControl.cpmRtc.badNwSkipFramesCount", 600);
        a("vqos.resControl.cpmRtc.decodeTimeThresholdMs", 9);
        a("video.fbcDynamicFpsGrabTimeoutMs", m.fps >= 120 ? 6 : 18);
        a("vqos.resControl.cpmRtc.serverResolutionUpdateCoolDownCount", m.fps >= 120 ? 6000 : 12000);
    }
    if (av1) {
        for (const char* k : {"drc", "grc"}) {
            const auto p = [&](const char* key, int v) { a(QByteArray("vqos.").append(k).append('.').append(key).constData(), v); };
            p("minQpHeadroom", 20);
            p("lowerQpThreshold", 100);
            p("upperQpThreshold", 200);
            p("minAdaptiveQpThreshold", 180);
            p("qpCodecThresholdAdj", 0);
        }
        a("vqos.dfc.minQpHeadroom", 20);
        a("vqos.dfc.qpLowerLimit", 100);
        a("vqos.dfc.qpMaxUpperLimit", 200);
        a("vqos.dfc.qpMinUpperLimit", 180);
        a("vqos.dfc.qpMaxResThresholdAdj", 20);
        a("vqos.dfc.qpCodecThresholdAdj", 0);
        a("video.minQp", 14); // as NVIDIA's PC app; lower is finer
        a("video.enableAv1RcPrecisionFactor", 1);
    }
    a("video.clientViewportWd", m.width);
    a("video.clientViewportHt", m.height);
    a("video.maxFPS", m.fps);
    a("video.initialBitrateKbps", first);
    a("video.initialPeakBitrateKbps", kbps);
    a("vqos.bw.maximumBitrateKbps", kbps);
    a("vqos.bw.minimumBitrateKbps", least);
    a("vqos.bw.peakBitrateKbps", kbps);
    a("vqos.bw.serverPeakBitrateKbps", kbps);
    a("vqos.bw.enableBandwidthEstimation", 1);
    a("vqos.bw.disableBitrateLimit", 0);
    a("vqos.grc.maximumBitrateKbps", kbps);
    a("vqos.grc.enable", 0);
    a("video.maxNumReferenceFrames", 4);
    a("video.mapRtpTimestampsToFrames", 1);
    a("video.encoderCscMode", 3);
    a("video.dynamicRangeMode", 0);
    a("video.bitDepth", 8);
    a("video.scalingFeature1", av1 ? 1 : 0);
    a("video.prefilterParams.prefilterModel", 0);
    s += u"m=audio 0 RTP/AVP\na=msid:audio\nm=mic 0 RTP/AVP\na=msid:mic\na=rtpmap:0 PCMU/8000\n"_s;
    s += u"m=application 0 RTP/AVP\na=msid:input_1\na=ri.partialReliableThresholdMs:%1\n"_s.arg(partialMs);
    return s;
}

QString insisted(const QString& companion, const QString& overrides)
{
    // Only what the encoder does by itself. Others ask for reports that Kumori does not send.
    static const QRegularExpression wanted(u"^(video|vqos)(?:\\[0\\])?\\.((?:adaptiveQuantization|qpDelta)\\.\\w+|enableAv1RcPrecisionFactor|videoSplitEncodeStripsPerFrame): *(\\d{1,9})$"_s);
    QStringList lines = companion.split(u'\n');
    const auto top = lines.indexOf(u"a=msid:fbc-video-0"_s);
    if (top < 0) return companion;
    for (const auto& l : linesOf(overrides)) {
        const auto m = wanted.match(l.startsWith(u"a=") ? l.mid(2).trimmed() : l.trimmed());
        if (!m.hasMatch()) continue;
        const QString key = u"a=%1.%2:"_s.arg(m.captured(1), m.captured(2));
        const auto ours = std::ranges::find_if(lines, [&](const QString& x) { return x.startsWith(key); });
        if (ours != lines.end()) *ours = key + m.captured(3);
        else lines.insert(top + 1, key + m.captured(3));
    }
    return lines.join(u'\n');
}

} // namespace kumori::sdp
