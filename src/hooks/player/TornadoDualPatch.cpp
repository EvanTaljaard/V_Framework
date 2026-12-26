#include <pch.h>
#include "TornadoDualPatch.h"

#include <Windows.h>
#include <cstdint>
#include <cstring>

#include "AddressSet.h"
#include "HookUtils.h"
#include "log.h"

#include <atomic>
#include <thread>
#include "../outfit/OutfitRegistry.h"

namespace
{
    static constexpr std::uint8_t kOriginalBytes[2] = { 0x74, 0x10 };
    static constexpr std::uint8_t kEnabledBytes[2]  = { 0x90, 0x90 };
    static bool g_Applied = false;

    static bool WriteBytes(void* target, const std::uint8_t* src)
    {
        DWORD oldProtect = 0;
        if (!VirtualProtect(target, sizeof(kOriginalBytes), PAGE_EXECUTE_READWRITE, &oldProtect))
        {
            LogError("TornadoDual: VirtualProtect failed (err=%lu), patch bytes not written", GetLastError());
            return false;
        }
        std::memcpy(target, src, sizeof(kOriginalBytes));
        DWORD restored = 0;
        VirtualProtect(target, sizeof(kOriginalBytes), oldProtect, &restored);
        FlushInstructionCache(GetCurrentProcess(), target, sizeof(kOriginalBytes));
        return true;
    }
}

static bool ApplyPatch()
{
    if (g_Applied)
        return true;

    if (!gAddr.TornadoDualPatch)
    {
        LogError("TornadoDual: patch address missing for this build, Tornado dual patch off");
        return false;
    }

    void* target = ResolveGameAddress(gAddr.TornadoDualPatch);
    if (!target)
    {
        LogError("TornadoDual: patch address unresolved, Tornado dual patch off");
        return false;
    }

    const auto* cur = static_cast<const std::uint8_t*>(target);
    if (cur[0] != kOriginalBytes[0] || cur[1] != kOriginalBytes[1])
    {
        LogError("TornadoDual: unexpected bytes %02X %02X at patch site, Tornado dual patch off",
                 static_cast<unsigned>(cur[0]), static_cast<unsigned>(cur[1]));
        return false;
    }

    if (!WriteBytes(target, kEnabledBytes))
        return false;

    g_Applied = true;
    return true;
}

static void RemovePatch()
{
    if (!g_Applied)
        return;

    if (gAddr.TornadoDualPatch)
    {
        void* target = ResolveGameAddress(gAddr.TornadoDualPatch);
        if (target)
        {
            const auto* cur = static_cast<const std::uint8_t*>(target);
            if (cur[0] != kEnabledBytes[0] || cur[1] != kEnabledBytes[1])
                LogWarn("TornadoDual: patch site no longer holds our bytes (another module changed it), left as it is");
            else
                WriteBytes(target, kOriginalBytes);
        }
    }
    g_Applied = false;
}

static std::atomic<bool> g_Run{ false };

static bool ShouldDualWield()
{
    /*
    const std::uint8_t player = outfit::ReadLivePlayerType();
    if (player != outfit::kPlayerType_Ocelot)
        return false;   // add Snake etc. here later
*/
    const outfit::OutfitEntry* entry = nullptr;
    return outfit::TryGetOutfitByPartsType(outfit::ReadLivePartsType(), &entry)
        && entry
        && std::strncmp(entry->key, "LaraCroft:", 10) == 0;
}

bool Install_TornadoDualPatch()
{
    if (g_Run.exchange(true))
        return true;

    std::thread([] {
        unsigned last = 0xFFFFFFFF;
        while (g_Run)
        {
            const unsigned player = outfit::ReadLivePlayerType();
            const unsigned parts  = outfit::ReadLivePartsType();
            const bool on = ShouldDualWield();

            const unsigned now = (player << 16) | (parts << 8) | (on ? 1u : 0u);
            if (now != last)
            {
                LogWarn("TornadoDual: player=%u parts=%u on=%d", player, parts, on ? 1 : 0);
                last = now;
            }

            if (on) ApplyPatch();
            else    RemovePatch();
            Sleep(250);
        }
    }).detach();

    return true;
}
void Uninstall_TornadoDualPatch()
{
    g_Run = false;
    RemovePatch();
}