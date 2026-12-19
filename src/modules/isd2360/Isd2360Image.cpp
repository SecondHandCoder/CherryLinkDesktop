#include "modules/isd2360/Isd2360Image.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUuid>
#include <cstring>

namespace CherryLink
{
namespace
{

constexpr uint8_t kFixedTrailer[Isd2360Image::kTrailerLen] = {
    0x00, 0xFF, 0xFF, 0x3B, 0x44, 0x62, 0x3B, 0x50,
    0x6E, 0x1E, 0x38, 0x00, 0x00, 0x00, 0x00};

inline void appendU16Le(QByteArray &b, uint16_t v)
{
    b.append(static_cast<char>(v & 0xFFU));
    b.append(static_cast<char>((v >> 8) & 0xFFU));
}

inline void appendU24Le(QByteArray &b, uint32_t v)
{
    b.append(static_cast<char>(v & 0xFFU));
    b.append(static_cast<char>((v >> 8) & 0xFFU));
    b.append(static_cast<char>((v >> 16) & 0xFFU));
}

inline uint16_t readU16Le(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline uint32_t readU24Le(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16);
}

QByteArray parseHexBytes(const QString &hexStr, bool *okOut = nullptr)
{
    QString clean = hexStr;
    clean.remove(QRegularExpression(QStringLiteral("[^0-9a-fA-F]")));
    if ((clean.size() % 2) != 0)
    {
        if (okOut)
        {
            *okOut = false;
        }
        return {};
    }
    QByteArray out = QByteArray::fromHex(clean.toLatin1());
    if (okOut)
    {
        *okOut = true;
    }
    return out;
}

QString sanitizeCSymbol(const QString &raw)
{
    QString out;
    out.reserve(raw.size());
    for (QChar ch : raw)
    {
        if (ch.isLetterOrNumber() || ch == QLatin1Char('_'))
        {
            out.append(ch.toUpper());
        }
        else
        {
            out.append(QLatin1Char('_'));
        }
    }
    if (out.isEmpty() || out.at(0).isDigit())
    {
        out.prepend(QLatin1Char('_'));
    }
    return out;
}

QString opTypeToString(IsdVmOpType t)
{
    switch (t)
    {
    case IsdVmOpType::CfgWrite:
        return QStringLiteral("CFG");
    case IsdVmOpType::PlayVp:
        return QStringLiteral("PLAY_VP");
    case IsdVmOpType::LoopVp:
        return QStringLiteral("LOOP_VP");
    case IsdVmOpType::WaitCntrInt:
        return QStringLiteral("WAIT_CNTR_INT");
    case IsdVmOpType::ExeVm:
        return QStringLiteral("EXE_VM");
    case IsdVmOpType::PowerDown:
        return QStringLiteral("PD");
    case IsdVmOpType::Finish:
        return QStringLiteral("FINISH");
    case IsdVmOpType::RawHex:
    default:
        return QStringLiteral("RAW_HEX");
    }
}

IsdVmOpType opTypeFromString(const QString &s)
{
    const QString u = s.trimmed().toUpper();
    if (u == QStringLiteral("CFG"))
        return IsdVmOpType::CfgWrite;
    if (u == QStringLiteral("PLAY_VP"))
        return IsdVmOpType::PlayVp;
    if (u == QStringLiteral("LOOP_VP"))
        return IsdVmOpType::LoopVp;
    if (u == QStringLiteral("WAIT_CNTR_INT"))
        return IsdVmOpType::WaitCntrInt;
    if (u == QStringLiteral("EXE_VM"))
        return IsdVmOpType::ExeVm;
    if (u == QStringLiteral("PD"))
        return IsdVmOpType::PowerDown;
    if (u == QStringLiteral("FINISH"))
        return IsdVmOpType::Finish;
    return IsdVmOpType::RawHex;
}

} // namespace

QVector<IsdNamedReg> Isd2360Image::namedConfigRegisters()
{
    return {
        {0x00, QStringLiteral("CFG00"), QStringLiteral("CLK_CFG0 (Clock / Oscillator Source)")},
        {0x01, QStringLiteral("CFG01"), QStringLiteral("CLK_CFG1 (System Clock Divider)")},
        {0x02, QStringLiteral("CFG02"), QStringLiteral("PATH_CFG (Audio Path & Mixer)")},
        {0x03, QStringLiteral("CFG03"), QStringLiteral("VOL_CTRL (Volume Attenuation)")},
        {0x04, QStringLiteral("CFG04"), QStringLiteral("ANA_CFG (Analog / Bias Control)")},
        {0x05, QStringLiteral("CFG05"), QStringLiteral("PWM_SPK (Class-D Speaker Driver)")},
        {0x06, QStringLiteral("CFG06"), QStringLiteral("ADC_CFG (ADC / Pre-amp)")},
        {0x08, QStringLiteral("CFG08"), QStringLiteral("CH0_CNTR (Channel 0 Loop/Event Counter)")},
        {0x09, QStringLiteral("CFG09"), QStringLiteral("CH1_CNTR (Channel 1 Loop/Event Counter)")},
        {0x0A, QStringLiteral("CFG0A"), QStringLiteral("CH2_CNTR (Channel 2 Loop/Event Counter)")},
        {0x19, QStringLiteral("CFG19"), QStringLiteral("GPIO_DO (GPIO Output Data)")},
        {0x1A, QStringLiteral("CFG1A"), QStringLiteral("GPIO_OE (GPIO Output Enable)")},
        {0x1B, QStringLiteral("CFG1B"), QStringLiteral("GPIO_PE (GPIO Pull Enable)")},
        {0x1C, QStringLiteral("CFG1C"), QStringLiteral("GPIO_DIN (GPIO Input Data, RO)")},
        {0x1D, QStringLiteral("CFG1D"), QStringLiteral("GPIO_PS (GPIO Pull Select)")},
        {0x1E, QStringLiteral("CFG1E"), QStringLiteral("AF1 (GPIO Alternate Function 1)")},
        {0x1F, QStringLiteral("CFG1F"), QStringLiteral("AF0 (GPIO Alternate Function 0 / Bit4=RDY)")},
    };
}

IsdProject Isd2360Image::createDefaultProject()
{
    IsdProject proj;
    proj.mpCfg = 0xCF;
    proj.pmp = 0x0000;
    proj.flashCapacityBytes = kDefaultFlashBytes;

    IsdVmStep pathCfgStep;
    pathCfgStep.type = IsdVmOpType::CfgWrite;
    pathCfgStep.regAddr = 0x02U;
    pathCfgStep.regVal = 0x44U;

    IsdVmStep finishStep;
    finishStep.type = IsdVmOpType::Finish;

    IsdVmItem poi;
    poi.name = QStringLiteral("POI");
    poi.isSystem = true;
    poi.steps = {pathCfgStep, finishStep};

    IsdVmItem pu;
    pu.name = QStringLiteral("PU");
    pu.isSystem = true;

    IsdVmItem wakeup;
    wakeup.name = QStringLiteral("WAKEUP");
    wakeup.isSystem = true;
    wakeup.steps = {pathCfgStep, finishStep};

    proj.vms = {poi, pu, wakeup};
    return proj;
}

bool Isd2360Image::encodeVpItem(IsdVpItem &item, QString *errorOut)
{
    if (item.rawPcm.isEmpty() && !item.sourceWavPath.isEmpty())
    {
        WavAudio wav;
        if (!Isd2360Codec::loadWavFile(item.sourceWavPath, wav, errorOut))
        {
            return false;
        }
        item.sourceSampleRate = wav.sampleRate;
        item.rawPcm = wav.monoPcm;
    }

    if (item.rawPcm.isEmpty())
    {
        if (!item.encodedBytes.isEmpty())
        {
            // Imported from .mem without original PCM: keep encodedBytes
            return true;
        }
        if (errorOut)
        {
            *errorOut = QStringLiteral("VP '%1' has no PCM samples").arg(item.name);
        }
        return false;
    }

    const uint32_t targetHz = Isd2360Codec::sampleRateHz(item.targetSampleRate);
    item.durationSec =
        static_cast<double>(item.rawPcm.size()) / qMax<uint32_t>(1U, item.sourceSampleRate);

    const QVector<int16_t> resampled =
        Isd2360Codec::resampleMono(item.rawPcm, item.sourceSampleRate, targetHz);
    return Isd2360Codec::encodeVp(resampled, item.targetSampleRate, item.compression,
                                  item.encodedBytes, errorOut);
}

QVector<int16_t> Isd2360Image::previewDecodedPcm(const IsdVpItem &item,
                                                   uint32_t *outSampleRateHz,
                                                   QString *errorOut)
{
    if (!item.encodedBytes.isEmpty())
    {
        DecodedVp dec;
        if (Isd2360Codec::decodeVp(item.encodedBytes, dec, errorOut))
        {
            if (outSampleRateHz)
            {
                *outSampleRateHz = Isd2360Codec::sampleRateHz(dec.sampleRate);
            }
            return dec.pcm;
        }
    }
    if (outSampleRateHz)
    {
        *outSampleRateHz = item.sourceSampleRate;
    }
    return item.rawPcm;
}

bool Isd2360Image::compileVmSteps(const QVector<IsdVmStep> &steps,
                                  int numVMs,
                                  QByteArray &bytesOut,
                                  QString *errorOut)
{
    bytesOut.clear();
    if (steps.isEmpty())
    {
        return true;
    }

    for (int i = 0; i < steps.size(); ++i)
    {
        const IsdVmStep &st = steps[i];
        switch (st.type)
        {
        case IsdVmOpType::CfgWrite:
            bytesOut.append(static_cast<char>(0xB8));
            bytesOut.append(static_cast<char>(st.regAddr));
            bytesOut.append(static_cast<char>(st.regVal));
            break;

        case IsdVmOpType::PlayVp:
        {
            const uint16_t globalIdx = static_cast<uint16_t>(numVMs + qMax(0, st.vpIndex));
            bytesOut.append(static_cast<char>(0xA6));
            bytesOut.append(static_cast<char>((globalIdx >> 8) & 0xFF));
            bytesOut.append(static_cast<char>(globalIdx & 0xFF));
            break;
        }

        case IsdVmOpType::LoopVp:
        {
            const uint16_t globalIdx = static_cast<uint16_t>(numVMs + qMax(0, st.vpIndex));
            bytesOut.append(static_cast<char>(0xA4));
            bytesOut.append(static_cast<char>((globalIdx >> 8) & 0xFF));
            bytesOut.append(static_cast<char>(globalIdx & 0xFF));
            bytesOut.append(static_cast<char>((st.loopCount >> 8) & 0xFF));
            bytesOut.append(static_cast<char>(st.loopCount & 0xFF));
            bytesOut.append(static_cast<char>(0xFF));
            break;
        }

        case IsdVmOpType::WaitCntrInt:
            bytesOut.append(static_cast<char>(0xEE));
            bytesOut.append(static_cast<char>(0x00));
            bytesOut.append(static_cast<char>(0x00));
            break;

        case IsdVmOpType::ExeVm:
        {
            const uint16_t targetVm = static_cast<uint16_t>(qMax(0, st.vmIndex));
            bytesOut.append(static_cast<char>(0xB0));
            bytesOut.append(static_cast<char>((targetVm >> 8) & 0xFF));
            bytesOut.append(static_cast<char>(targetVm & 0xFF));
            break;
        }

        case IsdVmOpType::PowerDown:
            bytesOut.append(static_cast<char>(0x12));
            break;

        case IsdVmOpType::Finish:
            bytesOut.append(static_cast<char>(0xFF));
            break;

        case IsdVmOpType::RawHex:
        {
            bool ok = false;
            const QByteArray raw = parseHexBytes(st.rawHex, &ok);
            if (!ok)
            {
                if (errorOut)
                {
                    *errorOut = QStringLiteral("Invalid RawHex bytes at step %1").arg(i + 1);
                }
                return false;
            }
            bytesOut.append(raw);
            break;
        }
        }
    }
    return true;
}

QVector<IsdVmStep> Isd2360Image::decompileVmBytes(const QByteArray &bytes, int numVMs)
{
    QVector<IsdVmStep> out;
    const uint8_t *p = reinterpret_cast<const uint8_t *>(bytes.constData());
    const int n = bytes.size();
    int i = 0;

    while (i < n)
    {
        const uint8_t op = p[i];
        if (op == 0xB8 && i + 3 <= n)
        {
            // Keep 3-byte WR_CFG_REG; consecutive multi-byte writes fall back to RawHex if needed
            IsdVmStep st;
            st.type = IsdVmOpType::CfgWrite;
            st.regAddr = p[i + 1];
            st.regVal = p[i + 2];
            out.append(st);
            i += 3;
        }
        else if (op == 0xA6 && i + 3 <= n)
        {
            const uint16_t gIdx = static_cast<uint16_t>((p[i + 1] << 8) | p[i + 2]);
            if (gIdx >= numVMs)
            {
                IsdVmStep st;
                st.type = IsdVmOpType::PlayVp;
                st.vpIndex = gIdx - numVMs;
                out.append(st);
                i += 3;
            }
            else
            {
                IsdVmStep st;
                st.type = IsdVmOpType::RawHex;
                st.rawHex = QString::fromLatin1(bytes.mid(i, 3).toHex(' ').toUpper());
                out.append(st);
                i += 3;
            }
        }
        else if (op == 0xA4 && i + 6 <= n && p[i + 5] == 0xFF)
        {
            const uint16_t gIdx = static_cast<uint16_t>((p[i + 1] << 8) | p[i + 2]);
            const uint16_t cnt = static_cast<uint16_t>((p[i + 3] << 8) | p[i + 4]);
            if (gIdx >= numVMs)
            {
                IsdVmStep st;
                st.type = IsdVmOpType::LoopVp;
                st.vpIndex = gIdx - numVMs;
                st.loopCount = cnt;
                out.append(st);
                i += 6;
            }
            else
            {
                IsdVmStep st;
                st.type = IsdVmOpType::RawHex;
                st.rawHex = QString::fromLatin1(bytes.mid(i, 6).toHex(' ').toUpper());
                out.append(st);
                i += 6;
            }
        }
        else if (op == 0xEE && i + 3 <= n && p[i + 1] == 0x00 && p[i + 2] == 0x00)
        {
            IsdVmStep st;
            st.type = IsdVmOpType::WaitCntrInt;
            out.append(st);
            i += 3;
        }
        else if (op == 0xB0 && i + 3 <= n)
        {
            IsdVmStep st;
            st.type = IsdVmOpType::ExeVm;
            st.vmIndex = static_cast<int>((p[i + 1] << 8) | p[i + 2]);
            out.append(st);
            i += 3;
        }
        else if (op == 0x12)
        {
            IsdVmStep st;
            st.type = IsdVmOpType::PowerDown;
            out.append(st);
            ++i;
        }
        else if (op == 0xFF)
        {
            IsdVmStep st;
            st.type = IsdVmOpType::Finish;
            out.append(st);
            ++i;
        }
        else
        {
            IsdVmStep st;
            st.type = IsdVmOpType::RawHex;
            st.rawHex = QString::fromLatin1(bytes.mid(i).toHex(' ').toUpper());
            out.append(st);
            break;
        }
    }
    return out;
}

bool Isd2360Image::buildImage(IsdProject &project, IsdBuiltImage &out, QString *errorOut)
{
    out = IsdBuiltImage{};
    if (project.vms.size() < 3)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Project must define at least 3 system VMs (POI, PU, WAKEUP)");
        }
        return false;
    }

    const int numVMs = project.vms.size();
    const int numVPs = project.vps.size();

    for (int i = 0; i < numVPs; ++i)
    {
        if (project.vps[i].encodedBytes.isEmpty())
        {
            if (!encodeVpItem(project.vps[i], errorOut))
            {
                return false;
            }
        }
    }

    QVector<QByteArray> compiledVms(numVMs);
    for (int i = 0; i < numVMs; ++i)
    {
        if (!compileVmSteps(project.vms[i].steps, numVMs, compiledVms[i], errorOut))
        {
            return false;
        }
    }

    const uint32_t headerLen = 5U + static_cast<uint32_t>((numVMs + numVPs) * 6) + kTrailerLen;
    uint32_t cursor = headerLen;

    out.vpStartAddrs.resize(numVPs);
    out.vpEndAddrs.resize(numVPs);
    for (int i = 0; i < numVPs; ++i)
    {
        const uint32_t sz = static_cast<uint32_t>(project.vps[i].encodedBytes.size());
        if (sz == 0)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("VP %1 is empty").arg(i);
            }
            return false;
        }
        out.vpStartAddrs[i] = cursor;
        out.vpEndAddrs[i] = cursor + sz - 1U;
        cursor += sz;
    }

    out.vmStartAddrs.resize(numVMs);
    out.vmEndAddrs.resize(numVMs);
    for (int i = 0; i < numVMs; ++i)
    {
        const uint32_t sz = static_cast<uint32_t>(compiledVms[i].size());
        if (sz == 0)
        {
            out.vmStartAddrs[i] = 0xFFFFFFU;
            out.vmEndAddrs[i] = 0xFFFFFFU;
        }
        else
        {
            out.vmStartAddrs[i] = cursor;
            out.vmEndAddrs[i] = cursor + sz - 1U;
            cursor += sz;
        }
    }

    out.usedBytes = cursor;
    out.num4KbBlocks = static_cast<uint16_t>((cursor + 4095U) / 4096U);
    const uint32_t paddedSize = static_cast<uint32_t>(out.num4KbBlocks) * 4096U;
    if (project.flashCapacityBytes > 0 && paddedSize > project.flashCapacityBytes)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Image size (%1 bytes / %2 blocks) exceeds chip capacity (%3 bytes)")
                            .arg(paddedSize)
                            .arg(out.num4KbBlocks)
                            .arg(project.flashCapacityBytes);
        }
        return false;
    }

    QByteArray img;
    img.reserve(static_cast<int>(paddedSize));
    img.append(static_cast<char>(project.mpCfg));
    appendU16Le(img, out.num4KbBlocks);
    appendU16Le(img, project.pmp);

    for (int i = 0; i < numVMs; ++i)
    {
        appendU24Le(img, out.vmStartAddrs[i]);
        appendU24Le(img, out.vmEndAddrs[i]);
    }
    for (int i = 0; i < numVPs; ++i)
    {
        appendU24Le(img, out.vpStartAddrs[i]);
        appendU24Le(img, out.vpEndAddrs[i]);
    }
    img.append(reinterpret_cast<const char *>(kFixedTrailer), kTrailerLen);

    for (int i = 0; i < numVPs; ++i)
    {
        img.append(project.vps[i].encodedBytes);
    }
    for (int i = 0; i < numVMs; ++i)
    {
        if (!compiledVms[i].isEmpty())
        {
            img.append(compiledVms[i]);
        }
    }
    if (static_cast<uint32_t>(img.size()) < paddedSize)
    {
        img.append(static_cast<int>(paddedSize - static_cast<uint32_t>(img.size())),
                   static_cast<char>(0xFF));
    }

    out.binary = img;
    return true;
}

bool Isd2360Image::parseImage(const QByteArray &binary, IsdProject &projectOut, QString *errorOut)
{
    projectOut = createDefaultProject();
    if (binary.size() < 5 + 3 * 6 + kTrailerLen)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Image too small to contain ISD2360 Sector 0 table");
        }
        return false;
    }

    const uint8_t *p = reinterpret_cast<const uint8_t *>(binary.constData());
    const uint32_t len = static_cast<uint32_t>(binary.size());

    projectOut.mpCfg = p[0];
    const uint16_t numBlocks = readU16Le(p + 1);
    projectOut.pmp = readU16Le(p + 3);
    if (numBlocks == 0)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid ISD2360 image: 0 blocks");
        }
        return false;
    }

    // Locate the 15-byte fixed trailer starting after at least 3 VM entries (offset 23+)
    int trailerPos = -1;
    const int maxSearch = qMin<int>(binary.size() - kTrailerLen, 4096 - kTrailerLen);
    for (int off = 5 + 3 * 6; off <= maxSearch; off += 6)
    {
        if (std::memcmp(p + off, kFixedTrailer, kTrailerLen) == 0)
        {
            trailerPos = off;
            break;
        }
    }
    if (trailerPos < 0)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Could not locate ISD2360 Sector 0 table trailer");
        }
        return false;
    }

    const int numEntries = (trailerPos - 5) / 6;
    const uint32_t dataStart = static_cast<uint32_t>(trailerPos + kTrailerLen);

    // Heuristic split: VPs sit first in contiguous block before non-empty VMs, and system VMs occupy entries 0..2.
    // Scan backward/forward for contiguous VP vs VM entries based on min non-empty VP start or entry order:
    struct Entry
    {
        uint32_t sa = 0xFFFFFFU;
        uint32_t ea = 0xFFFFFFU;
        bool isEmpty() const { return sa == 0xFFFFFFU || ea == 0xFFFFFFU || sa > ea || ea >= 0xFFFFFFU; }
    };
    QVector<Entry> entries(numEntries);
    for (int i = 0; i < numEntries; ++i)
    {
        entries[i].sa = readU24Le(p + 5 + i * 6);
        entries[i].ea = readU24Le(p + 5 + i * 6 + 3);
    }

    // Find split index `numVMs`:
    // Entry k >= 3 is VP once an entry has sa == dataStart, OR all entries after the smallest non-empty start address up to VMs.
    int numVMs = 3;
    for (int i = 3; i < numEntries; ++i)
    {
        if (!entries[i].isEmpty() && entries[i].sa == dataStart)
        {
            numVMs = i;
            break;
        }
    }
    if (numVMs == 3)
    {
        // Also support images where entry 3..m are user VMs with non-empty SA > VP EAs, followed by VP at sa == dataStart
        uint32_t minSa = 0xFFFFFFU;
        int minIdx = -1;
        for (int i = 0; i < numEntries; ++i)
        {
            if (!entries[i].isEmpty() && entries[i].sa < minSa)
            {
                minSa = entries[i].sa;
                minIdx = i;
            }
        }
        if (minIdx >= 3)
        {
            numVMs = minIdx;
        }
    }

    projectOut.vms.clear();
    static const char *kSysNames[3] = {"POI", "PU", "WAKEUP"};
    for (int i = 0; i < numVMs; ++i)
    {
        IsdVmItem vm;
        vm.name = (i < 3) ? QString::fromLatin1(kSysNames[i]) : QStringLiteral("VM_%1").arg(i);
        vm.isSystem = (i < 3);
        if (!entries[i].isEmpty() && entries[i].ea < len)
        {
            const QByteArray vmBytes =
                binary.mid(static_cast<int>(entries[i].sa),
                           static_cast<int>(entries[i].ea - entries[i].sa + 1U));
            vm.steps = decompileVmBytes(vmBytes, numVMs);
        }
        projectOut.vms.append(vm);
    }

    projectOut.vps.clear();
    for (int i = numVMs; i < numEntries; ++i)
    {
        const int vpIdx = i - numVMs;
        IsdVpItem vp;
        vp.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        vp.name = QStringLiteral("VP_%1").arg(vpIdx);
        if (!entries[i].isEmpty() && entries[i].ea < len)
        {
            vp.encodedBytes =
                binary.mid(static_cast<int>(entries[i].sa),
                           static_cast<int>(entries[i].ea - entries[i].sa + 1U));
            DecodedVp dec;
            if (Isd2360Codec::decodeVp(vp.encodedBytes, dec, nullptr))
            {
                vp.targetSampleRate = dec.sampleRate;
                vp.sourceSampleRate = Isd2360Codec::sampleRateHz(dec.sampleRate);
                vp.rawPcm = dec.pcm;
                vp.durationSec =
                    static_cast<double>(dec.pcm.size()) / qMax<uint32_t>(1U, vp.sourceSampleRate);
            }
        }
        projectOut.vps.append(vp);
    }

    return true;
}

QString Isd2360Image::exportCHeader(const IsdProject &project)
{
    QString h;
    h += QStringLiteral("#ifndef ISD2360_VOICE_TABLE_H\n");
    h += QStringLiteral("#define ISD2360_VOICE_TABLE_H\n\n");
    h += QStringLiteral("/* Generated by CherryLinkDesktop ISD2360 Authoring Tool */\n");
    h += QStringLiteral("#define ISD2360_MP_CFG  0x%1U\n")
             .arg(project.mpCfg, 2, 16, QLatin1Char('0'))
             .toUpper();
    h += QStringLiteral("#define ISD2360_NUM_VMS %1U\n").arg(project.vms.size());
    h += QStringLiteral("#define ISD2360_NUM_VPS %1U\n\n").arg(project.vps.size());

    h += QStringLiteral("/* Voice Macro Indices (EXE_VM 0xB0) */\n");
    for (int i = 0; i < project.vms.size(); ++i)
    {
        h += QStringLiteral("#define ISD2360_VM_%1 %2U\n")
                 .arg(sanitizeCSymbol(project.vms[i].name))
                 .arg(i);
    }
    h += QStringLiteral("\n/* Voice Prompt Global Indices (PLAY_VP 0xA6 / LOOP_VP 0xA4) */\n");
    const int base = project.vms.size();
    for (int i = 0; i < project.vps.size(); ++i)
    {
        h += QStringLiteral("#define ISD2360_VP_%1 %2U\n")
                 .arg(sanitizeCSymbol(project.vps[i].name))
                 .arg(base + i);
    }
    h += QStringLiteral("\n#endif /* ISD2360_VOICE_TABLE_H */\n");
    return h;
}

bool Isd2360Image::saveProjectJson(const IsdProject &project,
                                   const QString &filePath,
                                   QString *errorOut)
{
    const QDir baseDir = QFileInfo(filePath).absoluteDir();

    QJsonObject root;
    root[QStringLiteral("version")] = 1;
    root[QStringLiteral("mpCfg")] = static_cast<int>(project.mpCfg);
    root[QStringLiteral("pmp")] = static_cast<int>(project.pmp);
    root[QStringLiteral("flashCapacityBytes")] = static_cast<qint64>(project.flashCapacityBytes);

    QJsonArray vpsArr;
    for (const IsdVpItem &vp : project.vps)
    {
        QJsonObject obj;
        obj[QStringLiteral("id")] = vp.id;
        obj[QStringLiteral("name")] = vp.name;
        if (!vp.sourceWavPath.isEmpty())
        {
            obj[QStringLiteral("wavPath")] = baseDir.relativeFilePath(vp.sourceWavPath);
            obj[QStringLiteral("wavPathAbs")] = vp.sourceWavPath;
        }
        obj[QStringLiteral("sampleRateCode")] = static_cast<int>(vp.targetSampleRate);
        obj[QStringLiteral("compression")] = Isd2360Codec::compressionIdString(vp.compression);
        if (vp.sourceWavPath.isEmpty() && !vp.encodedBytes.isEmpty())
        {
            obj[QStringLiteral("encodedBase64")] = QString::fromLatin1(vp.encodedBytes.toBase64());
        }
        vpsArr.append(obj);
    }
    root[QStringLiteral("vps")] = vpsArr;

    QJsonArray vmsArr;
    for (const IsdVmItem &vm : project.vms)
    {
        QJsonObject vmObj;
        vmObj[QStringLiteral("name")] = vm.name;
        vmObj[QStringLiteral("isSystem")] = vm.isSystem;
        QJsonArray stepsArr;
        for (const IsdVmStep &st : vm.steps)
        {
            QJsonObject sObj;
            sObj[QStringLiteral("op")] = opTypeToString(st.type);
            sObj[QStringLiteral("regAddr")] = static_cast<int>(st.regAddr);
            sObj[QStringLiteral("regVal")] = static_cast<int>(st.regVal);
            sObj[QStringLiteral("vpIndex")] = st.vpIndex;
            sObj[QStringLiteral("vmIndex")] = st.vmIndex;
            sObj[QStringLiteral("loopCount")] = static_cast<int>(st.loopCount);
            if (!st.rawHex.isEmpty())
            {
                sObj[QStringLiteral("rawHex")] = st.rawHex;
            }
            stepsArr.append(sObj);
        }
        vmObj[QStringLiteral("steps")] = stepsArr;
        vmsArr.append(vmObj);
    }
    root[QStringLiteral("vms")] = vmsArr;

    QFile f(filePath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Failed to write ISD2360 project file: %1").arg(filePath);
        }
        return false;
    }
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}

bool Isd2360Image::loadProjectJson(const QString &filePath,
                                   IsdProject &projectOut,
                                   QString *errorOut)
{
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly))
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Failed to open ISD2360 project file: %1").arg(filePath);
        }
        return false;
    }
    QJsonParseError jerr;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &jerr);
    if (jerr.error != QJsonParseError::NoError || !doc.isObject())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid ISD2360 JSON project: %1").arg(jerr.errorString());
        }
        return false;
    }

    const QDir baseDir = QFileInfo(filePath).absoluteDir();
    const QJsonObject root = doc.object();
    projectOut = createDefaultProject();
    projectOut.mpCfg = static_cast<uint8_t>(root.value(QStringLiteral("mpCfg")).toInt(0xCF));
    projectOut.pmp = static_cast<uint16_t>(root.value(QStringLiteral("pmp")).toInt(0));
    projectOut.flashCapacityBytes = static_cast<uint32_t>(
        root.value(QStringLiteral("flashCapacityBytes"))
            .toDouble(static_cast<double>(kDefaultFlashBytes)));

    projectOut.vps.clear();
    const QJsonArray vpsArr = root.value(QStringLiteral("vps")).toArray();
    for (const QJsonValue &val : vpsArr)
    {
        const QJsonObject obj = val.toObject();
        IsdVpItem vp;
        vp.id = obj.value(QStringLiteral("id")).toString();
        if (vp.id.isEmpty())
        {
            vp.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
        vp.name = obj.value(QStringLiteral("name")).toString();
        vp.targetSampleRate = Isd2360Codec::sampleRateFromCode(
            static_cast<uint8_t>(obj.value(QStringLiteral("sampleRateCode")).toInt(3)));
        (void)Isd2360Codec::compressionFromIdString(
            obj.value(QStringLiteral("compression")).toString(QStringLiteral("E2ADPCM4")),
            vp.compression);

        const QString relPath = obj.value(QStringLiteral("wavPath")).toString();
        const QString absPath = obj.value(QStringLiteral("wavPathAbs")).toString();
        if (!relPath.isEmpty() && QFileInfo::exists(baseDir.filePath(relPath)))
        {
            vp.sourceWavPath = baseDir.cleanPath(baseDir.filePath(relPath));
        }
        else if (!absPath.isEmpty())
        {
            vp.sourceWavPath = absPath;
        }
        if (vp.sourceWavPath.isEmpty() && obj.contains(QStringLiteral("encodedBase64")))
        {
            vp.encodedBytes =
                QByteArray::fromBase64(obj.value(QStringLiteral("encodedBase64")).toString().toLatin1());
            DecodedVp dec;
            if (Isd2360Codec::decodeVp(vp.encodedBytes, dec, nullptr))
            {
                vp.rawPcm = dec.pcm;
                vp.sourceSampleRate = Isd2360Codec::sampleRateHz(dec.sampleRate);
                vp.durationSec =
                    static_cast<double>(dec.pcm.size()) / qMax<uint32_t>(1U, vp.sourceSampleRate);
            }
        }
        else if (!vp.sourceWavPath.isEmpty() && QFileInfo::exists(vp.sourceWavPath))
        {
            (void)encodeVpItem(vp, nullptr);
        }
        projectOut.vps.append(vp);
    }

    const QJsonArray vmsArr = root.value(QStringLiteral("vms")).toArray();
    if (!vmsArr.isEmpty())
    {
        projectOut.vms.clear();
        for (int idx = 0; idx < vmsArr.size(); ++idx)
        {
            const QJsonObject vmObj = vmsArr[idx].toObject();
            IsdVmItem vm;
            vm.name = vmObj.value(QStringLiteral("name")).toString();
            vm.isSystem = vmObj.value(QStringLiteral("isSystem")).toBool(idx < 3);
            const QJsonArray stepsArr = vmObj.value(QStringLiteral("steps")).toArray();
            for (const QJsonValue &sv : stepsArr)
            {
                const QJsonObject sObj = sv.toObject();
                IsdVmStep st;
                st.type = opTypeFromString(sObj.value(QStringLiteral("op")).toString());
                st.regAddr = static_cast<uint8_t>(sObj.value(QStringLiteral("regAddr")).toInt(0));
                st.regVal = static_cast<uint8_t>(sObj.value(QStringLiteral("regVal")).toInt(0));
                st.vpIndex = sObj.value(QStringLiteral("vpIndex")).toInt(0);
                st.vmIndex = sObj.value(QStringLiteral("vmIndex")).toInt(0);
                st.loopCount = static_cast<uint16_t>(sObj.value(QStringLiteral("loopCount")).toInt(1));
                st.rawHex = sObj.value(QStringLiteral("rawHex")).toString();
                vm.steps.append(st);
            }
            projectOut.vms.append(vm);
        }
    }

    return true;
}

} // namespace CherryLink
