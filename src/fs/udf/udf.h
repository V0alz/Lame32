#ifndef _UDF_H
#define _UDF_H

#include "../../driver/block/block_device.h"
#include "../vfs/vfs.h"

/* Read-only: 2048-byte blocks, one physical partition, files under 2 GiB.
   Virtual, sparable and metadata partitions and continuation extents are unsupported.
   The device must outlive the mounted filesystem. */
vfs_node_t* udf_init( block_device_t* device );

#endif
