#include "LicenseService.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <wincrypt.h>
#endif

#include <algorithm>
namespace fengyin
{
namespace
{
constexpr juce::int64 trialDurationSeconds = 60 * 60;
constexpr juce::int64 clockRollbackToleranceMs = 5 * 60 * 1000;
constexpr juce::int64 lastSeenWriteIntervalMs = 5 * 60 * 1000;
const auto trialSecret = juce::String("FengYin-Trial-2026-Offline-Guard");

juce::String normaliseMachineCode(juce::String code) { return code.retainCharacters("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ").toUpperCase(); }
juce::String digestFor(const juce::String& payload)
{
    return juce::SHA256(payload.toRawUTF8(), static_cast<size_t>(payload.getNumBytesAsUTF8())).toHexString();
}

#if JUCE_WINDOWS
juce::String readSystemUuid()
{
    constexpr DWORD rsmb = 0x52534d42;
    const auto size = GetSystemFirmwareTable(rsmb, 0, nullptr, 0);
    if (size < 8 || size > 16 * 1024 * 1024) return {};
    juce::MemoryBlock table(size);
    if (GetSystemFirmwareTable(rsmb, 0, table.getData(), size) != size) return {};
    auto* record = static_cast<const uint8_t*>(table.getData());
    const auto length = juce::ByteOrder::littleEndianInt(record + 4);
    if (length > size - 8) return {};
    record += 8;
    const auto* end = record + length;
    while (end - record >= 4)
    {
        const auto formatted = record[1];
        if (formatted < 4 || end - record < formatted || record[0] == 127) break;
        if (record[0] == 1 && formatted >= 24)
        {
            const auto* uuid = record + 8;
            const auto all = [uuid](uint8_t value) {
                return std::all_of(uuid, uuid + 16, [value](uint8_t byte){ return byte == value; });
            };
            if (all(0) || all(255)) return {};
            const auto id = juce::String::toHexString(uuid, 16, 0);
            // Common firmware placeholders on machines with an unprogrammed UUID.
            if (id == "00020003000400050006000700080009"
                || id == "03000200040005000006000700080009"
                || id == "00112233445566778899aabbccddeeff") return {};
            return id;
        }
        record += formatted;
        while (end - record >= 2 && (record[0] != 0 || record[1] != 0)) ++record;
        if (end - record < 2) break;
        record += 2;
    }
    return {};
}

juce::String readCompatibilityReceipt(const juce::File& file)
{
    if (!file.existsAsFile() || file.getSize() > 8192) return {};
    juce::MemoryOutputStream bytes;
    if (!juce::Base64::convertFromBase64(bytes, file.loadFileAsString().trim())) return {};
    DATA_BLOB input {static_cast<DWORD>(bytes.getDataSize()),
                     reinterpret_cast<BYTE*>(const_cast<void*>(bytes.getData()))};
    DATA_BLOB clear {};
    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &clear))
        return {};
    auto value = juce::String::fromUTF8(reinterpret_cast<const char*>(clear.pbData), static_cast<int>(clear.cbData));
    LocalFree(clear.pbData);
    return value;
}

bool writeCompatibilityReceipt(const juce::File& file, const juce::String& value)
{
    DATA_BLOB input {static_cast<DWORD>(value.getNumBytesAsUTF8()),
                     reinterpret_cast<BYTE*>(const_cast<char*>(value.toRawUTF8().getAddress()))};
    DATA_BLOB protectedData {};
    if (!CryptProtectData(&input, L"FengYin license compatibility", nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &protectedData))
        return false;
    const auto encoded = juce::Base64::toBase64(protectedData.pbData, protectedData.cbData);
    LocalFree(protectedData.pbData);
    juce::TemporaryFile temporary(file);
    return temporary.getFile().replaceWithText(encoded) && temporary.overwriteTargetFileWithTemporary();
}
#endif

juce::String trialPayload(const LicenseService::TrialRecord& record)
{
    return "FYTRIAL1|" + normaliseMachineCode(record.machineCode) + "|"
         + juce::String(record.startedAtMs) + "|" + juce::String(record.lastSeenAtMs) + "|"
         + (record.expired ? "1" : "0");
}
}
LicenseService::LicenseService(juce::String publicKeyText, juce::File storageDirectory,
                               std::function<juce::int64()> currentTimeMillis, juce::String releaseVersion)
    : publicKey(publicKeyText), storageDirectoryOverride(std::move(storageDirectory)),
      timeProvider(std::move(currentTimeMillis)), trialVersion(std::move(releaseVersion))
{
   #if JUCE_WINDOWS
    const auto uuid = readSystemUuid();
    if (uuid.isNotEmpty()) stableHardwareCode = createMachineCode({ "FY-SYSTEM-UUID-1", uuid });
   #endif
    const auto hardware = juce::SystemStats::getUniqueDeviceID().trim();
    if (hardware.isNotEmpty()) previousHardwareCode = createMachineCode({ "FY-HARDWARE-2", hardware });
}
juce::String LicenseService::createMachineCode(const juce::StringArray& sourceIdentifiers)
{
    auto identifiers = sourceIdentifiers;
    identifiers.removeEmptyStrings();
    identifiers.sort(true);
    const auto stableInput = identifiers.joinIntoString("|");
    const auto hash = juce::SHA256(stableInput.toRawUTF8(), static_cast<size_t>(stableInput.getNumBytesAsUTF8()))
                          .toHexString().toUpperCase().substring(0, 20);
    juce::StringArray groups;
    for (int i = 0; i < hash.length(); i += 4) groups.add(hash.substring(i, i + 4));
    return groups.joinIntoString("-");
}
juce::String LicenseService::getMachineCode() const
{
    return stableHardwareCode.isNotEmpty() ? stableHardwareCode : previousHardwareCode;
}
juce::String LicenseService::getLegacyMachineCode() const
{
    using Flags = juce::SystemStats::MachineIdFlags;
    auto identifiers = juce::SystemStats::getMachineIdentifiers(Flags::uniqueId | Flags::fileSystemId);
    if (identifiers.isEmpty()) identifiers.add(juce::SystemStats::getComputerName());
    return createMachineCode(identifiers);
}
LicenseStatus LicenseService::validateForThisDevice(const juce::String& code, juce::String* migrationCode) const
{
    const auto machine = getMachineCode();
    if (machine.isEmpty())
        return { false, false, false, 0, juce::String::fromUTF8("无法读取硬件标识，请联系支持"), {} };
    auto result = validate(code, machine);
    if (result.activated) return result;

    for (const auto& prior : { previousHardwareCode, getLegacyMachineCode() })
    {
        if (prior.isEmpty() || prior == machine) continue;
        auto old = validate(code, prior);
        if (old.activated)
        {
            if (migrationCode != nullptr) *migrationCode = prior;
            return old;
        }
    }
   #if JUCE_WINDOWS
    if (stableHardwareCode.isNotEmpty())
    {
        const auto receipt = juce::StringArray::fromTokens(
            readCompatibilityReceipt(getStorageDirectory().getChildFile("license-compat.dat")), "|", "");
        if (receipt.size() == 4 && receipt[0] == "FYCOMPAT1" && receipt[1] == stableHardwareCode
            && receipt[3] == digestFor(code.removeCharacters("\r\n \t")))
        {
            const auto migrated = validate(code, receipt[2]);
            if (migrated.activated) return migrated;
        }
    }
   #endif
    return result;
}

void LicenseService::rememberCompatibility(const juce::String& code, const juce::String& prior) const
{
   #if JUCE_WINDOWS
    if (stableHardwareCode.isEmpty() || prior.isEmpty()) return;
    const auto file = getStorageDirectory().getChildFile("license-compat.dat");
    const auto value = "FYCOMPAT1|" + stableHardwareCode + "|" + prior + "|"
        + digestFor(code.removeCharacters("\r\n \t"));
    if (readCompatibilityReceipt(file) != value && !writeCompatibilityReceipt(file, value))
        juce::Logger::writeToLog("Could not persist legacy FengYin license binding");
   #else
    juce::ignoreUnused(code, prior);
   #endif
}
juce::String LicenseService::createActivationCode(const juce::String& machineCode, const juce::String& licenseId,
                                                   const juce::RSAKey& privateKey)
{
    if (! privateKey.isValid()) return {};
    const auto payload = "FY1|" + normaliseMachineCode(machineCode) + "|"
                       + licenseId.retainCharacters("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz-") + "|PERMANENT";
    juce::BigInteger signature;
    signature.parseString(digestFor(payload), 16);
    if (! privateKey.applyToValue(signature)) return {};
    return juce::Base64::toBase64(payload) + "." + signature.toString(16);
}
LicenseStatus LicenseService::validate(const juce::String& rawCode, const juce::String& machineCode) const
{
    LicenseStatus result;
    if (! publicKey.isValid()) { result.message = juce::String::fromUTF8("当前版本尚未配置正式授权公钥"); return result; }
    const auto code = rawCode.removeCharacters("\r\n \t");
    const auto separator = code.indexOfChar('.');
    if (separator <= 0 || separator >= code.length() - 1) { result.message = juce::String::fromUTF8("激活码格式不正确"); return result; }
    juce::MemoryOutputStream decoded;
    if (! juce::Base64::convertFromBase64(decoded, code.substring(0, separator)))
    { result.message = juce::String::fromUTF8("激活码内容无法识别"); return result; }
    const auto payload = decoded.toString();
    const auto fields = juce::StringArray::fromTokens(payload, "|", "");
    if (fields.size() != 4 || fields[0] != "FY1" || fields[3] != "PERMANENT")
    { result.message = juce::String::fromUTF8("激活码版本不受支持"); return result; }
    if (fields[1] != normaliseMachineCode(machineCode))
    { result.message = juce::String::fromUTF8("此激活码不属于当前电脑"); return result; }
    juce::BigInteger verified;
    verified.parseString(code.substring(separator + 1), 16);
    // Compare the RSA result numerically: toString(16) drops leading zeroes,
    // while SHA256 always returns 64 hex digits. String comparison rejected
    // valid signatures whenever the payload digest began with zero.
    juce::BigInteger expectedDigest;
    expectedDigest.parseString(digestFor(payload), 16);
    if (verified.isZero() || ! publicKey.applyToValue(verified) || verified != expectedDigest)
    { result.message = juce::String::fromUTF8("激活码签名无效，请检查是否复制完整"); return result; }
    result.activated = true;
    result.licenseId = fields[2];
    result.message = juce::String::fromUTF8("已永久激活");
    return result;
}
LicenseStatus LicenseService::getStatus()
{
    const auto file = getLicenseFile();
    if (file.existsAsFile())
    {
        const auto code = file.loadFileAsString();
        juce::String prior;
        auto permanent = validateForThisDevice(code, &prior);
        if (permanent.activated)
        {
            rememberCompatibility(code, prior);
            return permanent;
        }
    }
    return getTrialStatus();
}
LicenseStatus LicenseService::startTrial()
{
    if (getMachineCode().isEmpty())
        return { false, false, false, 0, juce::String::fromUTF8("无法读取硬件标识，请联系支持"), {} };
    auto status = getStatus();
    if (status.activated || status.trialActive || status.trialExpired)
        return status;

    const auto now = nowMillis();
    TrialRecord record { getMachineCode(), now, now, false };
    if (! saveTrialRecord(record))
        return { false, false, false, 0, juce::String::fromUTF8("无法保存试用信息，请检查系统磁盘权限"), {} };
    return getTrialStatus();
}
LicenseStatus LicenseService::activate(const juce::String& activationCode)
{
    juce::String prior;
    auto status = validateForThisDevice(activationCode, &prior);
    if (status.activated)
    {
        if (saveCode(activationCode.removeCharacters("\r\n \t")))
            rememberCompatibility(activationCode, prior);
        else
        {
            status.activated = false;
            status.message = juce::String::fromUTF8("激活码正确，但无法保存到本机");
        }
    }
    return status;
}
juce::File LicenseService::getLicenseFile() const
{
    return getStorageDirectory().getChildFile("license.dat");
}
bool LicenseService::saveCode(const juce::String& code) const
{
    const auto file = getLicenseFile();
    if (! file.getParentDirectory().createDirectory()) return false;
    juce::TemporaryFile temporary(file);
    return temporary.getFile().replaceWithText(code) && temporary.overwriteTargetFileWithTemporary();
}

juce::File LicenseService::getStorageDirectory() const
{
    if (storageDirectoryOverride != juce::File()) return storageDirectoryOverride;
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("FengYin");
}

juce::Array<juce::File> LicenseService::getTrialFiles() const
{
    juce::Array<juce::File> files;
    const auto filename = "trial-" + digestFor(trialVersion) + ".dat";
    files.add(getStorageDirectory().getChildFile(filename));
    if (storageDirectoryOverride == juce::File())
    {
        const auto shared = juce::File::getSpecialLocation(juce::File::commonApplicationDataDirectory)
                                .getChildFile("FengYin").getChildFile(filename);
        if (shared != files[0]) files.add(shared);
    }
    return files;
}

std::optional<LicenseService::TrialRecord> LicenseService::readTrialRecord(const juce::File& file) const
{
    if (! file.existsAsFile()) return std::nullopt;
    juce::MemoryOutputStream decoded;
    if (! juce::Base64::convertFromBase64(decoded, file.loadFileAsString().removeCharacters("\r\n \t")))
        return TrialRecord { getMachineCode(), 1, nowMillis(), true };
    const auto fields = juce::StringArray::fromTokens(decoded.toString(), "|", "");
    if (fields.size() != 6 || fields[0] != "FYTRIAL1")
        return TrialRecord { getMachineCode(), 1, nowMillis(), true };

    TrialRecord record;
    record.machineCode = fields[1];
    record.startedAtMs = fields[2].getLargeIntValue();
    record.lastSeenAtMs = fields[3].getLargeIntValue();
    record.expired = fields[4] == "1";
    const auto payload = fields[0] + "|" + fields[1] + "|" + fields[2] + "|" + fields[3] + "|" + fields[4];
    const auto matchesDevice = record.machineCode == normaliseMachineCode(getMachineCode())
                           || record.machineCode == normaliseMachineCode(previousHardwareCode)
                           || record.machineCode == normaliseMachineCode(getLegacyMachineCode());
    if (! matchesDevice || record.startedAtMs <= 0
        || record.lastSeenAtMs < record.startedAtMs || fields[5] != digestFor(payload + "|" + trialSecret + "|" + trialVersion))
        return TrialRecord { getMachineCode(), 1, nowMillis(), true };
    return record;
}

bool LicenseService::saveTrialRecord(const TrialRecord& record) const
{
    const auto payload = trialPayload(record);
    const auto encoded = juce::Base64::toBase64(payload + "|" + digestFor(payload + "|" + trialSecret + "|" + trialVersion));
    bool savedPrimary = false;
    auto files = getTrialFiles();
    for (int index = 0; index < files.size(); ++index)
    {
        const auto& file = files.getReference(index);
        if (! file.getParentDirectory().createDirectory()) continue;
        juce::TemporaryFile temporary(file);
        const auto saved = temporary.getFile().replaceWithText(encoded)
                        && temporary.overwriteTargetFileWithTemporary();
        if (index == 0) savedPrimary = saved;
    }
    return savedPrimary;
}

LicenseStatus LicenseService::getTrialStatus()
{
    auto files = getTrialFiles();
    bool anyFile = false;
    std::optional<TrialRecord> combined;
    for (const auto& file : files)
    {
        if (! file.existsAsFile()) continue;
        anyFile = true;
        const auto record = readTrialRecord(file);
        if (! record.has_value()) continue;
        if (! combined.has_value()) combined = record;
        else
        {
            combined->startedAtMs = juce::jmin(combined->startedAtMs, record->startedAtMs);
            combined->lastSeenAtMs = juce::jmax(combined->lastSeenAtMs, record->lastSeenAtMs);
            combined->expired = combined->expired || record->expired;
        }
    }
    if (! anyFile)
        return { false, false, false, 0, juce::String::fromUTF8("可开始1小时完整试用"), {} };
    if (! combined.has_value())
        return { false, false, true, 0, juce::String::fromUTF8("试用信息异常，请激活后继续使用"), {} };

    auto record = *combined;
    const auto now = nowMillis();
    const auto clockRolledBack = now + clockRollbackToleranceMs < record.lastSeenAtMs;
    const auto elapsedMs = juce::jmax<juce::int64>(0, now - record.startedAtMs);
    const auto remaining = juce::jmax<juce::int64>(0, trialDurationSeconds - elapsedMs / 1000);
    if (record.expired || clockRolledBack || remaining <= 0)
    {
        record.expired = true;
        record.lastSeenAtMs = juce::jmax(record.lastSeenAtMs, now);
        saveTrialRecord(record);
        return { false, false, true, 0,
                 clockRolledBack ? juce::String::fromUTF8("检测到系统时间异常，试用已停止，请激活后继续使用")
                                 : juce::String::fromUTF8("1小时完整试用已结束，请激活后继续使用"), {} };
    }

    if (now - record.lastSeenAtMs >= lastSeenWriteIntervalMs)
    {
        record.lastSeenAtMs = now;
        saveTrialRecord(record);
    }
    return { false, true, false, remaining, juce::String::fromUTF8("1小时完整试用中"), {} };
}

juce::int64 LicenseService::nowMillis() const
{
    return timeProvider ? timeProvider() : juce::Time::currentTimeMillis();
}
}
