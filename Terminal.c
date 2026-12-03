#include "util.h"
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <poll.h>



int main(void){
    int master_fd;
    pid_t pid = forkpty(&master_fd, NULL, NULL, NULL);

    if(pid < 0){
        return 1;
    }

    if(pid == 0){
        execlp("/bin/zsh","zsh", NULL);
        _exit(1);
    }

    ssize_t i;

    char buf[4096];
    write(master_fd, "echo hi\n", strlen("echo hi\n"));
    write(master_fd, "exit\n", strlen("exit\n"));
    do{
        i =  read(master_fd, buf, sizeof(buf));
        
        for(int j = 0; j<i; j++){
            unsigned char a;
            a = buf[j];
            if(a < 32 && a != '\n'){
            printf("<%02X>", a);
            } else {
                putchar(a);
            }
        }   
    }
    while(i> 0);
    
    close(master_fd);
}
