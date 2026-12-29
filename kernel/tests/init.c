// SPDX-License-Identifier: GPL-2.0-only
/* First process of the virtual machine: loads the module, runs the tests twice, powers off. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

static int run(char *program)
{
	int status = -1;
	const pid_t child = fork();

	if (child == 0) {
		char *arguments[] = { program, NULL };

		execv(program, arguments);
		_exit(127);
	}
	waitpid(child, &status, 0);
	return WIFEXITED(status) ? WEXITSTATUS(status) : 128;
}

int main(void)
{
	int failed = 0;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mkdir("/dev", 0755);
	mount("proc", "/proc", "proc", 0, NULL);
	mount("sys", "/sys", "sysfs", 0, NULL);
	mount("dev", "/dev", "devtmpfs", 0, NULL);
	mount("debug", "/sys/kernel/debug", "debugfs", 0, NULL);
	setvbuf(stdout, NULL, _IONBF, 0);
	for (int round = 0; round < 2; round++) {
		const int fd = open("/kvgpu.ko", O_RDONLY);

		if (syscall(SYS_finit_module, fd, "fake=1", 0)) {
			printf("insmod: %s\n", strerror(errno));
			failed = 1;
			break;
		}
		close(fd);
		failed |= run("/drm_test");
		failed |= run("/screen_test");
		failed |= run("/kvgpu_test");
		if (syscall(SYS_delete_module, "kvgpu", O_NONBLOCK)) {
			printf("rmmod: %s\n", strerror(errno));
			failed = 1;
			break;
		}
		printf("module removed\n");
	}
	printf("QEMU TEST %s\n", failed ? "FAILED" : "PASSED");
	sync();
	reboot(RB_POWER_OFF);
	return 0;
}
