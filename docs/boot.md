# Boot filesystem

The ISO build copies `sys/boot.inf` to `/boot.inf` on the disc. Other boot
media must contain a regular file with that name at the filesystem root.
The file may be empty.

At startup the kernel mounts supported optical and floppy filesystems, then
uses the one with `/boot.inf` as `/`. If none or more than one contains the
marker, it reports an error and keeps the initrd (or an empty temporary root).
The initrd and other mounted filesystems remain available under `/mnt`.

A marker identifies a candidate, not the physical boot device. Copies on
multiple media, or on both ISO 9660 and UDF views of a hybrid disc, are
ambiguous. USB storage and FAT32 are not currently supported.
