"""Match XNU 8796 users of optional Apple profiling to the SWEET profile."""
import os
import re


def adapt(root):
    if os.environ.get("GITHUB_ACTIONS") != "true" or os.environ.get("RUNNER_OS") != "macOS":
        raise SystemExit("Requires the disposable macOS checkout")
    timer = (root/"osfmk/kern/timer_call.h").read_text()
    task = (root/"osfmk/kern/task.h").read_text()
    if ("#if KPERF\n\tRUNNING_TIMER_KPERF,\n#endif" not in timer
            or not re.search(r"#if KPC\n[^\n]*\n\s*uint32_t t_kpc;[^\n]*\n#endif", task)):
        raise SystemExit("Review conditional profiling members")

    # Leave normal scheduling, AST consumption, tracing and the timer array
    # size assertion in effect. These are the few unconditional call sites
    # in the pinned release. Original lines are retained under each guard.
    source = {}
    count = 0

    def guard(path, feature, line, repeats=1, *, block_end=None):
        nonlocal count
        if path not in source:
            source[path] = (root/path).read_text()
        lines = source[path].splitlines(keepends=True)
        positions = [i for i, s in enumerate(lines) if s.strip() == line]
        if len(positions) != repeats:
            raise ValueError(f"Unexpected profiling site in {path}: {line}")
        for i in reversed(positions):
            last = i
            if block_end:
                # Only a single profiling call and optional C comment can
                # be inside a guarded block. Never swallow other statements.
                calls = [k for k in range(i+1, min(len(lines), i+7))
                         if lines[k].strip() == block_end]
                if len(calls) != 1:
                    raise ValueError(f"Unexpected profiling block in {path}")
                last = calls[0] + 1
                if (last >= len(lines) or lines[last].strip() != "}"
                        or re.sub(r"/\*.*?\*/", "", "".join(lines[i+1:last-1]), flags=re.S).strip()):
                    raise ValueError(f"Unexpected statements in {path}")
            body = lines[i:last+1]
            lines[i:last+1] = [f"#if !defined(ARM64_BOARD_CONFIG_SWEET) || {feature}\n",
                               *body, "#endif /* optional SWEET profiling */\n"]
            count += 1
        source[path] = "".join(lines)

    guard("osfmk/kern/processor.c", "KPERF", "[RUNNING_TIMER_KPERF] = kperf_timer_expire,")
    guard("osfmk/kern/task.c", "KPC", "new_task->t_kpc = 0;")
    guard("osfmk/kern/ast.c", "KPERF", "#include <kperf/kperf_kpc.h>")
    guard("osfmk/kern/ast.c", "KPERF", "kperf_kpc_thread_ast(thread);")
    guard("osfmk/arm64/pcb.c", "KPC", "#include <kern/kpc.h>")
    guard("osfmk/arm64/pcb.c", "KPC", "kpc_off_cpu(old);", 2)

    sched = "osfmk/kern/sched_prim.c"
    guard(sched, "KPC", "#include <kern/kpc.h>")
    guard(sched, "KPERF", "bool was_idle = false;")
    guard(sched, "KPERF", "was_idle = true;")
    guard(sched, "KPERF", "if (was_idle) {",
          block_end="kperf_running_setup(processor, processor->last_dispatch);")

    trace = "bsd/kern/kern_ktrace.c"
    guard(trace, "KPERF", "kperf_disable_sampling();")
    for mask in ("reset_mask", "ktrace_active_mask & config_mask", "ktrace_active_mask"):
        guard(trace, "KPERF", f"if ({mask} & KTRACE_KPERF) " + "{", block_end="kperf_reset();")
    if count != 15 or len(source) != 6:
        raise ValueError("Unexpected profiling guard coverage")
    for path, body in source.items():
        (root/path).write_text(body)
    print("SWEET16 guarded 15 optional profiling sites in six source units")
