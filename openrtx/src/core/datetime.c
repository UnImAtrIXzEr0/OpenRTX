/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/datetime.h"
#include <stdlib.h>
#include <time.h>

static const int DAYS_IN_MONTH[12] =
{ 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

#define _DAYS_IN_MONTH(x) ((x == 2) ? days_in_feb : DAYS_IN_MONTH[x - 1])

/**
 * \internal
 * Return the number of days in a year by checking wheter the current year is
 * a leap one or not.
 *
 * @param year: current year, ranging from 0 to 99.
 * @return number of days in the year.
 */
static inline uint16_t daysInYear(uint16_t year)
{
    year += 2000;
    if( ((year % 4) == 0) && (((year % 100) != 0) || ((year % 400) == 0)))
    {
        return 366;
    }

    return 365;
}



datetime_t utcToLocalTime(const datetime_t utc_time, const int8_t timezone)
{
    datetime_t local_time = utc_time;

    local_time.hour   += (timezone / 2);
    local_time.minute += (timezone % 2) * 30;
    realignTimeInfo(&local_time);

    return local_time;
}

datetime_t localTimeToUtc(const datetime_t local_time, const int8_t timezone)
{
    datetime_t utc_time = local_time;

    utc_time.minute -= (timezone % 2) * 30;
    utc_time.hour   -= (timezone / 2);
    realignTimeInfo(&utc_time);

    return utc_time;
}

/*
 * Function borrowed from newlib implementation of mktime, see
 * https://github.com/bminor/newlib/blob/master/newlib/libc/time/mktime.c
 *
 * Slightly modified to remove the _DAYS_IN_YEAR macro and to handle month
 * with range 1-12 instead of 0-11.
 */
void realignTimeInfo(datetime_t *time)
{
    div_t res;
    int days_in_feb = 28;

    if((time->second < 0) || (time->second > 59))
    {
        res = div(time->second, 60);
        time->minute += res.quot;

        if ((time->second = res.rem) < 0)
        {
            time->second += 60;
            time->minute -= 1;
        }
    }

    if((time->minute < 0) || (time->minute > 59))
    {
        res = div(time->minute, 60);
        time->hour += res.quot;

        if((time->minute = res.rem) < 0)
        {
            time->minute += 60;
            time->hour   -= 1;
        }
    }

    if((time->hour < 0) || (time->hour > 23))
    {
        res = div(time->hour, 24);
        time->date += res.quot;

        if((time->hour = res.rem) < 0)
        {
            time->hour += 24;
            time->date -= 1;
        }
    }

    if((time->month < 0) || (time->month > 12))
    {
        res = div (time->month, 12);
        time->year += res.quot;

        if((time->month = res.rem) < 0)
        {
            time->month += 12;
            time->year  -= 1;
        }
    }

    if(daysInYear(time->year) == 366)
        days_in_feb = 29;

    if(time->date <= 0)
    {
        while(time->date <= 0)
        {
            time->month -= 1;
            if(time->month == -1)
            {
                time->year -= 1;
                time->month = 12;
                days_in_feb = ((daysInYear(time->year) == 366) ? 29 : 28);
            }

            time->date += _DAYS_IN_MONTH (time->month);
        }
    }
    else
    {
        while(time->date > _DAYS_IN_MONTH (time->month))
        {
            time->date  -= _DAYS_IN_MONTH (time->month);
            time->month += 1;
            if (time->month > 12)
            {
                time->year += 1;
                time->month = 1;
                days_in_feb = ((daysInYear (time->year) == 366) ? 29 : 28);
            }
        }
    }
}

#define SECONDS_PER_DAY 86400UL

static uint16_t daysInMonth(uint8_t month, uint8_t year)
{
    if ((month == 2) && (daysInYear(year) == 366))
        return 29;

    return DAYS_IN_MONTH[month - 1];
}

uint32_t datetime_toSeconds(datetime_t t)
{
    uint32_t days = 0;

    for (uint8_t y = 0; y < t.year; y++)
        days += daysInYear(y);

    for (uint8_t m = 1; m < t.month; m++)
        days += daysInMonth(m, t.year);

    days += t.date - 1;

    return (days * SECONDS_PER_DAY) + (t.hour * 3600UL) + (t.minute * 60UL)
         + t.second;
}

datetime_t datetime_fromSeconds(uint32_t s)
{
    datetime_t t;
    uint32_t days = s / SECONDS_PER_DAY;
    uint32_t rest = s % SECONDS_PER_DAY;

    t.hour = rest / 3600;
    t.minute = (rest % 3600) / 60;
    t.second = rest % 60;
    t.day = ((days + 5) % 7) + 1; // 2000-01-01 was a Saturday

    t.year = 0;
    while (days >= daysInYear(t.year)) {
        days -= daysInYear(t.year);
        t.year++;
    }

    t.month = 1;
    while (days >= daysInMonth(t.month, t.year)) {
        days -= daysInMonth(t.month, t.year);
        t.month++;
    }

    t.date = days + 1;
    return t;
}
