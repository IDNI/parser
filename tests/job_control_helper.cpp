// Runs a program as a job, as a shell with job control does, so a test can
// check the stop report of the kernel with no shell between them. Use: helper
// --inherit-sigchld|--reset-sigchld BOUND_MS PAUSE_MS PROGRAM [ARGS...]
// With --reset-sigchld, the helper continues a stop only after its SIGCHLD.
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sys/wait.h>
#include <unistd.h>

namespace {

const int tty_signals[] = { SIGTTOU, SIGTTIN, SIGTSTP };

void set_action(int sig, void (*action)(int)) {
	struct sigaction sa {};
	sa.sa_handler = action;
	sigemptyset(&sa.sa_mask);
	sigaction(sig, &sa, nullptr);
}

void sleep_ms(long ms) {
	timespec left{ ms / 1000, (ms % 1000) * 1000000L };
	while (nanosleep(&left, &left) != 0 && errno == EINTR) {}
}

// macOS reports a stop to waitpid before it suspends the task, and a SIGCONT
// in that time leaves the task suspended. Its SIGCHLD comes after the suspend.
std::atomic<int> sigchld_count{ 0 };
static_assert(std::atomic<int>::is_always_lock_free);
void on_sigchld(int) { ++sigchld_count; }

// Only the group of the own child is a target, never the group of the helper.
void end_job(int tty, pid_t own, pid_t job) {
	if (killpg(job, SIGKILL) != 0) kill(job, SIGKILL);
	int status = 0;
	waitpid(job, &status, 0);
	tcsetpgrp(tty, own);
}

} // namespace

int main(int argc, char** argv) {
	if (argc < 5) return 2;
	const bool reset_sigchld = std::strcmp(argv[1], "--reset-sigchld") == 0;
	const long bound_ms = std::atol(argv[2]);
	const long pause_ms = std::atol(argv[3]);
	const int tty = STDIN_FILENO;
	if ((!reset_sigchld && std::strcmp(argv[1], "--inherit-sigchld") != 0)
		|| bound_ms <= 0 || pause_ms < 0)
	{
		std::fprintf(stderr, "helper: bad arguments\n");
		return 2;
	}
	if (!isatty(tty) || getsid(0) != getpid()) {
		std::fprintf(stderr, "helper: not the session leader of a tty\n");
		return 2;
	}
	// an inherited SIGCHLD action or block can hide a stop, so the test
	// log shows them
	sigset_t mask;
	sigprocmask(SIG_SETMASK, nullptr, &mask);
	struct sigaction chld {};
	sigaction(SIGCHLD, nullptr, &chld);
	std::fprintf(stderr, "helper: inherited SIGCHLD %s, SA_NOCLDSTOP %s, "
		"SIGTSTP %s\n",
		chld.sa_handler == SIG_IGN ? "SIG_IGN"
			: chld.sa_handler == SIG_DFL ? "SIG_DFL" : "handler",
		(chld.sa_flags & SA_NOCLDSTOP) ? "set" : "not set",
		sigismember(&mask, SIGTSTP) ? "blocked" : "not blocked");
	if (reset_sigchld) {
		struct sigaction sa {};
		sa.sa_handler = on_sigchld;
		sa.sa_flags = SA_RESTART;
		sigemptyset(&sa.sa_mask);
		sigaction(SIGCHLD, &sa, nullptr);
	}
	// the helper takes the terminal back from the background, which needs
	// an ignored SIGTTOU, as in an interactive shell
	for (int sig : tty_signals) set_action(sig, SIG_IGN);
	sigemptyset(&mask);
	sigprocmask(SIG_SETMASK, &mask, nullptr);
	const pid_t own = getpgrp();
	const pid_t job = fork();
	if (job < 0) return 2;
	if (job == 0) {
		setpgid(0, 0);
		tcsetpgrp(tty, getpgrp());
		// an ignored signal stays ignored after exec
		for (int sig : tty_signals) set_action(sig, SIG_DFL);
		execvp(argv[4], argv + 4);
		_exit(127);
	}
	// both processes set the group and the terminal, so the job never
	// runs in the background, whichever process runs first
	setpgid(job, job);
	tcsetpgrp(tty, job);
	const auto end = std::chrono::steady_clock::now()
		+ std::chrono::milliseconds(bound_ms);
	int status = 0;
	// the SIGCHLD count at the last SIGCONT
	int continued_at = 0;
	for (;;) {
		// a poll, so the result does not depend on a SIGCHLD wakeup
		const pid_t got = waitpid(job, &status, WUNTRACED | WNOHANG);
		if (got == job && WIFSTOPPED(status)) {
			std::fprintf(stderr, "helper: stop seen signal=%d\n",
				WSTOPSIG(status));
			while (reset_sigchld && sigchld_count == continued_at) {
				if (std::chrono::steady_clock::now() >= end) {
					std::fprintf(stderr, "helper: bound reached before "
						"the SIGCHLD of the stop\n");
					end_job(tty, own, job);
					return 124;
				}
				sleep_ms(1);
			}
			continued_at = sigchld_count;
			tcsetpgrp(tty, own);
			sleep_ms(pause_ms);
			tcsetpgrp(tty, job);
			killpg(job, SIGCONT);
			continue;
		}
		if (got == job) break;
		if (got < 0 && errno != EINTR) {
			std::perror("helper: waitpid");
			end_job(tty, own, job);
			return 2;
		}
		if (std::chrono::steady_clock::now() >= end) {
			std::fprintf(stderr, "helper: bound reached\n");
			end_job(tty, own, job);
			return 124;
		}
		sleep_ms(10);
	}
	tcsetpgrp(tty, own);
	if (WIFEXITED(status)) {
		std::fprintf(stderr, "helper: exit %d\n", WEXITSTATUS(status));
		return WEXITSTATUS(status);
	}
	std::fprintf(stderr, "helper: signal %d\n", WTERMSIG(status));
	return 128 + WTERMSIG(status);
}
