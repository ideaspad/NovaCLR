#!/usr/bin/env dotnet
#:sdk Microsoft.NET.Sdk
#:property TargetFramework=net10.0
#:property LangVersion=14.0
#:property PublishAot=false
#:property DefineConstants=FROM_FILE
#:project ../suite/CSharp14.csproj
#:package NovaCLR.CSharp14.LocalFixture@1.0.0
#:include Helper.cs

#if FROM_FILE
System.Console.WriteLine(Language14.ExtensionStatic() + LocalFixture.Value + Helper.Value);
#else
#error Missing property from file directive
#endif
