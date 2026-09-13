# Agent Workflow Notes

## Commit policy

- **Never commit automatically.** After finishing a change, stop and report;
  wait for the user's explicit confirmation, then commit.
- Commit messages follow the repo style: `<subsystem>: <summary>`
  (e.g. `kernel: ...`, `net/tcp: ...`), with a body explaining the change.
- Always include the sign-off trailer, i.e. use `git commit -s`:
  `Signed-off-by: Chengdong Wang <wangcd91@gmail.com>`

## Build verification

- Style check (run before committing C/C++/CMake changes):
  - `python scripts/check_style.py` must report all files clean
    (`--fix-c` reformats C/C++ in place).
- Target builds and host unit tests: **do not run them yourself.**  After
  committing, remind the user to run:
  - `cmake -B build/qemu_riscv64 -DBOARD=qemu/riscv64 && cmake --build build/qemu_riscv64`
  - `cmake -B build/qemu_riscv32 -DBOARD=qemu/riscv32 && cmake --build build/qemu_riscv32`
  - `cmake -B build_host -S test/host && cmake --build build_host`
    (note: several test files have pre-existing -Werror unused-variable failures;
    only regressions in files actually touched matter).
