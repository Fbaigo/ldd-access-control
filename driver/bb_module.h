#ifndef __BB_AC_MODULE_H__
#define __BB_AC_MODULE_H__

/* Linux LKM includes */
#include <linux/init.h>             ///! Macros used to mark up functions e.g., __init __exit
#include <linux/module.h>           ///! Core header for loading LKMs into the kernel
#include <linux/version.h>
#include <linux/kernel.h>           ///! Contains types, macros, functions for the kernel
#include <linux/moduleparam.h>      ///! For module_param macro and using parameters with a module   

#include <linux/fs.h>               ///! System calls specific operations such as read, write, etc. Follow its prototipes
#include <linux/cdev.h>
#include <linux/uaccess.h>          ///! https://stackoverflow.com/questions/46302524/copy-to-user-undefined-in-linux-kernel-version-4-12-8
//#include <asm/uaccess.h>	        ///! for put_user
#include <linux/device.h>
#include <linux/kdev_t.h>
#include <linux/types.h>            ///! For instance dev_t
#include <linux/slab.h>             ///! For kmalloc

/* Linux platform device includes */
#include <linux/io.h>
#include <linux/platform_device.h>  ///! Platform driver struct
#include <linux/of_device.h>        ///! of_device_id
#include <linux/sizes.h>            ///! For ioremap and io mapping page sizes: SZ_4K, SZ_16k and so on. See https://docs.huihoo.com/doxygen/linux/kernel/3.7/linux_2sizes_8h.html
#include <linux/interrupt.h>        ///! For get_irq
#include <linux/of_irq.h>
#include <linux/jiffies.h>          ///! for jiffies and get_jiffies_64
#include <linux/timer.h>            ///! for timer_setup
#include <linux/wait.h>
#include <linux/delay.h>            ///! For msleep

#include "bb_modtypes.h"

#define AC_MAX_DEVICES      (int) 1                             ///! Reminder: 20 bits for the minor number and 12 bits for the major number
#define AC_BASE_NAME        (const char*) "actd3"
#define AC_PLATFORM_NAME    (const char*) "ac-board"
#define AC_CLASS_NAME       (const char*) "access-control"

#define ITS_OPEN            1

///! @brief Module's specific platform device
#define GPIO2_SIZE          SZ_4K                       ///! May be managed using a single page
#define AC_ADDR_NODE_NAME   (const char*) "address"
#define AC_REV_NODE_NAME    (const char*) "revision"

#define CM_PER_SIZE         SZ_1K                       ///! May be managed using a single page
#define CM_SIZE             SZ_128K 

#define CM_PER_ADDR         0x44E00000
#define CM_PER_MODMODEMASK  0x03
#define CM_PER_MODENABLED   0x02

#define CM_ADDR             0x44E10000

///! Compatible strings for the edited device tree
///! Required for binding the device tree to a specific platform dirver 
static const struct of_device_id ac_dt_compatible_ids[] = {
    { .compatible = "fb,omap4-gpio-2" }, ///! gpio2: interconnect@48000000 segment@100000 target-module@ac000 gpio@0
    { /* end of the table */ },
};

struct beep_n_leds{
    struct output_beep_n_leds{
        unsigned int port16;     ///! Buzzer 
        unsigned int port15;     ///! LED
        unsigned int port14;     ///! LED

        struct oo_conf_module{
            unsigned int port16;
            unsigned int port15;
            unsigned int port14;
        } conf_module_offsets;
    } outputs;
};

struct keyboard {
    struct outputs{
        unsigned int port9;
        unsigned int port8;
        unsigned int port7;
        unsigned int port6;

        struct o_conf_module{
            unsigned int port9;
            unsigned int port8;
            unsigned int port7;
            unsigned int port6;
        } conf_module_offsets;
    } outputs;

    struct inputs{
        unsigned int port3;
        unsigned int port13;
        unsigned int port12;
        unsigned int port11;
        unsigned int port10;

        struct i_conf_module{
            unsigned int port3;
            unsigned int port13;
            unsigned int port12;
            unsigned int port11;
            unsigned int port10;
        } conf_module_offsets;
    } inputs;
};

/// @brief Module's specific device driver
struct ac_device {
    /* char device specific data starts here */
    struct device* ac_devnode;                      ///! Device node, one per device
    struct cdev cdev;                               ///! char device structure
    unsigned int is_device_open;
    /* Application */
    size_t size;                                    ///! amount of data stored here
    char inputcode[BB_MAXCODE_LEN];
    unsigned int orange_led_on_time;
    unsigned int green_led_on_time;
    unsigned int red_led_on_time;
    unsigned int beep_on_time;
    unsigned int debounce_time_ms;
    unsigned int keyboard_sweep_ms;

    /* char device specific data ends here */
    
    /* platform device specific data starts here */
    struct platform_device* pdev;                   ///! platform device structure (could be a structure device)
    
    struct ac_arguments ac_args;
    int irq;
    /* device GPIO pointers start here */
    void* gpio_base_va;
    u32 gpio_base_pa;                               ////! 0x481ac000
    u32 revision;
    void *cm_per_base_va;
    u32 cm_per_base_pa;
    void *cm_base_va;
    u32 cm_base_pa;                                 ///! 0x44E10000
    
    struct keyboard pins;
    struct beep_n_leds beep_and_leds;
    struct timer_list key_sweep_timer;
    struct timer_list key_timeout;
    struct timer_list led_timer;
    struct timer_list beep_timer;

    /* platform device specific data ends here */

};

///! Columns: output pins (high one at a time)
///! Rows: input pins (rising edge irq - internal pull down)

#define AC_ROW          4
#define AC_COL          4
#define AC_INVALID_ROW  0xFF
#define AC_INVALID_COL  0xFF

typedef enum {
    AC_ROW1 = 1024,
    AC_ROW2 = 2048,
    AC_ROW3 = 4096,
    AC_ROW4 = 8192,
} ac_rowkeys;

typedef enum {
    AC_COL1 = 64,
    AC_COL2 = 128,
    AC_COL3 = 256,
    AC_COL4 = 512,
} ac_colkeys;

unsigned int ac_key_matrix[AC_ROW][AC_COL] = {
    {'1','2','3','A'}, 
    {'4','5','6','B'},
    {'7','8','9','C'},
    {'*','0','#','D'}
    };

#endif