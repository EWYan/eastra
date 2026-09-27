/*---------------------------------------------------------------------------/
/  FatFs configuration for eastra (R0.16)
/
/  Complete replacement for upstream ffconf.h: ff.h skips its own
/  include once FFCONF_DEF is defined, and this file is force-included
/  (-include) into every translation unit of the fs library, so the
/  west checkout of the FatFs sources stays pristine.
/---------------------------------------------------------------------------*/

#define FFCONF_DEF 80386 /* Revision ID -- also skips upstream ffconf.h */

/* ---- Function configuration ------------------------------------------- */

#define FF_FS_READONLY  0 /* read/write: 'fs write', f_mkfs          */
#define FF_FS_MINIMIZE  0 /* keep f_stat/f_mkdir/f_unlink/f_opendir  */
#define FF_USE_FIND     0
#define FF_USE_MKFS     1 /* 'fs mkfs'                               */
#define FF_USE_FASTSEEK 0
#define FF_USE_EXPAND   0
#define FF_USE_CHMOD    0
#define FF_USE_LABEL    0
#define FF_USE_FORWARD  0
#define FF_USE_STRFUNC  0
#define FF_PRINT_LLI    0 /* no long-long in f_printf                */
#define FF_PRINT_FLOAT  0 /* no float in f_printf                    */
#define FF_STRF_ENCODE  3 /* (unused while FF_LFN_UNICODE == 0)      */

/* ---- Locale / namespace ------------------------------------------------ */

#define FF_CODE_PAGE   437 /* US OEM: built-in table, no conversion API */
#define FF_USE_LFN     1   /* static LFN workspace: no heap dependency  */
#define FF_MAX_LFN     255
#define FF_LFN_UNICODE 0 /* ANSI/OEM paths                            */
#define FF_LFN_BUF     255
#define FF_SFN_BUF     12
#define FF_FS_RPATH    0
#define FF_PATH_DEPTH  10 /* (unused while FF_FS_RPATH == 0)           */

/* ---- Drive / volume ----------------------------------------------------- */

#define FF_VOLUMES         1 /* drive 0 = the board's SDCARD0 alias       */
#define FF_STR_VOLUME_ID   0
#define FF_VOLUME_STRS     "SD"
#define FF_MULTI_PARTITION 0   /* one partition per volume              */
#define FF_MIN_SS          512 /* SD speaks a fixed 512-byte sector         */
#define FF_MAX_SS          512
#define FF_LBA64           0 /* 32-bit LBA: < 2 TiB, no GPT               */
#define FF_MIN_GPT         0x10000000
#define FF_USE_TRIM        0

/* ---- System ------------------------------------------------------------- */

#define FF_FS_TINY      0 /* per-object sector buffers (RAM is fine)   */
#define FF_FS_EXFAT     0
#define FF_FS_NORTC     1 /* no RTC in the kernel yet                  */
#define FF_NORTC_MON    1
#define FF_NORTC_MDAY   1
#define FF_NORTC_YEAR   2026
#define FF_FS_CRTIME    0
#define FF_FS_NOFSINFO  0
#define FF_FS_LOCK      0
#define FF_FS_REENTRANT 0 /* serialized: the shell runs one command   */
#define FF_FS_TIMEOUT   1000
