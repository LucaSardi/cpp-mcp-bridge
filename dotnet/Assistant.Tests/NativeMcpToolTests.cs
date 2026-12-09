using System;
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
        [InlineData(ToolCallStatus.InvalidArguments, "invalid_arguments", "Invalid arguments: bad length")]
        [InlineData(ToolCallStatus.ToolFailed, "opening_too_wide", "bad length")]
        [InlineData(ToolCallStatus.UnknownTool, "unknown_tool", "Unknown tool: bad length")]
        [InlineData(ToolCallStatus.InternalError, "internal_error", "Internal error: bad length")]
        public void Failures_go_to_the_model_with_isError_and_the_code_in_meta(ToolCallStatus status, string code, string expectedText)
        {
            var port = new FakeToolPort();
            var descriptor = Descriptors.Simple("t", Descriptors.ReflectCppFlatSchema);
            port.Add(descriptor, args => ToolCallResult.Failure(status, "bad length", code));

            JsonObject result = Call(port, descriptor, "{}");

            Assert.True((bool)result["isError"]);
            Assert.Equal(expectedText, (string)result["content"][0]["text"]);
            Assert.Equal(code, (string)result["_meta"][McpMeta.ErrorCodeKey]);
            Assert.Null(result["structuredContent"]);
        }

        [Fact]
        public void Successful_results_carry_no_meta()
        {
            var port = new FakeToolPort();
            var descriptor = Descriptors.Simple("t");
            port.Add(descriptor, args => Descriptors.Ok("{}"));

            Assert.Null(Call(port, descriptor, "{}")["_meta"]);
        }

        [Fact]
        public void Tool_call_results_are_either_success_or_complete_failure()
        {
            ToolCallResult ok = ToolCallResult.Success("{\"id\":1}");
            Assert.True(ok.IsSuccess);
            Assert.Null(ok.ErrorMessage);
            Assert.Null(ok.ErrorCode);

            ToolCallResult failed = ToolCallResult.Failure(ToolCallStatus.ToolFailed, "No wall", "not_found");
            Assert.False(failed.IsSuccess);
            Assert.Null(failed.Json);

            Assert.Throws<ArgumentException>(() => ToolCallResult.Failure(ToolCallStatus.Ok, "x", "y"));
            Assert.Throws<ArgumentException>(() => ToolCallResult.Failure(ToolCallStatus.ToolFailed, "", "y"));
            Assert.Throws<ArgumentException>(() => ToolCallResult.Failure(ToolCallStatus.ToolFailed, "x", null));
            Assert.Throws<ArgumentNullException>(() => ToolCallResult.Success(null));
        }
    }
}
