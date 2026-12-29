年度历法数据复验

在 Windows x64 仓库根目录使用 .NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。
生成器只在参考环境查询 System.Globalization 的公开接口。以下命令核对当前数据，
不修改源文件。生成器拒绝运行库版本漂移，并在数据不同或校验失败时退出。
    dotnet run --file tests/compat/priority/calendar_rules/CalendarRules.cs -- --check src/vm/typed/calendar_years.inc

若要重新生成，将 --check 改为 --write，审查差异，再运行同一条检查。
核对每个月的天数、闰月、月首差和历法起止日期。农历数据记录公历起始日、
月份长度掩码和闰月位置。韩国阴阳历的七处历史年首重叠或间断按生成日志列出，
日期归属按不晚于当天的最近年首确定。波斯历使用相邻年首的天数差推导闰年，
第 9378 年按可表示的最后一天截断。月份长度和年首都在 VM 内参与日期换算。
运行时无需调用参考库。数据复验不能替代 Calendar 对象方法的双宿主差分。
