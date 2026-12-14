#pragma once

#include "modules/isd2360/Isd2360Codec.h"

#include <QByteArray>
#include <QString>
#include <QVector>
#include <cstdint>

namespace CherryLink
{

struct IsdNamedReg
{
    uint8_t addr = 0;
    QString name;
    QString description;
};

struct IsdVpItem
{
    QString id;
    QString name;
    QString sourceWavPath;
    uint32_t sourceSampleRate = 8000;
    QVector<int16_t> rawPcm;
    IsdSampleRate targetSampleRate = IsdSampleRate::Sr8000;
    IsdCompression compression = IsdCompression::E2Adpcm4;
    QByteArray encodedBytes;
    double durationSec = 0.0;
};

enum class IsdVmOpType : uint8_t
{
    CfgWrite = 0, // B8 <reg> <val>
    PlayVp,       // A6 <idx_hi> <idx_lo>
    LoopVp,       // A4 <idx_hi> <idx_lo> <cnt_hi> <cnt_lo> FF
    WaitCntrInt,  // EE 00 00
    ExeVm,        // B0 <idx_hi> <idx_lo>
    PowerDown,    // 12
    Finish,       // FF
    RawHex        // arbitrary raw bytecode
};

struct IsdVmStep
{
    IsdVmOpType type = IsdVmOpType::PlayVp;
    uint8_t regAddr = 0x00;
    uint8_t regVal = 0x00;
    int vpIndex = 0;     // 0-based index into IsdProject::vps
    int vmIndex = 0;     // 0-based index into IsdProject::vms
    uint16_t loopCount = 1;
    QString rawHex;
};

struct IsdVmItem
{
    QString name;
    bool isSystem = false; // 0: POI, 1: PU, 2: WAKEUP
    QVector<IsdVmStep> steps;
};

struct IsdProject
{
    uint8_t mpCfg = 0xCF;
    uint16_t pmp = 0x0000;
    uint32_t flashCapacityBytes = 256U * 1024U; // 64 sectors x 4KB
    QVector<IsdVpItem> vps;
    QVector<IsdVmItem> vms;
};

struct IsdBuiltImage
{
    QByteArray binary;
    uint16_t num4KbBlocks = 0;
    uint32_t usedBytes = 0;
    QVector<uint32_t> vpStartAddrs;
    QVector<uint32_t> vpEndAddrs;
    QVector<uint32_t> vmStartAddrs;
    QVector<uint32_t> vmEndAddrs;
};

class Isd2360Image
{
public:
    static constexpr int kTrailerLen = 15;
    static constexpr uint32_t kDefaultFlashBytes = 256U * 1024U;

    static QVector<IsdNamedReg> namedConfigRegisters();
    static IsdProject createDefaultProject();

    static bool encodeVpItem(IsdVpItem &item, QString *errorOut = nullptr);
    static QVector<int16_t> previewDecodedPcm(const IsdVpItem &item,
                                              uint32_t *outSampleRateHz = nullptr,
                                              QString *errorOut = nullptr);

    static bool compileVmSteps(const QVector<IsdVmStep> &steps,
                               int numVMs,
                               QByteArray &bytesOut,
                               QString *errorOut = nullptr);
    static QVector<IsdVmStep> decompileVmBytes(const QByteArray &bytes, int numVMs);

    static bool buildImage(IsdProject &project,
                           IsdBuiltImage &out,
                           QString *errorOut = nullptr);
    static bool parseImage(const QByteArray &binary,
                           IsdProject &projectOut,
                           QString *errorOut = nullptr);

    static QString exportCHeader(const IsdProject &project);

    static bool saveProjectJson(const IsdProject &project,
                                const QString &filePath,
                                QString *errorOut = nullptr);
    static bool loadProjectJson(const QString &filePath,
                                IsdProject &projectOut,
                                QString *errorOut = nullptr);
};

} // namespace CherryLink
