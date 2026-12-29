#include "pds_history/project_serializer.hpp"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>

#include <cstdint>
#include <cstring>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace pds::history {

namespace {

constexpr char kMagic[8] = {'P', 'D', 'S', 'X', '0', '0', '0', '1'};
constexpr size_t kHeaderSize = 8 + 4 + 4; // magic + crc32 + rawLen
constexpr uint32_t kMaxRawLen = 256u * 1024u * 1024u; // 256 MB safety cap

uint32_t computeCrc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = -(static_cast<int32_t>(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

void writeU32LE(char* dst, uint32_t v) {
    dst[0] = static_cast<char>(v & 0xFFu);
    dst[1] = static_cast<char>((v >> 8) & 0xFFu);
    dst[2] = static_cast<char>((v >> 16) & 0xFFu);
    dst[3] = static_cast<char>((v >> 24) & 0xFFu);
}

uint32_t readU32LE(const char* src) {
    const auto* u = reinterpret_cast<const uint8_t*>(src);
    return static_cast<uint32_t>(u[0]) |
           (static_cast<uint32_t>(u[1]) << 8) |
           (static_cast<uint32_t>(u[2]) << 16) |
           (static_cast<uint32_t>(u[3]) << 24);
}

} // namespace

bool ProjectSerializer::savePdsx(const std::string& filePath,
                                 const HistoryManager& history,
                                 const std::string& nestingConfigJson,
                                 std::string* outError) {
    if (filePath.empty()) {
        if (outError) *outError = "Empty file path";
        return false;
    }

    const std::string jsonStr = history.exportStateJson(nestingConfigJson);
    const QByteArray raw(jsonStr.data(), static_cast<qsizetype>(jsonStr.size()));
    if (static_cast<uint64_t>(raw.size()) > kMaxRawLen) {
        if (outError) *outError = "Project payload exceeds maximum size limit";
        return false;
    }

    const uint32_t rawLen = static_cast<uint32_t>(raw.size());
    const uint32_t crc = computeCrc32(reinterpret_cast<const uint8_t*>(raw.constData()), static_cast<size_t>(raw.size()));
    const QByteArray compressed = qCompress(raw, 6);
    if (compressed.isEmpty()) {
        if (outError) *outError = "Compression failed";
        return false;
    }

    char header[kHeaderSize];
    std::memcpy(header, kMagic, 8);
    writeU32LE(header + 8, crc);
    writeU32LE(header + 12, rawLen);

    const QString targetPath = QString::fromStdString(filePath);
    const QFileInfo fi(targetPath);
    const QDir parentDir = fi.dir();
    if (!parentDir.exists() && !parentDir.mkpath(".")) {
        if (outError) *outError = "Failed to create output directory";
        return false;
    }

    const QString tmpPath = targetPath + ".tmp";
    {
        QFile f(tmpPath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            if (outError) *outError = std::string("Cannot open temp file: ") + f.errorString().toStdString();
            return false;
        }
        const qint64 w1 = f.write(header, static_cast<qint64>(kHeaderSize));
        const qint64 w2 = f.write(compressed);
        if (w1 != static_cast<qint64>(kHeaderSize) || w2 != compressed.size() || !f.flush()) {
            if (outError) *outError = "Failed to write temp project file";
            f.close();
            QFile::remove(tmpPath);
            return false;
        }
        f.close();
    }

#if defined(_WIN32)
    const std::wstring wTmp = tmpPath.toStdWString();
    const std::wstring wDst = targetPath.toStdWString();
    if (!MoveFileExW(wTmp.c_str(), wDst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD err = GetLastError();
        QFile::remove(tmpPath);
        if (outError) *outError = "Atomic replace failed with Win32 error " + std::to_string(err);
        return false;
    }
#else
    if (QFile::exists(targetPath) && !QFile::remove(targetPath)) {
        QFile::remove(tmpPath);
        if (outError) *outError = "Failed to replace existing file";
        return false;
    }
    if (!QFile::rename(tmpPath, targetPath)) {
        QFile::remove(tmpPath);
        if (outError) *outError = "Failed to rename temp file";
        return false;
    }
#endif

    return true;
}

ProjectLoadResult ProjectSerializer::loadPdsx(const std::string& filePath,
                                              HistoryManager& outHistory) {
    ProjectLoadResult res;
    if (filePath.empty()) {
        res.error = "Empty file path";
        return res;
    }

    QFile f(QString::fromStdString(filePath));
    if (!f.exists()) {
        res.error = "File does not exist";
        return res;
    }
    if (!f.open(QIODevice::ReadOnly)) {
        res.error = std::string("Cannot open file: ") + f.errorString().toStdString();
        return res;
    }

    const QByteArray bytes = f.readAll();
    f.close();

    if (bytes.size() <= static_cast<qsizetype>(kHeaderSize)) {
        res.error = "File too short to be a valid .pdsx container";
        return res;
    }

    if (std::memcmp(bytes.constData(), kMagic, 8) != 0) {
        res.error = "Invalid .pdsx magic header";
        return res;
    }

    const uint32_t expectedCrc = readU32LE(bytes.constData() + 8);
    const uint32_t expectedRawLen = readU32LE(bytes.constData() + 12);
    if (expectedRawLen == 0 || expectedRawLen > kMaxRawLen) {
        res.error = "Invalid uncompressed payload length in .pdsx header";
        return res;
    }

    const QByteArray compressed = bytes.mid(static_cast<qsizetype>(kHeaderSize));
    if (compressed.size() < 4) {
        res.error = "Truncated compressed payload in .pdsx file";
        return res;
    }

    // Validate Qt qUncompress 4-byte BE declared size before decompressing to prevent OOM on corrupt files
    const auto* cu = reinterpret_cast<const uint8_t*>(compressed.constData());
    const uint32_t qtDeclaredLen = (static_cast<uint32_t>(cu[0]) << 24) |
                                   (static_cast<uint32_t>(cu[1]) << 16) |
                                   (static_cast<uint32_t>(cu[2]) << 8) |
                                   static_cast<uint32_t>(cu[3]);
    if (qtDeclaredLen != expectedRawLen) {
        res.error = "Compressed stream length header mismatch";
        return res;
    }

    const QByteArray raw = qUncompress(compressed);
    if (raw.isEmpty() || static_cast<uint32_t>(raw.size()) != expectedRawLen) {
        res.error = "Decompression failed or payload truncated";
        return res;
    }

    const uint32_t actualCrc = computeCrc32(reinterpret_cast<const uint8_t*>(raw.constData()), static_cast<size_t>(raw.size()));
    if (actualCrc != expectedCrc) {
        res.error = "CRC32 checksum mismatch (file corrupted)";
        return res;
    }

    HistoryManager tempHistory;
    std::string nestingCfg;
    std::string parseErr;
    if (!tempHistory.importStateJson(raw.toStdString(), &nestingCfg, &parseErr)) {
        res.error = parseErr.empty() ? "Corrupt project state JSON" : parseErr;
        return res;
    }

    outHistory = std::move(tempHistory);
    res.ok = true;
    res.detectedFormat = "pdsx";
    res.nestingConfigJson = std::move(nestingCfg);
    return res;
}

bool ProjectSerializer::saveProject(const std::string& filePath,
                                    const HistoryManager& history,
                                    const std::string& nestingConfigJson,
                                    std::string* outError) {
    return savePdsx(filePath, history, nestingConfigJson, outError);
}

ProjectLoadResult ProjectSerializer::loadProjectAuto(const std::string& filePath,
                                                     HistoryManager& outHistory) {
    ProjectLoadResult res;
    if (filePath.empty()) {
        res.error = "Empty file path";
        return res;
    }

    QFile f(QString::fromStdString(filePath));
    if (!f.exists()) {
        res.error = "File does not exist";
        return res;
    }
    if (!f.open(QIODevice::ReadOnly)) {
        res.error = std::string("Cannot open file: ") + f.errorString().toStdString();
        return res;
    }

    const QByteArray bytes = f.readAll();
    f.close();

    if (bytes.isEmpty()) {
        res.error = "File is empty";
        return res;
    }

    // 1. PatternStudio compressed container ("PDSX0001") stored as .pds or .pdsx
    if (bytes.size() >= 8 && std::memcmp(bytes.constData(), kMagic, 8) == 0) {
        return loadPdsx(filePath, outHistory);
    }

    // 2. Plain UTF-8 JSON state (skip optional UTF-8 BOM + leading whitespace)
    qsizetype offset = 0;
    if (bytes.size() >= 3 &&
        static_cast<uint8_t>(bytes[0]) == 0xEF &&
        static_cast<uint8_t>(bytes[1]) == 0xBB &&
        static_cast<uint8_t>(bytes[2]) == 0xBF) {
        offset = 3;
    }
    while (offset < bytes.size()) {
        const char ch = bytes[offset];
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') ++offset;
        else break;
    }

    if (offset < bytes.size() && bytes[offset] == '{') {
        HistoryManager tempHistory;
        std::string nestingCfg;
        std::string parseErr;
        if (tempHistory.importStateJson(bytes.mid(offset).toStdString(), &nestingCfg, &parseErr)) {
            outHistory = std::move(tempHistory);
            res.ok = true;
            res.detectedFormat = "json";
            res.nestingConfigJson = std::move(nestingCfg);
            return res;
        }
        res.error = parseErr.empty() ? "Invalid JSON project content" : parseErr;
        return res;
    }

    // 3. Unrecognized binary (e.g. proprietary Optitex .pds)
    res.isUnsupportedBinary = true;
    res.error = "Unsupported binary .pds format (likely proprietary Optitex binary)";
    return res;
}

} // namespace pds::history
