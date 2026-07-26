/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Command-line shell task
 *
 * Reads a line one byte at a time (via console_read) so the shell can
 * echo each character and handle backspace, then splits the line on
 * whitespace and looks up the first token in the linker-collected
 * command table.  The table is delimited by the symbols
 * @c __eas_shell_cmd_start__ / @c __eas_shell_cmd_end__ defined in the
 * board linker script.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/config.h>
#include <eas/console.h>
#include <eas/thread.h>
#include <eas/sys/printk.h>

#include <eas/shell.h>

#define EAS_SHELL_TASK_PRIORITY   5
#define EAS_SHELL_STACK_SIZE      2048
#define EAS_SHELL_CMDLINE_SIZE    128
#define EAS_SHELL_MAX_ARGC        10

extern const struct eas_shell_cmd __eas_shell_cmd_start__[];
extern const struct eas_shell_cmd __eas_shell_cmd_end__[];

static struct eas_thread eas_shell_thread;
static char eas_shell_stack[EAS_SHELL_STACK_SIZE];

static inline int shell_read(char *buf, int size)
{
    return console_read(buf, size);
}

/* Echo a single character back to the console. */
static inline void shell_echo(char c)
{
    console_write(&c, 1);
}

/*
 * Read one line into @p buf (NUL-terminated), echoing characters as
 * they arrive.  Stops at CR or LF.  Supports backspace / DEL to rub
 * out the last character.
 *
 * @return the line length (>= 0, excluding the NUL); a negative
 *         value signals EOF / read error and tells the caller to stop.
 */
static int eas_shell_get_cmdline(char *buf, int size)
{
    int len = 0;

    printk("$ ");

    while (len < size - 1) {
        char c;
        int n = shell_read(&c, 1);
        if (n < 0)
            return -1;
        if (n == 0)
            continue;

        if (c == '\r' || c == '\n') {
            shell_echo('\n');
            break;
        }

        if (c == 0x08 || c == 0x7f) {
            /* Backspace (BS) or Delete (DEL). */
            if (len > 0) {
                len--;
                /* VT100: move left, overwrite with space, move left. */
                shell_echo(0x08);
                shell_echo(' ');
                shell_echo(0x08);
            }
            continue;
        }

        buf[len++] = c;
        shell_echo(c);
    }

    buf[len] = '\0';
    return len;
}

static uint32_t eas_shell_parse_cmdline(char *cmd_line, char *argv[],
                                        uint32_t count)
{
    uint32_t s = 0, e = 0;
    uint32_t argc = 0;

    while (s < count) {
        if (cmd_line[s] == ' ' || cmd_line[s] == '\t') {
            s++;
            continue;
        }

        e = s;
        while (e < count && cmd_line[e] != ' ' && cmd_line[e] != '\t') {
            e++;
        }

        if (argc >= EAS_SHELL_MAX_ARGC)
            break;

        argv[argc++] = &cmd_line[s];
        cmd_line[e]  = '\0';
        s = e + 1;
    }

    return argc;
}

static void eas_shell_execute(uint32_t argc, char *argv[])
{
    const struct eas_shell_cmd *cmd;

    if (argc == 0)
        return;

    for (cmd = __eas_shell_cmd_start__; cmd < __eas_shell_cmd_end__; cmd++) {
        if (strcmp(argv[0], cmd->name) == 0) {
            if (cmd->entry != NULL)
                cmd->entry((struct eas_shell_cmd *)cmd, argc, argv);
            return;
        }
    }

    printk("no command found: %s (try 'help')\n", argv[0]);
}

static void eas_shell_entry(void *arg)
{
    static char cmd_line[EAS_SHELL_CMDLINE_SIZE];
    char *argv[EAS_SHELL_MAX_ARGC];
    uint32_t argc;
    int count;

    (void)arg;

    while ((count = eas_shell_get_cmdline(cmd_line, sizeof(cmd_line))) >= 0) {
        argc = eas_shell_parse_cmdline(cmd_line, argv, (uint32_t)count);
        eas_shell_execute(argc, argv);
    }

    printk("shell: input closed, exiting\n");
}

static void eas_shell_cmd_help(struct eas_shell_cmd *self,
                               uint32_t argc, char *argv[])
{
    const struct eas_shell_cmd *cmd;

    (void)self;
    (void)argc;
    (void)argv;

    for (cmd = __eas_shell_cmd_start__; cmd < __eas_shell_cmd_end__; cmd++)
        printk("%s:  %s\n", cmd->name, cmd->info ? cmd->info : "");
}

EAS_SHELL_CMD_ADD(help, eas_shell_cmd_help, "list registered commands");

void eas_shell_init(void)
{
    eas_thread_create(&eas_shell_thread, "shell", EAS_SHELL_TASK_PRIORITY,
                      eas_shell_stack, sizeof(eas_shell_stack),
                      eas_shell_entry, NULL);
}
