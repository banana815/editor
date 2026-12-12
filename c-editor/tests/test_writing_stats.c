#include "writing_stats.h"
#include "utf8proc.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check(const char *text, size_t length, size_t characters, size_t words,
                  size_t paragraphs, size_t minutes) {
    CeWritingStats result = ce_writing_stats(text, length);
    assert(result.characters == characters);
    assert(ce_writing_characters(text,length) == characters);
    assert(result.words == words);
    assert(result.paragraphs == paragraphs);
    assert(result.reading_minutes == minutes);
}

/* Check every caret position, including joins and the paragraph end. Prefix
 * and suffix belong to other paragraphs and must never enter the result. */
static void sentences(const char *const *parts, size_t count) {
    char text[1000] = "上一段。\n";
    size_t bounds[12], start = strlen(text), end = start;
    assert(count && count < sizeof bounds / sizeof *bounds);
    for (size_t i = 0; i < count; ++i) {
        bounds[i] = end;
        size_t n = strlen(parts[i]);
        assert(n < sizeof text - end - 16);
        memcpy(text + end,parts[i],n);
        end += n;
    }
    bounds[count] = end;
    memcpy(text + end,"\n下段。",sizeof "\n下段。");
    for (size_t caret = start, which = 0; caret <= end; ++caret) {
        if (which + 1 < count && caret == bounds[which + 1]) ++which;
        size_t first = 123, last = 456;
        if (caret < end && ((unsigned char)text[caret] & 0xc0) == 0x80) {
            assert(!ce_sentence_range(text,start,end,caret,&first,&last));
            assert(first == 123 && last == 456);
        } else {
            assert(ce_sentence_range(text,start,end,caret,&first,&last));
            if (first != bounds[which] || last != bounds[which+1])
                fprintf(stderr,"Sentence [%s], caret %zu: got [%zu,%zu), expected [%zu,%zu)\n",
                        parts[which],caret,first,last,bounds[which],bounds[which+1]);
            assert(first == bounds[which] && last == bounds[which + 1]);
        }
    }
}

/* A sentence's assigned caret range can include whitespace on either edge.
 * Check that every valid caret in that range selects precisely the content. */
static void rewrites(const char *before, const char *leading, const char *content,
                     const char *trailing, const char *after) {
    char text[512];
    const char *outside = "段外。\n";
    int written = snprintf(text,sizeof text,"%s%s%s%s%s%s\n下一段",outside,before,leading,content,trailing,after);
    assert(written >= 0 && (size_t)written < sizeof text);
    size_t start = strlen(outside), begin = start + strlen(before);
    size_t expected = begin + strlen(leading), stop = expected + strlen(content);
    size_t boundary = stop + strlen(trailing), end = boundary + strlen(after);
    for (size_t caret = begin; caret < boundary || (caret == boundary && boundary == end); ++caret) {
        size_t first = 111, last = 222;
        bool valid = caret == end || ((unsigned char)text[caret] & 0xc0) != 0x80;
        if (!valid || !*content) {
            assert(!ce_sentence_selection(text,start,end,caret,&first,&last) && first == 111 && last == 222);
        } else {
            assert(ce_sentence_selection(text,start,end,caret,&first,&last) && first == expected && last == stop);
        }
    }
}

static void check_sentence_selection(void) {
    rewrites("", "　 ", "“雾浓了！”", "", "  下一句。");
    rewrites("First?", "\t ", "Dr. Li paid 3.14.", "", " Next.");
    rewrites("甲。", "　", "？！", "", " 乙。");
    rewrites("上句！", " ", "👩‍💻读到省略号……」", "　\t", "");
    rewrites("", "\t", "没有标点的 café", " 　 ", "");
    rewrites("", "", "", "", "");
    rewrites("", "　 \t", "", "", "");
    size_t first = 11, last = 22;
    assert(!ce_sentence_selection("x",0,1,2,&first,&last) && first == 11 && last == 22);
}

static void check_sentences(void) {
    const char *chinese[] = {"  「海上🌊？！』」", "下雨。", "　等一等……", "👩‍💻出发！"};
    const char *closing[] = {"“真的！”。", "〔回来了？〕", "  她点头。  "};
    const char *english[] = {"Dr. Li met J. K. Reed in the U.S. office.",
                             "  She paid $.75 and 3.14, e.g. for coffee.",
                             " Call https://maps.example.org/a.b?q=x.y.",
                             " Final note..."};
    const char *mixed[] = {"《回声》第一章。", " Prof. Harris read v2.0 aloud!", "\t「👋你好？」", "再见"};
    const char *abbrev[] = {"See Fig. 2 and No. 3 for pens, paper, etc. from home.",
                            " Pack forks, etc.", " Next page."};
    const char *whitespace[] = {" \t　 "}, *empty[] = {""}, *fragment[] = {"unfinished 🌊"};
    sentences(chinese,4); sentences(closing,3); sentences(english,4); sentences(mixed,4); sentences(abbrev,3);
    sentences(whitespace,1); sentences(empty,1); sentences(fragment,1);
    /* Far from the paragraph start, a URL's internal punctuation is not a
     * safe place to restart. Runs of closers and trailing spaces still
     * belong to the same sentence as in a short paragraph. */
    char opening[321]; memset(opening,'x',sizeof opening-2);
    opening[sizeof opening-2]='!'; opening[sizeof opening-1]=0;
    const char *url="Visit https://place/a?b!x/y and www.example.org?q here.";
    const char *long_parts[]={opening,"  Dr. Lin paid 3.14。",url,"　「散会了？！」。　 "};
    sentences(long_parts,4);
    rewrites(opening,"　",url,"","　下一句。");
    rewrites(opening," ","Read No. 3…」。", "　\t","");
    const char bounded[] = {'a','!','b'};
    size_t first = 0, last = 77;
    assert(ce_sentence_range(bounded,0,3,3,&first,&last) && first == 2 && last == 3);
    assert(!ce_sentence_range(bounded,2,3,1,&first,&last) && first == 2 && last == 3);
    assert(!ce_sentence_range(bounded,1,0,1,&first,&last) && first == 2 && last == 3);
    assert(!ce_sentence_range(NULL,0,0,0,&first,&last));
    assert(!ce_sentence_range(bounded,0,3,0,NULL,&last));
    assert(!ce_sentence_range(bounded,0,3,0,&first,&first));
}

static void check_all(void) {
    check_sentences();
    check_sentence_selection();
    for (utf8proc_int32_t cp = 0; cp <= 0x10ffff; ++cp) {
        if (cp >= 0xd800 && cp <= 0xdfff) continue;
        utf8proc_uint8_t bytes[4];
        size_t n = (size_t)utf8proc_encode_char(cp,bytes);
        assert(ce_writing_characters((const char *)bytes,n) == ce_writing_stats((const char *)bytes,n).characters);
    }
}
static void test_sentence_ranges(void) {
    const char *parts[]={"🙂One.", " Two!", " Three?", "四。", "五！", "六？", "七……」",
                         " Eight;", "九；", " 「十！？”》\")", " unfinished 字"};
    char block[256]="";
    for(size_t i=0;i<sizeof parts/sizeof *parts;i++) strcat(block,parts[i]);
    size_t length=strlen(block),offset=0,start,end;
    for(size_t i=0;i<sizeof parts/sizeof *parts;i++) {
        size_t next=offset+strlen(parts[i]);
        for(size_t caret=offset;caret<next;caret++) {
            assert(ce_writing_sentence_range(block,length,caret,&start,&end));
            assert(start==offset && end==next);
        }
        offset=next;
    }
    assert(ce_writing_sentence_range(block,length,length,&start,&end));
    assert(start==length-strlen(parts[10]) && end==length);
    const char *bounded="末句。  next block";
    length=strlen("末句。  ");
    assert(ce_writing_sentence_range(bounded,length,length,&start,&end) && start==0 && end==length);
    assert(ce_writing_sentence_range("",0,0,&start,&end) && start==0 && end==0);
    assert(!ce_writing_sentence_range(block,1,2,&start,&end));
}

static void test_goals(void) {
    CeWritingStats stats={.characters=75,.words=12,.reading_minutes=1};
    CeGoalProgress p=ce_writing_goal_progress(&stats,0,CE_GOAL_UNIT_CHARS,CE_GOAL_MODE_AT_LEAST,0,0);
    assert(p.state==CE_GOAL_STATE_NONE && p.target==0 && p.percent==0 && p.days_remaining==-1 && !p.daily_needed);
    p=ce_writing_goal_progress(&stats,100,CE_GOAL_UNIT_CHARS,CE_GOAL_MODE_AT_LEAST,4*86400,86400+86399);
    assert(p.current==75 && p.target==100 && p.percent==75 && p.state==CE_GOAL_STATE_IN_PROGRESS);
    assert(p.days_remaining==3 && p.daily_needed==9);
    p=ce_writing_goal_progress(&stats,12,CE_GOAL_UNIT_WORDS,CE_GOAL_MODE_AT_LEAST,86401,172800);
    assert(p.state==CE_GOAL_STATE_MET && p.current==12 && p.percent==100 && p.days_remaining==0 && !p.daily_needed);
    p=ce_writing_goal_progress(&stats,2,CE_GOAL_UNIT_MINUTES,CE_GOAL_MODE_AT_LEAST,86399,1);
    assert(p.current==1 && p.percent==50 && p.days_remaining==0 && p.daily_needed==1);
    p=ce_writing_goal_progress(&stats,2,CE_GOAL_UNIT_MINUTES,CE_GOAL_MODE_ABOUT,86400,86399);
    assert(p.state==CE_GOAL_STATE_MET && p.days_remaining==1 && p.daily_needed==0); /* minimum tolerance */
    const size_t values[]={89,90,100,110,111};
    const CeGoalState states[]={CE_GOAL_STATE_IN_PROGRESS,CE_GOAL_STATE_MET,CE_GOAL_STATE_MET,CE_GOAL_STATE_MET,CE_GOAL_STATE_OVER_LIMIT};
    for(size_t i=0;i<5;i++) {
        stats.words=values[i];
        p=ce_writing_goal_progress(&stats,100,CE_GOAL_UNIT_WORDS,CE_GOAL_MODE_ABOUT,86400,0);
        assert(p.state==states[i] && p.percent==values[i] && p.daily_needed==(i==0?11u:0u));
        p=ce_writing_goal_progress(&stats,100,CE_GOAL_UNIT_WORDS,CE_GOAL_MODE_AT_MOST,86400,0);
        assert(p.state==(values[i]<=100?CE_GOAL_STATE_MET:CE_GOAL_STATE_OVER_LIMIT) && !p.daily_needed);
    }
    stats.characters=SIZE_MAX-1;
    p=ce_writing_goal_progress(&stats,SIZE_MAX,CE_GOAL_UNIT_CHARS,CE_GOAL_MODE_AT_LEAST,INT64_MAX,INT64_MIN);
    assert(p.percent==99 && p.days_remaining>0 && p.daily_needed==1);
    p=ce_writing_goal_progress(&stats,SIZE_MAX,CE_GOAL_UNIT_CHARS,CE_GOAL_MODE_ABOUT,0,0);
    assert(p.state==CE_GOAL_STATE_MET && p.percent==99);
    p=ce_writing_goal_progress(&stats,1,CE_GOAL_UNIT_CHARS,CE_GOAL_MODE_AT_LEAST,0,0);
    assert(p.state==CE_GOAL_STATE_MET && p.percent==1000);
    p=ce_writing_goal_progress(NULL,SIZE_MAX,CE_GOAL_UNIT_CHARS,CE_GOAL_MODE_AT_LEAST,2*86400,0);
    assert(p.current==0 && p.percent==0 && p.daily_needed==SIZE_MAX/2+1);
    p=ce_writing_goal_progress(NULL,20,CE_GOAL_UNIT_WORDS,CE_GOAL_MODE_AT_LEAST,1,-1);
    assert(p.days_remaining==1 && p.daily_needed==20);
}

int main(void) {
    check_all();
    test_sentence_ranges();
    test_goals();
    check(NULL, 100, 0, 0, 0, 0);
    check("", 0, 0, 0, 0, 0);
    const char *blank = " \t\r\n\v\f\xC2\xA0\xE3\x80\x80\xEF\xBF\xBC";
    check(blank, strlen(blank), 0, 0, 0, 0);
    const char *mixed = "Hello, 世界！\n\nWrite a blog.\r\n你好 SDL3";
    check(mixed, strlen(mixed), 26, 9, 3, 1);
    const char *unicode = "café café\xCC\x81 中文かな한글🙂";
    check(unicode, strlen(unicode), 16, 8, 1, 1);
    const char *emoji = "👩‍💻 🙂\xEF\xB8\x8F\n！？";
    check(emoji, strlen(emoji), 6, 0, 2, 0);
    const char *objects = "one\xEF\xBF\xBCtwo\n\xEF\xBF\xBC\nthree";
    check(objects, strlen(objects), 11, 3, 2, 1);
    const char *separators = "one—two，three\xE2\x80\xA8\xE2\x80\xA9四";
    check(separators, strlen(separators), 14, 4, 2, 1);
    const char *controls = "ab\xE2\x80\x8D" "cd\xE2\x80\xAE" "ef\xEF\xBB\xBF";
    check(controls, strlen(controls), 6, 1, 1, 1);
    const char *range = "before 中文 after";
    check(range + 7, 6, 2, 2, 1, 1);
    check(range + 8, 5, 1, 1, 1, 1);
    check(range + 7, 5, 1, 1, 1, 1);
    const char bounded[] = {'a', 'b', 'c', 'd'};
    check(bounded, 3, 3, 1, 1, 1);
    const char invalid[] = "a\xC0\xAF" "b\xED\xA0\x80" "c\xF4\x90\x80\x80" "d\xE4";
    check(invalid, sizeof invalid - 1, 4, 4, 1, 1);
    char long_text[403];
    for (size_t i = 0; i < 201; ++i) { long_text[2*i] = 'a'; long_text[2*i+1] = ' '; }
    check(long_text, 398, 199, 199, 1, 1);
    check(long_text, 400, 200, 200, 1, 1);
    check(long_text, 402, 201, 201, 1, 2);
    puts("writing statistics tests passed");
    return 0;
}
