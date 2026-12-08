/*
 * syscalls.c -- newlib 的系统调用接口 (GCC 工程专用)
 *
 * Keil 的 C 库里, printf 最终调用 fputc(); main.c 里的 fputc() 把字符发到 USART0,
 * 所以 Keil 下 "printf 即串口输出"。
 *
 * GCC 用的是 newlib: printf 不调用 fputc(), 而是调用 write() 系统调用 (_write)。
 * 没有 _write 时, 链接器会接上 libnosys 的空实现 -- printf 能编译、能链接, 但什么都不输出。
 * 这里把 _write() 接到 fputc(), GCC 下 printf 的去向就和 Keil 一致了。
 *
 * 其它系统调用 (读文件、堆分配等) 固件用不到, 仍由 --specs=nosys.specs 提供空实现。
 */
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>

/* write(): 把缓冲区 ptr 里的 len 个字节写到文件描述符 fd。
 * stdout / stderr 都走 USART0 (fputc 不区分流)。返回写入的字节数。 */
int _write(int fd, char *ptr, int len)
{
    int i;

    (void)fd;
    for (i = 0; i < len; i++)
    {
        fputc(ptr[i], stdout);
    }
    return len;
}

/* _read: 没有输入设备, 返回 0 (读到文件尾)。 */
int _read(int fd, char *ptr, int len)
{
    (void)fd;
    (void)ptr;
    (void)len;
    return 0;
}

/* _close: 没有文件系统, 一律当作成功。 */
int _close(int fd)
{
    (void)fd;
    return 0;
}

/* _lseek: 不支持定位, 返回 0。 */
int _lseek(int fd, int ptr, int dir)
{
    (void)fd;
    (void)ptr;
    (void)dir;
    return 0;
}

/* _fstat: 把所有设备报告成字符设备, newlib 的 stdio 才会按字符设备 (不缓冲) 处理。 */
int _fstat(int fd, struct stat *st)
{
    (void)fd;
    st->st_mode = S_IFCHR;
    return 0;
}

/* _isatty: 所有描述符都是终端。 */
int _isatty(int fd)
{
    (void)fd;
    return 1;
}
