#include <linux/atomic.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/init.h>

#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/uaccess.h>
#include <linux/version.h>

#include <linux/ioctl.h>

#include <linux/io.h>
#include <linux/of.h>

#define SSEG_MAGIC 0xBC
#define SSEG_SET_ALL _IO(SSEG_MAGIC, 0)
#define SSEG_CLEAR_ALL _IO(SSEG_MAGIC, 1)

#define DEVICE_NAME "7-segment"
#define DS_PIN 17
#define SH_PIN 27
#define ST_PIN 18
#define SSEG_COUNT 3

//#define GPIO_BASE_ADDR  0x3F200000 /* For RPI 3B+ */
#define GPIO_BASE_ADDR  0xFE200000 /* For RPI 4B */

/* Covers GPIO pin 17,18,27 */
static volatile uint32_t *gpfsel1;
static volatile uint32_t *gpfsel2;
static volatile uint32_t *gpset0;
static volatile uint32_t *gpclr0;

static int major;
static struct class *cls;
static DEFINE_MUTEX(sseg_lock);
static atomic_t already_open = ATOMIC_INIT(0);

static void sseg_shift_byte(uint8_t value)
{
    int bit;

    for (bit = 7; bit >= 0; bit--) {
        if (value & BIT(bit))
            *gpset0 = 1 << DS_PIN; // set DS to HIGH
        else
            *gpclr0 = 1 << DS_PIN; // set DS to LOW
        udelay(1);
        *gpset0 = 1 << SH_PIN; // set SH_CP to HIGH
        udelay(1);
        *gpclr0 = 1 << SH_PIN; // set SH_CP to LOW
    }
}

static void sseg_display(uint8_t pattern)
{
    int display;

    mutex_lock(&sseg_lock);
    for (display = 0; display < SSEG_COUNT; display++)
        sseg_shift_byte(pattern);
    *gpset0 = 1 << ST_PIN; // set ST_CP to HIGH
    udelay(1);
    *gpclr0 = 1 << ST_PIN; // set ST_CP to LOW
    mutex_unlock(&sseg_lock);
}

static ssize_t sseg_write(struct file *file, const char __user *buff,
                          size_t len, loff_t *off)
{
    uint8_t floor;

    if (len != 1)
        return -EINVAL;
    if (copy_from_user(&floor, buff, 1))
        return -EFAULT;
    if (floor != 1 && floor != 2)
        return -EINVAL;
    sseg_display(floor == 1 ? 0x06 : 0x5B);
    return 1;
}

static long sseg_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    switch (cmd) {
    case SSEG_SET_ALL:
        sseg_display(0xFF);
        return 0;
    case SSEG_CLEAR_ALL:
        sseg_display(0x00);
        return 0;
    default:
        return -ENOTTY;
    }
}

static int sseg_open(struct inode *inode, struct file *file)
{
    return atomic_cmpxchg(&already_open, 0, 1) ? -EBUSY : 0;
}

static int sseg_release(struct inode *inode, struct file *file)
{
    sseg_display(0x00);
    atomic_set(&already_open, 0);
    return 0;
}

static const struct file_operations sseg_fops = {
    .owner = THIS_MODULE,
    .open = sseg_open,
    .release = sseg_release,
    .write = sseg_write,
    .unlocked_ioctl = sseg_ioctl,
};

static void sseg_gpio_unmap(void)
{
    // clear io mappings
    iounmap(gpfsel1);
    iounmap(gpfsel2);
    iounmap(gpset0);
    iounmap(gpclr0);
}

static int sseg_gpio_setup(void)
{
    /* GPIO_BASE_ADDR is the Pi 4B (BCM2711) address */
    if (!of_machine_is_compatible("brcm,bcm2711"))
        return -ENODEV;

    /* gpio code */
    gpfsel1 = (uint32_t*)ioremap(GPIO_BASE_ADDR | 0x04 , 4);
    gpfsel2 = (uint32_t*)ioremap(GPIO_BASE_ADDR | 0x08 , 4);
    gpset0 = (uint32_t*)ioremap(GPIO_BASE_ADDR | 0x1C , 4);
    gpclr0 = (uint32_t*)ioremap(GPIO_BASE_ADDR | 0x28 , 4);
    if (!gpfsel1 || !gpfsel2 || !gpset0 || !gpclr0) {
        sseg_gpio_unmap();
        return -ENOMEM;
    }

    /* FSEL17,18,27 must still be INPUT (000), or another driver is using them */
    if ((*gpfsel1 & ((0x7 << 21) | (0x7 << 24))) || (*gpfsel2 & (0x7 << 21))) {
        pr_err("7-segment: GPIO17, 18 or 27 is already in use\n");
        sseg_gpio_unmap();
        return -EBUSY;
    }

    /* reset output status */
    *gpclr0 = (1 << 17) | (1 << 18) | (1 << 27);

    /* FSEL17,18,27 set to OUTPUT */
    *gpfsel1 = (*gpfsel1 & ~(0x7 << 21)) | (1 << 21);
    *gpfsel1 = (*gpfsel1 & ~(0x7 << 24)) | (1 << 24);
    *gpfsel2 = (*gpfsel2 & ~(0x7 << 21)) | (1 << 21);

    return 0;
}

static void sseg_gpio_release(void)
{
    *gpclr0 = (1 << 17) | (1 << 18) | (1 << 27);

    /* FSEL17,18,27 set back to INPUT */
    *gpfsel1 = *gpfsel1 & ~((0x7 << 21) | (0x7 << 24));
    *gpfsel2 = *gpfsel2 & ~(0x7 << 21);

    sseg_gpio_unmap();
}

static int __init sseg_init(void)
{
    struct device *dev;
    int ret;

    ret = sseg_gpio_setup();
    if (ret)
        return ret;
    sseg_display(0x06);

    major = register_chrdev(0, DEVICE_NAME, &sseg_fops);
    if (major < 0) {
        ret = major;
        goto err_blank;
    }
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
    pr_info("7-segment ready: three displays on /dev/%s\n", DEVICE_NAME);
    return 0;

err_class:
    class_destroy(cls);
err_chrdev:
    unregister_chrdev(major, DEVICE_NAME);
err_blank:
    sseg_display(0x00);
    sseg_gpio_release();
    return ret;
}

static void __exit sseg_exit(void)
{
    device_destroy(cls, MKDEV(major, 0));
    class_destroy(cls);
    unregister_chrdev(major, DEVICE_NAME);
    sseg_display(0x00);
    sseg_gpio_release();
}

module_init(sseg_init);
module_exit(sseg_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Three chained 74HC595 elevator floor displays");
