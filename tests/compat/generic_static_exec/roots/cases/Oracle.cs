using System;
using Shared;

static class Oracle
{
    static void Row(Func<int, int> action, int value = 0)
    {
        int image = action.Method.DeclaringType == typeof(Guest) ? 1 : 0;
        Console.WriteLine($"{image} {action.Method.Name} {value} {action(value)}");
    }

    static void Main(string[] args)
    {
        if (args.Length != 0)
        {
            Row(Guest.ReadLocal);
            Row(Guest.PublishLocal, 4);
            Row(Guest.CheckWeak);
            var worker = new System.Threading.Thread(() =>
            {
                Row(Guest.ReadLocal);
                Row(Guest.PublishLocal, 7);
                Row(Guest.CheckWeak);
                Row(Guest.ReadLocal);
            });
            worker.Start();
            worker.Join();
            Row(Guest.CheckWeak);
            Row(Guest.ReadLocal);
            Row(Guest.PublishLocal, 5);
            Row(Guest.CheckWeak);
            Row(Guest.ReadLocal);
            return;
        }
        Row(Guest.Inspect);
        Row(Home.Read);
        Row(Guest.Begin, 88);
        Row(Home.Read);
        Row(Guest.Init);
        Row(Home.Compare);
        Row(Guest.Copy, 1);
        Row(Home.Compare);
        Row(Home.Publish, 0x7532);
        Row(Guest.Inspect);
        Row(Home.Compare);
        Row(Guest.Copy);
        Row(Guest.Inspect);
        Row(Home.Read);
        Row(Guest.Reset);
        Row(Home.Read);
        Row(Guest.Init);
        Row(Guest.Begin, 0);
        Row(Home.Read);
        Row(Guest.Init);
        Row(Home.Compare);
        Row(Home.Keep, 13);
        Row(Home.Observe);
        Row(Home.Clear, 1);
        Row(Home.Observe);
        Row(Home.Clear, 2);
        Row(Home.Observe);
        Row(Home.InspectLink);
        Row(Home.MakeLink, 8);
        Row(Home.InspectLink);
        Row(Home.DropLink);
        Row(Home.Observe);
        Row(Home.ReadVector);
        Row(Home.SetVector, 5);
        Row(Home.ReadVector);
        Row(Home.WatchText, 11);
        Row(Home.CheckText);
        for (int i = 1; i <= 4; i++)
        {
            Row(Home.DropText, i);
            Row(Home.CheckText);
        }
        Row(Guest.PublishWeak, 23);
        Row(Guest.CheckWeak);
        Row(Home.Unpublish);
        Row(Guest.CheckWeak);
    }
}
