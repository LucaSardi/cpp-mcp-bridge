using System;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using Assistant.Contracts;
using Assistant.Mcp;
using Moq;
using NUnit.Framework;

namespace Assistant.Tests
{
    public class NativeMcpToolTests
    {
        private static Task<JsonObject> Call(Mock<IToolPort> port, ToolDescriptor descriptor, string argumentsJson)
        {
            var tool = new NativeMcpTool(port.Object, descriptor);
            var arguments = argumentsJson == null ? null : (JsonObject)JsonNode.Parse(argumentsJson);
            return tool.InvokeAsync(arguments, CancellationToken.None);
        }

        [Test]
        public async Task Success_returns_text_and_structured_content()
        {
            var descriptor = Descriptors.Simple("get", Descriptors.ReflectCppFlatSchema);
            var port = MockPort.With(descriptor);
            port.Setup(p => p.Invoke("get", It.IsAny<string>())).Returns(Descriptors.Ok("{\"id\":\"W-001\"}"));

            JsonObject result = await Call(port, descriptor, "{\"id\":\"x\"}");

            Assert.That((bool)result["isError"], Is.False);
            Assert.That((string)result["content"][0]["type"], Is.EqualTo("text"));
            Assert.That((string)result["content"][0]["text"], Is.EqualTo("{\"id\":\"W-001\"}"));
            Assert.That((string)result["structuredContent"]["id"], Is.EqualTo("W-001"));
        }

        [Test]
        public async Task Without_output_schema_there_is_no_structured_content()
        {
            var descriptor = Descriptors.Simple("get");
            var port = MockPort.With(descriptor);
            port.Setup(p => p.Invoke("get", It.IsAny<string>())).Returns(Descriptors.Ok("{\"id\":\"W-001\"}"));

            Assert.That((await Call(port, descriptor, "{}"))["structuredContent"], Is.Null);
        }

        [Test]
        public async Task Arguments_are_forwarded_as_json_and_null_becomes_empty_object()
        {
            var descriptor = Descriptors.Simple("get");
            var port = MockPort.With(descriptor);

            await Call(port, descriptor, "{\"storey\":\"Dachgeschoß\",\"n\":[1,2]}");
            await Call(port, descriptor, null);

            port.Verify(p => p.Invoke("get", "{\"storey\":\"Dachgeschoß\",\"n\":[1,2]}"), Times.Once);
            port.Verify(p => p.Invoke("get", "{}"), Times.Once);
            port.Verify(p => p.Invoke(It.IsAny<string>(), It.IsAny<string>()), Times.Exactly(2));
        }

        [TestCase(ToolCallStatus.InvalidArguments, "invalid_arguments", "Invalid arguments: bad length")]
        [TestCase(ToolCallStatus.ToolFailed, "opening_too_wide", "bad length")]
        [TestCase(ToolCallStatus.UnknownTool, "unknown_tool", "Unknown tool: bad length")]
        [TestCase(ToolCallStatus.InternalError, "internal_error", "Internal error: bad length")]
        public async Task Failures_go_to_the_model_with_isError_and_the_code_in_meta(ToolCallStatus status, string code, string expectedText)
        {
            var descriptor = Descriptors.Simple("t", Descriptors.ReflectCppFlatSchema);
            var port = MockPort.With(descriptor);
            port.Setup(p => p.Invoke("t", It.IsAny<string>())).Returns(ToolCallResult.Failure(status, "bad length", code));

            JsonObject result = await Call(port, descriptor, "{}");

            Assert.That((bool)result["isError"], Is.True);
            Assert.That((string)result["content"][0]["text"], Is.EqualTo(expectedText));
            Assert.That((string)result["_meta"][McpMeta.ErrorCodeKey], Is.EqualTo(code));
            Assert.That(result["structuredContent"], Is.Null);
        }

        [Test]
        public async Task Successful_results_carry_no_meta()
        {
            var descriptor = Descriptors.Simple("t");
            var port = MockPort.With(descriptor);

            Assert.That((await Call(port, descriptor, "{}"))["_meta"], Is.Null);
        }

        [Test]
        public void Tool_call_results_are_either_success_or_complete_failure()
        {
            ToolCallResult ok = ToolCallResult.Success("{\"id\":1}");
            Assert.That(ok.IsSuccess, Is.True);
            Assert.That(ok.ErrorMessage, Is.Null);
            Assert.That(ok.ErrorCode, Is.Null);

            ToolCallResult failed = ToolCallResult.Failure(ToolCallStatus.ToolFailed, "No wall", "not_found");
            Assert.That(failed.IsSuccess, Is.False);
            Assert.That(failed.Json, Is.Null);

            Assert.Throws<ArgumentException>((Action)(() => ToolCallResult.Failure(ToolCallStatus.Ok, "x", "y")));
            Assert.Throws<ArgumentException>((Action)(() => ToolCallResult.Failure(ToolCallStatus.ToolFailed, "", "y")));
            Assert.Throws<ArgumentException>((Action)(() => ToolCallResult.Failure(ToolCallStatus.ToolFailed, "x", null)));
            Assert.Throws<ArgumentNullException>((Action)(() => ToolCallResult.Success(null)));
        }
    }
}
