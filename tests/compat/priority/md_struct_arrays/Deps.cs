using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace MdDeps
{
    [StructLayout(LayoutKind.Sequential)]
    public struct CrossInner
    {
        public int Code;
        public short Bias;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct CrossPoint
    {
#if HIDDEN
        internal int X;
#else
        public int X;
#endif
        public int Y;
        public CrossInner Inner;

        public CrossPoint(int x, int y, int code)
        {
            X = x;
            Y = y;
            Inner = default;
            Inner.Code = code;
            Inner.Bias = 3;
        }

        public int Score() => unchecked(X * 31 + Y + Inner.Code * 7 + Inner.Bias);
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct CrossRefPoint
    {
        public int Tag;
        public string Label;
        public int[] Data;
        public object Extra;
        public CrossInner Inner;
    }

    public static class CrossMatrixOps
    {
        public static CrossPoint[,] MakeGrid(int x)
        {
            var grid = new CrossPoint[2, 3];
            grid[0, 1] = new CrossPoint(x, unchecked(x + 2), 5);
            grid[1, 2].X = unchecked(x + 11);
            grid[1, 2].Y = unchecked(x ^ 7);
            grid[1, 2].Inner.Code = 13;
            grid[1, 2].Inner.Bias = 4;
            return grid;
        }

        public static void MutateCell(CrossPoint[,] grid, int r, int c, int delta)
        {
            ref CrossPoint cell = ref grid[r, c];
            cell.X = unchecked(cell.X + delta);
            cell.Inner.Code = unchecked(cell.Inner.Code + delta);
        }

        public static int SumGrid(CrossPoint[,] grid)
        {
            int acc = 0;
            for (int r = 0; r < grid.GetLength(0); r++)
            {
                for (int c = 0; c < grid.GetLength(1); c++)
                {
                    acc = unchecked(acc * 17 + grid[r, c].Score());
                }
            }
            return unchecked(acc + grid.Rank + grid.Length + grid.GetUpperBound(1));
        }

        public static int CopyAndClear(CrossPoint[,] src, CrossPoint[,] dst)
        {
            Array.Copy(src, 1, dst, 0, 5);
            Array.Clear(src, 0, src.Length);
            return unchecked(dst[0, 0].Score() + dst[1, 1].Score() + src[1, 2].X);
        }

        public static CrossRefPoint[,] MakeRefGrid(int x)
        {
            var grid = new CrossRefPoint[2, 2];
            grid[1, 0].Tag = x;
            grid[1, 0].Label = "deps-ref";
            grid[1, 0].Data = new int[] { unchecked(x + 9), 4 };
            grid[1, 0].Extra = "extra";
            grid[1, 0].Inner.Code = 19;
            GC.Collect();
            return grid;
        }

        public static int ReadRefGrid(CrossRefPoint[,] grid)
        {
            GC.Collect();
            ref CrossRefPoint cell = ref grid[1, 0];
            return unchecked(cell.Tag + cell.Label.Length + cell.Data[0] + cell.Data[1] +
                             cell.Inner.Code + grid.GetLength(0) * 10 + grid.GetLength(1));
        }
    }
}
