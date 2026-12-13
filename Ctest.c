
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/gpio.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>

#define DEVICE_NAME "sevenseg"

/* BCM GPIO numbers */
#define SEG_A 18 //12
#define SEG_B 17 //11
#define SEG_C 27 //13
#define SEG_D 22 //15
#define SEG_E 23 //16
#define SEG_F 24 //18
#define SEG_G 25 //22

/* Segment order: A, B, C, D, E, F, G */
static int seg_gpio[7] = {
    SEG_A, SEG_B, SEG_C,
    SEG_D, SEG_E, SEG_F, SEG_G
};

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
static void display_digit(int number)
{
    int i;

    for (i = 0; i < 7; i++) {
        gpio_set_value(seg_gpio[i],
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
    char input;

    if (count < 1)
        return -EINVAL;

    if (copy_from_user(&input, buffer, 1))
        return -EFAULT;

    if (input < '0' || input > '9')
        return -EINVAL;

    display_digit(input - '0');

    pr_info("Seven segment: Display %c\n", input);

    return count;
}

/* File operations */
static const struct file_operations sevenseg_fops = {
    .owner = THIS_MODULE,
    .write = sevenseg_write,
};

/* Misc device */
static struct miscdevice sevenseg_device = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = DEVICE_NAME,
    .fops = &sevenseg_fops,
};

/* Driver initialization */
static int __init sevenseg_init(void)
{
    int i;
    int ret;

    pr_info("Seven segment driver loading\n");

    for (i = 0; i < 7; i++) {

        ret = gpio_request(seg_gpio[i], DEVICE_NAME);

        if (ret) {
            pr_err("Failed to request GPIO %d\n",
                   seg_gpio[i]);
            goto request_error;
        }

        ret = gpio_direction_output(seg_gpio[i], 0);

        if (ret) {
            pr_err("Failed to set GPIO %d output\n",
                   seg_gpio[i]);

            gpio_free(seg_gpio[i]);
            goto request_error;
        }
    }

    ret = misc_register(&sevenseg_device);

    if (ret) {
        pr_err("Failed to register misc device\n");
        goto request_error;
    }

    pr_info("/dev/sevenseg registered\n");

    return 0;

request_error:

    while (--i >= 0) {
        gpio_set_value(seg_gpio[i], 0);
        gpio_free(seg_gpio[i]);
    }

    return ret;
}

/* Driver exit */
static void __exit sevenseg_exit(void)
{
    int i;

    misc_deregister(&sevenseg_device);

    for (i = 0; i < 7; i++) {
        gpio_set_value(seg_gpio[i], 0);
        gpio_free(seg_gpio[i]);
    }

    pr_info("Seven segment driver unloaded\n");
}

module_init(sevenseg_init);
module_exit(sevenseg_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Student");
MODULE_DESCRIPTION("Seven Segment Display Driver 0-9");
