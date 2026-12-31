// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2021-2023 Dakkshesh <dakkshesh5@gmail.com>.
 * Copyright (C) 2021-2023 Cyber Knight <cyberknight755@gmail.com>.
 */

#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/kprofiles.h>
#include <linux/delay.h>
#include <linux/mutex.h>
#include <linux/workqueue.h>
#ifdef CONFIG_AUTO_KPROFILES_MSM_DRM
#include <drm/drm_notifier_mi.h>
#elif defined(CONFIG_AUTO_KPROFILES_FB)
#include <linux/fb.h>
#endif

#if defined(CONFIG_AUTO_KPROFILES_MSM_DRM) || defined(CONFIG_AUTO_KPROFILES_FB)
static bool screen_on = true;
#endif
static unsigned int mode;
static unsigned int override_mode;
static bool override;
static bool auto_kprofiles = true;
module_param(auto_kprofiles, bool, 0664);

static DEFINE_MUTEX(kplock);

static void kp_cpufreq_work_fn(struct work_struct *work)
{
	cpufreq_kprofiles_update();
}
static DECLARE_WORK(kp_cpufreq_work, kp_cpufreq_work_fn);

static inline void kp_schedule_cpufreq_update(void)
{
	schedule_work(&kp_cpufreq_work);
}

static int kp_mode_set(const char *val, const struct kernel_param *kp)
{
	unsigned int new_mode;
	int ret;

	ret = kstrtouint(val, 0, &new_mode);
	if (ret)
		return ret;
	if (new_mode > 3)
		return -EINVAL;

	WRITE_ONCE(mode, new_mode);
	kp_schedule_cpufreq_update();
	return 0;
}

static const struct kernel_param_ops kp_mode_ops = {
	.set = kp_mode_set,
	.get = param_get_uint,
};
module_param_cb(mode, &kp_mode_ops, &mode, 0664);

void kprofiles_set_mode_rollback(unsigned int level, unsigned int duration_ms)
{
#if defined(CONFIG_AUTO_KPROFILES_MSM_DRM) || defined(CONFIG_AUTO_KPROFILES_FB)
	if (!READ_ONCE(screen_on))
		return;
#endif
	mutex_lock(&kplock);
	if (level && level < 4 && duration_ms && READ_ONCE(auto_kprofiles)) {
		WRITE_ONCE(override_mode, level);
		WRITE_ONCE(override, true);
		kp_schedule_cpufreq_update();
		msleep(duration_ms);
		WRITE_ONCE(override, false);
		kp_schedule_cpufreq_update();
	}
	mutex_unlock(&kplock);
}
EXPORT_SYMBOL_GPL(kprofiles_set_mode_rollback);

void kprofiles_set_mode(unsigned int level)
{
#if defined(CONFIG_AUTO_KPROFILES_MSM_DRM) || defined(CONFIG_AUTO_KPROFILES_FB)
	if (!READ_ONCE(screen_on))
		return;
#endif
	if (level && level < 4 && READ_ONCE(auto_kprofiles)) {
		WRITE_ONCE(mode, level);
		kp_schedule_cpufreq_update();
	}
}
EXPORT_SYMBOL_GPL(kprofiles_set_mode);

#if defined(CONFIG_AUTO_KPROFILES_MSM_DRM) || defined(CONFIG_AUTO_KPROFILES_FB)
static int common_notifier_callback(struct notifier_block *self,
				    unsigned long event, void *data)
{
#ifdef CONFIG_AUTO_KPROFILES_MSM_DRM
	struct mi_drm_notifier *evdata = data;
	int *blank;

	if (event != MI_DRM_EVENT_BLANK)
		goto out;

	if (!evdata || !evdata->data || evdata->id != MSM_DRM_PRIMARY_DISPLAY)
		goto out;

	blank = evdata->data;
	switch (*blank) {
	case MI_DRM_BLANK_POWERDOWN:
		if (!READ_ONCE(screen_on))
			break;
		WRITE_ONCE(screen_on, false);
		kp_schedule_cpufreq_update();
		break;
	case MI_DRM_BLANK_UNBLANK:
		if (READ_ONCE(screen_on))
			break;
		WRITE_ONCE(screen_on, true);
		kp_schedule_cpufreq_update();
		break;
	}
#elif defined(CONFIG_AUTO_KPROFILES_FB)
	struct fb_event *evdata = data;
	int *blank;

	if (event != FB_EVENT_BLANK)
		goto out;

	if (!evdata || !evdata->data)
		goto out;

	blank = evdata->data;
	switch (*blank) {
	case FB_BLANK_POWERDOWN:
		if (!READ_ONCE(screen_on))
			break;
		WRITE_ONCE(screen_on, false);
		kp_schedule_cpufreq_update();
		break;
	case FB_BLANK_UNBLANK:
		if (READ_ONCE(screen_on))
			break;
		WRITE_ONCE(screen_on, true);
		kp_schedule_cpufreq_update();
		break;
	}
#endif

out:
	return NOTIFY_OK;
}

static struct notifier_block common_notifier_block = {
	.notifier_call = common_notifier_callback,
};
#endif

unsigned int active_mode(void)
{
	unsigned int m;

#if defined(CONFIG_AUTO_KPROFILES_MSM_DRM) || defined(CONFIG_AUTO_KPROFILES_FB)
	if (!READ_ONCE(screen_on))
		return 1;
#endif
	if (READ_ONCE(override))
		return READ_ONCE(override_mode);

	m = READ_ONCE(mode);
	if (m < 4)
		return m;

	pr_info("Invalid value passed, falling back to level 0\n");
	return 0;
}
EXPORT_SYMBOL_GPL(active_mode);

static int __init kprofiles_init(void)
{
#ifdef CONFIG_AUTO_KPROFILES_MSM_DRM
	mi_drm_register_client(&common_notifier_block);
#elif defined(CONFIG_AUTO_KPROFILES_FB)
	fb_register_client(&common_notifier_block);
#endif
	return 0;
}

late_initcall(kprofiles_init);
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Dakkshesh");
MODULE_DESCRIPTION("KernelSpace Profiles");
MODULE_VERSION("3.0.0");
