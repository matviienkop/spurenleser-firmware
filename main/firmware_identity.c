#include "firmware_identity.h"
const __attribute__((section(".rodata_custom_desc"))) firmware_compatibility_t tracker_firmware_compatibility = {
    .magic={'S','P','U','R','O','T','A','1'},.board_id=TRACKER_BOARD_ID,.chip=TRACKER_CHIP,
    .layout_id=TRACKER_LAYOUT_ID,.release=TRACKER_FIRMWARE_RELEASE
};
_Static_assert(sizeof(firmware_compatibility_t)==108,"Firmware compatibility descriptor layout changed");
