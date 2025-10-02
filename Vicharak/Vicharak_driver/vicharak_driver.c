// vicharak.c
// Dynamic circular queue with blocking PUSH and GET_STATUS ioctl.

#include <linux/module.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/mutex.h>
#include <linux/types.h>
#include <linux/ioctl.h>

#define DRIVER_NAME "vicharak"
#define DEVICE_NAME "vicharak"

#define SET_SIZE_OF_QUEUE _IOW('a', 'a', int *)
#define PUSH_DATA         _IOW('a', 'b', struct user_data *)
#define POP_DATA          _IOR('a', 'c', struct user_data * )
#define GET_STATUS        _IOR('a', 'd', struct status *)

/* User-space structures */
struct user_data {
    int length;
    char *data; /* userspace pointer */
};

struct status {
    int buf_size;
    int used;
    int free_space;
};

struct vq_dev {
    dev_t devt;
    struct cdev cdev;
    struct class *cls;
    struct device *dev;

    /* circular buffer */
    char *buf;
    size_t buf_size; // total bytes
    size_t head; // write index
    size_t tail; // read index
    size_t used; // bytes used

    wait_queue_head_t readq;  /* for readers waiting for data */
    wait_queue_head_t writeq; /* for writers waiting for space */
    struct mutex lock;        /* protects buffer fields */
};

static struct vq_dev *gdev;

/* helpers */
static inline size_t free_space(struct vq_dev *d) { return d->buf_size - d->used; }

static void circ_write_bytes(struct vq_dev *d, const char *src, size_t len)
{
    size_t first = min(len, d->buf_size - d->head);
    memcpy(d->buf + d->head, src, first);
    if (len > first)
        memcpy(d->buf, src + first, len - first);
    d->head = (d->head + len) % d->buf_size;
    d->used += len;
}

static void circ_read_bytes(struct vq_dev *d, char *dst, size_t len)
{
    size_t first = min(len, d->buf_size - d->tail);
    memcpy(dst, d->buf + d->tail, first);
    if (len > first)
        memcpy(dst + first, d->buf, len - first);
    d->tail = (d->tail + len) % d->buf_size;
    d->used -= len;
}

static int vq_push_msg_locked(struct vq_dev *d, const char *data, u32 len)
{
    u32 plen = len;
    size_t total = sizeof(plen) + len;
    if (free_space(d) < total)
        return -ENOSPC;
    circ_write_bytes(d, (char *)&plen, sizeof(plen));
    circ_write_bytes(d, data, len);
    return 0;
}

static int vq_peek_msg_len_locked(struct vq_dev *d, u32 *out_len)
{
    if (d->used < sizeof(u32))
        return -ENODATA;
    u32 len;
    if (d->tail + sizeof(u32) <= d->buf_size) {
        memcpy(&len, d->buf + d->tail, sizeof(u32));
    } else {
        char tmp[4];
        size_t first = d->buf_size - d->tail;
        memcpy(tmp, d->buf + d->tail, first);
        memcpy(tmp + first, d->buf, sizeof(u32) - first);
        memcpy(&len, tmp, sizeof(u32));
    }
    *out_len = len;
    if (d->used < sizeof(u32) + len)
        return -ENODATA;
    return 0;
}

/* Pop and copy: expects lock held by caller */
static int vq_pop_msg_copy_locked(struct vq_dev *d, char __user *user_buf, u32 user_len, u32 *out_msg_len)
{
    u32 msg_len;
    int r = vq_peek_msg_len_locked(d, &msg_len);
    if (r) return r;

    /* remove length prefix */
    circ_read_bytes(d, (char *)&msg_len, sizeof(msg_len));

    /* allocate tmp and remove message */
    char *tmp = kmalloc(msg_len, GFP_KERNEL);
    if (!tmp) return -ENOMEM;
    circ_read_bytes(d, tmp, msg_len);

    /* copy minimal bytes to user */
    if (user_len < msg_len) {
        if (copy_to_user(user_buf, tmp, user_len)) {
            kfree(tmp);
            return -EFAULT;
        }
    } else {
        if (copy_to_user(user_buf, tmp, msg_len)) {
            kfree(tmp);
            return -EFAULT;
        }
    }
    kfree(tmp);
    *out_msg_len = msg_len;
    return 0;
}

/* IOCTL */
static long vq_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
    struct vq_dev *d = gdev;
    int ret = 0;

    if (!d) return -ENODEV;

    switch (cmd) {
    case SET_SIZE_OF_QUEUE:
    {
        int user_size;
        if (copy_from_user(&user_size, (int __user *)arg, sizeof(int)))
            return -EFAULT;
        if (user_size <= 0)
            return -EINVAL;

        mutex_lock(&d->lock);
        if (d->buf) {
            kfree(d->buf);
            d->buf = NULL;
            d->buf_size = 0;
            d->head = d->tail = d->used = 0;
        }
        d->buf = kzalloc(user_size, GFP_KERNEL);
        if (!d->buf) {
            mutex_unlock(&d->lock);
            return -ENOMEM;
        }
        d->buf_size = user_size;
        d->head = d->tail = d->used = 0;
        mutex_unlock(&d->lock);
        break;
    }

    case PUSH_DATA:
    {
        struct user_data u;
        if (copy_from_user(&u, (struct user_data __user *)arg, sizeof(u)))
            return -EFAULT;
        if (u.length <= 0 || !u.data) return -EINVAL;
        if (!d->buf || d->buf_size == 0) return -EINVAL;

        /* copy from user into kernel tmp buffer */
        char *kbuf = kmalloc(u.length, GFP_KERNEL);
        if (!kbuf) return -ENOMEM;
        if (copy_from_user(kbuf, u.data, u.length)) {
            kfree(kbuf);
            return -EFAULT;
        }

        /* Blocking behavior: wait until enough free space exists, unless O_NONBLOCK set */
        if (filp->f_flags & O_NONBLOCK) {
            mutex_lock(&d->lock);
            if (free_space(d) < (sizeof(u32) + u.length)) {
                mutex_unlock(&d->lock);
                kfree(kbuf);
                return -EAGAIN;
            }
            ret = vq_push_msg_locked(d, kbuf, (u32)u.length);
            mutex_unlock(&d->lock);
        } else {
            /* interruptible wait for space */
            ret = wait_event_interruptible(d->writeq,
                ({ int __cond; mutex_lock(&d->lock); __cond = (free_space(d) >= (sizeof(u32) + u.length)); mutex_unlock(&d->lock); __cond; }));
            if (ret) { kfree(kbuf); return -ERESTARTSYS; }

            mutex_lock(&d->lock);
            if (free_space(d) < (sizeof(u32) + u.length)) {
                /* unlikely if wait condition okay, but check */
                ret = -ENOSPC;
            } else {
                ret = vq_push_msg_locked(d, kbuf, (u32)u.length);
            }
            mutex_unlock(&d->lock);
        }
        kfree(kbuf);
        if (ret == 0)
            wake_up_interruptible(&d->readq); /* wake readers */
        break;
    }

    case POP_DATA:
    {
        struct user_data u;
        struct user_data uret;
        if (copy_from_user(&u, (struct user_data __user *)arg, sizeof(u)))
            return -EFAULT;
        if (u.length <= 0 || !u.data) return -EINVAL;
        if (!d->buf || d->buf_size == 0) return -EINVAL;

        /* Wait until at least one complete message is available */
        ret = wait_event_interruptible(d->readq,
                ({ int _cond; mutex_lock(&d->lock); _cond = (d->used >= sizeof(u32) && ({ u32 ml; vq_peek_msg_len_locked(d, &ml) == 0; })); mutex_unlock(&d->lock); _cond; }));
        if (ret) return -ERESTARTSYS;

        mutex_lock(&d->lock);
        u32 actual_len = 0;
        ret = vq_pop_msg_copy_locked(d, u.data, (u32)u.length, &actual_len);
        mutex_unlock(&d->lock);
        if (ret) return ret;

        /* write back actual length to user-provided struct */
        uret.length = (int)actual_len;
        uret.data = u.data;
        if (copy_to_user((struct user_data __user *)arg, &uret, sizeof(uret)))
            return -EFAULT;

        /* waking writers that might be waiting for space */
        wake_up_interruptible(&d->writeq);
        break;
    }

    case GET_STATUS:
    {
        struct status s;
        mutex_lock(&d->lock);
        s.buf_size = (int)d->buf_size;
        s.used = (int)d->used;
        s.free_space = (int)free_space(d);
        mutex_unlock(&d->lock);
        if (copy_to_user((struct status __user *)arg, &s, sizeof(s)))
            return -EFAULT;
        break;
    }

    default:
        return -ENOTTY;
    }

    return ret;
}

static int vq_open(struct inode *inode, struct file *filp)
{
    filp->private_data = gdev;
    return 0;
}

static int vq_release(struct inode *inode, struct file *filp)
{
    filp->private_data = NULL;
    return 0;
}

static const struct file_operations vq_fops = {
    .owner = THIS_MODULE,
    .open = vq_open,
    .unlocked_ioctl = vq_ioctl,
    .release = vq_release,
#ifdef CONFIG_COMPAT
    .compat_ioctl = vq_ioctl,
#endif
};

static int __init vq_init(void)
{
    int rc;
    gdev = kzalloc(sizeof(*gdev), GFP_KERNEL);
    if (!gdev) return -ENOMEM;

    rc = alloc_chrdev_region(&gdev->devt, 0, 1, DRIVER_NAME);
    if (rc) { kfree(gdev); return rc; }

    cdev_init(&gdev->cdev, &vq_fops);
    gdev->cdev.owner = THIS_MODULE;
    rc = cdev_add(&gdev->cdev, gdev->devt, 1);
    if (rc) {
        unregister_chrdev_region(gdev->devt, 1);
        kfree(gdev);
        return rc;
    }

    gdev->cls = class_create(DRIVER_NAME);
    if (IS_ERR(gdev->cls)) {
        cdev_del(&gdev->cdev);
        unregister_chrdev_region(gdev->devt, 1);
        kfree(gdev);
        return PTR_ERR(gdev->cls);
    }

    gdev->dev = device_create(gdev->cls, NULL, gdev->devt, NULL, DEVICE_NAME);
    if (IS_ERR(gdev->dev)) {
        class_destroy(gdev->cls);
        cdev_del(&gdev->cdev);
        unregister_chrdev_region(gdev->devt, 1);
        kfree(gdev);
        return PTR_ERR(gdev->dev);
    }

    init_waitqueue_head(&gdev->readq);
    init_waitqueue_head(&gdev->writeq);
    mutex_init(&gdev->lock);

    pr_info("vq: module loaded, device /dev/%s\n", DEVICE_NAME);
    return 0;
}

static void __exit vq_exit(void)
{
    if (!gdev) return;

    device_destroy(gdev->cls, gdev->devt);
    class_destroy(gdev->cls);
    cdev_del(&gdev->cdev);
    unregister_chrdev_region(gdev->devt, 1);

    if (gdev->buf)
        kfree(gdev->buf);
    mutex_destroy(&gdev->lock);
    kfree(gdev);
    gdev = NULL;
    pr_info("vq: module unloaded\n");
}

module_init(vq_init);
module_exit(vq_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("ChatGPT-style example");
MODULE_DESCRIPTION("Dynamic circular queue char device with blocking PUSH and GET_STATUS ioctl");
