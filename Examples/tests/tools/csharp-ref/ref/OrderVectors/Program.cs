// Order of the agents of the ORIGINAL ActressMAS v3.1 EnvironmentMas in parallel mode: its agents live in a
// ConcurrentDictionary<string, Agent>, whose order AllAgents, FilteredAgents, Broadcast, RandomAgent, the perception and
// the turn follow. Each scenario adds and removes agents through the public API, then prints AllAgents().
// The order depends on Environment.ProcessorCount (the number of locks of the dictionary): run once per
// DOTNET_PROCESSOR_COUNT. Names are printed escaped: \uXXXX for every UTF-16 unit outside 0x21-0x7E and for '\'.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using ActressMas;

internal sealed class NamedAgent : Agent { }

internal static class Program
{
    private static readonly MethodInfo s_hash =
        typeof(string).GetMethod("GetNonRandomizedHashCode", BindingFlags.NonPublic | BindingFlags.Instance, Type.EmptyTypes);

    private static string Escape(string name)
    {
        var text = new StringBuilder();
        foreach (char c in name)
        {
            if (c > 0x20 && c < 0x7F && c != '\\')
                text.Append(c);
            else
                text.Append("\\u").Append(((int)c).ToString("X4"));
        }
        return text.ToString();
    }

    // Runs the operations ("+name" adds, "-name" removes) on a parallel environment and prints them with AllAgents()
    private static void Scenario(string title, IEnumerable<string> operations)
    {
        var env = new EnvironmentMas(parallel: true);
        var done = new List<string>();
        foreach (string operation in operations)
        {
            string name = operation.Substring(1);
            if (operation[0] == '+')
                env.Add(new NamedAgent(), name);
            else
                env.Remove(name);
            done.Add(operation[0] + Escape(name));
        }
        Console.WriteLine("scenario " + title);
        Console.WriteLine("ops " + string.Join(" ", done));
        Console.WriteLine("order " + string.Join(" ", env.AllAgents().Select(Escape)));
    }

    private static IEnumerable<string> Adds(IEnumerable<string> names) => names.Select(n => "+" + n);

    // Four-unit names that share one hash (the first two units chosen, the last two solved), so that a bucket collects
    // more than 100 nodes and the dictionary falls back to the randomized hash: only the set of names is then compared
    private static List<string> Colliding(int count)
    {
        const uint factor = 1566083941;
        uint inverse = factor;  // inverse of an odd number modulo 2^32 by Newton's iteration
        for (int i = 0; i < 5; i++) inverse *= 2 - factor * inverse;
        uint start = (5381u << 16) + 5381u;
        uint mixed = ((start << 5) | (start >> 27)) + start;
        const uint target = 0x12345678;
        var names = new List<string>();
        for (char a = 'A'; a <= 'z' && names.Count < count; a++)
            for (char b = 'A'; b <= 'z' && names.Count < count; b++)
            {
                uint hash1 = mixed ^ (a | (uint)b << 16);
                uint word = ((target - hash1) * inverse) ^ mixed;
                char c = (char)(word & 0xFFFF), d = (char)(word >> 16);
                if (c == 0 || d == 0 || char.IsSurrogate(c) || char.IsSurrogate(d)) continue;
                names.Add(new string(new[] { a, b, c, d }));
            }
        return names;
    }

    private static void Main()
    {
        Console.WriteLine("# runtime: " + RuntimeInformation.FrameworkDescription + ", " + RuntimeInformation.OSDescription + ", " +
                          RuntimeInformation.ProcessArchitecture);
        Console.WriteLine("procs " + Environment.ProcessorCount);

        var unicode = new[] { "agent-é", "агент-1", "агент-2", "🐙", "x🐙y", "Zoë" };
        foreach (string name in unicode.Concat(new[] { "planet", "explorer1", "worker042", "a", "ab", "abc", "abcd", "abcde" }))
            Console.WriteLine("hash " + Escape(name) + " " + (int)s_hash.Invoke(name, null));

        Scenario("e01", Adds(new[] { "planet" }.Concat(Enumerable.Range(1, 5).Select(i => $"explorer{i}"))));
        Scenario("workers", Adds(Enumerable.Range(0, 100).Select(i => $"worker{i:D3}")));
        Scenario("agents", Adds(Enumerable.Range(0, 1000).Select(i => $"agent{i}")));

        var churn = Adds(Enumerable.Range(0, 60).Select(i => $"a{i}")).ToList();
        churn.AddRange(Enumerable.Range(0, 20).Select(i => $"-a{3 * i}"));
        churn.AddRange(Adds(Enumerable.Range(0, 30).Select(i => $"b{i}")));
        churn.AddRange(new[] { "-a1", "+a1", "-b29", "+a0" });
        Scenario("churn", churn);

        Scenario("unicode", Adds(unicode));
        Scenario("collide-random", Adds(Colliding(120)));
    }
}
