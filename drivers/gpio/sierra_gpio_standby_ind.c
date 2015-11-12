/************
 *
 * $Id$
 *
 * Filename:  sierra_gpio_standby_ind.c
 *
 * Purpose:  This program implement to use gpio 72 to indication system state, 
 *                     and provide sysfs interface for user space to access and update 
 *                    system sate flag. 
 *
 * Copyright: (c) 2015 Sierra Wireless, Inc.
 *            All rights reserved
 *
 ************/
#include <linux/module.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/suspend.h>
#include <linux/err.h>
#include <linux/pm.h>
#include <mach/gpio.h>
#include <mach/msm_xo.h>
#include <linux/cdev.h>

#include <linux/sierra_bsudefs.h>
#include <linux/sierra_bsuproto.h>

#define BCBOOTAPPFLAG_STANDBY_IND_M       0x00008000
#define DRIVER_NAME         "standby_ind"
#define STANDBY_IND_GNUMBER 72
#define KERNEL_ACTIVE       0x01
#define APPLICATION_ACTIVE  0x02
#define MOMDEM_ACTIVE       0x04
#define IDLE_STATE          0x00
#define ACTIVE_STATE        0x01
#define GPIO_LOW_VALUE      0
#define GPIO_HIGH_VALUE     1


static DEFINE_MUTEX(sysfs_lock);
static uint8_t standby_ind_state = 1;
static bool  standby_ind_enable = 0;
struct msm_xo_voter *sipin_xohandle;

extern struct class gpio_class;

enum standby_ind_source
{
  KERNEL = 0,
  APPLICATION,
  MODEM
};

static int update_standby_ind_state(enum standby_ind_source si_source, uint8_t state)
{

  pr_debug("%s(): update standby indication state, source %u, state %u\n", __func__, si_source, state );

  if((si_source > MODEM) || (si_source < KERNEL))
  {
    pr_err("%s(): the si_source = %u is invalid\n", __func__,si_source );
    return -1;
  }

  if(state == IDLE_STATE)
  {
    standby_ind_state &= ~((uint8_t)(1 << si_source ));
  }
  else if(state == ACTIVE_STATE)
  {
    standby_ind_state |= (uint8_t)(1 << si_source );
  }
  else
  {
    pr_err("%s(): the state = %u is invalid\n", __func__,state );
    return -1;
  }

  pr_debug("%s(): standby_ind_state %u\n", __func__, standby_ind_state);

  if(!standby_ind_enable)
  {
    pr_debug("%s(): Standby indiction feature is disabed", __func__ );
  }
  else
  {
    if (standby_ind_state)
    {
      gpio_set_value(STANDBY_IND_GNUMBER, GPIO_HIGH_VALUE);
    }
    else
    {
      gpio_set_value(STANDBY_IND_GNUMBER, GPIO_LOW_VALUE);
    }
  }

  return 0;
}

int set_standby_ind_kernel_state(uint8_t state)
{
  return update_standby_ind_state( KERNEL, state);
};

EXPORT_SYMBOL_GPL(set_standby_ind_kernel_state);


static int set_standby_ind_source_store(enum standby_ind_source si_source)
{
  return update_standby_ind_state( si_source, ACTIVE_STATE);
};

static int clean_standby_ind_source_store(enum standby_ind_source si_source)
{
  return update_standby_ind_state( si_source, IDLE_STATE);
};

/* /sys/class/std_ind/active ... write-only
 *  integer N ...number of  active source
 */
static ssize_t active_store(struct device *dev,
    struct device_attribute *attr, const char *buf, size_t size)
{
  int si_source;
  int  status;

  status = kstrtoint(buf, 0, &si_source);
  if (status < 0)
    goto done;

  mutex_lock(&sysfs_lock);
  status = set_standby_ind_source_store((enum standby_ind_source)si_source);
  mutex_unlock(&sysfs_lock);
  if (status < 0)
  {
    pr_err("%s(): set SI source %d failed\n", __func__, si_source);
    goto done;
  }
  done:
  if (status)
    pr_debug("%s(): status %d\n", __func__, status);

  return status ? : size;
}

static DEVICE_ATTR(active, 0222, NULL, active_store);


/* /sys/class/std_ind/active ... write-only
 *  integer N ...number of  active source
 */
static ssize_t inactive_store(struct device *dev,
    struct device_attribute *attr, const char *buf, size_t size)
{
  int si_source;
  int  status;

  status = kstrtoint(buf, 0, &si_source);
  if (status < 0)
    goto done;

  mutex_lock(&sysfs_lock);
  status = clean_standby_ind_source_store((enum standby_ind_source)si_source);
  mutex_unlock(&sysfs_lock);
  if (status < 0)
  {
    pr_err("%s(): clean SI source %d failed\n", __func__, si_source);
    goto done;
  }
  done:
  if (status)
    pr_debug("%s(): status %d\n", __func__, status);
    return status ? : size;
}


static DEVICE_ATTR(inactive, 0222, NULL, inactive_store);


static ssize_t state_show(struct device *dev,
    struct device_attribute *attr, char *buf)
{
  ssize_t  status;

  mutex_lock(&sysfs_lock);
  status = sprintf(buf, "%d\n",standby_ind_state);
  mutex_unlock(&sysfs_lock);

  return status;
}

static DEVICE_ATTR(state, 0444, state_show, NULL);

static const struct attribute *si_attrs[] = {
  &dev_attr_active.attr,
  &dev_attr_inactive.attr,
  &dev_attr_state.attr,
  NULL,
};

static const struct attribute_group si_attr_group = {
  .attrs = (struct attribute **) si_attrs,
};

static int __init standby_ind_probe(struct platform_device *pdev)
{
  int ret = 0;

  dev_info(&pdev->dev, "standby_ind probe\n");
  standby_ind_enable = bsreadboottoappflag()& BCBOOTAPPFLAG_STANDBY_IND_M;
  if(standby_ind_enable)
  {
    if (!IS_ERR(&pdev->dev))
    {
      ret = sysfs_create_group(&pdev->dev.kobj, &si_attr_group);
      if (ret !=0)
      {
        pr_err("%s(): Create sysfs failed\n", __func__);
      }
      else
      {
        ret = gpio_request(STANDBY_IND_GNUMBER, "STANDBY_IND_GPIO");
        if (ret)
        {
          pr_err("%s(): gpio_request: STANDBY_IND_GPIO failed\n", __func__);
          return ret;
        }
        else
        {
          ret = gpio_direction_output(STANDBY_IND_GNUMBER, GPIO_HIGH_VALUE);
          if (ret){
          pr_err("%s():gpio_direction_output STANDBY_IND_GPIO fail\n", __func__);
          goto err_gpio_configure_failed;
          }
        }
      }
    }
    else
    {
      pr_err("%s():Create Standby indication device failed\n", __func__);
      return PTR_ERR(&pdev->dev);
    }
  }
  else
  {
    pr_info("%s():Stanby indication feature is disabe\n", __func__ );
  }
  sipin_xohandle = msm_xo_get(MSM_XO_TCXO_D0, "STANDBY_IND_GPIO");
  if (IS_ERR(sipin_xohandle)) {
    pr_err("%s():Not able able to get STANDBY_IND_GPIO XO handle\n", __func__);
  }
  else
  {
    pr_debug("%s(): STANDBY_IND_GPIO get XO handle and vote to OFF first\n", __func__);
    ret = msm_xo_mode_vote(sipin_xohandle, MSM_XO_MODE_OFF);
    if (ret){
      pr_err("%s(): STANDBY_IND_GPIO fail to vote for TCXO, free XO handle\n", __func__);
      goto free_xo_handle;
    }
  }

  return 0;

  free_xo_handle:
     msm_xo_put(sipin_xohandle);
  err_gpio_configure_failed:
    gpio_free(STANDBY_IND_GNUMBER);
  return ret;
}

static int __devexit standby_ind_remove(struct platform_device *pdev)
{
  pr_info("%s(): standby_ind_remove\n", __func__);
  gpio_free(STANDBY_IND_GNUMBER);
  return 0;
}

#ifdef CONFIG_PM_RUNTIME
static int standby_ind_runtime_idle(struct device *dev)
{
  return 0;
}

static int standby_ind_runtime_suspend(struct device *dev)
{
  pr_info("%s(): standby_ind_runtime_suspend\n", __func__);

  if (!IS_ERR(sipin_xohandle)){
  msm_xo_mode_vote(sipin_xohandle, MSM_XO_MODE_ON);
  }

  return 0;
}

static int standby_ind_runtime_resume(struct device *dev)
{
  int ret = 0;
  pr_info("%s(): standby_ind_runtime_resume\n", __func__);
  if (!IS_ERR(sipin_xohandle)){
    msm_xo_mode_vote(sipin_xohandle, MSM_XO_MODE_ON);
  }

  return ret;
}
#endif

#ifdef CONFIG_PM_SLEEP
static int standby_ind_pm_suspend(struct device *dev)
{
  int ret = 0;

  pr_info("%s(): standby_ind_pm_suspend\n", __func__);

  if (!IS_ERR(sipin_xohandle)){
    msm_xo_mode_vote(sipin_xohandle, MSM_XO_MODE_OFF);
  }
  return ret;
}

static int standby_ind_pm_resume(struct device *dev)
{
  int ret = 0;

  pr_info("%s(): standby_ind_pm_resume\n", __func__);
  return ret;
}
#endif

#ifdef CONFIG_PM
  static const struct dev_pm_ops standby_ind_dev_pm_ops = {
    SET_SYSTEM_SLEEP_PM_OPS(standby_ind_pm_suspend, standby_ind_pm_resume)
    SET_RUNTIME_PM_OPS(standby_ind_runtime_suspend, standby_ind_runtime_resume,
    standby_ind_runtime_idle)
  };
#endif

static struct platform_driver standby_ind_driver = {
  .remove = __devexit_p(standby_ind_remove),
  .driver = {
    .name = DRIVER_NAME,
    .owner = THIS_MODULE,
#ifdef CONFIG_PM
    .pm = &standby_ind_dev_pm_ops,
#endif
  },
};

static int __init standby_ind_init(void)
{
  return platform_driver_probe(&standby_ind_driver, standby_ind_probe);
}

static void __exit standby_ind_exit(void)
{
  platform_driver_unregister(&standby_ind_driver);
}

module_init(standby_ind_init);
module_exit(standby_ind_exit);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("GPIO standby_ind pin driver");

