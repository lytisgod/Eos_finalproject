#include <linux/fs.h>
#include <linux/gpio.h>
#include <linux/init.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/uaccess.h>
#include <linux/workqueue.h>

#define BEEP_MS 120

struct player_buzzer {
    unsigned int gpio;
    struct miscdevice device;
    struct mutex lock;
    struct delayed_work turn_off;
};

static void buzzer_turn_off(struct work_struct *work)
{
    struct player_buzzer *buzzer = container_of(to_delayed_work(work),
                                               struct player_buzzer, turn_off);

    gpio_set_value(buzzer->gpio, 0);
}

static ssize_t buzzer_write(struct file *file, const char __user *buffer,
                            size_t count, loff_t *offset)
{
    struct player_buzzer *buzzer;
    char input;

    if (count < 1)
        return -EINVAL;
    if (copy_from_user(&input, buffer, 1))
        return -EFAULT;
    if (input != '0' && input != '1' && input != 'b')
        return -EINVAL;

    buzzer = container_of(file->private_data, struct player_buzzer, device);
    mutex_lock(&buzzer->lock);
    cancel_delayed_work_sync(&buzzer->turn_off);
    gpio_set_value(buzzer->gpio, input != '0');
    if (input == 'b')
        schedule_delayed_work(&buzzer->turn_off, msecs_to_jiffies(BEEP_MS));
    mutex_unlock(&buzzer->lock);
    return count;
}

static const struct file_operations buzzer_fops = {
    .owner = THIS_MODULE,
    .write = buzzer_write,
};

static struct player_buzzer buzzers[] = {
    {
        .gpio = 19,
        .device = {
            .minor = MISC_DYNAMIC_MINOR,
            .name = "buzzer",
            .fops = &buzzer_fops,
            .mode = 0660,
        },
    },
    {
        .gpio = 21,
        .device = {
            .minor = MISC_DYNAMIC_MINOR,
            .name = "buzzer2",
            .fops = &buzzer_fops,
            .mode = 0660,
        },
    },
};

static void release_buzzer(struct player_buzzer *buzzer)
{
    misc_deregister(&buzzer->device);
    cancel_delayed_work_sync(&buzzer->turn_off);
    gpio_set_value(buzzer->gpio, 0);
    gpio_free(buzzer->gpio);
}

static int __init buzzer_init(void)
{
    int i;
    int ret;

    for (i = 0; i < ARRAY_SIZE(buzzers); i++) {
        struct player_buzzer *buzzer = &buzzers[i];

        mutex_init(&buzzer->lock);
        INIT_DELAYED_WORK(&buzzer->turn_off, buzzer_turn_off);
        ret = gpio_request_one(buzzer->gpio, GPIOF_OUT_INIT_LOW,
                               buzzer->device.name);
        if (ret) {
            pr_err("buzzer: could not claim GPIO %u: %d\n", buzzer->gpio, ret);
            goto release;
        }
        ret = misc_register(&buzzer->device);
        if (ret) {
            pr_err("buzzer: could not register %s: %d\n", buzzer->device.name, ret);
            gpio_free(buzzer->gpio);
            goto release;
        }
    }

    return 0;

release:
    while (i > 0)
        release_buzzer(&buzzers[--i]);
    return ret;
}

static void __exit buzzer_exit(void)
{
    int i;

    for (i = 0; i < ARRAY_SIZE(buzzers); i++)
        release_buzzer(&buzzers[i]);
}

module_init(buzzer_init);
module_exit(buzzer_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Student");
MODULE_DESCRIPTION("Two active-high GPIO buzzers for quiz feedback");
