#include <linux/atomic.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/uaccess.h>

#include <linux/version.h>

#include <linux/io.h>
#include <linux/of.h>

#define DEVICE_NAME "buzzer"
#define BUZZER_PIN 22

//#define GPIO_BASE_ADDR  0x3F200000 /* For RPI 3B+ */
#define GPIO_BASE_ADDR  0xFE200000 /* For RPI 4B */

/* Covers GPIO pin 22 */
static volatile uint32_t *gpfsel2;
static volatile uint32_t *gpset0;
static volatile uint32_t *gpclr0;

static int major;
static struct class *cls;
static struct device *dev;
static atomic_t already_open = ATOMIC_INIT(0);

static int buzzer_open(struct inode *inode,
                       struct file *file)
{
    if (atomic_cmpxchg(&already_open, 0, 1))
        return -EBUSY;

    pr_info("Buzzer Opened\n");
    return 0;
}

static int buzzer_release(struct inode *inode,
                          struct file *file)
{
    *gpclr0 = 1 << BUZZER_PIN; // set GPIO22 to LOW

    atomic_set(&already_open, 0);

    pr_info("Buzzer Closed\n");
    return 0;
}

static ssize_t buzzer_write(struct file *file,
                            const char __user *buff,
                            size_t len, loff_t *off)
{
    uint8_t value;

    if(len != 1)
        return -EINVAL;

    if(copy_from_user(&value, buff, 1))
        return -EFAULT;

    if(value == 1){

        *gpset0 = 1 << BUZZER_PIN; // set GPIO22 to HIGH
    }
    else if(value == 0){

        *gpclr0 = 1 << BUZZER_PIN; // set GPIO22 to LOW
    }
    else{
        return -EINVAL;
    }

    return len;
}

static struct file_operations buzzer_fops = {
    .owner = THIS_MODULE,
    .open = buzzer_open,
    .release = buzzer_release,
    .write = buzzer_write,
};

static void buzzer_gpio_unmap(void)
{
    // clear io mappings
    iounmap(gpfsel2);
    iounmap(gpset0);
    iounmap(gpclr0);
}

static int buzzer_gpio_setup(void)
{
    /* GPIO_BASE_ADDR is the Pi 4B (BCM2711) address */
    if (!of_machine_is_compatible("brcm,bcm2711"))
        return -ENODEV;

    /* gpio code */
    gpfsel2 = (uint32_t*)ioremap(GPIO_BASE_ADDR | 0x08 , 4);
    gpset0 = (uint32_t*)ioremap(GPIO_BASE_ADDR | 0x1C , 4);
    gpclr0 = (uint32_t*)ioremap(GPIO_BASE_ADDR | 0x28 , 4);
    if (!gpfsel2 || !gpset0 || !gpclr0) {
        buzzer_gpio_unmap();
        return -ENOMEM;
    }

    /* FSEL22 must still be INPUT (000), or another driver is using it */
    if (*gpfsel2 & (0x7 << 6)) {
        pr_err("buzzer: GPIO22 is already in use\n");
        buzzer_gpio_unmap();
        return -EBUSY;
    }

    /* reset output status */
    *gpclr0 = 1 << BUZZER_PIN;

    /* FSEL22 set to OUTPUT */
    *gpfsel2 = (*gpfsel2 & ~(0x7 << 6)) | (1 << 6);

    return 0;
}

static void buzzer_gpio_release(void)
{
    *gpclr0 = 1 << BUZZER_PIN;

    /* FSEL22 set back to INPUT */
    *gpfsel2 = *gpfsel2 & ~(0x7 << 6);

    buzzer_gpio_unmap();
}

static int __init buzzer_init(void)
{
    int ret;

    ret = buzzer_gpio_setup();
    if (ret)
        return ret;

    major = register_chrdev(0, DEVICE_NAME,
                            &buzzer_fops);

    if(major < 0){
        ret = major;
        goto err_map;
    }

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
    cls = class_create(DEVICE_NAME);
#else
    cls = class_create(THIS_MODULE, DEVICE_NAME);
#endif

    if(IS_ERR(cls)){
        ret = PTR_ERR(cls);
        goto err_chrdev;
    }

    dev = device_create(cls, NULL,
                        MKDEV(major, 0),
                        NULL, DEVICE_NAME);

    if(IS_ERR(dev)){
        ret = PTR_ERR(dev);
        goto err_class;
    }

    pr_info("Buzzer Driver Initialized\n");

    return 0;

err_class:
    class_destroy(cls);

err_chrdev:
    unregister_chrdev(major, DEVICE_NAME);

err_map:
    buzzer_gpio_release();

    return ret;
}

static void __exit buzzer_exit(void)
{
    *gpclr0 = 1 << BUZZER_PIN; // set GPIO22 to LOW

    device_destroy(cls, MKDEV(major, 0));
    class_destroy(cls);
    unregister_chrdev(major, DEVICE_NAME);

    buzzer_gpio_release();

    pr_info("Buzzer Driver Removed\n");
}

module_init(buzzer_init);
module_exit(buzzer_exit);

MODULE_LICENSE("GPL");

MODULE_DESCRIPTION("GPIO22 active buzzer for the two-floor elevator");
