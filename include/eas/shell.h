/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Minimal command-line shell
 *
 * Commands are registered at link time via @ref EAS_SHELL_CMD_ADD: each
 * invocation emits a @c eas_shell_cmd instance into a dedicated
 * @c .eas.shell.cmd.* section.  The linker script collects them between
 * the symbols @c __eas_shell_cmd_start__ and @c __eas_shell_cmd_end__,
 * and the shell task iterates that array to resolve command names.
 *
 * The shell task expects a blocking line-input hook, @ref eas_shell_read,
 * to be supplied by the console layer.  Until an RX-capable console
 * exists on the current board the shell simply blocks there.
 */

#ifndef EAS_SUBSYS_SHELL_H
#define EAS_SUBSYS_SHELL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct eas_shell_cmd;

/** Command entry-point signature. */
typedef void (*eas_shell_cmd_fn)(struct eas_shell_cmd *cmd,
                                 uint32_t argc, char *argv[]);

/** Descriptor emitted by @ref EAS_SHELL_CMD_ADD. */
struct eas_shell_cmd {
    const char        *name;
    eas_shell_cmd_fn   entry;
    const char        *info;
};

/**
 * @brief Register a shell command.
 *
 * Places a @ref eas_shell_cmd record into the @c .eas.shell.cmd.<name>
 * section so the linker script can gather it into the command table.
 *
 * @param _name  Bare command identifier (also its typed-in name).
 * @param _fn    Command entry function.
 * @param _info  Short help string.
 */
#define EAS_SHELL_CMD_ADD(_name, _fn, _info)                                \
    __attribute__((used, section(".eas.shell.cmd." #_name)))                \
    static const struct eas_shell_cmd __eas_shell_cmd_##_name = {           \
        .name  = #_name,                                                    \
        .entry = (_fn),                                                     \
        .info  = (_info),                                                   \
    }

/**
 * @brief Start the shell task.
 *
 * Spawns a kernel thread that reads a line, tokenises it, and dispatches
 * to a registered command.  Safe to call after the scheduler is running.
 */
void eas_shell_init(void);

/**
 * @brief Read a line of input for the shell.
 *
 * Provided by the console/board layer.  Must block until a whole line
 * (terminated by @c '\n') is available, echoing to the user is optional
 * but expected on a real console.
 *
 * @param buf   Destination buffer.
 * @param size  Buffer size in bytes.
 * @return Number of bytes stored (including the terminating @c '\n'),
 *         or @c <=0 on error / EOF.
 */
int eas_shell_read(char *buf, int size);

#ifdef __cplusplus
}
#endif

#endif /* EAS_SUBSYS_SHELL_H */
