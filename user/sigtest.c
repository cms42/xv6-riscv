#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

// 信号处理函数
void sighandler(int signum) {
    printf("sigtest: 捕获到信号 %d\n", signum);
    // 信号处理完毕后，调用 sigreturn 恢复现场
    // 注意：这里不能使用 C 函数的 return
    sigreturn();
}

int main(int argc, char *argv[]) {
    int pid;

    printf("sigtest: 开始测试...\n");

    pid = fork();

    if (pid == 0) {
        // 子进程：注册信号处理函数并等待
        // 假设 2 号信号为 SIGINT
        signal(2, sighandler);
        printf("sigtest (子进程 %d): 等待信号...\n", getpid());
        while (1) {
            // 保持运行，等待信号中断
        }
    } else if (pid > 0) {
        // 父进程：等待一会儿，然后向子进程发送信号
        pause(50); // 等待 5 秒 (xv6 的 sleep 单位是 ticks)
        printf("sigtest (父进程 %d): 向子进程 %d 发送信号 2\n", getpid(), pid);
        kill(pid, 2); // 发送信号
        
        // 为了让测试程序能退出，我们可以发送 SIGKILL (比如 9) 或者 wait
        // 但是我们的 kill 实现现在只是发送信号。
        // 如果我们发送信号 2，子进程处理完会继续 while(1)。
        // 我们需要一种方式让子进程退出。
        // 我们可以再发一个信号让它退出，或者在 handler 里退出。
        // 但为了验证 sigreturn，handler 必须返回。
        
        pause(50);
        printf("sigtest (父进程): 向子进程发送 kill 信号 (9)\n");
        // kill(pid, 9) 在我们现在的实现里只是发送 bit 9。
        // 如果我们没有为 9 注册 handler，并且内核 trap 默认 action 是 kill，它就会死。
        // 我们在 trap.c 里实现了： if (handler) ... else setkilled(p);
        // 所以发送未注册的信号 9 应该能杀掉它。
        kill(pid, 9);
        
        wait(&pid); // 等待子进程退出
        printf("sigtest (父进程): 子进程已结束\n");
    } else {
        printf("sigtest: fork 失败\n");
    }

    exit(0);
}
