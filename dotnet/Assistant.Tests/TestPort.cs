using System;
using System.Collections.Generic;
using System.Linq;
using Assistant.Contracts;
using Moq;

namespace Assistant.Tests
{
    /// <summary>Creates the mocked IToolPort the tests use in place of the C++/CLI ManagedToolPort.</summary>
    internal static class MockPort
    {
        /// <summary>
        /// A port that lists <paramref name="tools"/> sorted by name, as the native port does,
        /// and answers every call with an empty object. Tests add their own Setup for the
        /// calls they care about and Verify what reached the port.
        /// </summary>
        public static Mock<IToolPort> With(params ToolDescriptor[] tools)
        {
            var port = new Mock<IToolPort>();
            port.Setup(p => p.ListTools())
                .Returns(tools.OrderBy(t => t.Name, StringComparer.Ordinal).ToList());
            port.Setup(p => p.Invoke(It.IsAny<string>(), It.IsAny<string>()))
                .Returns(ToolCallResult.Success("{}"));
            return port;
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
            return new ToolDescriptor(name, null, description, null, ReflectCppFlatSchema, outputSchema);
        }

        public static ToolCallResult Ok(string json)
        {
            return ToolCallResult.Success(json);
        }
    }
}
