/**
 * @file    bb_module.c
 * @author  Federico Baigorria
 * @date    1 September 2025
 * @version 0.2
 * @brief  Based on An introductory "Hello World!" loadable kernel module (LKM) that can display a message
 * in the /var/log/kern.log file when the module is loaded and removed. The module can accept an
 * argument when it is loaded -- the name, which appears in the kernel log files.
 * @see https://github.com/derekmolloy/exploringBB/ (derek's molloy site no longer valid)
*/

///! Device definitions
#include "bb_module.h"

MODULE_LICENSE("GPL");                                      ///! License type. This affects runtime behavior (tainted)
MODULE_AUTHOR("Federico Baigorria");                        ///! visible when you use modinfo
MODULE_DESCRIPTION("Access control LKM for BBB");           ///! visible when you use modinfo
MODULE_VERSION("0.2");

/// @brief Module parameters
static char *startup_msg = "revision 0.2";                ///! LKM argument. Can leave a default value
module_param(startup_msg, charp, S_IRUGO);                  ///! Param desc. charp = char ptr, S_IRUGO can be read/not changed
MODULE_PARM_DESC(startup_msg, "Startup debug msg");         ///! parameter description. Desplayed in /var/log/kern.log

//static int is_device_open = !ITS_OPEN;                      ///! For file operations support

/// @brief For device node creations
static dev_t ac_dev_region;                                 ///! For all device allocate a region (numbering)
static struct class* ac_class;                              ///! Device driver class. Just one

/* Platform device driver operations */
MODULE_DEVICE_TABLE(of, ac_dt_compatible_ids);              ///! of: Open Firmware support (CONFIG_OF = y)

///! For the GPIO IRQ
DECLARE_WAIT_QUEUE_HEAD(ac_inputcode_wait_queue);
static unsigned int ac_return_code = 0;
static unsigned int ac_flush_irq_code = 0;


/* GPIO peripheral firmware */

static unsigned int ac_gpio_ouput_ports_status(void *gpio_base_add){
    unsigned int reg_offset = 0x13C;
    unsigned int reg_val;

    reg_val = ioread32(gpio_base_add + reg_offset); ///! GPIO_DATAOUT
    return reg_val;
}

static void ac_gpio_port_set_single_port(void *gpio_base_addr, unsigned int port){
    unsigned int reg_offset = 0x194;
    iowrite32((0x1 << port), gpio_base_addr + reg_offset); ///! GPIO_SETDATAOUT
}

static void ac_gpio_port_clear_single_port(void *gpio_base_addr, unsigned int port){
    unsigned int reg_offset = 0x190;
    iowrite32((0x1 << port), gpio_base_addr + reg_offset); ///! GPIO_CLEARDATAOUT
}

static void ac_gpio_port_set_ports(void *gpio_base_addr, unsigned int port){
    unsigned int reg_offset = 0x194;
    iowrite32((port), gpio_base_addr + reg_offset); ///! GPIO_SETDATAOUT

}

static void ac_gpio_port_clear_ports(void *gpio_base_addr, unsigned int port){
    unsigned int reg_offset = 0x190;
    iowrite32((port), gpio_base_addr + reg_offset); ///! GPIO_CLEARDATAOUT
}

/* Device driver file operations */

static int ac_device_release(struct inode *inode, struct file *file)
{
    struct ac_device *dev = (struct ac_device *)file->private_data;
	dev->is_device_open = !ITS_OPEN;		/* We're now ready for our next caller */

    if(dev){
	    printk(KERN_INFO "[%s]: Device release called\n", AC_CLASS_NAME);
	    dev->is_device_open = !ITS_OPEN;		/* We're now ready for our next caller */
    }

	return 0;
}

static int ac_device_open(struct inode *inode, struct file *file) {
    struct ac_device *dev;
    dev = container_of(inode->i_cdev, struct ac_device, cdev);

    if(dev->is_device_open){
        printk(KERN_WARNING "[%s]: Device already opened\n", AC_CLASS_NAME);
		return -EBUSY;
    }

    if(dev == NULL){
	    printk(KERN_INFO "[%s]: Can't open device\n", AC_CLASS_NAME);
        return -EFAULT;
    }

    dev->is_device_open = ITS_OPEN;
	printk(KERN_INFO "[%s]: Device is opened\n", AC_CLASS_NAME);

    ///! ON time
    dev->orange_led_on_time = 1;
    dev->green_led_on_time = 1;
    dev->red_led_on_time = 1;
    dev->beep_on_time = 1;

    file->private_data = dev;

    return 0;
}

static int ac_check_code_validity(char *inputcode){
    int ret_code = 0;

    ///! Code must end with a '*'
    if(inputcode[BB_MAXCODE_LEN-2] != '*'){
	    printk(KERN_INFO "[%s]: Code input missing trailing *\n", AC_CLASS_NAME);
        ret_code = -1;
    }

    ///! Code must be numeric. No letters
    ///! If it has less than 4 numeric chars it will also fail
    for(int i=0; i<BB_MAXCODE_LEN-2; i++){
        if( inputcode[i] < 48 || inputcode[i] > 57){
            ret_code = -1;
            break;
        }
    }

    return ret_code;
}

static int ac_device_read(struct file *file, char __user *user_buffer, size_t size, loff_t *offset) {
    struct ac_device *dev;
    dev = (struct ac_device *) file->private_data;

    ssize_t _count;

	printk(KERN_INFO "[%s]: Waiting for code input\n", AC_CLASS_NAME);
    wait_event_interruptible(ac_inputcode_wait_queue, ac_return_code == 1);

	printk(KERN_INFO "[%s]: Code input: %s\n", AC_CLASS_NAME, dev->inputcode);
    ac_return_code = 0;

    ssize_t _len = strlen(dev->inputcode);

    if(ac_check_code_validity(dev->inputcode) < 0){
        dev->inputcode[0] = 'F';
        dev->inputcode[BB_MAXCODE_LEN-1] = '\0';
    }

    _count = copy_to_user(user_buffer, dev->inputcode, _len);

    if (_count){
        printk(KERN_ERR "[%s]: Can't send input code to user\n", AC_CLASS_NAME);
        return -EFAULT;
    } else {
        printk(KERN_INFO "[%s]: Sending to user %s\n", AC_CLASS_NAME, dev->inputcode); ///! Do not use user_buffer directly since it's not under kernel's address space mapping
    }

    *offset += (_len - _count);
    return (_len - _count);  ///! on success it should be 0 i.e EOF
}

static int validate_command(unsigned char command){
    int ret_code;

    switch (command){
        case FORBIDDEN:
            ret_code = -1;
            break;
        case BEEP:
        case GREEN_LED_ON:
        case RED_LED_ON:
        case ORANGE_LED_ON:
            ret_code = 0;
            break;

        default:
            ret_code = -1;
            break;
    }

    return ret_code;
}

static void update_on_times(struct ac_device *dev){
    switch (dev->ac_args.command){
        case BEEP:
            dev->beep_on_time = dev->ac_args.msec * 10;
            break;
        case GREEN_LED_ON:
            dev->green_led_on_time = dev->ac_args.msec * 10;
            break;
        case RED_LED_ON:
            dev->red_led_on_time = dev->ac_args.msec * 10;
            break;
        case ORANGE_LED_ON:
            dev->orange_led_on_time = dev->ac_args.msec * 10;
            break;
        default:
            break;
    }

}

static void ac_led_activity_cb(struct timer_list *tmrr){
    struct ac_device *dev = from_timer(dev, tmrr, led_timer); ///! from_timer is just a wrapper of container_of

    printk(KERN_INFO "[%s]: LED timeout!\n", AC_CLASS_NAME);

    ///! Active high - turn off
    ac_gpio_port_clear_single_port(dev->gpio_base_va, dev->beep_and_leds.outputs.port15);
    ac_gpio_port_clear_single_port(dev->gpio_base_va, dev->beep_and_leds.outputs.port14);
}

static void ac_buzzer_activity_cb(struct timer_list *tmrr){
    struct ac_device *dev = from_timer(dev, tmrr, beep_timer); ///! from_timer is just a wrapper of container_of

    printk(KERN_INFO "[%s]: Buzzer timeout!\n", AC_CLASS_NAME);

    ///! Active high - turn off
    ac_gpio_port_clear_single_port(dev->gpio_base_va, dev->beep_and_leds.outputs.port16);
}

static void beep_on_key_pressed(struct ac_device *dev){
    unsigned int timeout = 30;

    ac_gpio_port_set_single_port(dev->gpio_base_va, dev->beep_and_leds.outputs.port16);

    if(timer_pending(&dev->beep_timer)){
        printk(KERN_INFO "[%s]: Buzzer output is still active. Dropping request\n", AC_CLASS_NAME);
        return;
    }

    del_timer(&dev->beep_timer); ///! Do not use del_timer_sync here
    
    timer_setup(&dev->beep_timer, ac_buzzer_activity_cb, 0);
    dev->beep_timer.expires = get_jiffies_64() + msecs_to_jiffies(timeout);
    add_timer(&dev->beep_timer);
}

static void turn_beep_leds(struct ac_device *dev){
    unsigned int timeout = 0;

    switch (dev->ac_args.command){
        case BEEP:
            timeout = dev->beep_on_time;
            ac_gpio_port_set_single_port(dev->gpio_base_va, dev->beep_and_leds.outputs.port16);
            break;
        case GREEN_LED_ON:
            timeout = dev->green_led_on_time;
            ac_gpio_port_set_single_port(dev->gpio_base_va, dev->beep_and_leds.outputs.port15);
            break;
        case RED_LED_ON:
            timeout = dev->red_led_on_time;
            ac_gpio_port_set_single_port(dev->gpio_base_va, dev->beep_and_leds.outputs.port14);
            break;
        case ORANGE_LED_ON:
            timeout = dev->orange_led_on_time;
            ac_gpio_port_set_single_port(dev->gpio_base_va, dev->beep_and_leds.outputs.port15);
            ac_gpio_port_set_single_port(dev->gpio_base_va, dev->beep_and_leds.outputs.port14);
            break;
        default:
            break;
    }

    if(dev->ac_args.command == GREEN_LED_ON ||
        dev->ac_args.command == RED_LED_ON ||
        dev->ac_args.command == ORANGE_LED_ON){
        
        if(timer_pending(&dev->led_timer)){
            printk(KERN_INFO "[%s]: LED output is still active. Dropping request\n", AC_CLASS_NAME);
            return;
        }

        printk(KERN_INFO "[%s]: Starting LED output timeout\n", AC_CLASS_NAME);
        del_timer(&dev->led_timer); ///! Do not use del_timer_sync here
        
        timer_setup(&dev->led_timer, ac_led_activity_cb, 0);
        dev->led_timer.expires = get_jiffies_64() + msecs_to_jiffies(timeout);
        add_timer(&dev->led_timer);
    }

    if(dev->ac_args.command == BEEP){
        if(timer_pending(&dev->beep_timer)){
            printk(KERN_INFO "[%s]: Buzzer output is still active. Overlapping request\n", AC_CLASS_NAME);
            //return;
        }

        printk(KERN_INFO "[%s]: Starting buzzer output timeout\n", AC_CLASS_NAME);
        del_timer(&dev->beep_timer); ///! Do not use del_timer_sync here
        
        timer_setup(&dev->beep_timer, ac_buzzer_activity_cb, 0);
        dev->beep_timer.expires = get_jiffies_64() + msecs_to_jiffies(timeout);
        add_timer(&dev->beep_timer);
    }

}

static int ac_device_write(struct file *file, const char __user *user_buffer, size_t size, loff_t *offset)
{
    struct ac_device *dev = (struct ac_device *) file->private_data;
    ssize_t _count;
    char local_buffer[BB_COMMAND_LEN];

	//printk(KERN_INFO "[%s]: Write operation received. Offset:%lld\tsize %d\n", AC_CLASS_NAME, *offset, size);

    if(size > sizeof(local_buffer)){
	    printk(KERN_INFO "[%s]: Write size operation is greater than permited: %d > %d \n", AC_CLASS_NAME, size, sizeof(struct ac_arguments));
        return -EFAULT;
    }

    /* read data from user buffer to my_data->buffer */
    _count = copy_from_user(local_buffer, user_buffer, size);

    if(_count > 0){
	    printk(KERN_INFO "[%s]: Write copy_from_user operation failed\n", AC_CLASS_NAME);
        return -EFAULT; 
    }

    dev->ac_args.command = local_buffer[0];
    dev->ac_args.msec = local_buffer[1];

    if(validate_command(dev->ac_args.command) < 0){
        printk(KERN_INFO "[%s]: Unsupported command\n", AC_CLASS_NAME);
        return -EFAULT;
    }

    printk(KERN_INFO "[%s]: Command %c\n", AC_CLASS_NAME, dev->ac_args.command); ///! Do not use user_buffer directly since it's not under kernel's address space mapping
    printk(KERN_INFO "[%s]: ten of msec %d\n", AC_CLASS_NAME, (int) dev->ac_args.msec); ///! Do not use user_buffer directly since it's not under kernel's address space mapping

    update_on_times(dev);
    turn_beep_leds(dev);

    *offset += (size - _count);

    return (size - _count);
}

/// @brief Module device operations
static const struct file_operations ac_fops = {
    .owner = THIS_MODULE,
    .open = ac_device_open,
    .read = ac_device_read,
    .write = ac_device_write,
    .release = ac_device_release,
    //.unlocked_ioctl = my_ioctl
};

/* User event registry (for device class) */

static int acdev_uevent(struct device *dev, struct kobj_uevent_env *env) {
	printk(KERN_INFO "[%s]: Setting new user event mode 0666\n", AC_CLASS_NAME);
    add_uevent_var(env, "DEVMODE=%#o", 0666);
    return 0;
}

/// @brief Module's specific platform device driver



static unsigned int ac_gpio_read_port_status(void *gpio_base_addr){
    unsigned int gpio_read_val;
    unsigned int reg_offset = 0x138;

    gpio_read_val = ioread32(gpio_base_addr + reg_offset);          ///! GPIO_DATAIN
    return gpio_read_val;
}

/**
 * @brief GPIO Output Enable register
 * At reset, all the GPIO related pins are configured as input 
 * and output capabilities are disabled.
 * This method sets the port pin as input
 * 
 * port_mode = 0x01 means input
 * port_mode = 0x00 means output
 * @param gpio_base_addr 
 * @param port 
 */
static void ac_gpio_oe_config_single_port(void *gpio_base_addr, unsigned int port, unsigned int port_mode){
    unsigned int gpio_read_val;
    unsigned int reg_offset = 0x134;

    gpio_read_val = ioread32(gpio_base_addr + reg_offset);          ///! GPIO_OE
    gpio_read_val &= ~(0x01 << port);
    gpio_read_val |= (port_mode << port);
    iowrite32((u32) gpio_read_val, gpio_base_addr + reg_offset);    ///! GPIO_OE
}

static int ac_gpio_rst_done(void *gpio_base_addr){
    int gpio_read_val;
    unsigned int reg_offset = 0x114;

    gpio_read_val = ioread32(gpio_base_addr + reg_offset);          ///! GPIO_SYSSTATUS
    gpio_read_val &= 0x01;

    return gpio_read_val;
}

static void ac_cm_gpio_mode_only_output(void *gpio_base_addr, unsigned int port, unsigned int reg_offset) {
    unsigned int reg_val = 0x0;

    ///! MUXMODE: [0:2] Mux mode selection Mode 7 (GPIO)
    ///! PULLUDEN: [3] Disable pull down/up 1 - Enable 0
    ///! PULLTYPESEL: [4] Pad pull up/down selection. Pulldown 0 - pullup 1
    ///! RXACTIVE: [5] Receiver disabled 0 - enabled 1
    ///! SLEWCTRL: [6] Fast 0 - Slow 1 (see datasheet)

    reg_val |= 0x07 | (0x01 << 3);
    iowrite32(reg_val, gpio_base_addr + reg_offset);    
}

static void ac_cm_gpio_mode_only_input(void *gpio_base_addr, unsigned int port, unsigned int reg_offset) {
    unsigned int reg_val = 0x0;

    ///! MUXMODE: [0:2] Mux mode selection Mode 7 (GPIO)
    ///! PULLUDEN: [3] Disable pull down/up 1 - Enable 0
    ///! PULLTYPESEL: [4] Pad pull up/down selection. Pulldown 0 - pullup 1
    ///! RXACTIVE: [5] Receiver disabled 0 - enabled 1
    ///! SLEWCTRL: [6] Fast 0 - Slow 1 (see datasheet)

    reg_val = 0x07 | (0x01 << 5);

    iowrite32(reg_val, gpio_base_addr + reg_offset);
}

static void ac_gpio_disable_irq0_gen_single_port(void *gpio_base_addr, unsigned int port){
    ///! Disables IRQ generation
    unsigned int reg_val = 0x0;
    unsigned int reg_offset = 0x3C;

    reg_val = ioread32(gpio_base_addr + reg_offset); ///! GPIO_IRQSTATUS_CLR_0
    reg_val &= ~(0x01 << port);
    reg_val |= (0x01 << port);
    
    iowrite32(reg_val, gpio_base_addr + reg_offset);
}

static void ac_gpio_disable_irq0_gen_ports(void *gpio_base_addr){
    ///! Disables all ports IRQ generation
    unsigned int reg_val = 0xFFFFFFFF;
    unsigned int reg_offset = 0x3C;
    
    iowrite32(reg_val, gpio_base_addr + reg_offset);    ///! GPIO_IRQSTATUS_CLR_0
}

static void ac_gpio_enable_irq0_gen_single_port(void *gpio_base_addr, unsigned int port){
    ///! Enables IRQ generation
    unsigned int reg_val = 0x0;
    unsigned int reg_offset = 0x34;

    reg_val = ioread32(gpio_base_addr + reg_offset); ///! GPIO_IRQSTATUS_SET_0
    reg_val &= ~(0x01 << port);
    reg_val |= (0x01 << port);
    
    iowrite32(reg_val, gpio_base_addr + reg_offset);
}

static void ac_clear_irq0_pending(void *gpio_base_addr, unsigned int port){
    ///! Clear IRQ on write
    unsigned int reg_val = 0x0;
    unsigned int reg_offset = 0x2C;
    
    reg_val |= (0x01 << port);
    iowrite32(reg_val, gpio_base_addr + reg_offset); ///! GPIO_IRQSTATUS_0
}

static unsigned int ac_get_irq0_pending_status(void *gpio_base_addr){
    ///! Clear IRQ on write
    unsigned int reg_offset = 0x2C;
    unsigned int reg_val;

    reg_val = ioread32(gpio_base_addr + reg_offset); ///! GPIO_IRQSTATUS_0
    return reg_val;
}

static void ac_set_irq_at_low_level(void *gpio_base_addr, unsigned int port){
    unsigned int reg_offset = 0x140;
    unsigned int reg_val = 0x0;

    reg_val = ioread32(gpio_base_addr + reg_offset); ///! GPIO_LEVELDETECT0
    reg_val &= ~(0x01 << port);
    reg_val |= (0x01 << port);
    
    iowrite32(reg_val, gpio_base_addr + reg_offset);
}

static void ac_set_irq_at_falling(void *gpio_base_addr, unsigned int port){
    unsigned int reg_offset = 0x14C;
    unsigned int reg_val = 0x0;

    reg_val = ioread32(gpio_base_addr + reg_offset); ///! GPIO_LEVELDETECT0
    reg_val &= ~(0x01 << port);
    reg_val |= (0x01 << port);
    
    iowrite32(reg_val, gpio_base_addr + reg_offset);
}

static void ac_set_irq_at_rising(void *gpio_base_addr, unsigned int port){
    unsigned int reg_offset = 0x148;
    unsigned int reg_val = 0x0;

    reg_val = ioread32(gpio_base_addr + reg_offset); ///! GPIO_LEVELDETECT0
    reg_val &= ~(0x01 << port);
    reg_val |= (0x01 << port);
    
    iowrite32(reg_val, gpio_base_addr + reg_offset);
}

static void ac_gpio_debounce_enable(void *gpio_base_addr, unsigned int port){
    unsigned int reg_offset = 0x150;
    unsigned int reg_val = 0x0;

    reg_val = ioread32(gpio_base_addr + reg_offset); ///! GPIO_DEBOUNCENABLE
    reg_val &= ~(0x01 << port);
    reg_val |= (0x01 << port);
    
    iowrite32(reg_val, gpio_base_addr + reg_offset);
}

static void ac_gpio_set_debounce_time(void *gpio_base_addr, unsigned int time_ms){
    unsigned int step_us = 31;
    unsigned int debouncing_val = ( (time_ms * 1000) / step_us ) -1;
    unsigned int reg_offset = 0x154;
    
    iowrite32(debouncing_val, gpio_base_addr + reg_offset);
}

static void ac_gpio_sysconfig_no_idle(void *gpio_base_addr){
    unsigned int reg_offset = 0x10;
    unsigned int reg_val = 0x0;

    reg_val = ioread32(gpio_base_addr + reg_offset); ///! GPIO_SYSCONFIG
    reg_val &= ~(0x03 << 3);
    reg_val |= (0x01 << 3);
    
    iowrite32(reg_val, gpio_base_addr + reg_offset);
}

static void ac_gpio_sysconfig_force_reset(void *gpio_base_addr){
    unsigned int reg_offset = 0x10;
    unsigned int reg_val = 0x02;

    iowrite32(reg_val, gpio_base_addr + reg_offset);
}

static void ac_gpio_ctrl(void *gpio_base_addr){
    unsigned int reg_offset = 0x130;
    unsigned int reg_val = 0x0;

    iowrite32(reg_val, gpio_base_addr + reg_offset);
}

static void ac_keyboard_timeout_cb(struct timer_list *tmrr){
    printk(KERN_INFO "[%s]: Keyboard timeout! Unlocking file operations\n", AC_CLASS_NAME);

    ac_return_code = 1;
    ac_flush_irq_code = 1;
    wake_up_interruptible(&ac_inputcode_wait_queue);
}

static irqreturn_t ac_gpio_irq_handler(int irq,  void *dev){
    struct ac_device *ac_model;
    ac_model = (struct ac_device*) dev;
    unsigned int row_pressed, active_col;
    unsigned int reg_offset;
    unsigned int irq_pin, out_pin;

    static unsigned int keycount = 0;

    printk(KERN_INFO "[%s]: Entered GPIO IRQ handler\n", AC_CLASS_NAME);

    ///! Keyboard timeout. Flush input code
    if(ac_flush_irq_code){
        ac_flush_irq_code = 0;
        keycount = 0;
    }

    if(keycount == 0){
        ///! Fill invalid code. This will avoid to return a non 4 character code
        for(int i=0; i<BB_MAXCODE_LEN-1; i++){
            ac_model->inputcode[i] = '\0';
        }

        printk(KERN_INFO "[%s]: Starting keyboard timeout\n", AC_CLASS_NAME);
        del_timer(&ac_model->key_timeout); ///! Do not use del_timer_sync here
        
        timer_setup(&ac_model->key_timeout, ac_keyboard_timeout_cb, 0);
        ac_model->key_timeout.expires = get_jiffies_64() + msecs_to_jiffies(30000);
        add_timer(&ac_model->key_timeout);
    }
    /* See
        enum irqreturn {
	    IRQ_NONE		= (0 << 0),
	    IRQ_HANDLED		= (1 << 0),
	    IRQ_WAKE_THREAD		= (1 << 1),
        };
    */

    irq_pin = ac_get_irq0_pending_status(ac_model->gpio_base_va);
    out_pin = ac_gpio_ouput_ports_status(ac_model->gpio_base_va);

    //printk(KERN_INFO "[%s]: GPIO_IRQSTATUS_0: %d\n", AC_CLASS_NAME, irq_pin);
    //printk(KERN_INFO "[%s]: GPIO_DATAOUT %d\n", AC_CLASS_NAME, out_pin);

    ///! Clear IRQ on write
    reg_offset = 0x2C;
    iowrite32(0xFFFFFFFF, ac_model->gpio_base_va + reg_offset); ///! GPIO_IRQSTATUS_0

    switch(irq_pin){
        case AC_ROW1:  ///! Port 10
            row_pressed = 0x0;
            break;
        
        case AC_ROW2:  ///! Port 11
            row_pressed = 0x1;
            break;

        case AC_ROW3:  ///! Port 12
            row_pressed = 0x2;
            break;

        case AC_ROW4:  ///! Port 13
            row_pressed = 0x3;
            break;
        
        default:
            row_pressed = AC_INVALID_ROW;
            break;
    }

    switch(out_pin){
        case AC_COL1:  ///! Port 7
            active_col = 0x0;
            break;
        
        case AC_COL2:  ///! Port 11
            active_col = 0x1;
            break;

        case AC_COL3:  ///! Port 12
            active_col = 0x2;
            break;

        case AC_COL4:  ///! Port 13
            active_col = 0x3;
            break;
        
        default:
            active_col = AC_INVALID_COL;
            break;
    }

    if(row_pressed != AC_INVALID_ROW && active_col != AC_INVALID_COL){
        printk(KERN_INFO "[%s]: New key pressed %c. Keycount: %d\n", AC_CLASS_NAME, ac_key_matrix[row_pressed][active_col], keycount);
        beep_on_key_pressed(ac_model);

        ac_model->inputcode[keycount] = ac_key_matrix[row_pressed][active_col];
        keycount++;
        
        if(keycount >= BB_MAXCODE_LEN-1){
            keycount = 0;
            ac_model->inputcode[BB_MAXCODE_LEN-1] = '\0';
            printk(KERN_INFO "[%s]: Code %s\n", AC_CLASS_NAME, ac_model->inputcode);
            
            del_timer(&ac_model->key_timeout); ///! Do not use del_timer_sync here

            ac_return_code = 1;
            wake_up_interruptible(&ac_inputcode_wait_queue);
            return IRQ_HANDLED;
        }
        
    }

    return IRQ_HANDLED;
}

static void ac_keyboard_sweep_cb(struct timer_list *tmrr){
    static unsigned int active_col = 0x0;

    struct ac_device *dev = from_timer(dev, tmrr, key_sweep_timer); ///! from_timer is just a wrapper of container_of
    
    ///! Clear IRQ on write
    unsigned int reg_offset = 0x2C;
    iowrite32(0xFFFFFFFF, dev->gpio_base_va + reg_offset); ///! GPIO_IRQSTATUS_0

    ac_gpio_disable_irq0_gen_ports(dev->gpio_base_va);

    switch (active_col) {
        case 0x0:
            ac_gpio_port_clear_single_port(dev->gpio_base_va, dev->pins.outputs.port9);
            ac_gpio_port_set_single_port(dev->gpio_base_va, dev->pins.outputs.port6);
            active_col = 0x1;
            break;
        
        case 0x1:
            ac_gpio_port_clear_single_port(dev->gpio_base_va, dev->pins.outputs.port6);
            ac_gpio_port_set_single_port(dev->gpio_base_va, dev->pins.outputs.port7);
            active_col = 0x2;
            break;

        case 0x2:
            ac_gpio_port_clear_single_port(dev->gpio_base_va, dev->pins.outputs.port7);
            ac_gpio_port_set_single_port(dev->gpio_base_va, dev->pins.outputs.port8);
            active_col = 0x3;
            break;

        case 0x3:
            ac_gpio_port_clear_single_port(dev->gpio_base_va, dev->pins.outputs.port8);
            ac_gpio_port_set_single_port(dev->gpio_base_va, dev->pins.outputs.port9);
            active_col = 0x0;
            break;

    }

    mod_timer(&dev->key_sweep_timer, get_jiffies_64() + msecs_to_jiffies(dev->keyboard_sweep_ms));

    ac_gpio_enable_irq0_gen_single_port(dev->gpio_base_va, dev->pins.inputs.port10);
    ac_gpio_enable_irq0_gen_single_port(dev->gpio_base_va, dev->pins.inputs.port11);
    ac_gpio_enable_irq0_gen_single_port(dev->gpio_base_va, dev->pins.inputs.port12);
    ac_gpio_enable_irq0_gen_single_port(dev->gpio_base_va, dev->pins.inputs.port13);

    return;
}

/* Platform device driver methods */
///! Called per each platform device
static int ac_platform_probe(struct platform_device *pdev){
    printk(KERN_INFO "[%s]: Probing new device %s\n", AC_CLASS_NAME, pdev->name);

    int err;
    u32 gpio_rev_val;
    struct device_node *ac_gpio_node = pdev->dev.of_node;
    struct ac_device *ac_model;
    unsigned int reg_offset;

    if(!ac_gpio_node){
        printk(KERN_ERR "[%s]: Device tree node doesn't exist\n", AC_CLASS_NAME);
        return -ENODEV;
    }

    ac_model = kmalloc(sizeof(struct ac_device), GFP_KERNEL);
    if (!ac_model){
        printk(KERN_ERR "[%s]: Probing failed. Can't allocate memory for new device platform\n", AC_CLASS_NAME);
        return -ENOMEM;
    }

    ac_model->pdev = pdev;

    err = of_property_read_u32(ac_gpio_node, AC_ADDR_NODE_NAME, &ac_model->gpio_base_pa);
    if(err < 0){
        printk(KERN_ERR "[%s]: Failed to read node property %s\n", AC_CLASS_NAME, AC_REV_NODE_NAME);
        kfree(ac_model);
        return -ENODEV;
    }

    /* GPIO configuration for keyboard */
    ac_model->pins.outputs.port6 = 0x06;
    ac_model->pins.outputs.port7 = 0x07;
    ac_model->pins.outputs.port8 = 0x08;
    ac_model->pins.outputs.port9 = 0x09;
    
    ac_model->pins.inputs.port10 = 0x0A;
    ac_model->pins.inputs.port11 = 0x0B;
    ac_model->pins.inputs.port12 = 0x0C;
    ac_model->pins.inputs.port13 = 0x0D;

    ac_model->pins.outputs.conf_module_offsets.port6 = 0x8A0;   ///! lcd_data0
    ac_model->pins.outputs.conf_module_offsets.port7 = 0x8A4;   ///! lcd_data1
    ac_model->pins.outputs.conf_module_offsets.port8 = 0x8A8;   ///! lcd_data2
    ac_model->pins.outputs.conf_module_offsets.port9 = 0x8AC;   ///! lcd_data3

    ac_model->pins.inputs.conf_module_offsets.port10 = 0x8B0;  ///! lcd_data4
    ac_model->pins.inputs.conf_module_offsets.port11 = 0x8B4;  ///! lcd_data5
    ac_model->pins.inputs.conf_module_offsets.port12 = 0x8B8;  ///! lcd_data6
    ac_model->pins.inputs.conf_module_offsets.port13 = 0x8BC;  ///! lcd_data7

    /* GPIO configuration for LEDs and beep */
    ac_model->beep_and_leds.outputs.port16 = 0x10;
    ac_model->beep_and_leds.outputs.port15 = 0x0F;
    ac_model->beep_and_leds.outputs.port14 = 0x0E;

    //ac_model->beep_and_leds.outputs.conf_module_offsets.port22 = 0x8E0;
    //ac_model->beep_and_leds.outputs.conf_module_offsets.port23 = 0x8E4;
    //ac_model->beep_and_leds.outputs.conf_module_offsets.port24 = 0x8E8;

    ac_model->beep_and_leds.outputs.conf_module_offsets.port16 = 0x8C8;
    ac_model->beep_and_leds.outputs.conf_module_offsets.port15 = 0x8C4;
    ac_model->beep_and_leds.outputs.conf_module_offsets.port14 = 0x8C0;

    /**
     * @brief Check that GPIO2 clock module is enabled 
     * @details 
     * See GPIO clock configuration. See 8.1.12 Clock Module Registers
     * See memory map: Table 2-2. L4_WKUP Peripheral Memory Map
     */

    reg_offset = 0xb0;
    unsigned int cm_per_val = 0x0;

    ac_model->cm_per_base_pa = CM_PER_ADDR;
    ac_model->cm_per_base_va = ioremap(ac_model->cm_per_base_pa, CM_PER_SIZE);

    if(ac_model->cm_per_base_va == NULL)
    {
        printk(KERN_ERR "[%s]: Can't map CM_PER_GPIO2_CLKCTRL. Failed to get a new memory page\n", AC_CLASS_NAME);
        kfree(ac_model);
        return -EIO;
    }

    ///! GPIO2 module clock CM_PER_GPIO2_CLKCTRL needs to be enabled
    printk(KERN_INFO "[%s]: Setting CM_PER_GPIO2_CLKCTRL module\n", AC_CLASS_NAME);
    cm_per_val |= 0x02;         ///! MODULEMODE enabled
    cm_per_val |= 0x01 << 18;   ///! OPTFCLKEN_GPIO_2_GDBCLK enabled (optiona functionality i.e debounce clock)

    iowrite32(cm_per_val, ac_model->cm_per_base_va + reg_offset);

    cm_per_val = ioread32(ac_model->cm_per_base_va + reg_offset);
    printk(KERN_INFO "[%s]: New CM_PER_GPIO2_CLKCTRL content: %d\n", AC_CLASS_NAME, cm_per_val);

    ///! Pad configuration : 9.2.2 Pad Control Registers
    ///! AKA PADCONF, pinmux, etc. Not easy to find
    ///! See memory map: Table 2-2. L4_WKUP Peripheral Memory Map (continued) - Control Module Registers
    ///! Register 9.3.1.50 conf_<module>_<pin> Register (offset = 800h–A34h) page 1515
    ac_model->cm_base_pa = CM_ADDR;
    ac_model->cm_base_va = ioremap(ac_model->cm_base_pa, CM_SIZE);
    
    if(ac_model->cm_base_va == NULL)
    {
        printk(KERN_ERR "[%s]: Can't map Control Module Configuration register. Failed to get a new memory page\n", AC_CLASS_NAME);
        iounmap(ac_model->cm_per_base_va);
        kfree(ac_model);
        return -EIO;
    }

    /* PAD configuration outputs */
    ac_cm_gpio_mode_only_output(ac_model->cm_base_va,
        ac_model->beep_and_leds.outputs.port14,
        ac_model->beep_and_leds.outputs.conf_module_offsets.port14);

    ac_cm_gpio_mode_only_output(ac_model->cm_base_va,
        ac_model->beep_and_leds.outputs.port15,
        ac_model->beep_and_leds.outputs.conf_module_offsets.port15);

    ac_cm_gpio_mode_only_output(ac_model->cm_base_va,
        ac_model->beep_and_leds.outputs.port16,
        ac_model->beep_and_leds.outputs.conf_module_offsets.port16);

    ac_cm_gpio_mode_only_output(ac_model->cm_base_va,
        ac_model->pins.outputs.port6,
        ac_model->pins.outputs.conf_module_offsets.port6);

    ac_cm_gpio_mode_only_output(ac_model->cm_base_va,
        ac_model->pins.outputs.port7,
        ac_model->pins.outputs.conf_module_offsets.port7);
    
    ac_cm_gpio_mode_only_output(ac_model->cm_base_va,
        ac_model->pins.outputs.port8,
        ac_model->pins.outputs.conf_module_offsets.port8);

    ac_cm_gpio_mode_only_output(ac_model->cm_base_va,
        ac_model->pins.outputs.port9,
        ac_model->pins.outputs.conf_module_offsets.port9);

    /* PAD configuration Inputs */
    ac_cm_gpio_mode_only_input(ac_model->cm_base_va,
        ac_model->pins.inputs.port10,
        ac_model->pins.inputs.conf_module_offsets.port10);

    ac_cm_gpio_mode_only_input(ac_model->cm_base_va,
        ac_model->pins.inputs.port11,
        ac_model->pins.inputs.conf_module_offsets.port11);

    ac_cm_gpio_mode_only_input(ac_model->cm_base_va,
        ac_model->pins.inputs.port12,
        ac_model->pins.inputs.conf_module_offsets.port12);

    ac_cm_gpio_mode_only_input(ac_model->cm_base_va,
        ac_model->pins.inputs.port13,
        ac_model->pins.inputs.conf_module_offsets.port13);

    ///! GPIO2 I/O mapping
    ///! See https://docs.kernel.org/driver-api/device-io.html#c.ioremap
    
    ac_model->gpio_base_va = ioremap(ac_model->gpio_base_pa, GPIO2_SIZE);

    if(ac_model->gpio_base_va == NULL)
    {
        printk(KERN_ERR "[%s]: Can't map GPIO2. Failed to get a new memory page\n", AC_CLASS_NAME);
        iounmap(ac_model->cm_base_va);
        iounmap(ac_model->cm_per_base_va);
        kfree(ac_model);
        return -EIO;
    }

    gpio_rev_val = (u32) ioread32(ac_model->gpio_base_va);
    printk(KERN_INFO "[%s]: GPIO2 revision %#x\n", AC_CLASS_NAME, gpio_rev_val);
    err = of_property_read_u32(ac_gpio_node, AC_REV_NODE_NAME, &ac_model->revision);
    
    if(err < 0){
        printk(KERN_ERR "[%s]: Failed to read node property %s\n", AC_CLASS_NAME, AC_REV_NODE_NAME);
        iounmap(ac_model->gpio_base_va);
        iounmap(ac_model->cm_base_va);
        iounmap(ac_model->cm_per_base_va);
        kfree(ac_model);
        return -ENODEV;
    }

    /* This should be enough for confirming that the HW is ready and available */
    if(ac_model->revision != gpio_rev_val){
        printk(KERN_ERR "[%s]: GPIO current revision %u doesn't match expected revision %u\n", AC_CLASS_NAME, gpio_rev_val, ac_model->revision);
        iounmap(ac_model->gpio_base_va);
        iounmap(ac_model->cm_base_va);
        iounmap(ac_model->cm_per_base_va);
        kfree(ac_model);
        return -EIO;
    }
    
    ac_gpio_sysconfig_force_reset(ac_model->gpio_base_va);

    /*if(ac_gpio_rst_done(ac_model->gpio_base_va)){
        printk(KERN_INFO "[%s]: GPIO module reset completed\n", AC_CLASS_NAME);
    } 
    else {
        printk(KERN_ERR "[%s]: GPIO module reset incomplete\n", AC_CLASS_NAME);
    }*/

    ac_gpio_ctrl(ac_model->gpio_base_va);
    ac_gpio_sysconfig_no_idle(ac_model->gpio_base_va);

    /*
    The platform_get_irq() Linux kernel function retrieves the IRQ 
    number for a device, using the num argument as an index 
    into the device's interrupt array as defined in its Device Tree
    or platform data. The IRQ number returned is a kernel-internal identifier, 
    mapped from the device's hardware interrupt, and is intended to be passed to
    functions like request_irq() to register an interrupt handler. 

    See line no 4935 from DT interrupts = <0x20>;
    Just 1 single element so the num argument is 0
    0x20 matches the GPIOINT2A interrupt from GPIO2 source
    See Table 6-1. ARM Cortex-A8 Interrupts (continued) (page 544)
    */
    int irq_req_res; 
    ac_model->irq = platform_get_irq(pdev, 0);

    if(ac_model->irq < 0){
        printk(KERN_ERR "[%s]: Couldn't get interrupt property from DT\n", AC_CLASS_NAME);
        iounmap(ac_model->gpio_base_va);
        kfree(ac_model);
        return -ENXIO;
    }
    
    //printk(KERN_INFO "[%s]: Linux kernel IRQ line %d\n", AC_CLASS_NAME, ac_model->irq);

    ///! See https://docs.kernel.org/core-api/genericirq.html#c.request_irq
    ///! https://stackoverflow.com/questions/22471142/what-is-dev-id-parameter-in-request-irq
    
    /*irq_req_res = request_irq(ac_model->irq,
        (irq_handler_t)ac_gpio_irq_handler, 
        IRQF_TRIGGER_RISING, pdev->name, ac_model);*/
    irq_req_res = request_irq(ac_model->irq,
        (irq_handler_t)ac_gpio_irq_handler, 
        IRQF_TRIGGER_NONE, pdev->name, ac_model);

    if(irq_req_res < 0){
        printk(KERN_ERR "[%s]: Couldn't get an interrupt line\n", AC_CLASS_NAME);
        free_irq(ac_model->irq, NULL);
        iounmap(ac_model->gpio_base_va);
        kfree(ac_model);
        return -ENXIO;
    }

    printk(KERN_INFO "[%s]: Setting required GPIO pads\n", AC_CLASS_NAME);

    /* GPIO outputs */
    ac_gpio_oe_config_single_port(ac_model->gpio_base_va, 
        ac_model->pins.outputs.port6, 0x00);

    ac_gpio_oe_config_single_port(ac_model->gpio_base_va, 
        ac_model->pins.outputs.port7, 0x00);

    ac_gpio_oe_config_single_port(ac_model->gpio_base_va, 
        ac_model->pins.outputs.port8, 0x00);

    ac_gpio_oe_config_single_port(ac_model->gpio_base_va, 
        ac_model->pins.outputs.port9, 0x00);

    ac_gpio_oe_config_single_port(ac_model->gpio_base_va, 
        ac_model->beep_and_leds.outputs.port14, 0x00);

    ac_gpio_oe_config_single_port(ac_model->gpio_base_va, 
        ac_model->beep_and_leds.outputs.port15, 0x00);

    ac_gpio_oe_config_single_port(ac_model->gpio_base_va, 
        ac_model->beep_and_leds.outputs.port16, 0x00);

    /* Inputs */
    ac_gpio_oe_config_single_port(ac_model->gpio_base_va, 
        ac_model->pins.inputs.port10, 0x01);

    ac_gpio_debounce_enable(ac_model->gpio_base_va, 
        ac_model->pins.inputs.port10);

    ac_gpio_oe_config_single_port(ac_model->gpio_base_va, 
        ac_model->pins.inputs.port11, 0x01);

    ac_gpio_debounce_enable(ac_model->gpio_base_va, 
        ac_model->pins.inputs.port11);

    ac_gpio_oe_config_single_port(ac_model->gpio_base_va, 
        ac_model->pins.inputs.port12, 0x01);

    ac_gpio_debounce_enable(ac_model->gpio_base_va, 
        ac_model->pins.inputs.port12);

    ac_gpio_oe_config_single_port(ac_model->gpio_base_va, 
        ac_model->pins.inputs.port13, 0x01);

    ac_gpio_debounce_enable(ac_model->gpio_base_va, 
        ac_model->pins.inputs.port13);

    ac_model->debounce_time_ms = 5;
    ac_gpio_set_debounce_time(ac_model->gpio_base_va, ac_model->debounce_time_ms);

    printk(KERN_INFO "[%s]: Setting done\n", AC_CLASS_NAME);

    printk(KERN_INFO "[%s]: GPIO module setting IRQ lines\n", AC_CLASS_NAME);
    
    ac_gpio_disable_irq0_gen_ports(ac_model->gpio_base_va);
    
    //ac_set_irq_at_falling(ac_model->gpio_base_va, ac_model->pins.inputs.port3);
    ac_set_irq_at_rising(ac_model->gpio_base_va, ac_model->pins.inputs.port10);
    ac_set_irq_at_rising(ac_model->gpio_base_va, ac_model->pins.inputs.port11);
    ac_set_irq_at_rising(ac_model->gpio_base_va, ac_model->pins.inputs.port12);
    ac_set_irq_at_rising(ac_model->gpio_base_va, ac_model->pins.inputs.port13);

    ///! Check function ac_gpio_enable_irq0_gen_single_port. May crash system
    //ac_gpio_enable_irq0_gen_single_port(ac_model->gpio_base_va, ac_model->pins.inputs.port3);
    ac_gpio_enable_irq0_gen_single_port(ac_model->gpio_base_va, ac_model->pins.inputs.port10);
    ac_gpio_enable_irq0_gen_single_port(ac_model->gpio_base_va, ac_model->pins.inputs.port11);
    ac_gpio_enable_irq0_gen_single_port(ac_model->gpio_base_va, ac_model->pins.inputs.port12);
    ac_gpio_enable_irq0_gen_single_port(ac_model->gpio_base_va, ac_model->pins.inputs.port13);

    printk(KERN_INFO "[%s]: GPIO module IRQ setting done\n", AC_CLASS_NAME);

    ///! All outputs turned off (some may toggle since they're active low)
    ac_gpio_port_clear_ports(ac_model->gpio_base_va, 0xFFFFFFFF);

    ///! Active high
    ac_gpio_port_clear_single_port(ac_model->gpio_base_va, ac_model->beep_and_leds.outputs.port14);
    ac_gpio_port_clear_single_port(ac_model->gpio_base_va, ac_model->beep_and_leds.outputs.port15);
    ac_gpio_port_clear_single_port(ac_model->gpio_base_va, ac_model->beep_and_leds.outputs.port16);

    ///! Active high
    ac_gpio_port_clear_single_port(ac_model->gpio_base_va, ac_model->pins.outputs.port6);
    ac_gpio_port_clear_single_port(ac_model->gpio_base_va, ac_model->pins.outputs.port7);
    ac_gpio_port_clear_single_port(ac_model->gpio_base_va, ac_model->pins.outputs.port8);
    ac_gpio_port_clear_single_port(ac_model->gpio_base_va, ac_model->pins.outputs.port9);
    
    /* Start a new char device */
    dev_t ac_dev_register;  ///! Aux dev_t value. Not to be confused with the device region
    char ac_dev_name[25];   ///! Aux device name during creation

    ///! Dynamic cdev allocation is not used since it's a hassle to use it
    ///! with container_of() for obtaining the ac_device container reference
    ///! We would need a double pointer or something that would trick
    ///! container_of() to think it has a cdev member and not a *cdev or **cdev

    /*ac_model->cdev = cdev_alloc();
    if(ac_model->cdev == NULL){
        printk(KERN_ERR "[%s]: Can't allocate new char device interface", AC_CLASS_NAME);
        return -EIO;
    }

    ac_model->cdev->owner = THIS_MODULE;
    ac_model->cdev->ops = &ac_fops;
    */

    cdev_init(&ac_model->cdev, &ac_fops);
    ac_model->cdev.owner = THIS_MODULE;

    ///! Device private data     
    ac_dev_register = MKDEV(MAJOR(ac_dev_region), MINOR(ac_dev_region));        
    sprintf(ac_dev_name, "%s", AC_BASE_NAME);

    ///! Register parent device as the platform device's struct device dev
    ac_model->ac_devnode = device_create(ac_class, &ac_model->pdev->dev, ac_dev_register, NULL, ac_dev_name);

    if (IS_ERR(ac_model->ac_devnode)) {
        printk(KERN_ERR "[%s]: Could not create new device: Major: %d - Minor: %d. Error: %d\n", AC_CLASS_NAME, MAJOR(ac_dev_region), MINOR(ac_dev_region), err);

        free_irq(ac_model->irq, NULL);
        iounmap(ac_model->gpio_base_va);
        iounmap(ac_model->cm_base_va);
        iounmap(ac_model->cm_per_base_va);
        kfree(ac_model);
        return -EIO;
    }

    err = cdev_add(&ac_model->cdev, ac_dev_register, 1);

    if(err){
        printk(KERN_ERR "[%s]: Could not add device to kernel. Error: %d\n", AC_CLASS_NAME, err);
    
        device_destroy(ac_class, ac_dev_register);

        free_irq(ac_model->irq, NULL);
        iounmap(ac_model->gpio_base_va);
        iounmap(ac_model->cm_base_va);
        iounmap(ac_model->cm_per_base_va);
        kfree(ac_model);
        return err;
    }

    platform_set_drvdata(pdev, ac_model); ///! kind of a container_of but for platform devices
    printk(KERN_INFO "[%s]: Allocated device. Major: %d - Minor: %d\n", AC_CLASS_NAME, MAJOR(ac_dev_region), MINOR(ac_dev_region));

    ///! Keyboard sweep timer
    ac_model->keyboard_sweep_ms = 80;
    timer_setup(&ac_model->key_sweep_timer, ac_keyboard_sweep_cb, 0);
    ac_model->key_sweep_timer.expires = get_jiffies_64() + msecs_to_jiffies(ac_model->keyboard_sweep_ms);
    add_timer(&ac_model->key_sweep_timer);

    return 0;
}

static int ac_platform_remove(struct platform_device *pdev)
{
    dev_t ac_dev_register = MKDEV(MAJOR(ac_dev_region), MINOR(ac_dev_region));
    struct ac_device *ac_model = platform_get_drvdata(pdev);

    if(ac_model == NULL){
        printk(KERN_ERR "[%s]: Failed to recover device data structure. Severe failure, ending unclean\n", AC_CLASS_NAME);
        return -1;
    }

    printk(KERN_INFO "[%s]: Device %s\n", AC_CLASS_NAME, pdev->name);
    printk(KERN_INFO "[%s]: Turning off outputs\n", AC_CLASS_NAME);

    ///! Active high
    ac_gpio_port_clear_single_port(ac_model->gpio_base_va, ac_model->pins.outputs.port6);
    ac_gpio_port_clear_single_port(ac_model->gpio_base_va, ac_model->pins.outputs.port7);
    ac_gpio_port_clear_single_port(ac_model->gpio_base_va, ac_model->pins.outputs.port8);
    ac_gpio_port_clear_single_port(ac_model->gpio_base_va, ac_model->pins.outputs.port9);

    ///! Active high
    ac_gpio_port_clear_single_port(ac_model->gpio_base_va, ac_model->beep_and_leds.outputs.port14);
    ac_gpio_port_clear_single_port(ac_model->gpio_base_va, ac_model->beep_and_leds.outputs.port15);
    ac_gpio_port_clear_single_port(ac_model->gpio_base_va, ac_model->beep_and_leds.outputs.port16);

    printk(KERN_INFO "[%s]: Removing char device interface\n", AC_CLASS_NAME);

    cdev_del(&ac_model->cdev);
    device_destroy(ac_class, ac_dev_register);

    printk(KERN_INFO "[%s]: Removing platform device interface\n", AC_CLASS_NAME);

    del_timer_sync(&ac_model->key_timeout);
    del_timer_sync(&ac_model->key_sweep_timer);
    del_timer_sync(&ac_model->led_timer);
    del_timer_sync(&ac_model->beep_timer);

    free_irq(ac_model->irq, ac_model);  ///! void* must be exactly the same variable addr as passed thru request_irq
    iounmap(ac_model->gpio_base_va);
    iounmap(ac_model->cm_base_va);
    iounmap(ac_model->cm_per_base_va);
    kfree(ac_model);

    printk(KERN_INFO "[%s]: Removed device\n", AC_CLASS_NAME);

	return 0;
}

static struct platform_driver ac_platform_driver= {
	.driver		= {
		.name	= AC_PLATFORM_NAME,
		.owner	= THIS_MODULE,
        .of_match_table = of_match_ptr(ac_dt_compatible_ids),     // Binding to of_device_id table -> device tree. See https://stackoverflow.com/questions/65351872/what-is-the-use-of-of-match-ptr-in-device-drivers
	},
	.probe		= ac_platform_probe,
	.remove		= ac_platform_remove,
};

/* Init and Exit methods */

static int __init access_control_init(void){
	printk(KERN_INFO "[%s]: Init module: %s \n", AC_CLASS_NAME, startup_msg);

    int err;

    ///! New devices allocation. Can be found at /proc/iomem (cat /proc/iomem - use sudo)
    err = alloc_chrdev_region(&ac_dev_region, 0, AC_MAX_DEVICES, AC_BASE_NAME);

    if (err < 0) {
        printk(KERN_ERR "[%s]: Failed to allocate a device number for %s\n", AC_CLASS_NAME, AC_BASE_NAME);
        return err;
    }

    printk(KERN_INFO "[%s]: Allocated device region: Major: %d - Minor: %d\n", AC_CLASS_NAME, MAJOR(ac_dev_region), MINOR(ac_dev_region));

    ///! Access control device class. Link to a uevent
    ///! Found at /sys/class
    ac_class = class_create(THIS_MODULE, AC_CLASS_NAME);
    if (IS_ERR(ac_class)) {
        printk(KERN_ERR "[%s]: Could not create new device class %s\n", AC_CLASS_NAME, AC_CLASS_NAME);
		unregister_chrdev_region(ac_dev_region, AC_MAX_DEVICES);
		return PTR_ERR(ac_class);
	}
    ac_class->dev_uevent = acdev_uevent;

    err = platform_driver_register(&ac_platform_driver);
    if(err < 0){
        printk(KERN_ERR "[%s]: Could not register platform device %s. Error: %d\n", AC_CLASS_NAME, ac_platform_driver.driver.name, err);
    }
    printk(KERN_INFO "[%s]: Registered platform device %s\n", AC_CLASS_NAME, ac_platform_driver.driver.name);

	return 0;
}

/** @brief The LKM cleanup function
 *  Similar to the initialization function, it is static. The __exit macro notifies that if this
 *  code is used for a built-in driver (not a LKM) that this function is not required.
 */
static void __exit access_control_exit(void){
	printk(KERN_INFO "[%s]: Exit module: %s \n", AC_CLASS_NAME, startup_msg);

    platform_driver_unregister(&ac_platform_driver);

    class_destroy(ac_class);
    unregister_chrdev_region(ac_dev_region, AC_MAX_DEVICES);
    
}

/** @brief A module must use the module_init() module_exit() macros from linux/init.h, which
 *  identify the initialization function at insertion time and the cleanup function (as
 *  listed above)
 */
module_init(access_control_init);
module_exit(access_control_exit);