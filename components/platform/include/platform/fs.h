#pragma once
namespace platform {
// Monta la partizione "littlefs" in /www (pagina web). Ritorna false se manca/non formattata.
bool fs_mount();
bool fs_mounted();
void fs_unmount();
}  // namespace platform
