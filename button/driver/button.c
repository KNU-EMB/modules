#include <linux/cdev.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/printk.h>
#include <linux/types.h>
#include <linux/uaccess.h>
#include <linux/fs.h>

#include <linux/jiffies.h>
#include <linux/workqueue.h>
#include <linux/version.h>
#include <linux/atomic.h>
#include <linux/poll.h>
#include <linux/wait.h>
#include <linux/kfifo.h>
#include <linux/spinlock.h>

#include <linux/io.h>
#include <linux/of.h>

#define DEVICE_NAME "button"

#define BUTTON_IN_FLOOR_1 1
#define BUTTON_IN_FLOOR_2 2
#define BUTTON_IN_OPEN 3
#define BUTTON_IN_CLOSE 4
#define BUTTON_OUT1_UP 5
#define BUTTON_OUT2_DOWN 6

//#define GPIO_BASE_ADDR  0x3F200000 /* For RPI 3B+ */
#define GPIO_BASE_ADDR  0xFE200000 /* For RPI 4B */

/* Covers GPIO pin 5,6,12,13,16,26 */
static volatile uint32_t *gpfsel0;
static volatile uint32_t *gpfsel1;
static volatile uint32_t *gpfsel2;
static volatile uint32_t *gplev0;
static volatile uint32_t *gppupdn0;   /* GPIO_PUP_PDN_CNTRL_REG0: GPIO 0~15 */
static volatile uint32_t *gppupdn1;   /* GPIO_PUP_PDN_CNTRL_REG1: GPIO 16~31 */

/* GPFSEL: 3 bits per pin, 000 = INPUT */
#define FSEL0_MASK ((0x7 << 15) | (0x7 << 18))             /* GPIO5, 6 */
#define FSEL1_MASK ((0x7 << 6) | (0x7 << 9) | (0x7 << 18)) /* GPIO12, 13, 16 */
#define FSEL2_MASK (0x7 << 18)                             /* GPIO26 */

/* GPIO_PUP_PDN_CNTRL_REG: 2 bits per pin, 01 = pull-up */
#define PUPDN0_MASK ((0x3 << 10) | (0x3 << 12) | (0x3 << 24) | (0x3 << 26)) /* GPIO5, 6, 12, 13 */
#define PUPDN0_UP   ((0x1 << 10) | (0x1 << 12) | (0x1 << 24) | (0x1 << 26))
#define PUPDN1_MASK ((0x3 << 0) | (0x3 << 20))                              /* GPIO16, 26 */
#define PUPDN1_UP   ((0x1 << 0) | (0x1 << 20))

static uint32_t saved_pupdn0;
static uint32_t saved_pupdn1;

static int major;
static struct device *dev;
static struct class *cls;

#define SAMPLE_MS 5
#define DEBOUNCE_MS 30

static struct delayed_work sample_work;

static bool test_mode;
module_param(test_mode, bool, 0444);
MODULE_PARM_DESC(test_mode, "Enable virtual button input without GPIO access");

static atomic_t already_open = ATOMIC_INIT(0);
static DECLARE_WAIT_QUEUE_HEAD(button_wait);
static DEFINE_KFIFO(button_fifo, unsigned char, 32);
static DEFINE_SPINLOCK(button_lock);

static __poll_t button_poll(struct file *, poll_table *);
static int button_open(struct inode *, struct file *);
static int button_release(struct inode *, struct file *);
static ssize_t button_read(struct file *, char __user *, size_t, loff_t *);
static ssize_t button_write(struct file *, const char __user *, size_t, loff_t *);

static struct file_operations button_fops = {
    .owner = THIS_MODULE,
    .open = button_open,
    .release = button_release,
    .read = button_read,
    .poll = button_poll,
    .write = button_write,
};

static int button_open(struct inode *inode, struct file *file) {
    if (atomic_cmpxchg(&already_open, 0, 1))
        return -EBUSY;
    return 0;
}

static int button_release(struct inode *inode, struct file *file) {
    atomic_set(&already_open, 0);
    return 0;
}

static bool button_ready(void)
{
    unsigned long flags;
    bool ready;

    spin_lock_irqsave(&button_lock, flags);
    ready = !kfifo_is_empty(&button_fifo);
    spin_unlock_irqrestore(&button_lock, flags);
    return ready;
}

static __poll_t button_poll(struct file *file, poll_table *wait)
{
    poll_wait(file, &button_wait, wait);
    return button_ready() ? EPOLLIN | EPOLLRDNORM : 0;
}

static ssize_t button_read(struct file *filep, char __user *buff, size_t len, loff_t *off)
{
    unsigned char event;
    int ret;

    if (!len)
        return 0;
    for (;;) {
        if (kfifo_out_spinlocked(&button_fifo, &event, 1, &button_lock))
            break;
        if (filep->f_flags & O_NONBLOCK)
            return -EAGAIN;
        ret = wait_event_interruptible(button_wait, button_ready());
        if (ret)
            return ret;
    }
    if (copy_to_user(buff, &event, 1))
        return -EFAULT;
    return 1;
}

static int button_event(unsigned char event) {
    if (!kfifo_in_spinlocked(&button_fifo, &event, 1, &button_lock)) {
        pr_warn_ratelimited("Button FIFO is full.\n");
        return -ENOSPC;
    }

    wake_up_interruptible_poll(&button_wait, EPOLLIN | EPOLLRDNORM);
    return 0;
}

static ssize_t button_write(struct file *filep, const char __user *buff, size_t len, loff_t *off) {
    unsigned char event;
    int ret;

    if (!test_mode)
        return -EPERM;

    if (len != 1)
        return -EINVAL;

    if (copy_from_user(&event, buff, 1))
        return -EFAULT;

    if (event < BUTTON_IN_FLOOR_1 || event > BUTTON_OUT2_DOWN)
        return -EINVAL;

    ret = button_event(event);
    if (ret < 0)
        return ret;

    return 1;
}

struct button_state {
    bool sample_high;
    bool stable_high;
    unsigned long changed_at;
};
static const unsigned int button_pins[] = { 5, 6, 12, 16, 13, 26 };
static struct button_state button_states[] = {
    { true, true, 0 }, { true, true, 0 }, { true, true, 0 },
    { true, true, 0 }, { true, true, 0 }, { true, true, 0 },
};

static void button_sample(uint32_t levels, unsigned long now)
{
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(button_pins); i++) {
        struct button_state *state = &button_states[i];
        bool high = !!(levels & BIT(button_pins[i]));

        if (high != state->sample_high) {
            state->sample_high = high;
            state->changed_at = now;
        }
        if (high == state->stable_high ||
            time_before(now, state->changed_at + msecs_to_jiffies(DEBOUNCE_MS)))
            continue;
        state->stable_high = high;
        if (!high)
            button_event(i + 1);
    }
}

static void button_sample_work(struct work_struct *work)
{
    button_sample(*gplev0, jiffies); // read GPIO0~31 levels (GPLEV0)
    schedule_delayed_work(&sample_work, msecs_to_jiffies(SAMPLE_MS));
}

static void button_gpio_unmap(void)
{
    // clear io mappings
    iounmap(gpfsel0);
    iounmap(gpfsel1);
    iounmap(gpfsel2);
    iounmap(gplev0);
    iounmap(gppupdn0);
    iounmap(gppupdn1);
}

static int button_gpio_setup(void)
{
    /* GPIO_BASE_ADDR is the Pi 4B (BCM2711) address */
    if (!of_machine_is_compatible("brcm,bcm2711"))
        return -ENODEV;

    /* gpio code */
    gpfsel0 = (uint32_t*)ioremap(GPIO_BASE_ADDR | 0x00 , 4);
    gpfsel1 = (uint32_t*)ioremap(GPIO_BASE_ADDR | 0x04 , 4);
    gpfsel2 = (uint32_t*)ioremap(GPIO_BASE_ADDR | 0x08 , 4);
    gplev0 = (uint32_t*)ioremap(GPIO_BASE_ADDR | 0x34 , 4);
    gppupdn0 = (uint32_t*)ioremap(GPIO_BASE_ADDR | 0xE4 , 4);
    gppupdn1 = (uint32_t*)ioremap(GPIO_BASE_ADDR | 0xE8 , 4);
    if (!gpfsel0 || !gpfsel1 || !gpfsel2 || !gplev0 || !gppupdn0 || !gppupdn1) {
        button_gpio_unmap();
        return -ENOMEM;
    }

    /* FSEL5,6,12,13,16,26 must still be INPUT (000), or another driver is using them */
    if ((*gpfsel0 & FSEL0_MASK) || (*gpfsel1 & FSEL1_MASK) || (*gpfsel2 & FSEL2_MASK)) {
        pr_err("button: a button GPIO is already in use\n");
        button_gpio_unmap();
        return -EBUSY;
    }

    /* save the old pull setting, then pull-up GPIO5,6,12,13,16,26 */
    saved_pupdn0 = *gppupdn0 & PUPDN0_MASK;
    saved_pupdn1 = *gppupdn1 & PUPDN1_MASK;
    *gppupdn0 = (*gppupdn0 & ~PUPDN0_MASK) | PUPDN0_UP;
    *gppupdn1 = (*gppupdn1 & ~PUPDN1_MASK) | PUPDN1_UP;

    return 0;
}

static void button_gpio_release(void)
{
    /* restore the pull setting from before insmod */
    *gppupdn0 = (*gppupdn0 & ~PUPDN0_MASK) | saved_pupdn0;
    *gppupdn1 = (*gppupdn1 & ~PUPDN1_MASK) | saved_pupdn1;

    button_gpio_unmap();
}

static int __init button_init(void) {
    int ret;

    if (!test_mode) {
        ret = button_gpio_setup();
        if (ret)
            return ret;
    }

    major = register_chrdev(0, DEVICE_NAME, &button_fops);
    if (major < 0) {
        pr_info("Registering button device failed with %d\n", major);
        ret = major;
        goto err_map;
    }

    pr_info("This device was assigned major number %d\n", major);

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
    cls = class_create(DEVICE_NAME);
#else
    cls = class_create(THIS_MODULE, DEVICE_NAME);
#endif
    if (IS_ERR(cls)) {
        ret = PTR_ERR(cls);
        goto err_chrdev;
    }

    dev = device_create(cls, NULL, MKDEV(major, 0), NULL, DEVICE_NAME);
    if (IS_ERR(dev)) {
        ret = PTR_ERR(dev);
        goto err_class;
    }

    pr_info("Device created on /dev/%s\n", DEVICE_NAME);

    if (test_mode) {
        pr_info("Button test mode enabled. GPIO polling skipped.\n");
        return 0;
    }

    INIT_DELAYED_WORK(&sample_work, button_sample_work);
    schedule_delayed_work(&sample_work, msecs_to_jiffies(SAMPLE_MS));

    pr_info("Button polling enabled: sample %d ms, debounce %d ms.\n",
            SAMPLE_MS, DEBOUNCE_MS);
    return 0;

err_class:
    class_destroy(cls);
err_chrdev:
    unregister_chrdev(major, DEVICE_NAME);
err_map:
    if (!test_mode)
        button_gpio_release();
    return ret;
}

static void __exit button_exit(void) {
    if (!test_mode) {
        cancel_delayed_work_sync(&sample_work);
        button_gpio_release();
    }

    device_destroy(cls, MKDEV(major, 0));
    class_destroy(cls);
    unregister_chrdev(major, DEVICE_NAME);
}

module_init(button_init);
module_exit(button_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Elevator push button driver with virtual input test mode");
