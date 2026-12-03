#include "util.h"
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <poll.h>
#include <termios.h>
#include <sys/ioctl.h>



int main(void){
    int master_fd;
    struct winsize win;

    ioctl(0,TIOCGWINSZ, &win);

    pid_t pid = forkpty(&master_fd, NULL, NULL, &win);
    struct pollfd pfd[2];
    pfd[0].fd = 0;
    pfd[0].events = POLLIN;
    pfd[1].fd = master_fd;
    pfd[1].events = POLLIN;
    struct termios ter;

    if(pid < 0){
        return 1;
    }

    if(pid == 0){
        execlp("/bin/zsh","zsh", NULL);
        _exit(1);
    }

    ssize_t i;

    tcgetattr(0, &ter);
    struct termios raw = ter;
    cfmakeraw(&raw);

    tcsetattr(0, TCSANOW, &raw);    

    while(1)
    {
        int ret = poll(pfd, 2, -1);
    
        if(ret > 0){
            if(pfd[1].revents & POLLIN){
                char buf[4096];
                ssize_t t = read(master_fd, buf, sizeof(buf));
                if(t>0){
                    write(1, buf, t);
                } else {
                    printf("t가 0이하임");
                    break;
                }
            }
            if(pfd[0].revents & POLLIN){
                char buf[4096];
                ssize_t t = read(pfd[0].fd, buf, sizeof(buf));
                if(t>0){
                    write(master_fd, buf, t);
                }
            }
        }
    }

    tcsetattr(0, TCSANOW, &ter);

    close(master_fd);
}
