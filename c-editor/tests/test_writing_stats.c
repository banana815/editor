#include "writing_stats.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check(const char *text, size_t length, size_t characters, size_t words,
                  size_t paragraphs, size_t minutes) {
    CeWritingStats result = ce_writing_stats(text, length);
    assert(result.characters == characters);
    assert(result.words == words);
    assert(result.paragraphs == paragraphs);
    assert(result.reading_minutes == minutes);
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
