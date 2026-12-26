#pragma once

// Slot 0 is the reader. Slot 1 is the app loaded from /apps.
// The stock bootloader starts whichever slot ran last.
namespace app_slot {

// Switch the boot slot and restart. Does not return on success.
bool boot(int slot);

}  // namespace app_slot
