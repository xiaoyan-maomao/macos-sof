//
//  sof.c
//  sof
//
//  Created by 小严猫猫 on 2026/12/3.
//

#include <mach/mach_types.h>

kern_return_t sof_start(kmod_info_t * ki, void *d);
kern_return_t sof_stop(kmod_info_t *ki, void *d);

kern_return_t sof_start(kmod_info_t * ki, void *d)
{
    return KERN_SUCCESS;
}

kern_return_t sof_stop(kmod_info_t *ki, void *d)
{
    return KERN_SUCCESS;
}
