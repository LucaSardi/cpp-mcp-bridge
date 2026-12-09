using System.Text.Json.Nodes;
using System.Threading;
using Assistant.Contracts;
using Assistant.Mcp;
using Xunit;

namespace Assistant.Tests
{
    public class NativeMcpToolTests
    {
        private static JsonObject Call(FakeToolPort port, ToolDescriptor descriptor, string argumentsJson)
        {
            var tool = new NativeMcpTool(port, descriptor);
            var arguments = argumentsJson == null ? null : (JsonObject)JsonNode.Parse(argumentsJson);
            return tool.InvokeAsync(arguments, CancellationToken.None).GetAwaiter().GetResult();
        }

        [Fact]
        public void Success_returns_text_and_structured_content()
        {
            var port = new FakeToolPort();
            var descriptor = Descriptors.Simple("get", Descriptors.ReflectCppFlatSchema);
            port.Add(descriptor, args => Descriptors.Ok("{\"id\":\"W-001\"}"));

            JsonObject result = Call(port, descriptor, "{\"id\":\"x\"}");

            Assert.False((bool)result["isError"]);
            Assert.Equal("text", (string)result["content"][0]["type"]);
            Assert.Equal("{\"id\":\"W-001\"}", (string)result["content"][0]["text"]);
            Assert.Equal("W-001", (string)result["structuredContent"]["id"]);
        }

        [Fact]
        public void Without_output_schema_there_is_no_structured_content()
        {
            var port = new FakeToolPort();
            var descriptor = Descriptors.Simple("get");
            port.Add(descriptor, args => Descriptors.Ok("{\"id\":\"W-001\"}"));

            Assert.Null(Call(port, descriptor, "{}")["structuredContent"]);
        }

        [Fact]
        public void Arguments_are_forwarded_as_json_and_null_becomes_empty_object()
        {
            var port = new FakeToolPort();
            var descriptor = Descriptors.Simple("get");
            port.Add(descriptor, args => Descriptors.Ok("{}"));

            Call(port, descriptor, "{\"storey\":\"Dachgeschoß\",\"n\":[1,2]}");
            Call(port, descriptor, null);

            Assert.Equal("{\"storey\":\"Dachgeschoß\",\"n\":[1,2]}", port.Calls[0].Value);
            Assert.Equal("{}", port.Calls[1].Value);
        }

        [Theory]
        [InlineData(ToolCallStatus.InvalidArguments, "Invalid arguments: bad length")]
        [InlineData(ToolCallStatus.ToolError, "bad length")]
        [InlineData(ToolCallStatus.UnknownTool, "Unknown tool: bad length")]
        [InlineData(ToolCallStatus.InternalError, "Internal error: bad length")]
        public void Errors_are_reported_to_the_model_with_isError(ToolCallStatus status, string expectedText)
        {
            var port = new FakeToolPort();
            var descriptor = Descriptors.Simple("t", Descriptors.ReflectCppFlatSchema);
            port.Add(descriptor, args => new ToolCallResult(status, "{\"error\":\"bad length\"}"));

            JsonObject result = Call(port, descriptor, "{}");

            Assert.True((bool)result["isError"]);
            Assert.Equal(expectedText, (string)result["content"][0]["text"]);
            Assert.Null(result["structuredContent"]);
        }

        [Fact]
        public void Error_text_that_is_not_json_is_passed_through()
        {
            var port = new FakeToolPort();
            var descriptor = Descriptors.Simple("t");
            port.Add(descriptor, args => new ToolCallResult(ToolCallStatus.ToolError, "plain text"));

            Assert.Equal("plain text", (string)Call(port, descriptor, "{}")["content"][0]["text"]);
        }
    }
}
