// Parse one compilation per fixture, just like direct_cases.py. Do not load
// or execute the input assembly. The SDK supplies Roslyn and all references.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp;
using Microsoft.CodeAnalysis.CSharp.Syntax;
using Microsoft.CodeAnalysis.Text;

if (args.Length != 3 || Environment.Version.ToString() != args[0])
    throw new ArgumentException("Expected runtime version, reference pack and request file.");
var references = Directory.GetFiles(args[1], "*.dll").Order(StringComparer.Ordinal)
    .Select(file => MetadataReference.CreateFromFile(file)).ToArray();
var options = new CSharpCompilationOptions(OutputKind.DynamicallyLinkedLibrary, allowUnsafe: true,
    optimizationLevel: OptimizationLevel.Release, concurrentBuild: false);
var parse = new CSharpParseOptions(LanguageVersion.CSharp14);

(SyntaxTree tree, SemanticModel model) Analyze(string source, string file)
{
    var tree = CSharpSyntaxTree.ParseText(source, parse, file);
    var compilation = CSharpCompilation.Create("Priority", [tree], references, options);
    var error = compilation.GetDiagnostics().FirstOrDefault(d => d.Severity == DiagnosticSeverity.Error);
    if (error != null) throw new InvalidDataException(error.ToString());
    return (tree, compilation.GetSemanticModel(tree));
}

static bool IsTarget(IMethodSymbol m) =>
    m.MethodKind == MethodKind.Ordinary && m.IsStatic && m.DeclaredAccessibility == Accessibility.Public &&
    !m.IsAbstract && !m.IsExtern && !m.IsGenericMethod && !m.IsExtensionMethod && !m.IsVararg &&
    !m.ReturnsByRef && !m.ReturnsByRefReadonly && m.Name != "Main" && !m.IsPartialDefinition &&
    m.ReturnType.SpecialType == SpecialType.System_Int32 &&
    m.Parameters is [{ RefKind: RefKind.None, IsOptional: false, Type.SpecialType: SpecialType.System_Int32 }];

static bool Identifier(string name) => Regex.IsMatch(name, @"\A[A-Za-z_][A-Za-z0-9_]*\z");

// The reference runner examines exported nested types too. Do not let an
// additional helper or a malformed *Cases type enter a batch unnoticed.
static void CheckSurface(SemanticModel model, List<Target> targets)
{
    var exported = new List<string>();
    var seen = new HashSet<ISymbol>(SymbolEqualityComparer.Default);
    foreach (var syntax in model.SyntaxTree.GetRoot().DescendantNodes().OfType<BaseTypeDeclarationSyntax>())
    {
        var type = (INamedTypeSymbol)model.GetDeclaredSymbol(syntax);
        if (!seen.Add(type)) continue;
        var parent = type;
        while (parent != null && parent.DeclaredAccessibility == Accessibility.Public)
            parent = parent.ContainingType;
        if (parent != null) continue;
        if (!type.MetadataName.EndsWith("Cases", StringComparison.Ordinal) && !type.IsStatic) continue;
        var methods = type.GetMembers().OfType<IMethodSymbol>()
            .Where(m => m.IsStatic && m.DeclaredAccessibility == Accessibility.Public).ToArray();
        if (type.ContainingType != null || !type.ContainingNamespace.IsGlobalNamespace ||
            !type.Name.EndsWith("Cases", StringComparison.Ordinal) || methods.Length == 0 || !methods.All(IsTarget))
            throw new InvalidDataException($"Unexpected exported Priority type: {type}");
        exported.AddRange(methods.Select(m => type.Name + "::" + m.Name));
    }
    var expected = targets.Select(t => t.entry).Order(StringComparer.Ordinal);
    if (!exported.Order(StringComparer.Ordinal).SequenceEqual(expected))
        throw new InvalidDataException("Generated Priority surface differs from the selected entries.");
}

var results = new List<object>();
foreach (var job in JsonSerializer.Deserialize<Job[]>(File.ReadAllBytes(args[2])))
{
    string text = File.ReadAllText(job.source, new UTF8Encoding(false, true));
    var (tree, model) = Analyze(text, job.source);
    var root = tree.GetCompilationUnitRoot();
    var changes = new List<TextChange>();
    var adapters = new StringBuilder();
    var targets = new List<Target>();
    var visited = new HashSet<ISymbol>(SymbolEqualityComparer.Default);
    foreach (var decl in root.DescendantNodes().OfType<BaseTypeDeclarationSyntax>())
    {
        var type = (INamedTypeSymbol)model.GetDeclaredSymbol(decl);
        if (type.ContainingType != null || type.DeclaredAccessibility != Accessibility.Public ||
            !visited.Add(type)) continue;
        bool cases = type.MetadataName.EndsWith("Cases", StringComparison.Ordinal);
        var callable = type.GetMembers().OfType<IMethodSymbol>()
            .Where(m => m.IsStatic && m.DeclaredAccessibility == Accessibility.Public).ToArray();
        var methods = type.Arity == 0 && type.TypeKind is TypeKind.Class or TypeKind.Struct
            ? callable.Where(IsTarget).ToArray() : [];
        bool keep = cases && type.ContainingNamespace.IsGlobalNamespace && type.Name.Length > 5 &&
                    methods.Length != 0 && methods.Length == callable.Length;
        if (!keep && (cases || type.IsStatic))
        {
            // The Priority oracle rejects exported static helpers and exposes
            // every public static member on a *Cases type, including Main.
            // Keep the original type identity and method bodies intact.
            foreach (var part in type.DeclaringSyntaxReferences)
            {
                var node = (BaseTypeDeclarationSyntax)part.GetSyntax();
                foreach (var token in node.Modifiers.Where(m => m.IsKind(SyntaxKind.PublicKeyword)))
                    changes.Add(new TextChange(token.Span, "internal"));
            }
        }
        if (methods.Length == 0) continue;
        string original = type.ToDisplayString(SymbolDisplayFormat.FullyQualifiedFormat);
        string owner = keep ? type.Name : job.stem + "_" + type.Name + "Cases";
        if (!Identifier(owner)) throw new InvalidDataException($"Invalid entry owner {owner}");
        if (!keep) adapters.AppendLine($"public static class {owner} {{");
        foreach (var method in methods.OrderBy(m => m.Name, StringComparer.Ordinal))
        {
            string name = method.Name;
            if (!Identifier(name) || callable.Count(m => m.Name == name) != 1)
                throw new InvalidDataException($"Ambiguous or invalid entry {original}::{name}");
            targets.Add(new Target(original + "::" + name, owner + "::" + name));
            if (!keep)
                adapters.AppendLine($"    public static int @{name}(int value) => {original}.@{name}(value);");
        }
        if (!keep) adapters.AppendLine("}");
    }
    if (targets.Count != 0)
    {
        if (adapters.Length == 0 && changes.Count == 0)
        {
            CheckSurface(model, targets);
            File.Copy(job.source, job.output);
        }
        else
        {
            string end = "\n";
            if (adapters.Length != 0 &&
                root.Members.OfType<FileScopedNamespaceDeclarationSyntax>().SingleOrDefault() is { } ns)
            {
                changes.Add(new TextChange(ns.SemicolonToken.Span, "{"));
                end = "\n}\n";
            }
            string generated = tree.GetText().WithChanges(changes.OrderBy(c => c.Span.Start)).ToString()
                + end + adapters.ToString().Replace("\r\n", "\n");
            CheckSurface(Analyze(generated, job.output).model, targets);
            File.WriteAllText(job.output, generated, new UTF8Encoding(false));
        }
    }
    results.Add(new { file = Path.GetFileName(job.output), targets });
}
Console.WriteLine(JsonSerializer.Serialize(results));

record Job(string source, string output, string stem);
record Target(string original, string entry);
