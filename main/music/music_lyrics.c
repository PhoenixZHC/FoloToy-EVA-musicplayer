#include "music_lyrics.h"
#include <ctype.h>
#include <stdbool.h>
#include <string.h>

static const char *timestamp(const char *p, uint32_t *ms)
{
    if(*p++!='[' || !isdigit((unsigned char)*p))return NULL;
    unsigned minutes=0,seconds=0,fraction=0,scale=100;
    while(isdigit((unsigned char)*p)) { if(minutes>1000)return NULL;minutes=minutes*10+(unsigned)(*p++-'0'); }
    if(*p!=':')return NULL;
    ++p;
    if(!isdigit((unsigned char)p[0]) || !isdigit((unsigned char)p[1]))return NULL;
    seconds=(unsigned)(p[0]-'0')*10+(unsigned)(p[1]-'0');p+=2;if(seconds>=60)return NULL;
    if(*p=='.') { ++p;if(!isdigit((unsigned char)*p))return NULL;
        while(isdigit((unsigned char)*p)) { fraction+=(unsigned)(*p++-'0')*scale;scale/=10; } }
    if(*p!=']')return NULL;
    ++p;
    *ms=minutes*60000+seconds*1000+fraction;return p;
}

music_lyrics_kind_t music_lyrics_classify(const char *lrc)
{
    if(!lrc || !lrc[0])return MUSIC_LYRICS_EMPTY;
    if(strstr(lrc,"纯音乐，请欣赏") || strstr(lrc,"没有填词的纯音乐"))return MUSIC_LYRICS_INSTRUMENTAL;
    bool content=false;
    for(const char *p=lrc;*p;) {
        const char *end=strchr(p,'\n');if(!end)end=p+strlen(p);
        const char *text=p,*next;uint32_t ms;
        bool timed=false;
        while((next=timestamp(text,&ms)) && next<=end) { timed=true;text=next; }
        while(text<end && isspace((unsigned char)*text))++text;
        if(timed && text<end)return MUSIC_LYRICS_TIMED;
        if(text<end && *text!='[')content=true;
        p=*end?end+1:end;
    }
    return content?MUSIC_LYRICS_UNTIMED:MUSIC_LYRICS_EMPTY;
}

void music_lyrics_line(const char *lrc, uint32_t elapsed_ms, char *out, size_t capacity)
{
    if(!out || !capacity) return;
    out[0]=0;
    if(!lrc) return;
    bool found=false;uint32_t best=0;const char *chosen=NULL;size_t length=0;
    for(const char *p=lrc;*p;) {
        const char *end=strchr(p,'\n');if(!end)end=p+strlen(p);
        const char *text=p,*next;uint32_t at=0,line_best=0;bool eligible=false;
        while((next=timestamp(text,&at))!=NULL && next<=end) {
            if(at<=elapsed_ms && (!eligible || at>=line_best)) { eligible=true;line_best=at; }
            text=next;
        }
        if(eligible && (!found || line_best>=best)) {
            found=true;best=line_best;chosen=text;length=(size_t)(end-text);
            if(length && text[length-1]=='\r')--length;
        }
        p=*end?end+1:end;
    }
    if(!chosen)return;
    if(length>=capacity) { length=capacity-1;while(length && ((unsigned char)chosen[length]&0xc0)==0x80)--length; }
    memcpy(out,chosen,length);out[length]=0;
}

typedef struct {
    const char *text, *end;
    uint32_t at;
} lyric_span_t;

// 以真实字宽切分，英文优先按词断行。跨行不拆 UTF-8，也不缓存整首歌的排版。
static const char *row_end(const char *start, const char *end, int (*width)(const char *, int)) {
    const char *p = start, *space = NULL;
    int used = 0;
    while (p < end) {
        const char *next = p + 1;
        while (next < end && ((unsigned char)*next & 0xc0) == 0x80) next++;
        if (next - start >= 100) break;
        if (width) {
            char glyph[5] = {0};
            size_t n = next - p;
            if (n > 4) n = 1;
            memcpy(glyph, p, n);
            used += width(glyph, 14);
            if (used > 210 && p != start)
                return space && space - start > (p - start) / 2 ? space : p;
        }
        p = next;
        if (isspace((unsigned char)p[-1])) space = p;
    }
    return p == start && p < end ? p + 1 : p;
}

static unsigned rows_in(lyric_span_t line, int (*width)(const char *, int)) {
    unsigned count = 0;
    if (line.text)
        for (const char *p = line.text; p < line.end; p = row_end(p, line.end, width))
            count++;
    return count;
}

static void copy_row(lyric_span_t line, unsigned index, int (*width)(const char *, int), char *out) {
    if (!line.text) return;
    const char *p = line.text;
    while (p < line.end) {
        const char *end = row_end(p, line.end, width);
        if (!index--) {
            while (end > p && isspace((unsigned char)end[-1])) end--;
            memcpy(out, p, end - p);
            return;
        }
        p = end;
    }
}

void music_lyrics_rows(const char *lrc, uint32_t elapsed, uint32_t duration,
                       int (*width)(const char *, int), char out[3][100]) {
    lyric_span_t prev = {0}, now = {0}, next = {0};
    memset(out, 0, 300);
    if (!lrc) return;
    for (const char *p = lrc; *p;) {
        const char *end = strchr(p, '\n');
        if (!end) end = p + strlen(p);
        const char *text = p, *after;
        uint32_t at;
        while ((after = timestamp(text, &at))) text = after;
        while (text < end && isspace((unsigned char)*text)) text++;
        while (text < end && (after = timestamp(p, &at))) {
            lyric_span_t line = {text, end, at};
            if (at > elapsed) {
                if (!next.text || at <= next.at) next = line;
            } else if (!now.text || at >= now.at) {
                if (at != now.at) prev = now;
                now = line;
            } else if (!prev.text || at >= prev.at) {
                prev = line;
            }
            p = after;
        }
        p = *end ? end + 1 : end;
    }
    unsigned count = rows_in(now, width);
    unsigned finish = next.text ? next.at : duration;
    unsigned part = 0;
    if (count > 1) {
        // LRC 没有句内时间戳，按整句时长平均分给各行。
        unsigned span = finish > now.at ? finish - now.at : count * 3000;
        part = (uint64_t)(elapsed - now.at) * count / span;
        if (part >= count) part = count - 1;
    }
    if (part) copy_row(now, part - 1, width, out[0]);
    else if (prev.text) copy_row(prev, rows_in(prev, width) - 1, width, out[0]);
    copy_row(now, part, width, out[1]);
    if (part + 1 < count) copy_row(now, part + 1, width, out[2]);
    else copy_row(next, 0, width, out[2]);
}

void music_lyrics_window(const char *lrc, uint32_t elapsed, char out[3][100]) {
    music_lyrics_rows(lrc, elapsed, 0, NULL, out);
}
