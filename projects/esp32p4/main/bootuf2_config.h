/*
* Copyright (c) 2024, sakumisu
*
* SPDX-License-Identifier: Apache-2.0
*/
#ifndef BOOTUF2_CONFIG_H
#define BOOTUF2_CONFIG_H

#define CONFIG_PRODUCT            "CherryDAP"
#define CONFIG_BOARD              "ESP32-P4X-Function-EV-Board"
#define CONFIG_BOOTUF2_INDEX_URL  "https://github.com/cherry-embedded/CherryDAP"

#define CONFIG_BOOTUF2_CACHE_SIZE         4096
#define CONFIG_BOOTUF2_SECTOR_SIZE        512
#define CONFIG_BOOTUF2_SECTOR_PER_CLUSTER 2
#define CONFIG_BOOTUF2_SECTOR_RESERVED    1
#define CONFIG_BOOTUF2_NUM_OF_FAT         2
#define CONFIG_BOOTUF2_ROOT_ENTRIES       64

#define CONFIG_BOOTUF2_FAMILYID 0x3D308E94 /* ESP32-P4 in the official UF2 family list */
#define CONFIG_BOOTUF2_FLASHMAX 0x200000   /* size of the ota_0 / ota_1 partitions, see partitions.csv */

/* application bytes per UF2 block */
#define BOOTUF2_PAYLOAD_SIZE 256

#endif
