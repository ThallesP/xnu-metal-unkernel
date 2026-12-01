/* sigstorm ROUNDS PER: each round forks PER children that die by different signals (or exit), and reaps them.
 * Every 10 rounds prints the deaths. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
int main(int c, char **v) {
	int rounds = atoi(v[1]), per = atoi(v[2]); long bad = 0, died = 0;
	static const int sig[] = { SIGTERM, SIGKILL, SIGABRT, SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGHUP, SIGPIPE, 0 };
	for (int r = 1; r <= rounds; r++) {
		for (int i = 0; i < per; i++) {
			pid_t p = fork();
			if (p == 0) { signal(SIGABRT, SIG_DFL); int s = sig[i % 10]; if (s == SIGKILL) { for (;;) pause(); } if (s == 0) _exit(0); for (;;) pause(); }
			if (p < 0) { bad++; continue; }
			usleep(0);
			int s = sig[i % 10]; if (s) kill(p, s);
		}
		int st; while (waitpid(-1, &st, 0) > 0) died++;
		if (r % 10 == 0) { printf("SS round %d died %ld fork failed %ld\n", r, died, bad); fflush(stdout); }
	}
	return 0;
}
