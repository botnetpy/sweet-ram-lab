"""Type and width corrections for the disposable SWEET-only 8796 checkout."""
import re


def adapt(root):
    def change(name, old, new, count=1):
        f = root/name
        text = f.read_text()
        if text.count(old) != count or old == new:
            raise ValueError(f"Review {name}: {old!r}")
        f.write_text(text.replace(old, new))

    # A ppnum is integral. Preserve the same zero sentinel in comparisons.
    change("osfmk/arm/model_dep.c", "(ppnum_t)NULL", "(ppnum_t)0", 3)

    # Decode a small integer passed as an opaque mcache cookie. Validate
    # at native pointer width before narrowing to the enumeration.
    mbuf = "bsd/kern/uipc_mbuf.c"
    marker = "static unsigned int\nmbuf_slab_alloc(void *arg,"
    change(mbuf, marker, """static mbuf_class_t
sweet_mbuf_class(void *cookie)
{
	uintptr_t value = (uintptr_t)cookie;
	if (value > (uintptr_t)MBUF_CLASS_MAX) {
		panic("SWEET invalid mbuf class");
	}
	return (mbuf_class_t)value;
}

""" + marker)
    change(mbuf, "(mbuf_class_t)arg", "sweet_mbuf_class(arg)", 7)

    # F_SETIOTYPE takes a 32-bit flag word, not a pointer to memory.
    change("bsd/kern/kern_descrip.c", "param = (uint32_t) param_ptr;",
           """if ((uintptr_t)param_ptr > UINT32_MAX) {
				error = EINVAL;
				goto out;
			}
			param = (uint32_t)(uintptr_t)param_ptr;""")
    # Known, constant minimum pipe bucket. Keep it coupled to the table.
    pipe = "bsd/kern/sys_pipe.c"
    key = "static const unsigned int pipesize_blocks[] = {512,"
    change(pipe, key, "#define SWEET_PIPE_MIN 512u\n" + key.replace("512,", "SWEET_PIPE_MIN,"))
    change(pipe, "pipe_size  = MAX(PIPE_SIZE, pipesize_blocks[0]);",
           '_Static_assert(PIPE_SIZE >= SWEET_PIPE_MIN, "unexpected pipe geometry");\n\t\tpipe_size = PIPE_SIZE;')

    # Local flags share a 32-bit container. One signed bit cannot hold +1.
    path = "bsd/netinet/ip_output.c"
    text = (root/path).read_text()
    end = text.index("} ipobf = { .raw = 0 };")
    start = text.rindex("union {", 0, end)
    bits = text[start:end]
    if bits.count("boolean_t ") != 9 or bits.count(": 1;") != 9 or "uint32_t raw;" not in bits:
        raise ValueError("Unknown IPv4 flags")
    change(path, bits, bits.replace("boolean_t ", "unsigned int "))
    change("bsd/skywalk/nexus/flowswitch/flow/flow_entry.c",
           "sf->sf_svc_class = fe->fe_svc_class;",
           "sf->sf_svc_class = (packet_svc_class_t)fe->fe_svc_class;")

    # The SWEET test has no UART. Keep driver-only objects within the same
    # conditions as the original registration sites.
    serial = "pexpert/arm/pe_serial.c"
    guard = "#if defined(PI3_UART) || defined(VMAPPLE_UART) || defined(DOCKCHANNEL_UART) || defined(APPLE_UART)\n"
    helper = ("static void\nregister_serial_functions(struct pe_serial_functions *fns)\n"
              "{\n\tfns->next = gPESF;\n\tgPESF = fns;\n}\n")
    if len(re.findall(r"^\s*register_serial_functions\(&", (root/serial).read_text(), re.M)) != 4:
        raise ValueError("New serial driver")
    change(serial, helper, guard + helper + "#endif\n")
    for line in ("\tDTEntry         entryP = NULL;\n", "\tuint32_t        prop_size;\n",
                 "\tuintptr_t const *reg_prop;\n"):
        change(serial, line, guard+line+"#endif\n")
    print("SWEET16 corrected packet flags, mbuf cookies, descriptor width, pipe geometry and serial declarations")
