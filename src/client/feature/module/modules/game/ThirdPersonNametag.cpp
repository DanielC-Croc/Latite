#include "pch.h"
#include "ThirdPersonNametag.h"
#include <cstring>

ThirdPersonNametag::ThirdPersonNametag()
    : Module("thirdPersonNametag", LocalizeString::get("client.module.thirdPersonNametag.name"),
             LocalizeString::get("client.module.thirdPersonNametag.desc"), Module::GAME) {}

ThirdPersonNametag::~ThirdPersonNametag() {
    // Restore the game's original code if the module is torn down while it is
    // still on, so no patched bytes are left behind.
    onDisable();
}

void ThirdPersonNametag::onEnable() {
    if (patched) return;

    auto* address = reinterpret_cast<unsigned char*>(Signatures::Misc::thirdPersonNametag.result);
    if (!address) return;

    // The signature starts on the game's short jump that skips the local
    // player's nametag. Refuse to touch anything that is not that jump.
    std::memcpy(originalBytes, address, patchSize);
    if (originalBytes[0] != 0x74) return;

    DWORD oldProtect = 0;
    if (!VirtualProtect(address, patchSize, PAGE_EXECUTE_READWRITE, &oldProtect)) return;

    // Two NOPs make the check always fall through, so the nametag is drawn.
    std::memset(address, 0x90, patchSize);
    VirtualProtect(address, patchSize, oldProtect, &oldProtect);

    patchAddress = address;
    patched = true;
}

void ThirdPersonNametag::onDisable() {
    if (!patched || !patchAddress) return;

    DWORD oldProtect = 0;
    if (!VirtualProtect(patchAddress, patchSize, PAGE_EXECUTE_READWRITE, &oldProtect)) return;

    std::memcpy(patchAddress, originalBytes, patchSize);
    VirtualProtect(patchAddress, patchSize, oldProtect, &oldProtect);

    patchAddress = nullptr;
    patched = false;
}
