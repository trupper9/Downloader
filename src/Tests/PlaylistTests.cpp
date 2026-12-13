#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>

#include <bcrypt.h>

#include "Check.h"
#include "Playlist.h"
#include "StreamCrypto.h"

#pragma comment(lib, "bcrypt.lib")

// Video streams: HLS and DASH turned into pieces to fetch, and the AES-128 that protects HLS segments.

namespace {

constexpr std::wstring_view MASTER_URL = L"https://example.com/videos/show/master.m3u8";
constexpr std::wstring_view MEDIA_URL = L"https://example.com/a/b/media.m3u8";
constexpr std::wstring_view MPD_URL = L"https://example.com/dash/manifest.mpd";
constexpr int HEX_LETTER_OFFSET = 10;
constexpr unsigned BITS_PER_HEX_DIGIT = 4;

bool hasRange(const dl::StreamPiece& piece, uint64_t first, uint64_t last)
{
    return piece.range.has_value() && piece.range->first == first && piece.range->last == last;
}

uint8_t hexDigit(char c)
{
    if (c >= 'a') {
        return static_cast<uint8_t>(c - 'a' + HEX_LETTER_OFFSET);
    }

    return static_cast<uint8_t>(c - '0');
}

std::vector<uint8_t> fromHex(std::string_view hex)
{
    std::vector<uint8_t> bytes;

    for (size_t i = 0; i + 1 < hex.size(); i += 2) {
        bytes.push_back(static_cast<uint8_t>((hexDigit(hex.at(i)) << BITS_PER_HEX_DIGIT) | hexDigit(hex.at(i + 1))));
    }

    return bytes;
}

dl::StreamIv blockFromHex(std::string_view hex)
{
    dl::StreamIv block{};
    const std::vector<uint8_t> bytes = fromHex(hex);
    std::ranges::copy(bytes, block.begin());

    return block;
}

// The test's own encryption, with padding, to check the decryption against.
std::vector<uint8_t> encryptWithPadding(std::vector<uint8_t> plain, dl::StreamIv key, dl::StreamIv iv)
{
    BCRYPT_KEY_HANDLE handle = nullptr;
    BCryptGenerateSymmetricKey(BCRYPT_AES_CBC_ALG_HANDLE, &handle, nullptr, 0, key.data(),
                               static_cast<ULONG>(key.size()), 0);
    std::vector<uint8_t> cipher(plain.size() + dl::AES_BLOCK_BYTES);
    ULONG written = 0;
    BCryptEncrypt(handle, plain.data(), static_cast<ULONG>(plain.size()), nullptr, iv.data(),
                  static_cast<ULONG>(iv.size()), cipher.data(), static_cast<ULONG>(cipher.size()), &written,
                  BCRYPT_BLOCK_PADDING);
    BCryptDestroyKey(handle);
    cipher.resize(written);

    return cipher;
}

constexpr std::string_view MASTER = "#EXTM3U\r\n"
                                    "#EXT-X-VERSION:4\r\n"
                                    "#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"aac\",LANGUAGE=\"en\",NAME=\"English, main\","
                                    "DEFAULT=YES,URI=\"audio/en.m3u8\"\r\n"
                                    "#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"aac\",LANGUAGE=\"pt\",NAME=\"Português\","
                                    "URI=\"audio/pt.m3u8\"\r\n"
                                    "#EXT-X-MEDIA:TYPE=SUBTITLES,GROUP-ID=\"subs\",NAME=\"en\",URI=\"subs/en.m3u8\"\r\n"
                                    "#EXT-X-STREAM-INF:BANDWIDTH=1280000,RESOLUTION=640x360,"
                                    "CODECS=\"avc1.4d401e,mp4a.40.2\",AUDIO=\"aac\"\r\n"
                                    "low/index.m3u8\r\n"
                                    "#EXT-X-I-FRAME-STREAM-INF:BANDWIDTH=86000,URI=\"iframe.m3u8\"\r\n"
                                    "#EXT-X-STREAM-INF:BANDWIDTH=5000000,RESOLUTION=1920x1080,"
                                    "CODECS=\"avc1.640028,mp4a.40.2\",AUDIO=\"aac\"\r\n"
                                    "https://cdn.example.com/hi/index.m3u8\r\n"
                                    "#EXT-X-STREAM-INF:BANDWIDTH=3000000,RESOLUTION=1280x720\r\n"
                                    "/mid/index.m3u8?token=1\r\n"
                                    "#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720\r\n"
                                    "../alt/./720.m3u8\r\n";

constexpr std::string_view MEDIA = R"(#EXTM3U
#EXT-X-VERSION:4
#EXT-X-TARGETDURATION:10
#EXT-X-MEDIA-SEQUENCE:7
#EXT-X-KEY:METHOD=AES-128,URI="key1.bin",IV=0x000102030405060708090a0b0c0d0e0f
#EXTINF:9.5,
#EXT-X-BYTERANGE:1000@0
seg.ts
#EXTINF:10.0,title, with comma
#EXT-X-BYTERANGE:500
seg.ts
#EXT-X-DISCONTINUITY
#EXT-X-KEY:METHOD=AES-128,URI="//keys.example.com/k2"
#EXTINF:4.25,
../other/seg3.ts?x=1
#EXT-X-KEY:METHOD=NONE
#EXTINF:1,
seg4.ts
#EXT-X-ENDLIST
)";

constexpr std::string_view FMP4_LIVE = R"(#EXTM3U
#EXT-X-MAP:URI="init.mp4",BYTERANGE="720@0"
#EXTINF:2.0,
./chunk1.m4s
#EXTINF:2.0,
/live/chunk2.m4s
)";

constexpr std::string_view DASH_TEMPLATES = R"(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" type="static" mediaPresentationDuration="PT8S">
  <Period>
    <AdaptationSet mimeType="video/mp4" codecs="avc1.64001f">
      <SegmentTemplate timescale="1000" startNumber="3" initialization="$RepresentationID$/init.mp4"
                       media="$RepresentationID$/$Time$_$Number%05d$.m4s">
        <SegmentTimeline>
          <S t="0" d="2000" r="2"/>
          <S d="1500"/>
        </SegmentTimeline>
      </SegmentTemplate>
      <Representation id="v720" bandwidth="3000000" width="1280" height="720"/>
      <Representation id="v1080" bandwidth="6000000" width="1920" height="1080"/>
    </AdaptationSet>
    <AdaptationSet mimeType="audio/mp4" lang="en" id="a1">
      <Role schemeIdUri="urn:mpeg:dash:role:2011" value="main"/>
      <SegmentTemplate timescale="48000" duration="96000" media="audio/$Number$.m4s" initialization="audio/init.mp4"/>
      <Representation id="aud" bandwidth="128000"/>
    </AdaptationSet>
    <AdaptationSet contentType="text" mimeType="application/ttml+xml">
      <Representation id="sub" bandwidth="1000"/>
    </AdaptationSet>
  </Period>
</MPD>
)";

constexpr std::string_view DASH_LISTS = R"(<MPD mediaPresentationDuration="PT6S">
  <BaseURL>https://cdn.example.com/root/</BaseURL>
  <Period>
    <BaseURL>period1/</BaseURL>
    <AdaptationSet mimeType="video/mp4">
      <BaseURL>video/</BaseURL>
      <Representation id="r1" bandwidth="1000000" height="480">
        <BaseURL>r1/</BaseURL>
        <SegmentList timescale="1" duration="3">
          <Initialization sourceURL="init.mp4" range="0-499"/>
          <SegmentURL media="s1.m4s"/>
          <SegmentURL media="../shared/s2.m4s" mediaRange="100-199"/>
        </SegmentList>
      </Representation>
      <Representation id="r2" bandwidth="2000000" height="720">
        <BaseURL>https://other.example.com/full.mp4</BaseURL>
        <SegmentBase indexRange="800-1000"><Initialization range="0-799"/></SegmentBase>
      </Representation>
    </AdaptationSet>
  </Period>
</MPD>
)";

// As FFmpeg writes it: mimeType only on the Representation, tabs, a timeline per Representation.
constexpr std::string_view DASH_FFMPEG = R"(<?xml version="1.0" encoding="utf-8"?>
<MPD xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance"
	xmlns="urn:mpeg:dash:schema:mpd:2011"
	xmlns:xlink="http://www.w3.org/1999/xlink"
	xsi:schemaLocation="urn:mpeg:DASH:schema:MPD:2011 http://standards.iso.org/ittf/PubliclyAvailableStandards/MPEG-DASH_schema_files/DASH-MPD.xsd"
	profiles="urn:mpeg:dash:profile:isoff-live:2011"
	type="static"
	mediaPresentationDuration="PT6.0S"
	maxSegmentDuration="PT2.0S"
	minBufferTime="PT4.0S">
	<ProgramInformation>
	</ProgramInformation>
	<ServiceDescription id="0">
	</ServiceDescription>
	<Period id="0" start="PT0.0S">
		<AdaptationSet id="0" contentType="video" startWithSAP="1" segmentAlignment="true" bitstreamSwitching="true" frameRate="25/1" maxWidth="320" maxHeight="240" par="4:3" lang="und">
			<Representation id="0" mimeType="video/mp4" codecs="avc1.64000d" bandwidth="44389" width="320" height="240" sar="1:1">
				<SegmentTemplate timescale="12800" initialization="init-stream$RepresentationID$.m4s" media="chunk-stream$RepresentationID$-$Number%05d$.m4s" startNumber="1">
					<SegmentTimeline>
						<S t="0" d="25600" r="2" />
					</SegmentTimeline>
				</SegmentTemplate>
			</Representation>
		</AdaptationSet>
		<AdaptationSet id="1" contentType="audio" startWithSAP="1" segmentAlignment="true" bitstreamSwitching="true" lang="und">
			<Representation id="1" mimeType="audio/mp4" codecs="mp4a.40.2" bandwidth="61480" audioSamplingRate="44100">
				<AudioChannelConfiguration schemeIdUri="urn:mpeg:dash:23003:3:audio_channel_configuration:2011" value="1" />
				<SegmentTemplate timescale="44100" initialization="init-stream$RepresentationID$.m4s" media="chunk-stream$RepresentationID$-$Number%05d$.m4s" startNumber="1">
					<SegmentTimeline>
						<S t="0" d="84992" />
						<S d="88064" />
						<S d="89088" />
						<S d="3072" />
					</SegmentTimeline>
				</SegmentTemplate>
			</Representation>
		</AdaptationSet>
	</Period>
</MPD>
)";

} // namespace

TEST_CASE(hlsMasterVariantsSortedBestFirst)
{
    const dl::StreamInfo info = dl::parseHlsMaster(MASTER, std::wstring(MASTER_URL));

    CHECK(dl::isHlsText(MASTER));
    CHECK(dl::isHlsMaster(MASTER));
    CHECK(!info.isLive);
    CHECK(!info.drm);
    CHECK_EQ(info.variants.size(), size_t{4});

    CHECK_EQ(info.variants.at(0).url, L"https://cdn.example.com/hi/index.m3u8");
    CHECK_EQ(info.variants.at(0).height, 1080);
    CHECK_EQ(info.variants.at(0).width, 1920);
    CHECK_EQ(info.variants.at(0).codecs, L"avc1.640028,mp4a.40.2");
    CHECK_EQ(info.variants.at(0).audioGroup, L"aac");
    CHECK_EQ(info.variants.at(1).url, L"https://example.com/mid/index.m3u8?token=1");
    CHECK_EQ(info.variants.at(1).bandwidth, uint64_t{3000000});
    CHECK_EQ(info.variants.at(2).url, L"https://example.com/videos/alt/720.m3u8");
    CHECK_EQ(info.variants.at(3).url, L"https://example.com/videos/show/low/index.m3u8");
    CHECK_EQ(info.variants.at(3).height, 360);
}

TEST_CASE(hlsMasterAudioRenditions)
{
    const dl::StreamInfo info = dl::parseHlsMaster(MASTER, std::wstring(MASTER_URL));

    CHECK_EQ(info.audios.size(), size_t{2});
    CHECK_EQ(info.audios.at(0).url, L"https://example.com/videos/show/audio/en.m3u8");
    CHECK_EQ(info.audios.at(0).groupId, L"aac");
    CHECK_EQ(info.audios.at(0).language, L"en");
    CHECK_EQ(info.audios.at(0).name, L"English, main");
    CHECK(info.audios.at(0).isDefault);
    CHECK_EQ(info.audios.at(1).name, L"Português");
    CHECK(!info.audios.at(1).isDefault);
}

TEST_CASE(hlsMediaRangesKeysAndSequence)
{
    const dl::StreamTrack track = dl::parseHlsMedia(MEDIA, std::wstring(MEDIA_URL));

    CHECK(!dl::isHlsMaster(MEDIA));
    CHECK_EQ(track.pieces.size(), size_t{4});
    CHECK(!track.init.has_value());
    CHECK(!track.fragmentedMp4);
    CHECK(!track.isLive);
    CHECK(!track.drm);
    CHECK_EQ(track.durationSeconds, 24.75);

    const dl::StreamPiece& first = track.pieces.at(0);
    CHECK_EQ(first.url, L"https://example.com/a/b/seg.ts");
    CHECK(hasRange(first, 0, 999));
    CHECK_EQ(first.keyUrl, L"https://example.com/a/b/key1.bin");
    CHECK(first.iv.has_value());
    CHECK_EQ(static_cast<int>(first.iv.value_or(dl::StreamIv{}).at(15)), 0x0F);
    CHECK_EQ(static_cast<int>(first.iv.value_or(dl::StreamIv{}).at(1)), 0x01);
    CHECK_EQ(first.sequence, uint64_t{7});

    // No offset: the range starts where the previous one ended.
    CHECK(hasRange(track.pieces.at(1), 1000, 1499));
    CHECK_EQ(track.pieces.at(1).sequence, uint64_t{8});

    const dl::StreamPiece& third = track.pieces.at(2);
    CHECK_EQ(third.url, L"https://example.com/a/other/seg3.ts?x=1");
    CHECK_EQ(third.keyUrl, L"https://keys.example.com/k2");
    CHECK(!third.iv.has_value());
    CHECK(!third.range.has_value());

    CHECK_EQ(track.pieces.at(3).keyUrl, L"");
    CHECK_EQ(track.pieces.at(3).sequence, uint64_t{10});
}

TEST_CASE(hlsMediaFragmentedMp4AndLive)
{
    const dl::StreamTrack track = dl::parseHlsMedia(FMP4_LIVE, std::wstring(MEDIA_URL));

    CHECK(track.init.has_value());
    CHECK_EQ(track.init.value_or(dl::StreamPiece{}).url, L"https://example.com/a/b/init.mp4");
    CHECK(hasRange(track.init.value_or(dl::StreamPiece{}), 0, 719));
    CHECK(track.fragmentedMp4);
    CHECK(track.isLive);
    CHECK_EQ(track.pieces.size(), size_t{2});
    CHECK_EQ(track.pieces.at(0).url, L"https://example.com/a/b/chunk1.m4s");
    CHECK_EQ(track.pieces.at(1).url, L"https://example.com/live/chunk2.m4s");

    // Given straight to parseHlsMaster, a media playlist is its own single variant.
    const dl::StreamInfo info = dl::parseHlsMaster(FMP4_LIVE, std::wstring(MEDIA_URL));
    CHECK_EQ(info.variants.size(), size_t{1});
    CHECK_EQ(info.variants.at(0).url, std::wstring(MEDIA_URL));
    CHECK(info.isLive);
}

TEST_CASE(hlsDrmIsDetected)
{
    constexpr std::string_view SAMPLE_AES = "#EXTM3U\n#EXT-X-KEY:METHOD=SAMPLE-AES,URI=\"skd://k\","
                                            "KEYFORMAT=\"com.apple.streamingkeydelivery\"\n#EXTINF:2,\na.ts\n";
    constexpr std::string_view WIDEVINE = "#EXTM3U\n#EXT-X-KEY:METHOD=AES-128,URI=\"data:x\","
                                          "KEYFORMAT=\"urn:uuid:edef8ba9-79d6-4ace-a3c8-27dcd51d21ed\"\na.ts\n";
    constexpr std::string_view SESSION = "#EXTM3U\n#EXT-X-SESSION-KEY:METHOD=SAMPLE-AES-CTR,URI=\"k\"\n"
                                         "#EXT-X-STREAM-INF:BANDWIDTH=1\nv.m3u8\n";
    constexpr std::string_view IDENTITY = "#EXTM3U\n#EXT-X-KEY:METHOD=AES-128,URI=\"k\",KEYFORMAT=\"identity\"\na.ts\n";

    CHECK(dl::parseHlsMedia(SAMPLE_AES, std::wstring(MEDIA_URL)).drm);
    CHECK(dl::parseHlsMaster(SAMPLE_AES, std::wstring(MEDIA_URL)).drm);
    CHECK(dl::parseHlsMedia(WIDEVINE, std::wstring(MEDIA_URL)).drm);
    CHECK(dl::parseHlsMaster(SESSION, std::wstring(MASTER_URL)).drm);
    CHECK(!dl::parseHlsMedia(IDENTITY, std::wstring(MEDIA_URL)).drm);
}

TEST_CASE(hlsGarbageGivesNothingOrSkipsBadValues)
{
    CHECK(!dl::isHlsText("<html>not a playlist</html>"));
    CHECK(dl::isHlsText("\xEF\xBB\xBF  \r\n#EXTM3U\n"));
    CHECK(dl::parseHlsMedia("<html>#EXTINF:1,\na.ts</html>", std::wstring(MEDIA_URL)).pieces.empty());
    CHECK(dl::parseHlsMaster("", std::wstring(MASTER_URL)).variants.empty());
    CHECK(dl::parseHlsMedia("#EXTM3U", std::wstring(MEDIA_URL)).pieces.empty());

    constexpr std::string_view BROKEN =
        "#EXTM3U\n#EXTINF:abc,\n#EXT-X-BYTERANGE:18446744073709551615@18446744073709551615\n"
        "#EXT-X-KEY:METHOD=AES-128,IV=0xZZ,URI=\"k\n"
        "#EXT-X-MEDIA-SEQUENCE:-5\n#EXT-X-STREAM-INF\nseg.ts\n=,=,\"\n";
    const dl::StreamTrack track = dl::parseHlsMedia(BROKEN, std::wstring(MEDIA_URL));
    CHECK_EQ(track.pieces.size(), size_t{2});
    CHECK(!track.pieces.at(0).range.has_value());
    CHECK(!track.pieces.at(0).iv.has_value());
    CHECK_EQ(track.durationSeconds, 0.0);

    // A line longer than the limit is skipped instead of copied.
    const std::string huge = "#EXTM3U\n" + std::string(100000, 'a') + "\nb.ts\n";
    const dl::StreamTrack hugeTrack = dl::parseHlsMedia(huge, std::wstring(MEDIA_URL));
    CHECK_EQ(hugeTrack.pieces.size(), size_t{1});
}

TEST_CASE(hlsUrlsResolveLikeRfc3986)
{
    constexpr std::string_view LIST = "#EXTM3U\n"
                                      "https://cdn.b.com/x/../y/a.ts\n"
                                      "//cdn.c.com/b.ts\n"
                                      "/root/c.ts\n"
                                      "../../d.ts\n"
                                      "../../../../e.ts\n"
                                      "./f/./g.ts\n"
                                      "?only=query\n";
    const dl::StreamTrack track = dl::parseHlsMedia(LIST, L"https://a.com:8443/p/q/r.m3u8?token=1#frag");

    CHECK_EQ(track.pieces.size(), size_t{7});
    CHECK_EQ(track.pieces.at(0).url, L"https://cdn.b.com/y/a.ts");
    CHECK_EQ(track.pieces.at(1).url, L"https://cdn.c.com/b.ts");
    CHECK_EQ(track.pieces.at(2).url, L"https://a.com:8443/root/c.ts");
    CHECK_EQ(track.pieces.at(3).url, L"https://a.com:8443/d.ts");
    CHECK_EQ(track.pieces.at(4).url, L"https://a.com:8443/e.ts");
    CHECK_EQ(track.pieces.at(5).url, L"https://a.com:8443/p/q/f/g.ts");
    CHECK_EQ(track.pieces.at(6).url, L"https://a.com:8443/p/q/r.m3u8?only=query");
}

TEST_CASE(streamKindFromTypeOrPath)
{
    CHECK(dl::streamKindOf(L"https://x.com/a.m3u8?t=1", L"") == dl::StreamKind::Hls);
    CHECK(dl::streamKindOf(L"https://x.com/a.MPD", L"application/octet-stream") == dl::StreamKind::Dash);
    CHECK(dl::streamKindOf(L"https://x.com/a", L"Application/vnd.apple.mpegurl; charset=utf-8") == dl::StreamKind::Hls);
    CHECK(dl::streamKindOf(L"https://x.com/manifest", L"application/dash+xml") == dl::StreamKind::Dash);
    CHECK(!dl::streamKindOf(L"https://x.com/play?f=a.m3u8", L"text/html").has_value());
    CHECK(!dl::streamKindOf(L"https://x.com/v.mp4", L"video/mp4").has_value());
}

TEST_CASE(variantLabels)
{
    CHECK_EQ(dl::variantLabel(dl::StreamVariant{.height = 1080}), L"1080p");
    CHECK_EQ(dl::variantLabel(dl::StreamVariant{.bandwidth = 2500000}), L"2.5 Mbps");
    CHECK_EQ(dl::variantLabel(dl::StreamVariant{.bandwidth = 96000}), L"96 kbps");
    CHECK_EQ(dl::variantLabel(dl::StreamVariant{}), L"");
}

TEST_CASE(dashManifestVariantsAndAudio)
{
    const dl::StreamInfo info = dl::parseDashManifest(DASH_TEMPLATES, std::wstring(MPD_URL));

    CHECK(info.kind == dl::StreamKind::Dash);
    CHECK(!info.isLive);
    CHECK(!info.drm);
    CHECK_EQ(info.variants.size(), size_t{2});
    CHECK_EQ(info.variants.at(0).id, L"v1080");
    CHECK_EQ(info.variants.at(0).height, 1080);
    CHECK_EQ(info.variants.at(0).width, 1920);
    CHECK_EQ(info.variants.at(0).url, std::wstring(MPD_URL));
    CHECK_EQ(info.variants.at(0).codecs, L"avc1.64001f");
    CHECK_EQ(info.variants.at(1).id, L"v720");
    CHECK_EQ(info.audios.size(), size_t{1});
    CHECK_EQ(info.audios.at(0).id, L"aud");
    CHECK_EQ(info.audios.at(0).language, L"en");
    CHECK_EQ(info.audios.at(0).groupId, L"a1");
    CHECK_EQ(info.audios.at(0).bandwidth, uint64_t{128000});
    CHECK(info.audios.at(0).isDefault);
}

TEST_CASE(dashTemplateWithTimeline)
{
    const dl::StreamTrack track = dl::dashTrack(DASH_TEMPLATES, std::wstring(MPD_URL), L"v720");

    CHECK(track.fragmentedMp4);
    CHECK_EQ(track.init.value_or(dl::StreamPiece{}).url, L"https://example.com/dash/v720/init.mp4");
    CHECK_EQ(track.pieces.size(), size_t{4});
    CHECK_EQ(track.pieces.at(0).url, L"https://example.com/dash/v720/0_00003.m4s");
    CHECK_EQ(track.pieces.at(1).url, L"https://example.com/dash/v720/2000_00004.m4s");
    CHECK_EQ(track.pieces.at(3).url, L"https://example.com/dash/v720/6000_00006.m4s");
    CHECK_EQ(track.pieces.at(0).sequence, uint64_t{3});
    CHECK_EQ(track.durationSeconds, 7.5);
}

TEST_CASE(dashTemplateCountFromDuration)
{
    const dl::StreamTrack audio = dl::dashTrack(DASH_TEMPLATES, std::wstring(MPD_URL), L"aud");

    CHECK_EQ(audio.pieces.size(), size_t{4});
    CHECK_EQ(audio.pieces.at(0).url, L"https://example.com/dash/audio/1.m4s");
    CHECK_EQ(audio.pieces.at(3).url, L"https://example.com/dash/audio/4.m4s");
    CHECK_EQ(audio.init.value_or(dl::StreamPiece{}).url, L"https://example.com/dash/audio/init.mp4");
    CHECK_EQ(audio.durationSeconds, 8.0);
    CHECK(dl::dashTrack(DASH_TEMPLATES, std::wstring(MPD_URL), L"missing").pieces.empty());

    // 3723.5 s in pieces of 4 s: 931, the last one shorter.
    constexpr std::string_view LONG = R"(<MPD><Period duration="PT1H2M3.5S"><AdaptationSet mimeType="video/mp4">
        <Representation id="b" bandwidth="1000" height="240">
          <SegmentTemplate duration="4" media="$Bandwidth$/$$x$$-$Unknown$_$Number%03d$.m4s"/>
        </Representation></AdaptationSet></Period></MPD>)";
    const dl::StreamTrack track = dl::dashTrack(LONG, std::wstring(MPD_URL), L"b");

    CHECK_EQ(track.pieces.size(), size_t{931});
    CHECK_EQ(track.pieces.at(0).url, L"https://example.com/dash/1000/$x$-$Unknown$_001.m4s");
    CHECK_EQ(track.pieces.back().url, L"https://example.com/dash/1000/$x$-$Unknown$_931.m4s");
    CHECK_EQ(track.durationSeconds, 3723.5);
}

TEST_CASE(dashSegmentListWithNestedBaseUrls)
{
    const dl::StreamTrack track = dl::dashTrack(DASH_LISTS, std::wstring(MPD_URL), L"r1");

    CHECK_EQ(track.init.value_or(dl::StreamPiece{}).url, L"https://cdn.example.com/root/period1/video/r1/init.mp4");
    CHECK(hasRange(track.init.value_or(dl::StreamPiece{}), 0, 499));
    CHECK_EQ(track.pieces.size(), size_t{2});
    CHECK_EQ(track.pieces.at(0).url, L"https://cdn.example.com/root/period1/video/r1/s1.m4s");
    CHECK(!track.pieces.at(0).range.has_value());
    CHECK_EQ(track.pieces.at(1).url, L"https://cdn.example.com/root/period1/video/shared/s2.m4s");
    CHECK(hasRange(track.pieces.at(1), 100, 199));
    CHECK_EQ(track.durationSeconds, 6.0);
}

TEST_CASE(dashSegmentBaseIsOneWholeFile)
{
    const dl::StreamTrack track = dl::dashTrack(DASH_LISTS, std::wstring(MPD_URL), L"r2");

    CHECK(!track.init.has_value());
    CHECK_EQ(track.pieces.size(), size_t{1});
    CHECK_EQ(track.pieces.at(0).url, L"https://other.example.com/full.mp4");
    CHECK(!track.pieces.at(0).range.has_value());
    CHECK(track.fragmentedMp4);

    // Without any BaseURL the "file" would be the manifest itself: nothing to fetch.
    constexpr std::string_view NO_BASE =
        R"(<MPD><Period><AdaptationSet mimeType="video/mp4"><Representation id="x" bandwidth="1">)"
        R"(<SegmentBase/></Representation></AdaptationSet></Period></MPD>)";
    CHECK(dl::dashTrack(NO_BASE, std::wstring(MPD_URL), L"x").pieces.empty());
}

TEST_CASE(dashContentProtectionAndLive)
{
    constexpr std::string_view PROTECTED =
        R"(<MPD type="dynamic"><Period><AdaptationSet mimeType="video/mp4">)"
        R"(<ContentProtection schemeIdUri="urn:mpeg:dash:mp4protection:2011" value="cenc"/>)"
        R"(<Representation id="v" bandwidth="1" height="360"/></AdaptationSet></Period></MPD>)";
    const dl::StreamInfo info = dl::parseDashManifest(PROTECTED, std::wstring(MPD_URL));

    CHECK(info.drm);
    CHECK(info.isLive);
    CHECK(dl::dashTrack(PROTECTED, std::wstring(MPD_URL), L"v").drm);
    CHECK(dl::dashTrack(PROTECTED, std::wstring(MPD_URL), L"v").isLive);
}

TEST_CASE(dashGarbageGivesNothing)
{
    constexpr std::string_view ENTITIES = R"(<?xml version="1.0"?><!DOCTYPE MPD [<!ENTITY a "aaaa">]>)"
                                          R"(<MPD><Period><AdaptationSet mimeType="video/mp4">)"
                                          R"(<Representation id="v" height="1"/></AdaptationSet></Period></MPD>)";

    CHECK(dl::parseDashManifest("", std::wstring(MPD_URL)).variants.empty());
    CHECK(dl::parseDashManifest("not xml at all", std::wstring(MPD_URL)).variants.empty());
    CHECK(dl::parseDashManifest("<MPD><Period><AdaptationSet>", std::wstring(MPD_URL)).variants.empty());
    CHECK(dl::parseDashManifest(ENTITIES, std::wstring(MPD_URL)).variants.empty());
    CHECK(dl::dashTrack("<a/>", std::wstring(MPD_URL), L"v").pieces.empty());

    constexpr std::string_view HUGE_REPEAT =
        R"(<MPD mediaPresentationDuration="PT10S"><Period><AdaptationSet mimeType="video/mp4">)"
        R"(<SegmentTemplate media="$Number$.m4s"><SegmentTimeline><S d="1" r="99999999999"/></SegmentTimeline>)"
        R"(</SegmentTemplate><Representation id="v" bandwidth="1"/></AdaptationSet></Period></MPD>)";
    CHECK(dl::dashTrack(HUGE_REPEAT, std::wstring(MPD_URL), L"v").pieces.empty());
}

TEST_CASE(aesDecryptMatchesNistVector)
{
    // NIST SP 800-38A F.2.1 (CBC-AES128.Encrypt).
    const dl::StreamIv key = blockFromHex("2b7e151628aed2a6abf7158809cf4f3c");
    const dl::StreamIv iv = blockFromHex("000102030405060708090a0b0c0d0e0f");
    const std::vector<uint8_t> plain = fromHex("6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51"
                                               "30c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710");
    const std::vector<uint8_t> nistCipher = fromHex("7649abac8119b246cee98e9b12e9197d5086cb9b507219ee95db113a917678b2"
                                                    "73bed6b8e3c1743b7116e69e222295163ff1caa1681fac09120eca307586e1a7");
    const std::vector<uint8_t> padded = encryptWithPadding(plain, key, iv);

    CHECK_EQ(padded.size(), size_t{80});
    CHECK(std::equal(nistCipher.begin(), nistCipher.end(), padded.begin()));
    CHECK(dl::decryptAes128Cbc(padded, key, iv) == plain);

    // Without the padding block the last byte (0x10) is not a valid PKCS7 ending.
    CHECK(!dl::decryptAes128Cbc(nistCipher, key, iv).has_value());
}

TEST_CASE(aesDecryptShortTextAndBadSizes)
{
    const dl::StreamIv key = blockFromHex("000102030405060708090a0b0c0d0e0f");
    const dl::StreamIv iv = dl::sequenceIv(42);
    const std::vector<uint8_t> plain = {'h', 'e', 'l', 'l', 'o'};
    const std::vector<uint8_t> cipher = encryptWithPadding(plain, key, iv);

    CHECK_EQ(cipher.size(), size_t{16});
    CHECK(dl::decryptAes128Cbc(cipher, key, iv) == plain);
    CHECK(!dl::decryptAes128Cbc(std::vector<uint8_t>{}, key, iv).has_value());
    CHECK(!dl::decryptAes128Cbc(std::vector<uint8_t>(15, 1), key, iv).has_value());
}

TEST_CASE(sequenceIvIsBigEndian)
{
    const dl::StreamIv small = dl::sequenceIv(0x0102);
    const dl::StreamIv large = dl::sequenceIv(UINT64_MAX);

    CHECK_EQ(static_cast<int>(small.at(15)), 0x02);
    CHECK_EQ(static_cast<int>(small.at(14)), 0x01);
    CHECK(std::all_of(small.begin(), small.begin() + 14, [](uint8_t byte) { return byte == 0; }));
    CHECK_EQ(static_cast<int>(large.at(8)), 0xFF);
    CHECK_EQ(static_cast<int>(large.at(7)), 0);
}

TEST_CASE(dashFromFfmpeg)
{
    const std::wstring url = L"https://example.com/out/manifest.mpd";
    const dl::StreamInfo info = dl::parseDashManifest(DASH_FFMPEG, url);

    CHECK_EQ(info.variants.size(), size_t{1});
    CHECK_EQ(info.variants.at(0).id, L"0");
    CHECK_EQ(info.variants.at(0).width, 320);
    CHECK_EQ(info.variants.at(0).height, 240);
    CHECK_EQ(info.audios.size(), size_t{1});
    CHECK_EQ(info.audios.at(0).id, L"1");

    const dl::StreamTrack video = dl::dashTrack(DASH_FFMPEG, url, L"0");
    CHECK_EQ(video.init.value_or(dl::StreamPiece{}).url, L"https://example.com/out/init-stream0.m4s");
    CHECK_EQ(video.pieces.size(), size_t{3});
    CHECK_EQ(video.pieces.at(0).url, L"https://example.com/out/chunk-stream0-00001.m4s");
    CHECK_EQ(video.pieces.at(2).url, L"https://example.com/out/chunk-stream0-00003.m4s");
    CHECK_EQ(video.durationSeconds, 6.0);
    CHECK(video.fragmentedMp4);

    const dl::StreamTrack audio = dl::dashTrack(DASH_FFMPEG, url, L"1");
    CHECK_EQ(audio.init.value_or(dl::StreamPiece{}).url, L"https://example.com/out/init-stream1.m4s");
    CHECK_EQ(audio.pieces.size(), size_t{4});
    CHECK_EQ(audio.pieces.at(3).url, L"https://example.com/out/chunk-stream1-00004.m4s");
}
