// hello.c
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/uaccess.h>
#include <linux/sched.h>
#include <linux/list.h>
#include <linux/slab.h>
#include <linux/mutex.h>

#include <linux/interrupt.h>

static dev_t device;
static struct cdev mycdev;

/* thread-safe list of written messages */
static LIST_HEAD(data_list);
static DEFINE_MUTEX(data_lock);

/* our per-entry structure */
struct data {
    char p[64];
    int wastememory[20000];
    struct list_head list;
    
};


static void ShlabhTaskletHandler(struct tasklet_struct *)
{
    printk(KERN_ALERT "Tasklet executing in pid=%d comm=%s\n",
           current->pid, current->comm);
    printk(KERN_ALERT "Hey ShlabhTaskletHandler executed");
}


// chapter 8 bottom half robert love practical

//Tasklet create
DECLARE_TASKLET(ShlabhTasklet, ShlabhTaskletHandler);



/* ====================== OPEN ======================== */

static int hello_open(struct inode *inode, struct file *filp)
{
    printk(KERN_ALERT "HELLO: open pid=%d comm=%s\n",
           current->pid, current->comm);
        tasklet_schedule(&ShlabhTasklet);
    printk(KERN_ALERT "HELLO: Post Scheduled a Tasklet");
    return 0;
}

/* ====================== WRITE ======================== */

static ssize_t hello_write(struct file *filp,
                           const char __user *buf,
                           size_t len, loff_t *off)
{
    char kbuf[64];
    size_t tocopy = min(len, sizeof(kbuf) - 1);

    if (copy_from_user(kbuf, buf, tocopy))
        return -EFAULT;

    kbuf[tocopy] = '\0';

    printk(KERN_ALERT "HELLO: write \"%s\"\n", kbuf);

    /* allocate new list node */
    struct data *ptemp = kmalloc(sizeof(struct data), GFP_KERNEL);
    if (!ptemp)
        return -ENOMEM;

    /* store string */
    strscpy(ptemp->p, kbuf, sizeof(ptemp->p));

    INIT_LIST_HEAD(&ptemp->list);

    /* add to list safely */
    mutex_lock(&data_lock);
    list_add_tail(&ptemp->list, &data_list);
    mutex_unlock(&data_lock);

    return tocopy;
}

/* ====================== READ ======================== */
/*
 * read returns one list entry at a time.
 * read() is STATEFUL using *off like a simple iterator.
 */

static ssize_t hello_read(struct file *filp,
                          char __user *buf,
                          size_t len, loff_t *off)
{
    struct data *entry;
    size_t copied = 0;
    size_t pos = 0;

    mutex_lock(&data_lock);

    /* iterate through list until we reach *off position */
    list_for_each_entry(entry, &data_list, list) {

        if (pos == *off) {
            /* send this entry->p to user space */

            size_t slen = strnlen(entry->p, sizeof(entry->p));

            if (slen > len)
                slen = len;

            if (copy_to_user(buf, entry->p, slen)) {
                mutex_unlock(&data_lock);
                return -EFAULT;
            }

            copied = slen;

            /* move offset to next entry */
            (*off)++;

            mutex_unlock(&data_lock);
            return copied;
        }

        pos++;
    }

    mutex_unlock(&data_lock);

    /* no more entries */
    return 0;
}

/* ====================== FILE OPS ======================== */

static struct file_operations hello_fops = {
    .owner = THIS_MODULE,
    .open  = hello_open,
    .write = hello_write,
    .read  = hello_read,
};

/* ====================== MODULE INIT ======================== */

static int __init hello_init(void)
{
    int ret;

    ret = alloc_chrdev_region(&device, 0, 1, "SHLABHDEVICE");
    if (ret) {
        printk(KERN_ERR "HELLO: alloc_chrdev_region failed\n");
        return ret;
    }

    printk(KERN_ALERT "HELLO: major=%d minor=%d\n",
           MAJOR(device), MINOR(device));

    cdev_init(&mycdev, &hello_fops);
    mycdev.owner = THIS_MODULE;

    ret = cdev_add(&mycdev, device, 1);
    if (ret) {
        unregister_chrdev_region(device, 1);
        return ret;
    }

    printk(KERN_ALERT "HELLO: module loaded\n");
    return 0;
}

/* ====================== MODULE EXIT ======================== */

static void __exit hello_exit(void)
{
    struct data *node, *tmp;

    /* free entire list safely */
    mutex_lock(&data_lock);
    list_for_each_entry_safe(node, tmp, &data_list, list) {
        list_del(&node->list);
        kfree(node);
    }
    mutex_unlock(&data_lock);

    cdev_del(&mycdev);
    unregister_chrdev_region(device, 1);

    printk(KERN_ALERT "HELLO: module unloaded\n");
}

module_init(hello_init);
module_exit(hello_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Shlabh");
MODULE_DESCRIPTION("Char driver with list, write + read");
