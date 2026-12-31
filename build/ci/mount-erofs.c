/* BusyBox mount automatically maps regular files to loop devices. Pass the
 * source directly to Linux so EROFS can open the backing file itself. */
#include <stdio.h>
#include <sys/mount.h>

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    if (mount(argv[1], "/lower", "erofs", MS_RDONLY, NULL) == 0)
        return 0;
    perror("mount /lower");
    return 1;
}
