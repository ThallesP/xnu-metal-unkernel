/*
 * What the kernel's entitlement interface answers for a program (sysctl
 * kern.wasm_entitlement, boot-arg wasm_entitlements_trace=1): each stdin line
 * "PATH<TAB>NAME[<TAB>VALUE]" starts PATH suspended, asks, kills it.
 * "xml<TAB>TEXT": the kernel plist parser on TEXT. Consecutive lines with one PATH share the process.
 */
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <sys/wait.h>
#include <errno.h>
extern char **environ;
int main(void)
{
	char line[2048], cur[1024] = "";
	pid_t pid = 0;
	while (fgets(line, sizeof line, stdin)) {
		line[strcspn(line, "\n")] = 0;
		char *s = line, *path = strsep(&s, "\t"), *name = strsep(&s, "\t"), *value = s;
		if (path && !strcmp(path, "xml") && name) {
			char in[256], out[8192]; size_t n = sizeof out;
			snprintf(in, sizeof in, "xml %s", name);
			printf("X\t%s\t%s\n", name, sysctlbyname("kern.wasm_entitlement", out, &n, in, strlen(in)) ? strerror(errno) : out);
			continue;
		}
		if (!path || !name) continue;
		if (strcmp(path, cur)) {
			if (pid) { kill(pid, SIGKILL); waitpid(pid, NULL, 0); pid = 0; }
			strlcpy(cur, path, sizeof cur);
			posix_spawnattr_t a; posix_spawnattr_init(&a);
			posix_spawnattr_setflags(&a, POSIX_SPAWN_START_SUSPENDED);
			char *av[] = { path, NULL };
			int e = posix_spawn(&pid, path, NULL, &a, av, environ);
			if (e) { printf("E\t%s\tspawn: %s\n", path, strerror(e)); pid = 0; }
		}
		if (!pid) continue;
		char in[256], out[8192]; size_t n = sizeof out;
		snprintf(in, sizeof in, value ? "%d %s %s" : "%d %s", pid, name, value);
		if (sysctlbyname("kern.wasm_entitlement", out, &n, in, strlen(in))) printf("E\t%s\t%s\tsysctl: %s\n", path, name, strerror(errno));
		else printf("R\t%s\t%s\t%s\t%s\n", path, name, value ? value : "", out);
	}
	if (pid) { kill(pid, SIGKILL); waitpid(pid, NULL, 0); }
	printf("entprobe done\n");
	return 0;
}
