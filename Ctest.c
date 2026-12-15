
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/gpio.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/mutex.h>
#include <linux/uaccess.h>

struct sevenseg_display {
    unsigned int gpio[7];
    struct miscdevice device;
};

static DEFINE_MUTEX(display_lock);

/*
 * Common Cathode:
 * 1 = ON
 * 0 = OFF
 *
 *        A
 *       ---
 *    F |   | B
 *       -G-
 *    E |   | C
 *       ---
 *        D
 */

static const int digit_table[10][7] = {
    {1, 1, 1, 1, 1, 1, 0}, /* 0 */
    {0, 1, 1, 0, 0, 0, 0}, /* 1 */
    {1, 1, 0, 1, 1, 0, 1}, /* 2 */
    {1, 1, 1, 1, 0, 0, 1}, /* 3 */
    {0, 1, 1, 0, 0, 1, 1}, /* 4 */
    {1, 0, 1, 1, 0, 1, 1}, /* 5 */
    {1, 0, 1, 1, 1, 1, 1}, /* 6 */
    {1, 1, 1, 0, 0, 0, 0}, /* 7 */
    {1, 1, 1, 1, 1, 1, 1}, /* 8 */
    {1, 1, 1, 1, 0, 1, 1}  /* 9 */
};

/* Display one digit */
static void display_digit(const struct sevenseg_display *display, int number)
{
    int i;

    for (i = 0; i < ARRAY_SIZE(display->gpio); i++) {
        gpio_set_value(display->gpio[i],
                       digit_table[number][i]);
    }
}

/* Write operation */
static ssize_t sevenseg_write(
    struct file *file,
    const char __user *buffer,
    size_t count,
    loff_t *offset)
{
    struct sevenseg_display *display;
    char input;

    if (count < 1)
        return -EINVAL;

    if (copy_from_user(&input, buffer, 1))
        return -EFAULT;

    if (input < '0' || input > '9')
        return -EINVAL;

    display = container_of(file->private_data, struct sevenseg_display, device);
    mutex_lock(&display_lock);
    display_digit(display, input - '0');
    mutex_unlock(&display_lock);

    return count;
}

/* File operations */
static const struct file_operations sevenseg_fops = {
    .owner = THIS_MODULE,
    .write = sevenseg_write,
};

/* Misc device */
/* BCM GPIO numbers, ordered A, B, C, D, E, F, G. */
static struct sevenseg_display displays[] = {
    {
        .gpio = {18, 17, 27, 22, 23, 24, 25},
        .device = {
            .minor = MISC_DYNAMIC_MINOR,
            .name = "sevenseg",
            .fops = &sevenseg_fops,
            .mode = 0660,
        },
    },
    {
        .gpio = {5, 6, 12, 13, 16, 20, 26},
        .device = {
            .minor = MISC_DYNAMIC_MINOR,
            .name = "sevenseg2",
            .fops = &sevenseg_fops,
            .mode = 0660,
        },
    },
};

static void release_gpios(const struct sevenseg_display *display, int count)
{
    while (count > 0) {
        unsigned int gpio = display->gpio[--count];

        gpio_set_value(gpio, 0);
        gpio_free(gpio);
    }
}

static int __init sevenseg_init(void)
{
    int prepared = 0;
    int registered = 0;
    int i;
    int ret;

    for (; prepared < ARRAY_SIZE(displays); prepared++) {
        struct sevenseg_display *display = &displays[prepared];

        for (i = 0; i < ARRAY_SIZE(display->gpio); i++) {
            ret = gpio_request_one(display->gpio[i], GPIOF_OUT_INIT_LOW, display->device.name);
            if (ret) {
                pr_err("sevenseg: %s could not claim GPIO %u: %d\n",
                       display->device.name, display->gpio[i], ret);
                release_gpios(display, i);
                goto release;
            }
        }
    }
    for (; registered < ARRAY_SIZE(displays); registered++) {
        ret = misc_register(&displays[registered].device);
        if (ret) {
            pr_err("sevenseg: could not register %s: %d\n", displays[registered].device.name, ret);
            goto release;
        }
    }

    return 0;

release:
    while (registered > 0)
        misc_deregister(&displays[--registered].device);
    while (prepared > 0)
        release_gpios(&displays[--prepared], ARRAY_SIZE(displays[0].gpio));
    return ret;
}

static void __exit sevenseg_exit(void)
{
    int i;

    for (i = 0; i < ARRAY_SIZE(displays); i++) {
        misc_deregister(&displays[i].device);
        release_gpios(&displays[i], ARRAY_SIZE(displays[i].gpio));
    }
}

module_init(sevenseg_init);
module_exit(sevenseg_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Student");
MODULE_DESCRIPTION("Two common-cathode seven-segment displays for player HP");
