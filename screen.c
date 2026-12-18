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
#include <ft2build.h>
#include FT_FREETYPE_H

int main(void){

    typedef struct Color{unsigned char r,g,b;} Color;
    
    typedef struct gridSetting{
        unsigned char str;
        Color fg;
        Color bg;
        bool reverse;
    } gridSetting;


    int col = 24;
    int row = 80;
    struct gridSetting grid[col][row];

    FT_Library lib;
    FT_Face face;

    FT_Init_FreeType(&lib);
    FT_New_Face(lib, "fonts/Menlo.ttc", 0,&face);
    FT_Set_Pixel_Sizes(face, 0, 16);

    face->glyph->advance.x >> 6;
    face->size->metrics.height >> 6;
    face->size->metrics.ascender >> 6;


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

    int cellW;
    int cellH;
    int baseline;

    FT_Load_Char(face, 'M', FT_LOAD_RENDER);
    cellW = face->glyph->advance.x >> 6;
    cellH = face->size->metrics.height >> 6;
    baseline = face->size->metrics.ascender >> 6;

    if(!SDL_Init(SDL_INIT_VIDEO)){
        printf("초기화 문제");
        return 0;
    }

    if(!SDL_CreateWindowAndRenderer("mutty", row * cellW, col * cellH, 0, &window, &render)){
        printf("만드는것 문제");
        return 0;
    }

    SDL_Texture* tex[128] = {NULL};
    int left[128]; 
    int top[128]; 
    int w[128];
    int h[128];

    int textureIndex = 0;
    int rgbaIndex = 0;
    

    for(int c = 0x20; c<=0x7E; c++){
        // 1. FreeType은 성공 시 0을 반환
        if (FT_Load_Char(face, c, FT_LOAD_RENDER) != 0) {
            continue;
        }
        FT_Bitmap* bmp = &face->glyph->bitmap;
        left[c] = face->glyph->bitmap_left;
        top[c]  = face->glyph->bitmap_top;
        w[c]    = bmp->width;
        h[c]    = bmp->rows;

        if(w[c] == 0){
            tex[c] = NULL;
            continue;
        } else{
            tex[c] = SDL_CreateTexture(render, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w[c], h[c]); 

            unsigned char rgb[w[c] * h[c] * 4];
            

            for(int i = 0; i<=h[c]-1; i++){
                for(int j = 0; j<=w[c]-1; j++){
                    int pitch = bmp->pitch;
                    unsigned char a = bmp->buffer[i * pitch + j];

                    rgb[(i*w[c] + j)*4 + 0] = 0xFF;
                    rgb[(i*w[c] + j)*4 + 1] = 0xFF;
                    rgb[(i*w[c] + j)*4 + 2] = 0xFF;
                    rgb[(i*w[c] + j)*4 + 3] = a;
                }
            }


            SDL_UpdateTexture(tex[c], NULL, rgb, w[c]*4);
            SDL_SetTextureBlendMode(tex[c], SDL_BLENDMODE_BLEND);
        }
    }


    SDL_StartTextInput(window);
    SDL_Event sdl_event;
    int running = 1;
    for(int i = 0; i< col; i++){
        for(int j = 0; j < row; j++){
            grid[i][j] = (struct gridSetting){' ', 0xFF,0xFF,0xFF, 0x00, 0x00, 0x00, false};
        }
    }

    char buffer[4096];
    int index = 0;
    int form = 0;
    int promiter[16];
    int promiterSave = 0;
    int promiterIndex = 0;
    int privateMode = 0;

    Color curFg;
    Color curBg;
    bool curReverse = false;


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
                            int p2 = (promiterIndex > 2) ? promiter[2] : 0;// 세 번째 파라미터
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
                                                grid[y][x] = (struct gridSetting){' ', 0xFF,0xFF,0xFF, 0x00, 0x00, 0x00, false};
                                            }
                                        }
                                    } else if(p0 == 1){ // 화면 처음부터 커서까지
                                        for(int y = 0; y <= nowCol; y++){
                                            int end = (y == nowCol) ? nowRow : row - 1;
                                            for(int x = 0; x <= end; x++){
                                                grid[y][x] = (struct gridSetting){' ', 0xFF,0xFF,0xFF, 0x00, 0x00, 0x00, false};
                                            }
                                        }
                                    } else if(p0 == 2){ // 화면 전체
                                        for(int y = 0; y < col; y++){
                                            for(int x = 0; x < row; x++){
                                                grid[y][x] = (struct gridSetting){' ', 0xFF,0xFF,0xFF, 0x00, 0x00, 0x00, false};
                                            }
                                        }
                                    } // 3(스크롤백 지우기)은 무시
                                    break;
                                case 'K':
                                    if(p0 == 0){ // 커서부터 줄 끝까지
                                        for(int x = nowRow; x < row; x++) grid[nowCol][x] = (struct gridSetting){' ', 0xFF,0xFF,0xFF, 0x00, 0x00, 0x00, false};
                                    } else if(p0 == 1){ // 줄 처음부터 커서까지
                                        for(int x = 0; x <= nowRow; x++) grid[nowCol][x] = (struct gridSetting){' ', 0xFF,0xFF,0xFF, 0x00, 0x00, 0x00, false};
                                    } else if(p0 == 2){ // 줄 전체
                                        for(int x = 0; x < row; x++) grid[nowCol][x] = (struct gridSetting){' ', 0xFF,0xFF,0xFF, 0x00, 0x00, 0x00, false};
                                    }
                                    break;
                                case 'm':
                                    if(n == 0){ // 변수명 curFg, curBg, curReverse 
                                        curFg.r = 0xFF;
                                        curFg.g = 0xFF;
                                        curFg.b = 0xFF;

                                        curBg.r = 0x00;
                                        curBg.g = 0x00;
                                        curBg.b = 0x00;
                                        curReverse = false;
                                    }
                                default: // 나머지는 무시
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
                    ESC[31m: m의 파라미터 (한 시퀀스에 여러 개가 올 수 있어서 promiter를 전부 돔. ESC[m처럼 비어 있으면 0)
                    0: 전부 기본값(글자 흰색, 배경 검정, 반전 끔)
                    7: 반전 켜기, 27: 반전 끄기
                    30~37: 글자색 0~7번, 39: 기본 글자색
                    40~47: 배경색 0~7번, 49: 기본 배경색
                    90~97, 100~107: 밝은 색 8~15번
                    38;5;n / 48;5;n: 256색 중 n번 (파라미터를 3개 소비)
                    38;2;r;g;b / 48;2;r;g;b: RGB 직접 지정 (5개 소비)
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
                        grid[nowCol][nowRow] = (struct gridSetting){c, 0xFF,0xFF,0xFF, 0x00, 0x00, 0x00, false};
                        if(nowRow == row - 1){
                            wrapPending = 1;
                        } else {
                            nowRow++;
                        }
                    }

                    
                    // 4) 스크롤
                    if(nowCol >= col){
                        for(int j = 1; j<col; j++){
                            memmove(grid[j-1], grid[j], row * sizeof(struct gridSetting));
                            if(j == col-1){
                                for(int su = 0; su<row; su++){
                                    grid[j][su] = (struct gridSetting){' ', 0xFF,0xFF,0xFF, 0x00, 0x00, 0x00, false};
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
        for(int y = 0; y<=col-1; y++){
            for(int x = 0; x<=row-1; x++){



                unsigned char ch = grid[y][x].str;
                if(tex[ch] == NULL){
                    continue;
                }
                SDL_FRect dst = { x*cellW + left[ch], y*cellH + baseline - top[ch], w[ch], h[ch]};
                SDL_RenderTexture(render, tex[ch], NULL, &dst);
            }
        }

        // Cell cell = grid[y][x];

        // reverse: 1이면 글자색과 배경색을 서로 바꿔서 씀
        // Color fg = cell.rev ? cell.bg : cell.fg;
        // Color bg = cell.rev ? cell.fg : cell.bg;

        // 배경색: 칸 하나 크기의 사각형을 bg색으로 채움
        // SDL_FRect cellRect = { x * cellW, y * cellH, cellW, cellH };
        // SDL_SetRenderDrawColor(render, bg.r, bg.g, bg.b, 255);
        // SDL_RenderFillRect(render, &cellRect);

        // 글자색: 흰색 텍스처에 fg색을 곱해서 그 색으로 그려짐
        // unsigned char ch = cell.ch;
        // if(tex[ch] != NULL){
        //     SDL_SetTextureColorMod(tex[ch], fg.r, fg.g, fg.b);
        //     SDL_FRect dst = { x*cellW + left[ch], y*cellH + baseline - top[ch], w[ch], h[ch] };
        //     SDL_RenderTexture(render, tex[ch], NULL, &dst);
        // }



        SDL_RenderPresent(render);
            
        SDL_Delay(16);
    }
    tcsetattr(0, TCSANOW, &ter);
    close(master_fd);
    SDL_Quit();
}