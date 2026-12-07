#include <SDL3/SDL.h>
#include <poll.h>
#include "util.h"
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <poll.h>
#include <termios.h>
#include <stdlib.h>
#include <sys/ioctl.h>

int main(void){
    int col = 24;
    int row = 80;
    char grid[col][row];
    
    int nowCol = 0;
    int nowRow = 0;
    int wrapPending = 0;

    int master_fd;
    struct winsize win;

    ioctl(0, TIOCGWINSZ, &win);
    win.ws_row = col;
    win.ws_col = row;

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
        setenv("TERM", "xterm-256color", 1);
        execlp("/bin/zsh", "zsh", NULL);
        _exit(1);
    }

    ssize_t i;

    tcgetattr(0, &ter);
    struct termios raw = ter;
    cfmakeraw(&raw);

    tcsetattr(0, TCSANOW, &raw);

    SDL_Window* window;
    SDL_Renderer* render;

    if(!SDL_Init(SDL_INIT_VIDEO)){
        printf("초기화 문제");
        return 0;
    }

    if(!SDL_CreateWindowAndRenderer("mutty", row * 16, col * 16, 0, &window, &render)){
        printf("만드는것 문제");
        return 0;
    }
    SDL_StartTextInput(window);
    SDL_SetRenderScale(render, 2, 2);
    SDL_Event sdl_event;
    int running = 1;

    for(int i = 0; i< col; i++){
        for(int j = 0; j < row; j++){
            grid[i][j] = ' ';
        }
    }

    char buffer[4096];
    int index = 0;

    while(running){
        int ret = poll(pfd, 2, 0);
        if(ret>0){
            if(pfd[1].revents & POLLIN){
                char buf[4096];
                ssize_t t = read(master_fd, buf, sizeof(buf));
                if(t>0){
                    write(1, buf, t);
                } else {
                    printf("t가 0 이하");
                    break;
                }

                for(ssize_t k = 0; k < t; k++){
                    unsigned char c = buf[k];

                    // 1) ESC로 시작하는 제어 시퀀스 → 통째로 건너뛰기
                    if(c == 0x1B){
                        if(k + 1 < t && buf[k+1] == '['){
                            k += 2;
                            while(k < t && !(buf[k] >= 0x40 && buf[k] <= 0x7E)){
                                k++;
                            }
                        } else {
                            k++;
                        }
                        continue;
                    }
                    
                    // 2) 0x20보다 작은 제어 문자 --> 글자로 안 찍고 커서만 움직이기
                    if(c < 0x20){
                        if(c == '\r'){
                            nowRow = 0;
                            wrapPending = 0;
                        } else if(c == '\n'){
                            nowCol++;
                            wrapPending = 0;
                        } else if(c == '\b' && nowRow > 0){
                            nowRow--;
                            wrapPending = 0;
                        } else if(c == '\t'){
                            nowRow = (nowRow / 8 + 1) * 8;
                            if(nowRow > row - 1){
                                nowRow = row - 1;
                            }
                        }
                    }
                    // 3) 나머지 중 0x20~0x7E → 화면에 보여줄 글자
                    else if(c <= 0x7E){
                        if(wrapPending){
                            nowRow = 0;
                            nowCol++;
                            wrapPending = 0;
                            if(nowCol >= col){
                                nowCol = col - 1;
                            }
                        }
                        grid[nowCol][nowRow] = c;
                        if(nowRow == row - 1){
                            wrapPending = 1;
                        } else {
                            nowRow++;
                        }
                    }

                    
                    // 4) 스크롤
                    if(nowCol >= col){
                        for(int j = 1; j<col; j++){
                            memmove(grid[j-1], grid[j], row);
                            if(j == col-1){
                                for(int su = 0; su<row; su++){
                                    grid[j][su] = ' ';
                                }
                            }
                        }
                        nowCol = col-1;

                    }
                }
                
            }
            // ESC[?2004l \r \r \n zsh: command not found: j \r \n (다음 프롬프트: ESC[1m...% 공백79개 \r ... customTerminel % ESC[K ESC[?2004h 출력

            if(pfd[0].revents & POLLIN){
                char buf[4096];
                ssize_t t = read(pfd[0].fd, buf, sizeof(buf));
                if(t>0){
                    write(master_fd, buf, t);
                }
            }
        }
        
        
        while(SDL_PollEvent(&sdl_event)){
            if(sdl_event.type == SDL_EVENT_QUIT){
                running = 0;
            }
            else if(sdl_event.type == SDL_EVENT_TEXT_INPUT){
                
                memcpy(buffer + index, sdl_event.text.text, strlen(sdl_event.text.text));
                write(master_fd, sdl_event.text.text, strlen(sdl_event.text.text));
                index++;
            } else if(sdl_event.type == SDL_EVENT_KEY_DOWN){
                if(sdl_event.key.key == SDLK_RETURN){
                    char b = '\r';
                    write(master_fd, &b, 1);
                    index = 0;
                }
                else if(sdl_event.key.key == SDLK_BACKSPACE){
                    char b = '\x7f';
                    write(master_fd, &b, 1);
                
                }
            }
        }
        SDL_SetRenderDrawColor(render, 0,0,0,255);
        SDL_RenderClear(render);

        SDL_SetRenderDrawColor(render, 255, 255, 255, 255);
        for(int i = 0; i<col; i++){
            char line[row + 1];
            memcpy(line, grid[i], sizeof(grid[i]));
            line[row] = '\0';

            SDL_RenderDebugText(render, 0, i*8, line);
        }
        // nowRow++;
        // nowCol = 0;
        // if(nowCol > col){
        //     SDL_SetRenderDrawColor(render, 0,0,0,255);
        //     SDL_RenderClear(render);
        //     nowRow = 0;
        //     nowCol = 0;
        // }
        SDL_RenderPresent(render);
            
        SDL_Delay(16);
    }
    tcsetattr(0, TCSANOW, &ter);
    close(master_fd);
    SDL_Quit();
}