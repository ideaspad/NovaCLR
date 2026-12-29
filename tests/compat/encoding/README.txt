TASK-041  UTF-8 与 UTF-16 流式转换

UTF-16 增量设计

UTF-16LE 和 UTF-16BE 按调用者选择的字节序转换，沿用 Conversion 和两种回退
策略。解码时分别保存未配对的高代理和半个码元。编码时保留未配对的高代理及
输出不足时待写的替换。写满、异常和跨块错误索引以独立 .NET 10 UnicodeEncoding
逐步参照为准。分别对照两种字节序的分块点、容量、严格错误、替换重试和完整
Unicode 标量集合。另行核对三种编码的 GetPreamble；转换器自身不吞掉或添加 BOM。

设计

已有 metadata::valid_utf8 校验整个元数据字符串，vm/text 保留 UTF-16 码元。
本次独立组件在 .NET 10 类库适配层提供有状态转换。解码器缓存最多三个有效
前缀字节，编码器缓存一个高代理项。每次 Convert 只借用有界的输入与目标区，
按完整标量提交，保留严格错误的相对索引和原始出错单元。替换采用 U+FFFD。
区分成功、已输出部分但目标不足、无进展的 ArgumentException 和严格回退。

先由 .NET 10 UTF8Encoding 的 Decoder.Convert 和 Encoder.Convert 导出原始
输入、每步容量、flush、已使用量、完成状态、整个输出缓冲区、异常类型及位置。
再用原生转换器逐步复跑并检查状态隔离。另由 .NET 写出所有 Unicode 标量
依次编码的字节，核对每个标量的解码与编码。只覆盖转换，不改公共 ABI 或
托管布局，不将 .NET 参考调用计为 NovaCLR 托管执行。

使用

包含 bcl/net10/encoding/utf8.h，在 novaclr::bcl::net10::encoding 中按流创建
Decoder 或 Encoder，构造参数选 Fallback::Strict 或默认 Replace。输入输出
必须是互不重叠的有效缓冲区，长度用元素数表示，最大 INT32_MAX，空区可传
nullptr。调用 convert(input, length, output, capacity, flush)，读取 Conversion。
Decoder 输入字节、输出 char16_t，Encoder 输入 char16_t、输出字节。每个流
独占状态，reset 丢弃未完成序列和待输出的替换字符。转换无堆分配。

UTF-16 使用 bcl/net10/encoding/utf16.h，创建 Utf16Decoder 或 Utf16Encoder，
第一个参数为 ByteOrder::Little 或 ByteOrder::Big，第二个参数为回退策略。
输出前导字节需另行调用 utf8_preamble(emit) 或 utf16_preamble(order, emit)，
按返回的 size 使用 bytes 中的有效前缀。emit 为 false 时长度为零。前导字节
选项不影响编码器。解码器将 BOM 当普通码元处理，不切换字节序。

Status::Ok 时先取 written 个输出。completed 为 false 表示需从 consumed 之后
重试，传入同一 flush 选择。若 replay 为 1，需在未消耗的输入前再附上上一块的
最后一个字节，详见下文。即使所有输入都被消耗，也可能需要空输入重试。
例如编码 U+0041 和孤立低代理项时，容量为一个字节会消耗两个输入码元，写出
41，下一次再输出 EF BF BD。flush 为 false 且已消耗全部输入时，completed
也可能为 true，而内部仍有尚未配对的高代理项或未完成的 UTF-8 前缀。流结束
必须使用 flush 为 true 的调用，可传空输入，直到 completed 为 true。

UTF-16 解码调用者保留上一块最后一个字节。例如 LE 输入 00 D8 41，flush 为
false，解码器会缓存 U+D800 和 41。下一块传入 00，目标容量为 1。替换策略写出
U+FFFD 后，.NET 10.0.14 的 bytesUsed 为 -1。首轮差分在 le.txt 第 2463 行发现
此偏差。Conversion 现在返回 consumed=0、replay=1，reported_consumed() 为 -1。
重试时同时提交 41 00，得到 U+0041。不要将负值转换成无符号长度。UTF-8 和
UTF-16 编码器均不会返回 replay。严格模式的 index 直接对照运行库，尤其当高
代理项后又读入一个不配对码元时，错误原文是高代理项，index 可指向后续码元。

Status::NoSpace 对应没有输出进展时的 ArgumentException，须增加容量。
Status::InvalidData 对应严格回退异常，index 相对本次输入，前一块遗留的错误
前缀会产生负数。invalid 的前 invalid_count 个元素为原始错字节或错误码元。
目标区可能已经写出有效前缀，异常后的 .NET out 数值及继续转换不作为契约，
再次使用前调用 reset。Status::InvalidArgument 属于原生缓冲区参数检查。

复跑（仓库根目录，x64 Developer PowerShell）

$b = Join-Path $env:TEMP ("novaclr-encoding-" + [guid]::NewGuid())
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
cmake --build $b --target encoding_test -j 1
ctest --test-dir $b -R '^managed_utf8_encoding$' --output-on-failure -V

子目标直接编译 utf8.cpp 和 utf16.cpp，沿用 managed_utf8_encoding 测试名。
verify.py 用 .NET 10 SDK 在临时目录生成逐步参照 rows.txt、le.txt、be.txt，
完整标量流 all.bin、le.bin、be.bin，以及前导字节 bom.txt，失败时保留目录。
按失败行号回看相应文本，列顺序为 D/E、是否新流、
严格模式、flush、目标容量、输入、状态、消耗、写入、完成、异常索引、错误数据、
整个目标区。十六进制的字节用两位、码元用四位，空数据用短横线。异常时对比
异常类型、错误信息和目标区，out 三列为占位零。固定种子 0x741 与 0x1641
分别生成 UTF-8 和 UTF-16 混合序列。

作者自检

2026-12-18，3b234c8 工作区，Windows x64，MSVC 19.44.35229，.NET SDK
10.0.403，运行时 10.0.14。独立 /W4 /WX 与隔离 Ninja Release -j 1 构建通过，
managed_utf8_encoding 通过 1/1。UTF-8 共 38434 步对照，解码 25428、编码 13006，
其中 8024 次严格回退错误、1588 次无进展空间不足、1532 次部分转换。另对照
1112064 个 Unicode 标量共 4382592 字节，逐个 UTF-16 码元编码，逐字节解码。
原生边界检查包含空缓冲区、越界长度、重置残留状态和目标缓冲区哨兵。

rows.txt SHA-256 为 f56d6f4db31cb3aa4d146794b91880b736447cef103ee1ba1b9bcbe37baebdf0。
all.bin SHA-256 为 e0a7693f7362e88827c15e772e55b3490bd983f90711df7f3ef36c2b1ef6847e。
文本由 Windows 的 StreamWriter 写行尾，其他平台按列比较。

UTF-16LE 共 39730 步，解码 25478、编码 14252，严格错误 6413、无进展 2222、
部分转换 2381。UTF-16BE 共 39672 步，解码 25420、编码 14252，严格错误 6411、
无进展 2225、部分转换 2351。每种字节序分别有 12 次回退 1 字节并成功重试。
三种编码共 117836 步，另按两种字节序各对照 1112064 个 Unicode 标量，
分别为 4321280 字节。三个编码分别对照启用和禁用 GetPreamble 的 6 组结果。

新增参照的 SHA-256 如下。

bom.txt 28d9fd54530be73c3cc914bf4146bccd1ecf360bd1ca9917922825c837d0d163
le.txt  09d76d343c49248e2e6c51bcde00450101b0ff178f02aefd2b839df765d48578
le.bin  acdefcc123235e2b0e0fa5316e2293a2e16ff7aa295b642848f1613df258dcb6
be.txt  3de25660c8cb89e11348e98e7226a70968fce269f63ef780e6de63b079f0b7d0
be.bin  92d2f92368d9ae3d05f0f9d5bd031896e60221f2b50a5c0b1987dc7128c4c1bc

范围与下一步

此子目标没有把转换器绑定到执行引擎。下一步按真实 CoreLib 的 Encoding、
Decoder 和 Encoder 调用签名建立托管适配，验证异常映射、状态寿命及异常后
重用。未覆盖自定义回退、其他编码、计数 API、全球化或正则执行，未运行其他
平台或完整 TEST-041。这里的时间仅为测试运行，未进行性能验收。
