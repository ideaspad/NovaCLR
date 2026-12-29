using System;
using System.Globalization;

public static class CalendarCases
{
    public static int Leap(int year) => DateTime.IsLeapYear(year) ? 1 : 0;
    public static int Days(int year, int month) => DateTime.DaysInMonth(year, month);
    public static int Weeks(int year) => ISOWeek.GetWeeksInYear(year);

    public static int CaughtDays(int year, int month)
    {
        try
        {
            return DateTime.DaysInMonth(year, month);
        }
        catch (ArgumentOutOfRangeException)
        {
            return -1;
        }
    }
}
