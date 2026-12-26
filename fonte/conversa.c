/* Letras da fonte e histórico da conversa, do pchess.c do MSXPi. Separado para
 * os ensaios no PC usarem o mesmo código. */

#define CHAT_LINES 20
#define CHAT_COLS 42
static char chat_log[CHAT_LINES][CHAT_COLS+1];
static uint8_t chat_private[CHAT_LINES];   /* 1: said privately, drawn yellow */
static uint8_t glyph(char ch) {
    if(ch>='a' && ch<='z') ch-=32;
    if(ch>='0' && ch<='9') return 1+ch-'0';
    if(ch>='A' && ch<='Z') return 11+ch-'A';
    if(ch=='-') return 37;
    if(ch==':') return 38;
    if(ch=='+') return 39;
    if(ch=='#') return 40;
    if(ch=='=') return 41;
    if(ch=='(') return 42;
    if(ch==')') return 43;
    if(ch=='.') return 44;
    if(ch=='?') return 45;
    if(ch=='!') return 46;
    if(ch==',') return 47;
    if(ch=='\'') return 48;
    if(ch=='/') return 49;
    return 0;
}
/* Chat scrollback: chat_add() is called by the chat window (the player's own
 * words) and by sala.c (what the opponent says). Rows are 42 characters, the most a 256-pixel line holds. */
static uint8_t chat_rows,chat_new;

static void chat_push(const char *row,uint8_t priv) {
    if(chat_rows==CHAT_LINES) {
        memmove(chat_log[0],chat_log[1],(CHAT_LINES-1)*(CHAT_COLS+1));
        memmove(chat_private,chat_private+1,CHAT_LINES-1);
        chat_rows--;
    }
    chat_new++;
    strncpy(chat_log[chat_rows],row,CHAT_COLS);
    chat_log[chat_rows][CHAT_COLS]=0;
    chat_private[chat_rows]=priv;
    chat_rows++;
}

/* prefix and text wrapped into rows (continuation rows start with two
 * blanks), the way the server wraps. priv rows are drawn in yellow. */
static void chat_add(const char *prefix,const char *text,uint8_t priv) {
    char row[CHAT_COLS+1];
    uint8_t n,first=1;
    while(first || *text) {
        strcpy(row,first?prefix:"  ");
        n=strlen(row);
        while(*text && n<CHAT_COLS) row[n++]=*text++;
        row[n]=0;
        chat_push(row,priv);
        first=0;
    }
}

/* Fold text to what the font can draw, as the server does: upper case, runs
 * of blanks become one, other characters it cannot draw become '?'; at most
 * 100 characters. */
static void chat_clean(char *s) {
    char *out=s,*start=s,c;
    uint8_t space=1;
    for(;(c=*s)!=0 && out-start<100;s++) {
        if(c>='a' && c<='z') c-=32;
        if(c==' ' || c=='\t' || c=='\r' || c=='\n') {
            if(!space) *out++=' ';
            space=1;
            continue;
        }
        if(c<' ' || c==127) continue;
        *out++=glyph(c)?c:'?';
        space=0;
    }
    if(out>start && out[-1]==' ') out--;
    *out=0;
}
