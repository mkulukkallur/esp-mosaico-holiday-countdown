// SPDX-License-Identifier: Apache-2.0
/* Host tests for holiday_model.c. Build (from this directory):
 *   gcc -std=c11 -Wall -Wextra -I../include -I<cJSON dir> test_holiday_model.c \
 *       ../holiday_model.c <cJSON dir>/cJSON.c -o test_holiday_model
 *   ./test_holiday_model <fixtures dir>
 * Fixtures: Nager.Date responses saved as 2026_US.json, 2027_US.json,
 * 2026_DE.json, 2027_CN.json and Google calendars in.ics, malaysia.ics. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "holiday_model.h"

static int s_fail, s_pass;
#define CHECK(c) do { if (c) { s_pass++; } else { s_fail++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static const char *s_dir;

static char *load(const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", s_dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) {
        printf("missing fixture %s\n", path);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1);
    fread(b, 1, (size_t)n, f);
    b[n] = '\0';
    fclose(f);
    return b;
}

static hc_list_t s_list;

static const hc_holiday_t *find(const char *name)
{
    for (int i = 0; i < s_list.count; i++) {
        if (strstr(s_list.items[i].name, name)) {
            return &s_list.items[i];
        }
    }
    return NULL;
}

static void test_us(void)
{
    memset(&s_list, 0, sizeof(s_list));
    char *a = load("2026_US.json"), *b = load("2027_US.json");
    CHECK(hc_parse_nager(a, "US-NJ", &s_list) > 8);
    CHECK(hc_parse_nager(b, "US-NJ", &s_list) > 8);
    hc_normalize(&s_list);
    int i = hc_next(&s_list, 2026, 12, 19);
    CHECK(i >= 0 && strcmp(s_list.items[i].name, "Christmas Day") == 0);
    CHECK(s_list.items[i].month == 12 && s_list.items[i].day == 25);
    /* The day itself counts as "next". */
    CHECK(hc_next(&s_list, 2026, 12, 25) == i);
    CHECK(strcmp(s_list.items[i + 1].name, "New Year's Day") == 0);
    /* Good Friday is only in some states (CT, NJ, ...): kept for New Jersey. */
    const hc_holiday_t *gf = find("Good Friday");
    CHECK(gf != NULL);
    memset(&s_list, 0, sizeof(s_list));
    hc_parse_nager(b, "US-CA", &s_list);
    CHECK(find("Good Friday") == NULL);
    memset(&s_list, 0, sizeof(s_list));
    hc_parse_nager(b, "", &s_list);
    CHECK(find("Good Friday") == NULL && find("Independence Day") != NULL);
    CHECK(hc_parse_nager("{}", "", &s_list) == -1);
    CHECK(hc_parse_nager("not json", "", &s_list) == -1);
    free(a);
    free(b);
}

static void test_de_cn(void)
{
    memset(&s_list, 0, sizeof(s_list));
    char *a = load("2026_DE.json");
    hc_parse_nager(a, "DE-BY", &s_list);
    CHECK(find("Epiphany") != NULL);
    memset(&s_list, 0, sizeof(s_list));
    hc_parse_nager(a, "DE-BE", &s_list);
    CHECK(find("Epiphany") == NULL && find("Women") != NULL);
    free(a);
    memset(&s_list, 0, sizeof(s_list));
    char *c = load("2027_CN.json");
    CHECK(hc_parse_nager(c, "", &s_list) >= 5);
    hc_normalize(&s_list);
    int i = hc_next(&s_list, 2027, 1, 2);
    CHECK(i >= 0 && strstr(s_list.items[i].name, "Spring Festival") != NULL);
    CHECK(hc_theme_for(s_list.items[i].name) == HC_THEME_LANTERNS);
    free(c);
}

static void test_ics(void)
{
    memset(&s_list, 0, sizeof(s_list));
    char *in = load("in.ics");
    CHECK(hc_parse_ics(in, "", &s_list) > 100);
    hc_normalize(&s_list);
    int i = hc_next(&s_list, 2026, 12, 19);
    CHECK(i >= 0 && strcmp(s_list.items[i].name, "Christmas") == 0);
    int r = hc_next(&s_list, 2027, 1, 2);
    CHECK(r >= 0 && strcmp(s_list.items[r].name, "Republic Day") == 0 && s_list.items[r].day == 26);
    /* "(tentative)" is dropped from names. */
    for (int k = 0; k < s_list.count; k++) {
        CHECK(strstr(s_list.items[k].name, "tentative") == NULL);
    }
    free(in);

    char *my = load("malaysia.ics");
    memset(&s_list, 0, sizeof(s_list));
    int national = hc_parse_ics(my, "", &s_list);
    memset(&s_list, 0, sizeof(s_list));
    int sabah = hc_parse_ics(my, "Sabah", &s_list);
    CHECK(national > 50 && sabah > national);
    free(my);

    CHECK(hc_parse_ics("hello", "", &s_list) == -1);
    const char *folded = "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nDTSTART;VALUE=DATE:20270301\r\n"
                         "DESCRIPTION:Public holiday\r\nSUMMARY:A very long holiday\r\n  name\\, folded\r\n"
                         "END:VEVENT\r\nBEGIN:VEVENT\r\nDTSTART;VALUE=DATE:20270302\r\n"
                         "DESCRIPTION:Observance\r\nSUMMARY:Not public\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
    memset(&s_list, 0, sizeof(s_list));
    CHECK(hc_parse_ics(folded, "", &s_list) == 1);
    CHECK(strcmp(s_list.items[0].name, "A very long holiday name, folded") == 0);
}

static void test_merge(void)
{
    memset(&s_list, 0, sizeof(s_list));
    const char *j = "[{\"date\":\"2027-05-02\",\"name\":\"B Day\",\"global\":true,\"types\":[\"Public\"]},"
                    "{\"date\":\"2027-05-01\",\"name\":\"A Day\",\"global\":true,\"types\":[\"Public\"]},"
                    "{\"date\":\"2027-05-01\",\"name\":\"C Day\",\"global\":true,\"types\":[\"Public\"]},"
                    "{\"date\":\"2027-05-01\",\"name\":\"A Day\",\"global\":true,\"types\":[\"Public\"]},"
                    "{\"date\":\"2027-05-03\",\"name\":\"Bank only\",\"global\":true,\"types\":[\"Bank\"]}]";
    CHECK(hc_parse_nager(j, "", &s_list) == 4);
    hc_normalize(&s_list);
    CHECK(s_list.count == 2);
    CHECK(strcmp(s_list.items[0].name, "A Day & C Day") == 0 || strcmp(s_list.items[0].name, "C Day & A Day") == 0);
    CHECK(hc_next(&s_list, 2027, 5, 3) == -1);
    /* Only non-Public types: kept rather than showing nothing. */
    memset(&s_list, 0, sizeof(s_list));
    CHECK(hc_parse_nager("[{\"date\":\"2027-05-03\",\"name\":\"Opt\",\"global\":true,\"types\":[\"Optional\"]}]",
                         "", &s_list) == 1);
}

static void test_theme_greeting(void)
{
    char g[96];
    struct {
        const char *name, *greet;
        hc_theme_t theme;
    } cases[] = {
        {"Christmas Day", "Merry Christmas!", HC_THEME_SNOW},
        {"New Year's Day", "Happy New Year!", HC_THEME_FIREWORKS},
        {"Chinese New Year (Spring Festival)", "Happy Lunar New Year!", HC_THEME_LANTERNS},
        {"Lunar New Year", "Happy Lunar New Year!", HC_THEME_LANTERNS},
        {"Independence Day", "Happy Independence Day!", HC_THEME_FIREWORKS},
        {"Republic Day", "Happy Republic Day!", HC_THEME_FIREWORKS},
        {"Thanksgiving Day", "Happy Thanksgiving Day!", HC_THEME_LEAVES},
        {"Diwali/Deepavali", "Happy Diwali/Deepavali!", HC_THEME_LAMPS},
        {"Holi", "Happy Holi!", HC_THEME_COLORS},
        {"Eid al-Fitr", "Eid Mubarak!", HC_THEME_CRESCENT},
        {"Ramzan Id", "Eid Mubarak!", HC_THEME_CRESCENT},
        {"Memorial Day", "Memorial Day", HC_THEME_STARS},
        {"Good Friday", "Good Friday", HC_THEME_STARS},
        {"Easter Monday", "Happy Easter Monday!", HC_THEME_EGGS},
        {"Labour Day", "Happy Labour Day!", HC_THEME_CONFETTI},
        {"Early May Bank Holiday", "Happy Early May Bank Holiday!", HC_THEME_CONFETTI},
        {"International Women's Day", "Happy International Women's Day!", HC_THEME_HEARTS},
        {"Israel Independence Day", "Happy Israel Independence Day!", HC_THEME_FIREWORKS},
        {"Christmas Day & Boxing Day", "Merry Christmas!", HC_THEME_SNOW},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        hc_greeting(cases[i].name, g, sizeof(g));
        if (strcmp(g, cases[i].greet) != 0 || hc_theme_for(cases[i].name) != cases[i].theme) {
            printf("FAIL %s -> \"%s\" theme %d\n", cases[i].name, g, hc_theme_for(cases[i].name));
            s_fail++;
        } else {
            s_pass++;
        }
    }
}

static void test_countdown(void)
{
    hc_countdown_t c = hc_countdown(0);
    CHECK(c.show == HC_SHOW_TODAY);
    c = hc_countdown(-5);
    CHECK(c.show == HC_SHOW_TODAY);
    c = hc_countdown(1);
    CHECK(c.show == HC_SHOW_MINUTES && c.value == 1);
    c = hc_countdown(59 * 60);
    CHECK(c.show == HC_SHOW_MINUTES && c.value == 59);
    c = hc_countdown(59 * 60 + 1);
    CHECK(c.show == HC_SHOW_HOURS && c.value == 1);
    c = hc_countdown(13 * 3600 + 20 * 60);
    CHECK(c.show == HC_SHOW_HOURS && c.value == 14);
    c = hc_countdown(24 * 3600);
    CHECK(c.show == HC_SHOW_DAYS && c.value == 1 && c.sub_h == 0 && c.sub_m == 0);
    c = hc_countdown(5 * 86400 + 14 * 3600 + 31 * 60 + 10);
    CHECK(c.show == HC_SHOW_DAYS && c.value == 5 && c.sub_h == 14 && c.sub_m == 32);
}

static void test_calendar_ids(void)
{
    CHECK(strcmp(hc_google_calendar("IN"), "en.indian") == 0);
    CHECK(strcmp(hc_google_calendar("ae"), "en.ae") == 0);
    CHECK(hc_google_calendar("USA") == NULL && hc_google_calendar(NULL) == NULL);
}

int main(int argc, char **argv)
{
    s_dir = argc > 1 ? argv[1] : "fixtures";
    test_us();
    test_de_cn();
    test_ics();
    test_merge();
    test_theme_greeting();
    test_countdown();
    test_calendar_ids();
    printf("%d passed, %d failed\n", s_pass, s_fail);
    return s_fail ? 1 : 0;
}
