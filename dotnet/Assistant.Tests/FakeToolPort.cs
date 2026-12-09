using System;
using System.Collections.Generic;
using System.Linq;
using Assistant.Contracts;

namespace Assistant.Tests
{
    /// <summary>In-memory IToolPort, standing in for the C++/CLI ManagedToolPort.</summary>
    internal sealed class FakeToolPort : IToolPort
    {
        private readonly SortedDictionary<string, Entry> _tools = new SortedDictionary<string, Entry>(StringComparer.Ordinal);
        private ulong _revision;

        public event EventHandler ToolsChanged;

        public ulong Revision => _revision;

        public List<KeyValuePair<string, string>> Calls { get; } = new List<KeyValuePair<string, string>>();

        public void Add(ToolDescriptor descriptor, Func<string, ToolCallResult> handler)
        {
            _tools[descriptor.Name] = new Entry { Descriptor = descriptor, Handler = handler };
            _revision++;
            RaiseChanged();
        }

        public void Remove(string name)
        {
            if (_tools.Remove(name))
            {
                _revision++;
                RaiseChanged();
            }
        }

        public IReadOnlyList<ToolDescriptor> ListTools()
        {
            return _tools.Values.Select(e => e.Descriptor).ToList();
        }

        public ToolCallResult Invoke(string toolName, string argumentsJson)
        {
            Calls.Add(new KeyValuePair<string, string>(toolName, argumentsJson));
            Entry entry;
            if (!_tools.TryGetValue(toolName, out entry))
            {
                return ToolCallResult.Failure(ToolCallStatus.UnknownTool, "Unknown tool '" + toolName + "'", ToolErrorCodes.UnknownTool);
            }
            return entry.Handler(argumentsJson);
        }

        private void RaiseChanged()
        {
            var handler = ToolsChanged;
            if (handler != null) handler(this, EventArgs.Empty);
        }

        private sealed class Entry
        {
            public ToolDescriptor Descriptor;
            public Func<string, ToolCallResult> Handler;
        }
    }

    internal static class Descriptors
    {
        /// <summary>Input schema in the exact shape reflect-cpp generates.</summary>
        public const string ReflectCppInputSchema =
            "{\"$schema\":\"https://json-schema.org/draft/2020-12/schema\",\"$ref\":\"#/$defs/app__Args\",\"$defs\":{" +
            "\"app__Args\":{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\",\"description\":\"Name\"}," +
            "\"items\":{\"type\":\"array\",\"items\":{\"$ref\":\"#/$defs/app__Item\"}}},\"required\":[\"name\"],\"additionalProperties\":false}," +
            "\"app__Item\":{\"type\":\"object\",\"properties\":{\"n\":{\"type\":\"integer\"}},\"required\":[\"n\"],\"additionalProperties\":false}}}";

        public const string ReflectCppFlatSchema =
            "{\"$schema\":\"https://json-schema.org/draft/2020-12/schema\",\"$ref\":\"#/$defs/app__Flat\",\"$defs\":{" +
            "\"app__Flat\":{\"type\":\"object\",\"properties\":{\"id\":{\"type\":\"string\"}},\"required\":[\"id\"],\"additionalProperties\":false}}}";

        public const string HandWrittenSchema = "{\"type\":\"object\",\"properties\":{\"x\":{\"type\":\"integer\"}}}";

        public static ToolDescriptor Simple(string name, string outputSchema = null, string description = "A tool.")
        {
            return new ToolDescriptor(name, null, description, null, null, null, ReflectCppFlatSchema, outputSchema);
        }

        public static ToolCallResult Ok(string json)
        {
            return ToolCallResult.Success(json);
        }
    }
}
