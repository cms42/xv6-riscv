### Test suite overview

#### How tests are run
- Automated harness: `test-xv6.py`
  - Full user tests: `./test-xv6.py usertests`
  - Quick subset: `./test-xv6.py -q usertests`
  - Crash tests: `./test-xv6.py crash`
  - Log durability tests: `./test-xv6.py log`
- Manual run in QEMU: `make qemu` then run programs from the xv6 shell.

#### What gets built and where tests live
- User programs are in `user/`. The full test battery is `user/usertests.c` (compiled to `_usertests`).
- The Makefile’s `UPROGS` list controls which user programs are included in the initial filesystem image (`fs.img`).
- Some specialized stress programs also exist, e.g. `user/grind.c`, `user/logstress.c`, etc.

#### Adding new tests
- Create a new C file under `user/` (e.g., `user/slabtest.c`). Include `user/user.h` and follow existing patterns.
- Add the new program to `UPROGS` in `Makefile` so it’s shipped into `fs.img`.
- Option A (standalone): run it manually in QEMU or extend `test-xv6.py` to invoke it.
- Option B (integrated): add a new test case function inside `user/usertests.c` and register it in the `tests[]` list so `usertests` runs it under the harness.

#### Slab-related tests
- Kernel self-test (optional): compiled in with `make SLAB_SELFTEST=1 ...`. Runs `kmem_selftest()` at boot and panics on failure.
- User programs:
  - `slabtest`: functional checks for slab-backed kernel paths (pipes, exec argv). Prints `slabtest: OK` on success.
  - `slabfuzz [seed] [iterations]`: fuzz/stress small-object paths (pipes + userspace churn). Prints progress and final seed/iters.

#### Tips for writing kernel-stress tests
- Prefer small, deterministic tests inside `usertests` for functional coverage.
- Use separate long-running stress programs (like `grind`) for fuzzing; make them time/iteration bounded and optionally seedable for reproducibility.


