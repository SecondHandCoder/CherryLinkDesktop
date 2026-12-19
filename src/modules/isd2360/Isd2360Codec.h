#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>
#include <cstdint>

namespace CherryLink
{

/**
 * @brief ISD2360 hardware sample rate codes (_LookUpSR, non-monotonic 0..7).
 */
enum class IsdSampleRate : uint8_t
{
    Sr4000 = 0,
    Sr5333 = 1,
    Sr6400 = 2,
    Sr8000 = 3,
    Sr12800 = 4,
    Sr16000 = 5,
    Sr32000 = 6,
    Sr10667 = 7
};

/**
 * @brief All 19 official ISD2360 Voice Prompt compression formats.
 */
enum class IsdCompression : uint8_t
{
    Adpcm2 = 0,
    Adpcm3,
    Adpcm4,
    Adpcm5,
    E2Adpcm2,
    E2Adpcm3,
    E2Adpcm4,
    E2Adpcm5,
    ULaw6,
    ULaw7,
    ULaw8,
    DuLaw6,
    DuLaw7,
    DuLaw8,
    Pcm8,
    Pcm10,
    Pcm12,
    MsvbrLow,
    MsvbrModerate,
    MsvbrHigh
};

struct WavAudio
{
    uint32_t sampleRate = 8000;
    uint16_t channels = 1;
    uint16_t bitsPerSample = 16;
    QVector<int16_t> monoPcm;
};

struct DecodedVp
{
    IsdSampleRate sampleRate = IsdSampleRate::Sr8000;
    uint8_t formatCode = 0;
    QVector<int16_t> pcm;
};

class Isd2360Codec
{
public:
    static uint32_t sampleRateHz(IsdSampleRate sr);
    static IsdSampleRate sampleRateFromCode(uint8_t code);
    static IsdSampleRate nearestSampleRate(uint32_t hz);
    static QVector<IsdSampleRate> allSampleRates();
    static QString sampleRateLabel(IsdSampleRate sr);

    static uint8_t compressionFormatCode(IsdCompression comp);
    static QString compressionName(IsdCompression comp);
    static QString compressionIdString(IsdCompression comp);
    static bool compressionFromIdString(const QString &id, IsdCompression &out);
    static QVector<IsdCompression> allCompressions();
    static QString formatCodeDescription(uint8_t formatCode);

    static bool loadWavFile(const QString &filePath, WavAudio &out, QString *errorOut = nullptr);
    static bool loadWavBytes(const QByteArray &wavBytes, WavAudio &out, QString *errorOut = nullptr);
    static QByteArray saveWavBytes(const QVector<int16_t> &pcm, uint32_t sampleRate);

    static QVector<int16_t> resampleMono(const QVector<int16_t> &input,
                                         uint32_t srcHz,
                                         uint32_t dstHz);

    static QVector<int16_t> normalizePcm(const QVector<int16_t> &input,
                                         double targetDbfs = -6.0,
                                         double *appliedGainDbOut = nullptr);

    static QVector<int16_t> trimSilencePcm(const QVector<int16_t> &input,
                                           uint32_t sampleRate,
                                           double thresholdDbfs = -40.0,
                                           int keepMarginMs = 15,
                                           int *trimmedSamplesOut = nullptr);

    static bool encodeVp(const QVector<int16_t> &monoPcmAtTargetRate,
                         IsdSampleRate sr,
                         IsdCompression comp,
                         QByteArray &encodedOut,
                         QString *errorOut = nullptr);

    static bool decodeVp(const QByteArray &encodedVp,
                         DecodedVp &out,
                         QString *errorOut = nullptr);
};

} // namespace CherryLink
