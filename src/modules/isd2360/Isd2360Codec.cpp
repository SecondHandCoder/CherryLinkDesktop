#include "modules/isd2360/Isd2360Codec.h"

#include <QFile>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace CherryLink
{
namespace
{

constexpr int kFrameSamples = 128;
constexpr int kWadpcmShift = 2;
constexpr int32_t kWadpcmMin = -8192;
constexpr int32_t kWadpcmMax = 8191;

constexpr uint8_t kK1Rep[8] = {0x08, 0x0A, 0x0C, 0x0E, 0x10, 0x12, 0x14, 0x16};
constexpr uint8_t kK2Rep[8] = {0x80, 0x82, 0x84, 0x86, 0x00, 0x02, 0x04, 0x06};

constexpr uint16_t kULawBase[8] = {0, 132, 396, 924, 1980, 4092, 8316, 16764};

constexpr int8_t kStepAdj2[8] = {-1, 2, -2, 5, -1, 4, -2, 2};
constexpr int8_t kStepAdj3[16] = {-1, -1, 2, 4, -2, -2, 5, 7, -1, -1, 4, 6, -2, -2, 2, 4};
constexpr int8_t kStepAdj4[32] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -2, -2, -2, -2, 5, 7, 9, 11,
    -1, -1, -1, -1, 4, 6, 8, 10,
    -2, -2, -2, -2, 2, 4, 8, 10};
constexpr int8_t kStepAdj5[64] = {
    -1, -1, -1, -1, -1, -1, -1, -1, 2, 4, 6, 8, 10, 12, 14, 16,
    -2, -2, -2, -2, -2, -2, -2, -2, 5, 7, 9, 11, 13, 15, 17, 19,
    -1, -1, -1, -1, -1, -1, -1, -1, 4, 6, 8, 10, 12, 14, 16, 18,
    -2, -2, -2, -2, -2, -2, -2, -2, 2, 4, 8, 10, 10, 12, 14, 16};

inline uint16_t readLe16(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline uint32_t readLe32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

inline void appendLe16(QByteArray &out, uint16_t v)
{
    out.append(static_cast<char>(v & 0xFFU));
    out.append(static_cast<char>((v >> 8) & 0xFFU));
}

inline void appendLe32(QByteArray &out, uint32_t v)
{
    out.append(static_cast<char>(v & 0xFFU));
    out.append(static_cast<char>((v >> 8) & 0xFFU));
    out.append(static_cast<char>((v >> 16) & 0xFFU));
    out.append(static_cast<char>((v >> 24) & 0xFFU));
}

inline int16_t clampI16(int32_t v)
{
    if (v < -32768)
    {
        return -32768;
    }
    if (v > 32767)
    {
        return 32767;
    }
    return static_cast<int16_t>(v);
}

inline int32_t clamp14(int32_t v)
{
    if (v < kWadpcmMin)
    {
        return kWadpcmMin;
    }
    if (v > kWadpcmMax)
    {
        return kWadpcmMax;
    }
    return v;
}

const int32_t *qstep14Table()
{
    static int32_t tbl[64];
    static bool init = false;
    if (!init)
    {
        for (int j = 0; j < 64; ++j)
        {
            const int32_t base = (1 << (4 + j / 8)) + (j % 8) * (1 << (1 + j / 8));
            tbl[j] = (base / 2) << 2;
        }
        init = true;
    }
    return tbl;
}

const uint8_t *expLutTable()
{
    static uint8_t lut[256];
    static bool init = false;
    if (!init)
    {
        lut[0] = 0;
        lut[1] = 0;
        for (int i = 2; i < 256; ++i)
        {
            uint8_t exp = 1;
            int v = i;
            while (v >= 4)
            {
                v >>= 1;
                ++exp;
            }
            lut[i] = exp;
        }
        init = true;
    }
    return lut;
}

const int8_t *stepAdjRow(int bits, int tbl)
{
    const int half = 1 << (bits - 1);
    switch (bits)
    {
    case 2:
        return kStepAdj2 + tbl * half;
    case 3:
        return kStepAdj3 + tbl * half;
    case 4:
        return kStepAdj4 + tbl * half;
    case 5:
        return kStepAdj5 + tbl * half;
    default:
        return nullptr;
    }
}

uint8_t linear2ulaw(int32_t sample, int bits)
{
    sample &= ~3;
    const int sign = (sample < 0) ? 1 : 0;
    int32_t mag = (sign != 0) ? -sample : sample;
    if (mag > 0x7F7B)
    {
        mag = 0x7F7B;
    }
    mag += 0x84;
    const uint8_t exp = expLutTable()[(mag >> 7) & 0xFF];
    const uint32_t mask = (bits == 6) ? 0x0CU : (bits == 7 ? 0x0EU : 0x0FU);
    const uint32_t mant = ((static_cast<uint32_t>(mag) >> (exp + 3)) & mask) >> (8 - bits);
    return static_cast<uint8_t>(sign | (exp << 1) | (mant << 4));
}

int32_t ulaw2linear(uint8_t code, int bits)
{
    const int sign = code & 1;
    const int exp = (code >> 1) & 7;
    const int32_t mant = ((code & 0xF0) >> 4) << (8 - bits);
    int32_t lin = static_cast<int32_t>(kULawBase[exp]) + (mant << (exp + 3));
    return (sign != 0) ? -lin : lin;
}

struct WadpcmState
{
    int16_t stepIdx = 0;
    int16_t maxStepIdx = 63;
    int16_t prev1 = 0;
    int16_t prev2 = 0;
    int bits = 4;
    int tbl = 0;
    int k1Idx = 4;
    int k2Idx = 4;
};

int16_t computeMaxStepIdx(const QVector<int32_t> &in14, int16_t prev1)
{
    if (in14.isEmpty())
    {
        return 1;
    }
    uint16_t maxAbsDiff = static_cast<uint16_t>(std::abs(in14[0] - prev1));
    for (int i = 0; i + 1 < in14.size(); ++i)
    {
        const uint16_t d = static_cast<uint16_t>(std::abs(in14[i + 1] - in14[i]));
        if (d > maxAbsDiff)
        {
            maxAbsDiff = d;
        }
    }
    const int32_t *qtbl = qstep14Table();
    for (int j = 61; j >= 0; --j)
    {
        if (static_cast<int32_t>(maxAbsDiff) > (qtbl[j] << 1))
        {
            return static_cast<int16_t>(j + 2);
        }
    }
    return 1;
}

int32_t wadpcmPredict(const WadpcmState &st)
{
    const uint8_t k1b = kK1Rep[st.k1Idx & 7];
    const uint8_t k2b = kK2Rep[st.k2Idx & 7];
    int32_t pred = 0;
    int32_t p1 = st.prev1;
    int32_t p2 = st.prev2;

    if (k1b & 0x10U)
    {
        pred += p1;
    }
    for (uint8_t m = 0x08U; m != 0x01U; m >>= 1)
    {
        p1 >>= 1;
        if (k1b & m)
        {
            pred += p1;
        }
    }

    if (k2b & 0x80U)
    {
        pred -= (p2 >> 1);
    }
    for (uint8_t m = 0x08U; m != 0x01U; m >>= 1)
    {
        p2 >>= 1;
        if (k2b & m)
        {
            pred += p2;
        }
    }
    return clamp14(pred);
}

int16_t wadpcmDecodeSample(uint8_t code, WadpcmState &st)
{
    const int32_t pred = wadpcmPredict(st);
    const int32_t step = qstep14Table()[st.stepIdx];
    const int32_t stepMask = (1 << (st.bits - 2));
    int32_t s = step;
    int32_t bm = stepMask;
    int32_t diff = 0;
    for (int i = 0; i < st.bits - 1; ++i)
    {
        if (code & bm)
        {
            diff += s;
        }
        bm >>= 1;
        s >>= 1;
    }
    diff += s;
    if (code & (1 << (st.bits - 1)))
    {
        diff = -diff;
    }

    const int magMask = (1 << (st.bits - 1)) - 1;
    const int8_t *adjRow = stepAdjRow(st.bits, st.tbl);
    int newStep = static_cast<int>(st.stepIdx) + adjRow[code & magMask];
    if (newStep < 0)
    {
        newStep = 0;
    }
    else if (newStep > st.maxStepIdx)
    {
        newStep = st.maxStepIdx;
    }
    st.stepIdx = static_cast<int16_t>(newStep);
    st.prev2 = st.prev1;
    const int32_t recon = clamp14(diff + pred);
    st.prev1 = static_cast<int16_t>(recon);
    return st.prev1;
}

uint8_t wadpcmEncodeSample(int32_t in14, int32_t pred, const WadpcmState &st)
{
    int32_t diff = in14 - pred;
    uint8_t code = 0;
    if (diff < 0)
    {
        diff = -diff;
        code = static_cast<uint8_t>(1 << (st.bits - 1));
    }
    int32_t s = qstep14Table()[st.stepIdx];
    int32_t bm = 1 << (st.bits - 2);
    for (int i = 0; i < st.bits - 1; ++i)
    {
        if (diff >= s)
        {
            diff -= s;
            code |= static_cast<uint8_t>(bm);
        }
        bm >>= 1;
        s >>= 1;
    }
    return code;
}

struct BitWriter
{
    QByteArray *buf = nullptr;
    uint8_t outByte = 0;
    uint8_t bitMask = 0x80;

    void writeBits(uint32_t val, int nbits)
    {
        uint32_t srcMask = 1U << (nbits - 1);
        for (int i = 0; i < nbits; ++i)
        {
            if (val & srcMask)
            {
                outByte |= bitMask;
            }
            if (bitMask == 0x01U)
            {
                buf->append(static_cast<char>(outByte));
                outByte = 0;
                bitMask = 0x80U;
            }
            else
            {
                bitMask >>= 1;
            }
            srcMask >>= 1;
        }
    }

    void flushOnChunkEnd(bool ulawFix)
    {
        if (bitMask != 0x80U)
        {
            if (ulawFix)
            {
                outByte |= static_cast<uint8_t>((outByte >> 2) & 0x03U);
            }
            buf->append(static_cast<char>(outByte));
            outByte = 0;
            bitMask = 0x80U;
        }
    }

    void resetAligned()
    {
        outByte = 0;
        bitMask = 0x80U;
    }
};

struct BitReader
{
    const uint8_t *data = nullptr;
    int size = 0;
    int bytePos = 0;
    uint8_t bitMask = 0x80U;

    bool hasMoreBits(int nbits) const
    {
        if (bytePos >= size)
        {
            return false;
        }
        int curBit = 0;
        for (uint8_t m = 0x80U; m > bitMask; m >>= 1)
        {
            ++curBit;
        }
        const int64_t availBits = static_cast<int64_t>(size - bytePos) * 8 - curBit;
        return availBits >= nbits;
    }

    uint32_t readBits(int nbits)
    {
        uint32_t v = 0;
        for (int i = 0; i < nbits; ++i)
        {
            v <<= 1;
            if (bytePos < size && (data[bytePos] & bitMask))
            {
                v |= 1U;
            }
            if (bitMask == 0x01U)
            {
                bitMask = 0x80U;
                ++bytePos;
            }
            else
            {
                bitMask >>= 1;
            }
        }
        return v;
    }

    void alignToNextByte()
    {
        if (bitMask != 0x80U)
        {
            bitMask = 0x80U;
            ++bytePos;
        }
    }
};

void computeCompandCodes(const QVector<int16_t> &samples, int offset, int count,
                         uint8_t fmtCode, QVector<uint16_t> &codesOut,
                         QVector<int16_t> &reconOut)
{
    codesOut.resize(count);
    reconOut.resize(count);
    int16_t lastEnc = 0;
    for (int i = 0; i < count; ++i)
    {
        const int16_t s = samples[offset + i];
        switch (fmtCode)
        {
        case 0x10:
        case 0x11:
        case 0x12:
        {
            const int bits = (fmtCode == 0x10) ? 6 : (fmtCode == 0x11 ? 7 : 8);
            const uint8_t c = linear2ulaw(s, bits);
            codesOut[i] = c;
            reconOut[i] = static_cast<int16_t>(ulaw2linear(c, bits));
            break;
        }
        case 0x14:
        case 0x15:
        case 0x16:
        {
            const int bits = (fmtCode == 0x14) ? 6 : (fmtCode == 0x15 ? 7 : 8);
            const int32_t diff = (static_cast<int32_t>(s) - lastEnc) >> 1;
            const uint8_t c = linear2ulaw(diff, bits);
            int32_t dec = static_cast<int32_t>(lastEnc) + (ulaw2linear(c, bits) << 1);
            if (dec > 0x7FFC)
            {
                dec = 0x7FFC;
            }
            else if (dec < -32768)
            {
                dec = -32768;
            }
            lastEnc = static_cast<int16_t>(dec);
            codesOut[i] = c;
            reconOut[i] = lastEnc;
            break;
        }
        case 0x18:
        {
            const int16_t q = static_cast<int16_t>(s & 0xFF00);
            codesOut[i] = static_cast<uint16_t>(q >> 8) & 0xFFU;
            reconOut[i] = q;
            break;
        }
        case 0x19:
        {
            const int16_t q = static_cast<int16_t>(s & 0xFFC0);
            codesOut[i] = static_cast<uint16_t>(q >> 6) & 0x3FFU;
            reconOut[i] = q;
            break;
        }
        case 0x1B:
        default:
        {
            const int16_t q = static_cast<int16_t>(s & 0xFFF0);
            codesOut[i] = static_cast<uint16_t>(q >> 4) & 0xFFFU;
            reconOut[i] = q;
            break;
        }
        }
    }
}

int compandBitWidth(uint8_t fmtCode)
{
    switch (fmtCode)
    {
    case 0x10:
    case 0x14:
        return 6;
    case 0x11:
    case 0x15:
        return 7;
    case 0x12:
    case 0x16:
    case 0x18:
        return 8;
    case 0x19:
        return 10;
    case 0x1B:
        return 12;
    default:
        return 8;
    }
}

void writeCompandCodes(BitWriter &bw, const QVector<uint16_t> &codes, uint8_t fmtCode)
{
    const int bits = compandBitWidth(fmtCode);
    for (uint16_t raw : codes)
    {
        uint32_t packed = raw;
        if (fmtCode == 0x10 || fmtCode == 0x14)
        {
            // uLaw/DuLaw 6-bit stores upper 6 bits [sign, exp(3), mant2(2)] shifted down by 2
            packed = ((raw & 0x0FU) << 2) | ((raw >> 6) & 0x03U);
            // Wait: raw from linear2ulaw(6): bit0=sign, bits1..3=exp, bits4..5=mant -> bit-pack extracts bits (bits-1)..0!
            // Actually _linear2ulaw returns [mant(7..4) | exp(3..1) | sign(0)], whereas _Compand stores low 8 bits and BitPack scans MSB..LSB of `bits`!
            // Check: in linear2ulaw with bits=6: mant is in bits 5..4 (since mask=0x0C >> 2 = 0..3 at bits 5..4), exp in bits 3..1, sign in bit 0 => all 6 bits sit cleanly in bits 5..0!
            packed = raw & 0x3FU;
        }
        else if (fmtCode == 0x11 || fmtCode == 0x15)
        {
            packed = raw & 0x7FU;
        }
        bw.writeBits(packed, bits);
    }
}

struct E2FrameResult
{
    int16_t maxStepIdx = 1;
    int bestTbl = 0;
    int bestK1 = 4;
    int bestK2 = 4;
    QVector<uint8_t> codes;
    QVector<int16_t> recon14;
    WadpcmState endState;
    double errSq14 = 0.0;
};

E2FrameResult searchBestE2Frame(const QVector<int16_t> &samples, int offset, int count,
                                int bits, const WadpcmState &initState)
{
    QVector<int32_t> in14(count);
    for (int i = 0; i < count; ++i)
    {
        in14[i] = static_cast<int32_t>(samples[offset + i]) >> kWadpcmShift;
    }

    const int16_t frameMaxStepIdx = computeMaxStepIdx(in14, initState.prev1);
    E2FrameResult best;
    best.maxStepIdx = frameMaxStepIdx;
    best.codes.resize(count);
    best.recon14.resize(count);
    double bestErr = std::numeric_limits<double>::infinity();

    QVector<uint8_t> candCodes(count);
    QVector<int16_t> candRecon(count);

    for (int tbl = 0; tbl < 4; ++tbl)
    {
        for (int k1 = 0; k1 < 8; ++k1)
        {
            for (int k2 = 0; k2 < 8; ++k2)
            {
                WadpcmState st = initState;
                st.bits = bits;
                st.maxStepIdx = frameMaxStepIdx;
                st.tbl = tbl;
                st.k1Idx = k1;
                st.k2Idx = k2;
                double errSum = 0.0;
                bool pruned = false;

                for (int i = 0; i < count; ++i)
                {
                    const int32_t pred = wadpcmPredict(st);
                    const uint8_t code = wadpcmEncodeSample(in14[i], pred, st);
                    const int16_t rec = wadpcmDecodeSample(code, st);
                    candCodes[i] = code;
                    candRecon[i] = rec;
                    const double d = static_cast<double>(rec - in14[i]);
                    errSum += d * d;
                    if (errSum >= bestErr)
                    {
                        pruned = true;
                        break;
                    }
                }
                if (!pruned)
                {
                    bestErr = errSum;
                    best.bestTbl = tbl;
                    best.bestK1 = k1;
                    best.bestK2 = k2;
                    best.codes = candCodes;
                    best.recon14 = candRecon;
                    best.endState = st;
                    best.errSq14 = errSum;
                }
            }
        }
    }
    return best;
}

void computeFrameMetrics(const QVector<int16_t> &origSamples, int offset, int count,
                         const double errSq16, double &outErrMv, double &outSnrDb)
{
    double sigSq = 0.0;
    for (int i = 0; i < count; ++i)
    {
        const double s = static_cast<double>(origSamples[offset + i]);
        sigSq += s * s;
    }
    const double rmsErr = std::sqrt(errSq16 / static_cast<double>(count));
    const double rmsSig = std::sqrt(sigSq / static_cast<double>(count));
    outErrMv = 500.0 * rmsErr / static_cast<double>(0x7FFF / 4);
    if (rmsErr == 0.0)
    {
        outSnrDb = 100.0;
    }
    else if (rmsSig == 0.0)
    {
        outSnrDb = -100.0;
    }
    else
    {
        outSnrDb = 20.0 * std::log10(rmsSig / rmsErr);
    }
}

void decodeCompandChunk(BitReader &br, int count, uint8_t fmtCode, QVector<int16_t> &pcmOut)
{
    const int bits = compandBitWidth(fmtCode);
    const bool isDuLaw = (fmtCode == 0x14 || fmtCode == 0x15 || fmtCode == 0x16);
    const bool isULaw = (fmtCode == 0x10 || fmtCode == 0x11 || fmtCode == 0x12) || isDuLaw;
    int16_t lastDec = 0;

    for (int i = 0; i < count; ++i)
    {
        if (!br.hasMoreBits(bits))
        {
            break;
        }
        const uint32_t raw = br.readBits(bits);
        int16_t outSample = 0;
        if (isULaw)
        {
            const uint8_t ulawCode = static_cast<uint8_t>(raw);
            const int32_t lin = ulaw2linear(ulawCode, bits);
            if (isDuLaw)
            {
                int32_t dec = static_cast<int32_t>(lastDec) + (lin << 1);
                if (dec > 0x7FFC)
                {
                    dec = 0x7FFC;
                }
                else if (dec < -32768)
                {
                    dec = -32768;
                }
                lastDec = static_cast<int16_t>(dec);
                outSample = lastDec;
            }
            else
            {
                outSample = clampI16(lin);
            }
        }
        else if (fmtCode == 0x18)
        {
            outSample = static_cast<int16_t>(static_cast<uint16_t>(raw & 0xFFU) << 8);
        }
        else if (fmtCode == 0x19)
        {
            outSample = static_cast<int16_t>(static_cast<uint16_t>(raw & 0x3FFU) << 6);
        }
        else
        {
            outSample = static_cast<int16_t>(static_cast<uint16_t>(raw & 0xFFFU) << 4);
        }
        pcmOut.append(outSample);
    }
}

int chunkLimitForCompand(uint8_t fmtCode)
{
    switch (fmtCode)
    {
    case 0x10:
    case 0x14:
        return 5453; // 0x154D
    case 0x11:
    case 0x15:
        return 4674; // 0x1242
    case 0x12:
    case 0x16:
    case 0x18:
        return 4090; // 0x0FFA
    case 0x19:
        return 3272; // 0x0CC8
    case 0x1B:
        return 2726; // 0x0AA6
    default:
        return 4090;
    }
}

int chunkLimitForAdpcm(int bits)
{
    switch (bits)
    {
    case 2:
        return 16353; // 0x3FE1
    case 3:
        return 10902; // 0x2A96
    case 4:
        return 8177;  // 0x1FF1
    case 5:
        return 6541;  // 0x198D
    default:
        return 8177;
    }
}

} // namespace

uint32_t Isd2360Codec::sampleRateHz(IsdSampleRate sr)
{
    switch (sr)
    {
    case IsdSampleRate::Sr4000:
        return 4000;
    case IsdSampleRate::Sr5333:
        return 5333;
    case IsdSampleRate::Sr6400:
        return 6400;
    case IsdSampleRate::Sr8000:
        return 8000;
    case IsdSampleRate::Sr12800:
        return 12800;
    case IsdSampleRate::Sr16000:
        return 16000;
    case IsdSampleRate::Sr32000:
        return 32000;
    case IsdSampleRate::Sr10667:
        return 10667;
    default:
        return 8000;
    }
}

IsdSampleRate Isd2360Codec::sampleRateFromCode(uint8_t code)
{
    switch (code & 0x07U)
    {
    case 0:
        return IsdSampleRate::Sr4000;
    case 1:
        return IsdSampleRate::Sr5333;
    case 2:
        return IsdSampleRate::Sr6400;
    case 3:
        return IsdSampleRate::Sr8000;
    case 4:
        return IsdSampleRate::Sr12800;
    case 5:
        return IsdSampleRate::Sr16000;
    case 6:
        return IsdSampleRate::Sr32000;
    case 7:
    default:
        return IsdSampleRate::Sr10667;
    }
}

IsdSampleRate Isd2360Codec::nearestSampleRate(uint32_t hz)
{
    IsdSampleRate best = IsdSampleRate::Sr8000;
    uint32_t bestDiff = std::numeric_limits<uint32_t>::max();
    for (IsdSampleRate sr : allSampleRates())
    {
        const uint32_t candidateHz = sampleRateHz(sr);
        const uint32_t diff = (hz > candidateHz) ? (hz - candidateHz) : (candidateHz - hz);
        if (diff < bestDiff)
        {
            bestDiff = diff;
            best = sr;
        }
    }
    return best;
}

QVector<IsdSampleRate> Isd2360Codec::allSampleRates()
{
    return {
        IsdSampleRate::Sr4000,
        IsdSampleRate::Sr5333,
        IsdSampleRate::Sr6400,
        IsdSampleRate::Sr8000,
        IsdSampleRate::Sr10667,
        IsdSampleRate::Sr12800,
        IsdSampleRate::Sr16000,
        IsdSampleRate::Sr32000,
    };
}

QString Isd2360Codec::sampleRateLabel(IsdSampleRate sr)
{
    return QStringLiteral("%1 Hz").arg(sampleRateHz(sr));
}

uint8_t Isd2360Codec::compressionFormatCode(IsdCompression comp)
{
    switch (comp)
    {
    case IsdCompression::Adpcm2:
        return 0x02U;
    case IsdCompression::Adpcm3:
        return 0x03U;
    case IsdCompression::Adpcm4:
        return 0x04U;
    case IsdCompression::Adpcm5:
        return 0x05U;
    case IsdCompression::E2Adpcm2:
        return 0x0AU;
    case IsdCompression::E2Adpcm3:
        return 0x0BU;
    case IsdCompression::E2Adpcm4:
        return 0x0CU;
    case IsdCompression::E2Adpcm5:
        return 0x0DU;
    case IsdCompression::ULaw6:
        return 0x10U;
    case IsdCompression::ULaw7:
        return 0x11U;
    case IsdCompression::ULaw8:
        return 0x12U;
    case IsdCompression::DuLaw6:
        return 0x14U;
    case IsdCompression::DuLaw7:
        return 0x15U;
    case IsdCompression::DuLaw8:
        return 0x16U;
    case IsdCompression::Pcm8:
        return 0x18U;
    case IsdCompression::Pcm10:
        return 0x19U;
    case IsdCompression::Pcm12:
        return 0x1BU;
    case IsdCompression::MsvbrLow:
    case IsdCompression::MsvbrModerate:
    case IsdCompression::MsvbrHigh:
        return 0x1CU;
    default:
        return 0x0CU;
    }
}

QString Isd2360Codec::compressionName(IsdCompression comp)
{
    switch (comp)
    {
    case IsdCompression::Adpcm2:
        return QStringLiteral("ADPCM 2-bit");
    case IsdCompression::Adpcm3:
        return QStringLiteral("ADPCM 3-bit");
    case IsdCompression::Adpcm4:
        return QStringLiteral("ADPCM 4-bit");
    case IsdCompression::Adpcm5:
        return QStringLiteral("ADPCM 5-bit");
    case IsdCompression::E2Adpcm2:
        return QStringLiteral("E2ADPCM 2-bit");
    case IsdCompression::E2Adpcm3:
        return QStringLiteral("E2ADPCM 3-bit");
    case IsdCompression::E2Adpcm4:
        return QStringLiteral("E2ADPCM 4-bit");
    case IsdCompression::E2Adpcm5:
        return QStringLiteral("E2ADPCM 5-bit");
    case IsdCompression::ULaw6:
        return QStringLiteral("uLaw 6-bit");
    case IsdCompression::ULaw7:
        return QStringLiteral("uLaw 7-bit");
    case IsdCompression::ULaw8:
        return QStringLiteral("uLaw 8-bit");
    case IsdCompression::DuLaw6:
        return QStringLiteral("DuLaw 6-bit");
    case IsdCompression::DuLaw7:
        return QStringLiteral("DuLaw 7-bit");
    case IsdCompression::DuLaw8:
        return QStringLiteral("DuLaw 8-bit");
    case IsdCompression::Pcm8:
        return QStringLiteral("PCM 8-bit");
    case IsdCompression::Pcm10:
        return QStringLiteral("PCM 10-bit");
    case IsdCompression::Pcm12:
        return QStringLiteral("PCM 12-bit");
    case IsdCompression::MsvbrLow:
        return QStringLiteral("MSVBR Low");
    case IsdCompression::MsvbrModerate:
        return QStringLiteral("MSVBR Moderate");
    case IsdCompression::MsvbrHigh:
        return QStringLiteral("MSVBR High");
    default:
        return QStringLiteral("E2ADPCM 4-bit");
    }
}

QString Isd2360Codec::compressionIdString(IsdCompression comp)
{
    switch (comp)
    {
    case IsdCompression::Adpcm2:
        return QStringLiteral("ADPCM2");
    case IsdCompression::Adpcm3:
        return QStringLiteral("ADPCM3");
    case IsdCompression::Adpcm4:
        return QStringLiteral("ADPCM4");
    case IsdCompression::Adpcm5:
        return QStringLiteral("ADPCM5");
    case IsdCompression::E2Adpcm2:
        return QStringLiteral("E2ADPCM2");
    case IsdCompression::E2Adpcm3:
        return QStringLiteral("E2ADPCM3");
    case IsdCompression::E2Adpcm4:
        return QStringLiteral("E2ADPCM4");
    case IsdCompression::E2Adpcm5:
        return QStringLiteral("E2ADPCM5");
    case IsdCompression::ULaw6:
        return QStringLiteral("ULAW6");
    case IsdCompression::ULaw7:
        return QStringLiteral("ULAW7");
    case IsdCompression::ULaw8:
        return QStringLiteral("ULAW8");
    case IsdCompression::DuLaw6:
        return QStringLiteral("DULAW6");
    case IsdCompression::DuLaw7:
        return QStringLiteral("DULAW7");
    case IsdCompression::DuLaw8:
        return QStringLiteral("DULAW8");
    case IsdCompression::Pcm8:
        return QStringLiteral("PCM8");
    case IsdCompression::Pcm10:
        return QStringLiteral("PCM10");
    case IsdCompression::Pcm12:
        return QStringLiteral("PCM12");
    case IsdCompression::MsvbrLow:
        return QStringLiteral("MSVBR_LOW");
    case IsdCompression::MsvbrModerate:
        return QStringLiteral("MSVBR_MOD");
    case IsdCompression::MsvbrHigh:
        return QStringLiteral("MSVBR_HIGH");
    default:
        return QStringLiteral("E2ADPCM4");
    }
}

bool Isd2360Codec::compressionFromIdString(const QString &id, IsdCompression &out)
{
    const QString u = id.trimmed().toUpper();
    for (IsdCompression c : allCompressions())
    {
        if (compressionIdString(c) == u || compressionName(c).toUpper() == u)
        {
            out = c;
            return true;
        }
    }
    return false;
}

QVector<IsdCompression> Isd2360Codec::allCompressions()
{
    return {
        IsdCompression::E2Adpcm4,
        IsdCompression::E2Adpcm2,
        IsdCompression::E2Adpcm3,
        IsdCompression::E2Adpcm5,
        IsdCompression::Adpcm2,
        IsdCompression::Adpcm3,
        IsdCompression::Adpcm4,
        IsdCompression::Adpcm5,
        IsdCompression::MsvbrLow,
        IsdCompression::MsvbrModerate,
        IsdCompression::MsvbrHigh,
        IsdCompression::ULaw6,
        IsdCompression::ULaw7,
        IsdCompression::ULaw8,
        IsdCompression::DuLaw6,
        IsdCompression::DuLaw7,
        IsdCompression::DuLaw8,
        IsdCompression::Pcm8,
        IsdCompression::Pcm10,
        IsdCompression::Pcm12,
    };
}

QString Isd2360Codec::formatCodeDescription(uint8_t formatCode)
{
    switch (formatCode & 0x1FU)
    {
    case 0x02:
        return QStringLiteral("ADPCM 2-bit");
    case 0x03:
        return QStringLiteral("ADPCM 3-bit");
    case 0x04:
        return QStringLiteral("ADPCM 4-bit");
    case 0x05:
        return QStringLiteral("ADPCM 5-bit");
    case 0x0A:
        return QStringLiteral("E2ADPCM 2-bit");
    case 0x0B:
        return QStringLiteral("E2ADPCM 3-bit");
    case 0x0C:
        return QStringLiteral("E2ADPCM 4-bit");
    case 0x0D:
        return QStringLiteral("E2ADPCM 5-bit");
    case 0x10:
        return QStringLiteral("uLaw 6-bit");
    case 0x11:
        return QStringLiteral("uLaw 7-bit");
    case 0x12:
        return QStringLiteral("uLaw 8-bit");
    case 0x14:
        return QStringLiteral("DuLaw 6-bit");
    case 0x15:
        return QStringLiteral("DuLaw 7-bit");
    case 0x16:
        return QStringLiteral("DuLaw 8-bit");
    case 0x18:
        return QStringLiteral("PCM 8-bit");
    case 0x19:
        return QStringLiteral("PCM 10-bit");
    case 0x1B:
        return QStringLiteral("PCM 12-bit");
    case 0x1C:
        return QStringLiteral("MSVBR");
    default:
        return QStringLiteral("Unknown (0x%1)")
            .arg(formatCode & 0x1FU, 2, 16, QLatin1Char('0'))
            .toUpper();
    }
}

bool Isd2360Codec::loadWavFile(const QString &filePath, WavAudio &out, QString *errorOut)
{
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly))
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Failed to open WAV file: %1").arg(filePath);
        }
        return false;
    }
    const QByteArray bytes = f.readAll();
    return loadWavBytes(bytes, out, errorOut);
}

bool Isd2360Codec::loadWavBytes(const QByteArray &wavBytes, WavAudio &out, QString *errorOut)
{
    out = WavAudio{};
    if (wavBytes.size() < 44)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("WAV file too small");
        }
        return false;
    }
    const uint8_t *p = reinterpret_cast<const uint8_t *>(wavBytes.constData());
    if (std::memcmp(p, "RIFF", 4) != 0 || std::memcmp(p + 8, "WAVE", 4) != 0)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid RIFF/WAVE header");
        }
        return false;
    }

    bool haveFmt = false;
    bool haveData = false;
    uint16_t audioFormat = 0;
    uint16_t channels = 0;
    uint32_t sampleRate = 0;
    uint16_t bitsPerSample = 0;
    const uint8_t *dataPtr = nullptr;
    uint32_t dataBytes = 0;

    int pos = 12;
    while (pos + 8 <= wavBytes.size())
    {
        const uint8_t *chunkId = p + pos;
        const uint32_t chunkSize = readLe32(p + pos + 4);
        const int payloadPos = pos + 8;
        if (payloadPos > wavBytes.size())
        {
            break;
        }
        const uint32_t avail = static_cast<uint32_t>(wavBytes.size() - payloadPos);
        const uint32_t safeLen = qMin(chunkSize, avail);

        if (std::memcmp(chunkId, "fmt ", 4) == 0 && safeLen >= 16)
        {
            audioFormat = readLe16(p + payloadPos);
            channels = readLe16(p + payloadPos + 2);
            sampleRate = readLe32(p + payloadPos + 4);
            bitsPerSample = readLe16(p + payloadPos + 14);
            // Support WAVE_FORMAT_EXTENSIBLE (0xFFFE) if subformat matches PCM/IEEE Float
            if (audioFormat == 0xFFFEU && safeLen >= 26)
            {
                audioFormat = readLe16(p + payloadPos + 24);
            }
            haveFmt = true;
        }
        else if (std::memcmp(chunkId, "data", 4) == 0)
        {
            dataPtr = p + payloadPos;
            dataBytes = safeLen;
            haveData = true;
        }

        const uint32_t padded = chunkSize + (chunkSize & 1U);
        if (payloadPos + static_cast<qint64>(padded) <= pos)
        {
            break;
        }
        pos = payloadPos + static_cast<int>(padded);
    }

    if (!haveFmt || !haveData || channels == 0 || sampleRate == 0)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("WAV missing fmt or data chunk");
        }
        return false;
    }

    const bool isPcm = (audioFormat == 1U);
    const bool isFloat = (audioFormat == 3U && bitsPerSample == 32);
    if (!isPcm && !isFloat)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Unsupported WAV format code %1 (only PCM / IEEE float supported)")
                            .arg(audioFormat);
        }
        return false;
    }
    if (isPcm && bitsPerSample != 8 && bitsPerSample != 16 && bitsPerSample != 24 &&
        bitsPerSample != 32)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Unsupported PCM bit depth: %1").arg(bitsPerSample);
        }
        return false;
    }

    const int bytesPerSample = bitsPerSample / 8;
    const int frameAlign = bytesPerSample * channels;
    const int totalFrames = static_cast<int>(dataBytes) / frameAlign;
    out.sampleRate = sampleRate;
    out.channels = channels;
    out.bitsPerSample = bitsPerSample;
    out.monoPcm.resize(totalFrames);

    for (int fIdx = 0; fIdx < totalFrames; ++fIdx)
    {
        double accum = 0.0;
        const uint8_t *framePtr = dataPtr + fIdx * frameAlign;
        for (int ch = 0; ch < channels; ++ch)
        {
            const uint8_t *sp = framePtr + ch * bytesPerSample;
            double v = 0.0;
            if (isFloat)
            {
                float fv = 0.0f;
                std::memcpy(&fv, sp, sizeof(float));
                v = static_cast<double>(fv) * 32767.0;
            }
            else if (bitsPerSample == 8)
            {
                v = (static_cast<int32_t>(sp[0]) - 128) * 256.0;
            }
            else if (bitsPerSample == 16)
            {
                const int16_t sv = static_cast<int16_t>(readLe16(sp));
                v = static_cast<double>(sv);
            }
            else if (bitsPerSample == 24)
            {
                int32_t raw24 = static_cast<int32_t>(sp[0]) |
                                (static_cast<int32_t>(sp[1]) << 8) |
                                (static_cast<int32_t>(sp[2]) << 16);
                if (raw24 & 0x800000)
                {
                    raw24 |= ~0xFFFFFF;
                }
                v = static_cast<double>(raw24 >> 8);
            }
            else if (bitsPerSample == 32)
            {
                const int32_t raw32 = static_cast<int32_t>(readLe32(sp));
                v = static_cast<double>(raw32 >> 16);
            }
            accum += v;
        }
        const int32_t rounded = static_cast<int32_t>(std::llround(accum / channels));
        out.monoPcm[fIdx] = clampI16(rounded);
    }
    return true;
}

QByteArray Isd2360Codec::saveWavBytes(const QVector<int16_t> &pcm, uint32_t sampleRate)
{
    const uint32_t dataBytes = static_cast<uint32_t>(pcm.size()) * 2U;
    QByteArray wav;
    wav.reserve(44 + static_cast<int>(dataBytes));
    wav.append("RIFF", 4);
    appendLe32(wav, 36U + dataBytes);
    wav.append("WAVE", 4);
    wav.append("fmt ", 4);
    appendLe32(wav, 16U);
    appendLe16(wav, 1U);  // PCM
    appendLe16(wav, 1U);  // Mono
    appendLe32(wav, sampleRate);
    appendLe32(wav, sampleRate * 2U);
    appendLe16(wav, 2U);
    appendLe16(wav, 16U);
    wav.append("data", 4);
    appendLe32(wav, dataBytes);
    for (int16_t s : pcm)
    {
        appendLe16(wav, static_cast<uint16_t>(s));
    }
    return wav;
}

QVector<int16_t> Isd2360Codec::resampleMono(const QVector<int16_t> &input,
                                            uint32_t srcHz,
                                            uint32_t dstHz)
{
    if (input.isEmpty() || srcHz == 0 || dstHz == 0 || srcHz == dstHz)
    {
        return input;
    }

    const int nIn = input.size();
    const double ratio = static_cast<double>(dstHz) / static_cast<double>(srcHz);
    const int nOut = qMax(1, static_cast<int>(std::llround(static_cast<double>(nIn) * ratio)));
    QVector<int16_t> out(nOut);

    constexpr int kHalfWing = 16;
    constexpr double kPi = 3.14159265358979323846;
    const double cutoff = qMin(1.0, ratio);
    const int windowSpan = qMax(1, static_cast<int>(std::ceil(kHalfWing / cutoff)));

    for (int o = 0; o < nOut; ++o)
    {
        const double srcPos = static_cast<double>(o) / ratio;
        const int center = static_cast<int>(std::floor(srcPos));
        const int iStart = qMax(0, center - windowSpan);
        const int iEnd = qMin(nIn - 1, center + windowSpan);
        double sum = 0.0;
        double weightSum = 0.0;
        for (int i = iStart; i <= iEnd; ++i)
        {
            const double dx = srcPos - static_cast<double>(i);
            const double scaled = dx * cutoff;
            double sinc = 1.0;
            if (std::abs(scaled) > 1e-8)
            {
                sinc = std::sin(kPi * scaled) / (kPi * scaled);
            }
            const double norm = dx / static_cast<double>(windowSpan);
            const double hann = (std::abs(norm) <= 1.0) ? (0.5 * (1.0 + std::cos(kPi * norm))) : 0.0;
            const double w = sinc * hann;
            sum += static_cast<double>(input[i]) * w;
            weightSum += w;
        }
        const double val = (weightSum > 1e-9) ? (sum / weightSum) : 0.0;
        out[o] = clampI16(static_cast<int32_t>(std::llround(val)));
    }
    return out;
}

QVector<int16_t> Isd2360Codec::normalizePcm(const QVector<int16_t> &input,
                                            double targetDbfs,
                                            double *appliedGainDbOut)
{
    if (appliedGainDbOut)
    {
        *appliedGainDbOut = 0.0;
    }
    if (input.isEmpty())
    {
        return input;
    }

    int32_t peak = 0;
    for (int16_t s : input)
    {
        const int32_t absVal = (s < 0) ? -static_cast<int32_t>(s) : static_cast<int32_t>(s);
        if (absVal > peak)
        {
            peak = absVal;
        }
    }
    if (peak <= 0)
    {
        return input;
    }

    const double targetPeak = 32767.0 * std::pow(10.0, targetDbfs / 20.0);
    const double scale = targetPeak / static_cast<double>(peak);
    if (appliedGainDbOut)
    {
        *appliedGainDbOut = 20.0 * std::log10(scale);
    }

    QVector<int16_t> out(input.size());
    for (int i = 0; i < input.size(); ++i)
    {
        out[i] = clampI16(static_cast<int32_t>(std::llround(static_cast<double>(input[i]) * scale)));
    }
    return out;
}

QVector<int16_t> Isd2360Codec::trimSilencePcm(const QVector<int16_t> &input,
                                              uint32_t sampleRate,
                                              double thresholdDbfs,
                                              int keepMarginMs,
                                              int *trimmedSamplesOut)
{
    if (trimmedSamplesOut)
    {
        *trimmedSamplesOut = 0;
    }
    if (input.isEmpty())
    {
        return input;
    }

    const int32_t thresh = qMax<int32_t>(
        1, static_cast<int32_t>(std::llround(32767.0 * std::pow(10.0, thresholdDbfs / 20.0))));

    int first = -1;
    int last = -1;
    for (int i = 0; i < input.size(); ++i)
    {
        const int32_t absVal =
            (input[i] < 0) ? -static_cast<int32_t>(input[i]) : static_cast<int32_t>(input[i]);
        if (absVal >= thresh)
        {
            if (first < 0)
            {
                first = i;
            }
            last = i;
        }
    }

    if (first < 0 || last < first)
    {
        return input;
    }

    const int marginSamples =
        (sampleRate > 0 && keepMarginMs > 0)
            ? static_cast<int>((static_cast<uint64_t>(sampleRate) * static_cast<uint64_t>(keepMarginMs)) /
                               1000ULL)
            : 0;
    const int keptStart = qMax(0, first - marginSamples);
    const int keptEnd = qMin(input.size() - 1, last + marginSamples);
    const int keptCount = keptEnd - keptStart + 1;
    if (trimmedSamplesOut)
    {
        *trimmedSamplesOut = input.size() - keptCount;
    }
    if (keptStart == 0 && keptEnd == input.size() - 1)
    {
        return input;
    }
    return input.mid(keptStart, keptCount);
}

bool Isd2360Codec::encodeVp(const QVector<int16_t> &monoPcmAtTargetRate,
                            IsdSampleRate sr,
                            IsdCompression comp,
                            QByteArray &encodedOut,
                            QString *errorOut)
{
    encodedOut.clear();
    if (monoPcmAtTargetRate.isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Input audio is empty");
        }
        return false;
    }

    const uint8_t srBits = static_cast<uint8_t>((static_cast<uint8_t>(sr) & 0x07U) << 5);
    const uint8_t fmtCode = compressionFormatCode(comp);
    const int nTotal = monoPcmAtTargetRate.size();

    BitWriter bw;
    bw.buf = &encodedOut;

    switch (comp)
    {
    case IsdCompression::ULaw6:
    case IsdCompression::ULaw7:
    case IsdCompression::ULaw8:
    case IsdCompression::DuLaw6:
    case IsdCompression::DuLaw7:
    case IsdCompression::DuLaw8:
    case IsdCompression::Pcm8:
    case IsdCompression::Pcm10:
    case IsdCompression::Pcm12:
    {
        const int chunkLim = chunkLimitForCompand(fmtCode);
        const bool ulawFix = (fmtCode == 0x10 || fmtCode == 0x11 || fmtCode == 0x14 || fmtCode == 0x15);
        uint8_t lastPcm12LowByte = 0U;
        int offset = 0;
        while (offset < nTotal)
        {
            const int cnt = qMin(chunkLim, nTotal - offset);
            bw.flushOnChunkEnd(ulawFix);
            if (fmtCode == 0x1BU && offset > 0)
            {
                // Official ISD_VPE2360 pads 1 byte after each 2726-sample (4089-byte) PCM12 chunk
                // so every full chunk payload aligns to 4090 bytes (4091 bytes including chunk header).
                encodedOut.append(static_cast<char>(lastPcm12LowByte));
            }
            encodedOut.append(static_cast<char>(srBits | fmtCode));

            QVector<uint16_t> codes;
            QVector<int16_t> recon;
            computeCompandCodes(monoPcmAtTargetRate, offset, cnt, fmtCode, codes, recon);
            writeCompandCodes(bw, codes, fmtCode);
            if (fmtCode == 0x1BU && !codes.isEmpty())
            {
                lastPcm12LowByte = static_cast<uint8_t>(codes.last() & 0xFFU);
            }
            offset += cnt;
        }
        // Official ISD-VPE omits partial trailing byte at end of VP for sub-byte compand
        break;
    }

    case IsdCompression::Adpcm2:
    case IsdCompression::Adpcm3:
    case IsdCompression::Adpcm4:
    case IsdCompression::Adpcm5:
    {
        const int bits = (comp == IsdCompression::Adpcm2)   ? 2
                         : (comp == IsdCompression::Adpcm3) ? 3
                         : (comp == IsdCompression::Adpcm4) ? 4
                                                            : 5;
        const int chunkLim = chunkLimitForAdpcm(bits);
        int offset = 0;
        WadpcmState st;
        st.bits = bits;
        st.tbl = 0;
        st.k1Idx = 4;
        st.k2Idx = 4;

        while (offset < nTotal)
        {
            const int cnt = qMin(chunkLim, nTotal - offset);
            bw.flushOnChunkEnd(false);
            encodedOut.append(static_cast<char>(srBits | fmtCode));

            st.stepIdx = 0;
            st.prev1 = 0;
            st.prev2 = 0;
            const int16_t s0 = static_cast<int16_t>(monoPcmAtTargetRate[offset] & 0xFFC0);
            const uint8_t hdr0 = static_cast<uint8_t>(((st.stepIdx << 2) & 0xFC) | ((s0 >> 14) & 0x03));
            const uint8_t hdr1 = static_cast<uint8_t>((s0 >> 6) & 0xFF);
            encodedOut.append(static_cast<char>(hdr0));
            encodedOut.append(static_cast<char>(hdr1));
            st.prev1 = static_cast<int16_t>(s0 >> kWadpcmShift);

            for (int i = 1; i < cnt; ++i)
            {
                const int32_t in14 = static_cast<int32_t>(monoPcmAtTargetRate[offset + i]) >> kWadpcmShift;
                const int32_t pred = wadpcmPredict(st);
                const uint8_t code = wadpcmEncodeSample(in14, pred, st);
                (void)wadpcmDecodeSample(code, st);
                bw.writeBits(code, bits);
            }
            offset += cnt;
        }
        break;
    }

    case IsdCompression::E2Adpcm2:
    case IsdCompression::E2Adpcm3:
    case IsdCompression::E2Adpcm4:
    case IsdCompression::E2Adpcm5:
    {
        const int bits = (comp == IsdCompression::E2Adpcm2)   ? 2
                         : (comp == IsdCompression::E2Adpcm3) ? 3
                         : (comp == IsdCompression::E2Adpcm4) ? 4
                                                              : 5;
        encodedOut.append(static_cast<char>(srBits | fmtCode));

        WadpcmState st;
        st.bits = bits;
        int offset = 0;
        while (offset < nTotal)
        {
            const int cnt = qMin(kFrameSamples, nTotal - offset);
            const E2FrameResult res = searchBestE2Frame(monoPcmAtTargetRate, offset, cnt, bits, st);
            const uint8_t hdr0 = static_cast<uint8_t>(((res.maxStepIdx << 2) & 0xFC) | (res.bestTbl & 0x03));
            const uint8_t hdr1 = static_cast<uint8_t>(((res.bestK2 & 0x0F) << 4) | (res.bestK1 & 0x0F));
            encodedOut.append(static_cast<char>(hdr0));
            encodedOut.append(static_cast<char>(hdr1));
            bw.resetAligned();
            for (int i = 0; i < cnt; ++i)
            {
                bw.writeBits(res.codes[i], bits);
            }
            st = res.endState;
            offset += cnt;
        }
        break;
    }

    case IsdCompression::MsvbrLow:
    case IsdCompression::MsvbrModerate:
    case IsdCompression::MsvbrHigh:
    {
        const double silMv = (comp == IsdCompression::MsvbrHigh)       ? 0.5
                             : (comp == IsdCompression::MsvbrModerate) ? 1.0
                                                                       : 2.0;
        const double targetSnr = (comp == IsdCompression::MsvbrHigh)       ? 46.0
                                 : (comp == IsdCompression::MsvbrModerate) ? 38.0
                                                                           : 34.0;
        static constexpr uint8_t kCompandCands[9] = {
            0x14, 0x10, 0x15, 0x11, 0x16, 0x12, 0x18, 0x19, 0x1B};

        encodedOut.append(static_cast<char>(srBits | 0x1CU));
        WadpcmState st;
        int offset = 0;
        while (offset < nTotal)
        {
            const int cnt = qMin(kFrameSamples, nTotal - offset);
            bool chosen = false;

            for (int bits = 2; bits <= 5; ++bits)
            {
                const E2FrameResult res =
                    searchBestE2Frame(monoPcmAtTargetRate, offset, cnt, bits, st);
                double errSq16 = 0.0;
                for (int i = 0; i < cnt; ++i)
                {
                    const double rec16 = static_cast<double>(res.recon14[i] << kWadpcmShift);
                    const double d = static_cast<double>(monoPcmAtTargetRate[offset + i]) - rec16;
                    errSq16 += d * d;
                }
                double errMv = 0.0;
                double snr = 0.0;
                computeFrameMetrics(monoPcmAtTargetRate, offset, cnt, errSq16, errMv, snr);
                if (errMv < silMv || snr >= targetSnr)
                {
                    const uint8_t frameFmt = static_cast<uint8_t>(0x08 + bits);
                    encodedOut.append(static_cast<char>(srBits | frameFmt));
                    const uint8_t hdr0 = static_cast<uint8_t>(
                        ((res.maxStepIdx << 2) & 0xFC) | (res.bestTbl & 0x03));
                    const uint8_t hdr1 = static_cast<uint8_t>(
                        ((res.bestK2 & 0x0F) << 4) | (res.bestK1 & 0x0F));
                    encodedOut.append(static_cast<char>(hdr0));
                    encodedOut.append(static_cast<char>(hdr1));
                    bw.resetAligned();
                    for (int i = 0; i < cnt; ++i)
                    {
                        bw.writeBits(res.codes[i], bits);
                    }
                    st = res.endState;
                    chosen = true;
                    break;
                }
            }

            if (!chosen)
            {
                uint8_t pickedFmt = 0x1B;
                QVector<uint16_t> pickedCodes;
                QVector<int16_t> pickedRecon;

                for (uint8_t candFmt : kCompandCands)
                {
                    QVector<uint16_t> candCodes;
                    QVector<int16_t> candRecon;
                    computeCompandCodes(monoPcmAtTargetRate, offset, cnt, candFmt, candCodes,
                                        candRecon);
                    double errSq16 = 0.0;
                    for (int i = 0; i < cnt; ++i)
                    {
                        const double d =
                            static_cast<double>(monoPcmAtTargetRate[offset + i] - candRecon[i]);
                        errSq16 += d * d;
                    }
                    double errMv = 0.0;
                    double snr = 0.0;
                    computeFrameMetrics(monoPcmAtTargetRate, offset, cnt, errSq16, errMv, snr);
                    if (errMv < silMv || snr >= targetSnr || candFmt == 0x1B)
                    {
                        pickedFmt = candFmt;
                        pickedCodes = candCodes;
                        pickedRecon = candRecon;
                        break;
                    }
                }
                encodedOut.append(static_cast<char>(srBits | pickedFmt));
                bw.resetAligned();
                writeCompandCodes(bw, pickedCodes, pickedFmt);
                // Keep WADPCM history coherent across non-ADPCM frames
                if (cnt >= 2)
                {
                    st.prev2 = static_cast<int16_t>(pickedRecon[cnt - 2] >> kWadpcmShift);
                    st.prev1 = static_cast<int16_t>(pickedRecon[cnt - 1] >> kWadpcmShift);
                }
                else if (cnt == 1)
                {
                    st.prev2 = st.prev1;
                    st.prev1 = static_cast<int16_t>(pickedRecon[0] >> kWadpcmShift);
                }
            }
            offset += cnt;
        }
        break;
    }
    }

    return true;
}

bool Isd2360Codec::decodeVp(const QByteArray &encodedVp, DecodedVp &out, QString *errorOut)
{
    out = DecodedVp{};
    if (encodedVp.size() < 2)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Voice Prompt payload too small");
        }
        return false;
    }

    const uint8_t *data = reinterpret_cast<const uint8_t *>(encodedVp.constData());
    const int size = encodedVp.size();
    const uint8_t firstHdr = data[0];
    out.sampleRate = sampleRateFromCode(firstHdr >> 5);
    out.formatCode = firstHdr & 0x1FU;

    auto isCompand = [](uint8_t f) {
        return f == 0x10 || f == 0x11 || f == 0x12 || f == 0x14 || f == 0x15 || f == 0x16 ||
               f == 0x18 || f == 0x19 || f == 0x1B;
    };

    if (isCompand(out.formatCode))
    {
        int pos = 0;
        const int chunkLim = chunkLimitForCompand(out.formatCode);
        while (pos < size)
        {
            const uint8_t chunkHdr = data[pos++];
            const uint8_t f = chunkHdr & 0x1FU;
            const int bits = compandBitWidth(f);
            const int chunkMaxBytes = (chunkLim * bits + 7) / 8;
            const int chunkAvail = qMin(size - pos, chunkMaxBytes);
            if (chunkAvail <= 0)
            {
                break;
            }
            BitReader br{data + pos, chunkAvail, 0, 0x80U};
            const int maxSamplesByBytes = (chunkAvail * 8) / bits;
            decodeCompandChunk(br, qMin(chunkLim, maxSamplesByBytes), f, out.pcm);
            pos += chunkMaxBytes;
            if (f == 0x1BU && pos < size)
            {
                // Skip 1 inter-chunk alignment pad byte emitted for PCM 12-bit (4089 + 1 = 4090 bytes)
                ++pos;
            }
        }
        return !out.pcm.isEmpty();
    }

    if (out.formatCode >= 0x02 && out.formatCode <= 0x05)
    {
        const int bits = static_cast<int>(out.formatCode);
        const int chunkLim = chunkLimitForAdpcm(bits);
        int pos = 0;
        WadpcmState st;
        st.bits = bits;
        st.tbl = 0;
        st.k1Idx = 4;
        st.k2Idx = 4;

        while (pos + 3 <= size)
        {
            ++pos; // chunk VP header byte
            const uint8_t hdr0 = data[pos++];
            const uint8_t hdr1 = data[pos++];
            st.stepIdx = static_cast<int16_t>((hdr0 >> 2) & 0x3F);
            int32_t s0 = static_cast<int32_t>(
                static_cast<int16_t>(((hdr0 & 0x03) << 14) | (hdr1 << 6)));
            out.pcm.append(clampI16(s0));
            st.prev1 = static_cast<int16_t>(s0 >> kWadpcmShift);
            st.prev2 = 0;

            const int remainingSamples = chunkLim - 1;
            const int chunkPayloadBytes = (remainingSamples * bits + 7) / 8;
            const int avail = qMin(size - pos, chunkPayloadBytes);
            BitReader br{data + pos, avail, 0, 0x80U};
            for (int i = 0; i < remainingSamples && br.hasMoreBits(bits); ++i)
            {
                const uint8_t code = static_cast<uint8_t>(br.readBits(bits));
                const int16_t s14 = wadpcmDecodeSample(code, st);
                out.pcm.append(clampI16(static_cast<int32_t>(s14) << kWadpcmShift));
            }
            pos += chunkPayloadBytes;
        }
        return !out.pcm.isEmpty();
    }

    if (out.formatCode >= 0x0A && out.formatCode <= 0x0D)
    {
        const int bits = static_cast<int>(out.formatCode - 0x08);
        WadpcmState st;
        st.bits = bits;
        int pos = 1;
        while (pos + 2 <= size)
        {
            const uint8_t hdr0 = data[pos++];
            const uint8_t hdr1 = data[pos++];
            st.maxStepIdx = static_cast<int16_t>((hdr0 >> 2) & 0x3F);
            st.tbl = hdr0 & 0x03;
            st.k2Idx = (hdr1 >> 4) & 0x07;
            st.k1Idx = hdr1 & 0x07;

            const int frameBytes = (kFrameSamples * bits + 7) / 8;
            const int avail = qMin(size - pos, frameBytes);
            if (avail <= 0)
            {
                break;
            }
            BitReader br{data + pos, avail, 0, 0x80U};
            const int maxSamples = qMin(kFrameSamples, (avail * 8) / bits);
            for (int i = 0; i < maxSamples && br.hasMoreBits(bits); ++i)
            {
                const uint8_t code = static_cast<uint8_t>(br.readBits(bits));
                const int16_t s14 = wadpcmDecodeSample(code, st);
                out.pcm.append(clampI16(static_cast<int32_t>(s14) << kWadpcmShift));
            }
            pos += avail;
        }
        return !out.pcm.isEmpty();
    }

    if (out.formatCode == 0x1C)
    {
        WadpcmState st;
        int pos = 1;
        while (pos < size)
        {
            const uint8_t modeHdr = data[pos++];
            const uint8_t f = modeHdr & 0x1F;
            if (f >= 0x0A && f <= 0x0D)
            {
                if (pos + 2 > size)
                {
                    break;
                }
                const int bits = static_cast<int>(f - 0x08);
                st.bits = bits;
                const uint8_t hdr0 = data[pos++];
                const uint8_t hdr1 = data[pos++];
                st.maxStepIdx = static_cast<int16_t>((hdr0 >> 2) & 0x3F);
                st.tbl = hdr0 & 0x03;
                st.k2Idx = (hdr1 >> 4) & 0x07;
                st.k1Idx = hdr1 & 0x07;

                const int frameBytes = (kFrameSamples * bits + 7) / 8;
                const int avail = qMin(size - pos, frameBytes);
                if (avail <= 0)
                {
                    break;
                }
                BitReader br{data + pos, avail, 0, 0x80U};
                const int maxSamples = qMin(kFrameSamples, (avail * 8) / bits);
                for (int i = 0; i < maxSamples && br.hasMoreBits(bits); ++i)
                {
                    const uint8_t code = static_cast<uint8_t>(br.readBits(bits));
                    const int16_t s14 = wadpcmDecodeSample(code, st);
                    out.pcm.append(clampI16(static_cast<int32_t>(s14) << kWadpcmShift));
                }
                pos += avail;
            }
            else if (isCompand(f))
            {
                const int bits = compandBitWidth(f);
                const int frameBytes = (kFrameSamples * bits + 7) / 8;
                const int avail = qMin(size - pos, frameBytes);
                if (avail <= 0)
                {
                    break;
                }
                const int before = out.pcm.size();
                BitReader br{data + pos, avail, 0, 0x80U};
                decodeCompandChunk(br, qMin(kFrameSamples, (avail * 8) / bits), f, out.pcm);
                const int added = out.pcm.size() - before;
                if (added >= 2)
                {
                    st.prev2 = static_cast<int16_t>(out.pcm[before + added - 2] >> kWadpcmShift);
                    st.prev1 = static_cast<int16_t>(out.pcm[before + added - 1] >> kWadpcmShift);
                }
                else if (added == 1)
                {
                    st.prev2 = st.prev1;
                    st.prev1 = static_cast<int16_t>(out.pcm[before] >> kWadpcmShift);
                }
                pos += avail;
            }
            else
            {
                if (errorOut)
                {
                    *errorOut = QStringLiteral("Unsupported MSVBR inner format 0x%1")
                                    .arg(f, 2, 16, QLatin1Char('0'));
                }
                return false;
            }
        }
        return !out.pcm.isEmpty();
    }

    if (errorOut)
    {
        *errorOut = QStringLiteral("Unsupported VP format code 0x%1")
                        .arg(out.formatCode, 2, 16, QLatin1Char('0'));
    }
    return false;
}

} // namespace CherryLink
