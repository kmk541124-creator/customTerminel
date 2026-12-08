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
    int form = 0;
    int promiter[16];
    int promiterSave = 0;
    int promiterIndex = 0;
    int privateMode = 0;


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

                    // 1) ESC로 시작하는 제어 시퀀스 --> 알맞게 바꿔주기
                    if(form == 0 && c == 0x1B){
                        form = 1; // ESC모드 진입, 다음 바이트를 보고 종류 결정
                        continue;
                    }

                    if(form == 1){ // ESC 바로 다음 바이트
                        if(c == '['){
                            form = 2; // CSI모드 진입
                            promiterIndex = 0; // 파라미터 초기화
                            promiterSave = 0;
                            privateMode = 0;
                        } else if(c == ']'){
                            form = 3; // OSC모드 진입
                        } else {
                            form = 0; // ESC + 글자 하나짜리는 무시
                        }
                        continue;
                    }

                    if(form == 3){ // OSC: BEL(0x07)이나 ESC \ 가 나올 때까지 무시
                        if(c == 0x07){
                            form = 0;
                        } else if(c == 0x1B){
                            form = 4; // ESC \ 의 ESC
                        }
                        continue;
                    }

                    if(form == 4){ // OSC 안에서 ESC 다음 바이트('\') → OSC 끝
                        form = 0;
                        continue;
                    }

                    if(form == 2){ //CSI모드
                        if(c >= 0x30 && c <= 0x39){ // 숫자 '0'~'9'
                            promiterSave = promiterSave * 10 + (c - 0x30); // 자릿수 쌓기 (12 = 1*10 + 2)
                        }
                        else if(c == 0x3B){ // ';' → 다음 파라미터로
                            if(promiterIndex < 16){
                                promiter[promiterIndex] = promiterSave;
                                promiterIndex++;
                            }
                            promiterSave = 0;
                        }
                        else if(c == 0x3F){ // '?' → private 시퀀스 (?2004h 등)
                            privateMode = 1;
                        }
                        else if(c >= 0x40 && c <= 0x7E){ // 끝글자
                            // 마지막 파라미터 저장 (끝글자 앞의 숫자는 ;가 없으니 여기서 저장)
                            if(promiterIndex < 16){
                                promiter[promiterIndex] = promiterSave;
                                promiterIndex++;
                            }
                            int p0 = promiter[0]; // 첫 번째 파라미터 (없으면 0)
                            int p1 = (promiterIndex > 1) ? promiter[1] : 0; // 두 번째 파라미터
                            int n = (p0 == 0) ? 1 : p0; // A~D, G, d, H의 기본값 1

                            if(!privateMode){
                                switch(c){
                                case 'A': // 위로 n칸
                                    nowCol -= n;
                                    break;
                                case 'B': // 아래로 n칸
                                    nowCol += n;
                                    break;
                                case 'C': // 오른쪽으로 n칸
                                    nowRow += n;
                                    break;
                                case 'D': // 왼쪽으로 n칸
                                    nowRow -= n;
                                    break;
                                case 'H':
                                case 'f': // p0행 p1열로 (1부터 세니까 1 빼기)
                                    nowCol = n - 1;
                                    nowRow = ((p1 == 0) ? 1 : p1) - 1;
                                    break;
                                case 'G': // 같은 줄의 n열로
                                    nowRow = n - 1;
                                    break;
                                case 'd': // 같은 열의 n행으로
                                    nowCol = n - 1;
                                    break;
                                case 'J':
                                    if(p0 == 0){ // 커서부터 화면 끝까지
                                        for(int y = nowCol; y < col; y++){
                                            for(int x = (y == nowCol) ? nowRow : 0; x < row; x++){
                                                grid[y][x] = ' ';
                                            }
                                        }
                                    } else if(p0 == 1){ // 화면 처음부터 커서까지
                                        for(int y = 0; y <= nowCol; y++){
                                            int end = (y == nowCol) ? nowRow : row - 1;
                                            for(int x = 0; x <= end; x++){
                                                grid[y][x] = ' ';
                                            }
                                        }
                                    } else if(p0 == 2){ // 화면 전체
                                        for(int y = 0; y < col; y++){
                                            for(int x = 0; x < row; x++){
                                                grid[y][x] = ' ';
                                            }
                                        }
                                    } // 3(스크롤백 지우기)은 무시
                                    break;
                                case 'K':
                                    if(p0 == 0){ // 커서부터 줄 끝까지
                                        for(int x = nowRow; x < row; x++) grid[nowCol][x] = ' ';
                                    } else if(p0 == 1){ // 줄 처음부터 커서까지
                                        for(int x = 0; x <= nowRow; x++) grid[nowCol][x] = ' ';
                                    } else if(p0 == 2){ // 줄 전체
                                        for(int x = 0; x < row; x++) grid[nowCol][x] = ' ';
                                    }
                                    break;
                                default: // m 등 나머지는 무시
                                    break;
                                }

                                // 커서가 화면 밖으로 나가지 않게 막기
                                if(nowCol < 0) nowCol = 0;
                                if(nowCol > col - 1) nowCol = col - 1;
                                if(nowRow < 0) nowRow = 0;
                                if(nowRow > row - 1) nowRow = row - 1;
                                wrapPending = 0; // 커서를 옮겼으니 줄바꿈 대기 취소
                            }

                            // 다음 시퀀스를 위해 초기화
                            promiter[0] = 0;
                            promiterIndex = 0;
                            promiterSave = 0;
                            privateMode = 0;
                            form = 0;
                        }
                        // 그 외 바이트(0x20~0x2F 등)는 무시
                        continue;
                    }

                    /*
                    ESC[3D: 파라미터는 3이고 끝글자는 D "왼쪽으로 3칸"이라는 뜻
                    ESC[5;10H: 파라미터는 5와 10이고, ;로 구분, 끝글자는 H, "5행 10열로"라는 뜻
                    ESC[K: 파라미터가 없다 그러면 기본값(K는 0, A~D는 1)
                    ESC[?2004h: 앞에 붙은 ?는 private 표시, 이게 붙으면 무시
                    */
                    
                    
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
                    // 3) 나머지 중 0x20~0x7E --> 화면에 보여줄 글자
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