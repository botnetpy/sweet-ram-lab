"""SWEET only. Keep in-memory compression, deny disk and freezer swap."""
import re

GUARD = "#if defined(ARM64_BOARD_CONFIG_SWEET)\n"


def once(text, old, new):
    if text.count(old) != 1:
        raise ValueError("Unrecognized XNU 8796 VM policy site " + old[:70])
    return text.replace(old, new)


def guarded_function(text, name, result, marker):
    # Retain the upstream signature, linkage and conditional compilation.
    start, = re.finditer(r"^" + name + r"\(([^\n]*)\)\n\{\n", text, re.M)
    end = text.index("\n}\n", start.end()) + 1
    original = text[start.end():end]
    if marker not in original:
        raise ValueError("Unexpected body for " + name)
    params = start.group(1)
    unused = ""
    if params not in ("", "void"):
        for field in params.split(","):
            identifier = re.search(r"(\w+)$", field)[1]
            unused += "\t(void)" + identifier + ";\n"
    return (text[:start.end()] + GUARD + unused + "\t" + result + "\n#else\n" +
            original + "#endif\n" + text[end:])


def adapt(root):
    vm = root / "osfmk/vm"
    pageout = vm / "vm_pageout.c"
    backing = vm / "vm_compressor_backing_store.c"
    files = root / "bsd/vm/vm_compressor_backing_file.c"
    compressor = vm / "vm_compressor.c"

    # With CONFIG_JETSAM, memorystatus_pages_update supplies an unsigned
    # count. Use that live value instead of the desktop uint64_t assignment.
    page = pageout.read_text()
    pressure = "#if !XNU_TARGET_OS_OSX\n\n\tavailable_memory = (uint64_t) memorystatus_available_pages;"
    page = once(page, pressure, pressure.replace("!XNU_TARGET_OS_OSX",
                "!XNU_TARGET_OS_OSX || (defined(ARM64_BOARD_CONFIG_SWEET) && CONFIG_JETSAM)"))
    # 8796's stock NO_SWAP case still sets swap_is_present. Keep all three
    # swap flags zero so neither VM nor freezer starts the disk backend.
    page = guarded_function(page, "vm_config_init",
        """bzero(&vm_config, sizeof(vm_config));
	vm_compressor_mode = VM_PAGER_COMPRESSOR_NO_SWAP;
	vm_config.compressor_is_present = TRUE;
	vm_config.compressor_is_active = TRUE;""",
        "case VM_PAGER_COMPRESSOR_NO_SWAP:")
    comp = compressor.read_text()
    startup = "\tif (VM_CONFIG_SWAP_IS_PRESENT) {\n\t\tvm_compressor_swap_init();\n\t}\n"
    comp = once(comp, startup, GUARD + """	if (vm_compressor_mode != VM_PAGER_COMPRESSOR_NO_SWAP ||
	    VM_CONFIG_SWAP_IS_PRESENT || VM_CONFIG_SWAP_IS_ACTIVE || VM_CONFIG_FREEZER_SWAP_IS_ACTIVE) {
		panic("SWEET requires the in-memory compressor only");
	}
#else
""" + startup + "#endif\n")

    # Reject disk allocation and calls to enqueue swap writes. A zero limit
    # also needs a zero configured-space result, as the original getter
    # silently substitutes a desktop maximum when the configured limit is 0.
    store = backing.read_text()
    for name, result, marker in (
        ("vm_compressor_swap_init_swap_file_limit", "vm_num_swap_files_config = 0;",
         "VM_SWAP_MIN_VOLUME_CAPACITY"),
        ("vm_swap_get_max_configured_space", "return 0;", "VM_MAX_SWAP_FILE_NUM"),
        ("vm_swap_create_file", "return FALSE;", "vm_swapfile_open("),
        ("vm_swap_put", "return KERN_FAILURE;", "SWAP_WRITE"),
    ):
        store = guarded_function(store, name, result, marker)

    # Deny I/O at the BSD boundary as well, including trim, capacity
    # probing, diagnostic recording and the freeze budget query. No file
    # handle can be acquired, and a valid handle on close is inconsistent.
    bsd = files.read_text()
    denials = (
        ("vm_swapfile_open", "if (vp) { *vp = NULL; }", "O_CREAT | O_TRUNC"),
        ("vm_swapfile_close", 'if (vp) { panic("SWEET unexpected swap vnode"); }', "unlink1("),
        ("vm_swapfile_get_blksize", "return 0;", "vfs_devblocksize("),
        ("vm_swapfile_get_transfer_size", "return 0;", "f_iosize"),
        ("vm_swapfile_preallocate", "return EROFS;", "vnode_setsize("),
        ("vm_record_file_write", "return EROFS;", "vn_rdwr(UIO_WRITE"),
        ("vm_swapfile_io", "return ENODEV;", "vnode_pageout("),
        ("vnode_trim_list", "return ENOTSUP;", "DKIOCUNMAP"),
        ("vm_swap_vol_get_budget", "return ENODEV;", "DKIOCGETMAXSWAPWRITE"),
        ("vm_swap_vol_get_capacity", "if (capacity) { *capacity = 0; }\n\treturn ENODEV;",
         "DKIOCGETBLOCKCOUNT"),
    )
    for name, result, marker in denials:
        bsd = guarded_function(bsd, name, result, marker)
    if bsd.count(GUARD) != len(denials):
        raise ValueError("Unexpected swap file entry coverage")
    for path, data in ((pageout, page), (compressor, comp), (backing, store), (files, bsd)):
        path.write_text(data)
    print("SWEET16 staged in-memory compression, Jetsam pressure accounting, no swap initialization, "
          "zero swap space and ten BSD file denials")
