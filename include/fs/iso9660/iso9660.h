#ifndef _ISO9660_H
#define _ISO9660_H

#include "drivers/block/block_device.h"
#include "fs/vfs/vfs.h"

vfs_node_t* iso9660_init( block_device_t* device );

#endif
