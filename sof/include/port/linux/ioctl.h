#ifndef _PORT_LINUX_IOCTL_H
#define _PORT_LINUX_IOCTL_H
#include <sys/ioctl.h>
#include <linux/types.h>
/* 最小 ioctl 桩 */
#ifndef _IOC_NRBITS
#define _IOC_NRBITS 8
#endif
#define _IOC(dir,type,nr,size) (dir | (type << 8) | (nr << 16) | (size << 24))
#define _IO(type,nr) _IOC(0,(type),(nr),0)
#define _IOR(type,nr,size) _IOC(1,(type),(nr),sizeof(size))
#define _IOW(type,nr,size) _IOC(2,(type),(nr),sizeof(size))
#define _IOWR(type,nr,size) _IOC(3,(type),(nr),sizeof(size))
#endif
