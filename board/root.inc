/* Inside IOFindBSDRoot, before disk image or other media discovery.
 * All root selection remains subject to XNU's secure-root policy. */
#if defined(ARM64_BOARD_CONFIG_SWEET)
#if !CONFIG_SECURE_BSD_ROOT || !CONFIG_KERNEL_INTEGRITY
#error SWEET requires kernel integrity and secure BSD root support
#endif
    dev_t sweet_root = (dev_t)-1;
    if (didRam || mountAttempts != 1 || rootNameSize < 4 ||
        strcmp(rdBootVar, "md0") != 0 || !PE_state.bootArgs ||
        !PE_state.deviceTreeHead || !PE_state.deviceTreeSize) {
        panic("SWEET invalid RAM root request");
    }
    {
        IORegistryEntry *chosen = IORegistryEntry::fromPath("/chosen", gIODTPlane);
        if (!chosen || chosen->getProperty("boot-uuid") ||
            chosen->getProperty("root-matching") || chosen->getProperty("rootpath") ||
            chosen->getProperty("root-dmg") || chosen->getProperty("root-ramfile") ||
            chosen->getProperty("boot-ramdmg") || chosen->getProperty("rootdev")) {
            panic("SWEET invalid or conflicting chosen node");
        }
        chosen->release();
        IORegistryEntry *mem = IORegistryEntry::fromPath("/chosen/memory-map", gIODTPlane);
        if (!mem) {
            panic("SWEET missing memory map");
        }
        OSData *disk = OSDynamicCast(OSData, mem->getProperty("RAMDisk"));
        const boot_args *args = static_cast<const boot_args *>(PE_state.bootArgs);
        const struct sweet_mapping map = {
            end_kern, sweet_original_args_va,
            reinterpret_cast<uintptr_t>(PE_state.deviceTreeHead),
            sweet_to_virtual, sweet_to_physical
        };
        if (!disk || args->deviceTreeLength != PE_state.deviceTreeSize ||
            !sweet_register_root(args, &map, disk->getBytesNoCopy(),
                                 disk->getLength(), &sweet_root)) {
            panic("SWEET invalid RAM mapping or device registration");
        }
        mem->release();
        didRam = 1;
    }
#endif
