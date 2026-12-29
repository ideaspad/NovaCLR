namespace DockClock;

public static class Meter
{
    extension(int minutes)
    {
        public int AfterGrace(int graceMinutes) => minutes > graceMinutes ? minutes - graceMinutes : 0;

        public int BlocksOf(int blockMinutes) => minutes == 0 ? 0 : 1 + (minutes - 1) / blockMinutes;
    }
}
